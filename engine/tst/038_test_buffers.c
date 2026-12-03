/**
 * @file    038_test_buffers.c
 * @brief   Buffers of engine API v11 on the fake renderer (DESIGN-0003 S4b,
 *          no GPU): central lifecycle with rollback, STATIC uploads at the
 *          head of the frame, DYNAMIC frame copies, update rules, buffers
 *          created before the device, deferred destruction, uploads submitted
 *          alone, leak report, encoder validation of vertex / index bindings
 *          and draws (first-error semantic), zero allocation in steady state
 *          (both frame modes).
 *
 * @details The fake renderer keeps the "GPU memory" of each buffer in host
 *          memory and really copies the staged bytes when an upload is
 *          recorded, so contents are checked, not only return codes. Its
 *          logical size per buffer is fake_gpu_logical_size (256-byte padded
 *          copies) so the GPU / STAGING accounting can be checked exactly.
 *
 * @par Français
 *          Buffers de l'API v11 sur le faux renderer : cycle de vie, envois en
 *          tête de frame, copies DYNAMIC, règles de mise à jour, destruction
 *          différée, validation des liaisons et des draws, zéro allocation.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api/engine.h"
#include "core/engine_core.h" /* white box: buffer store, accounting, retire queue */
#include "fixture/fake_renderer.h"
#include "fixture/frame_test_support.h"

#define STEP_NS 16666667ull

/** Smallest transient ring segment (config.transient_ring_bytes): the ring stays tiny and the numbers readable. */
#define RING_SEGMENT_BYTES 256u

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/* ------------------------------------------------------------------ */
/* Allocation interception (ld --wrap)                                 */
/* ------------------------------------------------------------------ */

/* Accepted exception X3 (docs/audit-globals-and-jumps.md): ld --wrap interposers have the libc signature and no user pointer, so the counters must be file-scope. Test-only, never linked into the engine. */
static volatile int g_counting = 0;
static unsigned long g_alloc_calls = 0;

void* __real_malloc(size_t size);
void* __real_calloc(size_t count, size_t size);
void* __real_realloc(void* ptr, size_t size);
void __real_free(void* ptr);


/* Prototypes for ld --wrap interposers (must stay external). / Prototypes des interposeurs --wrap */
void* __wrap_malloc(size_t size);
void* __wrap_calloc(size_t count, size_t size);
void* __wrap_realloc(void* ptr, size_t size);
void __wrap_free(void* ptr);
void* __wrap_malloc(size_t size)
{
	if(g_counting)
		g_alloc_calls++;
	return __real_malloc(size);
}

void* __wrap_calloc(size_t count, size_t size)
{
	if(g_counting)
		g_alloc_calls++;
	return __real_calloc(count, size);
}

void* __wrap_realloc(void* ptr, size_t size)
{
	if(g_counting)
		g_alloc_calls++;
	return __real_realloc(ptr, size);
}

void __wrap_free(void* ptr)
{
	if(g_counting)
		g_alloc_calls++;
	__real_free(ptr);
}

/* ------------------------------------------------------------------ */
/* Counting host allocator with failure injection                      */
/* ------------------------------------------------------------------ */

typedef struct counting_allocator
{
	unsigned long calls;
	unsigned long fail_at;   /**< Non-zero: call number fail_at returns NULL. */
	size_t live_bytes;
	long live_blocks;
} counting_allocator;

static void* test_allocate(void* user, size_t size, size_t alignment)
{
	counting_allocator* a = (counting_allocator*)user;
	a->calls++;
	if(0u != a->fail_at && a->calls == a->fail_at)
		return NULL;
	void* p = __real_malloc(size + alignment + sizeof(void*));
	if(NULL == p)
		return NULL;
	a->live_bytes += size;
	a->live_blocks++;
	uintptr_t raw = (uintptr_t)p;
	uintptr_t aligned = (raw + sizeof(void*) + alignment - 1u) & ~(uintptr_t)(alignment - 1u);
	((void**)aligned)[-1] = p;
	return (void*)aligned;
}

static void test_release(void* user, void* pointer, size_t size, size_t alignment)
{
	counting_allocator* a = (counting_allocator*)user;
	(void)alignment;
	if(NULL == pointer)
		return;
	a->live_bytes -= size;
	a->live_blocks--;
	__real_free(((void**)pointer)[-1]);
}

/* ------------------------------------------------------------------ */
/* World                                                               */
/* ------------------------------------------------------------------ */

/** Pipeline with a per-vertex binding 0 (stride 8, vec2 at 0) and a per-instance binding 1 (stride 16, vec4 at 0). */
typedef struct instanced_pipeline
{
	frame_test_pipeline base;
	abyssal_engine_vertex_binding_desc bindings[2];
	abyssal_engine_vertex_attribute_desc attributes[2];
} instanced_pipeline;

typedef struct world
{
	fake_gpu* gpu;
	abyssal_engine* engine;
	counting_allocator allocator;
	frame_test_pipeline plain_desc, attr_desc;
	instanced_pipeline inst_desc;
	abyssal_engine_graphics_pipeline plain, attr, inst;
	uint64_t now;
	uint64_t ring_staging;      /**< Ring baseline (captured with the surface): STAGING bytes the ring holds. */
	uint32_t ring_buffers;      /**< Ring baseline: GPU buffers the ring holds (0 before the device, 1 after). */
	uint64_t ring_buffer_bytes; /**< Ring baseline: logical bytes of its GPU buffer. */
} world;

static void instanced_init(instanced_pipeline* p)
{
	frame_test_pipeline_init(&(p->base), 0, 0);
	memset(p->bindings, 0, sizeof(p->bindings));
	memset(p->attributes, 0, sizeof(p->attributes));
	p->bindings[0].binding = 0;
	p->bindings[0].stride = 8;
	p->bindings[0].input_rate = ABYSSAL_VERTEX_INPUT_RATE_VERTEX;
	p->bindings[1].binding = 1;
	p->bindings[1].stride = 16;
	p->bindings[1].input_rate = ABYSSAL_VERTEX_INPUT_RATE_INSTANCE;
	p->attributes[0].location = 0;
	p->attributes[0].binding = 0;
	p->attributes[0].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X2;
	p->attributes[1].location = 1;
	p->attributes[1].binding = 1;
	p->attributes[1].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X4;
	p->base.desc.vertex_input.bindings = p->bindings;
	p->base.desc.vertex_input.binding_count = 2;
	p->base.desc.vertex_input.attributes = p->attributes;
	p->base.desc.vertex_input.attribute_count = 2;
}

/** Ring baseline, captured once the surface exists (before it: the estimate in STAGING, no GPU buffer).
 *  The ring is one fake GPU buffer of RING_SEGMENT_BYTES x frames in flight (driver size, one copy). */
static void capture_ring(world* w, int device, int* failures)
{
	const uint64_t ring = fake_gpu_logical_size(RING_SEGMENT_BYTES * RENDERER_FRAMES_IN_FLIGHT, 1u);
	w->ring_staging = w->engine->memory.accounting.category[MEMORY_CATEGORY_STAGING].current;
	w->ring_buffers = w->gpu->buffers_live;
	w->ring_buffer_bytes = w->gpu->buffer_bytes_live;
	CHECK(ring == w->ring_staging, "ring: STAGING holds the ring (estimate before the device, its driver size after)");
	if(device)
		CHECK(1u == w->ring_buffers && ring == w->ring_buffer_bytes, "ring: one GPU buffer of the ring size");
	else
		CHECK(0u == w->ring_buffers && 0u == w->ring_buffer_bytes, "ring: no GPU buffer before the device");
}

/** Engine on the fake GPU, counting allocator, host log. Surface created when `surface`. */
static void world_open(world* w, int surface, int* failures)
{
	abyssal_engine_host host;
	abyssal_engine_config config;
	memset(w, 0, sizeof(*w));
	w->gpu = frame_test_gpu_new();
	frame_test_host(&host, w->gpu);
	host.log = fake_gpu_log;
	abyssal_engine_config_init(&config);
	config.sim_step_ns = STEP_NS;
	config.transient_ring_bytes = RING_SEGMENT_BYTES;
	config.allocator.user = &(w->allocator);
	config.allocator.allocate = test_allocate;
	config.allocator.release = test_release;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &(w->engine)) && NULL != w->engine, "create on the fake GPU");
	frame_test_pipeline_init(&(w->plain_desc), 0, 0);
	frame_test_pipeline_init(&(w->attr_desc), 0, 1);
	instanced_init(&(w->inst_desc));
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w->engine, &(w->plain_desc.desc), &(w->plain)), "plain pipeline");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w->engine, &(w->attr_desc.desc), &(w->attr)), "attribute pipeline");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w->engine, &(w->inst_desc.base.desc), &(w->inst)), "instanced pipeline");
	w->now = 1000;
	if(surface)
	{
		abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 64);
		CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w->engine, &ev, 1), "SURFACE_CREATED");
	}
	capture_ring(w, surface, failures);
}

/** Destroy the engine: host allocator balance 0, every fake GPU buffer released. */
static void world_close(world* w, int* failures)
{
	abyssal_engine_destroy(w->engine);
	CHECK(0 == w->allocator.live_blocks && 0u == w->allocator.live_bytes, "host allocator balance 0 after destroy");
	CHECK(0u == w->gpu->buffers_live && 0u == w->gpu->buffer_bytes_live, "every fake GPU buffer released after destroy");
	free(w->gpu);
}

static const memory_category_account* account(const world* w, memory_category category)
{
	return &(w->engine->memory.accounting.category[category]);
}

/** GPU bytes of the resources: the GPU category without the swapchain estimate (infrastructure, API v12). */
static uint64_t gpu_resources(const world* w)
{
	const memory_category_account* gpu = account(w, MEMORY_CATEGORY_GPU);
	return gpu->current - gpu->infra_current;
}

static uint32_t slot_of(const world* w, abyssal_engine_buffer buffer)
{
	uint32_t slot = UINT32_MAX;
	(void)buffer_store_find(&(w->engine->buffers), buffer, &slot);
	return slot;
}

/** Fake id of the buffer prepared by the creation traced since the last fake_gpu_clear_trace (its buffer_prepare line). */
static unsigned long prepared_id(const fake_gpu* gpu)
{
	const char* p = strstr(gpu->trace, "buffer_prepare ");
	return (NULL != p) ? strtoul(p + sizeof("buffer_prepare ") - 1u, NULL, 10) : 0ul;
}

/** Live slots of the buffer pool. */
static uint32_t live_buffers(const world* w)
{
	const resource_pool* pool = &(w->engine->buffers.pool);
	uint32_t live = 0;
	for(uint32_t i = 0; i < resource_pool_slot_count(pool); i++)
		live += (uint32_t)(0 != resource_pool_is_live(pool, i));
	return live;
}

static const renderer_buffer* backend_of(const world* w, uint32_t slot)
{
	return buffer_store_backend(&(w->engine->buffers), slot);
}

/** Simulated GPU bytes equal to expected (an unbound buffer has none: never equal). */
static int same_bytes(const unsigned char* gpu, const void* expected, size_t size)
{
	return NULL != gpu && 0 == memcmp(gpu, expected, size);
}

/** Simulated GPU bytes present and different from expected. */
static int other_bytes(const unsigned char* gpu, const void* expected, size_t size)
{
	return NULL != gpu && 0 != memcmp(gpu, expected, size);
}

static abyssal_engine_buffer_desc buffer_desc(uint64_t size, uint32_t usage, abyssal_engine_update_rate rate, const void* data)
{
	abyssal_engine_buffer_desc desc;
	memset(&desc, 0, sizeof(desc));
	desc.size = size;
	desc.usage = usage;
	desc.update_rate = rate;
	desc.initial_data = data;
	return desc;
}

/** Grow the buffer pool once (create + destroy + retire) so later failures can be compared block for block:
 *  pool capacity grown by a creation stays for reuse (released at engine destroy), like the pipeline pool. */
static void pregrow_pool(world* w);

static void frame_begin(world* w)
{
	w->now += STEP_NS;
	(void)abyssal_engine_frame_begin(w->engine, w->now, NULL, 0, NULL, 0);
}

static abyssal_engine_acquired_frame* frame_acquire(world* w)
{
	abyssal_engine_acquired_frame* frame = NULL;
	abyssal_engine_frame_skip skip = ABYSSAL_FRAME_SKIP_ERROR;
	(void)abyssal_engine_frame_acquire(w->engine, &frame, &skip);
	return (ABYSSAL_FRAME_RENDERED == skip) ? frame : NULL;
}

static abyssal_engine_status frame_end(world* w, abyssal_engine_frame_stats* stats)
{
	return abyssal_engine_frame_end(w->engine, stats, sizeof(*stats));
}

/** n frames without pass (frame_end adds the default clear pass). */
static void empty_frames(world* w, uint32_t n)
{
	uint32_t i = 0;
	for(i = 0; i < n; i++)
	{
		frame_begin(w);
		(void)frame_acquire(w);
		(void)frame_end(w, NULL);
	}
}

static void pregrow_pool(world* w)
{
	abyssal_engine_buffer b = { 0 };
	abyssal_engine_buffer_desc d = buffer_desc(4, ABYSSAL_BUFFER_USAGE_VERTEX, ABYSSAL_UPDATE_STATIC, NULL);
	(void)abyssal_engine_create_buffer(w->engine, &d, &b);
	(void)abyssal_engine_destroy_buffer(w->engine, b);
	empty_frames(w, 3);
}

/* ------------------------------------------------------------------ */
/* Tests                                                               */
/* ------------------------------------------------------------------ */

static void test_desc_validation(int* failures)
{
	world w;
	world_open(&w, 1, failures);
	const unsigned long calls = w.allocator.calls;
	abyssal_engine_buffer out = { 77 };
	abyssal_engine_buffer_desc d = buffer_desc(64, ABYSSAL_BUFFER_USAGE_VERTEX, ABYSSAL_UPDATE_STATIC, NULL);
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_create_buffer(w.engine, NULL, &out) && 0u == out.id, "NULL desc: NULL_POINTER, out zeroed");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_create_buffer(w.engine, &d, NULL), "NULL out: NULL_POINTER");
	d.size = 0;
	out.id = 77;
	CHECK(GRAPHICS_BUFFER_EXCEPTION == abyssal_engine_create_buffer(w.engine, &d, &out) && 0u == out.id, "size 0 refused, out zeroed");
	d.size = UINT64_MAX;
	CHECK(GRAPHICS_BUFFER_EXCEPTION == abyssal_engine_create_buffer(w.engine, &d, &out), "absurd size refused");
	d.size = 64;
	d.usage = 0;
	CHECK(GRAPHICS_BUFFER_EXCEPTION == abyssal_engine_create_buffer(w.engine, &d, &out), "usage 0 refused");
	d.usage = ABYSSAL_BUFFER_USAGE_ALL + 1u; /* first bit above every known usage (0x4 is UNIFORM since API v13) */
	CHECK(GRAPHICS_BUFFER_EXCEPTION == abyssal_engine_create_buffer(w.engine, &d, &out), "unknown usage bit refused");
	d.usage = ABYSSAL_BUFFER_USAGE_VERTEX;
	d.update_rate = ABYSSAL_UPDATE_RATE_COUNT;
	CHECK(GRAPHICS_BUFFER_EXCEPTION == abyssal_engine_create_buffer(w.engine, &d, &out), "update rate out of range refused");
	CHECK(calls == w.allocator.calls && w.ring_buffers == w.gpu->buffers_live, "refused descriptions allocate nothing (the ring's buffer aside)");
	CHECK(0u == live_buffers(&w), "no slot taken");

	/* Not during an acquired frame (like pipelines) */
	d.update_rate = ABYSSAL_UPDATE_STATIC;
	frame_begin(&w);
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &out) && 0u != out.id, "create allowed in the update phase");
	(void)frame_acquire(&w);
	abyssal_engine_buffer other = { 0 };
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_create_buffer(w.engine, &d, &other) && 0u == other.id, "create refused once acquired");
	(void)frame_end(&w, NULL);

	/* Stale handles */
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(w.engine, out), "destroy");
	const unsigned char byte = 1;
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_destroy_buffer(w.engine, out), "double destroy: invalid handle");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_update_buffer(w.engine, out, 0, &byte, 1), "update of a destroyed buffer");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_buffer_status(w.engine, out), "status of a destroyed buffer");
	abyssal_engine_buffer zero = { 0 };
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_buffer_status(w.engine, zero), "handle 0 invalid");
	world_close(&w, failures);
	printf("  ok buffer description validation, state rule, stale handles\n");
}

/** STATIC buffer: staged copy recorded at the head of the next rendered frame; UMA writes directly. */
static void test_static_upload(int* failures)
{
	unsigned char data[100];
	unsigned char patch[8];
	uint32_t i = 0;
	for(i = 0; i < sizeof(data); i++)
		data[i] = (unsigned char)(i * 3u + 1u);
	for(i = 0; i < sizeof(patch); i++)
		patch[i] = (unsigned char)(0xA0u + i);
	for(int uma = 0; uma < 2; uma++)
	{
		world w;
		world_open(&w, 1, failures);
		w.gpu->uma = (uint8_t)uma;
		abyssal_engine_buffer b = { 0 };
		abyssal_engine_buffer_desc d = buffer_desc(sizeof(data), ABYSSAL_BUFFER_USAGE_VERTEX, ABYSSAL_UPDATE_STATIC, data);
		d.debug_name = "static-vb";
		CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &b), "STATIC with initial data");
		CHECK(RETURN_SUCCESS == abyssal_engine_buffer_status(w.engine, b), "status READY");
		const uint32_t slot = slot_of(&w, b);
		const uint64_t logical = fake_gpu_logical_size(sizeof(data), 1u);
		CHECK(logical == gpu_resources(&w) && 0u == account(&w, MEMORY_CATEGORY_GPU)->pending,
		      "GPU category = driver size of the buffer");
		if(uma)
		{
			CHECK(0u == w.engine->buffers.upload_count && w.ring_staging == account(&w, MEMORY_CATEGORY_STAGING)->current,
			      "UMA: written directly, no staging");
			CHECK(same_bytes(fake_buffer_bytes(backend_of(&w, slot), 0), data, sizeof(data)), "UMA: contents at once");
		}
		else
		{
			CHECK(1u == w.engine->buffers.upload_count && w.ring_staging + logical == account(&w, MEMORY_CATEGORY_STAGING)->current,
			      "discrete: one pending upload, STAGING = staging driver size");
			CHECK(other_bytes(fake_buffer_bytes(backend_of(&w, slot), 0), data, sizeof(data)), "discrete: not copied before a frame");
		}
		fake_gpu_clear_trace(w.gpu);
		frame_begin(&w);
		/* Partial update in the update phase: staged too (or direct on UMA? no: STATIC updates always stage) */
		CHECK(RETURN_SUCCESS == abyssal_engine_update_buffer(w.engine, b, 16, patch, sizeof(patch)), "STATIC partial update");
		abyssal_engine_acquired_frame* frame = frame_acquire(&w);
		CHECK(NULL != frame, "frame rendered");
		CHECK(0u == w.engine->buffers.upload_count, "pending uploads taken by the acquire");
		const char* upload = strstr(w.gpu->trace, "upload ");
		const char* acquire = strstr(w.gpu->trace, "acquire");
		CHECK(NULL != upload && NULL != acquire && acquire < upload, "copies recorded after the acquire...");
		CHECK(NULL == strstr(w.gpu->trace, "pass_begin"), "...before any pass");
		CHECK((uma ? 1u : 2u) == frame_test_count(w.gpu, "upload ") && 1u == frame_test_count(w.gpu, "upload_barrier\n")
		      && (uma ? 0u : 1u) == frame_test_count(w.gpu, "upload_transfer_barrier\n") && 1u == frame_test_count(w.gpu, "upload_finish\n"),
		      "one barrier before the first copy, transfer barriers between, one final barrier");
		CHECK(NULL != strstr(w.gpu->trace, "offset=16 size=8"), "partial copy at its offset");
		(void)frame_end(&w, NULL);
		unsigned char expected[100];
		memcpy(expected, data, sizeof(data));
		memcpy(expected + 16, patch, sizeof(patch));
		CHECK(same_bytes(fake_buffer_bytes(backend_of(&w, slot), 0), expected, sizeof(expected)), "contents = initial data + patch, in order");
		CHECK(w.ring_staging < account(&w, MEMORY_CATEGORY_STAGING)->current && 0u < w.engine->retire.count, "staging kept while the frame is in flight");
		empty_frames(&w, 3);
		CHECK(w.ring_staging == account(&w, MEMORY_CATEGORY_STAGING)->current && 0u == w.engine->retire.count, "staging released by serial");
		CHECK(1u + w.ring_buffers == w.gpu->buffers_live && logical + w.ring_buffer_bytes == w.gpu->buffer_bytes_live, "only the buffer and the ring remain on the GPU");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(w.engine, b), "destroy");
		empty_frames(&w, 3);
		CHECK(0u == gpu_resources(&w) && w.ring_buffers == w.gpu->buffers_live, "GPU category 0 after the release (ring buffer aside)");
		world_close(&w, failures);
	}
	printf("  ok STATIC uploads at the head of the frame (discrete staging, UMA direct)\n");
}

/** DYNAMIC: one copy per frame slot, the written copy propagated to the others at frame_begin. */
static void test_dynamic_copies(int* failures)
{
	world w;
	world_open(&w, 1, failures);
	float init[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
	abyssal_engine_buffer b = { 0 };
	abyssal_engine_buffer_desc d = buffer_desc(sizeof(init), ABYSSAL_BUFFER_USAGE_VERTEX, ABYSSAL_UPDATE_DYNAMIC, init);
	fake_gpu_clear_trace(w.gpu);
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &b), "DYNAMIC with initial data");
	const unsigned long id = prepared_id(w.gpu);
	const uint32_t slot = slot_of(&w, b);
	const renderer_buffer* gpu = backend_of(&w, slot);
	CHECK(fake_gpu_logical_size(sizeof(init), RENDERER_FRAMES_IN_FLIGHT) == gpu_resources(&w),
	      "GPU category counts every frame copy");
	CHECK(0u == w.engine->buffers.upload_count && w.ring_staging == account(&w, MEMORY_CATEGORY_STAGING)->current, "no staging for DYNAMIC");
	uint32_t c = 0;
	for(c = 0; c < RENDERER_FRAMES_IN_FLIGHT; c++)
		CHECK(same_bytes(fake_buffer_bytes(gpu, c), init, sizeof(init)), "every copy holds the initial data");

	for(uint32_t f = 0; f < 6u; f++)
	{
		const float value = 100.0f + (float)f;
		frame_begin(&w);
		const uint32_t copy = renderer_frame_slot(w.engine->renderer);
		CHECK(RETURN_SUCCESS == abyssal_engine_update_buffer(w.engine, b, 4u * sizeof(float), &value, sizeof(value)), "DYNAMIC update");
		CHECK(value == ((const float*)fake_buffer_bytes(gpu, copy))[4], "written into the copy of this frame slot");
		CHECK(value != ((const float*)fake_buffer_bytes(gpu, (copy + 1u) % RENDERER_FRAMES_IN_FLIGHT))[4],
		      "the copy of the other slot (maybe in flight) untouched");
		abyssal_engine_acquired_frame* frame = frame_acquire(&w);
		abyssal_engine_cmd* cmd = NULL;
		fake_gpu_clear_trace(w.gpu);
		CHECK(NULL != frame && RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd), "pass");
		const uint64_t offset = 0;
		abyssal_engine_cmd_bind_vertex_buffers(cmd, 0, 1, &b, &offset);
		/* Offset of the bound copy: copy * 256 (fake stride) */
		char expected[64];
		snprintf(expected, sizeof(expected), "bind_vertex first=0 %lu@%u\n", id, (unsigned)(copy * 256u));
		CHECK(NULL != strstr(w.gpu->trace, expected), "bind selects the copy of this frame slot");
		CHECK(RETURN_SUCCESS == abyssal_engine_pass_end(cmd), "pass_end");
		CHECK(RETURN_SUCCESS == frame_end(&w, NULL), "frame_end");
		/* Next frame_begin: the other copy catches up */
		frame_begin(&w);
		for(c = 0; c < RENDERER_FRAMES_IN_FLIGHT; c++)
			CHECK(value == ((const float*)fake_buffer_bytes(gpu, c))[4], "copies equal after the next frame_begin");
		CHECK(2.0f == ((const float*)fake_buffer_bytes(gpu, 0))[1] && 8.0f == ((const float*)fake_buffer_bytes(gpu, 1))[7],
		      "bytes outside the written range unchanged");
		(void)frame_acquire(&w);
		(void)frame_end(&w, NULL);
	}
	empty_frames(&w, 3);
	CHECK(NULL == w.engine->buffers.dirty_head, "no dirty DYNAMIC buffer once every copy caught up");
	world_close(&w, failures);
	printf("  ok DYNAMIC frame copies (write, bind, propagation)\n");
}

/** Update rules: state, ranges, NULL data, DYNAMIC only in UPDATING / ACQUIRED. */
static void test_update_rules(int* failures)
{
	world w;
	world_open(&w, 1, failures);
	unsigned char bytes[32] = { 0 };
	abyssal_engine_buffer s = { 0 }, dyn = { 0 };
	abyssal_engine_buffer_desc d = buffer_desc(32, ABYSSAL_BUFFER_USAGE_VERTEX, ABYSSAL_UPDATE_STATIC, NULL);
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &s), "STATIC without data");
	CHECK(0u == w.engine->buffers.upload_count, "no upload without data");
	d.update_rate = ABYSSAL_UPDATE_DYNAMIC;
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &dyn), "DYNAMIC without data");
	CHECK(0 == fake_buffer_bytes(backend_of(&w, slot_of(&w, dyn)), 1)[31], "DYNAMIC without data is zero");

	CHECK(RETURN_SUCCESS == abyssal_engine_update_buffer(w.engine, s, 0, bytes, 32), "STATIC update while IDLE");
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_update_buffer(w.engine, dyn, 0, bytes, 4), "DYNAMIC update while IDLE refused");
	CHECK(GRAPHICS_BUFFER_EXCEPTION == abyssal_engine_update_buffer(w.engine, s, 0, bytes, 0), "size 0 refused");
	CHECK(GRAPHICS_BUFFER_EXCEPTION == abyssal_engine_update_buffer(w.engine, s, 1, bytes, 32), "past the end refused");
	CHECK(GRAPHICS_BUFFER_EXCEPTION == abyssal_engine_update_buffer(w.engine, s, UINT64_MAX, bytes, 2), "overflowing range refused");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_update_buffer(w.engine, s, 0, NULL, 4), "NULL data refused");
	CHECK(1u == w.engine->buffers.upload_count, "refused updates stage nothing");
	frame_begin(&w);
	CHECK(RETURN_SUCCESS == abyssal_engine_update_buffer(w.engine, dyn, 28, bytes, 4), "DYNAMIC update in UPDATING");
	abyssal_engine_acquired_frame* frame = frame_acquire(&w);
	CHECK(RETURN_SUCCESS == abyssal_engine_update_buffer(w.engine, dyn, 0, bytes, 4), "DYNAMIC update in ACQUIRED");
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_update_buffer(w.engine, s, 0, bytes, 4), "STATIC update once acquired refused");
	abyssal_engine_cmd* cmd = NULL;
	CHECK(NULL != frame && RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd), "pass");
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_update_buffer(w.engine, dyn, 0, bytes, 4), "DYNAMIC update inside a pass refused");
	(void)abyssal_engine_pass_end(cmd);
	(void)frame_end(&w, NULL);
	world_close(&w, failures);
	printf("  ok update rules (ranges, NULL, frame phases)\n");
}

/** Buffers created before the device: CPU copy, GPU part created with the surface; failure -> FAILED. */
static void test_pending_device(int* failures)
{
	world w;
	world_open(&w, 0, failures);
	unsigned char data[40];
	for(uint32_t i = 0; i < sizeof(data); i++)
		data[i] = (unsigned char)(200u - i);
	abyssal_engine_buffer a = { 0 }, f = { 0 }, dyn = { 0 };
	abyssal_engine_buffer_desc d = buffer_desc(sizeof(data), ABYSSAL_BUFFER_USAGE_VERTEX | ABYSSAL_BUFFER_USAGE_INDEX, ABYSSAL_UPDATE_STATIC, data);
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &a), "STATIC before the device");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &f), "second STATIC before the device");
	d.update_rate = ABYSSAL_UPDATE_DYNAMIC;
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &dyn), "DYNAMIC before the device");
	/* API v12: without device each one reserves size x copies in the GPU category (no driver size yet) */
	CHECK(3u == w.engine->buffers.pending_device && 4u * sizeof(data) == gpu_resources(&w) && 0u == w.gpu->buffers_live,
	      "three PENDING_DEVICE buffers, no GPU memory, estimates reserved");
	const unsigned char patch = 0x55;
	CHECK(RETURN_SUCCESS == abyssal_engine_update_buffer(w.engine, a, 3, &patch, 1), "update kept in the CPU copy");
	/* The second STATIC fails on the device (driver out of memory on its bind) */
	w.gpu->fail_buffer_binds = 1;
	w.gpu->fail_buffer_binds_after = 2; /* a, then the staging of a, then f */
	w.gpu->log_errors = 0;
	abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 64);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &ev, 1), "SURFACE_CREATED");
	CHECK(0u == w.engine->buffers.pending_device, "no buffer left PENDING_DEVICE");
	CHECK(RETURN_SUCCESS == abyssal_engine_buffer_status(w.engine, a), "first READY");
	CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == abyssal_engine_buffer_status(w.engine, f), "second FAILED with the driver status");
	CHECK(RETURN_SUCCESS == abyssal_engine_buffer_status(w.engine, dyn), "DYNAMIC READY");
	CHECK(2u == w.gpu->log_errors && NULL != strstr(w.gpu->last_log, "creation on the device failed"),
	      "ERROR logs: the driver error, then the buffer left FAILED");
	CHECK(1u == account(&w, MEMORY_CATEGORY_GPU)->failures, "failure counted in the GPU category");
	const unsigned char* dyn_bytes = fake_buffer_bytes(backend_of(&w, slot_of(&w, dyn)), 1);
	CHECK(NULL != dyn_bytes && 0 == memcmp(dyn_bytes, data, sizeof(data)), "DYNAMIC copies filled from the CPU copy");
	empty_frames(&w, 1);
	unsigned char expected[40];
	memcpy(expected, data, sizeof(data));
	expected[3] = patch;
	CHECK(same_bytes(fake_buffer_bytes(backend_of(&w, slot_of(&w, a)), 0), expected, sizeof(expected)), "STATIC uploaded from the CPU copy");
	/* The FAILED buffer: binding it is a command error, destroying it works */
	frame_begin(&w);
	abyssal_engine_acquired_frame* frame = frame_acquire(&w);
	abyssal_engine_cmd* cmd = NULL;
	abyssal_engine_frame_stats stats;
	CHECK(NULL != frame && RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd), "pass");
	const uint64_t zero = 0;
	abyssal_engine_cmd_bind_vertex_buffers(cmd, 0, 1, &f, &zero);
	CHECK(GRAPHICS_BUFFER_UNREADY_EXCEPTION == abyssal_engine_pass_end(cmd), "binding a FAILED buffer: UNREADY");
	CHECK(GRAPHICS_BUFFER_UNREADY_EXCEPTION == frame_end(&w, &stats) && 0u == stats.command_error_index, "frame error, index 0");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(w.engine, f), "destroy the FAILED buffer");
	world_close(&w, failures);
	printf("  ok buffers created before the device (CPU copy, creation with the surface, FAILED state)\n");
}

/** Every host allocation and every GPU call of a creation fails once: nothing changes. */
static void test_failure_injection(int* failures)
{
	unsigned char data[64] = { 9 };
	unsigned runs = 0, failed_runs = 0;
	for(int rate = 0; rate < 2; rate++)
	{
		for(unsigned long k = 1; k < 200u; k++)
		{
			world w;
			world_open(&w, 1, failures);
			abyssal_engine_buffer keep = { 0 };
			abyssal_engine_buffer_desc d = buffer_desc(sizeof(data), ABYSSAL_BUFFER_USAGE_VERTEX, (abyssal_engine_update_rate)rate, data);
			d.debug_name = "injected";
			pregrow_pool(&w);
			const long blocks = w.allocator.live_blocks;
			const memory_category_account gpu = *account(&w, MEMORY_CATEGORY_GPU);
			const memory_category_account staging = *account(&w, MEMORY_CATEGORY_STAGING);
			w.allocator.fail_at = w.allocator.calls + k;
			abyssal_engine_buffer b = { 99 };
			const abyssal_engine_status status = abyssal_engine_create_buffer(w.engine, &d, &b);
			w.allocator.fail_at = 0;
			runs++;
			if(RETURN_SUCCESS == status)
			{
				world_close(&w, failures);
				break;
			}
			failed_runs++;
			CHECK(MEMORY_ALLOCATION_EXCEPTION == status && 0u == b.id, "host failure: MEMORY_ALLOCATION, out zeroed");
			CHECK(blocks == w.allocator.live_blocks, "host failure: every host block given back");
			CHECK(gpu.current == account(&w, MEMORY_CATEGORY_GPU)->current && 0u == account(&w, MEMORY_CATEGORY_GPU)->pending
			      && staging.current == account(&w, MEMORY_CATEGORY_STAGING)->current && 0u == account(&w, MEMORY_CATEGORY_STAGING)->pending,
			      "host failure: accounting unchanged");
			CHECK(w.ring_buffers == w.gpu->buffers_live && 0u == w.engine->buffers.upload_count && 0u == live_buffers(&w),
			      "host failure: no GPU buffer, no upload, no slot");
			CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &keep), "next creation succeeds");
			world_close(&w, failures);
		}
	}
	/* GPU: prepare, bind of the buffer, bind of the staging buffer */
	for(int point = 0; point < 3; point++)
	{
		world w;
		world_open(&w, 1, failures);
		abyssal_engine_buffer_desc d = buffer_desc(sizeof(data), ABYSSAL_BUFFER_USAGE_VERTEX, ABYSSAL_UPDATE_STATIC, data);
		pregrow_pool(&w);
		const long blocks = w.allocator.live_blocks;
		if(0 == point)
			w.gpu->fail_buffer_prepares = 1;
		else
		{
			w.gpu->fail_buffer_binds = 1;
			w.gpu->fail_buffer_binds_after = (uint32_t)(point - 1);
		}
		abyssal_engine_buffer b = { 99 };
		CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == abyssal_engine_create_buffer(w.engine, &d, &b) && 0u == b.id,
		      "GPU failure: GPU_OUT_OF_MEMORY, out zeroed");
		CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == abyssal_engine_last_error(w.engine).code, "last_error set");
		CHECK(blocks == w.allocator.live_blocks && w.ring_buffers == w.gpu->buffers_live && w.ring_buffer_bytes == w.gpu->buffer_bytes_live,
		      "GPU failure: nothing kept (host or GPU)");
		CHECK(0u == gpu_resources(&w) && 0u == account(&w, MEMORY_CATEGORY_GPU)->pending
		      && w.ring_staging == account(&w, MEMORY_CATEGORY_STAGING)->current && 0u == account(&w, MEMORY_CATEGORY_STAGING)->pending,
		      "GPU failure: accounting back to the ring baseline");
		const memory_category failed = (2 == point) ? MEMORY_CATEGORY_STAGING : MEMORY_CATEGORY_GPU;
		CHECK(1u == account(&w, failed)->failures, "failure counted in its category");
		CHECK(0u == live_buffers(&w) && 0u == w.engine->buffers.upload_count, "no slot, no upload");
		/* Same through the backend seam hook (renderer_test_fail_gpu_allocations) */
		renderer_test_fail_gpu_allocations(w.engine->renderer, 1);
		CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == abyssal_engine_create_buffer(w.engine, &d, &b), "seam hook: GPU_OUT_OF_MEMORY");
		CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &b), "then succeeds");
		world_close(&w, failures);
	}
	CHECK(0u < failed_runs, "host failures were injected");
	printf("  ok failure injection (%u creations, %u with a failed host allocation; GPU prepare / bind / staging bind)\n", runs, failed_runs);
}

/** Destroy: in flight (deferred), with a pending upload (dropped at once), inside a pass. */
static void test_destroy(int* failures)
{
	world w;
	world_open(&w, 1, failures);
	float verts[8] = { 0 };
	abyssal_engine_buffer b = { 0 }, pending = { 0 };
	abyssal_engine_buffer_desc d = buffer_desc(sizeof(verts), ABYSSAL_BUFFER_USAGE_VERTEX, ABYSSAL_UPDATE_STATIC, verts);
	fake_gpu_clear_trace(w.gpu);
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &b), "buffer");
	char release[32];
	snprintf(release, sizeof(release), "buffer_release %lu\n", prepared_id(w.gpu));
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &pending), "buffer with a pending upload");
	CHECK(2u == w.engine->buffers.upload_count, "two pending uploads");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(w.engine, pending), "destroy before any frame");
	CHECK(1u == w.engine->buffers.upload_count && w.ring_staging + fake_gpu_logical_size(sizeof(verts), 1u) == account(&w, MEMORY_CATEGORY_STAGING)->current,
	      "its staged upload dropped at once (never recorded)");
	CHECK(3u + w.ring_buffers == w.gpu->buffers_live && 1u == w.engine->retire.count, "its GPU buffer deferred (a READY buffer is always retired by serial)");

	/* Draw it, destroy after the submit: deferred */
	w.gpu->hold_fences = 1;
	frame_begin(&w);
	abyssal_engine_acquired_frame* frame = frame_acquire(&w);
	abyssal_engine_cmd* cmd = NULL;
	CHECK(NULL != frame && RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd), "pass");
	const uint64_t zero = 0;
	abyssal_engine_cmd_bind_pipeline(cmd, w.attr);
	abyssal_engine_cmd_bind_vertex_buffers(cmd, 0, 1, &b, &zero);
	abyssal_engine_cmd_draw(cmd, 4, 1, 0, 0);
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_end(cmd), "draw with the vertex buffer");
	CHECK(RETURN_SUCCESS == frame_end(&w, NULL), "submitted");
	const uint32_t slot = slot_of(&w, b);
	/* Fake ids: the ring 1 (world_open), then b, its staging, pending, its staging: release checked by the id of b */
	fake_gpu_clear_trace(w.gpu);
	const unsigned long hook_calls = w.allocator.calls;
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(w.engine, b), "destroy in flight");
	CHECK(hook_calls == w.allocator.calls, "destroy allocates nothing");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_buffer_status(w.engine, b), "handle stale at once");
	CHECK(NULL == strstr(w.gpu->trace, release) && 0u < w.engine->retire.count && NULL != backend_of(&w, slot),
	      "GPU buffer kept while its frame is in flight");
	w.gpu->hold_fences = 0;
	empty_frames(&w, 3);
	CHECK(NULL != strstr(w.gpu->trace, release) && 0u == w.engine->retire.count, "released once its serial completed");
	CHECK(0u == gpu_resources(&w) && w.ring_staging == account(&w, MEMORY_CATEGORY_STAGING)->current
	      && w.ring_buffers == w.gpu->buffers_live, "GPU and STAGING back to the ring baseline");

	/* Destroy inside the pass between bind and draw: the draw is refused (destroyed binding) */
	abyssal_engine_buffer c = { 0 };
	d.initial_data = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &c), "buffer c");
	frame_begin(&w);
	frame = frame_acquire(&w);
	abyssal_engine_frame_stats stats;
	CHECK(NULL != frame && RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd), "pass");
	abyssal_engine_cmd_bind_pipeline(cmd, w.attr);
	abyssal_engine_cmd_bind_vertex_buffers(cmd, 0, 1, &c, &zero);
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(w.engine, c), "destroy inside the pass");
	abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_pass_end(cmd), "draw after the destroy: invalid handle");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == frame_end(&w, &stats) && 2u == stats.command_error_index, "error index 2");
	empty_frames(&w, 3);
	CHECK(w.ring_buffers == w.gpu->buffers_live && 0u == w.engine->retire.count, "released later (ring buffer aside)");
	world_close(&w, failures);
	printf("  ok destroy (pending upload dropped, deferred in flight, inside a pass)\n");
}

/** Frames without an image submit pending uploads alone; a failed begin keeps them pending. */
static void test_upload_alone(int* failures)
{
	world w;
	world_open(&w, 1, failures);
	unsigned char data[16] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };
	abyssal_engine_buffer b = { 0 };
	abyssal_engine_buffer_desc d = buffer_desc(sizeof(data), ABYSSAL_BUFFER_USAGE_INDEX, ABYSSAL_UPDATE_STATIC, data);
	abyssal_engine_event minimize = frame_test_event(ABYSSAL_EV_SURFACE_RESIZED, 0, 0);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &minimize, 1), "minimized");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &b), "buffer while minimized");
	/* First: the upload command buffer cannot begin -> frame error, upload kept */
	w.gpu->upload_begin_error = GRAPHICS_RENDER_EXCEPTION;
	abyssal_engine_frame_stats stats;
	frame_begin(&w);
	CHECK(NULL == frame_acquire(&w), "no image while minimized");
	CHECK(GRAPHICS_RENDER_EXCEPTION == frame_end(&w, &stats), "upload begin failure reported by frame_end");
	CHECK(1u == w.engine->buffers.upload_count && 0u == w.gpu->upload_submits, "upload still pending");
	frame_begin(&w);
	const uint64_t serial = w.engine->serials.recording;
	(void)frame_acquire(&w);
	CHECK(RETURN_SUCCESS == frame_end(&w, &stats) && 0u == stats.rendered, "skipped frame succeeds");
	CHECK(1u == w.gpu->upload_submits && 0u == w.engine->buffers.upload_count, "upload submitted alone");
	CHECK(serial == w.engine->serials.submitted, "the upload submit counts as a submit of this frame serial");
	CHECK(same_bytes(fake_buffer_bytes(backend_of(&w, slot_of(&w, b)), 0), data, sizeof(data)), "contents copied");
	empty_frames(&w, 4);
	CHECK(w.ring_staging == account(&w, MEMORY_CATEGORY_STAGING)->current && 0u == w.engine->retire.count, "staging retired by serial while minimized");
	CHECK(1u == w.gpu->upload_submits, "no submit without pending uploads");
	world_close(&w, failures);
	printf("  ok uploads submitted alone on frames without an image\n");
}

/* --- Encoder validation table ------------------------------------- */

enum { OP_BINDP, OP_BINDV, OP_BINDV2, OP_BINDI, OP_DRAW, OP_DRAWI };
enum { PIPE_NONE, PIPE_PLAIN, PIPE_ATTR, PIPE_INST };
/* Buffers: V 64 B vertex (8 vec2), I 12 B index, D 32 B DYNAMIC vertex (2 vec4), B 64 B vertex|index, S stale, F failed */
enum { BUF_V, BUF_I, BUF_D, BUF_B, BUF_S, BUF_F, BUF_COUNT };

typedef struct op
{
	int kind;
	uint32_t a, b, c, d, e;
} op;

#define BINDP(p)               { OP_BINDP, p, 0, 0, 0, 0 }
#define BINDV(first, buf, off) { OP_BINDV, first, buf, off, 0, 0 }
#define BINDV0(count)          { OP_BINDV, 0, BUF_V, 0, 1, count }
#define BINDV2(b0, b1)         { OP_BINDV2, b0, b1, 0, 0, 0 }
#define BINDI(buf, off, type)  { OP_BINDI, buf, off, type, 0, 0 }
#define DRAW(vc, ic, fv, fi)   { OP_DRAW, vc, ic, fv, fi, 0 }
#define DRAWI(ic, n, fi, finst) { OP_DRAWI, ic, n, fi, finst, 0 }

typedef struct encoder_case
{
	const char* name;
	op ops[6];
	uint32_t op_count;
	abyssal_engine_status expected;
	uint32_t error_index;
	uint32_t lines;   /**< Backend lines recorded between pass_begin and pass_end. */
} encoder_case;

static void run_op(world* w, abyssal_engine_cmd* cmd, const op* o, const abyssal_engine_buffer* buffers)
{
	const abyssal_engine_graphics_pipeline pipes[4] = { { 0 }, w->plain, w->attr, w->inst };
	switch(o->kind)
	{
	case OP_BINDP:
		abyssal_engine_cmd_bind_pipeline(cmd, pipes[o->a]);
		break;
	case OP_BINDV:
	{
		const uint64_t offset = o->c;
		/* d = 1: explicit count e (0 tests the count rule) */
		abyssal_engine_cmd_bind_vertex_buffers(cmd, o->a, (1u == o->d) ? o->e : 1u, &(buffers[o->b]), &offset);
		break;
	}
	case OP_BINDV2:
	{
		const abyssal_engine_buffer two[2] = { buffers[o->a], buffers[o->b] };
		const uint64_t offsets[2] = { 0, 0 };
		abyssal_engine_cmd_bind_vertex_buffers(cmd, 0, 2, two, offsets);
		break;
	}
	case OP_BINDI:
		abyssal_engine_cmd_bind_index_buffer(cmd, buffers[o->a], o->b, (abyssal_engine_index_type)o->c);
		break;
	case OP_DRAW:
		abyssal_engine_cmd_draw(cmd, o->a, o->b, o->c, o->d);
		break;
	default:
		abyssal_engine_cmd_draw_indexed(cmd, o->a, o->b, o->c, 0, o->d);
		break;
	}
}

static void test_encoder_validation(int* failures)
{
	const uint32_t U16 = ABYSSAL_INDEX_TYPE_UINT16, U32 = ABYSSAL_INDEX_TYPE_UINT32;
	const encoder_case cases[] = {
		{ "valid indexed quad",              { BINDP(PIPE_ATTR), BINDV(0, BUF_V, 0), BINDI(BUF_I, 0, U16), DRAWI(6, 1, 0, 0) }, 4, RETURN_SUCCESS, 0, 4 },
		{ "attributes without vertex buffer", { BINDP(PIPE_ATTR), DRAW(3, 1, 0, 0) }, 2, GRAPHICS_VERTEX_BINDING_EXCEPTION, 1, 1 },
		{ "plain pipeline needs no buffer",  { BINDP(PIPE_PLAIN), DRAW(3, 1, 0, 0) }, 2, RETURN_SUCCESS, 0, 2 },
		{ "bind count 0",                    { BINDV0(0) }, 1, GRAPHICS_VERTEX_BINDING_EXCEPTION, 0, 0 },
		{ "bind count past the limit",       { BINDV0(ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS + 1u) }, 1, GRAPHICS_VERTEX_BINDING_EXCEPTION, 0, 0 },
		{ "first binding at the limit",      { BINDV(ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS, BUF_V, 0) }, 1, GRAPHICS_VERTEX_BINDING_EXCEPTION, 0, 0 },
		{ "last binding valid",              { BINDV(ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS - 1u, BUF_V, 0) }, 1, RETURN_SUCCESS, 0, 1 },
		{ "stale vertex buffer",             { BINDV(0, BUF_S, 0) }, 1, RESOURCE_INVALID_HANDLE_EXCEPTION, 0, 0 },
		{ "FAILED vertex buffer",            { BINDV(0, BUF_F, 0) }, 1, GRAPHICS_BUFFER_UNREADY_EXCEPTION, 0, 0 },
		{ "index-only buffer as vertex",     { BINDV(0, BUF_I, 0) }, 1, GRAPHICS_VERTEX_BINDING_EXCEPTION, 0, 0 },
		{ "vertex offset at the end",        { BINDV(0, BUF_V, 64) }, 1, GRAPHICS_VERTEX_BINDING_EXCEPTION, 0, 0 },
		{ "draw 8 vertices of 8",            { BINDP(PIPE_ATTR), BINDV(0, BUF_V, 0), DRAW(8, 1, 0, 0) }, 3, RETURN_SUCCESS, 0, 3 },
		{ "draw 9 vertices of 8",            { BINDP(PIPE_ATTR), BINDV(0, BUF_V, 0), DRAW(9, 1, 0, 0) }, 3, GRAPHICS_VERTEX_BINDING_EXCEPTION, 2, 2 },
		{ "first vertex past the end",       { BINDP(PIPE_ATTR), BINDV(0, BUF_V, 0), DRAW(1, 1, 8, 0) }, 3, GRAPHICS_VERTEX_BINDING_EXCEPTION, 2, 2 },
		{ "offset 8: 7 vertices fit",        { BINDP(PIPE_ATTR), BINDV(0, BUF_V, 8), DRAW(7, 1, 0, 0) }, 3, RETURN_SUCCESS, 0, 3 },
		{ "offset 8: 8 vertices do not",     { BINDP(PIPE_ATTR), BINDV(0, BUF_V, 8), DRAW(8, 1, 0, 0) }, 3, GRAPHICS_VERTEX_BINDING_EXCEPTION, 2, 2 },
		{ "offset 60: attribute overflows",  { BINDP(PIPE_ATTR), BINDV(0, BUF_V, 60), DRAW(1, 1, 0, 0) }, 3, GRAPHICS_VERTEX_BINDING_EXCEPTION, 2, 2 },
		{ "wrong binding number",            { BINDP(PIPE_ATTR), BINDV(1, BUF_V, 0), DRAW(3, 1, 0, 0) }, 3, GRAPHICS_VERTEX_BINDING_EXCEPTION, 2, 2 },
		{ "indexed draw without index",      { BINDP(PIPE_ATTR), BINDV(0, BUF_V, 0), DRAWI(3, 1, 0, 0) }, 3, GRAPHICS_VERTEX_BINDING_EXCEPTION, 2, 2 },
		{ "indexed draw without pipeline",   { BINDI(BUF_I, 0, U16), DRAWI(3, 1, 0, 0) }, 2, GRAPHICS_COMMAND_EXCEPTION, 1, 1 },
		{ "indexed draw count 0 is valid",   { BINDP(PIPE_ATTR), DRAWI(0, 1, 0, 0) }, 2, RETURN_SUCCESS, 0, 1 },
		{ "vertex-only buffer as index",     { BINDI(BUF_V, 0, U16) }, 1, GRAPHICS_VERTEX_BINDING_EXCEPTION, 0, 0 },
		{ "stale index buffer",              { BINDI(BUF_S, 0, U16) }, 1, RESOURCE_INVALID_HANDLE_EXCEPTION, 0, 0 },
		{ "index offset not aligned (u16)",  { BINDI(BUF_I, 1, U16) }, 1, GRAPHICS_VERTEX_BINDING_EXCEPTION, 0, 0 },
		{ "index offset not aligned (u32)",  { BINDI(BUF_I, 2, U32) }, 1, GRAPHICS_VERTEX_BINDING_EXCEPTION, 0, 0 },
		{ "index offset at the end",         { BINDI(BUF_I, 12, U16) }, 1, GRAPHICS_VERTEX_BINDING_EXCEPTION, 0, 0 },
		{ "index type out of range",         { BINDI(BUF_I, 0, ABYSSAL_INDEX_TYPE_COUNT) }, 1, GRAPHICS_VERTEX_BINDING_EXCEPTION, 0, 0 },
		{ "7 u16 indices of 6",              { BINDP(PIPE_ATTR), BINDV(0, BUF_V, 0), BINDI(BUF_I, 0, U16), DRAWI(7, 1, 0, 0) }, 4, GRAPHICS_VERTEX_BINDING_EXCEPTION, 3, 3 },
		{ "first index 1 + 6 of 6",          { BINDP(PIPE_ATTR), BINDV(0, BUF_V, 0), BINDI(BUF_I, 0, U16), DRAWI(6, 1, 1, 0) }, 4, GRAPHICS_VERTEX_BINDING_EXCEPTION, 3, 3 },
		{ "3 u32 indices of 3",              { BINDP(PIPE_ATTR), BINDV(0, BUF_V, 0), BINDI(BUF_I, 0, U32), DRAWI(3, 1, 0, 0) }, 4, RETURN_SUCCESS, 0, 4 },
		{ "u32 at offset 4: 3 of 2",         { BINDP(PIPE_ATTR), BINDV(0, BUF_V, 0), BINDI(BUF_I, 4, U32), DRAWI(3, 1, 0, 0) }, 4, GRAPHICS_VERTEX_BINDING_EXCEPTION, 3, 3 },
		{ "vertex|index buffer both ways",   { BINDP(PIPE_ATTR), BINDV(0, BUF_B, 0), BINDI(BUF_B, 32, U16), DRAWI(16, 1, 0, 0) }, 4, RETURN_SUCCESS, 0, 4 },
		{ "vertex|index: 17 of 16",          { BINDP(PIPE_ATTR), BINDV(0, BUF_B, 0), BINDI(BUF_B, 32, U16), DRAWI(17, 1, 0, 0) }, 4, GRAPHICS_VERTEX_BINDING_EXCEPTION, 3, 3 },
		{ "instanced: 2 instances of 2",     { BINDP(PIPE_INST), BINDV2(BUF_V, BUF_D), DRAW(3, 2, 0, 0) }, 3, RETURN_SUCCESS, 0, 3 },
		{ "instanced: 3 instances of 2",     { BINDP(PIPE_INST), BINDV2(BUF_V, BUF_D), DRAW(3, 3, 0, 0) }, 3, GRAPHICS_VERTEX_BINDING_EXCEPTION, 2, 2 },
		{ "instanced: first instance 2",     { BINDP(PIPE_INST), BINDV2(BUF_V, BUF_D), DRAW(3, 1, 0, 2) }, 3, GRAPHICS_VERTEX_BINDING_EXCEPTION, 2, 2 },
		{ "instanced indexed: 2 of 2",       { BINDP(PIPE_INST), BINDV2(BUF_V, BUF_D), BINDI(BUF_I, 0, U16), DRAWI(6, 2, 0, 0) }, 4, RETURN_SUCCESS, 0, 4 },
		{ "instanced indexed: 3 of 2",       { BINDP(PIPE_INST), BINDV2(BUF_V, BUF_D), BINDI(BUF_I, 0, U16), DRAWI(6, 3, 0, 0) }, 4, GRAPHICS_VERTEX_BINDING_EXCEPTION, 3, 3 },
		{ "instance binding missing",        { BINDP(PIPE_INST), BINDV(0, BUF_V, 0), DRAW(3, 1, 0, 0) }, 3, GRAPHICS_VERTEX_BINDING_EXCEPTION, 2, 2 },
		{ "one bad binding: none recorded",  { BINDP(PIPE_INST), BINDV2(BUF_V, BUF_I), DRAW(3, 1, 0, 0) }, 3, GRAPHICS_VERTEX_BINDING_EXCEPTION, 1, 1 },
		{ "first error wins",                { BINDV0(0), BINDP(PIPE_ATTR), BINDV(0, BUF_V, 0), DRAW(3, 1, 0, 0), BINDI(BUF_S, 0, U16) }, 5,
		                                       GRAPHICS_VERTEX_BINDING_EXCEPTION, 0, 0 },
	};
	const size_t count = sizeof(cases) / sizeof(cases[0]);
	world w;
	world_open(&w, 0, failures);
	abyssal_engine_buffer buffers[BUF_COUNT];
	memset(buffers, 0, sizeof(buffers));
	abyssal_engine_buffer_desc d = buffer_desc(64, ABYSSAL_BUFFER_USAGE_VERTEX, ABYSSAL_UPDATE_STATIC, NULL);
	/* F is created before the device and fails there (first bind refused) */
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &(buffers[BUF_F])), "buffer F");
	w.gpu->fail_buffer_binds = 1;
	abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 64);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &ev, 1), "surface");
	CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == abyssal_engine_buffer_status(w.engine, buffers[BUF_F]), "F FAILED");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &(buffers[BUF_V])), "buffer V");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &(buffers[BUF_S])), "buffer S");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(w.engine, buffers[BUF_S]), "S destroyed (stale)");
	d.usage = ABYSSAL_BUFFER_USAGE_VERTEX | ABYSSAL_BUFFER_USAGE_INDEX;
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &(buffers[BUF_B])), "buffer B");
	d.size = 12;
	d.usage = ABYSSAL_BUFFER_USAGE_INDEX;
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &(buffers[BUF_I])), "buffer I");
	d.size = 32;
	d.usage = ABYSSAL_BUFFER_USAGE_VERTEX;
	d.update_rate = ABYSSAL_UPDATE_DYNAMIC;
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &(buffers[BUF_D])), "buffer D");

	for(size_t k = 0; k < count; k++)
	{
		const encoder_case* c = &(cases[k]);
		abyssal_engine_cmd* cmd = NULL;
		abyssal_engine_frame_stats stats;
		char msg[160];
		frame_begin(&w);
		abyssal_engine_acquired_frame* frame = frame_acquire(&w);
		fake_gpu_clear_trace(w.gpu);
		CHECK(NULL != frame && RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd), "pass_begin");
		const size_t after_begin = w.gpu->trace_length;
		for(uint32_t i = 0; i < c->op_count; i++)
			run_op(&w, cmd, &(c->ops[i]), buffers);
		const abyssal_engine_status pass_status = abyssal_engine_pass_end(cmd);
		const abyssal_engine_status frame_status = frame_end(&w, &stats);
		snprintf(msg, sizeof(msg), "%s: pass_end and frame_end status", c->name);
		CHECK(c->expected == pass_status && c->expected == frame_status, msg);
		snprintf(msg, sizeof(msg), "%s: stats error, index, commands", c->name);
		CHECK(c->expected == stats.command_error && c->op_count == stats.commands
		      && (RETURN_SUCCESS == c->expected ? 0u : c->error_index) == stats.command_error_index, msg);
		const char* recorded = w.gpu->trace + after_begin;
		const char* end = strstr(recorded, "pass_end\n");
		uint32_t lines = 0;
		for(const char* p = recorded; NULL != end && p < end; p++)
			lines += ('\n' == *p);
		snprintf(msg, sizeof(msg), "%s: %u backend lines recorded (got %u)", c->name, c->lines, lines);
		CHECK(c->lines == lines, msg);
	}

	/* Bindings do not survive the pass */
	{
		abyssal_engine_cmd* cmd = NULL;
		abyssal_engine_frame_stats stats;
		const uint64_t zero = 0;
		frame_begin(&w);
		abyssal_engine_acquired_frame* frame = frame_acquire(&w);
		CHECK(NULL != frame && RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd), "pass 1");
		abyssal_engine_cmd_bind_vertex_buffers(cmd, 0, 1, &(buffers[BUF_V]), &zero);
		abyssal_engine_cmd_bind_index_buffer(cmd, buffers[BUF_I], 0, ABYSSAL_INDEX_TYPE_UINT16);
		CHECK(RETURN_SUCCESS == abyssal_engine_pass_end(cmd), "pass 1 ends");
		CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd), "pass 2");
		abyssal_engine_cmd_bind_pipeline(cmd, w.attr);
		abyssal_engine_cmd_draw_indexed(cmd, 3, 1, 0, 0, 0);
		CHECK(GRAPHICS_VERTEX_BINDING_EXCEPTION == abyssal_engine_pass_end(cmd), "pass 2: bindings of pass 1 forgotten");
		(void)frame_end(&w, &stats);
	}
	world_close(&w, failures);
	printf("  ok encoder validation of bindings and draws (%u cases, first error wins)\n", (unsigned)count);
}

/* --- Zero allocation in steady state ------------------------------ */

typedef struct quad_app
{
	abyssal_engine_graphics_pipeline pipeline;
	abyssal_engine_buffer vertices, indices;
	uint32_t frames;
	abyssal_engine_status update_status;
} quad_app;

static void quad_update(void* user, abyssal_engine* engine, const abyssal_engine_step_info* info)
{
	quad_app* q = (quad_app*)user;
	(void)info;
	const float x = (float)q->frames;
	const abyssal_engine_status status = abyssal_engine_update_buffer(engine, q->vertices, 0, &x, sizeof(x));
	if(RETURN_SUCCESS != status)
		q->update_status = status;
}

static void quad_draw(quad_app* q, abyssal_engine_acquired_frame* frame)
{
	abyssal_engine_cmd* cmd = NULL;
	const uint64_t zero = 0;
	if(RETURN_SUCCESS != abyssal_engine_pass_begin(frame, NULL, &cmd))
		return;
	abyssal_engine_cmd_bind_pipeline(cmd, q->pipeline);
	abyssal_engine_cmd_bind_vertex_buffers(cmd, 0, 1, &(q->vertices), &zero);
	abyssal_engine_cmd_bind_index_buffer(cmd, q->indices, 0, ABYSSAL_INDEX_TYPE_UINT16);
	abyssal_engine_cmd_draw_indexed(cmd, 6, 1, 0, 0, 0);
	(void)abyssal_engine_pass_end(cmd);
	q->frames++;
}

static void quad_render(void* user, abyssal_engine* engine, abyssal_engine_acquired_frame* frame, float alpha)
{
	(void)engine;
	(void)alpha;
	quad_draw((quad_app*)user, frame);
}

static void test_zero_allocation(int* failures)
{
	for(int mode = 0; mode < 2; mode++)
	{
		world w;
		quad_app q;
		abyssal_engine_app app;
		memset(&q, 0, sizeof(q));
		memset(&app, 0, sizeof(app));
		app.user = &q;
		app.update = quad_update;
		app.render = quad_render;
		/* Engine opened by hand to set config.app in the engine-driven mode */
		abyssal_engine_host host;
		abyssal_engine_config config;
		memset(&w, 0, sizeof(w));
		w.gpu = frame_test_gpu_new();
		frame_test_host(&host, w.gpu);
		abyssal_engine_config_init(&config);
		config.sim_step_ns = STEP_NS;
		config.transient_ring_bytes = RING_SEGMENT_BYTES;
		config.app = (0 == mode) ? &app : NULL;
		config.allocator.user = &(w.allocator);
		config.allocator.allocate = test_allocate;
		config.allocator.release = test_release;
		CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &(w.engine)), "create");
		abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 64);
		CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &ev, 1), "surface");
		capture_ring(&w, 1, failures);
		frame_test_pipeline_init(&(w.attr_desc), 0, 1);
		CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w.engine, &(w.attr_desc.desc), &(q.pipeline)), "pipeline");
		const float verts[8] = { 0, 0, 1, 0, 1, 1, 0, 1 };
		const uint16_t idx[6] = { 0, 1, 2, 2, 3, 0 };
		abyssal_engine_buffer_desc d = buffer_desc(sizeof(verts), ABYSSAL_BUFFER_USAGE_VERTEX, ABYSSAL_UPDATE_DYNAMIC, verts);
		CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &(q.vertices)), "DYNAMIC vertices");
		d = buffer_desc(sizeof(idx), ABYSSAL_BUFFER_USAGE_INDEX, ABYSSAL_UPDATE_STATIC, idx);
		CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &(q.indices)), "STATIC indices");
		/* Warm-up: the index upload and its retirement */
		uint64_t now = 0;
		for(uint32_t i = 0; i < 4u; i++)
		{
			now += STEP_NS;
			if(0 == mode)
				(void)abyssal_engine_frame(w.engine, now, NULL, 0, NULL, 0);
			else
			{
				abyssal_engine_acquired_frame* frame = NULL;
				abyssal_engine_frame_skip skip;
				(void)abyssal_engine_frame_begin(w.engine, now, NULL, 0, NULL, 0);
				q.frames++;
				const float x = (float)q.frames;
				(void)abyssal_engine_update_buffer(w.engine, q.vertices, 0, &x, sizeof(x));
				if(RETURN_SUCCESS == abyssal_engine_frame_acquire(w.engine, &frame, &skip) && ABYSSAL_FRAME_RENDERED == skip)
					quad_draw(&q, frame);
				(void)abyssal_engine_frame_end(w.engine, NULL, 0);
			}
		}
		renderer_gpu_memory_counters before;
		renderer_get_gpu_memory_counters(w.engine->renderer, &before);
		const unsigned long hook_before = w.allocator.calls;
		const uint32_t draws_before = w.gpu->indexed_draws;
		abyssal_engine_status failed = RETURN_SUCCESS;
		g_alloc_calls = 0;
		g_counting = 1;
		for(uint32_t i = 0; i < 1000u; i++)
		{
			abyssal_engine_frame_stats stats;
			abyssal_engine_status status = RETURN_SUCCESS;
			now += STEP_NS;
			if(0 == mode)
				status = abyssal_engine_frame(w.engine, now, NULL, 0, &stats, sizeof(stats));
			else
			{
				abyssal_engine_acquired_frame* frame = NULL;
				abyssal_engine_frame_skip skip;
				(void)abyssal_engine_frame_begin(w.engine, now, NULL, 0, NULL, 0);
				const float x = (float)i;
				(void)abyssal_engine_update_buffer(w.engine, q.vertices, 0, &x, sizeof(x));
				if(RETURN_SUCCESS == abyssal_engine_frame_acquire(w.engine, &frame, &skip) && ABYSSAL_FRAME_RENDERED == skip)
					quad_draw(&q, frame);
				status = abyssal_engine_frame_end(w.engine, &stats, sizeof(stats));
			}
			if(RETURN_SUCCESS != status && RETURN_SUCCESS == failed)
				failed = status;
		}
		g_counting = 0;
		renderer_gpu_memory_counters after;
		renderer_get_gpu_memory_counters(w.engine->renderer, &after);
		const char* name = (0 == mode) ? "engine-driven" : "application-driven";
		printf("  %s: indexed draws %u, libc allocations %lu, hook allocations %lu, GPU allocations %llu -> %llu\n", name,
		       (unsigned)(w.gpu->indexed_draws - draws_before), g_alloc_calls, w.allocator.calls - hook_before,
		       (unsigned long long)before.driver_allocations, (unsigned long long)after.driver_allocations);
		CHECK(RETURN_SUCCESS == failed && RETURN_SUCCESS == q.update_status, "1000 frames succeed (updates included)");
		CHECK(1000u == w.gpu->indexed_draws - draws_before, "one indexed draw per frame");
		CHECK(0u == g_alloc_calls, "0 libc allocation in 1000 frames with DYNAMIC updates and indexed draws");
		CHECK(hook_before == w.allocator.calls, "0 engine allocator call in 1000 frames");
		CHECK(before.driver_allocations == after.driver_allocations && 0u < after.driver_allocations, "GPU allocation counter flat");
		CHECK(w.ring_staging == account(&w, MEMORY_CATEGORY_STAGING)->current, "no staging in steady state (the ring aside)");
		abyssal_engine_destroy(w.engine);
		CHECK(0 == w.allocator.live_blocks && 0u == w.gpu->buffers_live, "balance 0 (buffers destroyed as leaks)");
		free(w.gpu);
	}
	printf("  ok zero allocation in steady state with buffers, both modes\n");
}

/** Buffers alive at destroy: one WARNING each with the debug name, everything released. */
static void test_leak_report(int* failures)
{
	world w;
	world_open(&w, 1, failures);
	unsigned char data[8] = { 0 };
	abyssal_engine_buffer a = { 0 }, b = { 0 }, c = { 0 };
	abyssal_engine_buffer_desc d = buffer_desc(8, ABYSSAL_BUFFER_USAGE_VERTEX, ABYSSAL_UPDATE_STATIC, data);
	d.debug_name = "leaky-mesh";
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &a), "a (pending upload)");
	d.debug_name = NULL;
	d.update_rate = ABYSSAL_UPDATE_DYNAMIC;
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &b), "b");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &c), "c");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(w.engine, c), "c destroyed (not a leak)");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, w.plain)
	      && RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, w.attr)
	      && RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, w.inst), "pipelines destroyed (only buffers leak)");
	w.gpu->log_warnings = 0;
	w.gpu->last_log[0] = '\0';
	abyssal_engine* engine = w.engine;
	fake_gpu* gpu = w.gpu;
	abyssal_engine_destroy(engine);
	CHECK(2u == gpu->log_warnings, "two leaks reported (a and b, not the destroyed c)");
	CHECK(NULL != strstr(gpu->last_log, "(unnamed)") && NULL != strstr(gpu->last_log, "leak"), "leak line of b: unnamed");
	CHECK(0 == w.allocator.live_blocks && 0u == gpu->buffers_live, "everything released");
	free(gpu);
	/* Named one reported: run again with only the named buffer */
	world_open(&w, 1, failures);
	d.debug_name = "leaky-mesh";
	d.update_rate = ABYSSAL_UPDATE_STATIC;
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &d, &a), "named buffer");
	(void)abyssal_engine_destroy_graphics_pipeline(w.engine, w.plain);
	(void)abyssal_engine_destroy_graphics_pipeline(w.engine, w.attr);
	(void)abyssal_engine_destroy_graphics_pipeline(w.engine, w.inst);
	w.gpu->log_warnings = 0;
	gpu = w.gpu;
	abyssal_engine_destroy(w.engine);
	CHECK(1u == gpu->log_warnings && NULL != strstr(gpu->last_log, "leaky-mesh") && NULL != strstr(gpu->last_log, "leak"),
	      "leak line carries the debug name");
	CHECK(0 == w.allocator.live_blocks && 0u == gpu->buffers_live, "balance 0");
	free(gpu);
	printf("  ok leaks listed at destroy\n");
}

int main(void)
{
	int failure_count = 0;
	int* failures = &failure_count;
	printf("Abyssal Engine buffer tests (fake renderer)\n");
	test_desc_validation(failures);
	test_static_upload(failures);
	test_dynamic_copies(failures);
	test_update_rules(failures);
	test_pending_device(failures);
	test_failure_injection(failures);
	test_destroy(failures);
	test_upload_alone(failures);
	test_encoder_validation(failures);
	test_zero_allocation(failures);
	test_leak_report(failures);
	if(0 != failure_count)
	{
		printf("%d buffer test failure(s)\n", failure_count);
		return 1;
	}
	printf("All buffer tests passed\n");
	return 0;
}
