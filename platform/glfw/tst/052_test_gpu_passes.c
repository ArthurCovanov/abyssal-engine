/**
 * @file    052_test_gpu_passes.c
 * @brief   GPU test of render targets and application passes (DESIGN-0003
 *          S7, engine API v14) on a real (hidden) window, a real Vulkan
 *          device and, when installed, the validation layer.
 *
 * @details Application-driven frames with the demo shaders textured.vert +
 *          textured.frag (set 0 = { ring UBO dynamic, texture + sampler }).
 *          Scenarios:
 *            - render to texture: a 64x64 RGBA8 render target (RENDER_TARGET |
 *              SAMPLED) cleared then drawn with the checkerboard texture
 *              (nearest sampling at 1:1), then SAMPLED by the swapchain pass of
 *              the same frame; the target read back (TEST ONLY) equals the
 *              checkerboard; a later pass with LOAD_KEEP and no draw keeps it;
 *            - depth: the same target + a D16 depth target, a pipeline with a
 *              LESS depth test: a second (black) draw at the same depth is
 *              rejected (read-back = checkerboard); cleared to depth 0 the
 *              first draw is rejected too (read-back = the clear colour);
 *            - several colour targets: two 32x32 RGBA8 targets cleared to two
 *              colours in one pass (read-backs);
 *            - pipeline / pass mismatch: the swapchain pipeline in the offscreen
 *              pass -> GRAPHICS_PASS_INCOMPATIBLE_EXCEPTION, nothing drawn;
 *            - steady state (offscreen + depth + sampled in the swapchain pass):
 *              driver allocation counter, host allocator calls and render pass
 *              / framebuffer creations flat over 200 frames, no device wait;
 *            - swapchain-sized colour + depth targets follow a window resize
 *              (rebuilt at the new swapchain extent, old framebuffers dropped);
 *            - budget refusal: a render target over the GPU budget is refused
 *              (MEMORY_BUDGET_EXCEEDED_EXCEPTION), nothing kept;
 *            - destroy in flight: a render target destroyed right after the
 *              submit of a frame rendering to it and sampling it: handle stale
 *              at once, VkImage and its cached framebuffer released once the
 *              serial completes, no device wait.
 *          Validation: every message fails the test. `--negative-control`
 *          sets the test-only switch retire_immediately and destroys the render
 *          target right after the submit of a frame using it: the layer must
 *          report it.
 *
 *          Exit codes: 0 pass, 1 failure, 77 skipped (no window system, no
 *          Vulkan GPU, demo shaders not built, or no validation layer for the
 *          negative control). Run from a directory holding res/shaders/.
 *          Usage: 052_test_gpu_passes [--negative-control] [--log <file>]
 *
 * @par Français
 *          Test GPU des cibles de rendu et des passes : rendu vers texture puis
 *          échantillonnage, profondeur, cibles multiples, incompatibilité,
 *          régime établi, redimensionnement, budget, destruction en vol ;
 *          contrôle négatif.
 *
 * @note    Abyssal Engine
 */

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vulkan/vulkan.h>
#include <GLFW/glfw3.h>

#include "platform_glfw.h"
#include "window/glfw_surface.h"
#include "core/engine_core.h"
#include "rendering/vulkan/vulkan_renderer.h"
#include "rendering/vulkan/vulkan_texture.h"
#include "rendering/texture/texture_store.h"
#include "gpu_test_select.h"

/** Exit code of a skipped test (CTest SKIP_RETURN_CODE). */
#define TEST_SKIPPED 77

/** Checker texture and render target side (texels), uniform block size (offset_scale + tint). */
#define TEX_SIZE 64u
#define MRT_SIZE 32u
#define BLOCK_SIZE 32u

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } \
                              else { fprintf(stderr, "  ok   %s\n", msg); } } while(0)

static const abyssal_platform_glfw_shader_file k_files[2] = {
	{ ABYSSAL_SHADER_STAGE_VERTEX, "res/shaders/textured.vert.spv", "main" },
	{ ABYSSAL_SHADER_STAGE_FRAGMENT, "res/shaders/textured.frag.spv", "main" }
};

/* Quad: position vec2 + uv vec2 per vertex (16 bytes); (-1, -1) = top left in Vulkan, uv (0, 0) */
static const float k_vertices[4 * 4] = {
	-1.0f, -1.0f, 0.0f, 0.0f,
	 1.0f, -1.0f, 1.0f, 0.0f,
	 1.0f,  1.0f, 1.0f, 1.0f,
	-1.0f,  1.0f, 0.0f, 1.0f
};
static const uint16_t k_indices[6] = { 0, 1, 2, 2, 3, 0 };

/* ------------------------------------------------------------------ */
/* Environment probes (skip, never fail, without a Vulkan GPU)          */
/* ------------------------------------------------------------------ */

static uint32_t vulkan_gpu_count(void)
{
	VkApplicationInfo app;
	VkInstanceCreateInfo info;
	VkInstance instance = VK_NULL_HANDLE;
	uint32_t count = 0;
	memset(&app, 0, sizeof(app));
	app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	app.apiVersion = VK_API_VERSION_1_0;
	memset(&info, 0, sizeof(info));
	info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
	info.pApplicationInfo = &app;
	if(VK_SUCCESS != vkCreateInstance(&info, NULL, &instance))
		return 0;
	if(VK_SUCCESS != vkEnumeratePhysicalDevices(instance, &count, NULL))
		count = 0;
	vkDestroyInstance(instance, NULL);
	return count;
}

static int validation_layer_installed(void)
{
	uint32_t count = 0;
	uint32_t i = 0;
	int found = 0;
	if(VK_SUCCESS != vkEnumerateInstanceLayerProperties(&count, NULL) || 0 == count)
		return 0;
	VkLayerProperties* layers = (VkLayerProperties*)calloc(count, sizeof(VkLayerProperties));
	if(NULL == layers)
		return 0;
	if(VK_SUCCESS == vkEnumerateInstanceLayerProperties(&count, layers))
	{
		for(i = 0; i < count; i++)
			found |= (0 == strcmp("VK_LAYER_KHRONOS_validation", layers[i].layerName));
	}
	free(layers);
	return found;
}

/** Lines of the captured stdout containing needle (the first 5 echoed when echo). */
static int count_lines(const char* path, const char* needle, int echo)
{
	char line[1024];
	int count = 0;
	FILE* file = fopen(path, "r");
	if(NULL == file)
		return -1;
	while(NULL != fgets(line, sizeof(line), file))
	{
		if(NULL != strstr(line, needle))
		{
			count++;
			if(echo && count <= 5)
				fprintf(stderr, "    %s", line);
		}
	}
	fclose(file);
	return count;
}

/** host.log of the test: engine lines into the captured stdout. */
static void test_log(void* user, abyssal_engine_log_level level, const char* message)
{
	(void)user;
	printf("engine log %d: %s\n", (int)level, message);
}

/* ------------------------------------------------------------------ */
/* Counting host allocator                                              */
/* ------------------------------------------------------------------ */

typedef struct test_allocator_user
{
	uint64_t live_blocks;
	uint64_t live_bytes;
	uint64_t calls;
} test_allocator_user;

static void* test_allocate(void* user, size_t size, size_t alignment)
{
	test_allocator_user* u = (test_allocator_user*)user;
	u->calls++;
	if(alignment > _Alignof(max_align_t))
		return NULL;
	void* ptr = malloc(size);
	if(ptr != NULL)
	{
		u->live_blocks++;
		u->live_bytes += size;
	}
	return ptr;
}

static void test_release(void* user, void* pointer, size_t size, size_t alignment)
{
	test_allocator_user* u = (test_allocator_user*)user;
	(void)alignment;
	if(pointer != NULL)
	{
		u->live_blocks--;
		u->live_bytes -= size;
		free(pointer);
	}
}

/* ------------------------------------------------------------------ */
/* Test state and frames (application-driven)                           */
/* ------------------------------------------------------------------ */

typedef struct gpu_test
{
	abyssal_platform_glfw* platform;
	abyssal_engine* engine;
	test_allocator_user* alloc;
	abyssal_engine_graphics_pipeline swap_pipeline;   /**< Default attachments (swapchain). */
	abyssal_engine_graphics_pipeline rt_pipeline;     /**< One RGBA8 attachment. */
	abyssal_engine_graphics_pipeline depth_pipeline;  /**< RGBA8 + D16, LESS depth test with writes. */
	abyssal_engine_buffer vertices;
	abyssal_engine_buffer indices;
	abyssal_engine_texture checker;
	abyssal_engine_sampler sampler;                   /**< Nearest everywhere: 1:1 sampling is exact. */
	abyssal_engine_binding_set checker_set;           /**< Samples the checker texture. */
	abyssal_engine_texture scene;                     /**< 64x64 RGBA8 RENDER_TARGET | SAMPLED. */
	abyssal_engine_texture depth;                     /**< 64x64 D16 RENDER_TARGET. */
	abyssal_engine_binding_set scene_set;             /**< Samples the scene target. */
	uint64_t frames;
	uint64_t frame_errors;
	abyssal_engine_status first_error;
} gpu_test;

/** What one frame does. */
typedef struct frame_plan
{
	abyssal_engine_texture target;      /**< Offscreen colour target ({ 0 } = no offscreen pass). */
	abyssal_engine_texture depth;       /**< Depth target of the offscreen pass ({ 0 } = none). */
	abyssal_engine_graphics_pipeline pipeline; /**< Pipeline of the offscreen pass. */
	abyssal_engine_load_op load;        /**< Colour load op of the offscreen pass. */
	float clear[4];                     /**< Its clear colour. */
	float clear_depth;                  /**< Its depth clear value. */
	uint32_t draws;                     /**< Draws in the offscreen pass: 1 = checker (white tint), 2 = + black at the same depth. */
	abyssal_engine_binding_set sampled; /**< Set bound in the swapchain pass ({ 0 } = no draw there). */
	abyssal_engine_status pass_status;  /**< Out: pass_end status of the offscreen pass (or its pass_begin refusal). */
} frame_plan;

static void draw_quad(abyssal_engine_cmd* cmd, abyssal_engine_binding_set set, float scale, float tint)
{
	const float block[8] = { 0.0f, 0.0f, scale, scale, tint, tint, tint, 1.0f };
	uint32_t offset = 0;
	abyssal_engine_cmd_transient_uniform(cmd, BLOCK_SIZE, block, &offset);
	abyssal_engine_cmd_bind_binding_set(cmd, 0, set, 1, &offset);
	abyssal_engine_cmd_draw_indexed(cmd, 6, 1, 0, 0, 0);
}

static void bind_geometry(gpu_test* t, abyssal_engine_cmd* cmd, abyssal_engine_graphics_pipeline pipeline)
{
	const abyssal_engine_buffer bound[1] = { t->vertices };
	const uint64_t zero[1] = { 0 };
	abyssal_engine_cmd_bind_pipeline(cmd, pipeline);
	abyssal_engine_cmd_bind_vertex_buffers(cmd, 0, 1, bound, zero);
	abyssal_engine_cmd_bind_index_buffer(cmd, t->indices, 0, ABYSSAL_INDEX_TYPE_UINT16);
}

/** One frame: optional offscreen pass (plan), then a swapchain pass sampling plan->sampled. Returns stats.skip_reason. */
static uint32_t frame(gpu_test* t, frame_plan* plan, abyssal_engine_frame_stats* stats)
{
	abyssal_engine_event events[64];
	uint32_t count = 0;
	uint32_t d = 0;
	abyssal_engine_acquired_frame* acquired = NULL;
	abyssal_engine_frame_skip skip = ABYSSAL_FRAME_SKIP_ERROR;
	abyssal_engine_cmd* cmd = NULL;
	abyssal_platform_glfw_poll_events(t->platform, events, 64, &count);
	(void)abyssal_engine_frame_begin(t->engine, abyssal_platform_glfw_now_ns(), events, count, NULL, 0);
	(void)abyssal_engine_frame_acquire(t->engine, &acquired, &skip);
	plan->pass_status = RETURN_SUCCESS;
	if(ABYSSAL_FRAME_RENDERED == skip && 0u != plan->target.id)
	{
		abyssal_engine_color_target color;
		abyssal_engine_depth_target depth;
		memset(&color, 0, sizeof(color));
		color.texture = plan->target;
		color.load = plan->load;
		color.store = ABYSSAL_STORE_KEEP;
		memcpy(color.clear, plan->clear, sizeof(color.clear));
		memset(&depth, 0, sizeof(depth));
		depth.texture = plan->depth;
		depth.load = ABYSSAL_LOAD_CLEAR;
		depth.store = ABYSSAL_STORE_DONT_CARE;
		depth.clear_depth = plan->clear_depth;
		const abyssal_engine_pass_desc pass = { &color, 1, (0u != plan->depth.id) ? &depth : NULL };
		plan->pass_status = abyssal_engine_pass_begin(acquired, &pass, &cmd);
		if(RETURN_SUCCESS == plan->pass_status)
		{
			if(0u < plan->draws)
				bind_geometry(t, cmd, plan->pipeline);
			for(d = 0; d < plan->draws; d++)
				draw_quad(cmd, t->checker_set, 1.0f, (0u == d) ? 1.0f : 0.0f);
			plan->pass_status = abyssal_engine_pass_end(cmd);
		}
	}
	if(ABYSSAL_FRAME_RENDERED == skip && RETURN_SUCCESS == abyssal_engine_pass_begin(acquired, NULL, &cmd))
	{
		if(0u != plan->sampled.id)
		{
			bind_geometry(t, cmd, t->swap_pipeline);
			draw_quad(cmd, plan->sampled, 0.5f, 1.0f);
		}
		(void)abyssal_engine_pass_end(cmd);
	}
	const abyssal_engine_status status = abyssal_engine_frame_end(t->engine, stats, sizeof(*stats));
	t->frames++;
	if(RETURN_SUCCESS != status)
	{
		if(0u == t->frame_errors)
			t->first_error = status;
		t->frame_errors++;
	}
	return stats->skip_reason;
}

/** The full scene plan: checker into the scene target (+ depth), sampled by the swapchain pass. */
static frame_plan scene_plan(const gpu_test* t, int with_depth)
{
	frame_plan plan;
	memset(&plan, 0, sizeof(plan));
	plan.target = t->scene;
	plan.depth = with_depth ? t->depth : (abyssal_engine_texture){ 0 };
	plan.pipeline = with_depth ? t->depth_pipeline : t->rt_pipeline;
	plan.load = ABYSSAL_LOAD_CLEAR;
	plan.clear[3] = 1.0f;
	plan.clear_depth = 1.0f;
	plan.draws = with_depth ? 2u : 1u;
	plan.sampled = t->scene_set;
	return plan;
}

static void scene_frames(gpu_test* t, uint32_t n, int with_depth, abyssal_engine_frame_stats* stats)
{
	for(uint32_t i = 0; i < n; i++)
	{
		frame_plan plan = scene_plan(t, with_depth);
		(void)frame(t, &plan, stats);
	}
}

/* ------------------------------------------------------------------ */
/* Resources                                                            */
/* ------------------------------------------------------------------ */

static abyssal_engine_buffer_desc buffer_desc(uint64_t size, uint32_t usage, const void* data, const char* name)
{
	abyssal_engine_buffer_desc desc;
	memset(&desc, 0, sizeof(desc));
	desc.size = size;
	desc.usage = usage;
	desc.update_rate = ABYSSAL_UPDATE_STATIC;
	desc.initial_data = data;
	desc.debug_name = name;
	return desc;
}

/** Checkerboard of 8x8 cells, two colours; the texel (x, y). */
static uint32_t checker_texel(uint32_t x, uint32_t y)
{
	return (0u == (((x >> 3) ^ (y >> 3)) & 1u)) ? 0xFF2040E0u : 0xFFE0E0E0u;
}

static void fill_checker(uint32_t* texels)
{
	for(uint32_t y = 0; y < TEX_SIZE; y++)
		for(uint32_t x = 0; x < TEX_SIZE; x++)
			texels[y * TEX_SIZE + x] = checker_texel(x, y);
}

static abyssal_engine_texture_desc target_desc(abyssal_engine_format format, uint32_t width, uint32_t height, uint32_t usage,
                                               abyssal_engine_texture_size_mode size_mode, const char* name)
{
	abyssal_engine_texture_desc desc;
	memset(&desc, 0, sizeof(desc));
	desc.format = format;
	desc.width = width;
	desc.height = height;
	desc.mip_levels = 1;
	desc.usage = usage;
	desc.size_mode = size_mode;
	desc.debug_name = name;
	return desc;
}

/** Binding set of the shared layout: ring at binding 0, texture + the nearest sampler at binding 1. */
static abyssal_engine_status create_set(gpu_test* t, abyssal_engine_texture texture, const char* name, abyssal_engine_binding_set* out)
{
	abyssal_engine_binding_set_entry entries[2];
	abyssal_engine_binding_set_desc desc;
	memset(entries, 0, sizeof(entries));
	entries[0].binding = 0;
	entries[0].range = BLOCK_SIZE; // buffer { 0 }: the transient ring
	entries[1].binding = 1;
	entries[1].texture = texture;
	entries[1].sampler = t->sampler;
	memset(&desc, 0, sizeof(desc));
	desc.pipeline = t->swap_pipeline;
	desc.set_index = 0;
	desc.entries = entries;
	desc.entry_count = 2;
	desc.debug_name = name;
	return abyssal_engine_create_binding_set(t->engine, &desc, out);
}

static const renderer_texture* gpu_texture(const abyssal_engine* engine, abyssal_engine_texture handle)
{
	return texture_store_backend(&engine->textures, (uint32_t)(handle.id & 0xFFFFFFFFu));
}

static const texture_entry* entry_of(const abyssal_engine* engine, abyssal_engine_texture handle)
{
	return texture_store_entry(&engine->textures, (uint32_t)(handle.id & 0xFFFFFFFFu));
}

/** Read back a width x height RGBA8 target (TEST ONLY, waits for the device) and compare it with expected
 *  (NULL = every texel equals fill). */
static int target_equals(gpu_test* t, abyssal_engine_texture handle, uint32_t width, uint32_t height, const uint32_t* expected, uint32_t fill)
{
	static uint32_t read[TEX_SIZE * TEX_SIZE];
	const uint64_t bytes = (uint64_t)width * height * 4u;
	memset(read, 0, sizeof(read));
	AbyssalReturnInfo info = renderer_test_read_texture(t->engine->renderer, gpu_texture(t->engine, handle), 0, read, bytes);
	if(RETURN_SUCCESS != info.code)
	{
		fprintf(stderr, "  read-back failed: %s\n", abyssal_engine_status_string(info.code));
		return 0;
	}
	for(uint32_t i = 0; i < width * height; i++)
	{
		const uint32_t want = (NULL != expected) ? expected[i] : fill;
		if(read[i] != want)
		{
			fprintf(stderr, "  first mismatch at (%u, %u): 0x%08X, expected 0x%08X\n", i % width, i / width, read[i], want);
			return 0;
		}
	}
	return 1;
}

/** Frames until the swapchain extent differs from width x height (bounded by time: skipped frames are cheap). */
static int wait_extent_change(gpu_test* t, uint32_t width, uint32_t height, uint32_t* new_width, uint32_t* new_height)
{
	abyssal_engine_frame_stats stats;
	const uint64_t start = abyssal_platform_glfw_now_ns();
	while(abyssal_platform_glfw_now_ns() - start < 5000000000ull)
	{
		scene_frames(t, 1, 0, &stats);
		if(renderer_swapchain_extent(t->engine->renderer, new_width, new_height) && (*new_width != width || *new_height != height))
			return 1;
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* Scenarios                                                            */
/* ------------------------------------------------------------------ */

static void scenario_passes(gpu_test* t, int* failures)
{
	static uint32_t texels[TEX_SIZE * TEX_SIZE];
	abyssal_engine_frame_stats stats;
	abyssal_engine_memory_stats memory;
	abyssal_engine* engine = t->engine;
	renderer* r = engine->renderer;
	fill_checker(texels);

	/* 0. First surface: everything created before the device gets its GPU part */
	scene_frames(t, 3, 0, &stats);
	if(!r->deviceReady || !r->swapchainReady)
	{
		CHECK(0, "device and swapchain created by the first surface");
		return;
	}
	CHECK(RETURN_SUCCESS == abyssal_engine_texture_status(engine, t->scene) && RETURN_SUCCESS == abyssal_engine_texture_status(engine, t->depth),
	      "scene and depth render targets created before the device are READY");
	CHECK(ABYSSAL_FRAME_RENDERED == stats.skip_reason && 1u == stats.rendered && RETURN_SUCCESS == stats.command_error && 2u == stats.passes,
	      "offscreen pass + swapchain pass sampling it, no command error");

	/* 1. Render to texture: the target holds the checkerboard drawn at 1:1 */
	CHECK(VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL == gpu_texture(engine, t->scene)->layout, "sampled target left in SHADER_READ_ONLY_OPTIMAL after the frame");
	CHECK(target_equals(t, t->scene, TEX_SIZE, TEX_SIZE, texels, 0), "render target read back equals the checkerboard drawn into it");
	{
		frame_plan keep = scene_plan(t, 0);
		keep.load = ABYSSAL_LOAD_KEEP;
		keep.draws = 0;
		(void)frame(t, &keep, &stats);
		CHECK(RETURN_SUCCESS == keep.pass_status && RETURN_SUCCESS == stats.command_error, "pass with LOAD_KEEP and no draw");
		CHECK(target_equals(t, t->scene, TEX_SIZE, TEX_SIZE, texels, 0), "LOAD_KEEP kept the previous contents");
		frame_plan clear = scene_plan(t, 0);
		clear.draws = 0;
		clear.clear[0] = 1.0f; /* opaque red: bytes FF 00 00 FF */
		(void)frame(t, &clear, &stats);
		CHECK(target_equals(t, t->scene, TEX_SIZE, TEX_SIZE, NULL, 0xFF0000FFu), "LOAD_CLEAR without draw: every texel = the clear colour");
	}

	/* 2. Depth: the second (black) draw at the same depth is rejected by LESS */
	{
		frame_plan plan = scene_plan(t, 1);
		(void)frame(t, &plan, &stats);
		CHECK(RETURN_SUCCESS == plan.pass_status && RETURN_SUCCESS == stats.command_error, "colour + D16 depth pass, two draws");
		CHECK(target_equals(t, t->scene, TEX_SIZE, TEX_SIZE, texels, 0), "depth test kept the first draw (second draw rejected)");
		plan = scene_plan(t, 1);
		plan.clear_depth = 0.0f;
		plan.clear[1] = 1.0f; /* opaque green: bytes 00 FF 00 FF */
		(void)frame(t, &plan, &stats);
		CHECK(target_equals(t, t->scene, TEX_SIZE, TEX_SIZE, NULL, 0xFF00FF00u), "depth cleared to 0: every draw rejected, clear colour kept");
	}

	/* 3. Two colour targets cleared in one pass */
	{
		abyssal_engine_texture mrt[2] = { { 0 }, { 0 } };
		for(uint32_t i = 0; i < 2u; i++)
		{
			abyssal_engine_texture_desc desc = target_desc(ABYSSAL_FORMAT_RGBA8_UNORM, MRT_SIZE, MRT_SIZE, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET,
			                                               ABYSSAL_TEXTURE_SIZE_FIXED, "mrt");
			CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(engine, &desc, &(mrt[i])), "MRT target created");
		}
		abyssal_engine_event events[64];
		uint32_t count = 0;
		abyssal_engine_acquired_frame* acquired = NULL;
		abyssal_engine_frame_skip skip = ABYSSAL_FRAME_SKIP_ERROR;
		abyssal_engine_cmd* cmd = NULL;
		abyssal_engine_color_target colors[2];
		memset(colors, 0, sizeof(colors));
		colors[0].texture = mrt[0];
		colors[0].clear[2] = 1.0f;
		colors[0].clear[3] = 1.0f; /* blue: FF 00 00 .. -> 0xFFFF0000 */
		colors[1].texture = mrt[1];
		colors[1].clear[0] = 1.0f;
		colors[1].clear[1] = 1.0f;
		colors[1].clear[3] = 1.0f; /* yellow: 0xFF00FFFF */
		const abyssal_engine_pass_desc pass = { colors, 2, NULL };
		abyssal_platform_glfw_poll_events(t->platform, events, 64, &count);
		(void)abyssal_engine_frame_begin(engine, abyssal_platform_glfw_now_ns(), events, count, NULL, 0);
		(void)abyssal_engine_frame_acquire(engine, &acquired, &skip);
		CHECK(ABYSSAL_FRAME_RENDERED == skip && RETURN_SUCCESS == abyssal_engine_pass_begin(acquired, &pass, &cmd), "pass on two colour targets");
		if(NULL != cmd)
			CHECK(RETURN_SUCCESS == abyssal_engine_pass_end(cmd), "MRT pass_end");
		CHECK(RETURN_SUCCESS == abyssal_engine_frame_end(engine, &stats, sizeof(stats)) && 2u == stats.passes, "MRT frame (+ default pass) presented");
		CHECK(VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL == gpu_texture(engine, mrt[0])->layout, "unsampled target stays in COLOR_ATTACHMENT_OPTIMAL");
		CHECK(target_equals(t, mrt[0], MRT_SIZE, MRT_SIZE, NULL, 0xFFFF0000u), "colour target 0 cleared to blue");
		CHECK(target_equals(t, mrt[1], MRT_SIZE, MRT_SIZE, NULL, 0xFF00FFFFu), "colour target 1 cleared to yellow");
		for(uint32_t i = 0; i < 2u; i++)
			CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(engine, mrt[i]), "MRT target destroyed");
		scene_frames(t, 4, 0, &stats);
	}

	/* 4. Pipeline / pass mismatch: first error of the pass, nothing drawn */
	{
		frame_plan plan = scene_plan(t, 0);
		plan.pipeline = t->swap_pipeline;
		(void)frame(t, &plan, &stats);
		CHECK(GRAPHICS_PASS_INCOMPATIBLE_EXCEPTION == plan.pass_status && GRAPHICS_PASS_INCOMPATIBLE_EXCEPTION == stats.command_error,
		      "swapchain pipeline in the offscreen pass: GRAPHICS_PASS_INCOMPATIBLE_EXCEPTION");
		CHECK(1u == stats.rendered, "frame still presented");
		t->frame_errors = 0; // failed on purpose / échec voulu
		scene_frames(t, 1, 0, &stats);
		CHECK(RETURN_SUCCESS == stats.command_error, "next frame clean");
	}

	/* 5. Steady state: offscreen + depth + sampled by the swapchain pass */
	{
		scene_frames(t, 10, 1, &stats);
		renderer_gpu_memory_counters counters;
		renderer_pass_cache_counters cache;
		renderer_get_gpu_memory_counters(r, &counters);
		renderer_get_pass_cache_counters(r, &cache);
		const uint64_t driver_before = counters.driver_allocations;
		const uint64_t calls_before = t->alloc->calls;
		const uint64_t idle_before = renderer_idle_count(r);
		const uint64_t passes_before = cache.render_passes_created;
		const uint64_t framebuffers_before = cache.framebuffers_created;
		uint32_t rendered = 0;
		for(uint32_t i = 0; i < 200u; i++)
		{
			scene_frames(t, 1, 1, &stats);
			rendered += stats.rendered;
		}
		renderer_get_gpu_memory_counters(r, &counters);
		renderer_get_pass_cache_counters(r, &cache);
		fprintf(stderr, "  steady state: driver allocations %" PRIu64 " -> %" PRIu64 ", host calls %" PRIu64 " -> %" PRIu64
		        ", render passes %u (created %" PRIu64 "), framebuffers %u (created %" PRIu64 "), rendered %u/200\n",
		        driver_before, counters.driver_allocations, calls_before, t->alloc->calls, cache.render_passes, cache.render_passes_created,
		        cache.framebuffers, cache.framebuffers_created, rendered);
		CHECK(200u == rendered && RETURN_SUCCESS == stats.command_error, "200 frames rendered");
		CHECK(driver_before == counters.driver_allocations, "GPU allocation counter flat");
		CHECK(calls_before == t->alloc->calls, "host allocator calls flat on the frame path (cached render passes / framebuffers)");
		CHECK(passes_before == cache.render_passes_created && framebuffers_before == cache.framebuffers_created, "no render pass / framebuffer created");
		CHECK(idle_before == renderer_idle_count(r), "no device wait in steady state");
		CHECK(0u == t->frame_errors, "no frame error so far");
	}

	/* 6. Swapchain-sized colour + depth targets follow a window resize */
	{
		abyssal_engine_texture screen = { 0 };
		abyssal_engine_texture screen_depth = { 0 };
		abyssal_engine_texture_desc desc = target_desc(ABYSSAL_FORMAT_RGBA8_UNORM, 0, 0, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET | ABYSSAL_TEXTURE_USAGE_SAMPLED,
		                                               ABYSSAL_TEXTURE_SIZE_SWAPCHAIN, "screen");
		CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(engine, &desc, &screen), "swapchain-sized colour target");
		desc = target_desc(ABYSSAL_FORMAT_D16_UNORM, 0, 0, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET, ABYSSAL_TEXTURE_SIZE_SWAPCHAIN, "screen-depth");
		CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(engine, &desc, &screen_depth), "swapchain-sized depth target");
		uint32_t width = 0, height = 0;
		CHECK(renderer_swapchain_extent(r, &width, &height) && entry_of(engine, screen)->desc.width == width
		      && entry_of(engine, screen)->desc.height == height && entry_of(engine, screen_depth)->desc.width == width,
		      "built at the current swapchain extent");
		frame_plan plan = scene_plan(t, 1);
		plan.target = screen;
		plan.depth = screen_depth;
		(void)frame(t, &plan, &stats);
		CHECK(RETURN_SUCCESS == plan.pass_status && RETURN_SUCCESS == stats.command_error, "pass on the swapchain-sized targets");
		renderer_pass_cache_counters cache;
		renderer_get_pass_cache_counters(r, &cache);
		const uint32_t framebuffers = cache.framebuffers;
		glfwSetWindowSize(abyssal_platform_glfw_window_of(t->platform), 400, 300);
		uint32_t new_width = 0, new_height = 0;
		const int changed = wait_extent_change(t, width, height, &new_width, &new_height);
		fprintf(stderr, "  swapchain extent %ux%u -> %ux%u\n", width, height, new_width, new_height);
		CHECK(changed, "window resize recreated the swapchain with another extent");
		scene_frames(t, 1, 0, &stats);
		CHECK(RETURN_SUCCESS == abyssal_engine_texture_status(engine, screen) && entry_of(engine, screen)->desc.width == new_width
		      && entry_of(engine, screen)->desc.height == new_height && entry_of(engine, screen_depth)->desc.width == new_width
		      && entry_of(engine, screen_depth)->desc.height == new_height, "both targets rebuilt at the new extent");
		CHECK(gpu_texture(engine, screen)->width == new_width && gpu_texture(engine, screen)->height == new_height, "the VkImage has the new size");
		plan = scene_plan(t, 1);
		plan.target = screen;
		plan.depth = screen_depth;
		(void)frame(t, &plan, &stats);
		CHECK(RETURN_SUCCESS == plan.pass_status && RETURN_SUCCESS == stats.command_error && 1u == stats.rendered, "pass on the resized targets");
		renderer_get_pass_cache_counters(r, &cache);
		CHECK(framebuffers == cache.framebuffers, "framebuffers of the old views dropped (same count after the resize)");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(engine, screen) && RETURN_SUCCESS == abyssal_engine_destroy_texture(engine, screen_depth),
		      "swapchain-sized targets destroyed");
		scene_frames(t, 4, 0, &stats);
		t->frame_errors = 0; // the resize may skip frames / le redimensionnement peut sauter des frames
	}

	/* 7. A render target over the GPU budget is refused, nothing kept */
	{
		CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(engine, &memory, sizeof(memory)), "memory stats before the GPU budget");
		const uint64_t gpu = memory.category[ABYSSAL_MEMORY_GPU].current;
		const uint32_t live = memory.live[ABYSSAL_RESOURCE_TEXTURE];
		renderer_gpu_memory_counters counters;
		renderer_get_gpu_memory_counters(r, &counters);
		const uint32_t device_allocations = counters.device_allocations;
		CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(engine, ABYSSAL_MEMORY_GPU, gpu), "GPU budget set to its current use");
		abyssal_engine_texture refused = { 77 };
		abyssal_engine_texture_desc desc = target_desc(ABYSSAL_FORMAT_RGBA8_UNORM, 256, 256, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET,
		                                               ABYSSAL_TEXTURE_SIZE_FIXED, "refused-target");
		CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_create_texture(engine, &desc, &refused) && 0u == refused.id,
		      "render target over the GPU budget refused: MEMORY_BUDGET_EXCEEDED_EXCEPTION, no handle");
		renderer_get_gpu_memory_counters(r, &counters);
		CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(engine, &memory, sizeof(memory)) && gpu == memory.category[ABYSSAL_MEMORY_GPU].current
		      && live == memory.live[ABYSSAL_RESOURCE_TEXTURE] && device_allocations == counters.device_allocations,
		      "nothing kept (GPU use, live textures, device allocations)");
		CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(engine, ABYSSAL_MEMORY_GPU, ABYSSAL_MEMORY_UNLIMITED), "GPU budget lifted");
	}

	/* 8. Destroy in flight: a target rendered to and sampled, destroyed right after the submit */
	{
		abyssal_engine_texture spare = { 0 };
		abyssal_engine_binding_set spare_set = { 0 };
		abyssal_engine_texture_desc desc = target_desc(ABYSSAL_FORMAT_RGBA8_UNORM, TEX_SIZE, TEX_SIZE,
		                                               ABYSSAL_TEXTURE_USAGE_RENDER_TARGET | ABYSSAL_TEXTURE_USAGE_SAMPLED, ABYSSAL_TEXTURE_SIZE_FIXED, "spare-target");
		CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(engine, &desc, &spare) && RETURN_SUCCESS == create_set(t, spare, "spare-set", &spare_set),
		      "spare target + set sampling it");
		frame_plan plan = scene_plan(t, 0);
		plan.target = spare;
		plan.sampled = spare_set;
		(void)frame(t, &plan, &stats);
		(void)frame(t, &plan, &stats);
		CHECK(1u == stats.rendered && RETURN_SUCCESS == stats.command_error, "frame rendering to and sampling the spare target submitted");
		renderer_pass_cache_counters cache;
		renderer_get_pass_cache_counters(r, &cache);
		const uint32_t framebuffers = cache.framebuffers;
		const uint64_t idle = renderer_idle_count(r);
		const VkImage image = gpu_texture(engine, spare)->image;
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(engine, spare_set) && RETURN_SUCCESS == abyssal_engine_destroy_texture(engine, spare),
		      "set and target destroyed while in flight");
		CHECK(VK_NULL_HANDLE != image && image == gpu_texture(engine, spare)->image, "queued: the VkImage is still alive");
		CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_texture_status(engine, spare), "handle stale at once");
		scene_frames(t, 4, 0, &stats);
		renderer_get_pass_cache_counters(r, &cache);
		CHECK(VK_NULL_HANDLE == gpu_texture(engine, spare)->image, "released once its serial completed");
		CHECK(framebuffers == cache.framebuffers + 1u, "its cached framebuffer released with its view");
		CHECK(idle == renderer_idle_count(r), "no vkDeviceWaitIdle from destroy to release");
	}
	scene_frames(t, 2, 1, &stats);
	CHECK(0u == t->frame_errors, "no frame error at the end");
	if(0u != t->frame_errors)
		fprintf(stderr, "  first frame error: %s\n", abyssal_engine_status_string(t->first_error));
}

static void scenario_negative(gpu_test* t)
{
	abyssal_engine_frame_stats stats;
	abyssal_engine_texture spare = { 0 };
	abyssal_engine_binding_set spare_set = { 0 };
	scene_frames(t, 3, 0, &stats);
	abyssal_engine_texture_desc desc = target_desc(ABYSSAL_FORMAT_RGBA8_UNORM, TEX_SIZE, TEX_SIZE,
	                                               ABYSSAL_TEXTURE_USAGE_RENDER_TARGET | ABYSSAL_TEXTURE_USAGE_SAMPLED, ABYSSAL_TEXTURE_SIZE_FIXED, "spare-target");
	(void)abyssal_engine_create_texture(t->engine, &desc, &spare);
	(void)create_set(t, spare, "spare-set", &spare_set);
	frame_plan plan = scene_plan(t, 0);
	plan.target = spare;
	plan.sampled = spare_set;
	(void)frame(t, &plan, &stats);
	t->engine->retire_immediately = 1; // TEST ONLY: unsafe immediate release
	(void)frame(t, &plan, &stats);
	(void)abyssal_engine_destroy_texture(t->engine, spare);
	(void)abyssal_engine_destroy_binding_set(t->engine, spare_set);
	scene_frames(t, 2, 0, &stats);
}

int main(int argc, char** argv)
{
	static uint32_t texels[TEX_SIZE * TEX_SIZE];
	int failures_count = 0;
	int* failures = &failures_count;
	const char* log_path = "052_test_gpu_passes.log";
	int negative = 0;
	int i = 0;
	for(i = 1; i < argc; i++)
	{
		if(0 == strcmp("--negative-control", argv[i]))
			negative = 1;
		else if(0 == strcmp("--log", argv[i]) && i + 1 < argc)
			log_path = argv[++i];
		else
		{
			fprintf(stderr, "usage: %s [--negative-control] [--log <file>]\n", argv[0]);
			return 1;
		}
	}
	fprintf(stderr, "Abyssal Engine GPU render target and pass tests%s\n", negative ? " (negative control)" : "");

	const int validation = validation_layer_installed();
	if(negative && !validation)
	{
		fprintf(stderr, "SKIP: VK_LAYER_KHRONOS_validation not installed (negative control needs it)\n");
		return TEST_SKIPPED;
	}
	if(0 == vulkan_gpu_count())
	{
		fprintf(stderr, "SKIP: no Vulkan driver or GPU\n");
		return TEST_SKIPPED;
	}
	abyssal_engine_shader_desc shaders[2];
	if(RETURN_SUCCESS != abyssal_platform_glfw_load_shaders(k_files, 2, shaders))
	{
		fprintf(stderr, "SKIP: demo shaders not built (res/shaders/textured.vert.spv, textured.frag.spv)\n");
		return TEST_SKIPPED;
	}
	if(NULL == freopen(log_path, "w", stdout))
	{
		fprintf(stderr, "FAIL: cannot write %s\n", log_path);
		abyssal_platform_glfw_free_shaders(shaders, 2);
		return 1;
	}

	abyssal_platform_glfw_config pcfg;
	abyssal_platform_glfw_config_init(&pcfg);
	pcfg.title = "052 GPU passes";
	pcfg.fullscreen = 0;
	pcfg.width = 320;
	pcfg.height = 240;
	gpu_test t;
	memset(&t, 0, sizeof(t));
	if(RETURN_SUCCESS != abyssal_platform_glfw_init(&pcfg, &(t.platform)))
	{
		fprintf(stderr, "SKIP: no window system (abyssal_platform_glfw_init failed)\n");
		abyssal_platform_glfw_free_shaders(shaders, 2);
		return TEST_SKIPPED;
	}
	glfwHideWindow(abyssal_platform_glfw_window_of(t.platform));
	abyssal_engine_host host;
	abyssal_platform_glfw_fill_host(t.platform, &host);
	host.log = test_log;

	abyssal_engine_vertex_binding_desc binding;
	abyssal_engine_vertex_attribute_desc attributes[2];
	memset(&binding, 0, sizeof(binding));
	memset(attributes, 0, sizeof(attributes));
	binding.binding = 0;
	binding.stride = 4u * sizeof(float);
	binding.input_rate = ABYSSAL_VERTEX_INPUT_RATE_VERTEX;
	attributes[0].location = 0;
	attributes[0].binding = 0;
	attributes[0].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X2;
	attributes[1].location = 1;
	attributes[1].binding = 0;
	attributes[1].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X2;
	attributes[1].offset = 2u * sizeof(float);
	abyssal_engine_descriptor_binding set_bindings[2];
	memset(set_bindings, 0, sizeof(set_bindings));
	set_bindings[0].binding = 0;
	set_bindings[0].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC;
	set_bindings[0].count = 1;
	set_bindings[0].stage_flags = ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX);
	set_bindings[1].binding = 1;
	set_bindings[1].type = ABYSSAL_DESCRIPTOR_COMBINED_IMAGE_SAMPLER;
	set_bindings[1].count = 1;
	set_bindings[1].stage_flags = ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_FRAGMENT);
	abyssal_engine_descriptor_set_layout_desc set_layout;
	set_layout.bindings = set_bindings;
	set_layout.binding_count = 2;
	abyssal_engine_graphics_pipeline_desc desc;
	memset(&desc, 0, sizeof(desc));
	desc.shaders = shaders;
	desc.shader_count = 2;
	desc.layout.set_layouts = &set_layout;
	desc.layout.set_layout_count = 1;
	desc.vertex_input.bindings = &binding;
	desc.vertex_input.binding_count = 1;
	desc.vertex_input.attributes = attributes;
	desc.vertex_input.attribute_count = 2;

	abyssal_engine_config config;
	abyssal_engine_config_init(&config);
	memset(&(config.settings), 0, sizeof(config.settings));
	config.settings.debug = validation;
	(void)gpu_test_select(&(config.settings));
	config.memory.policy = ABYSSAL_MEMORY_POLICY_CONTROLLED; // budget enforced in scenario 7, none set before
	test_allocator_user alloc;
	memset(&alloc, 0, sizeof(alloc));
	config.allocator.user = &alloc;
	config.allocator.allocate = test_allocate;
	config.allocator.release = test_release;
	t.alloc = &alloc;

	abyssal_engine_status status = abyssal_engine_create(&host, &config, &(t.engine));
	CHECK(RETURN_SUCCESS == status, "engine created");
	if(RETURN_SUCCESS == status)
	{
		/* Created before the first frame: no device yet (SURFACE_CREATED is still queued) */
		static const abyssal_engine_format rgba8 = ABYSSAL_FORMAT_RGBA8_UNORM;
		fill_checker(texels);
		int created = (RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(t.engine, &desc, &(t.swap_pipeline)));
		desc.attachments.color_formats = &rgba8;
		desc.attachments.color_attachment_count = 1;
		created &= (RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(t.engine, &desc, &(t.rt_pipeline)));
		desc.attachments.depth_format = ABYSSAL_FORMAT_D16_UNORM;
		desc.state.depth.test_enable = 1;
		desc.state.depth.write_enable = 1;
		desc.state.depth.compare_op = ABYSSAL_COMPARE_OP_LESS;
		created &= (RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(t.engine, &desc, &(t.depth_pipeline)));
		abyssal_engine_buffer_desc b = buffer_desc(sizeof(k_vertices), ABYSSAL_BUFFER_USAGE_VERTEX, k_vertices, "quad");
		created &= (RETURN_SUCCESS == abyssal_engine_create_buffer(t.engine, &b, &(t.vertices)));
		b = buffer_desc(sizeof(k_indices), ABYSSAL_BUFFER_USAGE_INDEX, k_indices, "quad-indices");
		created &= (RETURN_SUCCESS == abyssal_engine_create_buffer(t.engine, &b, &(t.indices)));
		abyssal_engine_texture_desc tdesc;
		memset(&tdesc, 0, sizeof(tdesc));
		tdesc.format = ABYSSAL_FORMAT_RGBA8_UNORM;
		tdesc.width = TEX_SIZE;
		tdesc.height = TEX_SIZE;
		tdesc.mip_levels = 1;
		tdesc.usage = ABYSSAL_TEXTURE_USAGE_SAMPLED;
		tdesc.initial_data = texels;
		tdesc.debug_name = "checker";
		created &= (RETURN_SUCCESS == abyssal_engine_create_texture(t.engine, &tdesc, &(t.checker)));
		abyssal_engine_sampler_desc sdesc;
		memset(&sdesc, 0, sizeof(sdesc));
		sdesc.mag_filter = ABYSSAL_FILTER_NEAREST;
		sdesc.min_filter = ABYSSAL_FILTER_NEAREST;
		sdesc.mipmap_mode = ABYSSAL_MIPMAP_MODE_NEAREST;
		sdesc.debug_name = "nearest";
		created &= (RETURN_SUCCESS == abyssal_engine_create_sampler(t.engine, &sdesc, &(t.sampler)));
		created &= (RETURN_SUCCESS == create_set(&t, t.checker, "checker-set", &(t.checker_set)));
		tdesc = target_desc(ABYSSAL_FORMAT_RGBA8_UNORM, TEX_SIZE, TEX_SIZE, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET | ABYSSAL_TEXTURE_USAGE_SAMPLED,
		                    ABYSSAL_TEXTURE_SIZE_FIXED, "scene");
		created &= (RETURN_SUCCESS == abyssal_engine_create_texture(t.engine, &tdesc, &(t.scene)));
		tdesc = target_desc(ABYSSAL_FORMAT_D16_UNORM, TEX_SIZE, TEX_SIZE, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET, ABYSSAL_TEXTURE_SIZE_FIXED, "depth");
		created &= (RETURN_SUCCESS == abyssal_engine_create_texture(t.engine, &tdesc, &(t.depth)));
		created &= (RETURN_SUCCESS == create_set(&t, t.scene, "scene-set", &(t.scene_set)));
		CHECK(created, "pipelines (swapchain, RGBA8, RGBA8 + D16), buffers, checker, sampler, targets, sets created before the device");
		if(negative)
			scenario_negative(&t);
		else
			scenario_passes(&t, failures);
		abyssal_engine_destroy(t.engine);
		CHECK(0u == alloc.live_blocks && 0u == alloc.live_bytes, "every engine host allocation released at destroy (pass cache included)");
	}
	abyssal_platform_glfw_shutdown(t.platform);
	abyssal_platform_glfw_free_shaders(shaders, 2);
	fflush(stdout);

	if(!negative)
		CHECK(0 == count_lines(log_path, "GPU allocation(s) still alive at device destruction", 1), "GPU allocator empty at device destruction");
	const int messages = count_lines(log_path, "validation layer:", 1);
	if(negative)
		CHECK(messages > 0, "negative control: a render target released in flight is reported by the validation layer");
	else if(validation)
		CHECK(0 == messages, "no validation message (passes, layouts, depth, MRT, resize, destroy in flight, teardown)");
	else
		fprintf(stderr, "  note: VK_LAYER_KHRONOS_validation not installed, validation not checked\n");

	if(0 != failures_count)
	{
		fprintf(stderr, "%d failure(s), engine output in %s\n", failures_count, log_path);
		return 1;
	}
	fprintf(stderr, "All GPU pass tests passed%s\n", negative ? " (negative control)" : "");
	return 0;
}
