/**
 * @file    048_test_s6_resources.c
 * @brief   S6 resources (textures, samplers, binding sets, transient ring, stores,
 *          validation, failure injection, zero allocation) on the fake renderer.
 *
 * @details Covers texture lifecycle before/after device, texture updates and mip
 *          generation, failure injection across resources, budget refusals, set
 *          layout caching, extensible descriptor pools, binding set bind validation
 *          through the encoder, transient uniform ring allocation, growth and
 *          reserves, deferred destruction in flight, zero allocation on the frame
 *          path, and leak reports.
 *
 * @par Français
 *          Tests S6 des ressources (textures, samplers, binding sets, anneau
 *          transitoire, validation, injection d'échecs, zéro allocation) sur le faux renderer.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api/engine.h"
#include "core/engine_core.h"
#include "fixture/fake_renderer.h"
#include "fixture/frame_test_support.h"
#include "resources/core/resource_pool.h"
#include "rendering/texture/texture_store.h"

#define STEP_NS 16666667ull

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/* Allocation interception (ld --wrap) */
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

/* Counting host allocator with failure injection */
typedef struct counting_allocator
{
	unsigned long calls;
	unsigned long fail_at;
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

typedef struct s6_test_pipeline
{
	frame_test_pipeline base;
	abyssal_engine_descriptor_binding bindings[2];
	abyssal_engine_descriptor_set_layout_desc set_layout;
} s6_test_pipeline;

typedef struct world
{
	fake_gpu* gpu;
	abyssal_engine* engine;
	counting_allocator allocator;
	s6_test_pipeline pipe_desc;
	abyssal_engine_graphics_pipeline pipeline;
	uint64_t now;
} world;

static void s6_pipeline_init(s6_test_pipeline* p)
{
	frame_test_pipeline_init(&(p->base), 0, 0);
	memset(p->bindings, 0, sizeof(p->bindings));
	p->bindings[0].binding = 0;
	p->bindings[0].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC;
	p->bindings[0].count = 1;
	p->bindings[0].stage_flags = ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX);

	p->bindings[1].binding = 1;
	p->bindings[1].type = ABYSSAL_DESCRIPTOR_COMBINED_IMAGE_SAMPLER;
	p->bindings[1].count = 1;
	p->bindings[1].stage_flags = ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_FRAGMENT);

	p->set_layout.bindings = p->bindings;
	p->set_layout.binding_count = 2;

	p->base.desc.layout.set_layouts = &(p->set_layout);
	p->base.desc.layout.set_layout_count = 1;
}

/** Optional change of the config and the fake GPU before abyssal_engine_create (world_open_tweaked). */
typedef void (*world_tweak)(abyssal_engine_config* config, fake_gpu* gpu);

static void world_open_tweaked(world* w, int surface, uint64_t transient_bytes, abyssal_engine_transient_growth growth, world_tweak tweak,
                               int* failures)
{
	abyssal_engine_host host;
	abyssal_engine_config config;
	memset(w, 0, sizeof(*w));
	w->gpu = frame_test_gpu_new();
	frame_test_host(&host, w->gpu);
	host.log = fake_gpu_log;
	abyssal_engine_config_init(&config);
	config.sim_step_ns = STEP_NS;
	config.transient_ring_bytes = transient_bytes > 0 ? transient_bytes : 256;
	config.transient_growth = growth;
	config.memory.policy = ABYSSAL_MEMORY_POLICY_CONTROLLED; /* no budget set = no ceiling until a test sets one */
	config.allocator.user = &(w->allocator);
	config.allocator.allocate = test_allocate;
	config.allocator.release = test_release;
	if(NULL != tweak)
		tweak(&config, w->gpu);
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &(w->engine)) && NULL != w->engine, "create engine on fake GPU");
	s6_pipeline_init(&(w->pipe_desc));
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w->engine, &(w->pipe_desc.base.desc), &(w->pipeline)), "pipeline created");

	w->now = 1000;
	if(surface)
	{
		abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 64);
		CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w->engine, &ev, 1), "SURFACE_CREATED");
	}
}

static void world_open_custom(world* w, int surface, uint64_t transient_bytes, abyssal_engine_transient_growth growth, int* failures)
{
	world_open_tweaked(w, surface, transient_bytes, growth, NULL, failures);
}

static void world_open(world* w, int surface, int* failures)
{
	world_open_custom(w, surface, 256, ABYSSAL_TRANSIENT_GROWTH_AUTO, failures);
}

static void world_close(world* w, int* failures)
{
	abyssal_engine_destroy(w->engine);
	CHECK(0 == w->allocator.live_blocks && 0u == w->allocator.live_bytes, "host allocator balance 0 after destroy");
	free(w->gpu);
}

static const memory_category_account* account(const world* w, memory_category category)
{
	return &(w->engine->memory.accounting.category[category]);
}

static uint64_t gpu_resources(const world* w)
{
	const memory_category_account* gpu = account(w, MEMORY_CATEGORY_GPU);
	return gpu->current - gpu->infra_current;
}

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

static void empty_frames(world* w, uint32_t n)
{
	for(uint32_t i = 0; i < n; i++)
	{
		frame_begin(w);
		(void)frame_acquire(w);
		(void)frame_end(w, NULL);
	}
}

static void pregrow_pools(world* w)
{
	abyssal_engine_texture t = { 0 };
	abyssal_engine_texture_desc td = { ABYSSAL_FORMAT_RGBA8_UNORM, 4, 4, 1, ABYSSAL_TEXTURE_USAGE_SAMPLED, 0, NULL, "pre", ABYSSAL_TEXTURE_SIZE_FIXED};
	(void)abyssal_engine_create_texture(w->engine, &td, &t);
	(void)abyssal_engine_destroy_texture(w->engine, t);
	empty_frames(w, 3);
}

/* ------------------------------------------------------------------ */
/* Scenarios                                                           */
/* ------------------------------------------------------------------ */

/* One frame of the lifecycle scenarios: every call status checked, the frame must be rendered. */
static void lifecycle_frame(world* w, int* failures)
{
	abyssal_engine_acquired_frame* frame = NULL;
	abyssal_engine_frame_skip skip = ABYSSAL_FRAME_SKIP_ERROR;
	w->now += STEP_NS;
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_begin(w->engine, w->now, NULL, 0, NULL, 0), "lifecycle frame_begin");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_acquire(w->engine, &frame, &skip) && ABYSSAL_FRAME_RENDERED == skip, "lifecycle frame acquired");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_end(w->engine, NULL, 0), "lifecycle frame_end");
}

static void test_texture_lifecycle(int* failures)
{
	world w;
	/* Scenario 1: Texture before device */
	world_open(&w, 0, failures); /* headless (no surface yet) */
	const uint64_t gpu_base = account(&w, MEMORY_CATEGORY_GPU)->current;
	const uint64_t staging_base = account(&w, MEMORY_CATEGORY_STAGING)->current;
	unsigned char tex_data[8 * 8 * 4];
	for(size_t i = 0; i < sizeof(tex_data); i++)
		tex_data[i] = (unsigned char)(i * 7);
	abyssal_engine_texture tex = { 0 };
	abyssal_engine_texture_desc td = { ABYSSAL_FORMAT_RGBA8_UNORM, 8, 8, ABYSSAL_TEXTURE_MIP_FULL_CHAIN, ABYSSAL_TEXTURE_USAGE_SAMPLED, 1, tex_data, "tex-pre", ABYSSAL_TEXTURE_SIZE_FIXED};
	CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(w.engine, &td, &tex) && 0u != tex.id, "create texture before device");
	/* Estimate reserved without device: 8x8 + 4x4 + 2x2 + 1x1 texels of 4 bytes (340), not padded */
	CHECK(account(&w, MEMORY_CATEGORY_GPU)->current - gpu_base == 340u, "GPU holds the 340-byte estimate before device");
	/* CPU copy of level 0 (8x8 x 4 = 256 bytes) in STAGING */
	CHECK(account(&w, MEMORY_CATEGORY_STAGING)->current - staging_base == 256u, "STAGING holds the 256-byte CPU copy before device");
	CHECK(1u == w.engine->textures.pending_device, "texture pending device count 1");

	/* Device arrives via event */
	abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 64);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &ev, 1), "SURFACE_CREATED arrived");
	/* One frame to upload and create on device, then 3 more so the upload copy is retired */
	lifecycle_frame(&w, failures);
	for(int i = 0; i < 3; i++)
		lifecycle_frame(&w, failures);

	CHECK(1u == w.gpu->textures_live, "texture live on fake GPU");
	CHECK(fake_gpu_texture_logical_size(&(((texture_entry*)resource_pool_payload(&(w.engine->textures.pool), 0))->desc)) == gpu_resources(&w), "GPU resources match logical size");
	CHECK(account(&w, MEMORY_CATEGORY_STAGING)->current == staging_base, "STAGING back to its post-open value (upload copy released)");
	CHECK(fake_texture_layout_ready(texture_store_backend(&(w.engine->textures), 0)), "texture layout ready");
	const unsigned char* lvl0 = fake_texture_level(texture_store_backend(&(w.engine->textures), 0), 0);
	CHECK(NULL != lvl0 && 0 == memcmp(lvl0, tex_data, sizeof(tex_data)), "level 0 equals initial data");
	const unsigned char* lvl1 = fake_texture_level(texture_store_backend(&(w.engine->textures), 0), 1);
	CHECK(NULL != lvl1, "level 1 generated (mip chain)");
	/* Fake mip generation is nearest: level 1 texel (x, y) = level 0 texel (2x, 2y) */
	unsigned char mip1[4 * 4 * 4];
	for(uint32_t y = 0; y < 4; y++)
	{
		for(uint32_t x = 0; x < 4; x++)
			memcpy(&mip1[(y * 4 + x) * 4], &tex_data[((2 * y) * 8 + 2 * x) * 4], 4);
	}
	CHECK(NULL != lvl1 && 0 == memcmp(lvl1, mip1, sizeof(mip1)), "level 1 equals the 2x2 nearest downsample of level 0");

	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, tex), "destroy texture");
	for(int i = 0; i < 3; i++)
		lifecycle_frame(&w, failures);
	CHECK(0u == w.gpu->textures_live, "texture released after deferred destroy");
	world_close(&w, failures);

	/* Scenario 2: Texture after device without data */
	world_open(&w, 1, failures); /* with surface */
	abyssal_engine_texture tex2 = { 0 };
	abyssal_engine_texture_desc td2 = { ABYSSAL_FORMAT_RGBA8_UNORM, 4, 4, 1, ABYSSAL_TEXTURE_USAGE_SAMPLED, 0, NULL, "tex-post", ABYSSAL_TEXTURE_SIZE_FIXED};
	CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(w.engine, &td2, &tex2), "create texture after device without data");
	lifecycle_frame(&w, failures);
	CHECK(1u == w.gpu->texture_initializes, "texture initialized on GPU");

	/* Level 0 before any update (the fake allocates it without initialising it) */
	const unsigned char* lvl = fake_texture_level(texture_store_backend(&(w.engine->textures), 0), 0);
	CHECK(NULL != lvl, "level 0 allocated");
	if(NULL == lvl)
	{
		world_close(&w, failures);
		return;
	}
	unsigned char before[4 * 4 * 4];
	memcpy(before, lvl, sizeof(before));

	/* Update texture region */
	unsigned char reg_data[4 * 4 * 4];
	memset(reg_data, 0xAA, sizeof(reg_data));
	abyssal_engine_texture_region reg = { 0, 0, 0, 2, 2 };
	CHECK(RETURN_SUCCESS == abyssal_engine_update_texture(w.engine, tex2, &reg, reg_data), "update texture region success");
	lifecycle_frame(&w, failures);
	int inside_bad = 0;
	int outside_bad = 0;
	for(uint32_t y = 0; y < 4; y++)
	{
		for(uint32_t x = 0; x < 4; x++)
		{
			const size_t t = (y * 4 + x) * 4;
			if(x < 2 && y < 2)
			{
				for(size_t c = 0; c < 4; c++)
					inside_bad += (lvl[t + c] != 0xAA) ? 1 : 0;
			}
			else
			{
				outside_bad += (0 != memcmp(&lvl[t], &before[t], 4)) ? 1 : 0;
			}
		}
	}
	CHECK(0 == inside_bad, "texels of the 2x2 region are 0xAA after one frame");
	CHECK(0 == outside_bad, "texels outside the region unchanged by the update");

	/* Bad region update: refused, nothing queued */
	unsigned char after_good[4 * 4 * 4];
	memcpy(after_good, lvl, sizeof(after_good));
	unsigned char bad_data[4 * 4 * 4];
	memset(bad_data, 0x55, sizeof(bad_data));
	abyssal_engine_texture_region bad_reg = { 0, 0, 0, 10, 10 }; /* out of bounds */
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == abyssal_engine_update_texture(w.engine, tex2, &bad_reg, bad_data), "update texture bad region refused");
	lifecycle_frame(&w, failures);
	CHECK(0 == memcmp(lvl, after_good, sizeof(after_good)), "refused region update queues nothing: level 0 unchanged after one frame");

	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, tex2), "destroy tex2");
	for(int i = 0; i < 3; i++)
		lifecycle_frame(&w, failures);
	world_close(&w, failures);
	printf("  ok texture lifecycle (before/after device, mip generation, updates)\n");
}

static void bsd_init(world* w, abyssal_engine_binding_set_desc* bsd, abyssal_engine_binding_set_entry* entries, abyssal_engine_texture* out_tex, abyssal_engine_sampler* out_samp)
{
	abyssal_engine_texture_desc td = { ABYSSAL_FORMAT_RGBA8_UNORM, 4, 4, 1, ABYSSAL_TEXTURE_USAGE_SAMPLED, 0, NULL, "bs-tex", ABYSSAL_TEXTURE_SIZE_FIXED};
	(void)abyssal_engine_create_texture(w->engine, &td, out_tex);
	abyssal_engine_sampler_desc sd = { 0 };
	sd.debug_name = "bs-samp";
	(void)abyssal_engine_create_sampler(w->engine, &sd, out_samp);

	memset(entries, 0, sizeof(abyssal_engine_binding_set_entry) * 2);
	entries[0].binding = 0;
	entries[0].range = 16;
	entries[1].binding = 1;
	entries[1].texture = *out_tex;
	entries[1].sampler = *out_samp;

	memset(bsd, 0, sizeof(*bsd));
	bsd->pipeline = w->pipeline;
	bsd->set_index = 0;
	bsd->entries = entries;
	bsd->entry_count = 2;
}

/** One frame binding set with a fresh ring offset; returns pass_end's status. */
static abyssal_engine_status bind_frame(world* w, abyssal_engine_binding_set set, int* failures)
{
	abyssal_engine_status status = GRAPHICS_COMMAND_EXCEPTION;
	abyssal_engine_cmd* cmd = NULL;
	frame_begin(w);
	abyssal_engine_acquired_frame* frame = frame_acquire(w);
	CHECK(NULL != frame, "bind frame acquired");
	if(NULL != frame && RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd))
	{
		void* ptr = NULL;
		uint32_t offset = 0;
		abyssal_engine_cmd_bind_pipeline(cmd, w->pipeline);
		abyssal_engine_cmd_transient_alloc(cmd, 16, &ptr, &offset);
		abyssal_engine_cmd_bind_binding_set(cmd, 0, set, 1, &offset);
		status = abyssal_engine_pass_end(cmd);
	}
	(void)frame_end(w, NULL);
	return status;
}

/** Texture paths around uploads and liveness: mip regeneration after an update of level 0, update refused while
 *  recording, staging failure, initialization of a texture without data, binding sets re-validated after a
 *  destroy (texture and sampler), uploads dropped with their texture, staging failure at device arrival. */
static void test_texture_paths(int* failures)
{
	world w;
	unsigned char texels[8 * 8 * 4];
	for(uint32_t i = 0; i < sizeof(texels); i++)
		texels[i] = (unsigned char)(i * 11u + 3u);

	/* 1. Update of level 0 regenerates the chain (after the device) */
	world_open(&w, 1, failures);
	pregrow_pools(&w);
	abyssal_engine_texture tex = { 0 };
	abyssal_engine_texture_desc td = { ABYSSAL_FORMAT_RGBA8_UNORM, 8, 8, ABYSSAL_TEXTURE_MIP_FULL_CHAIN, ABYSSAL_TEXTURE_USAGE_SAMPLED, 1, NULL, "paths", ABYSSAL_TEXTURE_SIZE_FIXED};
	CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(w.engine, &td, &tex), "mipmapped texture without data");
	empty_frames(&w, 1);
	CHECK(1u == w.gpu->texture_initializes, "no data: layout initialized once");
	abyssal_engine_texture_region whole = { 0, 0, 0, 8, 8 };
	CHECK(RETURN_SUCCESS == abyssal_engine_update_texture(w.engine, tex, &whole, texels), "update level 0");
	empty_frames(&w, 1);
	uint32_t slot = 0;
	CHECK(texture_store_find(&(w.engine->textures), tex, &slot), "texture slot");
	const unsigned char* lvl1 = fake_texture_level(texture_store_backend(&(w.engine->textures), slot), 1);
	unsigned char mip1[4 * 4 * 4];
	for(uint32_t y = 0; y < 4; y++)
		for(uint32_t x = 0; x < 4; x++)
			memcpy(&mip1[(y * 4 + x) * 4], &texels[((2 * y) * 8 + 2 * x) * 4], 4);
	CHECK(NULL != lvl1 && 0 == memcmp(lvl1, mip1, sizeof(mip1)), "level 1 regenerated from the updated level 0");

	/* 2. Update refused while recording; staging failure keeps nothing */
	frame_begin(&w);
	(void)frame_acquire(&w);
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_update_texture(w.engine, tex, &whole, texels), "update while recording refused");
	CHECK(RETURN_SUCCESS == frame_end(&w, NULL), "frame after the refused update");
	const long blocks = w.allocator.live_blocks;
	const uint64_t staging = account(&w, MEMORY_CATEGORY_STAGING)->current;
	const uint32_t uploads = w.gpu->texture_uploads;
	w.gpu->fail_buffer_prepares = 1;
	CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == abyssal_engine_update_texture(w.engine, tex, &whole, texels), "staging buffer failure");
	CHECK(blocks == w.allocator.live_blocks && staging == account(&w, MEMORY_CATEGORY_STAGING)->current, "staging failure keeps nothing");
	empty_frames(&w, 1);
	CHECK(uploads == w.gpu->texture_uploads, "nothing recorded for the failed update");

	/* 3. Uploads never recorded are dropped with their texture */
	CHECK(RETURN_SUCCESS == abyssal_engine_update_texture(w.engine, tex, &whole, texels), "update queued");
	CHECK(staging < account(&w, MEMORY_CATEGORY_STAGING)->current, "staging held by the queued update");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, tex), "destroy with an update queued");
	CHECK(staging == account(&w, MEMORY_CATEGORY_STAGING)->current, "queued upload released with the texture at once");
	empty_frames(&w, 3);
	CHECK(uploads == w.gpu->texture_uploads, "the dropped upload is never recorded");

	/* 4. A destroyed texture or sampler makes a bound set refused at the next bind (liveness epoch) */
	{
		abyssal_engine_binding_set_entry entries[2];
		abyssal_engine_texture t2;
		abyssal_engine_sampler s2;
		abyssal_engine_binding_set_desc bsd;
		abyssal_engine_binding_set set = { 0 };
		bsd_init(&w, &bsd, entries, &t2, &s2);
		CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &set), "set for the liveness checks");
		CHECK(RETURN_SUCCESS == bind_frame(&w, set, failures), "bind with live resources");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, t2), "destroy its texture");
		CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == bind_frame(&w, set, failures), "bind refused after the texture destroy");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, set), "destroy the set");
		bsd_init(&w, &bsd, entries, &t2, &s2);
		CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &set), "second set");
		CHECK(RETURN_SUCCESS == bind_frame(&w, set, failures), "bind with live resources (second set)");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(w.engine, s2), "destroy its sampler");
		CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == bind_frame(&w, set, failures), "bind refused after the sampler destroy");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, set), "destroy the second set");
		(void)abyssal_engine_destroy_texture(w.engine, t2);
		empty_frames(&w, 3);
	}
	world_close(&w, failures);

	/* 5. Staging failure at device arrival: the texture fails, nothing kept */
	world_open(&w, 0, failures);
	abyssal_engine_texture pending = { 0 };
	abyssal_engine_texture_desc pd = { ABYSSAL_FORMAT_RGBA8_UNORM, 8, 8, 1, ABYSSAL_TEXTURE_USAGE_SAMPLED, 0, texels, "pending", ABYSSAL_TEXTURE_SIZE_FIXED};
	CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(w.engine, &pd, &pending), "texture with data before the device");
	w.gpu->fail_buffer_prepares = 1;
	abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 64);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &ev, 1), "device arrives");
	empty_frames(&w, 1);
	const uint64_t ring_staging = account(&w, MEMORY_CATEGORY_STAGING)->current;
	CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == abyssal_engine_texture_status(w.engine, pending), "texture failed at arrival (staging)");
	CHECK(0u == w.gpu->textures_prepared && 0u == w.gpu->textures_live, "its image released");
	CHECK(0u == gpu_resources(&w), "no GPU bytes kept for it (estimate and image released)");
	CHECK(fake_gpu_logical_size(256u * RENDERER_FRAMES_IN_FLIGHT, 1u) == ring_staging, "STAGING holds the ring only (CPU copy released)");
	CHECK(0u == w.gpu->texture_uploads, "nothing recorded");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, pending), "destroy the failed texture");
	world_close(&w, failures);

	/* 6. A texture without data created before the device gets its layout initialization with the device */
	world_open(&w, 0, failures);
	abyssal_engine_texture blank = { 0 };
	abyssal_engine_texture_desc bd = { ABYSSAL_FORMAT_RGBA8_UNORM, 4, 4, 1, ABYSSAL_TEXTURE_USAGE_SAMPLED, 0, NULL, "blank", ABYSSAL_TEXTURE_SIZE_FIXED};
	CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(w.engine, &bd, &blank), "texture without data before the device");
	ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 64);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &ev, 1), "device arrives");
	empty_frames(&w, 1);
	CHECK(1u == w.gpu->texture_initializes && 0u == w.gpu->texture_uploads, "layout initialized once, nothing uploaded");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, blank), "destroy the blank texture");
	world_close(&w, failures);

	/* 7. Destroy of the engine with an upload never recorded: released by the teardown (balance checked by world_close) */
	world_open(&w, 1, failures);
	abyssal_engine_texture queued = { 0 };
	abyssal_engine_texture_desc qd = { ABYSSAL_FORMAT_RGBA8_UNORM, 8, 8, 1, ABYSSAL_TEXTURE_USAGE_SAMPLED, 0, texels, "queued", ABYSSAL_TEXTURE_SIZE_FIXED};
	CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(w.engine, &qd, &queued), "texture with an upload queued, never recorded");
	world_close(&w, failures);
	printf("  ok texture paths (mip regeneration, refused updates, dropped uploads, liveness at bind, staging failure at arrival)\n");
}

/** What a failed create must leave untouched. */
typedef struct kept_snapshot
{
	uint32_t textures_prepared, textures_live, samplers_live, set_layouts_live, descriptor_pools_live, binding_sets_live;
	long host_blocks;
	uint64_t gpu, staging;
	uint32_t live[ABYSSAL_RESOURCE_KIND_COUNT];
} kept_snapshot;

static kept_snapshot kept_take(const world* w)
{
	kept_snapshot k;
	abyssal_engine_memory_stats mem;
	memset(&k, 0, sizeof(k));
	k.textures_prepared = w->gpu->textures_prepared;
	k.textures_live = w->gpu->textures_live;
	k.samplers_live = w->gpu->samplers_live;
	k.set_layouts_live = w->gpu->set_layouts_live;
	k.descriptor_pools_live = w->gpu->descriptor_pools_live;
	k.binding_sets_live = w->gpu->binding_sets_live;
	k.host_blocks = w->allocator.live_blocks;
	k.gpu = account(w, MEMORY_CATEGORY_GPU)->current;
	k.staging = account(w, MEMORY_CATEGORY_STAGING)->current;
	if(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w->engine, &mem, sizeof(mem)))
		memcpy(k.live, mem.live, sizeof(k.live));
	return k;
}

static int kept_equal(const kept_snapshot* a, const kept_snapshot* b)
{
	return 0 == memcmp(a, b, sizeof(*a));
}

/** Backend failures injected in the fake: exact status, handle 0, nothing kept, and the same call then succeeds. */
/* Objects created before the device whose creation on the device fails at device arrival (engine_textures / engine_bindings
 * materialize_pending), then destroy and GPU budget before the device. */
static void test_device_arrival_failures(int* failures)
{
	world w;
	world_open(&w, 0, failures); /* headless: the objects below are created before the device */
	const uint64_t staging_base = account(&w, MEMORY_CATEGORY_STAGING)->current;

	/* T: texture with initial data (its CPU copy waits in STAGING), S: sampler, B: binding set (own texture and sampler) */
	unsigned char tex_data[4 * 4 * 4];
	memset(tex_data, 0x3C, sizeof(tex_data));
	abyssal_engine_texture t = { 0 };
	abyssal_engine_texture_desc td = { ABYSSAL_FORMAT_RGBA8_UNORM, 4, 4, 1, ABYSSAL_TEXTURE_USAGE_SAMPLED, 0, tex_data, "dev-tex", ABYSSAL_TEXTURE_SIZE_FIXED};
	CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(w.engine, &td, &t) && 0u != t.id, "create texture T before device");
	abyssal_engine_sampler s = { 0 };
	abyssal_engine_sampler_desc sd = { 0 };
	sd.debug_name = "dev-samp";
	CHECK(RETURN_SUCCESS == abyssal_engine_create_sampler(w.engine, &sd, &s) && 0u != s.id, "create sampler S before device");
	abyssal_engine_binding_set_entry entries[2];
	abyssal_engine_texture tex_b;
	abyssal_engine_sampler samp_b;
	abyssal_engine_binding_set_desc bsd;
	bsd_init(&w, &bsd, entries, &tex_b, &samp_b);
	CHECK(0u != tex_b.id && 0u != samp_b.id, "bsd_init created its texture and sampler before device");
	abyssal_engine_binding_set b = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &b) && 0u != b.id, "create binding set B before device");

	/* Device arrives: the first texture and the first sampler (T and S, created first) fail, those of B succeed */
	w.gpu->fail_texture_prepares = 1;
	w.gpu->fail_sampler_creates = 1;
	abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 64);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &ev, 1), "SURFACE_CREATED arrived (injected failures)");
	for(int i = 0; i < 4; i++) /* one frame to create on device, then 3 so the upload copy is retired */
		lifecycle_frame(&w, failures);

	CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == abyssal_engine_texture_status(w.engine, t), "texture T failed at device arrival (GPU out of memory)");
	CHECK(RETURN_SUCCESS == abyssal_engine_texture_status(w.engine, tex_b), "texture of B succeeded");
	CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == abyssal_engine_sampler_status(w.engine, s), "sampler S failed at device arrival (GPU out of memory)");
	CHECK(RETURN_SUCCESS == abyssal_engine_sampler_status(w.engine, samp_b), "sampler of B succeeded");
	CHECK(0u == w.gpu->fail_texture_prepares && 0u == w.gpu->fail_sampler_creates, "each injected failure consumed once");
	CHECK(1u == w.gpu->textures_live && 1u == w.gpu->samplers_live, "only the succeeded texture and sampler live on the fake GPU");
	CHECK(staging_base == account(&w, MEMORY_CATEGORY_STAGING)->current, "STAGING back to its post-open value (failed texture CPU copy released)");

	uint32_t slot_b = 0;
	CHECK(texture_store_find(&(w.engine->textures), tex_b, &slot_b), "texture of B found in the store");
	CHECK(fake_gpu_texture_logical_size(&(texture_store_entry(&(w.engine->textures), slot_b)->desc)) == gpu_resources(&w),
	      "GPU estimate of the failed texture released: GPU holds the logical size of the succeeded texture only");

	abyssal_engine_texture_region reg = { 0, 0, 0, 2, 2 };
	unsigned char upd[4 * 4 * 4];
	memset(upd, 0xAA, sizeof(upd));
	CHECK(GRAPHICS_RESOURCE_UNREADY_EXCEPTION == abyssal_engine_update_texture(w.engine, t, &reg, upd), "update on the failed texture refused: unready");
	CHECK(RETURN_SUCCESS == abyssal_engine_binding_set_status(w.engine, b), "binding set B succeeded (its texture and sampler are ready)");

	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, b), "destroy binding set B");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, tex_b), "destroy texture of B");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(w.engine, samp_b), "destroy sampler of B");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, t), "destroy failed texture T");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(w.engine, s), "destroy failed sampler S");
	for(int i = 0; i < 3; i++)
		lifecycle_frame(&w, failures);
	CHECK(0u == w.gpu->textures_live && 0u == w.gpu->samplers_live && 0u == w.gpu->binding_sets_live, "all released after destroy and retire");
	world_close(&w, failures);

	/* Binding set whose descriptor set allocation fails at device arrival */
	world w2;
	world_open(&w2, 0, failures);
	abyssal_engine_binding_set_entry entries2[2];
	abyssal_engine_texture tex2;
	abyssal_engine_sampler samp2;
	abyssal_engine_binding_set_desc bsd2;
	bsd_init(&w2, &bsd2, entries2, &tex2, &samp2);
	abyssal_engine_binding_set c = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w2.engine, &bsd2, &c) && 0u != c.id, "create binding set C before device");
	w2.gpu->fail_binding_set_allocs = 1;
	ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 64);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w2.engine, &ev, 1), "SURFACE_CREATED arrived (binding set failure)");
	lifecycle_frame(&w2, failures);
	CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == abyssal_engine_binding_set_status(w2.engine, c), "binding set C failed at device arrival (GPU out of memory)");
	CHECK(0u == w2.gpu->fail_binding_set_allocs && 0u == w2.gpu->binding_sets_live, "allocation failure consumed, no descriptor set live");
	const uint32_t retire_c = w2.engine->retire.count;
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w2.engine, c), "destroy failed binding set C");
	CHECK(retire_c == w2.engine->retire.count, "failed set holds no descriptor set: released at once (retire count unchanged)");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w2.engine, tex2), "destroy texture of C");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(w2.engine, samp2), "destroy sampler of C");
	for(int i = 0; i < 3; i++)
		lifecycle_frame(&w2, failures);
	world_close(&w2, failures);

	/* Objects created and destroyed before the device: released at once */
	world w3;
	world_open(&w3, 0, failures);
	const uint64_t gpu_before = account(&w3, MEMORY_CATEGORY_GPU)->current;
	abyssal_engine_texture t3 = { 0 };
	abyssal_engine_texture_desc td3 = { ABYSSAL_FORMAT_RGBA8_UNORM, 4, 4, 1, ABYSSAL_TEXTURE_USAGE_SAMPLED, 0, NULL, "pre-tex", ABYSSAL_TEXTURE_SIZE_FIXED};
	CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(w3.engine, &td3, &t3) && 0u != t3.id, "create texture before device (destroy test)");
	abyssal_engine_sampler s3 = { 0 };
	abyssal_engine_sampler_desc sd3 = { 0 };
	sd3.debug_name = "pre-samp";
	CHECK(RETURN_SUCCESS == abyssal_engine_create_sampler(w3.engine, &sd3, &s3) && 0u != s3.id, "create sampler before device (destroy test)");
	const uint32_t retire_before = w3.engine->retire.count;
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w3.engine, t3), "destroy texture before device");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(w3.engine, s3), "destroy sampler before device");
	CHECK(retire_before == w3.engine->retire.count, "destroy before device: released at once (retire count unchanged)");
	abyssal_engine_memory_stats stats;
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w3.engine, &stats, sizeof(stats)), "memory stats after destroy before device");
	CHECK(0u == stats.live[ABYSSAL_RESOURCE_TEXTURE] && 0u == stats.live[ABYSSAL_RESOURCE_SAMPLER], "texture and sampler live back to 0");
	CHECK(gpu_before == stats.category[ABYSSAL_MEMORY_GPU].current, "GPU category back to its value before the create");

	/* GPU budget before the device: a live texture first (budget 0 would mean no ceiling), then budget = current use */
	abyssal_engine_texture k = { 0 };
	abyssal_engine_texture_desc tdk = { ABYSSAL_FORMAT_RGBA8_UNORM, 4, 4, 1, ABYSSAL_TEXTURE_USAGE_SAMPLED, 0, NULL, "budget-tex", ABYSSAL_TEXTURE_SIZE_FIXED};
	CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(w3.engine, &tdk, &k) && 0u != k.id, "create texture K before device");
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w3.engine, &stats, sizeof(stats)), "memory stats before budget");
	const uint64_t gpu_used = stats.category[ABYSSAL_MEMORY_GPU].current;
	CHECK(gpu_before + 64u == gpu_used, "texture K reserves its 64-byte estimate before device");
	CHECK(1u == stats.live[ABYSSAL_RESOURCE_TEXTURE], "texture K live before the budget refusal");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w3.engine, ABYSSAL_MEMORY_GPU, gpu_used), "GPU budget set to the current use");
	abyssal_engine_texture over = { 0 };
	abyssal_engine_texture_desc tdo = { ABYSSAL_FORMAT_RGBA8_UNORM, 4, 4, 1, ABYSSAL_TEXTURE_USAGE_SAMPLED, 0, NULL, "over-tex", ABYSSAL_TEXTURE_SIZE_FIXED};
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_create_texture(w3.engine, &tdo, &over) && 0u == over.id, "create texture over GPU budget before device refused");
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w3.engine, &stats, sizeof(stats)), "memory stats after budget refusal");
	CHECK(1u == stats.live[ABYSSAL_RESOURCE_TEXTURE] && gpu_used == stats.category[ABYSSAL_MEMORY_GPU].current, "live textures and GPU use unchanged by the refusal");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w3.engine, k), "destroy texture K");
	world_close(&w3, failures);
	printf("  ok device arrival failures (texture, sampler, binding set), destroy before the device, budget before the device\n");
}

static void test_failure_injection(int* failures)
{
	world w;
	world_open(&w, 1, failures);
	pregrow_pools(&w);
	abyssal_engine_texture_desc td = { ABYSSAL_FORMAT_RGBA8_UNORM, 4, 4, 1, ABYSSAL_TEXTURE_USAGE_SAMPLED, 0, NULL, "inject", ABYSSAL_TEXTURE_SIZE_FIXED};
	abyssal_engine_sampler_desc sd;
	memset(&sd, 0, sizeof(sd));

	/* Textures: prepare and memory bind failures */
	const uint32_t texture_fail_kinds = 2u;
	for(uint32_t kind = 0; kind < texture_fail_kinds; kind++)
	{
		abyssal_engine_texture t = { 7 };
		kept_snapshot before = kept_take(&w);
		if(0u == kind)
			w.gpu->fail_texture_prepares = 1;
		else
			w.gpu->fail_texture_binds = 1;
		CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == abyssal_engine_create_texture(w.engine, &td, &t) && 0u == t.id,
		      (0u == kind) ? "texture prepare failure: GPU_OUT_OF_MEMORY_EXCEPTION, handle 0" : "texture bind failure: GPU_OUT_OF_MEMORY_EXCEPTION, handle 0");
		kept_snapshot after = kept_take(&w);
		CHECK(kept_equal(&before, &after), "texture failure: nothing kept (image, GPU bytes, host blocks, live counts)");
		CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(w.engine, &td, &t) && 0u != t.id, "texture: the same create then succeeds");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, t), "texture destroyed");
		empty_frames(&w, 3);
	}
	/* A failed memory bind gives its GPU reservation back: a budget of exactly one texture still admits it after */
	{
		abyssal_engine_texture t = { 0 };
		const uint64_t gpu_before = account(&w, MEMORY_CATEGORY_GPU)->current;
		CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(w.engine, &td, &t), "texture measured");
		const uint64_t one = account(&w, MEMORY_CATEGORY_GPU)->current - gpu_before;
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, t), "measured texture destroyed");
		empty_frames(&w, 3);
		CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, gpu_before + one), "GPU budget: room for one texture");
		w.gpu->fail_texture_binds = 1;
		CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == abyssal_engine_create_texture(w.engine, &td, &t), "bind failure under the budget");
		CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(w.engine, &td, &t), "the reservation was cancelled: one texture still fits");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, t), "texture destroyed");
		CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, ABYSSAL_MEMORY_UNLIMITED), "GPU budget lifted");
		empty_frames(&w, 3);
	}

	/* Sampler */
	{
		abyssal_engine_sampler s = { 7 };
		abyssal_engine_sampler warm = { 0 };
		CHECK(RETURN_SUCCESS == abyssal_engine_create_sampler(w.engine, &sd, &warm), "sampler pool warmed");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(w.engine, warm), "sampler pool warmed (destroy)");
		empty_frames(&w, 3);
		kept_snapshot before = kept_take(&w);
		w.gpu->fail_sampler_creates = 1;
		CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == abyssal_engine_create_sampler(w.engine, &sd, &s) && 0u == s.id, "sampler failure: status, handle 0");
		kept_snapshot after = kept_take(&w);
		CHECK(kept_equal(&before, &after), "sampler failure: nothing kept");
		CHECK(RETURN_SUCCESS == abyssal_engine_create_sampler(w.engine, &sd, &s) && 0u != s.id, "sampler: the same create then succeeds");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(w.engine, s), "sampler destroyed");
		empty_frames(&w, 3);
	}

	/* Binding sets: descriptor set allocation failure, then descriptor pool creation failure when the pool is full */
	{
		abyssal_engine_binding_set_entry entries[2];
		abyssal_engine_texture tex;
		abyssal_engine_sampler samp;
		abyssal_engine_binding_set_desc bsd;
		abyssal_engine_binding_set bs = { 7 };
		static abyssal_engine_binding_set filled[256];
		const uint32_t per_pool = w.engine->tuning.descriptor_pool_sets;
		bsd_init(&w, &bsd, entries, &tex, &samp);
		CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &bs), "binding set store and pool warmed");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, bs), "binding set store and pool warmed (destroy)");
		empty_frames(&w, 3);
		kept_snapshot before = kept_take(&w);
		w.gpu->fail_binding_set_allocs = 1;
		bs.id = 7;
		CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == abyssal_engine_create_binding_set(w.engine, &bsd, &bs) && 0u == bs.id, "descriptor set failure: status, handle 0");
		kept_snapshot after = kept_take(&w);
		CHECK(kept_equal(&before, &after), "descriptor set failure: nothing kept");
		/* Fill the kept pool: the next set needs a new pool, whose creation fails. The binding set store is grown
		 * first to per_pool + 1 slots (store chunks are kept by design, they are not what this case checks) */
		CHECK(per_pool < 256u, "test array holds one pool of sets plus one");
		for(uint32_t i = 0; i <= per_pool && i < 256u; i++)
			CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &filled[i]), "grow the store");
		for(uint32_t i = 0; i <= per_pool && i < 256u; i++)
			(void)abyssal_engine_destroy_binding_set(w.engine, filled[i]);
		empty_frames(&w, 3);
		for(uint32_t i = 0; i < per_pool && i < 256u; i++)
			CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &filled[i]), "fill the pool");
		const uint32_t pools_created = w.gpu->descriptor_pools_created;
		CHECK(1u == w.gpu->descriptor_pools_live, "one full pool");
		before = kept_take(&w);
		w.gpu->fail_descriptor_pools = 1;
		bs.id = 7;
		CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == abyssal_engine_create_binding_set(w.engine, &bsd, &bs) && 0u == bs.id, "descriptor pool failure: status, handle 0");
		after = kept_take(&w);
		CHECK(kept_equal(&before, &after) && pools_created == w.gpu->descriptor_pools_created, "descriptor pool failure: nothing kept (no pool, no record)");
		CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &bs) && 2u == w.gpu->descriptor_pools_live,
		      "the same create then succeeds in a second pool");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, bs), "set destroyed");
		for(uint32_t i = 0; i < per_pool && i < 256u; i++)
			(void)abyssal_engine_destroy_binding_set(w.engine, filled[i]);
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, tex) && RETURN_SUCCESS == abyssal_engine_destroy_sampler(w.engine, samp),
		      "bsd_init resources destroyed");
		empty_frames(&w, 3);
	}
	world_close(&w, failures);
	printf("  ok failure injection (texture prepare / bind, sampler, descriptor set, descriptor pool: nothing kept)\n");
}

static void test_budget_refusal(int* failures)
{
	world w;
	world_open(&w, 1, failures);
	pregrow_pools(&w);
	/* Set GPU budget equal to current usage */
	abyssal_engine_memory_stats stats;
	abyssal_engine_get_memory_stats(w.engine, &stats, sizeof(stats));
	abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, stats.category[ABYSSAL_MEMORY_GPU].current);

	abyssal_engine_texture t = { 0 };
	abyssal_engine_texture_desc td = { ABYSSAL_FORMAT_RGBA8_UNORM, 32, 32, 1, ABYSSAL_TEXTURE_USAGE_SAMPLED, 0, NULL, NULL, ABYSSAL_TEXTURE_SIZE_FIXED};
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_create_texture(w.engine, &td, &t) && 0u == t.id, "create texture over budget refused");
	CHECK(0u == w.gpu->textures_prepared, "no texture prepared in backend on budget refusal");

	world_close(&w, failures);
	printf("  ok budget refusal\n");
}

static void test_set_layout_cache(int* failures)
{
	world w;
	world_open(&w, 1, failures);

	/* Pipeline with set 0 layout */
	abyssal_engine_memory_stats stats1, stats2;
	abyssal_engine_get_memory_stats(w.engine, &stats1, sizeof(stats1));
	CHECK(stats1.set_layouts == 1, "pipeline set layout already cached");

	abyssal_engine_binding_set_entry entries[2];
	abyssal_engine_texture tex;
	abyssal_engine_sampler samp;
	abyssal_engine_binding_set_desc bsd;
	bsd_init(&w, &bsd, entries, &tex, &samp);
	abyssal_engine_binding_set bs1 = { 0 }, bs2 = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &bs1), "binding set 1 created");
	abyssal_engine_get_memory_stats(w.engine, &stats2, sizeof(stats2));
	CHECK(stats2.set_layouts == 1 && w.gpu->set_layouts_live == 1, "set layout cached (1)");

	/* Second binding set with identical layout shares it */
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &bs2), "binding set 2 created");
	abyssal_engine_get_memory_stats(w.engine, &stats1, sizeof(stats1));
	CHECK(stats1.set_layouts == 1, "set layout count remains 1 (shared)");

	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, bs1), "destroy bs1");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, bs2), "destroy bs2");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, w.pipeline), "destroy pipeline");
	empty_frames(&w, 3);

	abyssal_engine_get_memory_stats(w.engine, &stats2, sizeof(stats2));
	CHECK(stats2.set_layouts == 0 && w.gpu->set_layouts_live == 0, "set layouts 0 after destroy and retire");

	world_close(&w, failures);
	printf("  ok set layout cache sharing and retirement\n");
}

static void test_descriptor_pools_extensible(int* failures)
{
	world w;
	world_open(&w, 1, failures);
	pregrow_pools(&w);

	/* Sets per pool and empty pools kept come from the engine tuning (defaults: 64 and 1) */
	const uint32_t sets_per_pool = w.engine->tuning.descriptor_pool_sets;
	const uint32_t pools_kept = w.engine->tuning.descriptor_pools_empty_kept;
	/* One set more than a pool holds: the pools needed are ceil(set_count / sets_per_pool) = 2 */
	enum { POOL_TEST_SET_CAPACITY = 128 };
	const uint32_t set_count = sets_per_pool + 1u;
	const uint32_t pools_expected = (set_count + sets_per_pool - 1u) / sets_per_pool;
	CHECK(set_count <= POOL_TEST_SET_CAPACITY, "test array holds the sets");

	/* Create several binding sets to test descriptor pool extension */
	abyssal_engine_binding_set_entry entries[2];
	abyssal_engine_texture tex;
	abyssal_engine_sampler samp;
	abyssal_engine_binding_set_desc bsd;
	bsd_init(&w, &bsd, entries, &tex, &samp);
	abyssal_engine_binding_set sets[POOL_TEST_SET_CAPACITY];
	for(uint32_t i = 0; i < set_count && i < POOL_TEST_SET_CAPACITY; i++)
	{
		CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &sets[i]), "create set in pool");
	}
	CHECK(pools_expected == w.gpu->descriptor_pools_created, "pools created for the sets (ceil(sets / sets per pool))");
	CHECK(set_count == w.gpu->binding_sets_live, "binding sets live before destroy");

	for(uint32_t i = 0; i < set_count && i < POOL_TEST_SET_CAPACITY; i++)
	{
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, sets[i]), "destroy set in pool");
	}
	empty_frames(&w, 3);
	CHECK(0u == w.gpu->binding_sets_live, "binding sets released after retire");
	CHECK(pools_kept == w.gpu->descriptor_pools_live, "empty pools reclaimed, keeping the empty pools kept");

	world_close(&w, failures);
	printf("  ok extensible descriptor pools\n");
}

/* Kept empty pool reuse, empty count, and a failed new pool (injection) leaves no pool nor host block behind. */
static void test_descriptor_pool_reuse(int* failures)
{
	world w;
	world_open(&w, 1, failures);
	pregrow_pools(&w);

	const uint32_t sets_per_pool = w.engine->tuning.descriptor_pool_sets;
	const uint32_t pools_kept = w.engine->tuning.descriptor_pools_empty_kept;
	enum { POOL_REUSE_SET_CAPACITY = 256 };
	const uint32_t set_count = 2u * sets_per_pool + 1u;
	CHECK(set_count <= POOL_REUSE_SET_CAPACITY, "test array holds 2 pools of sets plus one");

	abyssal_engine_binding_set_entry entries[2];
	abyssal_engine_texture tex;
	abyssal_engine_sampler samp;
	abyssal_engine_binding_set_desc bsd;
	bsd_init(&w, &bsd, entries, &tex, &samp);
	abyssal_engine_binding_set sets[POOL_REUSE_SET_CAPACITY];
	abyssal_engine_memory_stats mem;

	/* 1. 2P+1 sets need exactly 3 pools */
	for(uint32_t i = 0; i < set_count; i++)
	{
		CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &sets[i]), "reuse: create set (2P+1)");
	}
	CHECK(3u == w.gpu->descriptor_pools_live, "reuse: 3 pools live for 2P+1 sets");
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w.engine, &mem, sizeof(mem)), "reuse: memory stats after create");
	CHECK(3u == mem.descriptor_pools, "reuse: memory_stats.descriptor_pools 3");

	/* 2. All destroyed and retired: the empty pools beyond the kept count are destroyed */
	for(uint32_t i = 0; i < set_count; i++)
	{
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, sets[i]), "reuse: destroy set (2P+1)");
	}
	empty_frames(&w, 3);
	CHECK(pools_kept == w.gpu->descriptor_pools_live, "reuse: live pools equal the empty pools kept after retire");
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w.engine, &mem, sizeof(mem)), "reuse: memory stats after retire");
	CHECK(0u == mem.descriptor_sets, "reuse: memory_stats.descriptor_sets 0 after retire");

	/* 3. One set into the kept pool: reused, no new pool created */
	const uint32_t created_before_reuse = w.gpu->descriptor_pools_created;
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &sets[0]), "reuse: create one set into the kept pool");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, sets[0]), "reuse: destroy the one set");
	empty_frames(&w, 3);
	CHECK(pools_kept == w.gpu->descriptor_pools_live, "reuse: live pools still equal the empty pools kept");
	CHECK(created_before_reuse == w.gpu->descriptor_pools_created, "reuse: no pool created (the kept pool was reused)");

	/* 4. Kept pool full (P sets), then a new pool whose set allocation fails */
	for(uint32_t i = 0; i < sets_per_pool; i++)
	{
		CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &sets[i]), "reuse: fill the kept pool");
	}
	CHECK(pools_kept == w.gpu->descriptor_pools_live, "reuse: P sets fit the kept pool (no new pool)");
	const uint32_t live_before_fail = w.gpu->descriptor_pools_live;
	const long blocks_before_fail = w.allocator.live_blocks;
	abyssal_engine_binding_set failed = { 0 };
	w.gpu->fail_binding_set_allocs = 1;
	CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == abyssal_engine_create_binding_set(w.engine, &bsd, &failed) && 0u == failed.id,
	      "reuse: set in a new pool with failed allocation refused");
	CHECK(live_before_fail == w.gpu->descriptor_pools_live, "reuse: failed new pool destroyed (pools live unchanged)");
	CHECK(blocks_before_fail == w.allocator.live_blocks, "reuse: failed new pool gives back its host block (live_blocks unchanged)");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &sets[sets_per_pool]), "reuse: same create without injection succeeds");
	CHECK(live_before_fail + 1u == w.gpu->descriptor_pools_live, "reuse: successful create adds one pool");

	/* Destroy everything */
	for(uint32_t i = 0; i <= sets_per_pool; i++)
	{
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, sets[i]), "reuse: destroy set (final)");
	}
	empty_frames(&w, 3);
	CHECK(0u == w.gpu->binding_sets_live, "reuse: no binding set live after destroy");

	world_close(&w, failures);
	printf("  ok descriptor pool reuse (kept pool, empty count, failure in a new pool)\n");
}

/* One frame whose bind of set_index (dynamic_offset_count offsets: the ring offset + offset_add) must be refused
 * by the encoder with expected at pass_end, and must never reach the backend. */
static void bind_refused_frame(world* w, abyssal_engine_binding_set set, uint32_t set_index, uint32_t dynamic_offset_count, uint32_t offset_add, abyssal_engine_status expected, const char* msg, int* failures)
{
	uint32_t binds_before = w->gpu->binding_set_binds;
	frame_begin(w);
	abyssal_engine_acquired_frame* frame = frame_acquire(w);
	CHECK(NULL != frame, "frame acquired for refused bind");
	if(NULL != frame)
	{
		abyssal_engine_cmd* cmd = NULL;
		abyssal_engine_status begin = abyssal_engine_pass_begin(frame, NULL, &cmd);
		CHECK(RETURN_SUCCESS == begin, "pass begin for refused bind");
		if(RETURN_SUCCESS == begin)
		{
			void* ptr = NULL;
			uint32_t offset = 0;
			abyssal_engine_cmd_bind_pipeline(cmd, w->pipeline);
			abyssal_engine_cmd_transient_alloc(cmd, 16, &ptr, &offset);
			CHECK(NULL != ptr, "transient alloc for refused bind");
			uint32_t offsets[1] = { offset + offset_add };
			abyssal_engine_cmd_bind_binding_set(cmd, set_index, set, dynamic_offset_count, offsets);
			CHECK(expected == abyssal_engine_pass_end(cmd), msg);
		}
	}
	CHECK(expected == frame_end(w, NULL), "frame end returns the same command error (first error of the frame)");
	CHECK(binds_before == w->gpu->binding_set_binds, "refused bind does not reach the backend");
}

static void test_binding_set_bind_validation(int* failures)
{
	world w;
	world_open(&w, 1, failures);

	abyssal_engine_binding_set_entry entries[2];
	abyssal_engine_texture tex;
	abyssal_engine_sampler samp;
	abyssal_engine_binding_set_desc bsd;
	bsd_init(&w, &bsd, entries, &tex, &samp);
	abyssal_engine_binding_set bs = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &bs), "binding set created");

	frame_begin(&w);
	abyssal_engine_acquired_frame* frame = frame_acquire(&w);
	abyssal_engine_cmd* cmd = NULL;
	if(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd))
	{
		void* ptr = NULL;
		uint32_t offset = 1u;
		uint32_t binds_before = w.gpu->binding_set_binds;
		abyssal_engine_cmd_bind_pipeline(cmd, w.pipeline);
		abyssal_engine_cmd_transient_alloc(cmd, 16, &ptr, &offset);
		CHECK(NULL != ptr, "transient alloc for correct bind");
		abyssal_engine_cmd_bind_binding_set(cmd, 0, bs, 1, &offset);
		CHECK(binds_before + 1u == w.gpu->binding_set_binds, "correct bind reaches the backend once");
		CHECK(1u == w.gpu->last_dynamic_offset_count, "correct bind passes one dynamic offset");
		CHECK(offset == w.gpu->last_dynamic_offsets[0], "dynamic offset is the transient allocation offset");
		CHECK(RETURN_SUCCESS == abyssal_engine_pass_end(cmd), "correct bind binding set success");
	}
	CHECK(RETURN_SUCCESS == frame_end(&w, NULL), "frame end after correct bind");

	bind_refused_frame(&w, bs, 0, 1, 4, GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION, "dynamic offset off the 256 alignment refused", failures);
	bind_refused_frame(&w, bs, 0, 0, 0, GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION, "dynamic_offset_count 0 refused", failures);
	bind_refused_frame(&w, bs, 1, 1, 0, GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION, "set_index 1 refused (one set layout)", failures);

	abyssal_engine_binding_set_entry entries2[2];
	abyssal_engine_texture tex2;
	abyssal_engine_sampler samp2;
	abyssal_engine_binding_set_desc bsd2;
	bsd_init(&w, &bsd2, entries2, &tex2, &samp2);
	abyssal_engine_binding_set bs2 = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd2, &bs2), "second binding set created");
	CHECK(RETURN_SUCCESS == abyssal_engine_binding_set_status(w.engine, bs2), "second binding set usable before destroy");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, tex2), "destroy texture of second binding set");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_binding_set_status(w.engine, bs2), "binding set with destroyed texture reports invalid handle");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, bs2), "destroy bs2");

	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, bs), "destroy bs");
	empty_frames(&w, 3);
	world_close(&w, failures);
	printf("  ok binding set bind validation\n");
}

/* Ends the frame of one draw case: the pass status and the frame status must both be expected; a refused draw
 * leaves its counter unchanged, an accepted one adds exactly one (draw_indexed counts in indexed_draws). */
static void draw_rule_end(world* w, abyssal_engine_status pass, abyssal_engine_status expected, uint32_t draws_before, uint32_t indexed_before, int indexed, const char* msg, int* failures)
{
	const uint32_t accepted = (RETURN_SUCCESS == expected) ? 1u : 0u;
	CHECK(expected == pass, msg);
	CHECK(expected == frame_end(w, NULL), "frame end returns the same command error");
	CHECK(draws_before + (indexed ? 0u : accepted) == w->gpu->draws, "draws counter: unchanged when refused, +1 when accepted");
	CHECK(indexed_before + (indexed ? accepted : 0u) == w->gpu->indexed_draws, "indexed draws counter: unchanged when refused, +1 when accepted");
}

/* Draws refused or accepted by the binding rules of the encoder (missing set, destroyed resource inside the pass,
 * set bound for another set layout, empty set layout). One frame and one pass per case. */
static void test_encoder_draw_binding_rules(int* failures)
{
	world w;
	world_open(&w, 1, failures);

	abyssal_engine_binding_set_entry entries[2];
	abyssal_engine_texture tex;
	abyssal_engine_sampler samp;
	abyssal_engine_binding_set_desc bsd;
	bsd_init(&w, &bsd, entries, &tex, &samp);
	CHECK(0u != tex.id && 0u != samp.id, "draw rules: texture and sampler created");
	abyssal_engine_binding_set bs = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &bs) && 0u != bs.id, "draw rules: binding set created");

	/* STATIC index buffer: 6 uint16 indices with initial data */
	const uint16_t indices[6] = { 0, 1, 2, 2, 3, 0 };
	abyssal_engine_buffer_desc ibd;
	memset(&ibd, 0, sizeof(ibd));
	ibd.size = sizeof(indices);
	ibd.usage = ABYSSAL_BUFFER_USAGE_INDEX;
	ibd.update_rate = ABYSSAL_UPDATE_STATIC;
	ibd.initial_data = indices;
	ibd.debug_name = "s6-draw-index";
	abyssal_engine_buffer ibuf = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &ibd, &ibuf) && 0u != ibuf.id, "draw rules: index buffer created");

	/* Pipeline 2: set 0 holds one binding only, so its set layout differs from the world pipeline's */
	s6_test_pipeline p2;
	s6_pipeline_init(&p2);
	p2.set_layout.binding_count = 1;
	abyssal_engine_graphics_pipeline pipe2 = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w.engine, &(p2.base.desc), &pipe2), "draw rules: pipeline 2 (one-binding set 0) created");

	/* Pipeline 3: set 0 layout with no binding at all */
	s6_test_pipeline p3;
	frame_test_pipeline_init(&(p3.base), 0, 0);
	p3.set_layout.bindings = NULL;
	p3.set_layout.binding_count = 0;
	p3.base.desc.layout.set_layouts = &(p3.set_layout);
	p3.base.desc.layout.set_layout_count = 1;
	abyssal_engine_graphics_pipeline pipe3 = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w.engine, &(p3.base.desc), &pipe3), "draw rules: pipeline 3 (empty set 0) created");

	empty_frames(&w, 3); /* index buffer ready on the device */

	/* 1a. draw without any binding set while the pipeline needs set 0 */
	uint32_t draws_before = w.gpu->draws;
	uint32_t indexed_before = w.gpu->indexed_draws;
	abyssal_engine_acquired_frame* frame = NULL;
	abyssal_engine_cmd* cmd = NULL;
	abyssal_engine_status pass = GRAPHICS_COMMAND_EXCEPTION;
	frame_begin(&w);
	frame = frame_acquire(&w);
	CHECK(NULL != frame, "draw rules: frame acquired (1a)");
	if(NULL != frame && RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd))
	{
		abyssal_engine_cmd_bind_pipeline(cmd, w.pipeline);
		abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
		pass = abyssal_engine_pass_end(cmd);
	}
	draw_rule_end(&w, pass, GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION, draws_before, indexed_before, 0, "draw without binding set refused (1a)", failures);

	/* 1b. same with an indexed draw and a bound index buffer */
	draws_before = w.gpu->draws;
	indexed_before = w.gpu->indexed_draws;
	pass = GRAPHICS_COMMAND_EXCEPTION;
	frame_begin(&w);
	frame = frame_acquire(&w);
	CHECK(NULL != frame, "draw rules: frame acquired (1b)");
	if(NULL != frame && RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd))
	{
		abyssal_engine_cmd_bind_pipeline(cmd, w.pipeline);
		abyssal_engine_cmd_bind_index_buffer(cmd, ibuf, 0, ABYSSAL_INDEX_TYPE_UINT16);
		abyssal_engine_cmd_draw_indexed(cmd, 6, 1, 0, 0, 0);
		pass = abyssal_engine_pass_end(cmd);
	}
	draw_rule_end(&w, pass, GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION, draws_before, indexed_before, 1, "indexed draw without binding set refused (1b)", failures);

	/* Baseline: the valid set with a ring offset is accepted by a draw */
	draws_before = w.gpu->draws;
	indexed_before = w.gpu->indexed_draws;
	pass = GRAPHICS_COMMAND_EXCEPTION;
	frame_begin(&w);
	frame = frame_acquire(&w);
	CHECK(NULL != frame, "draw rules: frame acquired (baseline)");
	if(NULL != frame && RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd))
	{
		void* ptr = NULL;
		uint32_t offset = 0;
		abyssal_engine_cmd_bind_pipeline(cmd, w.pipeline);
		abyssal_engine_cmd_transient_alloc(cmd, 16, &ptr, &offset);
		CHECK(NULL != ptr, "draw rules: transient alloc (baseline)");
		abyssal_engine_cmd_bind_binding_set(cmd, 0, bs, 1, &offset);
		abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
		pass = abyssal_engine_pass_end(cmd);
	}
	draw_rule_end(&w, pass, RETURN_SUCCESS, draws_before, indexed_before, 0, "baseline draw with valid set accepted", failures);

	/* 2. valid set bound, one of its textures destroyed inside the pass, draw without rebind */
	draws_before = w.gpu->draws;
	indexed_before = w.gpu->indexed_draws;
	pass = GRAPHICS_COMMAND_EXCEPTION;
	frame_begin(&w);
	frame = frame_acquire(&w);
	CHECK(NULL != frame, "draw rules: frame acquired (2)");
	if(NULL != frame && RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd))
	{
		void* ptr = NULL;
		uint32_t offset = 0;
		abyssal_engine_cmd_bind_pipeline(cmd, w.pipeline);
		abyssal_engine_cmd_transient_alloc(cmd, 16, &ptr, &offset);
		CHECK(NULL != ptr, "draw rules: transient alloc (2)");
		abyssal_engine_cmd_bind_binding_set(cmd, 0, bs, 1, &offset);
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, tex), "draw rules: texture of the set destroyed inside the pass");
		abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
		pass = abyssal_engine_pass_end(cmd);
	}
	draw_rule_end(&w, pass, RESOURCE_INVALID_HANDLE_EXCEPTION, draws_before, indexed_before, 0, "draw with a destroyed resource of the set refused (2)", failures);

	/* Case 3 needs a valid set of its own: the texture of bs was destroyed in case 2 */
	abyssal_engine_binding_set_entry entries3[2];
	abyssal_engine_texture tex3;
	abyssal_engine_sampler samp3;
	abyssal_engine_binding_set_desc bsd3;
	bsd_init(&w, &bsd3, entries3, &tex3, &samp3);
	CHECK(0u != tex3.id && 0u != samp3.id, "draw rules: texture and sampler of set 3 created");
	abyssal_engine_binding_set bs3 = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd3, &bs3) && 0u != bs3.id, "draw rules: binding set 3 created");

	/* 3. set bound for the world pipeline, then pipeline 2 bound (set 0 layout differs), then draw */
	draws_before = w.gpu->draws;
	indexed_before = w.gpu->indexed_draws;
	pass = GRAPHICS_COMMAND_EXCEPTION;
	frame_begin(&w);
	frame = frame_acquire(&w);
	CHECK(NULL != frame, "draw rules: frame acquired (3)");
	if(NULL != frame && RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd))
	{
		void* ptr = NULL;
		uint32_t offset = 0;
		abyssal_engine_cmd_bind_pipeline(cmd, w.pipeline);
		abyssal_engine_cmd_transient_alloc(cmd, 16, &ptr, &offset);
		CHECK(NULL != ptr, "draw rules: transient alloc (3)");
		abyssal_engine_cmd_bind_binding_set(cmd, 0, bs3, 1, &offset);
		abyssal_engine_cmd_bind_pipeline(cmd, pipe2);
		abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
		pass = abyssal_engine_pass_end(cmd);
	}
	draw_rule_end(&w, pass, GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION, draws_before, indexed_before, 0, "draw with a set of another layout refused (3)", failures);

	/* 4. pipeline whose set 0 has no binding: a draw without any binding set is accepted */
	draws_before = w.gpu->draws;
	indexed_before = w.gpu->indexed_draws;
	pass = GRAPHICS_COMMAND_EXCEPTION;
	frame_begin(&w);
	frame = frame_acquire(&w);
	CHECK(NULL != frame, "draw rules: frame acquired (4)");
	if(NULL != frame && RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd))
	{
		abyssal_engine_cmd_bind_pipeline(cmd, pipe3);
		abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
		pass = abyssal_engine_pass_end(cmd);
	}
	draw_rule_end(&w, pass, RETURN_SUCCESS, draws_before, indexed_before, 0, "draw with empty set 0 and no binding set accepted (4)", failures);

	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, pipe3), "draw rules: destroy pipeline 3");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, pipe2), "draw rules: destroy pipeline 2");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, bs), "draw rules: destroy binding set");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(w.engine, samp), "draw rules: destroy sampler");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, bs3), "draw rules: destroy binding set 3");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, tex3), "draw rules: destroy texture of set 3");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(w.engine, samp3), "draw rules: destroy sampler of set 3");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(w.engine, ibuf), "draw rules: destroy index buffer");
	empty_frames(&w, 3);
	world_close(&w, failures);
	printf("  ok encoder draw binding rules (missing set, destroyed resource, incompatible pipeline, empty set)\n");
}

/* One frame, one pass: the world pipeline bound, the set bound at set_index with one dynamic offset. Returns the
 * pass_end status; frame_end must return the same (first error of the frame). */
static abyssal_engine_status bind_offset_frame(world* w, abyssal_engine_binding_set set, uint32_t set_index, uint32_t offset, int* failures)
{
	abyssal_engine_status status = GRAPHICS_COMMAND_EXCEPTION;
	abyssal_engine_cmd* cmd = NULL;
	frame_begin(w);
	abyssal_engine_acquired_frame* frame = frame_acquire(w);
	CHECK(NULL != frame, "frame acquired for offset bind");
	if(NULL != frame)
	{
		abyssal_engine_status begin = abyssal_engine_pass_begin(frame, NULL, &cmd);
		CHECK(RETURN_SUCCESS == begin, "pass begin for offset bind");
		if(RETURN_SUCCESS == begin)
		{
			abyssal_engine_cmd_bind_pipeline(cmd, w->pipeline);
			abyssal_engine_cmd_bind_binding_set(cmd, set_index, set, 1, &offset);
			status = abyssal_engine_pass_end(cmd);
		}
	}
	CHECK(status == frame_end(w, NULL), "frame end returns the pass command error (offset bind)");
	return status;
}

/* Total bytes of the transient ring: segment bytes x segments (memory_stats). */
static uint64_t ring_total_bytes(const world* w, int* failures)
{
	abyssal_engine_memory_stats mem;
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w->engine, &mem, sizeof(mem)), "memory stats for ring total");
	return mem.transient_segment_bytes * mem.transient_segments;
}

/* Encoder bind rules, one frame and one pass per case: refused binds give the exact pass_end status and never
 * reach the backend (binding_set_binds unchanged). */
static void test_encoder_bind_rules(int* failures)
{
	world w;
	world_open(&w, 1, failures);

	abyssal_engine_binding_set_entry entries[2];
	abyssal_engine_texture tex;
	abyssal_engine_sampler samp;
	abyssal_engine_binding_set_desc bsd;
	bsd_init(&w, &bsd, entries, &tex, &samp);
	abyssal_engine_binding_set bs = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &bs) && 0u != bs.id, "bind rules: binding set created");

	/* 1. Explicit layout (b0 dynamic UBO, VERTEX only) differs from the pipeline's set 0 */
	abyssal_engine_descriptor_binding layout1_bindings[1];
	memset(layout1_bindings, 0, sizeof(layout1_bindings));
	layout1_bindings[0].binding = 0;
	layout1_bindings[0].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC;
	layout1_bindings[0].count = 1;
	layout1_bindings[0].stage_flags = ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX);
	abyssal_engine_descriptor_set_layout_desc layout1 = { layout1_bindings, 1 };
	abyssal_engine_binding_set_entry entries1[1];
	memset(entries1, 0, sizeof(entries1));
	entries1[0].binding = 0;
	entries1[0].range = 16;
	abyssal_engine_binding_set_desc bsd1;
	memset(&bsd1, 0, sizeof(bsd1));
	bsd1.layout = &layout1;
	bsd1.entries = entries1;
	bsd1.entry_count = 1;
	abyssal_engine_binding_set bs1 = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd1, &bs1) && 0u != bs1.id, "explicit layout binding set created");
	uint32_t binds_before = w.gpu->binding_set_binds;
	CHECK(GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION == bind_offset_frame(&w, bs1, 0, 0, failures), "incompatible layout refused at pass_end");
	CHECK(binds_before == w.gpu->binding_set_binds, "incompatible layout: backend not reached");

	/* 3. Stale handle: the set is destroyed before the frame */
	abyssal_engine_binding_set stale = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &stale) && 0u != stale.id, "stale-to-be binding set created");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, stale), "stale binding set destroyed before the frame");
	binds_before = w.gpu->binding_set_binds;
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == bind_offset_frame(&w, stale, 0, 0, failures), "stale handle refused at pass_end");
	CHECK(binds_before == w.gpu->binding_set_binds, "stale handle: backend not reached");

	/* 4. Dynamic offsets against the ring: the first multiple of 256 past the ring end is refused, the last valid one binds */
	empty_frames(&w, 1);
	const uint64_t total = ring_total_bytes(&w, failures);
	CHECK(0u == total % 256u && total >= 256u, "ring total is a multiple of 256 and holds one block");
	binds_before = w.gpu->binding_set_binds;
	CHECK(GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION == bind_offset_frame(&w, bs, 0, (uint32_t)total, failures), "offset beyond the ring refused");
	CHECK(binds_before == w.gpu->binding_set_binds, "offset beyond the ring: backend not reached");
	const uint32_t last = (uint32_t)(total - 256u);
	binds_before = w.gpu->binding_set_binds;
	CHECK(RETURN_SUCCESS == bind_offset_frame(&w, bs, 0, last, failures), "last valid ring offset binds");
	CHECK(binds_before + 1u == w.gpu->binding_set_binds, "last valid ring offset reaches the backend once");
	CHECK(1u == w.gpu->last_dynamic_offset_count && last == w.gpu->last_dynamic_offsets[0], "last valid ring offset passed to the backend");

	/* 5. No pipeline bound in the pass: GRAPHICS_COMMAND_EXCEPTION (unbound_status, no pipeline ever destroyed) */
	frame_begin(&w);
	abyssal_engine_acquired_frame* frame = frame_acquire(&w);
	CHECK(NULL != frame, "frame acquired for unbound bind");
	if(NULL != frame)
	{
		abyssal_engine_cmd* cmd = NULL;
		abyssal_engine_status begin = abyssal_engine_pass_begin(frame, NULL, &cmd);
		CHECK(RETURN_SUCCESS == begin, "pass begin for unbound bind");
		if(RETURN_SUCCESS == begin)
		{
			uint32_t zero_offset = 0;
			binds_before = w.gpu->binding_set_binds;
			abyssal_engine_cmd_bind_binding_set(cmd, 0, bs, 1, &zero_offset);
			CHECK(GRAPHICS_COMMAND_EXCEPTION == abyssal_engine_pass_end(cmd), "bind without a bound pipeline refused at pass_end");
			CHECK(binds_before == w.gpu->binding_set_binds, "bind without a bound pipeline: backend not reached");
		}
	}
	CHECK(GRAPHICS_COMMAND_EXCEPTION == frame_end(&w, NULL), "frame end returns the no-pipeline command error");

	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, bs1), "destroy explicit layout set");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, bs), "destroy bs");
	empty_frames(&w, 3);
	world_close(&w, failures);

	/* 2. A set whose descriptor set allocation fails at device arrival: GRAPHICS_RESOURCE_UNREADY_EXCEPTION when bound */
	world w2;
	world_open(&w2, 0, failures);
	abyssal_engine_binding_set_entry entries2[2];
	abyssal_engine_texture tex2;
	abyssal_engine_sampler samp2;
	abyssal_engine_binding_set_desc bsd2;
	bsd_init(&w2, &bsd2, entries2, &tex2, &samp2);
	abyssal_engine_binding_set failed = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w2.engine, &bsd2, &failed) && 0u != failed.id, "failing binding set created before the device");
	w2.gpu->fail_binding_set_allocs = 1;
	abyssal_engine_event ev2 = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 64);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w2.engine, &ev2, 1), "SURFACE_CREATED arrived (failing binding set)");
	lifecycle_frame(&w2, failures);
	CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == abyssal_engine_binding_set_status(w2.engine, failed), "failed binding set reports GPU out of memory");
	binds_before = w2.gpu->binding_set_binds;
	CHECK(GRAPHICS_RESOURCE_UNREADY_EXCEPTION == bind_offset_frame(&w2, failed, 0, 0, failures), "failed binding set refused at pass_end");
	CHECK(binds_before == w2.gpu->binding_set_binds, "failed binding set: backend not reached");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w2.engine, failed), "destroy failed binding set");
	empty_frames(&w2, 3);
	world_close(&w2, failures);

	printf("  ok encoder bind rules (incompatible layout, failed set, stale handle, offset beyond the ring, no pipeline)\n");
}

static uint32_t live_binding_set_stat(const world* w, int* failures)
{
	abyssal_engine_memory_stats stats;
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w->engine, &stats, sizeof(stats)), "memory_stats readable");
	return stats.live[ABYSSAL_RESOURCE_BINDING_SET];
}

/* One refused create: out comes back { 0 } (sentinel 0xFF first) and nothing is kept (GPU sets, host blocks, stats). */
static void refuse_binding_set(world* w, const abyssal_engine_binding_set_desc* desc, abyssal_engine_status expected, const char* msg, int* failures)
{
	abyssal_engine_binding_set out;
	memset(&out, 0xFF, sizeof(out));
	const uint32_t sets_before = w->gpu->binding_sets_live;
	const long blocks_before = w->allocator.live_blocks;
	const uint32_t stat_before = live_binding_set_stat(w, failures);
	CHECK(expected == abyssal_engine_create_binding_set(w->engine, desc, &out), msg);
	CHECK(0u == out.id, "refused binding set: out handle is { 0 }");
	CHECK(sets_before == w->gpu->binding_sets_live, "refused binding set keeps no GPU binding set");
	CHECK(blocks_before == w->allocator.live_blocks, "refused binding set keeps no host block");
	CHECK(stat_before == live_binding_set_stat(w, failures), "refused binding set: memory_stats live BINDING_SET unchanged");
}

static void test_binding_set_create_refusals(int* failures)
{
	world w;
	world_open(&w, 1, failures);

	abyssal_engine_binding_set_entry entries[2];
	abyssal_engine_texture tex;
	abyssal_engine_sampler samp;
	abyssal_engine_binding_set_desc bsd;
	bsd_init(&w, &bsd, entries, &tex, &samp);
	CHECK(0u != tex.id && 0u != samp.id, "texture and sampler created by bsd_init");

	/* Baseline: the valid description is accepted */
	abyssal_engine_binding_set bs = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &bs) && 0u != bs.id, "baseline binding set created");

	/* 1. explicit layout and pipeline both set */
	abyssal_engine_binding_set_desc d = bsd;
	abyssal_engine_descriptor_set_layout_desc explicit_layout = w.pipe_desc.set_layout;
	d.layout = &explicit_layout;
	refuse_binding_set(&w, &d, GRAPHICS_BINDING_SET_EXCEPTION, "layout and pipeline both set refused", failures);

	/* 2. pipeline set_index 1 (the pipeline has one set) */
	d = bsd;
	d.set_index = 1;
	refuse_binding_set(&w, &d, GRAPHICS_BINDING_SET_EXCEPTION, "set_index 1 of a one-set pipeline refused", failures);

	/* 3. updatable must be 0 or 1 */
	d = bsd;
	d.updatable = 2;
	refuse_binding_set(&w, &d, GRAPHICS_BINDING_SET_EXCEPTION, "updatable 2 refused", failures);

	/* 4. not run: SAMPLED is the only texture usage bit and usage 0 is refused at texture creation */

	/* 5a. binding 1 names a destroyed texture */
	abyssal_engine_texture dead_tex = { 0 };
	abyssal_engine_texture_desc td = { ABYSSAL_FORMAT_RGBA8_UNORM, 4, 4, 1, ABYSSAL_TEXTURE_USAGE_SAMPLED, 0, NULL, "s6-dead-tex", ABYSSAL_TEXTURE_SIZE_FIXED};
	CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(w.engine, &td, &dead_tex) && 0u != dead_tex.id, "destroyed-texture case: texture created");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, dead_tex), "destroyed-texture case: texture destroyed");
	abyssal_engine_binding_set_entry dead_tex_entries[2];
	memcpy(dead_tex_entries, entries, sizeof(entries));
	dead_tex_entries[1].texture = dead_tex;
	d = bsd;
	d.entries = dead_tex_entries;
	refuse_binding_set(&w, &d, RESOURCE_INVALID_HANDLE_EXCEPTION, "destroyed texture named at binding 1 refused", failures);

	/* 5b. binding 1 names a destroyed sampler */
	abyssal_engine_sampler dead_samp = { 0 };
	abyssal_engine_sampler_desc sd = { 0 };
	sd.debug_name = "s6-dead-samp";
	CHECK(RETURN_SUCCESS == abyssal_engine_create_sampler(w.engine, &sd, &dead_samp) && 0u != dead_samp.id, "destroyed-sampler case: sampler created");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(w.engine, dead_samp), "destroyed-sampler case: sampler destroyed");
	abyssal_engine_binding_set_entry dead_samp_entries[2];
	memcpy(dead_samp_entries, entries, sizeof(entries));
	dead_samp_entries[1].sampler = dead_samp;
	d = bsd;
	d.entries = dead_samp_entries;
	refuse_binding_set(&w, &d, RESOURCE_INVALID_HANDLE_EXCEPTION, "destroyed sampler named at binding 1 refused", failures);

	/* 6. ring entry range above the device maximum uniform range */
	abyssal_engine_binding_set_entry big_ring[2];
	memcpy(big_ring, entries, sizeof(entries));
	big_ring[0].range = w.engine->caps.binding.max_uniform_range + 1;
	d = bsd;
	d.entries = big_ring;
	refuse_binding_set(&w, &d, GRAPHICS_BINDING_SET_EXCEPTION, "ring range above max_uniform_range refused", failures);

	/* 7. explicit layout { binding 0: UNIFORM_BUFFER, VERTEX } on buffers of each kind */
	abyssal_engine_descriptor_binding ub_bind;
	memset(&ub_bind, 0, sizeof(ub_bind));
	ub_bind.binding = 0;
	ub_bind.type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER;
	ub_bind.count = 1;
	ub_bind.stage_flags = ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX);
	abyssal_engine_descriptor_set_layout_desc ub_layout;
	ub_layout.bindings = &ub_bind;
	ub_layout.binding_count = 1;
	abyssal_engine_binding_set_desc ud;
	memset(&ud, 0, sizeof(ud));
	ud.layout = &ub_layout;
	ud.entry_count = 1;

	abyssal_engine_buffer_desc bd;
	bd.size = 256;
	bd.usage = ABYSSAL_BUFFER_USAGE_VERTEX;
	bd.update_rate = ABYSSAL_UPDATE_STATIC;
	bd.initial_data = NULL;
	bd.debug_name = "s6-vertex-only";
	abyssal_engine_buffer buf_vertex = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &bd, &buf_vertex) && 0u != buf_vertex.id, "vertex-only buffer created");

	bd.usage = ABYSSAL_BUFFER_USAGE_UNIFORM;
	bd.update_rate = ABYSSAL_UPDATE_DYNAMIC;
	bd.debug_name = "s6-uniform-dynamic";
	abyssal_engine_buffer buf_dynamic = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &bd, &buf_dynamic) && 0u != buf_dynamic.id, "dynamic uniform buffer created");

	bd.usage = ABYSSAL_BUFFER_USAGE_UNIFORM;
	bd.update_rate = ABYSSAL_UPDATE_STATIC;
	bd.debug_name = "s6-uniform-static";
	abyssal_engine_buffer buf_uniform = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &bd, &buf_uniform) && 0u != buf_uniform.id, "static uniform buffer created");
	empty_frames(&w, 3); /* buffers ready on the device before the valid case */

	abyssal_engine_binding_set_entry ub_entry[1];
	memset(ub_entry, 0, sizeof(ub_entry));
	ub_entry[0].binding = 0;
	ub_entry[0].buffer = buf_vertex;
	ub_entry[0].offset = 0;
	ub_entry[0].range = 64;
	ud.entries = ub_entry;
	refuse_binding_set(&w, &ud, GRAPHICS_BINDING_SET_EXCEPTION, "uniform descriptor on a VERTEX-only buffer refused", failures);

	ub_entry[0].buffer = buf_dynamic;
	refuse_binding_set(&w, &ud, GRAPHICS_BINDING_SET_EXCEPTION, "uniform descriptor on a DYNAMIC-rate buffer refused", failures);

	/* A STATIC uniform buffer with the same layout is accepted */
	ub_entry[0].buffer = buf_uniform;
	abyssal_engine_binding_set bs_uniform = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &ud, &bs_uniform) && 0u != bs_uniform.id, "static uniform buffer accepted");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, bs_uniform), "destroy uniform binding set");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(w.engine, buf_uniform), "destroy static uniform buffer");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(w.engine, buf_dynamic), "destroy dynamic uniform buffer");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(w.engine, buf_vertex), "destroy vertex-only buffer");

	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, bs), "destroy baseline binding set");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, tex), "destroy texture");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(w.engine, samp), "destroy sampler");
	empty_frames(&w, 3);
	world_close(&w, failures);
	printf("  ok binding set create refusals (nothing kept)\n");
}

/** Edge paths of binding sets: destroyed resources named before the device, a set naming a texture that failed on
 *  the device, a set naming the ring when the ring could not be created, descriptor sets of updates given back to
 *  their pool, a set destroyed while bound in an open pass. */
static void test_binding_set_edge_paths(int* failures)
{
	world w;
	abyssal_engine_binding_set_entry entries[2];
	abyssal_engine_texture tex;
	abyssal_engine_sampler samp;
	abyssal_engine_binding_set_desc bsd;
	abyssal_engine_binding_set set = { 7 };

	/* 1. Before the device: a destroyed texture or sampler is refused at create (no device check can catch it later) */
	world_open(&w, 0, failures);
	bsd_init(&w, &bsd, entries, &tex, &samp);
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, tex), "texture destroyed before the device");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_create_binding_set(w.engine, &bsd, &set) && 0u == set.id,
	      "before the device: destroyed texture refused at create");
	bsd_init(&w, &bsd, entries, &tex, &samp);
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(w.engine, samp), "sampler destroyed before the device");
	set.id = 7;
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_create_binding_set(w.engine, &bsd, &set) && 0u == set.id,
	      "before the device: destroyed sampler refused at create");
	world_close(&w, failures);

	/* 2. A set created before the device naming a texture whose creation fails on the device: the set fails too */
	world_open(&w, 0, failures);
	bsd_init(&w, &bsd, entries, &tex, &samp);
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &set), "pending set naming a pending texture");
	w.gpu->fail_texture_prepares = 1;
	abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 64);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &ev, 1), "device arrives (texture fails)");
	empty_frames(&w, 1);
	CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == abyssal_engine_texture_status(w.engine, tex), "its texture failed on the device");
	CHECK(GRAPHICS_RESOURCE_UNREADY_EXCEPTION == abyssal_engine_binding_set_status(w.engine, set), "the set fails: its texture is not ready");
	CHECK(0u == w.gpu->binding_sets_live, "no descriptor set for it");
	world_close(&w, failures);

	/* 3. Ring buffer not created at device arrival: a set naming the ring cannot be made */
	world_open(&w, 0, failures);
	w.gpu->fail_buffer_prepares = 1;
	ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 64);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &ev, 1), "device arrives (ring buffer fails)");
	CHECK(NULL == w.engine->transient.view.buffer, "no ring buffer");
	bsd_init(&w, &bsd, entries, &tex, &samp);
	set.id = 7;
	CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == abyssal_engine_create_binding_set(w.engine, &bsd, &set) && 0u == set.id,
	      "a set naming the missing ring is refused (TRANSIENT_RING_EXHAUSTED_EXCEPTION)");
	world_close(&w, failures);

	/* 4. Descriptor sets replaced by updates go back to their pool */
	world_open(&w, 1, failures);
	bsd_init(&w, &bsd, entries, &tex, &samp);
	bsd.updatable = 1;
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &set), "updatable set");
	for(int i = 0; i < 5; i++)
		CHECK(RETURN_SUCCESS == abyssal_engine_update_binding_set(w.engine, set, entries, 2), "update");
	abyssal_engine_memory_stats mem;
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w.engine, &mem, sizeof(mem)) && 6u == mem.descriptor_sets, "five old descriptor sets waiting for the GPU");
	empty_frames(&w, 3);
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w.engine, &mem, sizeof(mem)) && 1u == mem.descriptor_sets, "old descriptor sets given back to the pool");

	/* 5. A set destroyed while bound in an open pass: the next draw is refused */
	{
		abyssal_engine_cmd* cmd = NULL;
		void* ptr = NULL;
		uint32_t offset = 0;
		frame_begin(&w);
		abyssal_engine_acquired_frame* frame = frame_acquire(&w);
		CHECK(NULL != frame && RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd), "pass for the destroy while bound");
		if(NULL != cmd)
		{
			const uint32_t draws = w.gpu->draws;
			abyssal_engine_cmd_bind_pipeline(cmd, w.pipeline);
			abyssal_engine_cmd_transient_alloc(cmd, 16, &ptr, &offset);
			abyssal_engine_cmd_bind_binding_set(cmd, 0, set, 1, &offset);
			CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, set), "destroy while bound");
			abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
			CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_pass_end(cmd), "draw after the destroy refused (RESOURCE_INVALID_HANDLE_EXCEPTION)");
			CHECK(draws == w.gpu->draws, "nothing drawn");
		}
		(void)frame_end(&w, NULL);
	}
	empty_frames(&w, 3);
	world_close(&w, failures);
	printf("  ok binding set edge paths (destroyed before the device, failed texture, missing ring, update retirees, destroy while bound)\n");
}

static void test_update_binding_set(int* failures)
{
	world w;
	world_open(&w, 1, failures);

	/* Textures A and B, one sampler, binding 0 = ring, binding 1 = texture A + sampler */
	abyssal_engine_texture tex_a = { 0 }, tex_b = { 0 }, tex_c = { 0 };
	abyssal_engine_texture_desc td = { ABYSSAL_FORMAT_RGBA8_UNORM, 4, 4, 1, ABYSSAL_TEXTURE_USAGE_SAMPLED, 0, NULL, "upd-a", ABYSSAL_TEXTURE_SIZE_FIXED};
	CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(w.engine, &td, &tex_a), "update: texture A created");
	td.debug_name = "upd-b";
	CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(w.engine, &td, &tex_b), "update: texture B created");
	abyssal_engine_sampler samp = { 0 };
	abyssal_engine_sampler_desc sd = { 0 };
	sd.debug_name = "upd-samp";
	CHECK(RETURN_SUCCESS == abyssal_engine_create_sampler(w.engine, &sd, &samp), "update: sampler created");

	abyssal_engine_binding_set_entry entries[2];
	memset(entries, 0, sizeof(entries));
	entries[0].binding = 0;
	entries[0].range = 16;
	entries[1].binding = 1;
	entries[1].texture = tex_a;
	entries[1].sampler = samp;

	abyssal_engine_binding_set_desc bsd;
	memset(&bsd, 0, sizeof(bsd));
	bsd.pipeline = w.pipeline;
	bsd.set_index = 0;
	bsd.entries = entries;
	bsd.entry_count = 2;
	bsd.updatable = 1;
	abyssal_engine_binding_set bs_up = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &bs_up), "update: updatable set created");

	bsd.updatable = 0;
	abyssal_engine_binding_set bs_fixed = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &bs_fixed), "update: immutable set created");
	empty_frames(&w, 3);

	/* Immutable set: refused, nothing written */
	uint32_t writes_before = w.gpu->descriptor_writes;
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == abyssal_engine_update_binding_set(w.engine, bs_fixed, entries, 2), "update immutable set refused");
	CHECK(writes_before == w.gpu->descriptor_writes, "refused immutable update writes nothing");

	/* Updatable set, frame-free: point binding 1 at texture B; the old set is kept in flight */
	uint32_t live_before = w.gpu->binding_sets_live;
	entries[1].texture = tex_b;
	writes_before = w.gpu->descriptor_writes;
	CHECK(RETURN_SUCCESS == abyssal_engine_update_binding_set(w.engine, bs_up, entries, 2), "update binding set success");
	CHECK(live_before + 1 == w.gpu->binding_sets_live, "update keeps old set in flight (+1 live)");
	CHECK(writes_before + 2 == w.gpu->descriptor_writes, "update writes 2 descriptors");

	/* The new descriptor set names texture B at binding 1 */
	uint32_t slot = 0;
	CHECK(1 == binding_set_store_find(&(w.engine->binding_sets), bs_up, &slot), "updated set resolves to its slot");
	uint32_t count = 0;
	const renderer_descriptor_write* written = fake_binding_set_writes(binding_set_store_backend(&(w.engine->binding_sets), slot), &count);
	CHECK(2u == count, "written set holds 2 descriptors");
	uint32_t tslot = 0;
	CHECK(1 == texture_store_find(&(w.engine->textures), tex_b, &tslot), "texture B resolves to its slot");
	const renderer_texture* backend_b = texture_store_backend(&(w.engine->textures), tslot);
	int binding1_is_b = 0;
	for(uint32_t i = 0; i < count; i++)
	{
		if(1u == written[i].binding && written[i].texture == backend_b)
			binding1_is_b = 1;
	}
	CHECK(1 == binding1_is_b, "binding 1 write names texture B backend");

	/* Old set retired after the frames in flight */
	empty_frames(&w, 3);
	CHECK(live_before == w.gpu->binding_sets_live, "old set retired after 3 frames (live back to before)");

	/* Destroyed texture named by an update: refused, nothing changes */
	CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(w.engine, &td, &tex_c), "update: texture C created");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, tex_c), "update: texture C destroyed");
	live_before = w.gpu->binding_sets_live;
	writes_before = w.gpu->descriptor_writes;
	entries[1].texture = tex_c;
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_update_binding_set(w.engine, bs_up, entries, 2), "update naming destroyed texture refused");
	CHECK(live_before == w.gpu->binding_sets_live, "refused update keeps binding_sets_live");
	CHECK(writes_before == w.gpu->descriptor_writes, "refused update writes nothing");
	CHECK(RETURN_SUCCESS == abyssal_engine_binding_set_status(w.engine, bs_up), "set still usable after refused update");

	/* Destroy everything */
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, bs_up), "destroy updatable set");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, bs_fixed), "destroy immutable set");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, tex_b), "destroy texture B");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, tex_a), "destroy texture A");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(w.engine, samp), "destroy sampler");
	empty_frames(&w, 3);
	CHECK(0u == w.gpu->binding_sets_live, "no binding set live after destroy");
	world_close(&w, failures);
	printf("  ok update binding set (updatable, in flight, refused cases)\n");
}

/* Begin a frame and report its info (transient_status). */
static abyssal_engine_status transient_begin(world* w, abyssal_engine_frame_info* info)
{
	w->now += STEP_NS;
	return abyssal_engine_frame_begin(w->engine, w->now, NULL, 0, info, sizeof(*info));
}

/* One pass with count transient allocs of sizes[i]; returns the pass_end status (first command error). */
static abyssal_engine_status transient_pass(world* w, uint32_t count, const uint32_t* sizes, void** data, uint32_t* offsets)
{
	abyssal_engine_cmd* cmd = NULL;
	abyssal_engine_acquired_frame* frame = frame_acquire(w);
	abyssal_engine_status status = abyssal_engine_pass_begin(frame, NULL, &cmd);
	if(RETURN_SUCCESS != status)
		return status;
	for(uint32_t i = 0; i < count; i++)
		abyssal_engine_cmd_transient_alloc(cmd, sizes[i], &(data[i]), &(offsets[i]));
	return abyssal_engine_pass_end(cmd);
}

static uint64_t transient_grows(world* w, int* failures)
{
	abyssal_engine_memory_stats mem;
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w->engine, &mem, sizeof(mem)), "memory stats");
	return mem.transient_grow_count;
}

/* Descriptor writes of a binding set (backend of its slot); NULL when the handle does not resolve. */
static const renderer_descriptor_write* binding_set_writes_of(const world* w, abyssal_engine_binding_set bs, uint32_t* count)
{
	uint32_t slot = 0;
	*count = 0;
	if(1 != binding_set_store_find(&(w->engine->binding_sets), bs, &slot))
		return NULL;
	return fake_binding_set_writes(binding_set_store_backend(&(w->engine->binding_sets), slot), count);
}

/* The write of binding number binding, NULL when the set has none. */
static const renderer_descriptor_write* write_for_binding(const renderer_descriptor_write* writes, uint32_t count, uint32_t binding)
{
	for(uint32_t i = 0; i < count; i++)
	{
		if(binding == writes[i].binding)
			return &(writes[i]);
	}
	return NULL;
}

/* What the engine writes into descriptor sets: ring entries, texture/sampler, static uniform buffer, rewrite on growth. */
static void test_descriptor_write_contents(int* failures)
{
	world w;
	world_open_custom(&w, 1, 512, ABYSSAL_TRANSIENT_GROWTH_AUTO, failures);
	abyssal_engine_frame_info info;
	void* data[1] = { NULL };
	uint32_t offsets[1] = { 0 };
	const uint32_t size_1024[1] = { 1024 };
	const uint32_t size_4096[1] = { 4096 };

	/* 1. bsd_init set: binding 0 = ring range 16, binding 1 = texture + sampler */
	abyssal_engine_binding_set_entry entries[2];
	abyssal_engine_texture tex1;
	abyssal_engine_sampler samp1;
	abyssal_engine_binding_set_desc bsd;
	bsd_init(&w, &bsd, entries, &tex1, &samp1);
	abyssal_engine_binding_set ring_set = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &ring_set), "write contents: ring set created");

	uint32_t count = 0;
	const renderer_descriptor_write* writes = binding_set_writes_of(&w, ring_set, &count);
	CHECK(NULL != writes && 2u == count, "ring set: exactly 2 descriptor writes");
	const renderer_descriptor_write* ring_w = write_for_binding(writes, count, 0);
	CHECK(NULL != ring_w && ring_w->buffer == w.engine->transient.view.buffer, "ring write: binding 0 names the ring view buffer");
	CHECK(NULL != ring_w && 0u == ring_w->offset && 16u == ring_w->range, "ring write: offset 0, range 16");
	CHECK(NULL != ring_w && ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC == ring_w->type, "ring write: type UNIFORM_BUFFER_DYNAMIC");

	const renderer_descriptor_write* image_w = write_for_binding(writes, count, 1);
	uint32_t tslot = 0;
	uint32_t sslot = 0;
	CHECK(1 == texture_store_find(&(w.engine->textures), tex1, &tslot), "write contents: texture 1 resolves");
	CHECK(1 == sampler_store_find(&(w.engine->samplers), samp1, &sslot), "write contents: sampler 1 resolves");
	CHECK(NULL != image_w && image_w->texture == texture_store_backend(&(w.engine->textures), tslot), "texture write: binding 1 names the texture backend");
	CHECK(NULL != image_w && image_w->sampler == sampler_store_backend(&(w.engine->samplers), sslot), "sampler write: binding 1 names the sampler backend");

	/* 2. Explicit layout {binding 0: UNIFORM_BUFFER, VERTEX} over a STATIC uniform buffer, offset 256, range 128 */
	abyssal_engine_buffer_desc bd;
	memset(&bd, 0, sizeof(bd));
	bd.size = 1024;
	bd.usage = ABYSSAL_BUFFER_USAGE_UNIFORM;
	bd.update_rate = ABYSSAL_UPDATE_STATIC;
	abyssal_engine_buffer ubuf = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &bd, &ubuf) && 0u != ubuf.id, "write contents: static uniform buffer created");

	abyssal_engine_descriptor_binding layout_binding;
	memset(&layout_binding, 0, sizeof(layout_binding));
	layout_binding.binding = 0;
	layout_binding.type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER;
	layout_binding.count = 1;
	layout_binding.stage_flags = ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX);
	abyssal_engine_descriptor_set_layout_desc layout;
	layout.bindings = &layout_binding;
	layout.binding_count = 1;

	abyssal_engine_binding_set_entry uentry;
	memset(&uentry, 0, sizeof(uentry));
	uentry.binding = 0;
	uentry.buffer = ubuf;
	uentry.offset = 256;
	uentry.range = 128;
	abyssal_engine_binding_set_desc ubsd;
	memset(&ubsd, 0, sizeof(ubsd));
	ubsd.layout = &layout;
	ubsd.entries = &uentry;
	ubsd.entry_count = 1;
	abyssal_engine_binding_set uniform_set = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &ubsd, &uniform_set), "write contents: static uniform set created");

	uint32_t ucount = 0;
	const renderer_descriptor_write* uw = binding_set_writes_of(&w, uniform_set, &ucount);
	uint32_t bslot = 0;
	CHECK(1 == buffer_store_find(&(w.engine->buffers), ubuf, &bslot), "write contents: static uniform buffer resolves");
	CHECK(NULL != uw && 1u == ucount, "static uniform set: exactly 1 descriptor write");
	CHECK(NULL != uw && uw[0].buffer == buffer_store_backend(&(w.engine->buffers), bslot), "static uniform write names the buffer backend");
	CHECK(NULL != uw && 256u == uw[0].offset && 128u == uw[0].range, "static uniform write: offset 256, range 128");
	CHECK(NULL != uw && ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER == uw[0].type, "static uniform write: type UNIFORM_BUFFER");

	/* 3. Ring growth rewrites the ring user only (2 writes), not the static uniform set */
	const renderer_buffer* old_ring = w.engine->transient.view.buffer;
	uint32_t writes_before = w.gpu->descriptor_writes;
	CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "growth: overflow frame begin");
	CHECK(RETURN_SUCCESS == info.transient_status, "growth: overflow frame transient_status success");
	CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == transient_pass(&w, 1, size_1024, data, offsets), "growth: 1024 over 512 refused");
	CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == frame_end(&w, NULL), "growth: overflow frame end returns the refusal");
	CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "growth: next frame begin");
	CHECK(RETURN_SUCCESS == info.transient_status, "growth: next frame transient_status success after growth");
	CHECK(RETURN_SUCCESS == transient_pass(&w, 0, NULL, data, offsets), "growth: empty pass after growth success");
	CHECK(RETURN_SUCCESS == frame_end(&w, NULL), "growth: frame end success");
	CHECK(writes_before + 2u == w.gpu->descriptor_writes, "growth rewrites only the ring user: +2 descriptor writes");

	writes = binding_set_writes_of(&w, ring_set, &count);
	ring_w = write_for_binding(writes, count, 0);
	CHECK(NULL != writes && 2u == count, "ring set after growth: still 2 descriptor writes");
	CHECK(NULL != ring_w && ring_w->buffer == w.engine->transient.view.buffer, "ring write after growth: binding 0 names the NEW ring view buffer");
	CHECK(NULL != ring_w && ring_w->buffer != old_ring, "ring write after growth: not the old ring buffer");
	image_w = write_for_binding(writes, count, 1);
	CHECK(NULL != image_w && image_w->texture == texture_store_backend(&(w.engine->textures), tslot), "texture write after growth: unchanged");

	uw = binding_set_writes_of(&w, uniform_set, &ucount);
	CHECK(NULL != uw && 1u == ucount && uw[0].buffer == buffer_store_backend(&(w.engine->buffers), bslot), "static uniform write after growth: buffer unchanged");

	/* 4. A destroyed ring user is not rewritten on the next growth */
	abyssal_engine_binding_set_entry entries3[2];
	abyssal_engine_texture tex3;
	abyssal_engine_sampler samp3;
	abyssal_engine_binding_set_desc bsd3;
	bsd_init(&w, &bsd3, entries3, &tex3, &samp3);
	abyssal_engine_binding_set dead_set = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd3, &dead_set), "write contents: second ring set created");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, dead_set), "write contents: second ring set destroyed");
	empty_frames(&w, 3);

	writes_before = w.gpu->descriptor_writes;
	CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "destroyed ring user: overflow frame begin");
	CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == transient_pass(&w, 1, size_4096, data, offsets), "destroyed ring user: 4096 over the ring refused");
	CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == frame_end(&w, NULL), "destroyed ring user: overflow frame end returns the refusal");
	CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "destroyed ring user: next frame begin");
	CHECK(RETURN_SUCCESS == info.transient_status, "destroyed ring user: transient_status success after growth");
	CHECK(RETURN_SUCCESS == transient_pass(&w, 0, NULL, data, offsets), "destroyed ring user: empty pass success");
	CHECK(RETURN_SUCCESS == frame_end(&w, NULL), "destroyed ring user: frame end success");
	CHECK(writes_before + 2u == w.gpu->descriptor_writes, "destroyed ring user not rewritten: growth adds only the live ring set's 2 writes");

	/* Destroy everything */
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, ring_set), "write contents: destroy ring set");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, uniform_set), "write contents: destroy static uniform set");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, tex1), "write contents: destroy texture 1");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(w.engine, samp1), "write contents: destroy sampler 1");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, tex3), "write contents: destroy texture 3");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(w.engine, samp3), "write contents: destroy sampler 3");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(w.engine, ubuf), "write contents: destroy static uniform buffer");
	empty_frames(&w, 3);
	world_close(&w, failures);
	printf("  ok descriptor write contents (ring, static uniform offset, texture, sampler, rewrite on growth)\n");
}

static void test_transient_ring(int* failures)
{
	world w;
	abyssal_engine_frame_info info;
	abyssal_engine_frame_stats stats;
	abyssal_engine_memory_stats mem;
	const uint32_t sizes_128x2[2] = { 128, 128 };
	const uint32_t size_1024[1] = { 1024 };
	void* data[2] = { NULL, NULL };
	uint32_t offsets[2] = { 0, 0 };

	/* 1. Two allocs of 128 in one pass: the uniform alignment is 256 (fake renderer) */
	world_open_custom(&w, 1, 512, ABYSSAL_TRANSIENT_GROWTH_AUTO, failures);
	CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "frame 1 begin");
	CHECK(RETURN_SUCCESS == info.transient_status, "frame 1 transient_status success");
	CHECK(RETURN_SUCCESS == transient_pass(&w, 2, sizes_128x2, data, offsets), "two 128 allocs in one pass success");
	CHECK(NULL != data[0] && NULL != data[1], "two 128 allocs got data");
	CHECK(256u == offsets[1] - offsets[0], "second 128 alloc offset is 256 after the first");
	CHECK(0u == offsets[0] % 256u && 0u == offsets[1] % 256u, "both offsets multiples of 256");
	CHECK(RETURN_SUCCESS == frame_end(&w, &stats), "frame 1 end success");
	CHECK(384u == stats.transient_used, "transient_used 384 = cursor 256 + 128 (alignment included)");
	CHECK(0u == stats.transient_refused && 0u == stats.transient_grew, "frame 1 no refusal, no growth");
	CHECK(0u == transient_grows(&w, failures), "frame 1 grow count 0");
	world_close(&w, failures);
	printf("  ok transient ring allocation and usage\n");

	/* 2. Overflow (AUTO): 1024 > 512 is refused whole; the next frame grows the ring to 1024 */
	world_open_custom(&w, 1, 512, ABYSSAL_TRANSIENT_GROWTH_AUTO, failures);
	CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "overflow frame 2 begin");
	CHECK(RETURN_SUCCESS == info.transient_status, "frame 2 transient_status success");
	CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == transient_pass(&w, 1, size_1024, data, offsets), "1024 over 512: pass_end TRANSIENT_RING_EXHAUSTED_EXCEPTION");
	CHECK(NULL == data[0], "refused 1024 alloc: data NULL");
	CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == frame_end(&w, &stats), "frame 2 end returns the command error");
	CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == stats.command_error, "frame 2 stats command_error");
	CHECK(0u == stats.command_error_index, "frame 2 command_error_index 0");
	CHECK(1024u == stats.transient_refused, "frame 2 transient_refused 1024");
	CHECK(0u == stats.transient_used, "frame 2 transient_used 0 (refused request not counted)");
	CHECK(0u == transient_grows(&w, failures), "frame 2 no growth yet");

	CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "frame 3 begin");
	CHECK(RETURN_SUCCESS == info.transient_status, "frame 3 transient_status success after growth");
	CHECK(1u == transient_grows(&w, failures), "frame 3 grow count 1");
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w.engine, &mem, sizeof(mem)), "frame 3 memory stats");
	CHECK(1024u == mem.transient_segment_bytes, "frame 3 segment grown to 1024");
	CHECK(RETURN_SUCCESS == transient_pass(&w, 1, size_1024, data, offsets), "1024 alloc succeeds after growth");
	CHECK(NULL != data[0], "1024 alloc after growth got data");
	CHECK(RETURN_SUCCESS == frame_end(&w, &stats), "frame 3 end success");
	CHECK(1024u == stats.transient_used, "frame 3 transient_used 1024");
	CHECK(0u == stats.transient_refused, "frame 3 nothing refused");
	CHECK(1u == stats.transient_grew, "frame 3 transient_grew 1");
	world_close(&w, failures);
	printf("  ok transient ring overflow and growth\n");

	/* 3. Fixed ring (NONE): the same overflow is refused and the ring never grows */
	world_open_custom(&w, 1, 512, ABYSSAL_TRANSIENT_GROWTH_NONE, failures);
	CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "fixed ring frame 1 begin");
	CHECK(RETURN_SUCCESS == info.transient_status, "fixed ring frame 1 transient_status success");
	CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == transient_pass(&w, 1, size_1024, data, offsets), "fixed ring: 1024 over 512 refused");
	CHECK(NULL == data[0], "fixed ring: refused alloc data NULL");
	CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == frame_end(&w, &stats), "fixed ring frame 1 end returns the command error");
	CHECK(1024u == stats.transient_refused, "fixed ring frame 1 transient_refused 1024");
	CHECK(0u == transient_grows(&w, failures), "fixed ring frame 1 grow count 0");
	for(int f = 2; f <= 3; f++)
	{
		CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "fixed ring later frame begin");
		CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == info.transient_status, "fixed ring later frame: refusal still reported, nothing grows");
		CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == transient_pass(&w, 1, size_1024, data, offsets), "fixed ring later frame: 1024 still refused");
		CHECK(NULL == data[0], "fixed ring later frame: refused alloc data NULL");
		CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == frame_end(&w, &stats), "fixed ring later frame end returns the command error");
		CHECK(0u == stats.transient_grew, "fixed ring later frame: transient_grew 0");
		CHECK(0u == transient_grows(&w, failures), "fixed ring later frame: grow count 0");
	}
	world_close(&w, failures);
	printf("  ok transient ring fixed size (no growth)\n");

	/* 4. reserve_transient: sizes the segments at IDLE; refused inside a frame */
	world_open_custom(&w, 1, 512, ABYSSAL_TRANSIENT_GROWTH_AUTO, failures);
	CHECK(RETURN_SUCCESS == abyssal_engine_reserve_transient(w.engine, 4096), "reserve 4096 at IDLE success");
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w.engine, &mem, sizeof(mem)), "memory stats after reserve");
	CHECK(4096u == mem.transient_segment_bytes, "segment 4096 after reserve");
	CHECK(1u == mem.transient_grow_count, "reserve counted as one growth");
	CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "reserved frame begin");
	CHECK(RETURN_SUCCESS == info.transient_status, "reserved frame transient_status success");
	CHECK(RETURN_SUCCESS == transient_pass(&w, 1, size_1024, data, offsets), "1024 alloc after reserve success");
	CHECK(NULL != data[0], "1024 alloc after reserve got data");
	CHECK(RETURN_SUCCESS == frame_end(&w, &stats), "reserved frame end success");
	CHECK(1024u == stats.transient_used, "reserved frame transient_used 1024");
	CHECK(0u == stats.transient_refused && 0u == stats.transient_grew, "reserved frame no refusal, no growth");
	CHECK(1u == transient_grows(&w, failures), "no growth after reserve (grow count still 1)");

	CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "in-frame reserve frame begin");
	(void)frame_acquire(&w);
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_reserve_transient(w.engine, 8192), "reserve inside a frame: ENGINE_STATE_EXCEPTION");
	CHECK(RETURN_SUCCESS == frame_end(&w, NULL), "in-frame reserve frame end success");
	CHECK(1u == transient_grows(&w, failures), "refused in-frame reserve: grow count still 1");
	world_close(&w, failures);
	printf("  ok transient ring reserve at IDLE and inside a frame\n");
}

/* Encoder transient allocations and a DYNAMIC uniform buffer bound at a dynamic offset: size 0 refused, uniform bytes
 * copied into the ring, no ring refused with TRANSIENT_RING_EXHAUSTED, the dynamic offset moved to the frame copy. */
static void test_encoder_transient_and_dynamic_buffers(int* failures)
{
	world w;
	abyssal_engine_acquired_frame* frame = NULL;
	abyssal_engine_cmd* cmd = NULL;
	abyssal_engine_status status = GRAPHICS_COMMAND_EXCEPTION;
	uint32_t i = 0;

	/* 1. Size 0 alloc: command error, data NULL */
	world_open(&w, 1, failures);
	frame_begin(&w);
	frame = frame_acquire(&w);
	CHECK(NULL != frame, "size 0: frame acquired");
	status = abyssal_engine_pass_begin(frame, NULL, &cmd);
	CHECK(RETURN_SUCCESS == status, "size 0: pass begin success");
	if(RETURN_SUCCESS == status)
	{
		void* data = (void*)&w; /* non-NULL sentinel: the alloc must overwrite it */
		uint32_t offset = 7u;
		abyssal_engine_cmd_transient_alloc(cmd, 0, &data, &offset);
		CHECK(NULL == data, "size 0 alloc: data NULL");
		status = abyssal_engine_pass_end(cmd);
	}
	CHECK(GRAPHICS_COMMAND_EXCEPTION == status, "size 0 alloc: pass_end GRAPHICS_COMMAND_EXCEPTION");
	CHECK(GRAPHICS_COMMAND_EXCEPTION == frame_end(&w, NULL), "size 0 alloc: frame_end returns the command error");
	world_close(&w, failures);
	printf("  ok size 0 transient alloc refused\n");

	/* 2. Uniform bytes pushed into the ring: the ring holds them at the returned offset */
	world_open(&w, 1, failures);
	{
		unsigned char bytes[64];
		uint32_t offset = 0;
		for(i = 0; i < 64u; i++)
			bytes[i] = (unsigned char)(0xA0u + i); /* 64 distinct values */
		frame_begin(&w);
		frame = frame_acquire(&w);
		CHECK(NULL != frame, "uniform: frame acquired");
		status = abyssal_engine_pass_begin(frame, NULL, &cmd);
		CHECK(RETURN_SUCCESS == status, "uniform: pass begin success");
		if(RETURN_SUCCESS == status)
		{
			abyssal_engine_cmd_transient_uniform(cmd, 64, bytes, &offset);
			status = abyssal_engine_pass_end(cmd);
		}
		CHECK(RETURN_SUCCESS == status, "uniform 64: pass_end success");
		CHECK(NULL != w.engine->transient.view.buffer, "uniform: ring buffer exists");
		const unsigned char* ring = fake_buffer_bytes(w.engine->transient.view.buffer, 0);
		CHECK(NULL != ring && 0 == memcmp(ring + offset, bytes, 64), "uniform 64: ring holds the 64 bytes at the returned offset");
		CHECK(RETURN_SUCCESS == frame_end(&w, NULL), "uniform: frame end success");
	}
	empty_frames(&w, 3);
	world_close(&w, failures);
	printf("  ok transient uniform copied bytes\n");

	/* 3. No ring buffer (creation refused at device arrival): the alloc is refused */
	world_open(&w, 0, failures);
	w.gpu->fail_buffer_prepares = 1;
	{
		abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 64);
		CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &ev, 1), "no ring: SURFACE_CREATED");
	}
	frame_begin(&w);
	CHECK(NULL != frame_acquire(&w), "no ring: first frame acquired");
	CHECK(RETURN_SUCCESS == frame_end(&w, NULL), "no ring: first frame end success");
	CHECK(NULL == w.engine->transient.view.buffer, "no ring: ring buffer NULL after the refused creation");
	{
		void* data = (void*)&w;
		uint32_t offset = 7u;
		frame_begin(&w);
		frame = frame_acquire(&w);
		CHECK(NULL != frame, "no ring: next frame acquired");
		status = abyssal_engine_pass_begin(frame, NULL, &cmd);
		CHECK(RETURN_SUCCESS == status, "no ring: pass begin success");
		if(RETURN_SUCCESS == status)
		{
			abyssal_engine_cmd_transient_alloc(cmd, 16, &data, &offset);
			CHECK(NULL == data, "no ring alloc: data NULL");
			status = abyssal_engine_pass_end(cmd);
		}
		CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == status, "no ring alloc: pass_end TRANSIENT_RING_EXHAUSTED_EXCEPTION");
		CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == frame_end(&w, NULL), "no ring alloc: frame_end returns the command error");
	}
	empty_frames(&w, 3);
	world_close(&w, failures);
	printf("  ok transient alloc without ring buffer refused\n");

	/* 4. DYNAMIC uniform buffer (512 bytes, per frame) bound at dynamic offset 256 over two consecutive frames */
	world_open(&w, 1, failures);
	{
		s6_test_pipeline dyn_pipe;
		abyssal_engine_graphics_pipeline dyn_pipeline = { 0 };
		abyssal_engine_descriptor_binding ub_bind;
		abyssal_engine_descriptor_set_layout_desc ub_layout;
		abyssal_engine_binding_set_entry ub_entry;
		abyssal_engine_binding_set_desc ud;
		abyssal_engine_buffer_desc bd;
		abyssal_engine_buffer buf = { 0 };
		abyssal_engine_binding_set dyn_set = { 0 };
		uint32_t dyn_offsets[2] = { 0, 0 };
		uint32_t slots[2] = { 0, 0 };
		uint32_t bslot = 0;
		uint32_t f = 0;
		uint32_t binds_before = 0;

		/* Pipeline whose set 0 is the one-binding layout {b0 UNIFORM_BUFFER_DYNAMIC VERTEX} */
		s6_pipeline_init(&dyn_pipe);
		dyn_pipe.set_layout.binding_count = 1;
		CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w.engine, &(dyn_pipe.base.desc), &dyn_pipeline), "dynamic pipeline created");

		memset(&bd, 0, sizeof(bd));
		bd.size = 512;
		bd.usage = ABYSSAL_BUFFER_USAGE_UNIFORM;
		bd.update_rate = ABYSSAL_UPDATE_DYNAMIC;
		bd.debug_name = "s6-uniform-per-frame";
		CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(w.engine, &bd, &buf) && 0u != buf.id, "per-frame uniform buffer created");
		empty_frames(&w, 3); /* pipeline and buffer ready on the device */

		memset(&ub_bind, 0, sizeof(ub_bind));
		ub_bind.binding = 0;
		ub_bind.type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC;
		ub_bind.count = 1;
		ub_bind.stage_flags = ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX);
		ub_layout.bindings = &ub_bind;
		ub_layout.binding_count = 1;

		memset(&ub_entry, 0, sizeof(ub_entry));
		ub_entry.binding = 0;
		ub_entry.buffer = buf;
		ub_entry.offset = 0;
		ub_entry.range = 64;

		memset(&ud, 0, sizeof(ud));
		ud.layout = &ub_layout;
		ud.entries = &ub_entry;
		ud.entry_count = 1;
		ud.debug_name = "s6-dynamic-set";
		CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &ud, &dyn_set) && 0u != dyn_set.id, "dynamic binding set created");

		for(f = 0; f < 2u; f++)
		{
			uint32_t dyn = 256u;
			frame_begin(&w);
			frame = frame_acquire(&w);
			CHECK(NULL != frame, "dynamic frame acquired");
			status = abyssal_engine_pass_begin(frame, NULL, &cmd);
			CHECK(RETURN_SUCCESS == status, "dynamic frame: pass begin success");
			if(RETURN_SUCCESS == status)
			{
				binds_before = w.gpu->binding_set_binds;
				abyssal_engine_cmd_bind_pipeline(cmd, dyn_pipeline);
				abyssal_engine_cmd_bind_binding_set(cmd, 0, dyn_set, 1, &dyn);
				status = abyssal_engine_pass_end(cmd);
				CHECK(RETURN_SUCCESS == status, "dynamic frame: bind success");
				CHECK(binds_before + 1u == w.gpu->binding_set_binds, "dynamic frame: bind reaches the backend once");
				CHECK(1u == w.gpu->last_dynamic_offset_count, "dynamic frame: one dynamic offset passed");
				{
					const renderer_buffer* backend = NULL;
					uint32_t slot = renderer_frame_slot(w.engine->renderer);
					CHECK(1 == buffer_store_find(&(w.engine->buffers), buf, &bslot), "dynamic frame: buffer resolves");
					backend = buffer_store_backend(&(w.engine->buffers), bslot);
					CHECK(0u == renderer_buffer_copy_offset(backend, 0) && 512u == renderer_buffer_copy_offset(backend, 1), "dynamic buffer: copies at 0 and 512 (stride 512)");
					CHECK((uint32_t)(256u + renderer_buffer_copy_offset(backend, slot)) == w.gpu->last_dynamic_offsets[0], "dynamic offset 256 moved to the frame copy");
					slots[f] = slot;
				}
				dyn_offsets[f] = w.gpu->last_dynamic_offsets[0];
			}
			CHECK(RETURN_SUCCESS == frame_end(&w, NULL), "dynamic frame end success");
		}
		CHECK(slots[0] != slots[1], "dynamic: consecutive frames use different slots");
		CHECK(dyn_offsets[0] != dyn_offsets[1], "dynamic: copy offset differs between consecutive frames");

		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, dyn_set), "destroy dynamic binding set");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(w.engine, buf), "destroy per-frame uniform buffer");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, dyn_pipeline), "destroy dynamic pipeline");
	}
	empty_frames(&w, 3);
	world_close(&w, failures);
	printf("  ok encoder transient alloc and dynamic buffers (size 0, copied bytes, no ring, per-frame copy offset)\n");
}

/* Ceiling of the transient ring at 512 bytes per segment (world_open_tweaked tweak). */
static void tweak_ring_ceiling_512(abyssal_engine_config* config, fake_gpu* gpu)
{
	(void)gpu;
	config->transient_ring_max_bytes = 512;
}

/* Growth refused at the frame_begin: ceiling, STAGING budget, ring user (binding set) allocation failure. */
static void test_transient_ring_refused_growth(int* failures)
{
	world w;
	abyssal_engine_frame_info info;
	abyssal_engine_frame_stats stats;
	abyssal_engine_memory_stats mem;
	const uint32_t size_1024[1] = { 1024 };
	void* data[1] = { NULL };
	uint32_t offsets[1] = { 0 };

	/* 1. Ceiling: the growth would go above config.transient_ring_max_bytes */
	world_open_tweaked(&w, 1, 512, ABYSSAL_TRANSIENT_GROWTH_AUTO, tweak_ring_ceiling_512, failures);
	CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "ceiling frame 1 begin");
	CHECK(RETURN_SUCCESS == info.transient_status, "ceiling frame 1 transient_status success");
	CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == transient_pass(&w, 1, size_1024, data, offsets), "ceiling: 1024 over 512 refused at pass_end");
	CHECK(NULL == data[0], "ceiling: refused alloc data NULL");
	CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == frame_end(&w, &stats), "ceiling frame 1 end returns the command error");
	CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "ceiling frame 2 begin");
	CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == info.transient_status, "ceiling frame 2 transient_status TRANSIENT_RING_EXHAUSTED");
	CHECK(0u == transient_grows(&w, failures), "ceiling frame 2 grow count 0");
	(void)frame_acquire(&w);
	CHECK(RETURN_SUCCESS == frame_end(&w, &stats), "ceiling frame 2 end success");
	CHECK(0u == stats.transient_grew, "ceiling frame 2 transient_grew 0");
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w.engine, &mem, sizeof(mem)), "ceiling memory stats");
	CHECK(512u == mem.transient_segment_bytes, "ceiling: segment stays 512");
	world_close(&w, failures);

	/* 2. STAGING budget set to the current STAGING use: the growth (512 -> 1024) is refused by the budget */
	world_open_custom(&w, 1, 512, ABYSSAL_TRANSIENT_GROWTH_AUTO, failures);
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w.engine, &mem, sizeof(mem)), "budget memory stats");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_STAGING, mem.category[ABYSSAL_MEMORY_STAGING].current),
	      "budget: STAGING set to current use");
	CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "budget frame 1 begin");
	CHECK(RETURN_SUCCESS == info.transient_status, "budget frame 1 transient_status success");
	CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == transient_pass(&w, 1, size_1024, data, offsets), "budget: 1024 over 512 refused at pass_end");
	CHECK(NULL == data[0], "budget: refused alloc data NULL");
	CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == frame_end(&w, &stats), "budget frame 1 end returns the command error");
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w.engine, &mem, sizeof(mem)), "budget memory stats before refused growth");
	const uint64_t refusals_before = mem.category[ABYSSAL_MEMORY_STAGING].refusals;
	CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "budget frame 2 begin");
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == info.transient_status, "budget frame 2 transient_status MEMORY_BUDGET_EXCEEDED");
	CHECK(0u == transient_grows(&w, failures), "budget frame 2 grow count 0");
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w.engine, &mem, sizeof(mem)), "budget memory stats after refused growth");
	CHECK(refusals_before + 1u == mem.category[ABYSSAL_MEMORY_STAGING].refusals, "budget: STAGING refusals +1 for the refused growth");
	(void)frame_acquire(&w);
	CHECK(RETURN_SUCCESS == frame_end(&w, &stats), "budget frame 2 end success");
	CHECK(0u == stats.transient_grew, "budget frame 2 transient_grew 0");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_STAGING, ABYSSAL_MEMORY_UNLIMITED), "budget: STAGING unlimited");
	CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "budget frame 3 begin");
	CHECK(RETURN_SUCCESS == info.transient_status, "budget frame 3 transient_status success after budget raised");
	CHECK(1u == transient_grows(&w, failures), "budget frame 3 grow count 1");
	CHECK(RETURN_SUCCESS == transient_pass(&w, 1, size_1024, data, offsets), "budget: 1024 alloc succeeds after growth");
	CHECK(NULL != data[0], "budget: 1024 alloc after growth got data");
	CHECK(RETURN_SUCCESS == frame_end(&w, &stats), "budget frame 3 end success");
	CHECK(1u == stats.transient_grew, "budget frame 3 transient_grew 1");
	CHECK(1024u == stats.transient_used, "budget frame 3 transient_used 1024");
	/* A new episode after a successful growth warns again (one WARNING per episode, not per ring) */
	{
		const uint32_t size_4096[1] = { 4096 };
		CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w.engine, &mem, sizeof(mem)), "budget: memory stats before the second episode");
		CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_STAGING, mem.category[ABYSSAL_MEMORY_STAGING].current),
		      "budget: STAGING set to current use again");
		CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "budget frame 4 begin");
		CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == transient_pass(&w, 1, size_4096, data, offsets), "budget: 4096 over 1024 refused");
		CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == frame_end(&w, &stats), "budget frame 4 end returns the command error");
		const uint32_t warnings = w.gpu->log_warnings;
		CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "budget frame 5 begin");
		CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == info.transient_status, "budget frame 5: second episode refused");
		CHECK(warnings + 1u == w.gpu->log_warnings, "budget frame 5: the second episode logs its own WARNING");
		(void)frame_acquire(&w);
		(void)frame_end(&w, &stats);
	}
	world_close(&w, failures);

	/* 3. Ring user failure: the growth must allocate a new descriptor set for the binding set naming the ring */
	world_open_custom(&w, 1, 512, ABYSSAL_TRANSIENT_GROWTH_AUTO, failures);
	abyssal_engine_binding_set_entry entries[2];
	abyssal_engine_texture tex;
	abyssal_engine_sampler samp;
	abyssal_engine_binding_set_desc bsd;
	bsd_init(&w, &bsd, entries, &tex, &samp);
	abyssal_engine_binding_set bs = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &bs), "ring user binding set created");
	/* Two empty frames first: the engine releases its creation-time host blocks at the first frame_begin after the
	 * binding set's first frame (measured without any refusal), so the baseline below is taken after that. */
	empty_frames(&w, 2);
	CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "ring user frame 1 begin");
	CHECK(RETURN_SUCCESS == info.transient_status, "ring user frame 1 transient_status success");
	CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == transient_pass(&w, 1, size_1024, data, offsets), "ring user: 1024 over 512 refused at pass_end");
	CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == frame_end(&w, &stats), "ring user frame 1 end returns the command error");
	const uint32_t buffers_before = w.gpu->buffers_live;
	const long blocks_before = w.allocator.live_blocks;
	w.gpu->fail_binding_set_allocs = 1;
	CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "ring user frame 2 begin");
	CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == info.transient_status, "ring user frame 2 transient_status GPU_OUT_OF_MEMORY");
	CHECK(0u == transient_grows(&w, failures), "ring user frame 2 grow count 0");
	CHECK(buffers_before == w.gpu->buffers_live, "ring user: failed growth releases the new ring buffer (buffers_live unchanged)");
	CHECK(blocks_before == w.allocator.live_blocks, "ring user: failed growth keeps no host block (live_blocks unchanged)");
	CHECK(RETURN_SUCCESS == abyssal_engine_binding_set_status(w.engine, bs), "ring user: old binding set still usable after refused growth");
	(void)frame_acquire(&w);
	CHECK(RETURN_SUCCESS == frame_end(&w, &stats), "ring user frame 2 end success");
	CHECK(0u == stats.transient_grew, "ring user frame 2 transient_grew 0");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, bs), "destroy ring user binding set");
	empty_frames(&w, 3);
	world_close(&w, failures);

	printf("  ok transient ring refused growth (ceiling, STAGING budget, ring user failure)\n");
}

static void tweak_alignment_64(abyssal_engine_config* config, fake_gpu* gpu)
{
	(void)config;
	gpu->uniform_alignment = 64;
}

static uint64_t staging_refusals(world* w, int* failures)
{
	abyssal_engine_memory_stats mem;
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w->engine, &mem, sizeof(mem)), "memory stats (refusals)");
	return mem.category[ABYSSAL_MEMORY_STAGING].refusals;
}

static void test_transient_ring_retry_and_alignment(int* failures)
{
	/* Case 1: a growth refused by the STAGING budget is retried every retry_frames frames; one WARNING per episode */
	{
		world w;
		abyssal_engine_frame_info info;
		abyssal_engine_memory_stats mem;
		const uint32_t sizes_1024[1] = { 1024 };
		void* data[1] = { NULL };
		uint32_t offsets[1] = { 0 };

		world_open_custom(&w, 1, 512, ABYSSAL_TRANSIENT_GROWTH_AUTO, failures);
		CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w.engine, &mem, sizeof(mem)), "retry case: memory stats before the budget");
		CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_STAGING, mem.category[ABYSSAL_MEMORY_STAGING].current),
		      "retry case: STAGING budget set to its current use");
		const uint64_t refusals0 = staging_refusals(&w, failures);

		/* Frame 1: 1024 over the 512 segment is refused and marks a pending growth (no attempt yet) */
		CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "retry case: frame 1 begin");
		CHECK(RETURN_SUCCESS == info.transient_status, "retry case: frame 1 no growth attempted yet");
		CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == transient_pass(&w, 1, sizes_1024, data, offsets), "retry case: frame 1 1024 over 512 refused");
		CHECK(NULL == data[0], "retry case: frame 1 refused alloc data NULL");
		CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == frame_end(&w, NULL), "retry case: frame 1 end returns the command error");
		CHECK(0u == w.gpu->log_warnings, "retry case: no WARNING before the first growth attempt");

		/* Frame 2: the first growth attempt is refused by the budget: one WARNING, one refusal */
		const uint32_t warnings0 = w.gpu->log_warnings;
		CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "retry case: frame 2 begin");
		CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == info.transient_status, "retry case: frame 2 growth refused by the budget");
		CHECK(1u == w.gpu->log_warnings - warnings0, "retry case: frame 2 logs exactly one WARNING");
		CHECK(refusals0 + 1u == staging_refusals(&w, failures), "retry case: frame 2 is one growth attempt (one refusal)");
		CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == transient_pass(&w, 1, sizes_1024, data, offsets), "retry case: frame 2 1024 still refused");
		CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == frame_end(&w, NULL), "retry case: frame 2 end returns the command error");

		/* Retry interval: the next attempt is due retry_frames frames after frame 2, so it is made by the last of the
		 * retry_frames frames that follow (frame 2 + retry_frames). No other frame attempts a growth. */
		const uint32_t retry_frames = w.engine->tuning.transient_growth_retry_frames;
		for(uint32_t k = 1; k <= retry_frames; k++)
		{
			CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "retry case: retry frame begin");
			CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == info.transient_status, "retry case: retry frame growth still refused");
			CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == transient_pass(&w, 1, sizes_1024, data, offsets), "retry case: retry frame 1024 still refused");
			CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == frame_end(&w, NULL), "retry case: retry frame end returns the command error");
			/* One WARNING per episode: the retries of the same episode log nothing */
			CHECK(warnings0 + 1u == w.gpu->log_warnings, "retry case: no new WARNING during the episode");
			/* Refusals rise only on the attempt: 1 more (frame 2 + retry_frames) */
			CHECK(refusals0 + 1u + (k == retry_frames ? 1u : 0u) == staging_refusals(&w, failures), "retry case: refusals rise only on the retry attempt");
		}
		CHECK(refusals0 + 2u == staging_refusals(&w, failures), "retry case: exactly two growth attempts in total (frame 2 and the retry)");
		world_close(&w, failures);
	}

	/* Case 2: reserve before the device (no surface): counted now, applied with the device */
	{
		world w;
		abyssal_engine_frame_info info;
		abyssal_engine_frame_stats stats;
		abyssal_engine_memory_stats mem;
		const uint32_t sizes_4096[1] = { 4096 };
		void* data[1] = { NULL };
		uint32_t offsets[1] = { 0 };

		world_open_custom(&w, 0 /* no surface: no device yet */, 512, ABYSSAL_TRANSIENT_GROWTH_AUTO, failures);
		CHECK(RETURN_SUCCESS == abyssal_engine_reserve_transient(w.engine, 4096), "reserve before the device: success");
		CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w.engine, &mem, sizeof(mem)), "reserve before the device: memory stats");
		CHECK(1u == mem.transient_grow_count, "reserve before the device: transient_grow_count 1");
		/* transient_segment_bytes is not checked here: engine.h documents it only for a ring (0 without ring) and the
		 * engine reports it only once the ring buffer exists (device), so the 4096 is checked after the first frame. */

		abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 64);
		CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &ev, 1), "reserve before the device: SURFACE_CREATED");

		CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "reserve before the device: frame begin");
		CHECK(RETURN_SUCCESS == info.transient_status, "reserve before the device: transient_status success");
		CHECK(RETURN_SUCCESS == transient_pass(&w, 1, sizes_4096, data, offsets), "reserve before the device: 4096 alloc succeeds");
		CHECK(NULL != data[0], "reserve before the device: 4096 alloc got data");
		CHECK(RETURN_SUCCESS == frame_end(&w, &stats), "reserve before the device: frame end");
		CHECK(0u == stats.transient_grew, "reserve before the device: stats.transient_grew 0 (no growth)");
		CHECK(4096u == stats.transient_used, "reserve before the device: stats.transient_used 4096");
		CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w.engine, &mem, sizeof(mem)), "reserve before the device: memory stats after frame");
		CHECK(1u == mem.transient_grow_count, "reserve before the device: still one growth (the reserve)");
		CHECK(4096u == mem.transient_segment_bytes, "reserve before the device: transient_segment_bytes 4096 with the device ring");
		world_close(&w, failures);
	}

	/* Case 3: the device uniform alignment (64) sets the ring offsets */
	{
		world w;
		abyssal_engine_frame_info info;
		abyssal_engine_frame_stats stats;
		const uint32_t sizes_16x2[2] = { 16, 16 };
		void* data[2] = { NULL, NULL };
		uint32_t offsets[2] = { 0, 0 };

		world_open_tweaked(&w, 1, 512, ABYSSAL_TRANSIENT_GROWTH_AUTO, tweak_alignment_64, failures);
		CHECK(RETURN_SUCCESS == transient_begin(&w, &info), "alignment: frame begin");
		CHECK(RETURN_SUCCESS == transient_pass(&w, 2, sizes_16x2, data, offsets), "alignment: two 16 allocs in one pass succeed");
		CHECK(NULL != data[0] && NULL != data[1], "alignment: two 16 allocs got data");
		CHECK(64u == offsets[1] - offsets[0], "alignment: offsets differ by exactly 64");
		CHECK(0u == offsets[0] % 64u && 0u == offsets[1] % 64u, "alignment: both offsets multiples of 64");
		CHECK(RETURN_SUCCESS == frame_end(&w, &stats), "alignment: frame end");
		CHECK(80u == stats.transient_used, "alignment: stats.transient_used 80");
		world_close(&w, failures);
	}

	printf("  ok transient ring retry interval, reserve before the device, device alignment\n");
}

/* Pipeline with two descriptor sets: set 0 = set0 (caller's layout), set 1 = {b0 UNIFORM_BUFFER_DYNAMIC VERTEX}. */
typedef struct two_set_pipeline
{
	frame_test_pipeline base;
	abyssal_engine_descriptor_binding set1_binding;
	abyssal_engine_descriptor_set_layout_desc layouts[2];
} two_set_pipeline;

static void two_set_pipeline_init(two_set_pipeline* p, const abyssal_engine_descriptor_set_layout_desc* set0)
{
	frame_test_pipeline_init(&(p->base), 0, 0);
	memset(&(p->set1_binding), 0, sizeof(p->set1_binding));
	p->set1_binding.binding = 0;
	p->set1_binding.type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC;
	p->set1_binding.count = 1;
	p->set1_binding.stage_flags = ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX);
	p->layouts[0] = *set0;
	p->layouts[1].bindings = &(p->set1_binding);
	p->layouts[1].binding_count = 1;
	p->base.desc.layout.set_layouts = p->layouts;
	p->base.desc.layout.set_layout_count = 2;
}

/* One pass of the disturbance scenario; destroy_first: set A bound at set 0 then destroyed in the pass, set B bound
 * at set 0 instead. Then set 1 is bound under a pipeline whose set 0 layout differs (Vulkan disturbs set 0), and the
 * draw with the first pipeline must find set 0 unbound. Returns pass_end's status. */
static abyssal_engine_status disturbance_pass(world* w, abyssal_engine_graphics_pipeline p2, abyssal_engine_graphics_pipeline p3,
                                              abyssal_engine_binding_set set_a, abyssal_engine_binding_set set_b,
                                              abyssal_engine_binding_set set_1, int destroy_first, int* failures)
{
	abyssal_engine_status status = GRAPHICS_COMMAND_EXCEPTION;
	abyssal_engine_cmd* cmd = NULL;
	const uint32_t zero = 0;
	const uint32_t draws_before = w->gpu->draws;
	frame_begin(w);
	abyssal_engine_acquired_frame* frame = frame_acquire(w);
	CHECK(NULL != frame, "disturbance: frame acquired");
	if(NULL != frame && RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd))
	{
		abyssal_engine_cmd_bind_pipeline(cmd, p2);
		abyssal_engine_cmd_bind_binding_set(cmd, 0, set_a, 1, &zero);
		if(destroy_first)
		{
			CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w->engine, set_a), "disturbance: set A destroyed in the pass");
			abyssal_engine_cmd_bind_binding_set(cmd, 0, set_b, 1, &zero);
		}
		abyssal_engine_cmd_bind_pipeline(cmd, p3);
		abyssal_engine_cmd_bind_binding_set(cmd, 1, set_1, 1, &zero);
		abyssal_engine_cmd_bind_pipeline(cmd, p2);
		abyssal_engine_cmd_bind_binding_set(cmd, 1, set_1, 1, &zero);
		abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
		status = abyssal_engine_pass_end(cmd);
	}
	CHECK(status == frame_end(w, NULL), "disturbance: frame end returns the pass error");
	CHECK(draws_before == w->gpu->draws, "disturbance: refused draw not recorded");
	return status;
}

/* Vulkan disturbance rules in the encoder: binding set 1 under a pipeline whose set 0 layout differs unbinds set 0,
 * and a set bound again at an index clears the "destroyed" mark of the set it replaces. Control: the same sequence
 * without the disturbing pipeline draws. */
static void test_encoder_set_disturbance(int* failures)
{
	world w;
	world_open(&w, 1, failures);
	abyssal_engine_descriptor_binding image_binding;
	memset(&image_binding, 0, sizeof(image_binding));
	image_binding.binding = 0;
	image_binding.type = ABYSSAL_DESCRIPTOR_COMBINED_IMAGE_SAMPLER;
	image_binding.count = 1;
	image_binding.stage_flags = ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_FRAGMENT);
	const abyssal_engine_descriptor_set_layout_desc image_layout = { &image_binding, 1 };
	two_set_pipeline d2;
	two_set_pipeline d3;
	two_set_pipeline_init(&d2, &(w.pipe_desc.set_layout)); /* set 0 = the world layout {b0 dynamic UBO, b1 image} */
	two_set_pipeline_init(&d3, &image_layout);              /* set 0 differs, set 1 identical */
	abyssal_engine_graphics_pipeline p2 = { 0 };
	abyssal_engine_graphics_pipeline p3 = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w.engine, &(d2.base.desc), &p2), "disturbance: pipeline 2 created");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w.engine, &(d3.base.desc), &p3), "disturbance: pipeline 3 created");

	abyssal_engine_binding_set_entry entries[2];
	abyssal_engine_texture tex;
	abyssal_engine_sampler samp;
	abyssal_engine_binding_set_desc bsd;
	bsd_init(&w, &bsd, entries, &tex, &samp);
	bsd.pipeline = p2;
	abyssal_engine_binding_set set_a = { 0 };
	abyssal_engine_binding_set set_b = { 0 };
	abyssal_engine_binding_set set_a2 = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &set_a), "disturbance: set A created");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &set_b), "disturbance: set B created");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &set_a2), "disturbance: set A2 created");
	abyssal_engine_binding_set_entry ring_entry;
	memset(&ring_entry, 0, sizeof(ring_entry));
	ring_entry.binding = 0;
	ring_entry.range = 16;
	abyssal_engine_binding_set_desc set1_desc;
	memset(&set1_desc, 0, sizeof(set1_desc));
	set1_desc.pipeline = p2;
	set1_desc.set_index = 1;
	set1_desc.entries = &ring_entry;
	set1_desc.entry_count = 1;
	abyssal_engine_binding_set set_1 = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &set1_desc, &set_1), "disturbance: set 1 created");
	empty_frames(&w, 2);

	/* Control: the same sequence with pipeline 2 in place of pipeline 3 draws (nothing disturbed). */
	{
		abyssal_engine_cmd* cmd = NULL;
		const uint32_t zero = 0;
		const uint32_t draws_before = w.gpu->draws;
		abyssal_engine_status status = GRAPHICS_COMMAND_EXCEPTION;
		frame_begin(&w);
		abyssal_engine_acquired_frame* frame = frame_acquire(&w);
		CHECK(NULL != frame, "disturbance control: frame acquired");
		if(NULL != frame && RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd))
		{
			abyssal_engine_cmd_bind_pipeline(cmd, p2);
			abyssal_engine_cmd_bind_binding_set(cmd, 0, set_a, 1, &zero);
			abyssal_engine_cmd_bind_binding_set(cmd, 1, set_1, 1, &zero);
			abyssal_engine_cmd_bind_binding_set(cmd, 1, set_1, 1, &zero);
			abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
			status = abyssal_engine_pass_end(cmd);
		}
		CHECK(RETURN_SUCCESS == status && RETURN_SUCCESS == frame_end(&w, NULL), "disturbance control: draw with both sets accepted");
		CHECK(draws_before + 1u == w.gpu->draws, "disturbance control: one draw recorded");
	}

	CHECK(GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION == disturbance_pass(&w, p2, p3, set_a, set_b, set_1, 0, failures),
	      "set 1 bound under a pipeline with another set 0 layout unbinds set 0 (missing set at the draw)");
	CHECK(GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION == disturbance_pass(&w, p2, p3, set_a2, set_b, set_1, 1, failures),
	      "a set bound again at set 0 clears the destroyed mark: the disturbed set 0 is missing, not destroyed");

	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, set_b) && RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, set_a)
	      && RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, set_1), "disturbance: sets destroyed");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, tex) && RETURN_SUCCESS == abyssal_engine_destroy_sampler(w.engine, samp),
	      "disturbance: texture and sampler destroyed");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, p2) && RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, p3),
	      "disturbance: pipelines destroyed");
	empty_frames(&w, 3);
	world_close(&w, failures);
	printf("  ok encoder set disturbance (lower set unbound by an incompatible pipeline layout, destroyed mark cleared on rebind)\n");
}

static void test_destroy_in_flight(int* failures)
{
	world w;
	world_open(&w, 1, failures);

	abyssal_engine_texture tex = { 0 };
	abyssal_engine_texture_desc td = { ABYSSAL_FORMAT_RGBA8_UNORM, 4, 4, 1, ABYSSAL_TEXTURE_USAGE_SAMPLED, 0, NULL, NULL, ABYSSAL_TEXTURE_SIZE_FIXED};
	CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(w.engine, &td, &tex), "create texture for in-flight destroy");

	frame_begin(&w);
	(void)frame_acquire(&w);
	/* Destroy texture while frame is in flight */
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, tex), "destroy texture in flight");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_texture_status(w.engine, tex), "texture handle invalid at once after destroy");
	CHECK(1u == w.gpu->textures_live, "fake object still live until serial retires");
	CHECK(RETURN_SUCCESS == frame_end(&w, NULL), "frame end with the texture destroyed in flight");

	empty_frames(&w, 3);
	CHECK(0u == w.gpu->textures_live, "fake object released after serial retires");

	/* Binding set (ring entry, texture, sampler) used by one frame, then destroyed outside a frame */
	const uint32_t binding_sets_before = w.gpu->binding_sets_live;
	const uint32_t samplers_before = w.gpu->samplers_live;

	abyssal_engine_texture bs_tex = { 0 };
	abyssal_engine_texture_desc bs_td = { ABYSSAL_FORMAT_RGBA8_UNORM, 4, 4, 1, ABYSSAL_TEXTURE_USAGE_SAMPLED, 0, NULL, "inflight-bs-tex", ABYSSAL_TEXTURE_SIZE_FIXED};
	CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(w.engine, &bs_td, &bs_tex) && 0u != bs_tex.id, "create texture for the binding set");
	abyssal_engine_sampler samp = { 0 };
	abyssal_engine_sampler_desc sd = { 0 };
	sd.debug_name = "inflight-samp";
	CHECK(RETURN_SUCCESS == abyssal_engine_create_sampler(w.engine, &sd, &samp) && 0u != samp.id, "create sampler for the binding set");

	abyssal_engine_binding_set_entry entries[2];
	memset(entries, 0, sizeof(entries));
	entries[0].binding = 0;
	entries[0].range = 16;
	entries[1].binding = 1;
	entries[1].texture = bs_tex;
	entries[1].sampler = samp;

	abyssal_engine_binding_set_desc bsd;
	memset(&bsd, 0, sizeof(bsd));
	bsd.pipeline = w.pipeline;
	bsd.set_index = 0;
	bsd.entries = entries;
	bsd.entry_count = 2;
	bsd.debug_name = "inflight-bs";

	abyssal_engine_binding_set bs = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &bs) && 0u != bs.id, "create binding set in flight test");

	/* One frame using the binding set: pass, pipeline, ring allocation, binding set, pass end, frame end */
	frame_begin(&w);
	abyssal_engine_acquired_frame* frame = frame_acquire(&w);
	CHECK(NULL != frame, "binding set frame acquired");
	if(NULL != frame)
	{
		abyssal_engine_cmd* cmd = NULL;
		const abyssal_engine_status begin = abyssal_engine_pass_begin(frame, NULL, &cmd);
		CHECK(RETURN_SUCCESS == begin, "binding set frame pass_begin");
		if(RETURN_SUCCESS == begin)
		{
			void* ptr = NULL;
			uint32_t offset = 0;
			abyssal_engine_cmd_bind_pipeline(cmd, w.pipeline);
			abyssal_engine_cmd_transient_alloc(cmd, 16, &ptr, &offset);
			CHECK(NULL != ptr, "binding set frame transient alloc 16 got data");
			abyssal_engine_cmd_bind_binding_set(cmd, 0, bs, 1, &offset);
			CHECK(RETURN_SUCCESS == abyssal_engine_pass_end(cmd), "binding set frame pass_end");
		}
	}
	CHECK(RETURN_SUCCESS == frame_end(&w, NULL), "binding set frame_end");
	CHECK(binding_sets_before + 1u == w.gpu->binding_sets_live, "binding set live on the fake GPU after its frame");
	CHECK(samplers_before + 1u == w.gpu->samplers_live, "sampler live on the fake GPU after its frame");

	/* Destroy outside a frame: handles invalid at once, fake objects kept until the GPU retires the frames */
	CHECK(RETURN_SUCCESS == abyssal_engine_binding_set_status(w.engine, bs), "binding set usable before destroy");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, bs), "destroy binding set outside a frame");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(w.engine, samp), "destroy sampler outside a frame");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_binding_set_status(w.engine, bs), "binding set handle invalid at once after destroy");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_sampler_status(w.engine, samp), "sampler handle invalid at once after destroy");
	CHECK(binding_sets_before + 1u == w.gpu->binding_sets_live, "binding set still live on the fake GPU right after destroy");
	CHECK(samplers_before + 1u == w.gpu->samplers_live, "sampler still live on the fake GPU right after destroy");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, bs_tex), "destroy binding set texture outside a frame");

	empty_frames(&w, 3);
	CHECK(binding_sets_before == w.gpu->binding_sets_live, "binding sets back to the pre-creation value after 3 empty frames");
	CHECK(samplers_before == w.gpu->samplers_live, "samplers back to the pre-creation value after 3 empty frames");
	CHECK(0u == w.gpu->textures_live, "all textures released after 3 empty frames");

	world_close(&w, failures);
	printf("  ok destroy in flight and deferred release\n");
}

static void test_zero_allocation(int* failures)
{
	world w;
	world_open(&w, 1, failures);
	pregrow_pools(&w);

	/* Warm up */
	empty_frames(&w, 3);

	g_counting = 1;
	unsigned long before = g_alloc_calls;

	frame_begin(&w);
	abyssal_engine_acquired_frame* frame = frame_acquire(&w);
	abyssal_engine_cmd* cmd = NULL;
	if(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd))
	{
		void* ptr = NULL;
		uint32_t offset = 0;
		abyssal_engine_cmd_transient_alloc(cmd, 64, &ptr, &offset);
		abyssal_engine_pass_end(cmd);
	}
	(void)frame_end(&w, NULL);

	unsigned long after = g_alloc_calls;
	g_counting = 0;

	CHECK(after == before, "zero allocation between frame_begin and frame_end");

	world_close(&w, failures);
	printf("  ok zero allocation on the frame path\n");
}

static void test_leak_report(int* failures)
{
	world w;
	world_open(&w, 1, failures);

	abyssal_engine_texture tex = { 0 };
	abyssal_engine_texture_desc td = { ABYSSAL_FORMAT_RGBA8_UNORM, 4, 4, 1, ABYSSAL_TEXTURE_USAGE_SAMPLED, 0, NULL, "leaky-tex", ABYSSAL_TEXTURE_SIZE_FIXED};
	CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(w.engine, &td, &tex) && 0u != tex.id, "leaky texture created");

	abyssal_engine_sampler sam = { 0 };
	abyssal_engine_sampler_desc sd = { 0 };
	sd.debug_name = "leaky-sampler";
	CHECK(RETURN_SUCCESS == abyssal_engine_create_sampler(w.engine, &sd, &sam) && 0u != sam.id, "leaky sampler created");

	abyssal_engine_binding_set bs = { 0 };
	abyssal_engine_binding_set_entry entries[2];
	abyssal_engine_texture bs_tex;
	abyssal_engine_sampler bs_samp;
	abyssal_engine_binding_set_desc bsd;
	bsd_init(&w, &bsd, entries, &bs_tex, &bs_samp);
	bsd.debug_name = "leaky-bs";
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &bs) && 0u != bs.id, "leaky binding set created");

	/* One frame: the texture uploads, the samplers and the set reach the fake device */
	frame_begin(&w);
	CHECK(NULL != frame_acquire(&w), "frame acquired before the leak check");
	CHECK(RETURN_SUCCESS == frame_end(&w, NULL), "frame ended before the leak check");
	CHECK(2u == w.gpu->textures_live && 2u == w.gpu->samplers_live && 1u == w.gpu->binding_sets_live, "2 textures, 2 samplers, 1 set live before destroy");

	w.gpu->log_warnings = 0;
	fake_gpu* gpu = w.gpu;
	abyssal_engine_destroy(w.engine);

	/* One WARNING per leak: the pipeline of world_open (never destroyed here), the 2 textures, the 2 samplers, the set */
	CHECK(6u == gpu->log_warnings, "six leak warnings at destroy (pipeline, 2 textures, 2 samplers, 1 set)");
	CHECK(0u == gpu->log_unbalanced && 0u == gpu->log_errors, "no out-of-balance warning and no error at destroy");
	CHECK(0u == gpu->textures_live && 0u == gpu->samplers_live && 0u == gpu->binding_sets_live, "textures, samplers and sets released");
	CHECK(0u == gpu->set_layouts_live && 0u == gpu->descriptor_pools_live && 0u == gpu->buffers_live, "set layouts, pools and buffers released");
	CHECK(0 == w.allocator.live_blocks && 0u == w.allocator.live_bytes, "host allocator balance 0");
	free(gpu);
	printf("  ok leak report at destroy\n");
}

static void test_host_allocation_failure_sweep(int* failures)
{
	world w;
	world_open(&w, 1, failures);
	pregrow_pools(&w);

	/* Texture: host allocation k fails, for each k, until the create succeeds */
	unsigned char data[4 * 4 * 4];
	memset(data, 0x3C, sizeof(data));
	int texture_ok = 0;
	unsigned long k = 1;
	for(; k <= 64 && !texture_ok; k++)
	{
		abyssal_engine_texture_desc td = { ABYSSAL_FORMAT_RGBA8_UNORM, 4, 4, 1, ABYSSAL_TEXTURE_USAGE_SAMPLED, 0, data, "sweep-tex", ABYSSAL_TEXTURE_SIZE_FIXED};
		abyssal_engine_texture t = { 99 };
		const long blocks = w.allocator.live_blocks;
		const uint32_t prepared = w.gpu->textures_prepared;
		w.allocator.calls = 0;
		w.allocator.fail_at = k;
		const abyssal_engine_status status = abyssal_engine_create_texture(w.engine, &td, &t);
		w.allocator.fail_at = 0;
		if(RETURN_SUCCESS == status)
		{
			texture_ok = 1;
			CHECK(0u != t.id, "sweep texture: success returns a handle");
			(void)abyssal_engine_destroy_texture(w.engine, t);
			empty_frames(&w, 3);
		}
		else
		{
			CHECK(MEMORY_ALLOCATION_EXCEPTION == status, "sweep texture: failure is MEMORY_ALLOCATION_EXCEPTION");
			CHECK(0u == t.id, "sweep texture: failed create leaves handle 0");
			CHECK(blocks == w.allocator.live_blocks, "sweep texture: every host block given back");
			CHECK(prepared == w.gpu->textures_prepared, "sweep texture: no texture prepared on failure");
		}
	}
	CHECK(texture_ok, "sweep texture: ended by success");

	/* Binding set: warm up once (set layout cache, descriptor pool), then sweep */
	abyssal_engine_texture tex = { 0 };
	abyssal_engine_sampler samp = { 0 };
	abyssal_engine_texture_desc td = { ABYSSAL_FORMAT_RGBA8_UNORM, 4, 4, 1, ABYSSAL_TEXTURE_USAGE_SAMPLED, 0, NULL, "sweep-bs-tex", ABYSSAL_TEXTURE_SIZE_FIXED};
	abyssal_engine_sampler_desc sd = { 0 };
	sd.debug_name = "sweep-bs-samp";
	CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(w.engine, &td, &tex), "sweep binding set: texture created");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_sampler(w.engine, &sd, &samp), "sweep binding set: sampler created");

	abyssal_engine_binding_set_entry entries[2];
	memset(entries, 0, sizeof(entries));
	entries[0].binding = 0;
	entries[0].range = 16;
	entries[1].binding = 1;
	entries[1].texture = tex;
	entries[1].sampler = samp;
	abyssal_engine_binding_set_desc bsd;
	memset(&bsd, 0, sizeof(bsd));
	bsd.pipeline = w.pipeline;
	bsd.set_index = 0;
	bsd.entries = entries;
	bsd.entry_count = 2;
	bsd.debug_name = "sweep-bs";

	abyssal_engine_binding_set warm = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w.engine, &bsd, &warm), "sweep binding set: warm-up create");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(w.engine, warm), "sweep binding set: warm-up destroy");
	empty_frames(&w, 3);

	int set_ok = 0;
	for(k = 1; k <= 64 && !set_ok; k++)
	{
		abyssal_engine_binding_set bs = { 99 };
		const long blocks = w.allocator.live_blocks;
		w.allocator.calls = 0;
		w.allocator.fail_at = k;
		const abyssal_engine_status status = abyssal_engine_create_binding_set(w.engine, &bsd, &bs);
		w.allocator.fail_at = 0;
		if(RETURN_SUCCESS == status)
		{
			set_ok = 1;
			CHECK(0u != bs.id, "sweep binding set: success returns a handle");
			(void)abyssal_engine_destroy_binding_set(w.engine, bs);
			empty_frames(&w, 3);
		}
		else
		{
			CHECK(MEMORY_ALLOCATION_EXCEPTION == status, "sweep binding set: failure is MEMORY_ALLOCATION_EXCEPTION");
			CHECK(0u == bs.id, "sweep binding set: failed create leaves handle 0");
			CHECK(blocks == w.allocator.live_blocks, "sweep binding set: every host block given back");
		}
	}
	CHECK(set_ok, "sweep binding set: ended by success");

	(void)abyssal_engine_destroy_texture(w.engine, tex);
	(void)abyssal_engine_destroy_sampler(w.engine, samp);
	empty_frames(&w, 3);
	world_close(&w, failures);
	printf("  ok host allocation failure sweep (texture, binding set)\n");
}

/* Device without samplerAnisotropy: set before the device exists (caps are read at device creation). */
static void tweak_no_anisotropy(abyssal_engine_config* config, fake_gpu* gpu)
{
	(void)config;
	gpu->no_anisotropy = 1;
}

/* Host, sampler and GPU counters compared before and after a refused sampler create. */
typedef struct aniso_snapshot
{
	uint32_t samplers_live;
	uint32_t live_samplers;
	long host_blocks;
	size_t host_bytes;
	uint64_t host_current;
} aniso_snapshot;

static aniso_snapshot aniso_take(const world* w, int* failures)
{
	aniso_snapshot s;
	abyssal_engine_memory_stats mem;
	memset(&s, 0, sizeof(s));
	s.samplers_live = w->gpu->samplers_live;
	s.host_blocks = w->allocator.live_blocks;
	s.host_bytes = w->allocator.live_bytes;
	s.host_current = account(w, MEMORY_CATEGORY_HOST)->current;
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(w->engine, &mem, sizeof(mem)), "memory stats (aniso snapshot)");
	s.live_samplers = mem.live[ABYSSAL_RESOURCE_SAMPLER];
	return s;
}

static int aniso_equal(const aniso_snapshot* a, const aniso_snapshot* b)
{
	return 0 == memcmp(a, b, sizeof(*a));
}

/** Header of a slot of a resource pool (the free list links live there). */
static resource_slot_header* aniso_slot_header(const resource_pool* pool, uint32_t index)
{
	return (resource_slot_header*)((unsigned char*)resource_pool_payload(pool, index) - pool->payload_offset);
}

/* Anisotropy above 1 without samplerAnisotropy: GRAPHICS_SAMPLER_UNSUPPORTED_EXCEPTION, nothing kept; with the feature it is clamped. */
static void test_sampler_anisotropy_device(int* failures)
{
	world w;
	abyssal_engine_sampler_desc sd;
	abyssal_engine_sampler s;
	aniso_snapshot before, after;

	/* 1. Device WITHOUT samplerAnisotropy (surface 1: device exists when the sampler is created) */
	world_open_tweaked(&w, 1, 256, ABYSSAL_TRANSIENT_GROWTH_AUTO, tweak_no_anisotropy, failures);
	memset(&sd, 0, sizeof(sd));
	s.id = 0;
	{
		abyssal_engine_sampler warm = { 0 };
		CHECK(RETURN_SUCCESS == abyssal_engine_create_sampler(w.engine, &sd, &warm) && 0u != warm.id, "no-aniso: warm-up sampler created");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(w.engine, warm), "no-aniso: warm-up sampler destroyed");
		empty_frames(&w, 3);
	}
	CHECK(0u == w.gpu->samplers_live, "no-aniso: no sampler live after warm-up");
	before = aniso_take(&w, failures);

	/* 1a. max_anisotropy 16 is refused: exact status, handle 0, nothing kept */
	sd.max_anisotropy = 16.0f;
	sd.debug_name = "aniso";
	s.id = 77;
	w.gpu->last_sampler_anisotropy = -1.0f;
	CHECK(GRAPHICS_SAMPLER_UNSUPPORTED_EXCEPTION == abyssal_engine_create_sampler(w.engine, &sd, &s) && 0u == s.id,
	      "no-aniso: anisotropy 16 -> GRAPHICS_SAMPLER_UNSUPPORTED_EXCEPTION, handle 0");
	CHECK(-1.0f == w.gpu->last_sampler_anisotropy, "no-aniso: refused create never reaches the fake renderer");
	after = aniso_take(&w, failures);
	CHECK(aniso_equal(&before, &after), "no-aniso: refusal keeps samplers_live, host blocks/bytes, HOST current and live[SAMPLER] unchanged");

	/* 1b. max_anisotropy 1 and 0 mean off: success, anisotropy 1 sent to the device */
	sd.debug_name = NULL;
	{
		const float off[2] = { 1.0f, 0.0f };
		for(int i = 0; i < 2; i++)
		{
			abyssal_engine_sampler ok = { 0 };
			sd.max_anisotropy = off[i];
			w.gpu->last_sampler_anisotropy = -1.0f;
			CHECK(RETURN_SUCCESS == abyssal_engine_create_sampler(w.engine, &sd, &ok) && 0u != ok.id, "no-aniso: off anisotropy created");
			CHECK(1.0f == w.gpu->last_sampler_anisotropy, "no-aniso: off anisotropy sent to the device as 1.0");
			CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(w.engine, ok), "no-aniso: off sampler destroyed");
		}
	}
	empty_frames(&w, 3);
	CHECK(0u == w.gpu->samplers_live, "no-aniso: off samplers reclaimed");

	/* 1c. A refusal gives its slot back without spending a generation (resource_pool.h: rollback keeps the generation) */
	{
		resource_pool* pool = &(w.engine->samplers.pool);
		abyssal_engine_sampler a = { 0 };
		abyssal_engine_sampler b = { 0 };
		sd.max_anisotropy = 0.0f;
		CHECK(RETURN_SUCCESS == abyssal_engine_create_sampler(w.engine, &sd, &a) && 0u != a.id, "no-aniso rollback: sampler A created");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(w.engine, a), "no-aniso rollback: sampler A destroyed");
		empty_frames(&w, 3);
		CHECK(RESOURCE_POOL_NO_SLOT != pool->free_head, "no-aniso rollback: free list not empty");
		const uint32_t head = pool->free_head;
		const uint32_t second = aniso_slot_header(pool, head)->next_free;
		CHECK(RESOURCE_POOL_NO_SLOT != second, "no-aniso rollback: two free slots");
		const uint64_t head_handle = resource_pool_handle(pool, head);
		const uint64_t second_handle = resource_pool_handle(pool, second);

		sd.max_anisotropy = 16.0f;
		sd.debug_name = "aniso";
		s.id = 77;
		CHECK(GRAPHICS_SAMPLER_UNSUPPORTED_EXCEPTION == abyssal_engine_create_sampler(w.engine, &sd, &s) && 0u == s.id,
		      "no-aniso rollback: refusal");
		CHECK(second == pool->free_head, "no-aniso rollback: refused slot went to the free list tail (FIFO)");
		CHECK(head_handle == resource_pool_handle(pool, head), "no-aniso rollback: refused slot keeps its generation");

		sd.max_anisotropy = 0.0f;
		sd.debug_name = NULL;
		CHECK(RETURN_SUCCESS == abyssal_engine_create_sampler(w.engine, &sd, &b) && 0u != b.id, "no-aniso rollback: sampler B created");
		CHECK(second_handle == b.id, "no-aniso rollback: B takes the next free slot with its generation (no generation spent)");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(w.engine, b), "no-aniso rollback: sampler B destroyed");
		empty_frames(&w, 3);
	}
	CHECK(0u == w.gpu->samplers_live, "no-aniso: nothing live after rollback checks");
	world_close(&w, failures);

	/* 1d. Sampler created BEFORE the device: the check runs at device arrival (status, nothing on the GPU) */
	world_open_tweaked(&w, 0, 256, ABYSSAL_TRANSIENT_GROWTH_AUTO, tweak_no_anisotropy, failures);
	sd.max_anisotropy = 16.0f;
	sd.debug_name = "pending";
	s.id = 0;
	w.gpu->last_sampler_anisotropy = -1.0f;
	CHECK(RETURN_SUCCESS == abyssal_engine_create_sampler(w.engine, &sd, &s) && 0u != s.id, "no-aniso pre-device: create with 16 succeeds before device");
	CHECK(0u == w.gpu->samplers_live, "no-aniso pre-device: nothing on the GPU before device");
	abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 64);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &ev, 1), "no-aniso pre-device: SURFACE_CREATED");
	lifecycle_frame(&w, failures);
	CHECK(GRAPHICS_SAMPLER_UNSUPPORTED_EXCEPTION == abyssal_engine_sampler_status(w.engine, s), "no-aniso pre-device: status UNSUPPORTED after device");
	CHECK(0u == w.gpu->samplers_live, "no-aniso pre-device: no sampler live on the GPU");
	CHECK(-1.0f == w.gpu->last_sampler_anisotropy, "no-aniso pre-device: no sampler created on the device");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(w.engine, s), "no-aniso pre-device: destroy returns success");
	empty_frames(&w, 3);
	world_close(&w, failures);

	/* 2. Device WITH samplerAnisotropy (default fake caps: maxSamplerAnisotropy 16) */
	world_open(&w, 1, failures);
	abyssal_engine_sampler s16 = { 0 };
	abyssal_engine_sampler s64 = { 0 };
	memset(&sd, 0, sizeof(sd));

	/* 2a. 16 is accepted and sent as is */
	sd.max_anisotropy = 16.0f;
	sd.debug_name = "aniso16";
	w.gpu->last_sampler_anisotropy = -1.0f;
	CHECK(RETURN_SUCCESS == abyssal_engine_create_sampler(w.engine, &sd, &s16) && 0u != s16.id, "aniso: 16 created");
	CHECK(16.0f == w.gpu->last_sampler_anisotropy, "aniso: 16 sent to the device as 16");
	CHECK(1u == w.gpu->samplers_live, "aniso: one sampler live after 16");

	/* 2b. 64 is clamped to the device maximum (16) */
	sd.max_anisotropy = 64.0f;
	sd.debug_name = "aniso64";
	w.gpu->last_sampler_anisotropy = -1.0f;
	CHECK(RETURN_SUCCESS == abyssal_engine_create_sampler(w.engine, &sd, &s64) && 0u != s64.id, "aniso: 64 created");
	CHECK(16.0f == w.gpu->last_sampler_anisotropy, "aniso: 64 clamped to the device maximum 16");
	CHECK(2u == w.gpu->samplers_live, "aniso: two samplers live after 64");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(w.engine, s16), "aniso: destroy 16");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(w.engine, s64), "aniso: destroy 64");
	empty_frames(&w, 3);
	CHECK(0u == w.gpu->samplers_live, "aniso: both reclaimed");

	/* 2c. Injected GPU failure on an anisotropic create: exact status, handle 0, nothing kept, then the same create succeeds */
	sd.max_anisotropy = 8.0f;
	sd.debug_name = "aniso-oom";
	before = aniso_take(&w, failures);
	w.gpu->fail_sampler_creates = 1;
	s.id = 77;
	CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == abyssal_engine_create_sampler(w.engine, &sd, &s) && 0u == s.id,
	      "aniso failure: GPU_OUT_OF_MEMORY_EXCEPTION, handle 0");
	CHECK(0u == w.gpu->fail_sampler_creates, "aniso failure: injected failure consumed once");
	after = aniso_take(&w, failures);
	CHECK(aniso_equal(&before, &after), "aniso failure: samplers_live, host blocks/bytes, HOST current, live[SAMPLER] unchanged");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_sampler(w.engine, &sd, &s) && 0u != s.id, "aniso failure: the same create then succeeds");
	CHECK(8.0f == w.gpu->last_sampler_anisotropy, "aniso failure: the retry sent 8");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(w.engine, s), "aniso failure: sampler destroyed");
	empty_frames(&w, 3);
	CHECK(0u == w.gpu->samplers_live, "aniso failure: nothing live at the end");
	world_close(&w, failures);
	printf("  ok sampler anisotropy on a device without the feature (refused, off, slot rollback, pre-device) and with it (clamped, injected failure)\n");
}

int main(void)
{
	int failure_count = 0;
	int* failures = &failure_count;
	printf("Abyssal Engine S6 resources tests (fake renderer)\n");
	test_texture_lifecycle(failures);
	test_texture_paths(failures);
	test_device_arrival_failures(failures);
	test_failure_injection(failures);
	test_host_allocation_failure_sweep(failures);
	test_budget_refusal(failures);
	test_set_layout_cache(failures);
	test_descriptor_pools_extensible(failures);
	test_descriptor_pool_reuse(failures);
	test_binding_set_bind_validation(failures);
	test_encoder_draw_binding_rules(failures);
	test_encoder_bind_rules(failures);
	test_binding_set_create_refusals(failures);
	test_descriptor_write_contents(failures);
	test_update_binding_set(failures);
	test_binding_set_edge_paths(failures);
	test_transient_ring(failures);
	test_encoder_transient_and_dynamic_buffers(failures);
	test_transient_ring_refused_growth(failures);
	test_transient_ring_retry_and_alignment(failures);
	test_encoder_set_disturbance(failures);
	test_destroy_in_flight(failures);
	test_zero_allocation(failures);
	test_leak_report(failures);
	test_sampler_anisotropy_device(failures);
	if(0 != failure_count)
	{
		printf("%d S6 resources test failure(s)\n", failure_count);
		return 1;
	}
	printf("All S6 resources tests passed\n");
	return 0;
}
