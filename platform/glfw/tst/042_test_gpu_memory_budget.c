/**
 * @file    042_test_gpu_memory_budget.c
 * @brief   GPU test of the controlled memory mode (DESIGN-0003 S5) on a real
 *          (hidden) window, a real Vulkan device and, when installed, the
 *          validation layer.
 *
 * @details Application-driven frames with the demo shaders quad.vert +
 *          base.frag (the quad of 041: indexed, instanced, vertex attributes).
 *          Two engine instances, both with config.memory.policy =
 *          CONTROLLED:
 *            engine A (no ceiling in the config):
 *              - after the first surface: the swapchain estimate is GPU
 *                infrastructure, the central state is HOST infrastructure,
 *                and no buffer is counted yet;
 *              - quad buffers created, 30 frames drawn: GPU logical bytes
 *                above the infrastructure, physical device memory committed
 *                >= used > 0, reported apart from the logical bytes;
 *              - GPU budget set to the current use: a 64 KiB STATIC buffer is
 *                refused (MEMORY_BUDGET_EXCEEDED_EXCEPTION, handle {0},
 *                failure detail BUDGET / GPU / requested / used / budget);
 *                driver allocation count and physical committed unchanged;
 *                60 frames still draw and render; raising the budget makes
 *                the same creation succeed;
 *              - every buffer and the pipeline destroyed, frames until the
 *                retirement drained (time bounded): no pending GPU release,
 *                GPU current back to the infrastructure part.
 *            engine B (config.memory.budget[GPU] = 1 byte): the swapchain
 *              estimate alone is over budget: frames are still presented, the
 *              GPU bit of over_budget_mask is set on every frame, one overrun
 *              episode is counted (not one per frame), and an application
 *              buffer is refused with infra_over_budget = 1.
 *          Every run: 0 validation message, no "out of balance" WARNING at
 *          destroy, no leaked object, no host allocation left.
 *          Validation: settings.debug = 1 when VK_LAYER_KHRONOS_validation is
 *          installed; every message fails the test.
 *
 *          Exit codes: 0 pass, 1 failure, 77 skipped (no window system, no
 *          Vulkan GPU, demo shaders not built). Run from a directory holding
 *          res/shaders/.
 *          Usage: 042_test_gpu_memory_budget [--log <file>]
 *
 * @par Francais
 *          Test GPU du mode memoire controle (S5) : deux instances CONTROLLED,
 *          infrastructure forcee (swapchain, etat central), budget GPU egal a
 *          l'usage courant (refus sans allocation, rendu conserve), relevement
 *          du budget, budget de 1 octet (overrun compte une fois), liberation
 *          finale ; zero message de validation.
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
#include "rendering/vulkan/vulkan_buffer.h"
#include "rendering/buffer/buffer_store.h"
#include "memory/memory_accounting.h"
#include "gpu_test_select.h"

/** Exit code of a skipped test (CTest SKIP_RETURN_CODE). */
#define TEST_SKIPPED 77

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } \
                              else { fprintf(stderr, "  ok   %s\n", msg); } } while(0)

/** Budget raised by the test after the refusal (bytes). */
#define BUDGET_RAISE (1024u * 1024u)
/** Size of the buffer refused under the exact budget (bytes). */
#define REFUSED_SIZE (64u * 1024u)

static const abyssal_platform_glfw_shader_file k_files[2] = {
	{ ABYSSAL_SHADER_STAGE_VERTEX, "res/shaders/quad.vert.spv", "main" },
	{ ABYSSAL_SHADER_STAGE_FRAGMENT, "res/shaders/base.frag.spv", "main" }
};

static const abyssal_engine_push_constant_range k_push = { ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0, 8 };

/* Quad: position vec2 + colour vec3 per vertex (20 bytes) */
static const float k_vertices[4 * 5] = {
	-0.25f, -0.25f, 1.0f, 0.0f, 0.0f,
	 0.25f, -0.25f, 0.0f, 1.0f, 0.0f,
	 0.25f,  0.25f, 0.0f, 0.0f, 1.0f,
	-0.25f,  0.25f, 1.0f, 1.0f, 0.0f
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

/** host.log of the test: engine lines into the captured stdout (balance and leak reports checked there). */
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
/* Frames and helpers                                                   */
/* ------------------------------------------------------------------ */

typedef struct gpu_test
{
	abyssal_platform_glfw* platform;
	abyssal_engine* engine;
	abyssal_engine_graphics_pipeline pipeline;
	abyssal_engine_buffer vertices;   /**< STATIC, vertex. */
	abyssal_engine_buffer indices;    /**< STATIC, index. */
	abyssal_engine_buffer instances;  /**< DYNAMIC, vertex (per instance). */
	abyssal_engine_buffer colours;    /**< STATIC, vertex: re-uploaded every drawn frame. */
	uint64_t frames;
	uint64_t frame_errors;
	abyssal_engine_status first_error;
	abyssal_engine_status update_error;
} gpu_test;

/**
 * One frame. draw != 0: the DYNAMIC instance offsets and a STATIC colour range
 * are rewritten, then the quad is drawn (indexed, 2 instances). draw == 0: an
 * empty render pass (the frame is still presented). Returns stats->skip_reason.
 */
static uint32_t run_frame(gpu_test* t, int draw, abyssal_engine_frame_stats* stats)
{
	abyssal_engine_event events[64];
	uint32_t count = 0;
	abyssal_engine_acquired_frame* acquired = NULL;
	abyssal_engine_frame_skip skip = ABYSSAL_FRAME_SKIP_ERROR;
	abyssal_engine_cmd* cmd = NULL;
	abyssal_engine_status status = RETURN_SUCCESS;
	const float wave = (float)(t->frames % 100u) * 0.004f;
	abyssal_platform_glfw_poll_events(t->platform, events, 64, &count);
	(void)abyssal_engine_frame_begin(t->engine, abyssal_platform_glfw_now_ns(), events, count, NULL, 0);
	if(draw)
	{
		const float offsets[4] = { -0.4f + wave, 0.0f, 0.4f - wave, 0.0f };
		const float red[3] = { 1.0f, wave, wave };
		status = abyssal_engine_update_buffer(t->engine, t->instances, 0, offsets, sizeof(offsets));
		if(RETURN_SUCCESS == status)
			status = abyssal_engine_update_buffer(t->engine, t->colours, 2u * sizeof(float), red, sizeof(red));
		if(RETURN_SUCCESS != status && RETURN_SUCCESS == t->update_error)
			t->update_error = status;
	}
	(void)abyssal_engine_frame_acquire(t->engine, &acquired, &skip);
	if(ABYSSAL_FRAME_RENDERED == skip && RETURN_SUCCESS == abyssal_engine_pass_begin(acquired, NULL, &cmd))
	{
		if(draw)
		{
			uint32_t width = 0, height = 0;
			abyssal_engine_frame_extent(acquired, &width, &height);
			const float push[2] = { (float)t->frames * 0.05f, (0u < height) ? (float)width / (float)height : 1.0f };
			const abyssal_engine_buffer bound[2] = { t->vertices, t->instances };
			const uint64_t zero[2] = { 0, 0 };
			abyssal_engine_cmd_bind_pipeline(cmd, t->pipeline);
			abyssal_engine_cmd_push_constants(cmd, ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0, sizeof(push), push);
			abyssal_engine_cmd_bind_vertex_buffers(cmd, 0, 2, bound, zero);
			abyssal_engine_cmd_bind_index_buffer(cmd, t->indices, 0, ABYSSAL_INDEX_TYPE_UINT16);
			abyssal_engine_cmd_draw_indexed(cmd, 6, 2, 0, 0, 0);
		}
		(void)abyssal_engine_pass_end(cmd);
	}
	status = abyssal_engine_frame_end(t->engine, stats, sizeof(*stats));
	t->frames++;
	if(RETURN_SUCCESS != status)
	{
		if(0u == t->frame_errors)
			t->first_error = status;
		t->frame_errors++;
	}
	return stats->skip_reason;
}

static abyssal_engine_buffer_desc buffer_desc(uint64_t size, uint32_t usage, abyssal_engine_update_rate rate, const void* data,
                                              const char* name)
{
	abyssal_engine_buffer_desc desc;
	memset(&desc, 0, sizeof(desc));
	desc.size = size;
	desc.usage = usage;
	desc.update_rate = rate;
	desc.initial_data = data;
	desc.debug_name = name;
	return desc;
}

static int memory_stats(const abyssal_engine* engine, abyssal_engine_memory_stats* stats)
{
	memset(stats, 0, sizeof(*stats));
	return RETURN_SUCCESS == abyssal_engine_get_memory_stats(engine, stats, sizeof(*stats));
}

static int last_failure(const abyssal_engine* engine, abyssal_engine_memory_failure* failure)
{
	memset(failure, 0, sizeof(*failure));
	return RETURN_SUCCESS == abyssal_engine_last_memory_failure(engine, failure, sizeof(*failure));
}

/** Quad pipeline of 041 (vertex attributes: binding 0 per vertex, binding 1 per instance). */
static abyssal_engine_status create_pipeline(gpu_test* t, abyssal_engine_shader_desc* shaders)
{
	abyssal_engine_vertex_binding_desc bindings[2];
	abyssal_engine_vertex_attribute_desc attributes[3];
	abyssal_engine_graphics_pipeline_desc desc;
	memset(bindings, 0, sizeof(bindings));
	memset(attributes, 0, sizeof(attributes));
	bindings[0].binding = 0;
	bindings[0].stride = 5u * sizeof(float);
	bindings[0].input_rate = ABYSSAL_VERTEX_INPUT_RATE_VERTEX;
	bindings[1].binding = 1;
	bindings[1].stride = 2u * sizeof(float);
	bindings[1].input_rate = ABYSSAL_VERTEX_INPUT_RATE_INSTANCE;
	attributes[0].location = 0;
	attributes[0].binding = 0;
	attributes[0].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X2;
	attributes[0].offset = 0;
	attributes[1].location = 1;
	attributes[1].binding = 0;
	attributes[1].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X3;
	attributes[1].offset = 2u * sizeof(float);
	attributes[2].location = 2;
	attributes[2].binding = 1;
	attributes[2].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X2;
	attributes[2].offset = 0;
	memset(&desc, 0, sizeof(desc));
	desc.shaders = shaders;
	desc.shader_count = 2;
	desc.layout.push_constant_ranges = &k_push;
	desc.layout.push_constant_range_count = 1;
	desc.vertex_input.bindings = bindings;
	desc.vertex_input.binding_count = 2;
	desc.vertex_input.attributes = attributes;
	desc.vertex_input.attribute_count = 3;
	return abyssal_engine_create_graphics_pipeline(t->engine, &desc, &(t->pipeline));
}

/* ------------------------------------------------------------------ */
/* Scenarios                                                            */
/* ------------------------------------------------------------------ */

/** Engine A: infrastructure, exact budget, refusal, raised budget, release. */
static void scenario_budget(gpu_test* t, int* failures)
{
	abyssal_engine* engine = t->engine;
	abyssal_engine_frame_stats stats;
	abyssal_engine_memory_stats ms;
	abyssal_engine_memory_failure fail;
	abyssal_engine_buffer_desc d;
	abyssal_engine_buffer big;
	abyssal_engine_status status = RETURN_SUCCESS;
	uint32_t i = 0;
	uint32_t rendered = 0;
	uint64_t gpu_now = 0;
	uint64_t pending = 1u;
	uint64_t device_before = 0;
	uint64_t committed_before = 0;
	uint64_t refusals_before = 0;
	uint64_t start_ns = 0;
	const float offsets[4] = { -0.4f, 0.0f, 0.4f, 0.0f };
	memset(&big, 0, sizeof(big));

	/* 1. Infrastructure only: the first surface creates the device and the swapchain estimate */
	for(i = 0; i < 3u; i++)
		rendered += (ABYSSAL_FRAME_RENDERED == run_frame(t, 0, &stats)) ? 1u : 0u;
	CHECK(3u == rendered, "three empty frames presented");
	CHECK(memory_stats(engine, &ms), "memory stats after the first surface");
	CHECK(ABYSSAL_MEMORY_POLICY_CONTROLLED == ms.policy, "policy CONTROLLED");
	CHECK(0u < ms.device_memory_allocation_limit, "device exists (allocation limit reported)");
	CHECK(0u < ms.category[ABYSSAL_MEMORY_GPU].infra_current, "GPU infrastructure: swapchain estimate held");
	CHECK(ms.category[ABYSSAL_MEMORY_GPU].current == ms.category[ABYSSAL_MEMORY_GPU].infra_current,
	      "GPU current = infrastructure before any buffer");
	CHECK(0u < ms.category[ABYSSAL_MEMORY_HOST].infra_current, "HOST infrastructure: central state held");
	CHECK(0u == ms.live[ABYSSAL_RESOURCE_BUFFER], "no buffer live before the creations");

	/* Quad: buffers of 041, created with the device (immediate) */
	d = buffer_desc(sizeof(k_vertices), ABYSSAL_BUFFER_USAGE_VERTEX, ABYSSAL_UPDATE_STATIC, k_vertices, "quad");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(engine, &d, &t->vertices), "quad vertex buffer created");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(engine, &d, &t->colours), "colour buffer created");
	d = buffer_desc(sizeof(k_indices), ABYSSAL_BUFFER_USAGE_INDEX, ABYSSAL_UPDATE_STATIC, k_indices, "quad-indices");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(engine, &d, &t->indices), "index buffer created");
	d = buffer_desc(sizeof(offsets), ABYSSAL_BUFFER_USAGE_VERTEX, ABYSSAL_UPDATE_DYNAMIC, offsets, "instances");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(engine, &d, &t->instances), "instance buffer created");

	/* 2. Quad drawn for 30 frames: GPU logical bytes above the infrastructure, physical apart */
	rendered = 0;
	for(i = 0; i < 30u; i++)
		rendered += (ABYSSAL_FRAME_RENDERED == run_frame(t, 1, &stats)) ? 1u : 0u;
	CHECK(30u == rendered && 1u == stats.rendered && RETURN_SUCCESS == stats.command_error, "30 frames with the quad rendered");
	CHECK(memory_stats(engine, &ms), "memory stats after 30 frames");
	CHECK(ms.category[ABYSSAL_MEMORY_GPU].current > ms.category[ABYSSAL_MEMORY_GPU].infra_current,
	      "GPU logical bytes of the buffers counted above the infrastructure");
	CHECK(0u < ms.physical[ABYSSAL_MEMORY_GPU].used && ms.physical[ABYSSAL_MEMORY_GPU].committed >= ms.physical[ABYSSAL_MEMORY_GPU].used,
	      "physical GPU: committed >= used > 0");
	CHECK(0u < ms.device_memory_allocations && ms.device_memory_allocations <= ms.device_memory_allocation_limit,
	      "driver allocations within the limit");
	CHECK(0u == ms.category[ABYSSAL_MEMORY_GPU].refusals && 0u == ms.category[ABYSSAL_MEMORY_GPU].budget,
	      "no budget and no refusal yet");

	/* 3. GPU budget = current use: one more buffer is refused before anything is allocated */
	gpu_now = ms.category[ABYSSAL_MEMORY_GPU].current;
	CHECK(0u == ms.category[ABYSSAL_MEMORY_GPU].pending_release, "no pending release before the refusal");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(engine, ABYSSAL_MEMORY_GPU, gpu_now), "GPU budget set to the current use");
	device_before = ms.device_memory_allocations;
	committed_before = ms.physical[ABYSSAL_MEMORY_GPU].committed;
	refusals_before = ms.category[ABYSSAL_MEMORY_GPU].refusals;
	d = buffer_desc(REFUSED_SIZE, ABYSSAL_BUFFER_USAGE_VERTEX, ABYSSAL_UPDATE_STATIC, NULL, "over-budget");
	status = abyssal_engine_create_buffer(engine, &d, &big);
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == status, "64 KiB buffer refused: MEMORY_BUDGET_EXCEEDED_EXCEPTION");
	CHECK(0u == big.id, "refused creation returns the handle {0}");
	CHECK(last_failure(engine, &fail), "failure detail readable");
	CHECK(ABYSSAL_MEMORY_FAILURE_BUDGET == fail.reason && ABYSSAL_MEMORY_GPU == fail.category, "detail: reason BUDGET, category GPU");
	CHECK(fail.requested >= REFUSED_SIZE, "detail: requested >= the buffer size");
	CHECK(gpu_now == fail.used && gpu_now == fail.budget, "detail: used == current, budget == the set value");
	CHECK(0u == fail.infra_over_budget, "detail: infrastructure alone does not exceed the budget");
	CHECK(memory_stats(engine, &ms), "memory stats after the refusal");
	CHECK(device_before == ms.device_memory_allocations && committed_before == ms.physical[ABYSSAL_MEMORY_GPU].committed,
	      "refusal: driver allocation count and physical committed unchanged");
	CHECK(gpu_now == ms.category[ABYSSAL_MEMORY_GPU].current && refusals_before + 1u == ms.category[ABYSSAL_MEMORY_GPU].refusals,
	      "refusal: GPU current unchanged, refusal counted once");
	CHECK(gpu_now == ms.category[ABYSSAL_MEMORY_GPU].budget, "stats: budget == the set value");
	rendered = 0;
	for(i = 0; i < 60u; i++)
		rendered += (ABYSSAL_FRAME_RENDERED == run_frame(t, 1, &stats)) ? 1u : 0u;
	CHECK(60u == rendered, "60 frames drawing the quad under the exact budget: all rendered");

	/* 4. Budget raised: the same creation succeeds */
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(engine, ABYSSAL_MEMORY_GPU, gpu_now + BUDGET_RAISE), "GPU budget raised by 1 MiB");
	status = abyssal_engine_create_buffer(engine, &d, &big);
	CHECK(RETURN_SUCCESS == status && 0u != big.id, "same creation succeeds after the raise");

	/* 6. Destroy every buffer and the pipeline, frames until the retirement drained (time bounded) */
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(engine, big), "over-budget buffer destroyed");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(engine, t->vertices), "vertex buffer destroyed");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(engine, t->colours), "colour buffer destroyed");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(engine, t->indices), "index buffer destroyed");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(engine, t->instances), "instance buffer destroyed");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(engine, t->pipeline), "pipeline destroyed");
	start_ns = abyssal_platform_glfw_now_ns();
	for(i = 0; i < 4u || (0u != pending && i < 100000u && abyssal_platform_glfw_now_ns() - start_ns < 5000000000u); i++)
	{
		(void)run_frame(t, 0, &stats);
		if(memory_stats(engine, &ms))
			pending = ms.category[ABYSSAL_MEMORY_GPU].pending_release;
	}
	CHECK(memory_stats(engine, &ms), "memory stats after the releases");
	CHECK(0u == ms.category[ABYSSAL_MEMORY_GPU].pending_release, "GPU pending_release drained");
	CHECK(ms.category[ABYSSAL_MEMORY_GPU].current == ms.category[ABYSSAL_MEMORY_GPU].infra_current,
	      "GPU current = infrastructure again");
	CHECK(0u == ms.live[ABYSSAL_RESOURCE_BUFFER] && 0u == ms.live[ABYSSAL_RESOURCE_GRAPHICS_PIPELINE], "no buffer or pipeline live");
	CHECK(0u == t->frame_errors, "no frame error in the scenario");
	CHECK(RETURN_SUCCESS == t->update_error, "every update accepted");
	if(0u != t->frame_errors)
		fprintf(stderr, "  first frame error: %s\n", abyssal_engine_status_string(t->first_error));
}

/** Engine B: budget of 1 byte from the config: presented frames, one overrun episode, refusal detail. */
static void scenario_tight(gpu_test* t, int* failures)
{
	abyssal_engine* engine = t->engine;
	abyssal_engine_frame_stats stats;
	abyssal_engine_memory_stats ms;
	abyssal_engine_memory_failure fail;
	abyssal_engine_buffer_desc d;
	abyssal_engine_buffer small;
	abyssal_engine_status status = RETURN_SUCCESS;
	uint32_t i = 0;
	uint32_t rendered = 0;
	uint32_t mask_every_frame = 1u;
	memset(&small, 0, sizeof(small));

	for(i = 0; i < 5u; i++)
	{
		rendered += (ABYSSAL_FRAME_RENDERED == run_frame(t, 0, &stats)) ? 1u : 0u;
		mask_every_frame &= (0u != (stats.over_budget_mask & (1u << ABYSSAL_MEMORY_GPU))) ? 1u : 0u;
	}
	CHECK(5u == rendered, "frames presented over the 1-byte GPU budget");
	CHECK(1u == mask_every_frame, "over_budget_mask has the GPU bit on every frame");
	CHECK(memory_stats(engine, &ms), "memory stats after the frames");
	CHECK(1u == ms.category[ABYSSAL_MEMORY_GPU].budget, "GPU budget of 1 byte from the config");
	CHECK(0u != (ms.over_budget_mask & (1u << ABYSSAL_MEMORY_GPU)), "stats: GPU bit set");
	CHECK(1u == ms.category[ABYSSAL_MEMORY_GPU].overrun_episodes, "one overrun episode (not one per frame)");
	CHECK(ABYSSAL_MEMORY_INFRA_SWAPCHAIN == ms.last_overrun_infra, "episode started by the swapchain estimate");
	CHECK(0u < ms.category[ABYSSAL_MEMORY_GPU].infra_current, "swapchain estimate held as GPU infrastructure");

	for(i = 0; i < 5u; i++)
		(void)run_frame(t, 0, &stats);
	CHECK(memory_stats(engine, &ms) && 1u == ms.category[ABYSSAL_MEMORY_GPU].overrun_episodes, "still one episode after 5 more frames");

	d = buffer_desc(256, ABYSSAL_BUFFER_USAGE_VERTEX, ABYSSAL_UPDATE_STATIC, NULL, "tight");
	status = abyssal_engine_create_buffer(engine, &d, &small);
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == status && 0u == small.id, "app buffer refused: MEMORY_BUDGET_EXCEEDED_EXCEPTION, handle {0}");
	CHECK(last_failure(engine, &fail), "failure detail readable");
	CHECK(ABYSSAL_MEMORY_FAILURE_BUDGET == fail.reason && ABYSSAL_MEMORY_GPU == fail.category, "detail: reason BUDGET, category GPU");
	CHECK(1u == fail.infra_over_budget && 1u == fail.budget, "detail: infra_over_budget == 1, budget 1");
	CHECK(memory_stats(engine, &ms) && 1u == ms.category[ABYSSAL_MEMORY_GPU].refusals, "refusal counted once");
	CHECK(1u == ms.category[ABYSSAL_MEMORY_GPU].overrun_episodes, "refusal does not start another episode");
}

/** Platform window (hidden) for one engine; restarted for engine B (SURFACE_CREATED is queued at init). */
static abyssal_engine_status platform_open(gpu_test* t, const abyssal_platform_glfw_config* pcfg)
{
	abyssal_engine_status status = RETURN_SUCCESS;
	memset(t, 0, sizeof(*t));
	status = abyssal_platform_glfw_init(pcfg, &(t->platform));
	if(RETURN_SUCCESS == status)
		glfwHideWindow(abyssal_platform_glfw_window_of(t->platform));
	return status;
}

static abyssal_engine_status engine_open(gpu_test* t, const abyssal_engine_memory_config* memory, test_allocator_user* alloc, int validation)
{
	abyssal_engine_host host;
	abyssal_engine_config config;
	abyssal_platform_glfw_fill_host(t->platform, &host);
	host.log = test_log;
	abyssal_engine_config_init(&config);
	memset(&(config.settings), 0, sizeof(config.settings));
	config.settings.debug = validation;
	(void)gpu_test_select(&(config.settings));
	config.memory = *memory;
	memset(alloc, 0, sizeof(*alloc));
	config.allocator.user = alloc;
	config.allocator.allocate = test_allocate;
	config.allocator.release = test_release;
	return abyssal_engine_create(&host, &config, &(t->engine));
}

int main(int argc, char** argv)
{
	int failures_count = 0;
	int* failures = &failures_count;
	const char* log_path = "042_test_gpu_memory_budget.log";
	int i = 0;
	for(i = 1; i < argc; i++)
	{
		if(0 == strcmp("--log", argv[i]) && i + 1 < argc)
			log_path = argv[++i];
		else
		{
			fprintf(stderr, "usage: %s [--log <file>]\n", argv[0]);
			return 1;
		}
	}
	fprintf(stderr, "Abyssal Engine GPU memory budget tests\n");

	const int validation = validation_layer_installed();
	if(0 == vulkan_gpu_count())
	{
		fprintf(stderr, "SKIP: no Vulkan driver or GPU\n");
		return TEST_SKIPPED;
	}
	abyssal_engine_shader_desc shaders[2];
	if(RETURN_SUCCESS != abyssal_platform_glfw_load_shaders(k_files, 2, shaders))
	{
		fprintf(stderr, "SKIP: demo shaders not built (res/shaders/quad.vert.spv, base.frag.spv)\n");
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
	pcfg.title = "042 GPU memory budget";
	pcfg.fullscreen = 0;
	pcfg.width = 320;
	pcfg.height = 240;

	gpu_test t;
	if(RETURN_SUCCESS != platform_open(&t, &pcfg))
	{
		fprintf(stderr, "SKIP: no window system (abyssal_platform_glfw_init failed)\n");
		abyssal_platform_glfw_free_shaders(shaders, 2);
		return TEST_SKIPPED;
	}

	/* Engine A: CONTROLLED, no ceiling in the config */
	abyssal_engine_memory_config memory_a;
	memset(&memory_a, 0, sizeof(memory_a));
	memory_a.policy = ABYSSAL_MEMORY_POLICY_CONTROLLED;
	test_allocator_user alloc_a;
	abyssal_engine_status status = engine_open(&t, &memory_a, &alloc_a, validation);
	CHECK(RETURN_SUCCESS == status, "engine A created (CONTROLLED, no ceiling)");
	if(RETURN_SUCCESS == status)
	{
		CHECK(RETURN_SUCCESS == create_pipeline(&t, shaders), "quad pipeline created before the device");
		scenario_budget(&t, failures);
		abyssal_engine_destroy(t.engine);
		CHECK(0u == alloc_a.live_blocks && 0u == alloc_a.live_bytes, "every engine host allocation released at destroy (A)");
	}
	abyssal_platform_glfw_shutdown(t.platform);

	/* Engine B: CONTROLLED, GPU budget of 1 byte from the config */
	abyssal_engine_memory_config memory_b;
	memset(&memory_b, 0, sizeof(memory_b));
	memory_b.policy = ABYSSAL_MEMORY_POLICY_CONTROLLED;
	memory_b.budget[ABYSSAL_MEMORY_GPU] = 1;
	test_allocator_user alloc_b;
	if(RETURN_SUCCESS == platform_open(&t, &pcfg))
	{
		status = engine_open(&t, &memory_b, &alloc_b, validation);
		CHECK(RETURN_SUCCESS == status, "engine B created (GPU budget 1 byte)");
		if(RETURN_SUCCESS == status)
		{
			scenario_tight(&t, failures);
			abyssal_engine_destroy(t.engine);
			CHECK(0u == alloc_b.live_blocks && 0u == alloc_b.live_bytes, "every engine host allocation released at destroy (B)");
		}
		abyssal_platform_glfw_shutdown(t.platform);
	}
	else
		CHECK(0, "platform restarted for engine B");
	abyssal_platform_glfw_free_shaders(shaders, 2);
	fflush(stdout);

	CHECK(0 == count_lines(log_path, "out of balance", 1), "no 'out of balance' WARNING at destroy");
	CHECK(0 == count_lines(log_path, "still alive at destroy", 1), "no leaked object listed at destroy");
	const int messages = count_lines(log_path, "validation layer:", 1);
	if(validation)
		CHECK(0 == messages, "0 validation message in the whole run");
	else
		fprintf(stderr, "  note: VK_LAYER_KHRONOS_validation not installed, validation not checked\n");

	if(0 != failures_count)
	{
		fprintf(stderr, "%d failure(s), engine output in %s\n", failures_count, log_path);
		return 1;
	}
	fprintf(stderr, "All GPU memory budget tests passed\n");
	return 0;
}
