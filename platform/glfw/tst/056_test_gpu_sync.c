/**
 * @file    056_test_gpu_sync.c
 * @brief   GPU test of the cross-frame synchronization of application
 *          resources (review follow-up of engine API v15) on a real (hidden)
 *          window and Vulkan device, with VK_LAYER_KHRONOS_validation AND its
 *          synchronization validation (settings.debug =
 *          ABYSSAL_ENGINE_DEBUG_SYNC).
 *
 * @details Several hundred application-driven frames with 2 frames in flight
 *          (no device wait between them) where, every frame:
 *            (a) render target A (RGBA8 RENDER_TARGET | SAMPLED + a D16 depth
 *                target) is rendered to, then sampled by the swapchain pass;
 *                A's draw reads a STATIC uniform buffer and a STATIC vertex
 *                buffer both rewritten with abyssal_engine_update_buffer
 *                before the frame, and a SAMPLED texture rewritten with
 *                abyssal_engine_update_texture before the frame (twice in the
 *                same frame every 7th frame: the second copy wins);
 *            (b) ping-pong targets P0 / P1: the frame renders P[k] sampling
 *                P[1 - k], so each target is sampled in one frame and is an
 *                attachment in the next (alternate roles);
 *            (c) the STATIC buffers above are written by a transfer in frame N
 *                after being read by the draws of frame N - 1 (still in flight)
 *                and read in frame N (vertex input + vertex shader uniform);
 *            (d) a swapchain-sized target S is cleared every frame and sampled
 *                by the swapchain pass, across a window resize;
 *            (e) an unsampled target U is cleared every frame (stays in the
 *                attachment layout: write after write across frames).
 *          Every 4th frame and frames 100-199 rewrite only the texture (no
 *          STATIC buffer), so the texture upload barrier alone must order the
 *          frame head after the shader reads of the frames still in flight.
 *          Read-backs (TEST ONLY, device wait) before the resize and at the
 *          end compare A, both P, S and U with a CPU model texel by texel.
 *          Also: anisotropy on the real device (GRAPHICS_SAMPLER_UNSUPPORTED_
 *          EXCEPTION when the device has no samplerAnisotropy, forced through
 *          the engine caps when it has it).
 *          Validation: every message fails the test (synchronization hazards
 *          included; the offscreen draws are non-indexed because the layer
 *          never checks vertex data read through an index buffer).
 *          `--negative-control` records, after the frame-head uploads, a
 *          vkCmdFillBuffer on the STATIC uniform buffer without any barrier
 *          (read-after-write against the draw reading it): the
 *          synchronization validation must report a
 *          hazard. `--no-sync` (with `--negative-control`) runs the same
 *          hazard with settings.debug = 1: no hazard message is expected, which
 *          proves the hazards come from the ABYSSAL_ENGINE_DEBUG_SYNC opt-in.
 *
 *          Frames really overlap without any test hook: before reusing an
 *          acquired swapchain image the engine waits only for the submit
 *          that rendered to it last (submit serial), not for the frame
 *          before. The overlap is printed (`overlap:` line, renderer white
 *          box counters) and measured on a GPU-bound load by test 058.
 *
 *          Exit codes: 0 pass, 1 failure, 77 skipped (no window system, no
 *          Vulkan GPU, demo shaders not built, or no validation layer /
 *          VK_EXT_validation_features for the negative control). Run from a
 *          directory holding res/shaders/.
 *          Usage: 056_test_gpu_sync [--negative-control [--no-sync]] [--log <file>]
 *
 * @par Français
 *          Test GPU de la synchronisation entre frames des ressources de
 *          l'application, avec la validation de synchronisation de la couche
 *          Khronos ; contrôle négatif (danger provoqué) et contrôle sans
 *          l'option (aucun danger signalé attendu).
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
#include "rendering/vulkan/vulkan_buffer.h"
#include "rendering/texture/texture_store.h"
#include "rendering/buffer/buffer_store.h"
#include "gpu_test_select.h"

/** Exit code of a skipped test (CTest SKIP_RETURN_CODE). */
#define TEST_SKIPPED 77

/** Texture / target side (texels), uniform block size (offset_scale + tint). */
#define TEX_SIZE 64u
#define BLOCK_SIZE 32u
/** Frames before the resize, frames after it. */
#define FRAMES_BEFORE_RESIZE 200u
#define FRAMES_AFTER_RESIZE 150u
/** Full-window quads of the swapchain pass per frame: makes the GPU slower than the CPU (frames really overlap). */
#define HEAVY_INSTANCES 3000u
/** Opaque black (tint 0, alpha 1). */
#define BLACK 0xFF000000u

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } \
                              else { fprintf(stderr, "  ok   %s\n", msg); } } while(0)

static const abyssal_platform_glfw_shader_file k_files[2] = {
	{ ABYSSAL_SHADER_STAGE_VERTEX, "res/shaders/textured.vert.spv", "main" },
	{ ABYSSAL_SHADER_STAGE_FRAGMENT, "res/shaders/textured.frag.spv", "main" }
};

/* Quad: position vec2 + uv vec2 per vertex (16 bytes); variant 1 mirrors u. Vertices 0-3 = the corners
 * (indexed draws: 0 1 2, 2 3 0), 0-5 = two triangles 0 1 2, 3 0 2 (non-indexed draws: the layer never
 * checks vertex data read through an index buffer, so the offscreen draws are non-indexed) */
static const float k_vertices[2][6 * 4] = {
	{ -1.0f, -1.0f, 0.0f, 0.0f,
	   1.0f, -1.0f, 1.0f, 0.0f,
	   1.0f,  1.0f, 1.0f, 1.0f,
	  -1.0f,  1.0f, 0.0f, 1.0f,
	  -1.0f, -1.0f, 0.0f, 0.0f,
	   1.0f,  1.0f, 1.0f, 1.0f },
	{ -1.0f, -1.0f, 1.0f, 0.0f,
	   1.0f, -1.0f, 0.0f, 0.0f,
	   1.0f,  1.0f, 0.0f, 1.0f,
	  -1.0f,  1.0f, 1.0f, 1.0f,
	  -1.0f, -1.0f, 1.0f, 0.0f,
	   1.0f,  1.0f, 0.0f, 1.0f }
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

/** 1 when VK_LAYER_KHRONOS_validation is installed; *version = its specVersion. */
static int validation_layer_installed(uint32_t* version)
{
	uint32_t count = 0;
	uint32_t i = 0;
	int found = 0;
	*version = 0;
	if(VK_SUCCESS != vkEnumerateInstanceLayerProperties(&count, NULL) || 0 == count)
		return 0;
	VkLayerProperties* layers = (VkLayerProperties*)calloc(count, sizeof(VkLayerProperties));
	if(NULL == layers)
		return 0;
	if(VK_SUCCESS == vkEnumerateInstanceLayerProperties(&count, layers))
	{
		for(i = 0; i < count; i++)
		{
			if(0 == strcmp("VK_LAYER_KHRONOS_validation", layers[i].layerName))
			{
				found = 1;
				*version = layers[i].specVersion;
			}
		}
	}
	free(layers);
	return found;
}

/** 1 when the validation layer provides VK_EXT_validation_features (synchronization validation switch). */
static int validation_features_available(void)
{
	uint32_t count = 0;
	uint32_t i = 0;
	int found = 0;
	if(VK_SUCCESS != vkEnumerateInstanceExtensionProperties("VK_LAYER_KHRONOS_validation", &count, NULL) || 0 == count)
		return 0;
	VkExtensionProperties* properties = (VkExtensionProperties*)calloc(count, sizeof(VkExtensionProperties));
	if(NULL == properties)
		return 0;
	if(VK_SUCCESS == vkEnumerateInstanceExtensionProperties("VK_LAYER_KHRONOS_validation", &count, properties))
	{
		for(i = 0; i < count; i++)
			found |= (0 == strcmp(VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME, properties[i].extensionName));
	}
	free(properties);
	return found;
}

/** Lines of the captured stdout containing needle (the first 8 echoed when echo). */
static int count_lines(const char* path, const char* needle, int echo)
{
	char line[4096];
	int count = 0;
	FILE* file = fopen(path, "r");
	if(NULL == file)
		return -1;
	while(NULL != fgets(line, sizeof(line), file))
	{
		if(NULL != strstr(line, needle))
		{
			count++;
			if(echo && count <= 8)
				fprintf(stderr, "    %.600s%s", line, (strlen(line) > 600) ? " [...]\n" : "");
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
/* CPU model of the contents                                           */
/* ------------------------------------------------------------------ */

/** Checkerboard of 8x8 cells; pattern 1 swaps the two colours. */
static uint32_t pattern_texel(uint32_t pattern, uint32_t x, uint32_t y)
{
	const uint32_t cell = (((x >> 3) ^ (y >> 3)) & 1u) ^ (pattern & 1u);
	return (0u == cell) ? 0xFF2040E0u : 0xFFE0E0E0u;
}

static void fill_pattern(uint32_t* texels, uint32_t pattern)
{
	for(uint32_t y = 0; y < TEX_SIZE; y++)
		for(uint32_t x = 0; x < TEX_SIZE; x++)
			texels[y * TEX_SIZE + x] = pattern_texel(pattern, x, y);
}

/** One full-target textured draw at 1:1 with nearest sampling: dst = src (u mirrored when mirror), times tint (0 or 1). */
static void model_draw(uint32_t* dst, const uint32_t* src, uint32_t mirror, uint32_t tint)
{
	for(uint32_t y = 0; y < TEX_SIZE; y++)
		for(uint32_t x = 0; x < TEX_SIZE; x++)
			dst[y * TEX_SIZE + x] = (0u == tint) ? BLACK : src[y * TEX_SIZE + (mirror ? (TEX_SIZE - 1u - x) : x)];
}

/** Per-frame parameters of frame index f (updates queued before the frame). */
static uint32_t frame_mirror(uint64_t f) { return (uint32_t)((f / 3u) & 1u); }
static uint32_t frame_tint(uint64_t f) { return (0u == (f % 5u)) ? 0u : 1u; }
static uint32_t frame_pattern(uint64_t f) { return (uint32_t)(f & 1u); }
static uint32_t frame_clear(uint64_t f) { return (0u == (f & 1u)) ? 0xFF0000FFu : 0xFF00FF00u; } /* red / green */
static uint32_t frame_clear_u(uint64_t f) { return (0u == (f % 3u)) ? 0xFFFF0000u : 0xFF00FFFFu; } /* blue / yellow */
/** 1 when frame f rewrites the STATIC buffers: not every 4th frame, nor frames 100-199. Without buffer
 *  copies only the texture upload barrier orders the frame head after the shader reads of the frames still
 *  in flight (a buffer upload barrier is a global execution dependency that would hide a texture barrier
 *  too weak; a long run is needed because the layer also sees the host fence waits of the frame loop). */
static int frame_updates_buffers(uint64_t f) { return 3u != (f % 4u) && (f < 100u || f >= 200u); }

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
/* Test state                                                           */
/* ------------------------------------------------------------------ */

typedef struct gpu_test
{
	abyssal_platform_glfw* platform;
	abyssal_engine* engine;
	test_allocator_user* alloc;
	int negative;                                     /**< Record the unsynchronized fill (negative control). */
	abyssal_engine_graphics_pipeline swap_pipeline;   /**< Default attachments (swapchain). */
	abyssal_engine_graphics_pipeline rt_pipeline;     /**< One RGBA8 attachment. */
	abyssal_engine_graphics_pipeline depth_pipeline;  /**< RGBA8 + D16, LESS depth test with writes. */
	abyssal_engine_buffer quad;                       /**< STATIC vertex buffer, rewritten every frame. */
	abyssal_engine_buffer indices;                    /**< STATIC index buffer (never rewritten). */
	abyssal_engine_buffer ubo;                        /**< STATIC uniform buffer, rewritten every frame. */
	abyssal_engine_texture checker;                   /**< SAMPLED, initial data only: seed of the ping-pong. */
	abyssal_engine_texture dyn;                       /**< SAMPLED, rewritten every frame. */
	abyssal_engine_sampler sampler;                   /**< Nearest everywhere: 1:1 sampling is exact. */
	abyssal_engine_texture a;                         /**< (a) RGBA8 RENDER_TARGET | SAMPLED. */
	abyssal_engine_texture a_depth;                   /**< (a) D16 RENDER_TARGET. */
	abyssal_engine_texture p[2];                      /**< (b) ping-pong RGBA8 RENDER_TARGET | SAMPLED. */
	abyssal_engine_texture s;                         /**< (d) swapchain-sized RGBA8 RENDER_TARGET | SAMPLED. */
	abyssal_engine_texture u;                         /**< RGBA8 RENDER_TARGET only (stays in the attachment layout). */
	abyssal_engine_binding_set ubo_set;               /**< STATIC ubo + dyn (A's draw). */
	abyssal_engine_binding_set checker_set;           /**< Ring + checker. */
	abyssal_engine_binding_set a_set;                 /**< Ring + A. */
	abyssal_engine_binding_set p_set[2];              /**< Ring + P[i]. */
	abyssal_engine_binding_set s_set;                 /**< Ring + S. */
	uint64_t frame_index;                             /**< Frames started (parameters of the updates). */
	uint64_t rendered;                                /**< Frames rendered (ping-pong parity). */
	uint64_t last_rendered_index;                     /**< frame_index of the last rendered frame. */
	uint64_t buffers_index;                           /**< frame_index of the last STATIC buffer rewrite. */
	uint64_t frame_errors;
	abyssal_engine_status first_error;
	uint64_t update_errors;
	uint32_t model_a[TEX_SIZE * TEX_SIZE];            /**< Expected A. */
	uint32_t model_p[2][TEX_SIZE * TEX_SIZE];         /**< Expected P0 / P1. */
	uint32_t last_p;                                  /**< Index of the P rendered last. */
	uint32_t pattern[2][TEX_SIZE * TEX_SIZE];         /**< The two dyn / checker patterns. */
} gpu_test;

static void bind_geometry(gpu_test* t, abyssal_engine_cmd* cmd, abyssal_engine_graphics_pipeline pipeline)
{
	const abyssal_engine_buffer bound[1] = { t->quad };
	const uint64_t zero[1] = { 0 };
	abyssal_engine_cmd_bind_pipeline(cmd, pipeline);
	abyssal_engine_cmd_bind_vertex_buffers(cmd, 0, 1, bound, zero);
	abyssal_engine_cmd_bind_index_buffer(cmd, t->indices, 0, ABYSSAL_INDEX_TYPE_UINT16);
}

/** Draw with the transient ring (offset, scale, tint 1): indexed (corners 0-3) or not (vertices 0-5). */
static void draw_ring(abyssal_engine_cmd* cmd, abyssal_engine_binding_set set, float x, float y, float scale, int indexed)
{
	const float block[8] = { x, y, scale, scale, 1.0f, 1.0f, 1.0f, 1.0f };
	uint32_t offset = 0;
	abyssal_engine_cmd_transient_uniform(cmd, BLOCK_SIZE, block, &offset);
	abyssal_engine_cmd_bind_binding_set(cmd, 0, set, 1, &offset);
	if(indexed)
		abyssal_engine_cmd_draw_indexed(cmd, 6, 1, 0, 0, 0);
	else
		abyssal_engine_cmd_draw(cmd, 6, 1, 0, 0);
}

/** GPU load of the swapchain pass only (never read back): the same full-window quad drawn HEAVY_INSTANCES times,
 *  so the GPU is slower than the CPU and the next frame is recorded and submitted while this one runs. */
static void draw_heavy(abyssal_engine_cmd* cmd, abyssal_engine_binding_set set)
{
	const float block[8] = { 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
	uint32_t offset = 0;
	abyssal_engine_cmd_transient_uniform(cmd, BLOCK_SIZE, block, &offset);
	abyssal_engine_cmd_bind_binding_set(cmd, 0, set, 1, &offset);
	abyssal_engine_cmd_draw(cmd, 6, HEAVY_INSTANCES, 0, 0);
}

/** One colour pass on target (+ optional depth) cleared to clear (RGBA bytes little endian). */
static abyssal_engine_status pass_begin(abyssal_engine_acquired_frame* acquired, abyssal_engine_texture target, abyssal_engine_texture depth,
                                        uint32_t clear, abyssal_engine_cmd** cmd)
{
	abyssal_engine_color_target color;
	abyssal_engine_depth_target depth_target;
	memset(&color, 0, sizeof(color));
	color.texture = target;
	color.load = ABYSSAL_LOAD_CLEAR;
	color.store = ABYSSAL_STORE_KEEP;
	for(uint32_t c = 0; c < 4u; c++)
		color.clear[c] = (float)((clear >> (8u * c)) & 0xFFu) / 255.0f;
	memset(&depth_target, 0, sizeof(depth_target));
	depth_target.texture = depth;
	depth_target.load = ABYSSAL_LOAD_CLEAR;
	depth_target.store = ABYSSAL_STORE_DONT_CARE;
	depth_target.clear_depth = 1.0f;
	const abyssal_engine_pass_desc pass = { &color, 1, (0u != depth.id) ? &depth_target : NULL };
	return abyssal_engine_pass_begin(acquired, &pass, cmd);
}

/** The updates of frame f (between frames): ubo (tint) and quad (mirror) except every 4th frame, dyn
 *  (pattern; twice every 7th frame). */
static void queue_updates(gpu_test* t, uint64_t f)
{
	const float tint = (float)frame_tint(f);
	const float block[8] = { 0.0f, 0.0f, 1.0f, 1.0f, tint, tint, tint, 1.0f };
	abyssal_engine_texture_region whole;
	memset(&whole, 0, sizeof(whole));
	whole.width = TEX_SIZE;
	whole.height = TEX_SIZE;
	uint64_t errors = 0;
	if(frame_updates_buffers(f))
	{
		errors += (RETURN_SUCCESS != abyssal_engine_update_buffer(t->engine, t->ubo, 0, block, sizeof(block)));
		errors += (RETURN_SUCCESS != abyssal_engine_update_buffer(t->engine, t->quad, 0, k_vertices[frame_mirror(f)], sizeof(k_vertices[0])));
		t->buffers_index = f;
	}
	if(0u == (f % 7u))
		errors += (RETURN_SUCCESS != abyssal_engine_update_texture(t->engine, t->dyn, &whole, t->pattern[1u - frame_pattern(f)]));
	errors += (RETURN_SUCCESS != abyssal_engine_update_texture(t->engine, t->dyn, &whole, t->pattern[frame_pattern(f)]));
	t->update_errors += errors;
}

/** Negative control: a transfer write to the STATIC ubo with no barrier, after the frame-head upload copy and before the draws. */
static void record_hazard(gpu_test* t)
{
	const renderer_buffer* backend = buffer_store_backend(&(t->engine->buffers), (uint32_t)(t->ubo.id & 0xFFFFFFFFu));
	vkCmdFillBuffer(t->engine->renderer->vk.frameCommandBuffer, backend->buffer, 0, BLOCK_SIZE, 0u);
}

/** One full frame: updates, P[k] pass, A pass, U pass, S pass, swapchain pass sampling A, P[k] and S. 1 when rendered. */
static int frame(gpu_test* t, abyssal_engine_frame_stats* stats)
{
	abyssal_engine_event events[64];
	uint32_t count = 0;
	abyssal_engine_acquired_frame* acquired = NULL;
	abyssal_engine_frame_skip skip = ABYSSAL_FRAME_SKIP_ERROR;
	abyssal_engine_cmd* cmd = NULL;
	const uint64_t f = t->frame_index++;
	const uint32_t k = (uint32_t)(t->rendered & 1u);
	abyssal_engine_status first = RETURN_SUCCESS;
	queue_updates(t, f);
	abyssal_platform_glfw_poll_events(t->platform, events, 64, &count);
	(void)abyssal_engine_frame_begin(t->engine, abyssal_platform_glfw_now_ns(), events, count, NULL, 0);
	(void)abyssal_engine_frame_acquire(t->engine, &acquired, &skip);
	const int rendered = (ABYSSAL_FRAME_RENDERED == skip);
	if(rendered)
	{
		if(t->negative)
			record_hazard(t);
		/* (b) P[k] from P[1 - k] (the checker on the first rendered frame) */
		abyssal_engine_status status = pass_begin(acquired, t->p[k], (abyssal_engine_texture){ 0 }, BLACK, &cmd);
		if(RETURN_SUCCESS == status)
		{
			bind_geometry(t, cmd, t->rt_pipeline);
			draw_ring(cmd, (0u == t->rendered) ? t->checker_set : t->p_set[1u - k], 0.0f, 0.0f, 1.0f, 0);
			status = abyssal_engine_pass_end(cmd);
		}
		first = (RETURN_SUCCESS == first) ? status : first;
		/* (a) A + depth from dyn, with the STATIC ubo (dynamic offset 0) */
		status = pass_begin(acquired, t->a, t->a_depth, BLACK, &cmd);
		if(RETURN_SUCCESS == status)
		{
			const uint32_t zero = 0;
			bind_geometry(t, cmd, t->depth_pipeline);
			abyssal_engine_cmd_bind_binding_set(cmd, 0, t->ubo_set, 1, &zero);
			abyssal_engine_cmd_draw(cmd, 6, 1, 0, 0);
			status = abyssal_engine_pass_end(cmd);
		}
		first = (RETURN_SUCCESS == first) ? status : first;
		/* Unsampled target: cleared every frame, stays in COLOR_ATTACHMENT_OPTIMAL (write after write) */
		status = pass_begin(acquired, t->u, (abyssal_engine_texture){ 0 }, frame_clear_u(f), &cmd);
		if(RETURN_SUCCESS == status)
			status = abyssal_engine_pass_end(cmd);
		first = (RETURN_SUCCESS == first) ? status : first;
		/* (d) S cleared */
		status = pass_begin(acquired, t->s, (abyssal_engine_texture){ 0 }, frame_clear(f), &cmd);
		if(RETURN_SUCCESS == status)
			status = abyssal_engine_pass_end(cmd);
		first = (RETURN_SUCCESS == first) ? status : first;
		/* Swapchain pass sampling the three targets of this frame */
		status = abyssal_engine_pass_begin(acquired, NULL, &cmd);
		if(RETURN_SUCCESS == status)
		{
			bind_geometry(t, cmd, t->swap_pipeline);
			draw_heavy(cmd, t->s_set);
			draw_ring(cmd, t->a_set, -0.5f, -0.5f, 0.5f, 1);
			draw_ring(cmd, t->p_set[k], 0.5f, -0.5f, 0.5f, 1);
			draw_ring(cmd, t->s_set, 0.0f, 0.5f, 0.5f, 0);
			status = abyssal_engine_pass_end(cmd);
		}
		first = (RETURN_SUCCESS == first) ? status : first;
	}
	const abyssal_engine_status end = abyssal_engine_frame_end(t->engine, stats, sizeof(*stats));
	first = (RETURN_SUCCESS == first) ? end : first;
	if(RETURN_SUCCESS != first)
	{
		if(0u == t->frame_errors)
			t->first_error = first;
		t->frame_errors++;
	}
	if(rendered && 1u == stats->rendered)
	{
		/* CPU model of what this frame wrote (buffer contents = the last rewrite) */
		const uint64_t b = t->buffers_index;
		const uint32_t* source = (0u == t->rendered) ? t->pattern[0] : t->model_p[1u - k];
		model_draw(t->model_p[k], source, frame_mirror(b), 1u);
		model_draw(t->model_a, t->pattern[frame_pattern(f)], frame_mirror(b), frame_tint(b));
		t->last_p = k;
		t->last_rendered_index = f;
		t->rendered++;
	}
	return rendered;
}

/* ------------------------------------------------------------------ */
/* Read-backs                                                           */
/* ------------------------------------------------------------------ */

static const renderer_texture* gpu_texture(const abyssal_engine* engine, abyssal_engine_texture handle)
{
	return texture_store_backend(&engine->textures, (uint32_t)(handle.id & 0xFFFFFFFFu));
}

/** Read back an RGBA8 target (TEST ONLY, waits for the device): every texel equals expected[i] (NULL = fill). */
static int target_equals(gpu_test* t, abyssal_engine_texture handle, const uint32_t* expected, uint32_t fill, const char* name)
{
	const renderer_texture* texture = gpu_texture(t->engine, handle);
	const uint32_t width = texture->width;
	const uint32_t height = texture->height;
	const uint64_t bytes = (uint64_t)width * height * 4u;
	uint32_t* read = (uint32_t*)calloc((size_t)width * height, sizeof(uint32_t));
	int same = 0;
	if(NULL == read)
		return 0;
	AbyssalReturnInfo info = renderer_test_read_texture(t->engine->renderer, texture, 0, read, bytes);
	if(RETURN_SUCCESS != info.code)
		fprintf(stderr, "  read-back of %s failed: %s\n", name, abyssal_engine_status_string(info.code));
	else
	{
		same = 1;
		for(uint32_t i = 0; i < width * height && same; i++)
		{
			const uint32_t want = (NULL != expected) ? expected[i] : fill;
			if(read[i] != want)
			{
				fprintf(stderr, "  %s: first mismatch at (%u, %u): 0x%08X, expected 0x%08X\n", name, i % width, i / width, read[i], want);
				same = 0;
			}
		}
	}
	free(read);
	return same;
}

static void check_contents(gpu_test* t, const char* when, int* failures)
{
	char label[160];
	fprintf(stderr, "  %s: %" PRIu64 " frames rendered, last frame index %" PRIu64 " (buffers of frame %" PRIu64 ": mirror %u, tint %u;"
	        " pattern %u)\n", when, t->rendered, t->last_rendered_index, t->buffers_index, frame_mirror(t->buffers_index),
	        frame_tint(t->buffers_index), frame_pattern(t->last_rendered_index));
	snprintf(label, sizeof(label), "%s: A = dyn pattern x STATIC ubo tint, through the STATIC rewritten quad (exact)", when);
	CHECK(target_equals(t, t->a, t->model_a, 0, "A"), label);
	snprintf(label, sizeof(label), "%s: last ping-pong target = the CPU model of the whole chain (exact)", when);
	CHECK(target_equals(t, t->p[t->last_p], t->model_p[t->last_p], 0, "P"), label);
	snprintf(label, sizeof(label), "%s: the other ping-pong target = its CPU model (exact)", when);
	CHECK(target_equals(t, t->p[1u - t->last_p], t->model_p[1u - t->last_p], 0, "P other"), label);
	snprintf(label, sizeof(label), "%s: swapchain-sized target S = clear colour of the last frame", when);
	CHECK(target_equals(t, t->s, NULL, frame_clear(t->last_rendered_index), "S"), label);
	snprintf(label, sizeof(label), "%s: unsampled target U = clear colour of the last frame", when);
	CHECK(target_equals(t, t->u, NULL, frame_clear_u(t->last_rendered_index), "U"), label);
}

/* ------------------------------------------------------------------ */
/* Scenarios                                                            */
/* ------------------------------------------------------------------ */

/** Frames until the swapchain extent differs from width x height (bounded by time). */
static int wait_extent_change(gpu_test* t, uint32_t width, uint32_t height, uint32_t* new_width, uint32_t* new_height)
{
	abyssal_engine_frame_stats stats;
	const uint64_t start = abyssal_platform_glfw_now_ns();
	while(abyssal_platform_glfw_now_ns() - start < 5000000000ull)
	{
		(void)frame(t, &stats);
		if(renderer_swapchain_extent(t->engine->renderer, new_width, new_height) && (*new_width != width || *new_height != height))
			return 1;
	}
	return 0;
}

static void scenario_anisotropy(gpu_test* t, int* failures)
{
	abyssal_engine* engine = t->engine;
	abyssal_engine_memory_stats memory;
	abyssal_engine_sampler sampler = { 77 };
	abyssal_engine_sampler_desc desc;
	memset(&desc, 0, sizeof(desc));
	desc.max_anisotropy = 16.0f;
	desc.debug_name = "anisotropic";
	const int supported = (VK_TRUE == engine->renderer->vk.enabledFeatures.samplerAnisotropy);
	fprintf(stderr, "  device samplerAnisotropy: %s (maxSamplerAnisotropy as seen by the engine: %.1f)\n", supported ? "yes" : "no",
	        (double)engine->caps.sampler.max_anisotropy);
	CHECK(engine->caps_ready && (uint8_t)supported == engine->caps.sampler.anisotropy, "engine caps follow the enabled device feature");
	const abyssal_engine_status first = abyssal_engine_create_sampler(engine, &desc, &sampler);
	if(supported)
	{
		CHECK(RETURN_SUCCESS == first && 0u != sampler.id, "anisotropy 16 on a device with samplerAnisotropy: created");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(engine, sampler), "anisotropic sampler destroyed");
	}
	else
		CHECK(GRAPHICS_SAMPLER_UNSUPPORTED_EXCEPTION == first && 0u == sampler.id,
		      "anisotropy 16 without samplerAnisotropy: GRAPHICS_SAMPLER_UNSUPPORTED_EXCEPTION, no handle");
	/* The refusal path on this device: caps forced to "no feature" (white box) */
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(engine, &memory, sizeof(memory)), "memory stats before the forced refusal");
	const uint32_t live = memory.live[ABYSSAL_RESOURCE_SAMPLER];
	const uint64_t blocks = t->alloc->live_blocks;
	const uint8_t saved = engine->caps.sampler.anisotropy;
	engine->caps.sampler.anisotropy = 0;
	sampler.id = 77;
	CHECK(GRAPHICS_SAMPLER_UNSUPPORTED_EXCEPTION == abyssal_engine_create_sampler(engine, &desc, &sampler) && 0u == sampler.id,
	      "caps without samplerAnisotropy: GRAPHICS_SAMPLER_UNSUPPORTED_EXCEPTION, no handle");
	engine->caps.sampler.anisotropy = saved;
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(engine, &memory, sizeof(memory)) && live == memory.live[ABYSSAL_RESOURCE_SAMPLER]
	      && blocks == t->alloc->live_blocks, "refusal kept nothing (live samplers, host blocks)");
}

static void scenario_sync(gpu_test* t, int* failures)
{
	abyssal_engine_frame_stats stats;
	abyssal_engine* engine = t->engine;
	renderer* r = engine->renderer;
	uint32_t rendered = 0;

	/* First frames: everything created before the device gets its GPU part */
	for(uint32_t i = 0; i < 3u; i++)
		(void)frame(t, &stats);
	if(!r->deviceReady || !r->swapchainReady)
	{
		CHECK(0, "device and swapchain created by the first surface");
		return;
	}
	CHECK(RETURN_SUCCESS == stats.command_error && 5u == stats.passes, "5 passes per frame (P, A, U, S, swapchain), no command error");
	scenario_anisotropy(t, failures);

	/* (a)-(d) with 2 frames in flight, no device wait */
	const uint64_t idle_before = renderer_idle_count(r);
	const uint64_t submits_before = r->vk.frameSubmits;
	const uint64_t overlapped_before = r->vk.overlappedSubmits;
	const uint64_t blocked_before = r->vk.imageWaitsBlocked;
	for(uint32_t i = 0; i < FRAMES_BEFORE_RESIZE; i++)
		rendered += (uint32_t)frame(t, &stats);
	fprintf(stderr, "  %u/%u frames rendered before the resize, device waits %" PRIu64 "\n", rendered, FRAMES_BEFORE_RESIZE,
	        renderer_idle_count(r) - idle_before);
	fprintf(stderr, "overlap: submits %" PRIu64 ", issued while the previous frame ran %" PRIu64 ", blocking image waits %" PRIu64 "\n",
	        r->vk.frameSubmits - submits_before, r->vk.overlappedSubmits - overlapped_before, r->vk.imageWaitsBlocked - blocked_before);
	CHECK(FRAMES_BEFORE_RESIZE == rendered && idle_before == renderer_idle_count(r), "every frame rendered, no device wait (frames overlap)");
	CHECK(2u * (r->vk.overlappedSubmits - overlapped_before) >= r->vk.frameSubmits - submits_before,
	      "at least half of the submits issued while the previous frame ran (the layer checks overlapping frames)");
	CHECK(0u == t->frame_errors && 0u == t->update_errors, "no frame or update error");
	check_contents(t, "before the resize", failures);

	/* (d) resize: S rebuilt at the new extent, the frames continue */
	uint32_t width = 0, height = 0, new_width = 0, new_height = 0;
	(void)renderer_swapchain_extent(r, &width, &height);
	glfwSetWindowSize(abyssal_platform_glfw_window_of(t->platform), 400, 300);
	const int changed = wait_extent_change(t, width, height, &new_width, &new_height);
	fprintf(stderr, "  swapchain extent %ux%u -> %ux%u\n", width, height, new_width, new_height);
	CHECK(changed, "window resize recreated the swapchain with another extent");
	rendered = 0;
	for(uint32_t i = 0; i < FRAMES_AFTER_RESIZE; i++)
		rendered += (uint32_t)frame(t, &stats);
	CHECK(FRAMES_AFTER_RESIZE == rendered, "every frame after the resize rendered");
	CHECK(gpu_texture(engine, t->s)->width == new_width && gpu_texture(engine, t->s)->height == new_height, "S follows the new extent");
	check_contents(t, "after the resize", failures);
	if(0u != t->frame_errors)
		fprintf(stderr, "  first frame error: %s (%" PRIu64 " frames)\n", abyssal_engine_status_string(t->first_error), t->frame_errors);
	CHECK(0u == t->update_errors, "no update error");
}

static void scenario_negative(gpu_test* t)
{
	abyssal_engine_frame_stats stats;
	for(uint32_t i = 0; i < 3u; i++)
		(void)frame(t, &stats);
	t->negative = 1;
	for(uint32_t i = 0; i < 4u; i++)
		(void)frame(t, &stats);
	t->negative = 0;
	for(uint32_t i = 0; i < 3u; i++)
		(void)frame(t, &stats);
}

/* ------------------------------------------------------------------ */
/* Setup                                                                */
/* ------------------------------------------------------------------ */

static abyssal_engine_texture_desc texture_desc(abyssal_engine_format format, uint32_t size, uint32_t usage, abyssal_engine_texture_size_mode mode,
                                                const void* data, const char* name)
{
	abyssal_engine_texture_desc desc;
	memset(&desc, 0, sizeof(desc));
	desc.format = format;
	desc.width = (ABYSSAL_TEXTURE_SIZE_SWAPCHAIN == mode) ? 0u : size;
	desc.height = desc.width;
	desc.mip_levels = 1;
	desc.usage = usage;
	desc.size_mode = mode;
	desc.initial_data = data;
	desc.debug_name = name;
	return desc;
}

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

/** Binding set of the shared layout: uniform (ubo, or the ring when { 0 }) at binding 0, texture + sampler at binding 1. */
static int create_set(gpu_test* t, abyssal_engine_buffer ubo, abyssal_engine_texture texture, const char* name, abyssal_engine_binding_set* out)
{
	abyssal_engine_binding_set_entry entries[2];
	abyssal_engine_binding_set_desc desc;
	memset(entries, 0, sizeof(entries));
	entries[0].binding = 0;
	entries[0].buffer = ubo;
	entries[0].range = BLOCK_SIZE;
	entries[1].binding = 1;
	entries[1].texture = texture;
	entries[1].sampler = t->sampler;
	memset(&desc, 0, sizeof(desc));
	desc.pipeline = t->swap_pipeline;
	desc.set_index = 0;
	desc.entries = entries;
	desc.entry_count = 2;
	desc.debug_name = name;
	const abyssal_engine_status status = abyssal_engine_create_binding_set(t->engine, &desc, out);
	if(RETURN_SUCCESS != status)
		fprintf(stderr, "  binding set %s: %s\n", name, abyssal_engine_status_string(status));
	return RETURN_SUCCESS == status;
}

static int create_resources(gpu_test* t, abyssal_engine_graphics_pipeline_desc* desc)
{
	static const abyssal_engine_format rgba8 = ABYSSAL_FORMAT_RGBA8_UNORM;
	static const float initial_block[8] = { 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
	const uint32_t rt = ABYSSAL_TEXTURE_USAGE_RENDER_TARGET | ABYSSAL_TEXTURE_USAGE_SAMPLED;
	abyssal_engine* engine = t->engine;
	int created = (RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(engine, desc, &(t->swap_pipeline)));
	desc->attachments.color_formats = &rgba8;
	desc->attachments.color_attachment_count = 1;
	created &= (RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(engine, desc, &(t->rt_pipeline)));
	desc->attachments.depth_format = ABYSSAL_FORMAT_D16_UNORM;
	desc->state.depth.test_enable = 1;
	desc->state.depth.write_enable = 1;
	desc->state.depth.compare_op = ABYSSAL_COMPARE_OP_LESS;
	created &= (RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(engine, desc, &(t->depth_pipeline)));
	abyssal_engine_buffer_desc b = buffer_desc(sizeof(k_vertices[0]), ABYSSAL_BUFFER_USAGE_VERTEX, k_vertices[0], "quad");
	created &= (RETURN_SUCCESS == abyssal_engine_create_buffer(engine, &b, &(t->quad)));
	b = buffer_desc(sizeof(k_indices), ABYSSAL_BUFFER_USAGE_INDEX, k_indices, "indices");
	created &= (RETURN_SUCCESS == abyssal_engine_create_buffer(engine, &b, &(t->indices)));
	b = buffer_desc(sizeof(initial_block), ABYSSAL_BUFFER_USAGE_UNIFORM, initial_block, "static-ubo");
	created &= (RETURN_SUCCESS == abyssal_engine_create_buffer(engine, &b, &(t->ubo)));
	abyssal_engine_texture_desc td = texture_desc(ABYSSAL_FORMAT_RGBA8_UNORM, TEX_SIZE, ABYSSAL_TEXTURE_USAGE_SAMPLED, ABYSSAL_TEXTURE_SIZE_FIXED,
	                                              t->pattern[0], "checker");
	created &= (RETURN_SUCCESS == abyssal_engine_create_texture(engine, &td, &(t->checker)));
	td = texture_desc(ABYSSAL_FORMAT_RGBA8_UNORM, TEX_SIZE, ABYSSAL_TEXTURE_USAGE_SAMPLED, ABYSSAL_TEXTURE_SIZE_FIXED, t->pattern[1], "dyn");
	created &= (RETURN_SUCCESS == abyssal_engine_create_texture(engine, &td, &(t->dyn)));
	abyssal_engine_sampler_desc sd;
	memset(&sd, 0, sizeof(sd));
	sd.mag_filter = ABYSSAL_FILTER_NEAREST;
	sd.min_filter = ABYSSAL_FILTER_NEAREST;
	sd.mipmap_mode = ABYSSAL_MIPMAP_MODE_NEAREST;
	sd.debug_name = "nearest";
	created &= (RETURN_SUCCESS == abyssal_engine_create_sampler(engine, &sd, &(t->sampler)));
	td = texture_desc(ABYSSAL_FORMAT_RGBA8_UNORM, TEX_SIZE, rt, ABYSSAL_TEXTURE_SIZE_FIXED, NULL, "A");
	created &= (RETURN_SUCCESS == abyssal_engine_create_texture(engine, &td, &(t->a)));
	td = texture_desc(ABYSSAL_FORMAT_D16_UNORM, TEX_SIZE, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET, ABYSSAL_TEXTURE_SIZE_FIXED, NULL, "A-depth");
	created &= (RETURN_SUCCESS == abyssal_engine_create_texture(engine, &td, &(t->a_depth)));
	td = texture_desc(ABYSSAL_FORMAT_RGBA8_UNORM, TEX_SIZE, rt, ABYSSAL_TEXTURE_SIZE_FIXED, NULL, "P0");
	created &= (RETURN_SUCCESS == abyssal_engine_create_texture(engine, &td, &(t->p[0])));
	td.debug_name = "P1";
	created &= (RETURN_SUCCESS == abyssal_engine_create_texture(engine, &td, &(t->p[1])));
	td = texture_desc(ABYSSAL_FORMAT_RGBA8_UNORM, 0, rt, ABYSSAL_TEXTURE_SIZE_SWAPCHAIN, NULL, "S");
	created &= (RETURN_SUCCESS == abyssal_engine_create_texture(engine, &td, &(t->s)));
	td = texture_desc(ABYSSAL_FORMAT_RGBA8_UNORM, TEX_SIZE, ABYSSAL_TEXTURE_USAGE_RENDER_TARGET, ABYSSAL_TEXTURE_SIZE_FIXED, NULL, "U");
	created &= (RETURN_SUCCESS == abyssal_engine_create_texture(engine, &td, &(t->u)));
	const abyssal_engine_buffer ring = { 0 };
	created &= create_set(t, t->ubo, t->dyn, "ubo-set", &(t->ubo_set));
	created &= create_set(t, ring, t->checker, "checker-set", &(t->checker_set));
	created &= create_set(t, ring, t->a, "A-set", &(t->a_set));
	created &= create_set(t, ring, t->p[0], "P0-set", &(t->p_set[0]));
	created &= create_set(t, ring, t->p[1], "P1-set", &(t->p_set[1]));
	created &= create_set(t, ring, t->s, "S-set", &(t->s_set));
	return created;
}

int main(int argc, char** argv)
{
	int failures_count = 0;
	int* failures = &failures_count;
	const char* log_path = "056_test_gpu_sync.log";
	int negative = 0;
	int no_sync = 0;
	int i = 0;
	for(i = 1; i < argc; i++)
	{
		if(0 == strcmp("--negative-control", argv[i]))
			negative = 1;
		else if(0 == strcmp("--no-sync", argv[i]))
			no_sync = 1;
		else if(0 == strcmp("--log", argv[i]) && i + 1 < argc)
			log_path = argv[++i];
		else
		{
			fprintf(stderr, "usage: %s [--negative-control [--no-sync]] [--log <file>]\n", argv[0]);
			return 1;
		}
	}
	fprintf(stderr, "Abyssal Engine GPU cross-frame synchronization tests%s%s\n", negative ? " (negative control)" : "",
	        no_sync ? " without the sync opt-in" : "");

	uint32_t layer_version = 0;
	const int validation = validation_layer_installed(&layer_version);
	const int features = validation && validation_features_available();
	if(validation)
		fprintf(stderr, "  VK_LAYER_KHRONOS_validation %u.%u.%u, VK_EXT_validation_features: %s\n", VK_API_VERSION_MAJOR(layer_version),
		        VK_API_VERSION_MINOR(layer_version), VK_API_VERSION_PATCH(layer_version), features ? "yes" : "NO");
	if(negative && !features)
	{
		fprintf(stderr, "SKIP: the negative control needs VK_LAYER_KHRONOS_validation with VK_EXT_validation_features\n");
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
	pcfg.title = "056 GPU sync";
	pcfg.fullscreen = 0;
	pcfg.width = 320;
	pcfg.height = 240;
	gpu_test* t = (gpu_test*)calloc(1, sizeof(gpu_test));
	if(NULL == t)
	{
		abyssal_platform_glfw_free_shaders(shaders, 2);
		return 1;
	}
	fill_pattern(t->pattern[0], 0);
	fill_pattern(t->pattern[1], 1);
	if(RETURN_SUCCESS != abyssal_platform_glfw_init(&pcfg, &(t->platform)))
	{
		fprintf(stderr, "SKIP: no window system (abyssal_platform_glfw_init failed)\n");
		abyssal_platform_glfw_free_shaders(shaders, 2);
		free(t);
		return TEST_SKIPPED;
	}
	glfwHideWindow(abyssal_platform_glfw_window_of(t->platform));
	abyssal_engine_host host;
	abyssal_platform_glfw_fill_host(t->platform, &host);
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
	config.settings.debug = validation ? ((features && !no_sync) ? ABYSSAL_ENGINE_DEBUG_SYNC : 1) : 0;
	(void)gpu_test_select(&(config.settings));
	test_allocator_user alloc;
	memset(&alloc, 0, sizeof(alloc));
	config.allocator.user = &alloc;
	config.allocator.allocate = test_allocate;
	config.allocator.release = test_release;
	t->alloc = &alloc;

	int sync_active = 0;
	int shader_accesses = 0;
	abyssal_engine_status status = abyssal_engine_create(&host, &config, &(t->engine));
	CHECK(RETURN_SUCCESS == status, "engine created");
	if(RETURN_SUCCESS == status)
	{
		CHECK(create_resources(t, &desc), "pipelines, STATIC buffers (vertex, index, uniform), textures, sampler, targets, sets created before the device");
		if(negative)
			scenario_negative(t);
		else
			scenario_sync(t, failures);
		sync_active = t->engine->renderer->vk.syncValidation ? 1 : 0;
		shader_accesses = t->engine->renderer->vk.syncShaderAccesses ? 1 : 0;
		abyssal_engine_destroy(t->engine);
		CHECK(0u == alloc.live_blocks && 0u == alloc.live_bytes, "every engine host allocation released at destroy");
	}
	abyssal_platform_glfw_shutdown(t->platform);
	abyssal_platform_glfw_free_shaders(shaders, 2);
	free(t);
	fflush(stdout);

	if(features && !no_sync)
	{
		CHECK(1 == sync_active, "synchronization validation active in the engine instance (settings.debug = ABYSSAL_ENGINE_DEBUG_SYNC)");
		if(!shader_accesses)
			fprintf(stderr, "  WARNING: no VK_EXT_layer_settings: descriptor (uniform buffer, sampled image) accesses NOT validated\n");
		else
			fprintf(stderr, "  shader-access heuristic on: uniform buffer and sampled image accesses validated\n");
	}
	else if(no_sync)
		CHECK(0 == sync_active, "synchronization validation NOT active with settings.debug = 1");
	const int messages = count_lines(log_path, "validation layer:", 1);
	/* debug report messages carry the text only: a synchronization hazard reads "... hazard detected." */
	const int hazards = count_lines(log_path, "hazard detected", 0);
	fprintf(stderr, "  validation messages: %d (synchronization hazards: %d)\n", messages, hazards);
	if(negative && !no_sync)
		CHECK(hazards > 0, "negative control: the unsynchronized fill is reported as a synchronization hazard");
	else if(negative)
		CHECK(0 == hazards, "control without the opt-in: the same hazard is NOT reported (synchronization validation off)");
	else if(validation)
	{
		CHECK(0 == messages, "no validation message (core + synchronization validation) over the whole run");
		if(!features)
			fprintf(stderr, "  WARNING: the installed layer has no VK_EXT_validation_features: synchronization NOT validated\n");
	}
	else
		fprintf(stderr, "  WARNING: VK_LAYER_KHRONOS_validation not installed: nothing validated\n");

	if(0 != failures_count)
	{
		fprintf(stderr, "%d failure(s), engine output in %s\n", failures_count, log_path);
		return 1;
	}
	fprintf(stderr, "All GPU synchronization tests passed%s%s\n", negative ? " (negative control)" : "", no_sync ? " without the sync opt-in" : "");
	return 0;
}
