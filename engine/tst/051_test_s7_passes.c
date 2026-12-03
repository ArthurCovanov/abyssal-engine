/**
 * @file    051_test_s7_passes.c
 * @brief   S7 render targets and application passes (engine API v14) on the
 *          fake renderer: offscreen pass then sampled by a swapchain pass,
 *          pipeline / pass compatibility, sampled-target guard, several colour
 *          targets + depth, swapchain-sized targets following resizes, budget
 *          refusals, failure injection, destroy in flight, zero allocation.
 *
 * @details The fake renderer keeps render target bytes in host memory: a pass
 *          with load CLEAR fills an RGBA8 target with its clear value, so the
 *          contents are asserted. A new combination of targets takes one HOST
 *          block from the engine allocator (stands for the render pass /
 *          framebuffer cache entry of the Vulkan backend).
 *
 * @par Français
 *          Tests S7 (cibles de rendu, passes applicatives) sur le faux renderer.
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

/* ------------------------------------------------------------------ */
/* Allocation interception (ld --wrap)                                 */
/* ------------------------------------------------------------------ */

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
	unsigned long calls;     /* allocate calls since the engine was created */
	unsigned long fail_at;   /* 0 = never; N = the N-th allocate call returns NULL */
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
/* World: engine on the fake GPU, a 64x64 surface                      */
/* ------------------------------------------------------------------ */

/** A pipeline description with its own attachment formats and an optional sampled set. */
typedef struct s7_pipeline
{
	frame_test_pipeline base;
	abyssal_engine_format formats[ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS];
	abyssal_engine_descriptor_binding binding;
	abyssal_engine_descriptor_set_layout_desc set_layout;
} s7_pipeline;

typedef struct world
{
	fake_gpu* gpu;
	abyssal_engine* engine;
	counting_allocator allocator;
	uint64_t now;
} world;

/** Optional change of the config and the fake GPU before abyssal_engine_create. */
typedef void (*world_tweak)(abyssal_engine_config* config, fake_gpu* gpu);

static void world_open_tweaked(world* w, int surface, world_tweak tweak, int* failures)
{
	abyssal_engine_host host;
	abyssal_engine_config config;
	memset(w, 0, sizeof(*w));
	w->gpu = frame_test_gpu_new();
	frame_test_host(&host, w->gpu);
	host.log = fake_gpu_log;
	abyssal_engine_config_init(&config);
	config.sim_step_ns = STEP_NS;
	config.transient_ring_bytes = 256;
	config.memory.policy = ABYSSAL_MEMORY_POLICY_CONTROLLED; /* no budget set = no ceiling until a test sets one */
	config.allocator.user = &(w->allocator);
	config.allocator.allocate = test_allocate;
	config.allocator.release = test_release;
	if(NULL != tweak)
		tweak(&config, w->gpu);
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &(w->engine)) && NULL != w->engine, "create engine on fake GPU");
	w->now = 1000;
	if(surface)
	{
		abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 64);
		CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w->engine, &ev, 1), "SURFACE_CREATED 64x64");
	}
}

static void world_open(world* w, int surface, int* failures)
{
	world_open_tweaked(w, surface, NULL, failures);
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

/** GPU bytes of application resources (infrastructure excluded). */
static uint64_t gpu_resources(const world* w)
{
	const memory_category_account* gpu = account(w, MEMORY_CATEGORY_GPU);
	return gpu->current - gpu->infra_current;
}

/** Pipeline drawing into color_count targets of formats[] (+ depth_format), optionally sampling one
 *  COMBINED_IMAGE_SAMPLER at set 0 binding 0 (fragment). */
static void s7_pipeline_init(s7_pipeline* p, const abyssal_engine_format* formats, uint32_t color_count, abyssal_engine_format depth_format,
                             int samples)
{
	frame_test_pipeline_init(&(p->base), 0, 0);
	memset(p->formats, 0, sizeof(p->formats));
	if(0u < color_count)
		memcpy(p->formats, formats, (size_t)color_count * sizeof(abyssal_engine_format));
	p->base.desc.attachments.color_formats = (0u < color_count) ? p->formats : NULL;
	p->base.desc.attachments.color_attachment_count = color_count;
	p->base.desc.attachments.depth_format = depth_format;
	if(samples)
	{
		memset(&(p->binding), 0, sizeof(p->binding));
		p->binding.binding = 0;
		p->binding.type = ABYSSAL_DESCRIPTOR_COMBINED_IMAGE_SAMPLER;
		p->binding.count = 1;
		p->binding.stage_flags = FT_FRAGMENT_BIT;
		p->set_layout.bindings = &(p->binding);
		p->set_layout.binding_count = 1;
		p->base.desc.layout.set_layouts = &(p->set_layout);
		p->base.desc.layout.set_layout_count = 1;
	}
}

static abyssal_engine_graphics_pipeline make_pipeline(world* w, const abyssal_engine_format* formats, uint32_t color_count,
                                                      abyssal_engine_format depth_format, int samples, int* failures)
{
	s7_pipeline p;
	abyssal_engine_graphics_pipeline handle = { 0 };
	s7_pipeline_init(&p, formats, color_count, depth_format, samples);
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w->engine, &(p.base.desc), &handle) && 0u != handle.id, "pipeline created");
	return handle;
}

/** Render target description (one level, no data). size_mode SWAPCHAIN: width = height = 0. */
static abyssal_engine_texture_desc rt_desc(abyssal_engine_format format, uint32_t width, uint32_t height, uint32_t usage,
                                           abyssal_engine_texture_size_mode size_mode, const char* name)
{
	abyssal_engine_texture_desc d;
	memset(&d, 0, sizeof(d));
	d.format = format;
	d.width = width;
	d.height = height;
	d.mip_levels = 1;
	d.usage = usage;
	d.size_mode = size_mode;
	d.debug_name = name;
	return d;
}

static abyssal_engine_texture make_rt(world* w, abyssal_engine_format format, uint32_t width, uint32_t height, uint32_t usage,
                                      abyssal_engine_texture_size_mode size_mode, const char* name, int* failures)
{
	abyssal_engine_texture_desc d = rt_desc(format, width, height, usage, size_mode, name);
	abyssal_engine_texture t = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(w->engine, &d, &t) && 0u != t.id, "render target created");
	return t;
}

/** Backend part of a live texture (fake renderer white box); NULL when the handle is stale. */
static const struct renderer_texture* backend_of(const world* w, abyssal_engine_texture t)
{
	uint32_t slot = 0;
	if(!texture_store_find(&(w->engine->textures), t, &slot))
		return NULL;
	return texture_store_backend(&(w->engine->textures), slot);
}

/** Store entry of a live texture (white box); NULL when the handle is stale. */
static const texture_entry* entry_of(const world* w, abyssal_engine_texture t)
{
	uint32_t slot = 0;
	if(!texture_store_find(&(w->engine->textures), t, &slot))
		return NULL;
	return texture_store_entry(&(w->engine->textures), slot);
}

/** Binding set sampling texture t at set 0 binding 0 of pipeline p. */
static abyssal_engine_binding_set make_sampling_set(world* w, abyssal_engine_graphics_pipeline p, abyssal_engine_texture t,
                                                    abyssal_engine_sampler s, int* failures)
{
	abyssal_engine_binding_set_entry entry;
	abyssal_engine_binding_set_desc d;
	abyssal_engine_binding_set set = { 0 };
	memset(&entry, 0, sizeof(entry));
	entry.binding = 0;
	entry.texture = t;
	entry.sampler = s;
	memset(&d, 0, sizeof(d));
	d.pipeline = p;
	d.set_index = 0;
	d.entries = &entry;
	d.entry_count = 1;
	d.debug_name = "sampling-set";
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(w->engine, &d, &set) && 0u != set.id, "sampling binding set created");
	return set;
}

static abyssal_engine_sampler make_sampler(world* w, int* failures)
{
	abyssal_engine_sampler_desc d;
	abyssal_engine_sampler s = { 0 };
	memset(&d, 0, sizeof(d));
	CHECK(RETURN_SUCCESS == abyssal_engine_create_sampler(w->engine, &d, &s) && 0u != s.id, "sampler created");
	return s;
}

static abyssal_engine_color_target color_target(abyssal_engine_texture t, abyssal_engine_load_op load, abyssal_engine_store_op store,
                                                float r, float g, float b, float a)
{
	abyssal_engine_color_target c;
	memset(&c, 0, sizeof(c));
	c.texture = t;
	c.load = load;
	c.store = store;
	c.clear[0] = r;
	c.clear[1] = g;
	c.clear[2] = b;
	c.clear[3] = a;
	return c;
}

/** frame_begin + acquire (NULL when the frame is skipped). */
static abyssal_engine_acquired_frame* begin_frame(world* w)
{
	abyssal_engine_acquired_frame* frame = NULL;
	abyssal_engine_frame_skip skip = ABYSSAL_FRAME_SKIP_ERROR;
	w->now += STEP_NS;
	(void)abyssal_engine_frame_begin(w->engine, w->now, NULL, 0, NULL, 0);
	(void)abyssal_engine_frame_acquire(w->engine, &frame, &skip);
	return (ABYSSAL_FRAME_RENDERED == skip) ? frame : NULL;
}

static void empty_frames(world* w, uint32_t n)
{
	for(uint32_t i = 0; i < n; i++)
	{
		(void)begin_frame(w);
		(void)abyssal_engine_frame_end(w->engine, NULL, 0);
	}
}

/** Every texel of the RGBA8 level 0 of t equals rgba. */
static int texels_equal(const world* w, abyssal_engine_texture t, uint32_t width, uint32_t height, const unsigned char rgba[4])
{
	const unsigned char* bytes = fake_texture_level(backend_of(w, t), 0);
	if(NULL == bytes)
		return 0;
	for(uint32_t i = 0; i < width * height; i++)
	{
		if(0 != memcmp(bytes + 4u * i, rgba, 4))
			return 0;
	}
	return 1;
}

/* ------------------------------------------------------------------ */
/* 1. Offscreen pass, then sampled by a swapchain pass                 */
/* ------------------------------------------------------------------ */

static void test_offscreen_then_swapchain(int* failures)
{
	world w;
	abyssal_engine_frame_stats stats;
	abyssal_engine_cmd* cmd = NULL;
	world_open(&w, 1, failures);
	const abyssal_engine_format rgba8 = ABYSSAL_FORMAT_RGBA8_UNORM;
	const uint64_t gpu_before = gpu_resources(&w);
	abyssal_engine_texture rt = make_rt(&w, rgba8, 32, 16, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET | ABYSSAL_TEXTURE_USAGE_SAMPLED,
	                                    ABYSSAL_TEXTURE_SIZE_FIXED, "scene", failures);
	const texture_entry* entry = entry_of(&w, rt);
	CHECK(NULL != entry && DEVICE_OBJECT_READY == entry->state, "render target READY at once (device exists)");
	{
		const unsigned char texel[4] = { 1, 2, 3, 4 };
		const abyssal_engine_texture_region region = { 0, 0, 0, 1, 1 };
		const uint32_t uploads = w.engine->textures.upload_count;
		CHECK(GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION == abyssal_engine_update_texture(w.engine, rt, &region, texel)
		      && uploads == w.engine->textures.upload_count, "update_texture on a render target refused, nothing queued");
	}
	CHECK(NULL != entry && gpu_resources(&w) - gpu_before == fake_gpu_texture_logical_size(&(entry->desc)) && 32u * 16u * 4u <= gpu_resources(&w) - gpu_before,
	      "render target bytes counted in GPU (logical size of the fake driver)");
	abyssal_engine_graphics_pipeline offscreen = make_pipeline(&w, &rgba8, 1, ABYSSAL_FORMAT_NONE, 0, failures);
	abyssal_engine_graphics_pipeline present = make_pipeline(&w, NULL, 0, ABYSSAL_FORMAT_NONE, 1, failures);
	abyssal_engine_sampler sampler = make_sampler(&w, failures);
	abyssal_engine_binding_set set = make_sampling_set(&w, present, rt, sampler, failures);

	for(int frame_index = 0; frame_index < 3; frame_index++)
	{
		fake_gpu_clear_trace(w.gpu);
		abyssal_engine_acquired_frame* frame = begin_frame(&w);
		CHECK(NULL != frame, "frame acquired");
		/* Pass 1: render target cleared to red, drawn */
		abyssal_engine_color_target scene = color_target(rt, ABYSSAL_LOAD_CLEAR, ABYSSAL_STORE_KEEP, 1.0f, 0.0f, 0.0f, 1.0f);
		abyssal_engine_pass_desc scene_pass = { &scene, 1, NULL };
		CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, &scene_pass, &cmd) && NULL != cmd, "offscreen pass_begin");
		CHECK(1 == fake_texture_pass_state(backend_of(&w, rt)), "render target in the attachment state during its pass");
		abyssal_engine_cmd_bind_pipeline(cmd, offscreen);
		abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
		CHECK(RETURN_SUCCESS == abyssal_engine_pass_end(cmd), "offscreen pass_end");
		const unsigned char red[4] = { 0xFF, 0x00, 0x00, 0xFF };
		CHECK(texels_equal(&w, rt, 32, 16, red), "every texel of the render target holds the clear colour");
		CHECK(2 == fake_texture_pass_state(backend_of(&w, rt)) && fake_texture_layout_ready(backend_of(&w, rt)),
		      "sampled render target moved to shader read after its pass");
		CHECK(32u == w.gpu->last_target_width && 16u == w.gpu->last_target_height && 1u == w.gpu->last_target_count
		      && 0u == w.gpu->last_has_depth && 0u == w.gpu->last_used_swapchain, "renderer got the 32x16 offscreen target");
		/* Pass 2: the swapchain image, sampling the render target */
		CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd), "swapchain pass_begin");
		abyssal_engine_cmd_bind_pipeline(cmd, present);
		abyssal_engine_cmd_bind_binding_set(cmd, 0, set, 0, NULL);
		abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
		CHECK(RETURN_SUCCESS == abyssal_engine_pass_end(cmd), "swapchain pass_end");
		CHECK(RETURN_SUCCESS == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)), "frame_end");
		CHECK(2u == stats.passes && 1u == stats.rendered, "two passes, no default pass added, frame presented");
		CHECK(2u == frame_test_count(w.gpu, "draw"), "both draws recorded");
		const char* first = strstr(w.gpu->trace, "pass_targets 1 32x16");
		const char* second = strstr(w.gpu->trace, "pass_begin ");
		CHECK(NULL != first && NULL != second && first < second, "offscreen pass recorded before the swapchain pass");
	}
	CHECK(1u == w.gpu->pass_combinations, "one target combination cached over three frames");

	/* An offscreen pass alone: frame_end adds the default pass so the acquired image is presented */
	fake_gpu_clear_trace(w.gpu);
	abyssal_engine_acquired_frame* frame = begin_frame(&w);
	abyssal_engine_color_target only = color_target(rt, ABYSSAL_LOAD_DONT_CARE, ABYSSAL_STORE_KEEP, 0, 0, 0, 0);
	abyssal_engine_pass_desc only_pass = { &only, 1, NULL };
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, &only_pass, &cmd), "offscreen-only pass_begin");
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_end(cmd), "offscreen-only pass_end");
	const unsigned char red_kept[4] = { 0xFF, 0x00, 0x00, 0xFF };
	CHECK(texels_equal(&w, rt, 32, 16, red_kept), "DONT_CARE pass does not clear (fake keeps the bytes)");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)) && 2u == stats.passes && 1u == stats.rendered,
	      "offscreen-only frame: the default swapchain pass is added and presented");
	CHECK(1u == frame_test_count(w.gpu, "pass_begin 0x0000000000000000 0x0000000000000000 0x0000000000000000 0x000000003f800000\n"),
	      "default pass clears the swapchain image to opaque black");
	CHECK(2u == w.gpu->pass_combinations, "DONT_CARE is another combination (load op in the render pass key)");
	world_close(&w, failures);
	printf("  ok offscreen pass sampled by a swapchain pass\n");
}

/* ------------------------------------------------------------------ */
/* 2. Pipeline / pass compatibility, sampled-target guard              */
/* ------------------------------------------------------------------ */

/** One pass on desc (NULL = default) binding pipeline p, then a draw: returns the pass_end status;
 *  *draws = draws recorded in the pass. */
static abyssal_engine_status bind_in_pass(world* w, const abyssal_engine_pass_desc* desc, abyssal_engine_graphics_pipeline p,
                                          abyssal_engine_binding_set set, unsigned* draws, abyssal_engine_status* frame_status)
{
	abyssal_engine_cmd* cmd = NULL;
	fake_gpu_clear_trace(w->gpu);
	abyssal_engine_acquired_frame* frame = begin_frame(w);
	abyssal_engine_status status = abyssal_engine_pass_begin(frame, desc, &cmd);
	if(RETURN_SUCCESS == status)
	{
		abyssal_engine_cmd_bind_pipeline(cmd, p);
		if(0u != set.id)
			abyssal_engine_cmd_bind_binding_set(cmd, 0, set, 0, NULL);
		abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
		status = abyssal_engine_pass_end(cmd);
	}
	*frame_status = abyssal_engine_frame_end(w->engine, NULL, 0);
	*draws = frame_test_count(w->gpu, "draw");
	return status;
}

static void test_pipeline_pass_compatibility(int* failures)
{
	world w;
	unsigned draws = 0;
	abyssal_engine_status frame_status = RETURN_ERROR;
	const abyssal_engine_binding_set no_set = { 0 };
	world_open(&w, 1, failures);
	const abyssal_engine_format rgba8 = ABYSSAL_FORMAT_RGBA8_UNORM;
	const abyssal_engine_format rgba16 = ABYSSAL_FORMAT_RGBA16_FLOAT;
	abyssal_engine_texture color = make_rt(&w, rgba8, 16, 16, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET | ABYSSAL_TEXTURE_USAGE_SAMPLED,
	                                       ABYSSAL_TEXTURE_SIZE_FIXED, "color", failures);
	abyssal_engine_texture depth = make_rt(&w, ABYSSAL_FORMAT_D32_FLOAT, 16, 16, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET,
	                                       ABYSSAL_TEXTURE_SIZE_FIXED, "depth", failures);
	abyssal_engine_graphics_pipeline swap_p = make_pipeline(&w, NULL, 0, ABYSSAL_FORMAT_NONE, 0, failures);
	abyssal_engine_graphics_pipeline rgba8_p = make_pipeline(&w, &rgba8, 1, ABYSSAL_FORMAT_NONE, 0, failures);
	abyssal_engine_graphics_pipeline rgba16_p = make_pipeline(&w, &rgba16, 1, ABYSSAL_FORMAT_NONE, 0, failures);
	abyssal_engine_graphics_pipeline rgba8_d32_p = make_pipeline(&w, &rgba8, 1, ABYSSAL_FORMAT_D32_FLOAT, 0, failures);
	abyssal_engine_graphics_pipeline rgba8_d16_p = make_pipeline(&w, &rgba8, 1, ABYSSAL_FORMAT_D16_UNORM, 0, failures);
	abyssal_engine_graphics_pipeline depth_only_p = make_pipeline(&w, NULL, 0, ABYSSAL_FORMAT_D32_FLOAT, 0, failures);
	abyssal_engine_graphics_pipeline sampling_rgba8_p = make_pipeline(&w, &rgba8, 1, ABYSSAL_FORMAT_NONE, 1, failures);
	abyssal_engine_sampler sampler = make_sampler(&w, failures);
	abyssal_engine_binding_set set = make_sampling_set(&w, sampling_rgba8_p, color, sampler, failures);

	abyssal_engine_color_target c = color_target(color, ABYSSAL_LOAD_CLEAR, ABYSSAL_STORE_KEEP, 0, 0, 0, 1);
	abyssal_engine_depth_target d;
	memset(&d, 0, sizeof(d));
	d.texture = depth;
	d.load = ABYSSAL_LOAD_CLEAR;
	d.store = ABYSSAL_STORE_DONT_CARE;
	d.clear_depth = 1.0f;
	abyssal_engine_pass_desc color_pass = { &c, 1, NULL };
	abyssal_engine_pass_desc color_depth_pass = { &c, 1, &d };
	abyssal_engine_pass_desc depth_pass = { NULL, 0, &d };

	/* Matching pipelines draw */
	CHECK(RETURN_SUCCESS == bind_in_pass(&w, NULL, swap_p, no_set, &draws, &frame_status) && 1u == draws && RETURN_SUCCESS == frame_status,
	      "swapchain pipeline in the default pass");
	CHECK(RETURN_SUCCESS == bind_in_pass(&w, &color_pass, rgba8_p, no_set, &draws, &frame_status) && 1u == draws, "RGBA8 pipeline in an RGBA8 pass");
	CHECK(RETURN_SUCCESS == bind_in_pass(&w, &color_depth_pass, rgba8_d32_p, no_set, &draws, &frame_status) && 1u == draws,
	      "RGBA8 + D32 pipeline in an RGBA8 + D32 pass");
	CHECK(RETURN_SUCCESS == bind_in_pass(&w, &depth_pass, depth_only_p, no_set, &draws, &frame_status) && 1u == draws, "depth-only pipeline in a depth-only pass");

	/* Mismatches: first error of the pass, returned by pass_end and frame_end, the draw is dropped */
	const struct { const abyssal_engine_pass_desc* pass; abyssal_engine_graphics_pipeline p; const char* what; } bad[] = {
		{ NULL, rgba8_p, "RGBA8 pipeline in the swapchain pass" },
		{ &color_pass, swap_p, "swapchain pipeline in an RGBA8 pass (same Vulkan format or not)" },
		{ &color_pass, rgba16_p, "RGBA16F pipeline in an RGBA8 pass" },
		{ &color_pass, rgba8_d32_p, "pipeline with depth in a pass without depth" },
		{ &color_depth_pass, rgba8_p, "pipeline without depth in a pass with depth" },
		{ &color_depth_pass, rgba8_d16_p, "D16 pipeline in a D32 pass" },
		{ &depth_pass, rgba8_d32_p, "colour pipeline in a depth-only pass" },
	};
	for(size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
	{
		const abyssal_engine_status status = bind_in_pass(&w, bad[i].pass, bad[i].p, no_set, &draws, &frame_status);
		CHECK(GRAPHICS_PASS_INCOMPATIBLE_EXCEPTION == status && GRAPHICS_PASS_INCOMPATIBLE_EXCEPTION == frame_status && 0u == draws, bad[i].what);
	}

	/* Sampled-target guard: a set naming a target of the open pass is refused; in another pass it binds */
	CHECK(GRAPHICS_PASS_TARGET_SAMPLED_EXCEPTION == bind_in_pass(&w, &color_pass, sampling_rgba8_p, set, &draws, &frame_status)
	      && GRAPHICS_PASS_TARGET_SAMPLED_EXCEPTION == frame_status && 0u == draws, "binding set naming a target of the pass refused");
	abyssal_engine_texture other = make_rt(&w, rgba8, 16, 16, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET, ABYSSAL_TEXTURE_SIZE_FIXED, "other", failures);
	abyssal_engine_color_target c2 = color_target(other, ABYSSAL_LOAD_CLEAR, ABYSSAL_STORE_KEEP, 0, 0, 0, 1);
	abyssal_engine_pass_desc other_pass = { &c2, 1, NULL };
	CHECK(RETURN_SUCCESS == bind_in_pass(&w, &other_pass, sampling_rgba8_p, set, &draws, &frame_status) && 1u == draws && RETURN_SUCCESS == frame_status,
	      "the same set binds in a pass that does not write its texture");
	world_close(&w, failures);
	printf("  ok pipeline / pass compatibility and sampled-target guard\n");
}

/* ------------------------------------------------------------------ */
/* 3. Several colour targets + depth, target rules at pass_begin       */
/* ------------------------------------------------------------------ */

static void max2_tweak(abyssal_engine_config* config, fake_gpu* gpu)
{
	(void)config;
	gpu->max_color_attachments = 2;
}

static void test_mrt_and_depth(int* failures)
{
	world w;
	abyssal_engine_cmd* cmd = NULL;
	abyssal_engine_frame_stats stats;
	world_open(&w, 1, failures);
	const abyssal_engine_format formats[3] = { ABYSSAL_FORMAT_RGBA8_UNORM, ABYSSAL_FORMAT_BGRA8_UNORM, ABYSSAL_FORMAT_R8_UNORM };
	abyssal_engine_texture t[3];
	for(int i = 0; i < 3; i++)
		t[i] = make_rt(&w, formats[i], 8, 4, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET, ABYSSAL_TEXTURE_SIZE_FIXED, "mrt", failures);
	abyssal_engine_texture depth = make_rt(&w, ABYSSAL_FORMAT_D24_UNORM_S8_UINT, 8, 4, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET,
	                                       ABYSSAL_TEXTURE_SIZE_FIXED, "depth", failures);
	abyssal_engine_graphics_pipeline p = make_pipeline(&w, formats, 3, ABYSSAL_FORMAT_D24_UNORM_S8_UINT, 0, failures);
	abyssal_engine_color_target c[3];
	c[0] = color_target(t[0], ABYSSAL_LOAD_CLEAR, ABYSSAL_STORE_KEEP, 0.0f, 1.0f, 0.0f, 1.0f);
	c[1] = color_target(t[1], ABYSSAL_LOAD_CLEAR, ABYSSAL_STORE_KEEP, 1.0f, 0.0f, 0.0f, 0.0f);
	c[2] = color_target(t[2], ABYSSAL_LOAD_CLEAR, ABYSSAL_STORE_DONT_CARE, 0.2f, 0.0f, 0.0f, 0.0f);
	abyssal_engine_depth_target d;
	memset(&d, 0, sizeof(d));
	d.texture = depth;
	d.load = ABYSSAL_LOAD_CLEAR;
	d.store = ABYSSAL_STORE_DONT_CARE;
	d.clear_depth = 1.0f;
	d.clear_stencil = 0x1FFu;
	abyssal_engine_pass_desc mrt = { c, 3, &d };

	abyssal_engine_acquired_frame* frame = begin_frame(&w);
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, &mrt, &cmd), "3 colour targets + D24S8 pass_begin");
	abyssal_engine_cmd_bind_pipeline(cmd, p);
	abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_end(cmd), "MRT pass_end");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)) && 2u == stats.passes, "MRT frame (+ default pass)");
	CHECK(3u == w.gpu->last_target_count && 1u == w.gpu->last_has_depth && 8u == w.gpu->last_target_width && 4u == w.gpu->last_target_height,
	      "renderer got 3 colours + depth, 8x4");
	const unsigned char green[4] = { 0x00, 0xFF, 0x00, 0xFF };
	const unsigned char red_bgra[4] = { 0x00, 0x00, 0xFF, 0x00 }; /* BGRA order of (1, 0, 0, 0) */
	CHECK(texels_equal(&w, t[0], 8, 4, green), "colour 0 (RGBA8) cleared to its own value");
	CHECK(texels_equal(&w, t[1], 8, 4, red_bgra), "colour 1 (BGRA8) cleared in BGRA order");
	const unsigned char* r8 = fake_texture_level(backend_of(&w, t[2]), 0);
	CHECK(NULL != r8 && 0x33 == r8[0] && 0x33 == r8[31], "colour 2 (R8) cleared to 0.2 = 0x33");
	CHECK(1 == fake_texture_pass_state(backend_of(&w, t[0])) || 2 == fake_texture_pass_state(backend_of(&w, t[0])), "colour 0 left its pass");

	/* Target rules (nothing recorded on refusal) */
	abyssal_engine_texture small = make_rt(&w, ABYSSAL_FORMAT_RGBA8_UNORM, 8, 2, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET, ABYSSAL_TEXTURE_SIZE_FIXED,
	                                       "small", failures);
	abyssal_engine_texture sampled_only = { 0 };
	abyssal_engine_texture_desc sd = rt_desc(ABYSSAL_FORMAT_RGBA8_UNORM, 8, 4, ABYSSAL_TEXTURE_USAGE_SAMPLED, ABYSSAL_TEXTURE_SIZE_FIXED, "sampled");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(w.engine, &sd, &sampled_only), "sampled-only texture");
	empty_frames(&w, 1);
	abyssal_engine_color_target bad_size[2] = { c[0], color_target(small, ABYSSAL_LOAD_CLEAR, ABYSSAL_STORE_KEEP, 0, 0, 0, 0) };
	abyssal_engine_color_target not_rt = color_target(sampled_only, ABYSSAL_LOAD_CLEAR, ABYSSAL_STORE_KEEP, 0, 0, 0, 0);
	abyssal_engine_color_target twice[2] = { c[0], c[0] };
	abyssal_engine_color_target depth_as_color = color_target(depth, ABYSSAL_LOAD_CLEAR, ABYSSAL_STORE_KEEP, 0, 0, 0, 0);
	abyssal_engine_depth_target color_as_depth = d;
	color_as_depth.texture = t[0];
	abyssal_engine_color_target with_swapchain[2] = { c[0], color_target((abyssal_engine_texture){ 0 }, ABYSSAL_LOAD_CLEAR, ABYSSAL_STORE_KEEP, 0, 0, 0, 1) };
	const struct { abyssal_engine_pass_desc pass; abyssal_engine_status expected; const char* what; } refused[] = {
		{ { bad_size, 2, NULL }, GRAPHICS_PASS_EXCEPTION, "targets of different sizes" },
		{ { &not_rt, 1, NULL }, GRAPHICS_PASS_EXCEPTION, "texture without RENDER_TARGET usage" },
		{ { twice, 2, NULL }, GRAPHICS_PASS_EXCEPTION, "same texture named twice" },
		{ { &depth_as_color, 1, NULL }, GRAPHICS_PASS_EXCEPTION, "depth format as a colour target" },
		{ { c, 1, &color_as_depth }, GRAPHICS_PASS_EXCEPTION, "colour format as the depth target" },
		{ { with_swapchain, 2, NULL }, GRAPHICS_PASS_EXCEPTION, "8x4 target with the 64x64 swapchain image" },
	};
	for(size_t i = 0; i < sizeof(refused) / sizeof(refused[0]); i++)
	{
		fake_gpu_clear_trace(w.gpu);
		frame = begin_frame(&w);
		cmd = (abyssal_engine_cmd*)1;
		const size_t mark = w.gpu->trace_length;
		CHECK(refused[i].expected == abyssal_engine_pass_begin(frame, &(refused[i].pass), &cmd) && NULL == cmd, refused[i].what);
		CHECK(mark == w.gpu->trace_length, "refused pass records nothing");
		CHECK(refused[i].expected == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)) && 1u == stats.passes, "frame_end returns the refusal, default pass only");
	}
	world_close(&w, failures);

	/* GPU limit maxColorAttachments (2 here): 3 colour targets refused, 2 accepted */
	world_open_tweaked(&w, 1, max2_tweak, failures);
	for(int i = 0; i < 3; i++)
		t[i] = make_rt(&w, ABYSSAL_FORMAT_RGBA8_UNORM, 8, 4, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET, ABYSSAL_TEXTURE_SIZE_FIXED, "mrt", failures);
	for(int i = 0; i < 3; i++)
		c[i] = color_target(t[i], ABYSSAL_LOAD_CLEAR, ABYSSAL_STORE_KEEP, 0, 0, 0, 0);
	abyssal_engine_pass_desc three = { c, 3, NULL };
	abyssal_engine_pass_desc two = { c, 2, NULL };
	frame = begin_frame(&w);
	CHECK(GRAPHICS_PASS_EXCEPTION == abyssal_engine_pass_begin(frame, &three, &cmd), "3 colour targets above maxColorAttachments 2 refused");
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, &two, &cmd), "2 colour targets at maxColorAttachments accepted");
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_end(cmd), "pass_end");
	CHECK(GRAPHICS_PASS_EXCEPTION == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)), "frame_end keeps the first error of the frame");
	world_close(&w, failures);
	printf("  ok several colour targets + depth, target rules\n");
}

/* ------------------------------------------------------------------ */
/* 4. Swapchain-sized targets follow the swapchain                     */
/* ------------------------------------------------------------------ */

static void test_swapchain_sized(int* failures)
{
	world w;
	abyssal_engine_cmd* cmd = NULL;
	world_open(&w, 0, failures); /* no surface yet */
	const uint64_t gpu_before = gpu_resources(&w);
	abyssal_engine_texture color = make_rt(&w, ABYSSAL_FORMAT_RGBA8_UNORM, 0, 0, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET | ABYSSAL_TEXTURE_USAGE_SAMPLED,
	                                       ABYSSAL_TEXTURE_SIZE_SWAPCHAIN, "screen-color", failures);
	abyssal_engine_texture depth = make_rt(&w, ABYSSAL_FORMAT_D32_FLOAT, 0, 0, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET, ABYSSAL_TEXTURE_SIZE_SWAPCHAIN,
	                                       "screen-depth", failures);
	CHECK(gpu_before == gpu_resources(&w), "no swapchain: nothing counted for swapchain-sized targets");
	CHECK(RETURN_SUCCESS == abyssal_engine_texture_status(w.engine, color), "no image yet but no failure either");
	abyssal_engine_graphics_pipeline sampling = make_pipeline(&w, NULL, 0, ABYSSAL_FORMAT_NONE, 1, failures);
	abyssal_engine_sampler sampler = make_sampler(&w, failures);
	abyssal_engine_binding_set set = make_sampling_set(&w, sampling, color, sampler, failures);

	const uint32_t warnings_before = w.gpu->log_warnings;
	const uint32_t errors_before = w.gpu->log_errors;
	const uint32_t prepares_before = w.gpu->texture_prepare_calls;
	abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 48);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &ev, 1), "SURFACE_CREATED 64x48");
	CHECK(warnings_before == w.gpu->log_warnings && errors_before == w.gpu->log_errors, "no warning / error: built for the swapchain only");
	CHECK(prepares_before + 2u == w.gpu->texture_prepare_calls, "one image prepared per target (not first at 0x0 with the device)");
	const texture_entry* ce = entry_of(&w, color);
	const texture_entry* de = entry_of(&w, depth);
	CHECK(NULL != ce && DEVICE_OBJECT_READY == ce->state && 64u == ce->desc.width && 48u == ce->desc.height, "colour target built at 64x48");
	CHECK(NULL != de && DEVICE_OBJECT_READY == de->state && 64u == de->desc.width && 48u == de->desc.height, "depth target built at 64x48");
	const uint64_t at_64x48 = gpu_resources(&w) - gpu_before;
	CHECK(NULL != ce && NULL != de && at_64x48 == fake_gpu_texture_logical_size(&(ce->desc)) + fake_gpu_texture_logical_size(&(de->desc)),
	      "both targets counted at their 64x48 logical size");

	abyssal_engine_color_target c = color_target(color, ABYSSAL_LOAD_CLEAR, ABYSSAL_STORE_KEEP, 0, 0, 1, 1);
	abyssal_engine_depth_target d;
	memset(&d, 0, sizeof(d));
	d.texture = depth;
	d.load = ABYSSAL_LOAD_CLEAR;
	d.store = ABYSSAL_STORE_DONT_CARE;
	d.clear_depth = 0.25f;
	abyssal_engine_pass_desc scene = { &c, 1, &d };
	abyssal_engine_acquired_frame* frame = begin_frame(&w);
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, &scene, &cmd) && 64u == w.gpu->last_target_width && 48u == w.gpu->last_target_height,
	      "pass on the swapchain-sized targets at 64x48");
	{
		const unsigned char* depth_bytes = fake_texture_level(backend_of(&w, depth), 0);
		float first = 0.0f, last = 0.0f;
		if(NULL != depth_bytes)
		{
			memcpy(&first, depth_bytes, sizeof(float));
			memcpy(&last, depth_bytes + (64u * 48u - 1u) * sizeof(float), sizeof(float));
		}
		CHECK(NULL != depth_bytes && 0.25f == first && 0.25f == last, "D32 depth target cleared to the clear_depth of the pass (0.25)");
	}
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_end(cmd) && RETURN_SUCCESS == abyssal_engine_frame_end(w.engine, NULL, 0), "frame");

	/* Resize: both targets follow, the binding set naming the colour target is rewritten */
	/* A plain sampled texture and a set naming it: never rewritten by a resize */
	abyssal_engine_texture plain = { 0 };
	abyssal_engine_texture_desc pd = rt_desc(ABYSSAL_FORMAT_RGBA8_UNORM, 4, 4, ABYSSAL_TEXTURE_USAGE_SAMPLED, ABYSSAL_TEXTURE_SIZE_FIXED, "plain");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(w.engine, &pd, &plain), "plain texture");
	abyssal_engine_binding_set plain_set = make_sampling_set(&w, sampling, plain, sampler, failures);
	(void)plain_set;
	empty_frames(&w, 1);
	const uint64_t plain_bytes = fake_gpu_texture_logical_size(&(entry_of(&w, plain)->desc));
	const uint32_t writes_before = w.gpu->descriptor_writes;
	ev = frame_test_event(ABYSSAL_EV_SURFACE_RESIZED, 100, 50);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &ev, 1), "SURFACE_RESIZED 100x50");
	empty_frames(&w, 1);
	ce = entry_of(&w, color);
	de = entry_of(&w, depth);
	CHECK(NULL != ce && DEVICE_OBJECT_READY == ce->state && 100u == ce->desc.width && 50u == ce->desc.height, "colour target rebuilt at 100x50");
	CHECK(NULL != de && 100u == de->desc.width && 50u == de->desc.height, "depth target rebuilt at 100x50");
	CHECK(NULL != ce && NULL != de && gpu_resources(&w) - gpu_before - plain_bytes == fake_gpu_texture_logical_size(&(ce->desc)) + fake_gpu_texture_logical_size(&(de->desc)),
	      "GPU bytes follow the new size (old images released)");
	CHECK(3u == w.gpu->textures_live, "three images live after the resize (two targets + the plain texture; old ones released)");
	CHECK(writes_before + 1u == w.gpu->descriptor_writes, "the binding set naming the colour target was rewritten once");
	frame = begin_frame(&w);
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, &scene, &cmd) && 100u == w.gpu->last_target_width && 50u == w.gpu->last_target_height,
	      "pass on the resized targets at 100x50");
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_end(cmd), "pass_end");
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd), "swapchain pass");
	abyssal_engine_cmd_bind_pipeline(cmd, sampling);
	abyssal_engine_cmd_bind_binding_set(cmd, 0, set, 0, NULL);
	abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_end(cmd) && RETURN_SUCCESS == abyssal_engine_frame_end(w.engine, NULL, 0),
	      "the rewritten set samples the resized target");

	/* Created while the surface is gone, the swapchain coming back with the SAME extent: built then */
	ev = frame_test_event(ABYSSAL_EV_SURFACE_DESTROYED, 0, 0);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &ev, 1), "SURFACE_DESTROYED");
	abyssal_engine_texture late = make_rt(&w, ABYSSAL_FORMAT_RGBA8_UNORM, 0, 0, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET, ABYSSAL_TEXTURE_SIZE_SWAPCHAIN,
	                                      "late-screen", failures);
	CHECK(NULL != entry_of(&w, late) && DEVICE_OBJECT_READY != entry_of(&w, late)->state, "no swapchain: the late target has no image");
	ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 100, 50);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &ev, 1), "SURFACE_CREATED 100x50 again");
	CHECK(NULL != entry_of(&w, late) && DEVICE_OBJECT_READY == entry_of(&w, late)->state && 100u == entry_of(&w, late)->desc.width
	      && 50u == entry_of(&w, late)->desc.height, "late target built with the swapchain of the same extent");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, late), "late target destroyed");

	/* A set naming a target left without image (refused at a resize) cannot be bound */
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, account(&w, MEMORY_CATEGORY_GPU)->current),
	      "GPU budget at the current use");
	ev = frame_test_event(ABYSSAL_EV_SURFACE_RESIZED, 200, 100);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &ev, 1), "SURFACE_RESIZED 200x100 under the budget");
	empty_frames(&w, 1);
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_texture_status(w.engine, color), "colour target refused at the resize");
	frame = begin_frame(&w);
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd), "swapchain pass");
	abyssal_engine_cmd_bind_pipeline(cmd, sampling);
	abyssal_engine_cmd_bind_binding_set(cmd, 0, set, 0, NULL);
	abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
	CHECK(GRAPHICS_RESOURCE_UNREADY_EXCEPTION == abyssal_engine_pass_end(cmd), "set naming the target without image refused: GRAPHICS_RESOURCE_UNREADY_EXCEPTION");
	CHECK(GRAPHICS_RESOURCE_UNREADY_EXCEPTION == abyssal_engine_frame_end(w.engine, NULL, 0), "frame_end returns it");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, 0), "GPU budget lifted");
	ev = frame_test_event(ABYSSAL_EV_SURFACE_RESIZED, 100, 50);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &ev, 1), "SURFACE_RESIZED 100x50 again");
	empty_frames(&w, 1);
	CHECK(RETURN_SUCCESS == abyssal_engine_texture_status(w.engine, color), "colour target rebuilt once the budget allows it");

	/* Same size again: nothing rebuilt / même taille : rien de reconstruit */
	const uint32_t prepares = w.gpu->texture_prepare_calls;
	ev = frame_test_event(ABYSSAL_EV_SURFACE_RESIZED, 100, 50);
	(void)abyssal_engine_handle_events(w.engine, &ev, 1);
	empty_frames(&w, 2);
	CHECK(prepares == w.gpu->texture_prepare_calls, "same extent: no target rebuilt");
	world_close(&w, failures);
	printf("  ok swapchain-sized targets follow the swapchain\n");
}

/* ------------------------------------------------------------------ */
/* 5. Failure injection: render targets and new pass combinations      */
/* ------------------------------------------------------------------ */

/** Creation of the 16x16 RGBA8 render target of the failure cases (RENDER_TARGET | SAMPLED). */
static abyssal_engine_status create_inject_rt(world* w, abyssal_engine_texture* out)
{
	abyssal_engine_texture_desc d = rt_desc(ABYSSAL_FORMAT_RGBA8_UNORM, 16, 16, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET | ABYSSAL_TEXTURE_USAGE_SAMPLED,
	                                        ABYSSAL_TEXTURE_SIZE_FIXED, "inject");
	memset(out, 0, sizeof(*out));
	return abyssal_engine_create_texture(w->engine, &d, out);
}

/** Host allocation refused at every position of render target creation, then the same creation succeeds. */
static void test_host_alloc_sweep_rt_create(int* failures, int* failed_runs, unsigned long* final_n)
{
	*failed_runs = 0;
	*final_n = 0;
	for(unsigned long n = 1; n <= 50 && 0 == *final_n; n++)
	{
		world w;
		abyssal_engine_texture t;
		world_open(&w, 1, failures);
		const uint64_t gpu_before = gpu_resources(&w);
		const uint32_t live_before = w.gpu->textures_live;
		w.allocator.fail_at = w.allocator.calls + n;
		const abyssal_engine_status status = create_inject_rt(&w, &t);
		w.allocator.fail_at = 0;
		if(RETURN_SUCCESS == status)
		{
			const texture_entry* entry = entry_of(&w, t);
			*final_n = n;
			CHECK(0u != t.id && NULL != entry, "sweep: render target created at the final N");
			CHECK(live_before + 1u == w.gpu->textures_live, "sweep: one texture live at the final N");
			CHECK(NULL != entry && gpu_before + fake_gpu_texture_logical_size(&(entry->desc)) == gpu_resources(&w),
			      "sweep: GPU bytes counted at the final N");
		}
		else
		{
			abyssal_engine_texture again;
			(*failed_runs)++;
			CHECK(MEMORY_ALLOCATION_EXCEPTION == status && 0u == t.id, "sweep: host refusal gives MEMORY_ALLOCATION_EXCEPTION, handle {0}");
			CHECK(live_before == w.gpu->textures_live, "sweep: refused creation leaves no texture live");
			CHECK(gpu_before == gpu_resources(&w), "sweep: refused creation leaves GPU bytes unchanged");
			CHECK(RETURN_SUCCESS == create_inject_rt(&w, &again) && 0u != again.id, "sweep: same description created after the refusal");
			CHECK(live_before + 1u == w.gpu->textures_live, "sweep: one texture live after the retry");
		}
		world_close(&w, failures);
	}
}

/** Host allocation refused for the pass cache of a new combination: nothing recorded, the next frame works. */
static void test_host_alloc_pass_cache(int* failures)
{
	world w;
	abyssal_engine_cmd* cmd = NULL;
	abyssal_engine_frame_stats stats;
	world_open(&w, 1, failures);
	abyssal_engine_texture rt = make_rt(&w, ABYSSAL_FORMAT_RGBA8_UNORM, 16, 16, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET | ABYSSAL_TEXTURE_USAGE_SAMPLED,
	                                    ABYSSAL_TEXTURE_SIZE_FIXED, "inject", failures);
	abyssal_engine_color_target c = color_target(rt, ABYSSAL_LOAD_CLEAR, ABYSSAL_STORE_KEEP, 1.0f, 0.0f, 0.0f, 1.0f);
	abyssal_engine_pass_desc pass = { &c, 1, NULL };

	abyssal_engine_acquired_frame* frame = begin_frame(&w);
	CHECK(NULL != frame, "frame acquired");
	const uint32_t combinations_before = w.gpu->pass_combinations;
	const size_t trace_mark = w.gpu->trace_length;
	w.allocator.fail_at = w.allocator.calls + 1;
	const abyssal_engine_status status = abyssal_engine_pass_begin(frame, &pass, &cmd);
	w.allocator.fail_at = 0;
	CHECK(MEMORY_ALLOCATION_EXCEPTION == status && NULL == cmd, "new combination: host refusal gives MEMORY_ALLOCATION_EXCEPTION, cmd NULL");
	CHECK(combinations_before == w.gpu->pass_combinations, "new combination: no combination cached");
	CHECK(trace_mark == w.gpu->trace_length, "new combination refused: nothing recorded");
	CHECK(MEMORY_ALLOCATION_EXCEPTION == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)), "frame_end returns MEMORY_ALLOCATION_EXCEPTION");

	/* Next frame: the same pass succeeds and caches its combination once */
	frame = begin_frame(&w);
	CHECK(NULL != frame, "next frame acquired");
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, &pass, &cmd) && NULL != cmd, "same pass_begin succeeds on the next frame");
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_end(cmd), "pass_end");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)) && 2u == stats.passes && 1u == stats.rendered, "next frame presented");
	CHECK(combinations_before + 1u == w.gpu->pass_combinations, "one combination added by the successful pass");
	const unsigned char red[4] = { 0xFF, 0x00, 0x00, 0xFF };
	CHECK(texels_equal(&w, rt, 16, 16, red), "clear colour written by the pass after the refusal");
	world_close(&w, failures);
}

/** Backend refusal of a new combination (fail_pass_begins): status and stats of the frame, next frame works. */
static void test_backend_pass_refusal(int* failures)
{
	world w;
	abyssal_engine_cmd* cmd = NULL;
	abyssal_engine_frame_stats stats;
	world_open(&w, 1, failures);
	abyssal_engine_texture rt = make_rt(&w, ABYSSAL_FORMAT_RGBA8_UNORM, 16, 16, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET | ABYSSAL_TEXTURE_USAGE_SAMPLED,
	                                    ABYSSAL_TEXTURE_SIZE_FIXED, "inject", failures);
	abyssal_engine_color_target c = color_target(rt, ABYSSAL_LOAD_CLEAR, ABYSSAL_STORE_KEEP, 0.0f, 0.0f, 1.0f, 1.0f);
	abyssal_engine_pass_desc pass = { &c, 1, NULL };

	abyssal_engine_acquired_frame* frame = begin_frame(&w);
	CHECK(NULL != frame, "frame acquired");
	w.gpu->fail_pass_begins = 1;
	CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == abyssal_engine_pass_begin(frame, &pass, &cmd) && NULL == cmd, "backend refusal: GPU_OUT_OF_MEMORY_EXCEPTION, cmd NULL");
	CHECK(0u == w.gpu->fail_pass_begins, "backend refusal consumed by the pass_begin");
	CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)), "frame_end returns GPU_OUT_OF_MEMORY_EXCEPTION");
	CHECK(1u == stats.passes && 1u == stats.rendered, "frame stats: default pass only, frame presented");

	frame = begin_frame(&w);
	CHECK(NULL != frame, "next frame acquired");
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, &pass, &cmd) && NULL != cmd, "next frame: same pass_begin succeeds");
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_end(cmd), "pass_end");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)) && 2u == stats.passes && 1u == stats.rendered, "next frame presented");
	world_close(&w, failures);
}

/** Backend refusal of a render target creation (texture prepare or bind): nothing counted, retry works. */
static void test_backend_texture_refusal(int* failures)
{
	for(int bind_stage = 0; bind_stage < 2; bind_stage++)
	{
		world w;
		abyssal_engine_texture t;
		world_open(&w, 1, failures);
		const uint64_t gpu_before = gpu_resources(&w);
		const uint32_t live_before = w.gpu->textures_live;
		if(0 == bind_stage)
			w.gpu->fail_texture_prepares = 1;
		else
			w.gpu->fail_texture_binds = 1;
		const abyssal_engine_status status = create_inject_rt(&w, &t);
		CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == status && 0u == t.id, bind_stage ? "bind refused: GPU_OUT_OF_MEMORY_EXCEPTION, handle {0}"
		                                                                       : "prepare refused: GPU_OUT_OF_MEMORY_EXCEPTION, handle {0}");
		CHECK(gpu_before == gpu_resources(&w), "refused texture: GPU bytes unchanged");
		CHECK(live_before == w.gpu->textures_live, "refused texture: no texture live");
		(void)make_rt(&w, ABYSSAL_FORMAT_RGBA8_UNORM, 16, 16, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET | ABYSSAL_TEXTURE_USAGE_SAMPLED,
		              ABYSSAL_TEXTURE_SIZE_FIXED, "inject", failures);
		CHECK(live_before + 1u == w.gpu->textures_live, "retry: one texture live");
		world_close(&w, failures);
	}
}

/** Failure injection: host and backend refusals of render target creation and of a new pass combination. */
static void test_failure_injection(int* failures)
{
	int failed_runs = 0;
	unsigned long final_n = 0;
	test_host_alloc_sweep_rt_create(failures, &failed_runs, &final_n);
	CHECK(0ul != final_n && 1ul < final_n && (unsigned long)failed_runs + 1ul == final_n, "sweep: refused runs then one successful N");
	test_host_alloc_pass_cache(failures);
	test_backend_pass_refusal(failures);
	test_backend_texture_refusal(failures);
	printf("  ok failure injection: %d refused host allocation run(s) before the successful N=%lu\n", failed_runs, final_n);
}

/* ------------------------------------------------------------------ */
/* 5. Render targets are budgeted (no exemption, swapchain-sized too)  */
/* ------------------------------------------------------------------ */

/** Whole GPU category (application resources + swapchain images): what the GPU budget compares. */
static uint64_t gpu_total(const world* w)
{
	return account(w, MEMORY_CATEGORY_GPU)->current;
}

static void test_render_target_budget(int* failures)
{
	world w;
	abyssal_engine_cmd* cmd = NULL;
	abyssal_engine_frame_stats stats;
	abyssal_engine_memory_failure failure;
	const abyssal_engine_format rgba8 = ABYSSAL_FORMAT_RGBA8_UNORM;

	/* 1. Fixed render target at the exact budget boundary */
	world_open(&w, 1, failures);
	const uint64_t base = gpu_resources(&w);
	const uint64_t total = gpu_total(&w);
	abyssal_engine_texture probe = make_rt(&w, rgba8, 32, 32, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET, ABYSSAL_TEXTURE_SIZE_FIXED, "budget-fixed", failures);
	const texture_entry* probe_entry = entry_of(&w, probe);
	const uint64_t size = gpu_resources(&w) - base;
	CHECK(NULL != probe_entry && size == fake_gpu_texture_logical_size(&(probe_entry->desc)) && 32u * 32u * 4u <= size,
	      "32x32 RGBA8 render target counted at its logical size");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, probe), "destroy the probe render target");
	empty_frames(&w, 4);
	CHECK(base == gpu_resources(&w) && 0u == w.gpu->textures_live, "probe retired: GPU bytes and textures_live back to the start");

	/* The GPU budget compares the whole GPU category, swapchain images included (total = current) */
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, total + size - 1u), "GPU budget one byte under the target");
	const uint32_t live_before = w.gpu->textures_live;
	abyssal_engine_texture_desc fixed = rt_desc(rgba8, 32, 32, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET, ABYSSAL_TEXTURE_SIZE_FIXED, "budget-fixed");
	abyssal_engine_texture refused = { 0 };
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_create_texture(w.engine, &fixed, &refused) && 0u == refused.id,
	      "render target one byte over the GPU budget refused, handle {0}");
	CHECK(base == gpu_resources(&w) && live_before == w.gpu->textures_live, "refusal leaves GPU bytes and textures_live unchanged");
	CHECK(RETURN_SUCCESS == abyssal_engine_last_memory_failure(w.engine, &failure, sizeof(failure)), "last memory failure readable");
	CHECK(ABYSSAL_MEMORY_FAILURE_BUDGET == failure.reason && ABYSSAL_MEMORY_GPU == failure.category, "failure: GPU budget refusal");
	CHECK(size == failure.requested && total + size - 1u == failure.budget && total == failure.used && 0 == failure.infra_over_budget,
	      "failure: requested = L, used = GPU total, budget = the ceiling set, not infrastructure alone");

	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, total + size), "GPU budget exactly the target");
	abyssal_engine_texture fits = make_rt(&w, rgba8, 32, 32, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET, ABYSSAL_TEXTURE_SIZE_FIXED, "budget-fixed", failures);
	CHECK(base + size == gpu_resources(&w) && total + size == gpu_total(&w) && live_before + 1u == w.gpu->textures_live,
	      "creation at the boundary succeeds and counts L");
	CHECK(RETURN_SUCCESS == abyssal_engine_texture_status(w.engine, fits), "boundary render target has its image");
	world_close(&w, failures);

	/* 2. Swapchain-sized target refused at a resize: no room to grow */
	world_open(&w, 1, failures); /* 64x64 surface */
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, 0), "GPU budget unlimited");
	const uint64_t before_screen = gpu_resources(&w);
	abyssal_engine_texture screen = make_rt(&w, rgba8, 0, 0, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET, ABYSSAL_TEXTURE_SIZE_SWAPCHAIN, "budget-screen", failures);
	const texture_entry* screen_entry = entry_of(&w, screen);
	CHECK(NULL != screen_entry && DEVICE_OBJECT_READY == screen_entry->state && 64u == screen_entry->desc.width && 64u == screen_entry->desc.height,
	      "swapchain-sized render target READY at 64x64");
	const uint64_t screen_bytes = gpu_resources(&w) - before_screen;
	CHECK(NULL != screen_entry && screen_bytes == fake_gpu_texture_logical_size(&(screen_entry->desc)), "64x64 target counted at its logical size");
	const uint64_t with_screen = gpu_resources(&w);

	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, gpu_total(&w)), "GPU budget = current GPU total (no room to grow)");
	const uint32_t warnings_before = w.gpu->log_warnings;
	abyssal_engine_event resize = frame_test_event(ABYSSAL_EV_SURFACE_RESIZED, 128, 128);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &resize, 1), "SURFACE_RESIZED 128x128");
	empty_frames(&w, 1);
	/* Two WARNING lines: the swapchain (forced infrastructure) starts an overrun episode, and the render target
	 * is not resized (left without image); both once, not per frame */
	CHECK(warnings_before + 2u == w.gpu->log_warnings, "two WARNING lines: infrastructure overrun episode + target not resized");
	empty_frames(&w, 3);
	CHECK(warnings_before + 2u == w.gpu->log_warnings, "no further WARNING on the following frames");
	screen_entry = entry_of(&w, screen);
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_texture_status(w.engine, screen), "resize refused: texture status MEMORY_BUDGET_EXCEEDED_EXCEPTION");
	CHECK(NULL != screen_entry && DEVICE_OBJECT_FAILED == screen_entry->state, "resize refused: entry DEVICE_OBJECT_FAILED");
	CHECK(with_screen - screen_bytes == gpu_resources(&w), "old 64x64 image released (GPU bytes lower by its size)");

	abyssal_engine_color_target screen_color = color_target(screen, ABYSSAL_LOAD_CLEAR, ABYSSAL_STORE_KEEP, 0, 0, 0, 1);
	abyssal_engine_pass_desc screen_pass = { &screen_color, 1, NULL };
	abyssal_engine_acquired_frame* frame = begin_frame(&w);
	CHECK(NULL != frame, "frame acquired");
	cmd = (abyssal_engine_cmd*)1;
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_pass_begin(frame, &screen_pass, &cmd) && NULL == cmd,
	      "pass naming the refused target returns MEMORY_BUDGET_EXCEEDED_EXCEPTION, no encoder");
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)) && 1u == stats.passes && 1u == stats.rendered,
	      "frame_end returns the refusal; default pass only, presented");

	/* 3. Recovery: budget lifted, resize accepted */
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, 0), "GPU budget unlimited again");
	resize = frame_test_event(ABYSSAL_EV_SURFACE_RESIZED, 96, 96);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &resize, 1), "SURFACE_RESIZED 96x96");
	empty_frames(&w, 1);
	CHECK(RETURN_SUCCESS == abyssal_engine_texture_status(w.engine, screen), "recovery: texture status RETURN_SUCCESS");
	screen_entry = entry_of(&w, screen);
	CHECK(NULL != screen_entry && DEVICE_OBJECT_READY == screen_entry->state && 96u == screen_entry->desc.width && 96u == screen_entry->desc.height,
	      "recovery: render target READY at 96x96");
	CHECK(NULL != screen_entry && gpu_resources(&w) - before_screen == fake_gpu_texture_logical_size(&(screen_entry->desc)),
	      "recovery: GPU bytes are the 96x96 image alone");
	frame = begin_frame(&w);
	cmd = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, &screen_pass, &cmd) && NULL != cmd, "pass on the recovered target");
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_end(cmd), "recovered pass_end");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)) && 2u == stats.passes && 1u == stats.rendered, "recovered frame presented");
	CHECK(96u == w.gpu->last_target_width && 96u == w.gpu->last_target_height, "renderer got the 96x96 target");
	const unsigned char black[4] = { 0x00, 0x00, 0x00, 0xFF }; /* the pass clears to (0, 0, 0, 1) */
	CHECK(texels_equal(&w, screen, 96, 96, black), "every texel of the recovered target holds the clear colour");
	world_close(&w, failures);
	printf("  ok render target budget (fixed boundary, swapchain-sized refusal and recovery)\n");
}

/* ------------------------------------------------------------------ */
/* 6. Destroy in flight: the handle dies at once, the image later      */
/* ------------------------------------------------------------------ */

static void test_destroy_in_flight(int* failures)
{
	world w;
	abyssal_engine_cmd* cmd = NULL;
	abyssal_engine_frame_stats stats;
	world_open(&w, 1, failures);
	const abyssal_engine_format rgba8 = ABYSSAL_FORMAT_RGBA8_UNORM;
	const unsigned char green[4] = { 0x00, 0xFF, 0x00, 0xFF };

	/* 1. A frame that renders into rt (cleared to green) and draws into it */
	abyssal_engine_texture rt = make_rt(&w, rgba8, 16, 16, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET | ABYSSAL_TEXTURE_USAGE_SAMPLED,
	                                    ABYSSAL_TEXTURE_SIZE_FIXED, "in-flight", failures);
	abyssal_engine_graphics_pipeline offscreen = make_pipeline(&w, &rgba8, 1, ABYSSAL_FORMAT_NONE, 0, failures);
	const texture_entry* rt_entry = entry_of(&w, rt);
	CHECK(NULL != rt_entry && DEVICE_OBJECT_READY == rt_entry->state, "in-flight render target READY at once");
	const uint64_t rt_bytes = (NULL != rt_entry) ? fake_gpu_texture_logical_size(&(rt_entry->desc)) : 0u;
	abyssal_engine_color_target green_target = color_target(rt, ABYSSAL_LOAD_CLEAR, ABYSSAL_STORE_KEEP, 0.0f, 1.0f, 0.0f, 1.0f);
	abyssal_engine_pass_desc green_pass = { &green_target, 1, NULL };
	fake_gpu_clear_trace(w.gpu);
	abyssal_engine_acquired_frame* frame = begin_frame(&w);
	CHECK(NULL != frame, "frame acquired (render frame)");
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, &green_pass, &cmd) && NULL != cmd, "pass_begin on rt");
	abyssal_engine_cmd_bind_pipeline(cmd, offscreen);
	abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_end(cmd), "pass_end on rt");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)), "frame_end of the render frame");
	CHECK(texels_equal(&w, rt, 16, 16, green), "rt holds its clear colour before the destroy");
	const uint32_t live = w.gpu->textures_live;
	const uint64_t gpu_with_rt = gpu_resources(&w);

	/* 2. Destroy inside a pass: the handle dies at once, the image lives until the frame in flight is done */
	fake_gpu_clear_trace(w.gpu);
	frame = begin_frame(&w);
	CHECK(NULL != frame, "frame acquired (destroy frame)");
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, &green_pass, &cmd) && NULL != cmd, "pass_begin on rt before the destroy");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, rt), "destroy rt inside the pass: RETURN_SUCCESS");
	abyssal_engine_cmd_bind_pipeline(cmd, offscreen);
	abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
	CHECK(1u == frame_test_count(w.gpu, "draw"), "draw after the destroy still recorded (one draw in the trace)");
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_end(cmd), "pass_end after the destroy");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)), "frame_end after the destroy");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_texture_status(w.engine, rt), "handle dead at once: texture_status RESOURCE_INVALID_HANDLE_EXCEPTION");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_destroy_texture(w.engine, rt), "second destroy: RESOURCE_INVALID_HANDLE_EXCEPTION");
	CHECK(live == w.gpu->textures_live, "image not released yet (frame in flight): textures_live unchanged");
	CHECK(gpu_with_rt == gpu_resources(&w), "image bytes still counted while the frame is in flight");

	/* 3. A later pass naming the dead handle is refused */
	fake_gpu_clear_trace(w.gpu);
	frame = begin_frame(&w);
	CHECK(NULL != frame, "frame acquired (dead handle frame)");
	cmd = (abyssal_engine_cmd*)1;
	const size_t mark = w.gpu->trace_length;
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_pass_begin(frame, &green_pass, &cmd) && NULL == cmd,
	      "pass_begin naming the dead handle: RESOURCE_INVALID_HANDLE_EXCEPTION, cmd NULL");
	CHECK(mark == w.gpu->trace_length, "refused pass records nothing");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)), "frame_end returns RESOURCE_INVALID_HANDLE_EXCEPTION");

	/* 4. Once the GPU is done with the frames, the image is released and its bytes leave the GPU category */
	empty_frames(&w, 4);
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_texture_status(w.engine, rt), "still dead after the image is released");
	CHECK(live - 1u == w.gpu->textures_live, "image released: textures_live = live - 1");
	CHECK(gpu_with_rt - rt_bytes == gpu_resources(&w), "GPU bytes = L - logical size of the 16x16 target");

	/* 5. A binding set sampling a render target destroyed since it was built: the draw is refused */
	abyssal_engine_texture rt2 = make_rt(&w, rgba8, 16, 16, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET | ABYSSAL_TEXTURE_USAGE_SAMPLED,
	                                     ABYSSAL_TEXTURE_SIZE_FIXED, "sampled-then-destroyed", failures);
	abyssal_engine_graphics_pipeline sampling = make_pipeline(&w, NULL, 0, ABYSSAL_FORMAT_NONE, 1, failures);
	abyssal_engine_sampler sampler = make_sampler(&w, failures);
	abyssal_engine_binding_set set = make_sampling_set(&w, sampling, rt2, sampler, failures);
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, rt2), "destroy the render target named by the binding set");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_texture_status(w.engine, rt2), "rt2 dead at once");
	fake_gpu_clear_trace(w.gpu);
	frame = begin_frame(&w);
	CHECK(NULL != frame, "frame acquired (set frame)");
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd) && NULL != cmd, "default pass_begin");
	abyssal_engine_cmd_bind_pipeline(cmd, sampling);
	abyssal_engine_cmd_bind_binding_set(cmd, 0, set, 0, NULL);
	abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_pass_end(cmd), "pass_end: set naming the destroyed target gives RESOURCE_INVALID_HANDLE_EXCEPTION");
	CHECK(0u == frame_test_count(w.gpu, "draw"), "the refused draw is not recorded");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_frame_end(w.engine, NULL, 0), "frame_end returns RESOURCE_INVALID_HANDLE_EXCEPTION");
	world_close(&w, failures);
	printf("  ok destroy in flight (handle dead at once, image released later, set on a destroyed target)\n");
}

/* ------------------------------------------------------------------ */
/* main                                                                */
/* ------------------------------------------------------------------ */

int main(void)
{
	int failure_count = 0;
	int* failures = &failure_count;
	printf("Abyssal Engine S7 render target and pass tests (fake renderer)\n");
	test_offscreen_then_swapchain(failures);
	test_pipeline_pass_compatibility(failures);
	test_mrt_and_depth(failures);
	test_swapchain_sized(failures);
	test_failure_injection(failures);
	test_render_target_budget(failures);
	test_destroy_in_flight(failures);
	(void)g_alloc_calls;
	if(0 != failure_count)
	{
		printf("%d S7 pass test failure(s)\n", failure_count);
		return 1;
	}
	printf("All S7 pass tests passed\n");
	return 0;
}
