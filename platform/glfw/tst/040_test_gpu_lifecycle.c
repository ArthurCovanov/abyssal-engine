/**
 * @file    040_test_gpu_lifecycle.c
 * @brief   GPU test of the robust frame lifecycle (DESIGN-0003 S3) on a real
 *          (hidden) window, a real Vulkan device and, when installed, the
 *          validation layer: deferred destruction by GPU serial, no device
 *          wait on the destroy path, surface cycle, minimized window,
 *          render pass format change, teardown with queued destructions.
 *
 * @details Application-driven frames (abyssal_engine_frame_begin / acquire /
 *          pass / frame_end) with the demo shaders, so a pipeline can be
 *          destroyed while the frame that used it is still in flight (just
 *          after frame_end, or inside the pass right after the draw). The
 *          backend counts its full device waits (renderer_idle_count, white
 *          box): destroying and retiring must add none; only the surface
 *          cycle, the resize back from minimized and the format change do.
 *          Scenarios: destroy after the submit (Vulkan objects alive until
 *          the serial completes, then released, no wait); destroy inside a
 *          pass after the draw; minimized (SURFACE_RESIZED 0x0) frames with
 *          destroys (skip MINIMIZED, queue drained, no wait); surface cycle
 *          (SURFACE_DESTROYED + CREATED: released by the wait, frames render
 *          again); render pass format change (white box: stored format
 *          invalidated + resize: every live pipeline rebuilt, the destroyed
 *          one released); engine destroyed with a queued destruction and a
 *          live pipeline (host allocator balance 0).
 *
 *          Validation: settings.debug = 1 when VK_LAYER_KHRONOS_validation is
 *          installed; every message (stdout of the engine debug callback,
 *          captured in the log) fails the test. `--negative-control` sets the
 *          test-only engine switch retire_immediately (white box): a
 *          pipeline destroyed just after the submit is then released while
 *          its command buffer is in flight, and the layer must report it
 *          (proves the capture can see the defect).
 *
 *          Exit codes: 0 pass, 1 failure, 77 skipped (no window system, no
 *          Vulkan GPU, demo shaders not built, or no validation layer for
 *          the negative control). Run from a directory holding
 *          res/shaders/triangle.vert.spv and res/shaders/base.frag.spv.
 *          Usage: 040_test_gpu_lifecycle [--negative-control] [--log <file>]
 *
 * @par Français
 *          Test GPU du cycle de vie robuste : destruction différée par numéro
 *          de série, sans attente du device, cycle de surface, minimisé,
 *          changement de format, démontage ; contrôle négatif de validation.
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
#include "rendering/pipeline/pipeline_store.h"
#include "memory/memory_accounting.h"
#include "gpu_test_select.h"

/** Exit code of a skipped test (CTest SKIP_RETURN_CODE). */
#define TEST_SKIPPED 77

#define PIPELINES 6u

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } \
                              else { fprintf(stderr, "  ok   %s\n", msg); } } while(0)

static const abyssal_platform_glfw_shader_file k_files[2] = {
	{ ABYSSAL_SHADER_STAGE_VERTEX, "res/shaders/triangle.vert.spv", "main" },
	{ ABYSSAL_SHADER_STAGE_FRAGMENT, "res/shaders/base.frag.spv", "main" }
};

/* The demo vertex shader reads 8 bytes of push constants (angle, aspect) */
static const abyssal_engine_push_constant_range k_push = { ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0, 8 };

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

/** Validation messages written by the engine debug callback in the captured stdout. */
static int count_validation_messages(const char* path)
{
	char line[1024];
	int count = 0;
	FILE* file = fopen(path, "r");
	if(NULL == file)
		return -1;
	while(NULL != fgets(line, sizeof(line), file))
	{
		if(NULL != strstr(line, "validation layer:"))
		{
			count++;
			if(count <= 5)
				fprintf(stderr, "    %s", line);
		}
	}
	fclose(file);
	return count;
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
	abyssal_engine_graphics_pipeline pipelines[PIPELINES];
	uint64_t frames;
	uint64_t frame_errors;
	abyssal_engine_status first_error;
} gpu_test;

/** Backend part of a pipeline slot (stays readable while deferred). */
static const renderer_pipeline* gpu_slot(const abyssal_engine* engine, abyssal_engine_graphics_pipeline handle)
{
	return (const renderer_pipeline*)pipeline_store_backend(&engine->pipelines, (uint32_t)(handle.id & 0xFFFFFFFFu));
}

static uint64_t idle_count(const gpu_test* t)
{
	return renderer_idle_count(t->engine->renderer);
}

/** Record the draw of `bound` (bind, push, draw 3) in an open pass. */
static void record_draw(abyssal_engine_cmd* cmd, abyssal_engine_graphics_pipeline bound, uint32_t width, uint32_t height, uint64_t n)
{
	const float push[2] = { (float)n * 0.05f, (0u < height) ? (float)width / (float)height : 1.0f };
	abyssal_engine_cmd_bind_pipeline(cmd, bound);
	abyssal_engine_cmd_push_constants(cmd, ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0, sizeof(push), push);
	abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
}

/**
 * One frame with the platform events. When rendered and bound.id != 0 the
 * pipeline is drawn; when destroy_in_pass is set, `bound` is destroyed inside
 * the pass right after its draw. Returns stats.skip_reason.
 */
static uint32_t frame(gpu_test* t, abyssal_engine_graphics_pipeline bound, int destroy_in_pass, abyssal_engine_frame_stats* stats)
{
	abyssal_engine_event events[64];
	uint32_t count = 0;
	abyssal_engine_acquired_frame* acquired = NULL;
	abyssal_engine_frame_skip skip = ABYSSAL_FRAME_SKIP_ERROR;
	abyssal_engine_cmd* cmd = NULL;
	abyssal_platform_glfw_poll_events(t->platform, events, 64, &count);
	(void)abyssal_engine_frame_begin(t->engine, abyssal_platform_glfw_now_ns(), events, count, NULL, 0);
	(void)abyssal_engine_frame_acquire(t->engine, &acquired, &skip);
	if(ABYSSAL_FRAME_RENDERED == skip && 0u != bound.id && RETURN_SUCCESS == abyssal_engine_pass_begin(acquired, NULL, &cmd))
	{
		uint32_t width = 0, height = 0;
		abyssal_engine_frame_extent(acquired, &width, &height);
		record_draw(cmd, bound, width, height, t->frames);
		if(destroy_in_pass)
			(void)abyssal_engine_destroy_graphics_pipeline(t->engine, bound);
		(void)abyssal_engine_pass_end(cmd);
	}
	abyssal_engine_status status = abyssal_engine_frame_end(t->engine, stats, sizeof(*stats));
	t->frames++;
	if(RETURN_SUCCESS != status)
	{
		if(0u == t->frame_errors)
			t->first_error = status;
		t->frame_errors++;
	}
	return stats->skip_reason;
}

static void push_event(gpu_test* t, uint32_t type, uint32_t width, uint32_t height)
{
	abyssal_engine_event ev;
	memset(&ev, 0, sizeof(ev));
	ev.type = type;
	ev.data.surface.width_px = width;
	ev.data.surface.height_px = height;
	(void)abyssal_platform_glfw_push_event(t->platform, &ev);
}

/* ------------------------------------------------------------------ */
/* Scenarios                                                            */
/* ------------------------------------------------------------------ */

static void scenario_lifecycle(gpu_test* t, int* failures_out)
{
	int* failures = failures_out;
	abyssal_engine_frame_stats stats;
	uint32_t i = 0;
	abyssal_engine* engine = t->engine;
	renderer* r = engine->renderer;

	/* 0. First surface (queued SURFACE_CREATED) and a few rendered frames */
	for(i = 0; i < 3u; i++)
		(void)frame(t, t->pipelines[0], 0, &stats);
	if(!r->deviceReady || !r->swapchainReady)
	{
		CHECK(0, "device and swapchain created by the first surface");
		return;
	}
	CHECK(ABYSSAL_FRAME_RENDERED == stats.skip_reason && 1u == stats.rendered, "frames render on the hidden window");
	VkPhysicalDeviceProperties properties;
	vkGetPhysicalDeviceProperties(r->vk.physicalDevices[r->vk.pickedPhysicalDevice], &properties);
	fprintf(stderr, "  GPU: %s\n", properties.deviceName);
	uint32_t width = 0, height = 0;
	abyssal_platform_glfw_get_drawable_size(t->platform, &width, &height);

	/* 1. Destroy right after the submit: the frame is in flight */
	uint64_t idle = idle_count(t);
	(void)frame(t, t->pipelines[1], 0, &stats);
	CHECK(1u == stats.rendered, "frame drawing pipeline 1 submitted");
	const VkPipeline vk_pipeline = gpu_slot(engine, t->pipelines[1])->gpu.pipeline;
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(engine, t->pipelines[1]), "destroy pipeline 1 while in flight");
	CHECK(1u == engine->retire.count && VK_NULL_HANDLE != vk_pipeline && vk_pipeline == gpu_slot(engine, t->pipelines[1])->gpu.pipeline,
	      "queued: its VkPipeline is still alive");
	CHECK(GRAPHICS_PIPELINE_HANDLE_EXCEPTION == abyssal_engine_graphics_pipeline_status(engine, t->pipelines[1]), "handle stale at once");
	for(i = 0; i < 3u; i++)
		(void)frame(t, t->pipelines[0], 0, &stats);
	CHECK(0u == engine->retire.count && VK_NULL_HANDLE == gpu_slot(engine, t->pipelines[1])->gpu.pipeline,
	      "released once its serial completed (3 frames later)");
	CHECK(idle == idle_count(t), "no vkDeviceWaitIdle from destroy to release");
	CHECK(engine->serials.completed <= engine->serials.recording && engine->serials.submitted <= engine->serials.recording
	      && 0u < engine->serials.completed, "serials consistent (completed, submitted <= recording; progress made)");

	/* 2. Destroy inside the pass, right after the draw */
	idle = idle_count(t);
	(void)frame(t, t->pipelines[2], 1, &stats);
	CHECK(1u == stats.rendered && 1u == engine->retire.count, "destroy inside the pass: frame submitted, destruction queued");
	for(i = 0; i < 3u; i++)
		(void)frame(t, t->pipelines[0], 0, &stats);
	CHECK(0u == engine->retire.count && idle == idle_count(t), "released later without a device wait");

	/* 3. Minimized (0x0) with a destroy: skipped frames, the queue still drains */
	push_event(t, ABYSSAL_EV_SURFACE_RESIZED, 0, 0);
	(void)frame(t, t->pipelines[0], 0, &stats);
	CHECK(ABYSSAL_FRAME_SKIP_MINIMIZED == stats.skip_reason, "0x0: skip MINIMIZED");
	idle = idle_count(t);
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(engine, t->pipelines[3]), "destroy while minimized");
	// Skipped frames cost microseconds: the GPU may still run the last submit after 100 of
	// them. Retirement only reads the fences (no wait), so keep skipping until it drained,
	// bounded by time (A.4: retirement progresses during a run of skipped frames)
	// Les frames ignorées sont très courtes : on continue jusqu'au retrait, borné en temps
	int all_minimized = 1;
	const uint64_t start_ns = abyssal_platform_glfw_now_ns();
	for(i = 0; i < 100u || (0u != engine->retire.count && abyssal_platform_glfw_now_ns() - start_ns < 2000000000u); i++)
	{
		if(ABYSSAL_FRAME_SKIP_MINIMIZED != frame(t, t->pipelines[0], 0, &stats))
			all_minimized = 0;
	}
	CHECK(all_minimized, "100+ frames skipped as MINIMIZED");
	CHECK(0u == engine->retire.count && idle == idle_count(t), "queue drained while minimized (fences read, no device wait)");
	push_event(t, ABYSSAL_EV_SURFACE_RESIZED, width, height);
	(void)frame(t, t->pipelines[0], 0, &stats);
	(void)frame(t, t->pipelines[0], 0, &stats);
	CHECK(1u == stats.rendered, "renders again after the restore");

	/* 4. Surface cycle with a destruction in flight: released by the wait of the surface loss */
	(void)frame(t, t->pipelines[4], 0, &stats);
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(engine, t->pipelines[4]), "destroy pipeline 4 in flight");
	idle = idle_count(t);
	push_event(t, ABYSSAL_EV_SURFACE_DESTROYED, 0, 0);
	push_event(t, ABYSSAL_EV_SURFACE_CREATED, width, height);
	(void)frame(t, t->pipelines[0], 0, &stats);
	CHECK(idle < idle_count(t) && 0u == engine->retire.count && VK_NULL_HANDLE == gpu_slot(engine, t->pipelines[4])->gpu.pipeline,
	      "surface cycle waited for the device and released the queued pipeline");
	(void)frame(t, t->pipelines[0], 0, &stats);
	CHECK(1u == stats.rendered && 1u == r->swapchainReady, "renders after the surface cycle");

	/* 5. Render pass format change (white box) with a destruction in flight */
	(void)frame(t, t->pipelines[5], 0, &stats);
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(engine, t->pipelines[5]), "destroy pipeline 5 in flight");
	r->vk.renderPassFormat = VK_FORMAT_UNDEFINED;
	push_event(t, ABYSSAL_EV_SURFACE_RESIZED, width, height);
	(void)frame(t, t->pipelines[0], 0, &stats);
	(void)frame(t, t->pipelines[0], 0, &stats);
	CHECK(r->vk.renderPassFormat == r->vk.swapChainImageFormat && VK_NULL_HANDLE != r->vk.renderPass,
	      "render pass rebuilt for the swapchain format");
	CHECK(VK_NULL_HANDLE != gpu_slot(engine, t->pipelines[0])->gpu.pipeline && 0u == engine->retire.count
	      && VK_NULL_HANDLE == gpu_slot(engine, t->pipelines[5])->gpu.pipeline,
	      "live pipeline rebuilt, destroyed one released");
	CHECK(1u == stats.rendered, "renders after the format change");

	/* 6. Teardown with a queued destruction (pipeline 0 destroyed in flight, then engine destroy) */
	(void)frame(t, t->pipelines[0], 0, &stats);
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(engine, t->pipelines[0]), "destroy pipeline 0 in flight before teardown");
	CHECK(1u == engine->retire.count, "queued at teardown");
	CHECK(0u == t->frame_errors, "no frame error in the scenario");
	if(0u != t->frame_errors)
		fprintf(stderr, "  first frame error: %s\n", abyssal_engine_status_string(t->first_error));
}

static void scenario_negative(gpu_test* t)
{
	abyssal_engine_frame_stats stats;
	uint32_t i = 0;
	for(i = 0; i < 3u; i++)
		(void)frame(t, t->pipelines[0], 0, &stats);
	t->engine->retire_immediately = 1;  // TEST ONLY: unsafe immediate release
	(void)frame(t, t->pipelines[1], 0, &stats);
	(void)abyssal_engine_destroy_graphics_pipeline(t->engine, t->pipelines[1]);
	(void)frame(t, t->pipelines[0], 0, &stats);
	(void)frame(t, t->pipelines[2], 1, &stats);
	(void)frame(t, t->pipelines[0], 0, &stats);
}

int main(int argc, char** argv)
{
	int failures_count = 0;
	int* failures = &failures_count;
	const char* log_path = "040_test_gpu_lifecycle.log";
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
	fprintf(stderr, "Abyssal Engine GPU lifecycle tests%s\n", negative ? " (negative control)" : "");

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
		fprintf(stderr, "SKIP: demo shaders not built (res/shaders/*.spv)\n");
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
	pcfg.title = "040 GPU lifecycle";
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
	// Hidden window: the swapchain still exists (no user interaction needed)
	glfwHideWindow(abyssal_platform_glfw_window_of(t.platform));
	abyssal_engine_host host;
	abyssal_platform_glfw_fill_host(t.platform, &host);

	abyssal_engine_graphics_pipeline_desc desc;
	memset(&desc, 0, sizeof(desc));
	desc.shaders = shaders;
	desc.shader_count = 2;
	desc.layout.push_constant_ranges = &k_push;
	desc.layout.push_constant_range_count = 1;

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
		uint32_t p = 0;
		int created = 1;
		for(p = 0; p < PIPELINES; p++)
			created &= (RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(t.engine, &desc, &(t.pipelines[p])));
		CHECK(created, "pipelines created (built with the first swapchain)");
		if(negative)
			scenario_negative(&t);
		else
			scenario_lifecycle(&t, failures);
		abyssal_engine_destroy(t.engine);
		CHECK(0u == alloc.live_blocks && 0u == alloc.live_bytes, "every engine host allocation released at destroy");
	}
	abyssal_platform_glfw_shutdown(t.platform);
	abyssal_platform_glfw_free_shaders(shaders, 2);
	fflush(stdout);

	const int messages = count_validation_messages(log_path);
	if(negative)
		CHECK(messages > 0, "negative control: releasing in flight is reported by the validation layer");
	else if(validation)
		CHECK(0 == messages, "no validation message (destroys in flight, minimized, surface cycle, format change, teardown)");
	else
		fprintf(stderr, "  note: VK_LAYER_KHRONOS_validation not installed, validation not checked\n");

	if(0 != failures_count)
	{
		fprintf(stderr, "%d failure(s), engine output in %s\n", failures_count, log_path);
		return 1;
	}
	fprintf(stderr, "All GPU lifecycle tests passed%s\n", negative ? " (negative control)" : "");
	return 0;
}
