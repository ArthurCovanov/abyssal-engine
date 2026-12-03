/**
 * @file    058_test_gpu_frame_overlap.c
 * @brief   GPU test: two frames really overlap on the GPU when the GPU is
 *          slower than the CPU (frames in flight = 2), on a real (hidden)
 *          window, a real Vulkan device and, when installed, the validation
 *          layer with synchronization validation.
 *
 * @details The swapchain has more images than frame slots (3 images, 2 slots
 *          on the usual drivers). Before reusing an acquired image the
 *          renderer waits for the submit that rendered to it LAST, not for
 *          the fence handle of the slot that did (that fence is re-submitted
 *          meanwhile: with 3 images and 2 slots it is the previous frame's,
 *          so frame N + 1 waited for frame N and frames never overlapped).
 *          The test:
 *            - calibrates a GPU-bound load: N full-window instanced quads per
 *              frame, N doubled until a frame takes > 25 ms of wall time (or
 *              the cap is reached: the GPU is then too fast, the overlap
 *              check is skipped with a note);
 *            - runs MEASURED_FRAMES frames at that load and reads the white
 *              box counters of the renderer (rendering/vulkan/vulkan_renderer.h):
 *              overlappedSubmits = frame submits issued while the submit of
 *              the other slot was still running, imageWaitsBlocked = image
 *              waits that blocked the CPU;
 *            - asserts that at least half of the submits overlapped the
 *              previous frame, that no image wait blocked (the image was last
 *              used by a frame older than the slot already waited), no device
 *              wait, every frame rendered;
 *            - 0 validation message (settings.debug = ABYSSAL_ENGINE_DEBUG_SYNC
 *              when the layer has VK_EXT_validation_features, else 1).
 *          The device used is printed by the engine (`Using GPU:` in the log);
 *          gpu_test_select.h chooses it (ABYSSAL_TEST_GPU_ID).
 *          Exit codes: 0 pass, 1 failure, 77 skipped (no window system, no
 *          Vulkan GPU, demo shaders not built). Run from a directory holding
 *          res/shaders/. Usage: 058_test_gpu_frame_overlap [--log <file>]
 *
 * @par Français
 *          Test GPU : deux frames se recouvrent vraiment quand le GPU est plus
 *          lent que le CPU (charge calibrée, compteurs du renderer, aucune
 *          attente d'image bloquante, aucun message de validation).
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
#include "gpu_test_select.h"

/** Exit code of a skipped test (CTest SKIP_RETURN_CODE). */
#define TEST_SKIPPED 77

/** Frames measured at the calibrated load. */
#define MEASURED_FRAMES 40u
/** Wall time per frame that makes the run GPU bound (ns). */
#define GPU_BOUND_NS 25000000ull
/** Instance cap of the calibration (one full-window quad each). */
#define MAX_INSTANCES 32768u

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } \
                              else { fprintf(stderr, "  ok   %s\n", msg); } } while(0)

static const abyssal_platform_glfw_shader_file k_files[2] = {
	{ ABYSSAL_SHADER_STAGE_VERTEX, "res/shaders/quad.vert.spv", "main" },
	{ ABYSSAL_SHADER_STAGE_FRAGMENT, "res/shaders/base.frag.spv", "main" }
};

static const abyssal_engine_push_constant_range k_push = { ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0, 8 };

/* Full-window quad: position vec2 + colour vec3 per vertex (20 bytes) */
static const float k_vertices[4 * 5] = {
	-1.0f, -1.0f, 0.2f, 0.0f, 0.0f,
	 1.0f, -1.0f, 0.0f, 0.2f, 0.0f,
	 1.0f,  1.0f, 0.0f, 0.0f, 0.2f,
	-1.0f,  1.0f, 0.2f, 0.2f, 0.0f
};
static const uint16_t k_indices[6] = { 0, 1, 2, 2, 3, 0 };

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

/** Lines of the captured stdout containing needle (the first 5 echoed when echo). */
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
			if(echo && count <= 5)
				fprintf(stderr, "    %s", line);
		}
	}
	fclose(file);
	return count;
}

typedef struct gpu_test
{
	abyssal_platform_glfw* platform;
	abyssal_engine* engine;
	abyssal_engine_graphics_pipeline pipeline;
	abyssal_engine_buffer vertices;   /**< STATIC, vertex. */
	abyssal_engine_buffer indices;    /**< STATIC, index. */
	abyssal_engine_buffer instances;  /**< STATIC, vertex (per instance offsets, all 0). */
	uint32_t instance_count;          /**< Full-window quads drawn per frame. */
	uint64_t frame_errors;
	abyssal_engine_status first_error;
} gpu_test;

/** One frame drawing instance_count full-window quads. @return 1 when rendered. */
static int frame(gpu_test* t)
{
	abyssal_engine_event events[64];
	uint32_t count = 0;
	abyssal_engine_acquired_frame* acquired = NULL;
	abyssal_engine_frame_skip skip = ABYSSAL_FRAME_SKIP_ERROR;
	abyssal_engine_cmd* cmd = NULL;
	abyssal_engine_frame_stats stats;
	abyssal_platform_glfw_poll_events(t->platform, events, 64, &count);
	(void)abyssal_engine_frame_begin(t->engine, abyssal_platform_glfw_now_ns(), events, count, NULL, 0);
	(void)abyssal_engine_frame_acquire(t->engine, &acquired, &skip);
	if(ABYSSAL_FRAME_RENDERED == skip && RETURN_SUCCESS == abyssal_engine_pass_begin(acquired, NULL, &cmd))
	{
		const float push[2] = { 0.0f, 1.0f };
		const abyssal_engine_buffer bound[2] = { t->vertices, t->instances };
		const uint64_t zero[2] = { 0, 0 };
		abyssal_engine_cmd_bind_pipeline(cmd, t->pipeline);
		abyssal_engine_cmd_push_constants(cmd, ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0, sizeof(push), push);
		abyssal_engine_cmd_bind_vertex_buffers(cmd, 0, 2, bound, zero);
		abyssal_engine_cmd_bind_index_buffer(cmd, t->indices, 0, ABYSSAL_INDEX_TYPE_UINT16);
		abyssal_engine_cmd_draw_indexed(cmd, 6, t->instance_count, 0, 0, 0);
		(void)abyssal_engine_pass_end(cmd);
	}
	const abyssal_engine_status status = abyssal_engine_frame_end(t->engine, &stats, sizeof(stats));
	if(RETURN_SUCCESS != status)
	{
		if(0u == t->frame_errors)
			t->first_error = status;
		t->frame_errors++;
	}
	return 1u == stats.rendered;
}

/** Average wall time of `frames` frames (ns). */
static uint64_t time_frames(gpu_test* t, uint32_t frames)
{
	const uint64_t start = abyssal_platform_glfw_now_ns();
	for(uint32_t i = 0; i < frames; i++)
		(void)frame(t);
	return (abyssal_platform_glfw_now_ns() - start) / frames;
}

static void scenario_overlap(gpu_test* t, int* failures)
{
	renderer* r = t->engine->renderer;
	VulkanDatas* vk = &(r->vk);

	for(uint32_t i = 0; i < 3u; i++)
		(void)frame(t);
	if(!r->deviceReady || !r->swapchainReady)
	{
		CHECK(0, "device and swapchain created by the first surface");
		return;
	}
	VkPhysicalDeviceProperties properties;
	vkGetPhysicalDeviceProperties(vk->physicalDevices[vk->pickedPhysicalDevice], &properties);
	fprintf(stderr, "  GPU: %s, %u swapchain images (min %u), present mode %d (0 immediate, 1 mailbox, 2 fifo), %u frame slots\n",
	        properties.deviceName, vk->swapChainImagesCount, vk->swapchainCreateInfo.minImageCount, (int)vk->swapchainCreateInfo.presentMode,
	        (uint32_t)ABYSSAL_MAX_FRAMES_IN_FLIGHT);

	/* Calibration: double the load until the run is GPU bound */
	uint64_t frame_ns = 0;
	t->instance_count = 16u;
	for(;;)
	{
		frame_ns = time_frames(t, 4u);
		fprintf(stderr, "  calibration: %u full-window quads -> %.1f ms per frame\n", t->instance_count, (double)frame_ns / 1e6);
		if(frame_ns >= GPU_BOUND_NS || t->instance_count >= MAX_INSTANCES)
			break;
		t->instance_count *= 2u;
	}
	if(frame_ns < GPU_BOUND_NS)
	{
		fprintf(stderr, "  note: GPU faster than %.0f ms per frame even at %u quads: overlap not measurable, check skipped\n",
		        (double)GPU_BOUND_NS / 1e6, t->instance_count);
		return;
	}

	/* Measurement */
	const uint64_t submits = vk->frameSubmits;
	const uint64_t overlapped = vk->overlappedSubmits;
	const uint64_t blocked = vk->imageWaitsBlocked;
	const uint64_t idle = renderer_idle_count(r);
	uint32_t rendered = 0;
	const uint64_t start = abyssal_platform_glfw_now_ns();
	for(uint32_t i = 0; i < MEASURED_FRAMES; i++)
		rendered += (uint32_t)frame(t);
	const uint64_t elapsed = abyssal_platform_glfw_now_ns() - start;
	const uint64_t measured_submits = vk->frameSubmits - submits;
	const uint64_t measured_overlap = vk->overlappedSubmits - overlapped;
	const uint64_t measured_blocked = vk->imageWaitsBlocked - blocked;
	fprintf(stderr, "measure: %u quads, %.1f ms per frame, submits %" PRIu64 ", overlapped %" PRIu64 " (%.0f%%), image waits blocked %" PRIu64 "\n",
	        t->instance_count, (double)elapsed / 1e6 / MEASURED_FRAMES, measured_submits, measured_overlap,
	        (0u < measured_submits) ? 100.0 * (double)measured_overlap / (double)measured_submits : 0.0, measured_blocked);
	CHECK(MEASURED_FRAMES == rendered && MEASURED_FRAMES == measured_submits, "every measured frame rendered and submitted");
	CHECK(idle == renderer_idle_count(r), "no device wait");
	CHECK(2u * measured_overlap >= measured_submits, "at least half of the submits overlap the previous frame (2 frames in flight)");
	if(vk->swapChainImagesCount > ABYSSAL_MAX_FRAMES_IN_FLIGHT)
		CHECK(0u == measured_blocked, "no blocking image wait (each image was last used before the slot already waited)");
	CHECK(0u == t->frame_errors, "no frame error");
	if(0u != t->frame_errors)
		fprintf(stderr, "  first frame error: %s\n", abyssal_engine_status_string(t->first_error));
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

int main(int argc, char** argv)
{
	int failures_count = 0;
	int* failures = &failures_count;
	const char* log_path = "058_test_gpu_frame_overlap.log";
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
	fprintf(stderr, "Abyssal Engine GPU frame overlap tests\n");

	const int validation = validation_layer_installed();
	const int features = validation && validation_features_available();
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
	float* offsets = (float*)calloc(2u * MAX_INSTANCES, sizeof(float));
	if(NULL == offsets || NULL == freopen(log_path, "w", stdout))
	{
		fprintf(stderr, "FAIL: no memory or cannot write %s\n", log_path);
		free(offsets);
		abyssal_platform_glfw_free_shaders(shaders, 2);
		return 1;
	}

	abyssal_platform_glfw_config pcfg;
	abyssal_platform_glfw_config_init(&pcfg);
	pcfg.title = "058 GPU frame overlap";
	pcfg.fullscreen = 0;
	pcfg.width = 640;
	pcfg.height = 480;
	gpu_test t;
	memset(&t, 0, sizeof(t));
	if(RETURN_SUCCESS != abyssal_platform_glfw_init(&pcfg, &(t.platform)))
	{
		fprintf(stderr, "SKIP: no window system (abyssal_platform_glfw_init failed)\n");
		free(offsets);
		abyssal_platform_glfw_free_shaders(shaders, 2);
		return TEST_SKIPPED;
	}
	glfwHideWindow(abyssal_platform_glfw_window_of(t.platform));
	abyssal_engine_host host;
	abyssal_platform_glfw_fill_host(t.platform, &host);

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
	attributes[1].location = 1;
	attributes[1].binding = 0;
	attributes[1].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X3;
	attributes[1].offset = 2u * sizeof(float);
	attributes[2].location = 2;
	attributes[2].binding = 1;
	attributes[2].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X2;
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
	config.settings.debug = features ? ABYSSAL_ENGINE_DEBUG_SYNC : validation;
	(void)gpu_test_select(&(config.settings));
	fprintf(stderr, "  validation: %s\n", features ? "layer + synchronization validation" : (validation ? "layer (no sync validation)" : "not installed"));

	abyssal_engine_status status = abyssal_engine_create(&host, &config, &(t.engine));
	CHECK(RETURN_SUCCESS == status, "engine created");
	if(RETURN_SUCCESS == status)
	{
		abyssal_engine_buffer_desc b = buffer_desc(sizeof(k_vertices), ABYSSAL_BUFFER_USAGE_VERTEX, k_vertices, "quad");
		int created = (RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(t.engine, &desc, &(t.pipeline)));
		created &= (RETURN_SUCCESS == abyssal_engine_create_buffer(t.engine, &b, &(t.vertices)));
		b = buffer_desc(sizeof(k_indices), ABYSSAL_BUFFER_USAGE_INDEX, k_indices, "quad-indices");
		created &= (RETURN_SUCCESS == abyssal_engine_create_buffer(t.engine, &b, &(t.indices)));
		b = buffer_desc(2u * MAX_INSTANCES * sizeof(float), ABYSSAL_BUFFER_USAGE_VERTEX, offsets, "instances");
		created &= (RETURN_SUCCESS == abyssal_engine_create_buffer(t.engine, &b, &(t.instances)));
		CHECK(created, "pipeline and buffers created");
		t.instance_count = 1u;
		if(created)
			scenario_overlap(&t, failures);
		(void)abyssal_engine_destroy_buffer(t.engine, t.instances);
		(void)abyssal_engine_destroy_buffer(t.engine, t.indices);
		(void)abyssal_engine_destroy_buffer(t.engine, t.vertices);
		(void)abyssal_engine_destroy_graphics_pipeline(t.engine, t.pipeline);
		abyssal_engine_destroy(t.engine);
	}
	abyssal_platform_glfw_shutdown(t.platform);
	abyssal_platform_glfw_free_shaders(shaders, 2);
	free(offsets);
	fflush(stdout);

	const int messages = count_lines(log_path, "validation layer:", 1);
	if(validation)
		CHECK(0 == messages, "no validation message (synchronization included when available)");
	else
		fprintf(stderr, "  note: VK_LAYER_KHRONOS_validation not installed, validation not checked\n");
	(void)count_lines(log_path, "Using GPU:", 1);

	if(0 != failures_count)
	{
		fprintf(stderr, "%d failure(s), engine output in %s\n", failures_count, log_path);
		return 1;
	}
	fprintf(stderr, "All GPU frame overlap tests passed\n");
	return 0;
}
