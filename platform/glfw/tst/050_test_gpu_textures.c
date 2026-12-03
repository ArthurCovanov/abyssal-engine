/**
 * @file    050_test_gpu_textures.c
 * @brief   GPU test of textures, samplers, binding sets and the transient
 *          uniform ring (DESIGN-0003 S6) on a real (hidden) window, a real
 *          Vulkan device and, when installed, the validation layer.
 *
 * @details Application-driven frames with the demo shaders textured.vert +
 *          textured.frag: set 0 = { binding 0 UNIFORM_BUFFER_DYNAMIC (the
 *          transient ring: offset / scale / tint per draw), binding 1
 *          COMBINED_IMAGE_SAMPLER }. Scenarios:
 *            - textured quad drawn for real: texture 64x64 RGBA8 with a
 *              checkerboard and a GPU mip chain, created BEFORE the device
 *              (CPU copy staged with the first surface), sampler, binding set
 *              built from the pipeline layout (set layout shared through the
 *              cache: one distinct layout); the texture contents read back
 *              (TEST ONLY) equal the uploaded texels; an update of a region
 *              is visible in the read-back;
 *            - dynamic uniform: two draws per frame with their own ring
 *              offsets; steady state: driver allocation counter and host
 *              allocator calls flat over 200 frames;
 *            - ring overflow refused whole (TRANSIENT_RING_EXHAUSTED_EXCEPTION
 *              as the command error, *data NULL), growth at the next
 *              frame_begin, the same frame then succeeds;
 *            - growth refused by a CONTROLLED STAGING budget
 *              (frame_info.transient_status = MEMORY_BUDGET_EXCEEDED_EXCEPTION),
 *              then granted after abyssal_engine_set_memory_budget;
 *            - texture budget refusal (GPU budget at the current use):
 *              MEMORY_BUDGET_EXCEEDED_EXCEPTION, nothing kept;
 *            - texture, sampler and binding set destroyed right after the
 *              submit of the frame that uses them: handles stale at once,
 *              Vulkan objects released once the serial completes, no wait;
 *            - misaligned dynamic offset: GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION
 *              as the command error, nothing recorded;
 *            - updatable binding set updated right after the submit of a frame
 *              reading it (new descriptor set, old one retired by serial),
 *              then reserve_transient at IDLE with frames in flight (sets
 *              naming the ring rewritten), no device wait;
 *            - leak report: a named sampler left alive at destroy.
 *          Validation: every message fails the test. `--negative-control`
 *          sets the test-only switch retire_immediately and destroys the
 *          texture right after the submit of a frame sampling it: the layer
 *          must report it.
 *
 *          Exit codes: 0 pass, 1 failure, 77 skipped (no window system, no
 *          Vulkan GPU, demo shaders not built, or no validation layer for the
 *          negative control). Run from a directory holding res/shaders/.
 *          Usage: 050_test_gpu_textures [--negative-control] [--log <file>]
 *
 * @par Français
 *          Test GPU des textures, samplers, binding sets et de l'anneau
 *          uniforme transitoire : quad texturé réel, relecture, croissance de
 *          l'anneau, budgets, destruction en vol ; contrôle négatif.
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

/** Texture side (texels) and uniform block size (offset_scale + tint). */
#define TEX_SIZE 64u
#define BLOCK_SIZE 32u

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } \
                              else { fprintf(stderr, "  ok   %s\n", msg); } } while(0)

static const abyssal_platform_glfw_shader_file k_files[2] = {
	{ ABYSSAL_SHADER_STAGE_VERTEX, "res/shaders/textured.vert.spv", "main" },
	{ ABYSSAL_SHADER_STAGE_FRAGMENT, "res/shaders/textured.frag.spv", "main" }
};

/* Quad: position vec2 + uv vec2 per vertex (16 bytes) */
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

/** host.log of the test: engine lines into the captured stdout (leak report checked there). */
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
/* Frames (application-driven)                                          */
/* ------------------------------------------------------------------ */

typedef struct gpu_test
{
	abyssal_platform_glfw* platform;
	abyssal_engine* engine;
	test_allocator_user* alloc;
	abyssal_engine_graphics_pipeline pipeline;
	abyssal_engine_buffer vertices;
	abyssal_engine_buffer indices;
	abyssal_engine_texture texture;
	abyssal_engine_sampler sampler;
	abyssal_engine_binding_set set;
	uint64_t frames;
	uint64_t frame_errors;
	abyssal_engine_status first_error;
	abyssal_engine_frame_info info;  /**< Of the last frame_begin. */
} gpu_test;

/** Frame plan: draws, extra ring bytes asked first, offset added to the first draw's dynamic offset. */
typedef struct frame_plan
{
	uint32_t draws;          /**< Quads drawn (0 = an empty pass). */
	uint32_t extra_bytes;    /**< cmd_transient_alloc of that size before the draws (0 = none). */
	uint32_t misalign;       /**< Added to the dynamic offset of the first draw. */
	abyssal_engine_binding_set set; /**< Binding set bound (0 = t->set). */
	void* extra_data;        /**< Out: *data of the extra allocation. */
} frame_plan;

/** One frame drawing plan->draws quads, each with its own ring block. Returns stats.skip_reason. */
static uint32_t frame(gpu_test* t, frame_plan* plan, abyssal_engine_frame_stats* stats)
{
	abyssal_engine_event events[64];
	uint32_t count = 0;
	uint32_t d = 0;
	abyssal_engine_acquired_frame* acquired = NULL;
	abyssal_engine_frame_skip skip = ABYSSAL_FRAME_SKIP_ERROR;
	abyssal_engine_cmd* cmd = NULL;
	const abyssal_engine_binding_set set = (0u != plan->set.id) ? plan->set : t->set;
	abyssal_platform_glfw_poll_events(t->platform, events, 64, &count);
	(void)abyssal_engine_frame_begin(t->engine, abyssal_platform_glfw_now_ns(), events, count, &(t->info), sizeof(t->info));
	(void)abyssal_engine_frame_acquire(t->engine, &acquired, &skip);
	plan->extra_data = NULL;
	if(ABYSSAL_FRAME_RENDERED == skip && RETURN_SUCCESS == abyssal_engine_pass_begin(acquired, NULL, &cmd))
	{
		const abyssal_engine_buffer bound[1] = { t->vertices };
		const uint64_t zero[1] = { 0 };
		abyssal_engine_cmd_bind_pipeline(cmd, t->pipeline);
		abyssal_engine_cmd_bind_vertex_buffers(cmd, 0, 1, bound, zero);
		abyssal_engine_cmd_bind_index_buffer(cmd, t->indices, 0, ABYSSAL_INDEX_TYPE_UINT16);
		if(0u != plan->extra_bytes)
		{
			uint32_t ignored = 0;
			abyssal_engine_cmd_transient_alloc(cmd, plan->extra_bytes, &(plan->extra_data), &ignored);
		}
		for(d = 0; d < plan->draws; d++)
		{
			const float wave = (float)(t->frames % 100u) * 0.002f;
			const float block[8] = { -0.5f + (float)d * 0.5f + wave, 0.0f, 0.2f, 0.2f, 1.0f, 1.0f - wave, 1.0f, 1.0f };
			uint32_t offset = 0;
			abyssal_engine_cmd_transient_uniform(cmd, BLOCK_SIZE, block, &offset);
			if(0u == d)
				offset += plan->misalign;
			abyssal_engine_cmd_bind_binding_set(cmd, 0, set, 1, &offset);
			abyssal_engine_cmd_draw_indexed(cmd, 6, 1, 0, 0, 0);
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

/** n plain frames of 2 draws. */
static void frames(gpu_test* t, uint32_t n, abyssal_engine_frame_stats* stats)
{
	uint32_t i = 0;
	for(i = 0; i < n; i++)
	{
		frame_plan plan;
		memset(&plan, 0, sizeof(plan));
		plan.draws = 2;
		(void)frame(t, &plan, stats);
	}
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

/** Checkerboard of 8x8 cells, two colours; the texel (x, y) of level 0. */
static uint32_t checker_texel(uint32_t x, uint32_t y)
{
	return (0u == (((x >> 3) ^ (y >> 3)) & 1u)) ? 0xFF2040E0u : 0xFFE0E0E0u;
}

static void fill_checker(uint32_t* texels)
{
	uint32_t x = 0, y = 0;
	for(y = 0; y < TEX_SIZE; y++)
		for(x = 0; x < TEX_SIZE; x++)
			texels[y * TEX_SIZE + x] = checker_texel(x, y);
}

static abyssal_engine_texture_desc texture_desc(const void* data, const char* name)
{
	abyssal_engine_texture_desc desc;
	memset(&desc, 0, sizeof(desc));
	desc.format = ABYSSAL_FORMAT_RGBA8_UNORM;
	desc.width = TEX_SIZE;
	desc.height = TEX_SIZE;
	desc.mip_levels = ABYSSAL_TEXTURE_MIP_FULL_CHAIN;
	desc.usage = ABYSSAL_TEXTURE_USAGE_SAMPLED;
	desc.generate_mips = 1;
	desc.initial_data = data;
	desc.debug_name = name;
	return desc;
}

static abyssal_engine_sampler_desc sampler_desc(const char* name)
{
	abyssal_engine_sampler_desc desc;
	memset(&desc, 0, sizeof(desc));
	desc.mag_filter = ABYSSAL_FILTER_NEAREST;
	desc.min_filter = ABYSSAL_FILTER_LINEAR;
	desc.mipmap_mode = ABYSSAL_MIPMAP_MODE_LINEAR;
	desc.debug_name = name;
	return desc;
}

/** Binding set from the pipeline layout: ring at binding 0, texture + sampler at binding 1. */
static abyssal_engine_status create_set(gpu_test* t, abyssal_engine_texture texture, abyssal_engine_sampler sampler, const char* name,
                                        abyssal_engine_binding_set* out)
{
	abyssal_engine_binding_set_entry entries[2];
	abyssal_engine_binding_set_desc desc;
	memset(entries, 0, sizeof(entries));
	entries[0].binding = 0;
	entries[0].range = BLOCK_SIZE; // buffer { 0 }: the transient ring
	entries[1].binding = 1;
	entries[1].texture = texture;
	entries[1].sampler = sampler;
	memset(&desc, 0, sizeof(desc));
	desc.pipeline = t->pipeline;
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

/** Read back level 0 of handle (TEST ONLY, waits for the device) and compare it with expected. */
static int texture_equals(gpu_test* t, abyssal_engine_texture handle, const uint32_t* expected)
{
	static uint32_t read[TEX_SIZE * TEX_SIZE];
	memset(read, 0, sizeof(read));
	AbyssalReturnInfo info = renderer_test_read_texture(t->engine->renderer, gpu_texture(t->engine, handle), 0, read, sizeof(read));
	if(RETURN_SUCCESS != info.code)
	{
		fprintf(stderr, "  read-back failed: %s\n", abyssal_engine_status_string(info.code));
		return 0;
	}
	return 0 == memcmp(read, expected, sizeof(read));
}

/* ------------------------------------------------------------------ */
/* Scenarios                                                            */
/* ------------------------------------------------------------------ */

static void scenario_textures(gpu_test* t, int* failures)
{
	static uint32_t texels[TEX_SIZE * TEX_SIZE];
	abyssal_engine_frame_stats stats;
	abyssal_engine_memory_stats memory;
	uint32_t i = 0;
	abyssal_engine* engine = t->engine;
	renderer* r = engine->renderer;
	fill_checker(texels);

	/* 0. First surface: texture, sampler, binding set and ring created before the device get their GPU part */
	frames(t, 3, &stats);
	if(!r->deviceReady || !r->swapchainReady)
	{
		CHECK(0, "device and swapchain created by the first surface");
		return;
	}
	CHECK(ABYSSAL_FRAME_RENDERED == stats.skip_reason && 1u == stats.rendered && RETURN_SUCCESS == stats.command_error,
	      "textured quad drawn twice with ring uniforms (no command error)");
	CHECK(RETURN_SUCCESS == abyssal_engine_texture_status(engine, t->texture) && RETURN_SUCCESS == abyssal_engine_sampler_status(engine, t->sampler)
	      && RETURN_SUCCESS == abyssal_engine_binding_set_status(engine, t->set), "texture, sampler, binding set created before the device are READY");
	CHECK(2u * 32u <= stats.transient_used && 0u == stats.transient_refused, "ring: two blocks per frame, nothing refused");
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(engine, &memory, sizeof(memory)), "memory stats");
	CHECK(1u == memory.live[ABYSSAL_RESOURCE_TEXTURE] && 1u == memory.live[ABYSSAL_RESOURCE_SAMPLER] && 1u == memory.live[ABYSSAL_RESOURCE_BINDING_SET],
	      "one live texture, sampler, binding set");
	CHECK(1u == memory.set_layouts && 1u == memory.descriptor_sets && 1u == memory.descriptor_pools,
	      "pipeline and binding set share ONE set layout (cache by content); one descriptor set in one pool");
	CHECK(0u < memory.transient_segment_bytes && RENDERER_FRAMES_IN_FLIGHT == memory.transient_segments, "ring: one segment per frame in flight");
	CHECK(0u == engine->textures.upload_count && VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL == gpu_texture(engine, t->texture)->layout,
	      "initial data staged and recorded: image in SHADER_READ_ONLY_OPTIMAL");
	CHECK(7u == gpu_texture(engine, t->texture)->mip_levels, "full mip chain (64x64 = 7 levels)");
	CHECK(texture_equals(t, t->texture, texels), "level 0 read back equals the uploaded checkerboard");

	/* 1. Update a region: visible in the read-back */
	{
		static uint32_t patch[16 * 8];
		abyssal_engine_texture_region region;
		uint32_t x = 0, y = 0;
		for(i = 0; i < 16u * 8u; i++)
			patch[i] = 0xFF00FF00u;
		memset(&region, 0, sizeof(region));
		region.x = 8;
		region.y = 4;
		region.width = 16;
		region.height = 8;
		CHECK(RETURN_SUCCESS == abyssal_engine_update_texture(engine, t->texture, &region, patch), "update of a 16x8 region at (8, 4)");
		for(y = 4; y < 12u; y++)
			for(x = 8; x < 24u; x++)
				texels[y * TEX_SIZE + x] = 0xFF00FF00u;
		frames(t, 2, &stats);
		CHECK(texture_equals(t, t->texture, texels), "level 0 read back shows the updated region and nothing else changed");
	}

	/* 2. Steady state: driver allocations and host allocator calls flat */
	frames(t, 10, &stats);
	renderer_gpu_memory_counters counters;
	renderer_get_gpu_memory_counters(r, &counters);
	const uint64_t driver_before = counters.driver_allocations;
	const uint64_t calls_before = t->alloc->calls;
	const uint64_t idle_before = renderer_idle_count(r);
	uint32_t rendered = 0;
	for(i = 0; i < 200u; i++)
	{
		frames(t, 1, &stats);
		rendered += stats.rendered;
	}
	renderer_get_gpu_memory_counters(r, &counters);
	fprintf(stderr, "  steady state: driver allocations %" PRIu64 " -> %" PRIu64 ", host calls %" PRIu64 " -> %" PRIu64 ", rendered %u/200\n",
	        driver_before, counters.driver_allocations, calls_before, t->alloc->calls, rendered);
	CHECK(200u == rendered, "200 frames rendered");
	CHECK(driver_before == counters.driver_allocations, "GPU allocation counter flat (dynamic uniforms from the ring)");
	CHECK(calls_before == t->alloc->calls, "host allocator calls flat on the frame path");
	CHECK(idle_before == renderer_idle_count(r), "no device wait in steady state");
	CHECK(0u == t->frame_errors, "no frame error before the refusal scenarios");
	/* S6 measurement (DESIGN-0003 A.5): ring use and image blocks in steady state on this device */
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(engine, &memory, sizeof(memory)), "memory stats for the measurement");
	fprintf(stderr, "  measure: unified %u, ring segment %" PRIu64 " x %u, high water %" PRIu64 " bytes/frame, grows %" PRIu64
	        "; GPU committed %" PRIu64 " used %" PRIu64 " blocks %u dedicated %u; STAGING committed %" PRIu64 " used %" PRIu64
	        " blocks %u; driver allocations %u\n",
	        (unsigned)memory.unified_memory, memory.transient_segment_bytes, memory.transient_segments, memory.transient_high_water,
	        memory.transient_grow_count, memory.physical[ABYSSAL_MEMORY_GPU].committed, memory.physical[ABYSSAL_MEMORY_GPU].used,
	        memory.physical[ABYSSAL_MEMORY_GPU].block_count, memory.physical[ABYSSAL_MEMORY_GPU].dedicated_count,
	        memory.physical[ABYSSAL_MEMORY_STAGING].committed, memory.physical[ABYSSAL_MEMORY_STAGING].used,
	        memory.physical[ABYSSAL_MEMORY_STAGING].block_count, memory.device_memory_allocations);
	{
		const uint64_t align = engine->caps.binding.min_uniform_offset_alignment;
		const uint64_t expected = ((BLOCK_SIZE + align - 1u) / align) * align + BLOCK_SIZE;
		CHECK(expected == memory.transient_high_water, "high water: two blocks per frame, the second at the next aligned offset");
	}

	/* 3. Ring overflow: refused whole, growth at the next frame_begin */
	{
		CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(engine, &memory, sizeof(memory)), "memory stats before the overflow");
		const uint64_t segment = memory.transient_segment_bytes;
		const uint64_t grows = memory.transient_grow_count;
		frame_plan plan;
		memset(&plan, 0, sizeof(plan));
		plan.draws = 1;
		plan.extra_bytes = (uint32_t)segment; // the whole segment, then the draw block does not fit
		(void)frame(t, &plan, &stats);
		CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == stats.command_error && 0u < stats.transient_refused,
		      "request beyond the segment refused whole: TRANSIENT_RING_EXHAUSTED_EXCEPTION, bytes refused counted");
		memset(&plan, 0, sizeof(plan));
		plan.draws = 1;
		plan.extra_bytes = (uint32_t)segment;
		(void)frame(t, &plan, &stats);
		CHECK(RETURN_SUCCESS == stats.command_error && 1u == stats.transient_grew && NULL != plan.extra_data,
		      "grown at the next frame_begin: the same frame succeeds");
		CHECK(RETURN_SUCCESS == t->info.transient_status, "frame_info.transient_status success after the growth");
		CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(engine, &memory, sizeof(memory)) && grows + 1u == memory.transient_grow_count
		      && memory.transient_segment_bytes > segment, "one growth, larger segments");
		frames(t, 4, &stats);
		CHECK(RETURN_SUCCESS == stats.command_error && 1u == stats.rendered, "frames after the growth (old ring retired by serial)");
	}

	/* 4. Growth refused by the STAGING budget, then granted after a raise */
	{
		CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(engine, &memory, sizeof(memory)), "memory stats before the budget");
		const uint64_t segment = memory.transient_segment_bytes;
		const uint64_t staging = memory.category[ABYSSAL_MEMORY_STAGING].current;
		CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(engine, ABYSSAL_MEMORY_STAGING, staging), "STAGING budget set to its current use");
		frame_plan plan;
		memset(&plan, 0, sizeof(plan));
		plan.draws = 1;
		plan.extra_bytes = (uint32_t)segment;
		(void)frame(t, &plan, &stats);
		CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == stats.command_error, "overflow under the budget");
		memset(&plan, 0, sizeof(plan));
		plan.draws = 1;
		(void)frame(t, &plan, &stats);
		CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == t->info.transient_status && 0u == stats.transient_grew,
		      "growth refused by the budget: frame_info.transient_status MEMORY_BUDGET_EXCEEDED_EXCEPTION");
		CHECK(RETURN_SUCCESS == stats.command_error && 1u == stats.rendered, "the ring keeps working at its old size");
		CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(engine, ABYSSAL_MEMORY_STAGING, ABYSSAL_MEMORY_UNLIMITED), "budget raised");
		(void)frame(t, &plan, &stats);
		CHECK(RETURN_SUCCESS == t->info.transient_status && 1u == stats.transient_grew, "growth retried after the budget change and granted");
	}

	/* 5. Texture refused by the GPU budget: nothing kept */
	{
		CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(engine, &memory, sizeof(memory)), "memory stats before the GPU budget");
		const uint64_t gpu = memory.category[ABYSSAL_MEMORY_GPU].current;
		const uint32_t live = memory.live[ABYSSAL_RESOURCE_TEXTURE];
		renderer_get_gpu_memory_counters(r, &counters);
		const uint32_t device_allocations = counters.device_allocations;
		CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(engine, ABYSSAL_MEMORY_GPU, gpu), "GPU budget set to its current use");
		abyssal_engine_texture refused = { 77 };
		abyssal_engine_texture_desc desc = texture_desc(texels, "refused");
		CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_create_texture(engine, &desc, &refused) && 0u == refused.id,
		      "texture over the GPU budget refused: MEMORY_BUDGET_EXCEEDED_EXCEPTION, no handle");
		renderer_get_gpu_memory_counters(r, &counters);
		CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(engine, &memory, sizeof(memory)) && gpu == memory.category[ABYSSAL_MEMORY_GPU].current
		      && live == memory.live[ABYSSAL_RESOURCE_TEXTURE] && device_allocations == counters.device_allocations,
		      "nothing kept (GPU use, live textures, device allocations)");
		CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(engine, ABYSSAL_MEMORY_GPU, ABYSSAL_MEMORY_UNLIMITED), "GPU budget lifted");
	}

	/* 6. Misaligned dynamic offset: command error, nothing recorded */
	{
		frame_plan plan;
		memset(&plan, 0, sizeof(plan));
		plan.draws = 1;
		plan.misalign = 4;
		(void)frame(t, &plan, &stats);
		CHECK(GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION == stats.command_error, "misaligned dynamic offset: GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION");
		frames(t, 1, &stats);
		CHECK(RETURN_SUCCESS == stats.command_error, "next frame clean");
	}

	/* 7. Destroy in flight: texture, sampler, binding set right after the submit of a frame using them */
	t->frame_errors = 0; // scenarios 3, 4 and 6 failed frames on purpose / échecs voulus
	{
		abyssal_engine_texture spare = { 0 };
		abyssal_engine_sampler spare_sampler = { 0 };
		abyssal_engine_binding_set spare_set = { 0 };
		abyssal_engine_texture_desc desc = texture_desc(texels, "spare");
		abyssal_engine_sampler_desc sdesc = sampler_desc("spare-sampler");
		CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(engine, &desc, &spare)
		      && RETURN_SUCCESS == abyssal_engine_create_sampler(engine, &sdesc, &spare_sampler)
		      && RETURN_SUCCESS == create_set(t, spare, spare_sampler, "spare-set", &spare_set), "spare texture, sampler, binding set");
		frame_plan plan;
		memset(&plan, 0, sizeof(plan));
		plan.draws = 2;
		plan.set = spare_set;
		(void)frame(t, &plan, &stats);
		(void)frame(t, &plan, &stats);
		CHECK(1u == stats.rendered && RETURN_SUCCESS == stats.command_error, "frame sampling the spare texture submitted");
		const uint64_t idle = renderer_idle_count(r);
		const VkImage image = gpu_texture(engine, spare)->image;
		const uint32_t retired = engine->retire.count;
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(engine, spare_set) && RETURN_SUCCESS == abyssal_engine_destroy_texture(engine, spare)
		      && RETURN_SUCCESS == abyssal_engine_destroy_sampler(engine, spare_sampler), "destroy all three while in flight");
		CHECK(retired + 3u == engine->retire.count && VK_NULL_HANDLE != image && image == gpu_texture(engine, spare)->image,
		      "queued: the VkImage is still alive");
		CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_texture_status(engine, spare)
		      && RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_binding_set_status(engine, spare_set), "handles stale at once");
		frames(t, 4, &stats);
		CHECK(VK_NULL_HANDLE == gpu_texture(engine, spare)->image, "released once its serial completed");
		CHECK(idle == renderer_idle_count(r), "no vkDeviceWaitIdle from destroy to release");
		CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(engine, &memory, sizeof(memory)) && 1u == memory.live[ABYSSAL_RESOURCE_TEXTURE]
		      && 1u == memory.descriptor_sets, "live counts back (one texture, one descriptor set)");
	}

	/* 7b. Updatable binding set rewritten right after the submit of a frame reading it (a new descriptor set,
	 *     the old one retired by serial: the validation layer reports any update of a set in use), then
	 *     reserve_transient at IDLE: the ring grows and every set naming it is rewritten the same way */
	{
		abyssal_engine_texture other = { 0 };
		abyssal_engine_binding_set live_set = { 0 };
		abyssal_engine_binding_set_entry entries[2];
		abyssal_engine_binding_set_desc bdesc;
		abyssal_engine_texture_desc desc = texture_desc(texels, "other");
		CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(engine, &desc, &other), "second texture");
		memset(entries, 0, sizeof(entries));
		entries[0].binding = 0;
		entries[0].range = BLOCK_SIZE;
		entries[1].binding = 1;
		entries[1].texture = t->texture;
		entries[1].sampler = t->sampler;
		memset(&bdesc, 0, sizeof(bdesc));
		bdesc.pipeline = t->pipeline;
		bdesc.entries = entries;
		bdesc.entry_count = 2;
		bdesc.updatable = 1;
		bdesc.debug_name = "updatable-set";
		CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(engine, &bdesc, &live_set), "updatable binding set");
		frame_plan plan;
		memset(&plan, 0, sizeof(plan));
		plan.draws = 2;
		plan.set = live_set;
		(void)frame(t, &plan, &stats);
		CHECK(1u == stats.rendered && RETURN_SUCCESS == stats.command_error, "frame reading the updatable set submitted");
		const uint64_t idle = renderer_idle_count(r);
		entries[1].texture = other;
		CHECK(RETURN_SUCCESS == abyssal_engine_update_binding_set(engine, live_set, entries, 2), "update while the frame is in flight");
		CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(engine, &memory, sizeof(memory)) && 3u == memory.descriptor_sets,
		      "a new descriptor set written, the old one kept for the frame in flight");
		(void)frame(t, &plan, &stats);
		CHECK(1u == stats.rendered && RETURN_SUCCESS == stats.command_error, "next frame draws with the updated set");
		CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(engine, &memory, sizeof(memory)), "memory stats before the reserve");
		const uint64_t grows = memory.transient_grow_count;
		CHECK(RETURN_SUCCESS == abyssal_engine_reserve_transient(engine, memory.transient_segment_bytes * 2u),
		      "reserve_transient at IDLE while frames are in flight");
		CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(engine, &memory, sizeof(memory)) && grows + 1u == memory.transient_grow_count,
		      "reserve counted as one growth");
		frames(t, 4, &stats);
		plan.set = live_set;
		(void)frame(t, &plan, &stats);
		CHECK(1u == stats.rendered && RETURN_SUCCESS == stats.command_error, "sets naming the ring rewritten for the grown ring");
		CHECK(idle == renderer_idle_count(r), "no vkDeviceWaitIdle for the update nor the reserve");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(engine, live_set) && RETURN_SUCCESS == abyssal_engine_destroy_texture(engine, other),
		      "updatable set and second texture destroyed");
		frames(t, 4, &stats);
		CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(engine, &memory, sizeof(memory)) && 1u == memory.descriptor_sets,
		      "every retired descriptor set released (one left: the main set)");
	}

	/* 8. Leak at teardown: a named sampler left alive */
	{
		abyssal_engine_sampler leak = { 0 };
		abyssal_engine_sampler_desc sdesc = sampler_desc("gpu-test-leak-sampler");
		CHECK(RETURN_SUCCESS == abyssal_engine_create_sampler(engine, &sdesc, &leak), "sampler left alive for the leak report");
	}
	frames(t, 1, &stats);
	CHECK(0u == t->frame_errors, "no frame error in the scenario");
	if(0u != t->frame_errors)
		fprintf(stderr, "  first frame error: %s\n", abyssal_engine_status_string(t->first_error));
}

static void scenario_negative(gpu_test* t)
{
	abyssal_engine_frame_stats stats;
	static uint32_t texels[TEX_SIZE * TEX_SIZE];
	abyssal_engine_texture spare = { 0 };
	abyssal_engine_binding_set spare_set = { 0 };
	fill_checker(texels);
	frames(t, 3, &stats);
	abyssal_engine_texture_desc desc = texture_desc(texels, "spare");
	(void)abyssal_engine_create_texture(t->engine, &desc, &spare);
	(void)create_set(t, spare, t->sampler, "spare-set", &spare_set);
	frame_plan plan;
	memset(&plan, 0, sizeof(plan));
	plan.draws = 2;
	plan.set = spare_set;
	(void)frame(t, &plan, &stats);
	t->engine->retire_immediately = 1; // TEST ONLY: unsafe immediate release
	(void)frame(t, &plan, &stats);
	(void)abyssal_engine_destroy_texture(t->engine, spare);
	(void)abyssal_engine_destroy_binding_set(t->engine, spare_set);
	frames(t, 2, &stats);
}

int main(int argc, char** argv)
{
	static uint32_t texels[TEX_SIZE * TEX_SIZE];
	int failures_count = 0;
	int* failures = &failures_count;
	const char* log_path = "050_test_gpu_textures.log";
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
	fprintf(stderr, "Abyssal Engine GPU texture tests%s\n", negative ? " (negative control)" : "");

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
	pcfg.title = "050 GPU textures";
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
	attributes[0].offset = 0;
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
	config.memory.policy = ABYSSAL_MEMORY_POLICY_CONTROLLED; // budgets enforced (scenarios 4, 5), none set yet
	config.transient_ring_bytes = 1024; // small: the overflow scenario stays cheap / petit anneau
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
		fill_checker(texels);
		abyssal_engine_buffer_desc b = buffer_desc(sizeof(k_vertices), ABYSSAL_BUFFER_USAGE_VERTEX, k_vertices, "quad");
		abyssal_engine_texture_desc tdesc = texture_desc(texels, "checker");
		abyssal_engine_sampler_desc sdesc = sampler_desc("checker-sampler");
		int created = (RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(t.engine, &desc, &(t.pipeline)));
		created &= (RETURN_SUCCESS == abyssal_engine_create_buffer(t.engine, &b, &(t.vertices)));
		b = buffer_desc(sizeof(k_indices), ABYSSAL_BUFFER_USAGE_INDEX, k_indices, "quad-indices");
		created &= (RETURN_SUCCESS == abyssal_engine_create_buffer(t.engine, &b, &(t.indices)));
		created &= (RETURN_SUCCESS == abyssal_engine_create_texture(t.engine, &tdesc, &(t.texture)));
		created &= (RETURN_SUCCESS == abyssal_engine_create_sampler(t.engine, &sdesc, &(t.sampler)));
		created &= (RETURN_SUCCESS == create_set(&t, t.texture, t.sampler, "checker-set", &(t.set)));
		CHECK(created, "pipeline, buffers, texture, sampler, binding set created before the device");
		if(!negative)
			CHECK(1u == t.engine->textures.pending_device && 1u == t.engine->binding_sets.pending_device,
			      "texture and binding set waiting for the device");
		if(negative)
			scenario_negative(&t);
		else
			scenario_textures(&t, failures);
		abyssal_engine_destroy(t.engine);
		CHECK(0u == alloc.live_blocks && 0u == alloc.live_bytes, "every engine host allocation released at destroy");
	}
	abyssal_platform_glfw_shutdown(t.platform);
	abyssal_platform_glfw_free_shaders(shaders, 2);
	fflush(stdout);

	if(!negative)
	{
		CHECK(1 == count_lines(log_path, "(gpu-test-leak-sampler) still alive at destroy", 0), "leaked sampler listed by name at destroy");
		CHECK(0 == count_lines(log_path, "GPU allocation(s) still alive at device destruction", 1), "GPU allocator empty at device destruction");
	}
	const int messages = count_lines(log_path, "validation layer:", 1);
	if(negative)
		CHECK(messages > 0, "negative control: a texture released in flight is reported by the validation layer");
	else if(validation)
		CHECK(0 == messages, "no validation message (uploads, mips, ring, binding sets, growth, destroy in flight, teardown)");
	else
		fprintf(stderr, "  note: VK_LAYER_KHRONOS_validation not installed, validation not checked\n");

	if(0 != failures_count)
	{
		fprintf(stderr, "%d failure(s), engine output in %s\n", failures_count, log_path);
		return 1;
	}
	fprintf(stderr, "All GPU texture tests passed%s\n", negative ? " (negative control)" : "");
	return 0;
}
