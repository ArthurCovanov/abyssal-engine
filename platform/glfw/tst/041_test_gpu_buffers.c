/**
 * @file    041_test_gpu_buffers.c
 * @brief   GPU test of the buffers and the engine GPU allocator (DESIGN-0003
 *          S4) on a real (hidden) window, a real Vulkan device and, when
 *          installed, the validation layer.
 *
 * @details Application-driven frames with the demo shaders quad.vert +
 *          base.frag: a pipeline with vertex attributes (binding 0 per vertex:
 *          position vec2 + colour vec3, binding 1 per instance: offset vec2)
 *          draws an indexed, instanced quad for real. Scenarios:
 *            - buffers created BEFORE the device exists (CPU copies, GPU part
 *              created with the first surface, STATIC data uploaded at the
 *              head of the first frame);
 *            - one DYNAMIC instance buffer rewritten every frame (frame copies)
 *              and one STATIC buffer re-uploaded every frame;
 *            - steady state: after warm-up the driver allocation counter
 *              (vkAllocateMemory calls) and the live device allocations stay
 *              flat over 200 frames (sub-allocation from kept blocks);
 *            - VK_ERROR_OUT_OF_DEVICE_MEMORY injected through the backend
 *              seam (renderer_test_fail_gpu_allocations, white box) on a
 *              creation that needs new device memory: GPU_OUT_OF_MEMORY_EXCEPTION,
 *              nothing kept (device allocations, GPU accounting, slots);
 *            - a vertex buffer destroyed right after the submit of the frame
 *              that draws it: its VkBuffer stays alive until the serial
 *              completes, then released, without any device wait;
 *            - engine destroyed with a live named buffer: listed as a leak in
 *              the log, host allocator balance 0.
 *          Validation: settings.debug = 1 when VK_LAYER_KHRONOS_validation is
 *          installed; every message fails the test (the layer also checks the
 *          vertex input against the shader interface and the buffer usages).
 *          `--negative-control` sets the test-only switch retire_immediately:
 *          a vertex buffer destroyed right after the submit is then released
 *          in flight and the layer must report it.
 *
 *          Exit codes: 0 pass, 1 failure, 77 skipped (no window system, no
 *          Vulkan GPU, demo shaders not built, or no validation layer for the
 *          negative control). Run from a directory holding res/shaders/.
 *          Usage: 041_test_gpu_buffers [--negative-control] [--log <file>]
 *
 * @par Français
 *          Test GPU des buffers et de l'allocateur GPU : quad indexé instancié
 *          avec attributs, buffers créés avant le device, DYNAMIC par frame,
 *          compteur d'allocations stable, OOM injecté, destruction en vol,
 *          fuite listée ; contrôle négatif de validation.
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
	abyssal_engine_graphics_pipeline pipeline;
	abyssal_engine_buffer vertices;   /**< STATIC, vertex. */
	abyssal_engine_buffer indices;    /**< STATIC, index. */
	abyssal_engine_buffer instances;  /**< DYNAMIC, vertex (per instance). */
	abyssal_engine_buffer colours;    /**< STATIC, vertex: re-uploaded every frame (staging steady state). */
	uint64_t frames;
	uint64_t frame_errors;
	abyssal_engine_status first_error;
	abyssal_engine_status update_error;
} gpu_test;

/**
 * One frame: rewrite the DYNAMIC instance offsets (and, when restage, part of
 * the STATIC vertices), then draw `vertices` (or `draw_vertices`) indexed,
 * 2 instances. Returns stats.skip_reason.
 */
static uint32_t frame(gpu_test* t, abyssal_engine_buffer draw_vertices, int restage, abyssal_engine_frame_stats* stats)
{
	abyssal_engine_event events[64];
	uint32_t count = 0;
	abyssal_engine_acquired_frame* acquired = NULL;
	abyssal_engine_frame_skip skip = ABYSSAL_FRAME_SKIP_ERROR;
	abyssal_engine_cmd* cmd = NULL;
	abyssal_platform_glfw_poll_events(t->platform, events, 64, &count);
	(void)abyssal_engine_frame_begin(t->engine, abyssal_platform_glfw_now_ns(), events, count, NULL, 0);
	const float wave = (float)(t->frames % 100u) * 0.004f;
	const float offsets[4] = { -0.4f + wave, 0.0f, 0.4f - wave, 0.0f };
	abyssal_engine_status status = abyssal_engine_update_buffer(t->engine, t->instances, 0, offsets, sizeof(offsets));
	if(RETURN_SUCCESS == status && restage)
	{
		// Colour of vertex 0 rewritten through a staging copy (STATIC update)
		const float red[3] = { 1.0f, wave, wave };
		status = abyssal_engine_update_buffer(t->engine, t->colours, 2u * sizeof(float), red, sizeof(red));
	}
	if(RETURN_SUCCESS != status && RETURN_SUCCESS == t->update_error)
		t->update_error = status;
	(void)abyssal_engine_frame_acquire(t->engine, &acquired, &skip);
	if(ABYSSAL_FRAME_RENDERED == skip && RETURN_SUCCESS == abyssal_engine_pass_begin(acquired, NULL, &cmd))
	{
		uint32_t width = 0, height = 0;
		abyssal_engine_frame_extent(acquired, &width, &height);
		const float push[2] = { (float)t->frames * 0.05f, (0u < height) ? (float)width / (float)height : 1.0f };
		const abyssal_engine_buffer bound[2] = { draw_vertices, t->instances };
		const uint64_t zero[2] = { 0, 0 };
		abyssal_engine_cmd_bind_pipeline(cmd, t->pipeline);
		abyssal_engine_cmd_push_constants(cmd, ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0, sizeof(push), push);
		abyssal_engine_cmd_bind_vertex_buffers(cmd, 0, 2, bound, zero);
		abyssal_engine_cmd_bind_index_buffer(cmd, t->indices, 0, ABYSSAL_INDEX_TYPE_UINT16);
		abyssal_engine_cmd_draw_indexed(cmd, 6, 2, 0, 0, 0);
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

static const struct renderer_buffer* gpu_buffer(const abyssal_engine* engine, abyssal_engine_buffer handle)
{
	return (const struct renderer_buffer*)buffer_store_backend(&engine->buffers, (uint32_t)(handle.id & 0xFFFFFFFFu));
}

static uint32_t live_buffers(const abyssal_engine* engine)
{
	const resource_pool* pool = &(engine->buffers.pool);
	uint32_t live = 0;
	for(uint32_t i = 0; i < resource_pool_slot_count(pool); i++)
		live += (uint32_t)(0 != resource_pool_is_live(pool, i));
	return live;
}

/** "DL|HV|HC|HCa" text of GPU_MEMORY_* flags (buffer of at least 16 bytes). */
static const char* memory_flags_text(uint32_t flags, char* text)
{
	text[0] = '\0';
	if(0u != (flags & GPU_MEMORY_DEVICE_LOCAL))
		strcat(text, "DL ");
	if(0u != (flags & GPU_MEMORY_HOST_VISIBLE))
		strcat(text, "HV ");
	if(0u != (flags & GPU_MEMORY_HOST_COHERENT))
		strcat(text, "HC ");
	if(0u != (flags & GPU_MEMORY_HOST_CACHED))
		strcat(text, "HCa ");
	if('\0' == text[0])
		strcat(text, "- ");
	return text;
}

/**
 * Memory report of the device (heaps, types, block targets) and the memory type the allocator picks for
 * STATIC (GPU_ONLY), DYNAMIC, STAGING (UPLOAD) and TRANSIENT (DYNAMIC intent, STAGING category) buffers,
 * from the real requirements of the STATIC vertex buffer; checks the choices against the rules of
 * rendering/gpu_memory/gpu_alloc.h and the types really used by the STATIC and DYNAMIC buffers.
 */
static void report_memory(const abyssal_engine* engine, const gpu_test* t, int* failures)
{
	const gpu_allocator* allocator = &(engine->renderer->vk.gpuMemory.allocator);
	const gpu_memory_properties* p = &(allocator->properties);
	char text[32];
	uint32_t i = 0;
	fprintf(stderr, "  memory: %s, unified %u, maxMemoryAllocationCount %u, maxMemoryAllocationSize %" PRIu64 " MiB, bufferImageGranularity %" PRIu64 "\n",
	        p->integrated ? "integrated" : "discrete", (unsigned int)allocator->unified, p->max_allocation_count, p->max_allocation_size >> 20,
	        p->buffer_image_granularity);
	for(i = 0; i < p->heap_count; i++)
		fprintf(stderr, "  memory heap %u: %" PRIu64 " MiB%s, block target %" PRIu64 " MiB\n", i, p->heap_size[i] >> 20,
		        (0u != (p->heap_flags[i] & GPU_HEAP_DEVICE_LOCAL)) ? " DEVICE_LOCAL" : "", gpu_alloc_block_target(allocator, i) >> 20);
	for(i = 0; i < p->type_count; i++)
		fprintf(stderr, "  memory type %u: heap %u, %s\n", i, p->type_heap[i], memory_flags_text(p->type_flags[i], text));

	static const struct { const char* name; gpu_memory_intent intent; gpu_memory_category category; } k_uses[4] = {
		{ "STATIC", GPU_INTENT_GPU_ONLY, GPU_CATEGORY_GPU },
		{ "DYNAMIC", GPU_INTENT_DYNAMIC, GPU_CATEGORY_GPU },
		{ "STAGING", GPU_INTENT_UPLOAD, GPU_CATEGORY_STAGING },
		{ "TRANSIENT", GPU_INTENT_DYNAMIC, GPU_CATEGORY_STAGING }
	};
	uint32_t chosen[4] = { UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX };
	for(i = 0; i < 4u; i++)
	{
		gpu_memory_request request;
		memset(&request, 0, sizeof(request));
		request.size = 65536;
		request.alignment = 256;
		request.type_bits = gpu_buffer(engine, t->vertices)->requirements.memoryTypeBits;
		request.intent = k_uses[i].intent;
		request.category = k_uses[i].category;
		request.kind = GPU_KIND_LINEAR;
		const int found = gpu_alloc_choose_type(allocator, &request, 0u, &chosen[i]);
		fprintf(stderr, "  memory choice %-9s -> type %d (heap %d, %s)\n", k_uses[i].name, found ? (int)chosen[i] : -1,
		        found ? (int)p->type_heap[chosen[i]] : -1, found ? memory_flags_text(p->type_flags[chosen[i]], text) : "none");
		CHECK(found, "a memory type is chosen for every buffer use");
	}
	const uint32_t hv_hc = GPU_MEMORY_HOST_VISIBLE | GPU_MEMORY_HOST_COHERENT;
	const uint32_t static_type = gpu_buffer(engine, t->vertices)->allocation.type_index;
	const uint32_t dynamic_type = gpu_buffer(engine, t->instances)->allocation.type_index;
	fprintf(stderr, "  memory used: STATIC vertex buffer type %u, DYNAMIC instance buffer type %u\n", static_type, dynamic_type);
	CHECK(static_type == chosen[0] && dynamic_type == chosen[1], "the real STATIC and DYNAMIC buffers use the chosen types");
	CHECK(0u != (p->type_flags[static_type] & GPU_MEMORY_DEVICE_LOCAL), "STATIC: DEVICE_LOCAL");
	if(!p->integrated)
	{
		// The STATIC rule depends on integrated, not on unified (a ReBAR discrete GPU keeps its VRAM out of the BAR)
		CHECK(0u == (p->type_flags[static_type] & GPU_MEMORY_HOST_VISIBLE), "discrete: STATIC not host visible (BAR window kept)");
		CHECK(NULL == renderer_buffer_mapped(gpu_buffer(engine, t->vertices), 0u), "discrete: STATIC not mapped, its initial data went through staging");
	}
	CHECK(hv_hc == (p->type_flags[dynamic_type] & hv_hc), "DYNAMIC: HOST_VISIBLE | HOST_COHERENT");
	CHECK(UINT32_MAX != chosen[2] && hv_hc == (p->type_flags[chosen[2]] & hv_hc) && 0u == (p->type_flags[chosen[2]] & GPU_MEMORY_HOST_CACHED),
	      "STAGING: HOST_VISIBLE | HOST_COHERENT, not HOST_CACHED");
	CHECK(UINT32_MAX != chosen[3] && hv_hc == (p->type_flags[chosen[3]] & hv_hc), "TRANSIENT: HOST_VISIBLE | HOST_COHERENT");
}

/* ------------------------------------------------------------------ */
/* Scenarios                                                            */
/* ------------------------------------------------------------------ */

static void scenario_buffers(gpu_test* t, int* failures_out)
{
	int* failures = failures_out;
	abyssal_engine_frame_stats stats;
	uint32_t i = 0;
	abyssal_engine* engine = t->engine;
	renderer* r = engine->renderer;
	const memory_category_account* gpu_account = &(engine->memory.accounting.category[MEMORY_CATEGORY_GPU]);
	const memory_category_account* staging_account = &(engine->memory.accounting.category[MEMORY_CATEGORY_STAGING]);

	/* 0. First surface: the buffers created before the device get their GPU part, then frames render */
	for(i = 0; i < 3u; i++)
		(void)frame(t, t->vertices, 0, &stats);
	if(!r->deviceReady || !r->swapchainReady)
	{
		CHECK(0, "device and swapchain created by the first surface");
		return;
	}
	VkPhysicalDeviceProperties properties;
	vkGetPhysicalDeviceProperties(r->vk.physicalDevices[r->vk.pickedPhysicalDevice], &properties);
	renderer_gpu_memory_counters counters;
	renderer_get_gpu_memory_counters(r, &counters);
	fprintf(stderr, "  GPU: %s (%s memory, maxMemoryAllocationCount %u)\n", properties.deviceName,
	        counters.unified ? "unified" : "discrete", counters.allocation_limit);
	report_memory(engine, t, failures);
	CHECK(ABYSSAL_FRAME_RENDERED == stats.skip_reason && 1u == stats.rendered && RETURN_SUCCESS == stats.command_error,
	      "indexed instanced quad with vertex attributes drawn (no command error)");
	CHECK(RETURN_SUCCESS == abyssal_engine_buffer_status(engine, t->vertices) && RETURN_SUCCESS == abyssal_engine_buffer_status(engine, t->indices)
	      && RETURN_SUCCESS == abyssal_engine_buffer_status(engine, t->instances), "buffers created before the device are READY");
	CHECK(0u == engine->buffers.pending_device && 0u == engine->buffers.upload_count, "no pending device buffer, no pending upload");
	CHECK(VK_NULL_HANDLE != gpu_buffer(engine, t->vertices)->buffer && 0u != gpu_buffer(engine, t->vertices)->allocation.memory,
	      "STATIC vertex buffer: VkBuffer bound to engine-allocated memory");
	CHECK(0u < gpu_account->current && 0u < counters.device_allocations && counters.device_allocations < counters.allocation_limit,
	      "GPU category counted, device allocations below maxMemoryAllocationCount");
	const float* mapped = (const float*)renderer_buffer_mapped(gpu_buffer(engine, t->instances), renderer_frame_slot(r));
	CHECK(NULL != mapped, "DYNAMIC buffer host visible");

	/* 1. Warm-up then steady state: DYNAMIC rewritten and a STATIC range re-staged every frame */
	for(i = 0; i < 10u; i++)
		(void)frame(t, t->vertices, 1, &stats);
	renderer_get_gpu_memory_counters(r, &counters);
	const uint64_t driver_before = counters.driver_allocations;
	const uint32_t device_before = counters.device_allocations;
	const uint64_t idle_before = renderer_idle_count(r);
	uint32_t rendered = 0;
	for(i = 0; i < 200u; i++)
	{
		(void)frame(t, t->vertices, 1, &stats);
		rendered += stats.rendered;
	}
	renderer_get_gpu_memory_counters(r, &counters);
	fprintf(stderr, "  steady state: driver allocations %" PRIu64 " -> %" PRIu64 ", device allocations %u -> %u, rendered %u/200\n",
	        driver_before, counters.driver_allocations, device_before, counters.device_allocations, rendered);
	CHECK(200u == rendered, "200 frames rendered");
	CHECK(driver_before == counters.driver_allocations && device_before == counters.device_allocations,
	      "GPU allocation counter flat in steady state (staging sub-allocated from a kept block)");
	CHECK(idle_before == renderer_idle_count(r), "no device wait in steady state");
	CHECK(RETURN_SUCCESS == t->update_error, "every update accepted");
	CHECK(0u < staging_account->current, "STAGING category holds the in-flight staging copies");

	/* 2. VK_ERROR_OUT_OF_DEVICE_MEMORY injected through the seam on a creation needing new memory */
	const uint64_t gpu_before = gpu_account->current;
	const uint32_t buffers_before = live_buffers(engine);
	const uint64_t failures_before = gpu_account->failures;
	renderer_get_gpu_memory_counters(r, &counters);
	const uint32_t device_allocations = counters.device_allocations;
	renderer_test_fail_gpu_allocations(r, 64u); // every attempt (the allocator retries smaller blocks)
	abyssal_engine_buffer big = { 77 };
	abyssal_engine_buffer_desc d = buffer_desc(48ull << 20, ABYSSAL_BUFFER_USAGE_VERTEX, ABYSSAL_UPDATE_STATIC, NULL, "oom");
	const abyssal_engine_status oom = abyssal_engine_create_buffer(engine, &d, &big);
	renderer_test_fail_gpu_allocations(r, 0u);
	renderer_get_gpu_memory_counters(r, &counters);
	CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == oom && 0u == big.id, "injected device OOM: GPU_OUT_OF_MEMORY_EXCEPTION, no handle");
	CHECK(gpu_before == gpu_account->current && 0u == gpu_account->pending && failures_before + 1u == gpu_account->failures,
	      "GPU accounting unchanged, failure counted");
	CHECK(device_allocations == counters.device_allocations && buffers_before == live_buffers(engine), "no device memory, no slot kept");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(engine, &d, &big), "same creation succeeds without injection");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(engine, big), "and is destroyed");

	/* 3. Destroy a vertex buffer right after the submit of the frame that draws it */
	abyssal_engine_buffer spare = { 0 };
	d = buffer_desc(sizeof(k_vertices), ABYSSAL_BUFFER_USAGE_VERTEX, ABYSSAL_UPDATE_STATIC, k_vertices, "spare");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(engine, &d, &spare), "spare vertex buffer");
	(void)frame(t, spare, 0, &stats);
	(void)frame(t, spare, 0, &stats);
	CHECK(1u == stats.rendered, "frame drawing the spare buffer submitted");
	const uint64_t idle = renderer_idle_count(r);
	const VkBuffer vk_buffer = gpu_buffer(engine, spare)->buffer;
	const uint32_t retired = engine->retire.count;
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_buffer(engine, spare), "destroy while in flight");
	CHECK(retired + 1u == engine->retire.count && VK_NULL_HANDLE != vk_buffer && vk_buffer == gpu_buffer(engine, spare)->buffer,
	      "queued: its VkBuffer is still alive");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_buffer_status(engine, spare), "handle stale at once");
	for(i = 0; i < 4u; i++)
		(void)frame(t, t->vertices, 0, &stats);
	CHECK(VK_NULL_HANDLE == gpu_buffer(engine, spare)->buffer, "released once its serial completed");
	CHECK(idle == renderer_idle_count(r), "no vkDeviceWaitIdle from destroy to release");

	/* 4. Leak at teardown: a named buffer left alive */
	abyssal_engine_buffer leak = { 0 };
	d = buffer_desc(256, ABYSSAL_BUFFER_USAGE_INDEX, ABYSSAL_UPDATE_DYNAMIC, NULL, "gpu-test-leak");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_buffer(engine, &d, &leak), "buffer left alive for the leak report");
	(void)frame(t, t->vertices, 0, &stats);
	CHECK(0u == t->frame_errors, "no frame error in the scenario");
	if(0u != t->frame_errors)
		fprintf(stderr, "  first frame error: %s\n", abyssal_engine_status_string(t->first_error));
}

static void scenario_negative(gpu_test* t)
{
	abyssal_engine_frame_stats stats;
	uint32_t i = 0;
	abyssal_engine_buffer spare = { 0 };
	abyssal_engine_buffer_desc d = buffer_desc(sizeof(k_vertices), ABYSSAL_BUFFER_USAGE_VERTEX, ABYSSAL_UPDATE_STATIC, k_vertices, "spare");
	for(i = 0; i < 3u; i++)
		(void)frame(t, t->vertices, 0, &stats);
	(void)abyssal_engine_create_buffer(t->engine, &d, &spare);
	(void)frame(t, spare, 0, &stats);
	t->engine->retire_immediately = 1;  // TEST ONLY: unsafe immediate release
	(void)frame(t, spare, 0, &stats);
	(void)abyssal_engine_destroy_buffer(t->engine, spare);
	(void)frame(t, t->vertices, 0, &stats);
	(void)frame(t, t->vertices, 0, &stats);
}

int main(int argc, char** argv)
{
	int failures_count = 0;
	int* failures = &failures_count;
	const char* log_path = "041_test_gpu_buffers.log";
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
	fprintf(stderr, "Abyssal Engine GPU buffer tests%s\n", negative ? " (negative control)" : "");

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
	pcfg.title = "041 GPU buffers";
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

	abyssal_engine_vertex_binding_desc bindings[2];
	abyssal_engine_vertex_attribute_desc attributes[3];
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
	abyssal_engine_graphics_pipeline_desc desc;
	memset(&desc, 0, sizeof(desc));
	desc.shaders = shaders;
	desc.shader_count = 2;
	desc.layout.push_constant_ranges = &k_push;
	desc.layout.push_constant_range_count = 1;
	desc.vertex_input.bindings = bindings;
	desc.vertex_input.binding_count = 2;
	desc.vertex_input.attributes = attributes;
	desc.vertex_input.attribute_count = 3;

	abyssal_engine_config config;
	abyssal_engine_config_init(&config);
	memset(&(config.settings), 0, sizeof(config.settings));
	config.settings.debug = validation;
	(void)gpu_test_select(&(config.settings));
	test_allocator_user alloc;
	memset(&alloc, 0, sizeof(alloc));
	config.allocator.user = &alloc;
	config.allocator.allocate = test_allocate;
	config.allocator.release = test_release;

	abyssal_engine_status status = abyssal_engine_create(&host, &config, &(t.engine));
	CHECK(RETURN_SUCCESS == status, "engine created");
	if(RETURN_SUCCESS == status)
	{
		/* Created before the first frame: no device yet (SURFACE_CREATED is still queued) */
		const float offsets[4] = { -0.4f, 0.0f, 0.4f, 0.0f };
		abyssal_engine_buffer_desc b = buffer_desc(sizeof(k_vertices), ABYSSAL_BUFFER_USAGE_VERTEX, ABYSSAL_UPDATE_STATIC, k_vertices, "quad");
		int created = (RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(t.engine, &desc, &(t.pipeline)));
		created &= (RETURN_SUCCESS == abyssal_engine_create_buffer(t.engine, &b, &(t.vertices)));
		created &= (RETURN_SUCCESS == abyssal_engine_create_buffer(t.engine, &b, &(t.colours)));
		b = buffer_desc(sizeof(k_indices), ABYSSAL_BUFFER_USAGE_INDEX, ABYSSAL_UPDATE_STATIC, k_indices, "quad-indices");
		created &= (RETURN_SUCCESS == abyssal_engine_create_buffer(t.engine, &b, &(t.indices)));
		b = buffer_desc(sizeof(offsets), ABYSSAL_BUFFER_USAGE_VERTEX, ABYSSAL_UPDATE_DYNAMIC, offsets, "instances");
		created &= (RETURN_SUCCESS == abyssal_engine_create_buffer(t.engine, &b, &(t.instances)));
		CHECK(created, "pipeline and buffers created before the device");
		if(!negative)
			CHECK(4u == t.engine->buffers.pending_device, "four buffers waiting for the device");
		if(negative)
			scenario_negative(&t);
		else
			scenario_buffers(&t, failures);
		abyssal_engine_destroy(t.engine);
		CHECK(0u == alloc.live_blocks && 0u == alloc.live_bytes, "every engine host allocation released at destroy");
	}
	abyssal_platform_glfw_shutdown(t.platform);
	abyssal_platform_glfw_free_shaders(shaders, 2);
	fflush(stdout);

	if(!negative)
	{
		CHECK(1 == count_lines(log_path, "(gpu-test-leak) still alive at destroy", 0), "leaked buffer listed by name at destroy");
		CHECK(0 == count_lines(log_path, "GPU allocation(s) still alive at device destruction", 1), "GPU allocator empty at device destruction");
	}
	const int messages = count_lines(log_path, "validation layer:", 1);
	if(negative)
		CHECK(messages > 0, "negative control: releasing a vertex buffer in flight is reported by the validation layer");
	else if(validation)
		CHECK(0 == messages, "no validation message (vertex input, uploads, dynamic copies, OOM, destroy in flight, teardown)");
	else
		fprintf(stderr, "  note: VK_LAYER_KHRONOS_validation not installed, validation not checked\n");

	if(0 != failures_count)
	{
		fprintf(stderr, "%d failure(s), engine output in %s\n", failures_count, log_path);
		return 1;
	}
	fprintf(stderr, "All GPU buffer tests passed%s\n", negative ? " (negative control)" : "");
	return 0;
}
