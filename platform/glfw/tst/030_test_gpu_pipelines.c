/**
 * @file    030_test_gpu_pipelines.c
 * @brief   GPU regression test of the graphics pipelines created at run time
 *          (abyssal_engine_create/destroy_graphics_pipeline) on a real window,
 *          a real Vulkan device and, when installed, the validation layer.
 *
 * @details Since engine API v10 the engine draws nothing by itself: the
 *          test is an application (config.app callbacks) whose init creates
 *          the DRAWN pipeline (the demo shaders, push constants angle/aspect),
 *          whose render records a real pass with the command encoder (bind,
 *          push constants, viewport, scissor, draw 3) on every rendered frame
 *          (every pass_end must return RETURN_SUCCESS) and whose shutdown
 *          destroys it. It also covers what the headless tests cannot: a
 *          pipeline registered before the first surface and built with the
 *          first swapchain
 *          (with vertex attributes, line list, alpha blending, explicit
 *          swapchain attachment), a deferred build that fails (vertex stride
 *          above the GPU limit: the frame reports it once in
 *          stats.pipeline_failure with a RETURN_SUCCESS frame status, the
 *          platform loop counts it and keeps running, the surface and the
 *          swapchain stay, frames keep rendering, destroying
 *          the pipeline needs no surface cycle), an immediate build failure
 *          (status returned, nothing kept, pool live_count and allocator unchanged),
 *          an immediate build, the rebuild of every pipeline when the render pass format
 *          changes (white-box: the stored format is invalidated, then a
 *          surface cycle), destroy / double destroy / stale handle,
 *          host allocator balance check, leak warnings at destroy, and an
 *          engine destroyed with live pipelines. Every Vulkan object is
 *          checked through the engine internals (struct abyssal_engine,
 *          struct renderer, pipeline_store).
 *
 *          Validation: settings.debug = 1 when VK_LAYER_KHRONOS_validation
 *          is installed; the validation messages (printed on stdout by the
 *          engine debug callback) are captured in the log file and must be
 *          absent. `--negative-control` builds the drawn pipeline WITHOUT
 *          the push-constant range its vertex shader uses: the layer must
 *          report it, which proves the capture works (the render callback
 *          then pushes nothing: the encoder would refuse it).
 *
 *          Exit codes: 0 pass, 1 failure, 77 skipped (no window system, no
 *          Vulkan GPU, demo shaders not built, or no validation layer for
 *          the negative control). Run from a directory holding
 *          res/shaders/triangle.vert.spv and res/shaders/base.frag.spv
 *          (platform/glfw after `make shaders`, or the CMake binary dir).
 *          Usage: 030_test_gpu_pipelines [--negative-control] [--log <file>]
 *
 * @par Français
 *          Test de non-régression GPU des pipelines créés à l'exécution
 *          (fenêtre, device Vulkan et couche de validation réels) ; ignoré
 *          (code 77) sans fenêtre, sans GPU Vulkan ou sans shaders.
 *
 * @note    Abyssal Engine
 */

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vulkan/vulkan.h>

#include "platform_glfw.h"
#include "core/engine_core.h"
#include "rendering/vulkan/vulkan_renderer.h"
#include "rendering/pipeline/pipeline_store.h"
#include "memory/memory_accounting.h"
#include "gpu_test_select.h"

/** Exit code of a skipped test (CTest SKIP_RETURN_CODE). */
#define TEST_SKIPPED 77

/** Stride accepted by the description rules, above every real maxVertexInputBindingStride. */
#define HUGE_STRIDE 0x40000000u

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); failures++; } \
                              else { fprintf(stderr, "  ok   %s\n", msg); } } while(0)

static int failures = 0;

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
/* Engine internals (white-box)                                         */
/* ------------------------------------------------------------------ */

static const renderer_pipeline* gpu_slot(const abyssal_engine* engine, abyssal_engine_graphics_pipeline handle)
{
	return (const renderer_pipeline*)pipeline_store_backend(&engine->pipelines, (uint32_t)(handle.id & 0xFFFFFFFFu));
}

static int run_frames(abyssal_platform_glfw* platform, abyssal_engine* engine, uint64_t frames, uint64_t surface_cycle,
                      abyssal_platform_glfw_run_summary* summary)
{
	abyssal_platform_glfw_run_options run;
	memset(&run, 0, sizeof(run));
	run.max_frames = frames;
	run.surface_cycle = surface_cycle;
	abyssal_engine_status status = abyssal_platform_glfw_run(platform, engine, &run, summary);
	fprintf(stderr, "  run: frames=%llu rendered=%llu status=%d (%s)\n", (unsigned long long)summary->frames,
	        (unsigned long long)summary->rendered, (int)status, abyssal_engine_status_string(status));
	return (int)status;
}

/* ------------------------------------------------------------------ */
/* Application: drawn pipeline and real draws (engine-driven callbacks)  */
/* ------------------------------------------------------------------ */

typedef struct test_app
{
	abyssal_engine_graphics_pipeline_desc desc;  /**< Drawn pipeline (shaders loaded by main). */
	abyssal_engine_graphics_pipeline pipeline;
	int push;                                     /**< 0 in the negative control (no range, no push). */
	uint64_t renders;                             /**< render callbacks. */
	uint64_t pass_errors;                         /**< pass_begin / pass_end not RETURN_SUCCESS. */
	uint64_t updates;
	abyssal_engine_status first_pass_error;
} test_app;

static abyssal_engine_status app_init(void* user, abyssal_engine* engine)
{
	test_app* app = (test_app*)user;
	return abyssal_engine_create_graphics_pipeline(engine, &(app->desc), &(app->pipeline));
}

static void app_update(void* user, abyssal_engine* engine, const abyssal_engine_step_info* step)
{
	test_app* app = (test_app*)user;
	(void)engine;
	(void)step;
	app->updates++;
}

static void app_render(void* user, abyssal_engine* engine, abyssal_engine_acquired_frame* frame, float alpha)
{
	test_app* app = (test_app*)user;
	abyssal_engine_color_target target;
	abyssal_engine_pass_desc pass;
	abyssal_engine_cmd* cmd = NULL;
	uint32_t width = 0, height = 0;
	(void)engine;
	app->renders++;
	memset(&target, 0, sizeof(target));
	target.clear[2] = 0.2f;
	target.clear[3] = 1.0f;
	memset(&pass, 0, sizeof(pass));
	pass.colors = &target;
	pass.color_count = 1;
	abyssal_engine_frame_extent(frame, &width, &height);
	abyssal_engine_status status = abyssal_engine_pass_begin(frame, &pass, &cmd);
	if(RETURN_SUCCESS == status)
	{
		const float push[2] = { (float)app->renders * 0.05f + alpha * 0.05f, (0u < height) ? (float)width / (float)height : 1.0f };
		abyssal_engine_cmd_bind_pipeline(cmd, app->pipeline);
		if(app->push)
			abyssal_engine_cmd_push_constants(cmd, ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0, sizeof(push), push);
		abyssal_engine_cmd_set_viewport(cmd, 0.0f, 0.0f, (float)width, (float)height);
		abyssal_engine_cmd_set_scissor(cmd, 0, 0, width, height);
		abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
		status = abyssal_engine_pass_end(cmd);
	}
	if(RETURN_SUCCESS != status)
	{
		if(0u == app->pass_errors)
			app->first_pass_error = status;
		app->pass_errors++;
	}
}

static void app_shutdown(void* user, abyssal_engine* engine)
{
	test_app* app = (test_app*)user;
	(void)abyssal_engine_destroy_graphics_pipeline(engine, app->pipeline);
}

/* ------------------------------------------------------------------ */
/* Counting test allocator                                              */
/* ------------------------------------------------------------------ */

/** Engine host allocator of the test: counts live blocks and bytes (malloc satisfies every
 *  alignment the engine asks today; a stricter one is refused, never silently misaligned). */
typedef struct test_allocator_user
{
	uint64_t live_blocks;
	uint64_t live_bytes;
	uint64_t total_allocations;
} test_allocator_user;

static void* test_allocate(void* user, size_t size, size_t alignment)
{
	test_allocator_user* u = (test_allocator_user*)user;
	if(alignment > _Alignof(max_align_t))
		return NULL;
	void* ptr = malloc(size);
	if(ptr != NULL)
	{
		u->live_blocks++;
		u->live_bytes += size;
		u->total_allocations++;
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
/* Log context wrapper                                                  */
/* ------------------------------------------------------------------ */

/** Host wrapper: host.user becomes this context, so EVERY platform callback that takes
 *  user (log, vk_create_surface, present) is forwarded with the platform's own user;
 *  the log also counts the leak warnings of destroy. */
typedef struct test_log_context
{
	void* orig_user;
	void (*orig_log)(void* user, abyssal_engine_log_level level, const char* message);
	abyssal_engine_status (*orig_create_surface)(void* user, void* vk_instance, uint64_t* vk_surface);
	void (*orig_present)(void* user);
	int leak_warning_count;
} test_log_context;

static abyssal_engine_status test_create_surface(void* user, void* vk_instance, uint64_t* vk_surface)
{
	test_log_context* ctx = (test_log_context*)user;
	return ctx->orig_create_surface(ctx->orig_user, vk_instance, vk_surface);
}

static void test_present(void* user)
{
	test_log_context* ctx = (test_log_context*)user;
	ctx->orig_present(ctx->orig_user);
}

static void test_log_callback(void* user, abyssal_engine_log_level level, const char* message)
{
	test_log_context* ctx = (test_log_context*)user;
	if(NULL != ctx->orig_log)
	{
		ctx->orig_log(ctx->orig_user, level, message);
	}
	if(level >= ABYSSAL_LOG_WARNING && NULL != strstr(message, "still alive at destroy"))
	{
		ctx->leak_warning_count++;
	}
}

/* ------------------------------------------------------------------ */
/* Scenarios                                                            */
/* ------------------------------------------------------------------ */

static void scenario_pipelines(abyssal_platform_glfw* platform, abyssal_engine* engine, const test_app* app,
                               const abyssal_engine_graphics_pipeline_desc* attr_desc,
                               const abyssal_engine_graphics_pipeline_desc* bad_desc)
{
	abyssal_platform_glfw_run_summary summary;
	abyssal_engine_graphics_pipeline attr = { 0 }, bad = { 0 }, again = { 0xDEADu }, late = { 0 };
	renderer* r = engine->renderer;

	/* 1. Before the first surface: registered only (deferred build) */
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(engine, attr_desc, &attr) && 0 != attr.id,
	      "pipeline with vertex attributes created before the first surface");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(engine, bad_desc, &bad) && 0 != bad.id,
	      "pipeline above the GPU limits accepted before the first surface (build deferred)");
	CHECK(VK_NULL_HANDLE == gpu_slot(engine, attr)->gpu.pipeline && VK_NULL_HANDLE == gpu_slot(engine, bad)->gpu.pipeline,
	      "nothing built before the first surface");

	/* 2. First surface: the deferred failure is reported once by the frame; surface, swapchain and the other pipelines stay */
	run_frames(platform, engine, 6, 0, &summary);
	if(!r->deviceReady)
	{
		CHECK(0, "device created by the first surface");
		return;
	}
	VkPhysicalDeviceProperties properties;
	vkGetPhysicalDeviceProperties(r->vk.physicalDevices[r->vk.pickedPhysicalDevice], &properties);
	fprintf(stderr, "  GPU: %s, maxVertexInputBindingStride=%u\n", properties.deviceName,
	        properties.limits.maxVertexInputBindingStride);
	const int limit_exceeded = properties.limits.maxVertexInputBindingStride < HUGE_STRIDE;
	if(limit_exceeded)
	{
		CHECK(RETURN_SUCCESS == summary.status && 6u == summary.frames && 1u == summary.pipeline_failures,
		      "the deferred build failure is reported once (stats.pipeline_failure), not a frame failure: the loop keeps running");
		CHECK(6u == summary.rendered, "the frames around the failure are rendered");
		CHECK(GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION == abyssal_engine_last_error(engine).code, "last_error names the build status");
		CHECK(0 != gpu_slot(engine, bad)->build_failure && VK_NULL_HANDLE == gpu_slot(engine, bad)->gpu.pipeline,
		      "failed run-time slot marked and unbuilt");
	}
	else
	{
		fprintf(stderr, "  note: GPU accepts a stride of 0x%x, failure scenario not exercised\n", HUGE_STRIDE);
	}
	CHECK(1 == r->swapchainReady && VK_NULL_HANDLE != r->vk.surface && VK_NULL_HANDLE != r->vk.swapChain,
	      "surface and swapchain kept after a run-time pipeline build failure");
	CHECK(VK_NULL_HANDLE != gpu_slot(engine, app->pipeline)->gpu.pipeline, "drawn (application) pipeline built");
	CHECK(summary.rendered == app->renders && 0u < app->renders && 0u == app->pass_errors,
	      "one render callback per rendered frame, every pass recorded without command error");
	CHECK(VK_NULL_HANDLE != gpu_slot(engine, attr)->gpu.pipeline && VK_NULL_HANDLE != gpu_slot(engine, attr)->gpu.layout.layout,
	      "deferred pipeline with vertex attributes built with the first swapchain");

	/* 3. Reported once and never retried: the next frames (with swapchain rebuilds) succeed and render */
	CHECK(RETURN_SUCCESS == run_frames(platform, engine, 6, 3, &summary) && 6u == summary.frames && summary.rendered >= 3u,
	      "next frames and a surface cycle succeed and render (failure reported once, failed slot skipped)");
	CHECK(!limit_exceeded || (0 != gpu_slot(engine, bad)->build_failure && VK_NULL_HANDLE == gpu_slot(engine, bad)->gpu.pipeline),
	      "failed slot still unbuilt after the surface cycle");

	/* 4. Destroy the failed pipeline: no surface cycle needed (review M1 regression) */
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(engine, bad), "destroy the failed pipeline");
	CHECK(0 == gpu_slot(engine, bad)->build_failure && NULL == gpu_slot(engine, bad)->desc, "failed slot cleared");
	CHECK(GRAPHICS_PIPELINE_HANDLE_EXCEPTION == abyssal_engine_destroy_graphics_pipeline(engine, bad), "double destroy refused");
	CHECK(RETURN_SUCCESS == run_frames(platform, engine, 6, 0, &summary) && summary.rendered >= 3u,
	      "frames render after destroying the failed pipeline, without a new SURFACE_CREATED");

	/* 5. Immediate build with a live swapchain. The pool free list is FIFO, so the freed slot
	 *    of bad goes behind the never-used slots of its block: late gets another slot, and
	 *    bad must stay stale whatever slot is reused */
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(engine, attr_desc, &late) && 0 != late.id
	      && late.id != bad.id && late.id != attr.id, "pipeline created after a destroy gets a new handle");
	CHECK(VK_NULL_HANDLE != gpu_slot(engine, late)->gpu.pipeline, "pipeline created with a live swapchain is built at once");
	CHECK(GRAPHICS_PIPELINE_HANDLE_EXCEPTION == abyssal_engine_destroy_graphics_pipeline(engine, bad), "stale handle refused after reuse");

	/* 6. Immediate build failure (no capacity limit now; pool live_count and host accounting unchanged):
	 *    status returned, nothing kept, nothing left registered in the pool, and next create works. */
	if(limit_exceeded)
	{
		uint32_t live_count_before = engine->pipelines.pool.live_count;
		uint64_t host_current_before = engine->memory.accounting.category[MEMORY_CATEGORY_HOST].current;
		abyssal_engine_graphics_pipeline success_after_fail = { 0 };
		CHECK(GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION == abyssal_engine_create_graphics_pipeline(engine, bad_desc, &again) && 0 == again.id,
		      "immediate build failure returns the status and handle 0");
		CHECK(1 == r->swapchainReady, "swapchain kept after an immediate build failure");
		CHECK(engine->pipelines.pool.live_count == live_count_before, "live_count unchanged after immediate build failure");
		CHECK(engine->memory.accounting.category[MEMORY_CATEGORY_HOST].current == host_current_before, "HOST accounting current unchanged (copy released)");
		CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(engine, attr_desc, &success_after_fail) && 0 != success_after_fail.id,
		      "next successful create still works after an immediate build failure");
		abyssal_engine_destroy_graphics_pipeline(engine, success_after_fail);
	}

	/* 7. Render pass format change (white-box): every pipeline rebuilt from its copy, handles unchanged */
	r->vk.renderPassFormat = VK_FORMAT_UNDEFINED;
	CHECK(RETURN_SUCCESS == run_frames(platform, engine, 4, 2, &summary) && summary.rendered >= 1u,
	      "surface cycle after the format change renders");
	CHECK(VK_FORMAT_UNDEFINED != r->vk.renderPassFormat && r->vk.renderPassFormat == r->vk.swapChainImageFormat,
	      "render pass rebuilt for the swapchain format");
	CHECK(VK_NULL_HANDLE != gpu_slot(engine, app->pipeline)->gpu.pipeline && VK_NULL_HANDLE != gpu_slot(engine, attr)->gpu.pipeline
	      && VK_NULL_HANDLE != gpu_slot(engine, late)->gpu.pipeline, "every pipeline rebuilt after the format change");

	/* 8. Same-format surface cycles keep everything */
	CHECK(RETURN_SUCCESS == run_frames(platform, engine, 6, 2, &summary) && summary.rendered >= 2u, "surface cycles render");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(engine, attr), "destroy the attribute pipeline");
	// Deferred destruction (S3): released once the frames that may use it are finished
	CHECK(RETURN_SUCCESS == run_frames(platform, engine, 3, 0, &summary), "frames after the destroy");
	CHECK(VK_NULL_HANDLE == gpu_slot(engine, attr)->gpu.pipeline && VK_NULL_HANDLE == gpu_slot(engine, attr)->gpu.layout.layout,
	      "destroyed pipeline and layout released (retired by the frames)");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(engine, attr_desc, &attr) && 0 != attr.id,
	      "create again after destroy");
	CHECK(0u == app->pass_errors, "no command error in any pass of the scenario");
	if(0u != app->pass_errors)
		fprintf(stderr, "  first pass error: %s\n", abyssal_engine_status_string(app->first_pass_error));
	/* 9. abyssal_engine_destroy with live pipelines (attr, late): checked for leak warnings */
}

int main(int argc, char** argv)
{
	const char* log_path = "030_test_gpu_pipelines.log";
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
	fprintf(stderr, "Abyssal Engine GPU run-time pipeline tests%s\n", negative ? " (negative control)" : "");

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

	/* Engine and platform output (validation messages included) go to the log */
	if(NULL == freopen(log_path, "w", stdout))
	{
		fprintf(stderr, "FAIL: cannot write %s\n", log_path);
		abyssal_platform_glfw_free_shaders(shaders, 2);
		return 1;
	}

	abyssal_platform_glfw_config pcfg;
	abyssal_platform_glfw_config_init(&pcfg);
	pcfg.title = "030 GPU pipelines";
	pcfg.fullscreen = 0;
	pcfg.width = 320;
	pcfg.height = 240;
	abyssal_platform_glfw* platform = NULL;
	if(RETURN_SUCCESS != abyssal_platform_glfw_init(&pcfg, &platform))
	{
		fprintf(stderr, "SKIP: no window system (abyssal_platform_glfw_init failed)\n");
		abyssal_platform_glfw_free_shaders(shaders, 2);
		return TEST_SKIPPED;
	}
	abyssal_engine_host host;
	abyssal_platform_glfw_fill_host(platform, &host);
	test_log_context log_ctx;
	memset(&log_ctx, 0, sizeof(log_ctx));
	log_ctx.orig_user = host.user;
	log_ctx.orig_log = host.log;
	log_ctx.orig_create_surface = host.vk_create_surface;
	log_ctx.orig_present = host.present;
	host.user = &log_ctx;
	host.log = test_log_callback;
	host.vk_create_surface = (NULL != host.vk_create_surface) ? test_create_surface : NULL;
	host.present = (NULL != host.present) ? test_present : NULL;

	/* Drawn pipeline = the demo one (the negative control drops its push-constant range) */
	abyssal_engine_graphics_pipeline_desc frame;
	memset(&frame, 0, sizeof(frame));
	frame.shaders = shaders;
	frame.shader_count = 2;
	frame.layout.push_constant_ranges = negative ? NULL : &k_push;
	frame.layout.push_constant_range_count = negative ? 0u : 1u;

	/* Run-time pipeline: two attributes the shader does not read (valid Vulkan), line list,
	 * alpha blending, explicit swapchain attachment */
	const abyssal_engine_vertex_binding_desc binding = { 0, 16, ABYSSAL_VERTEX_INPUT_RATE_VERTEX };
	const abyssal_engine_vertex_attribute_desc attributes[2] = {
		{ 0, 0, ABYSSAL_VERTEX_FORMAT_FLOAT32X2, 0 },
		{ 1, 0, ABYSSAL_VERTEX_FORMAT_FLOAT32X2, 8 }
	};
	abyssal_engine_color_blend_attachment_state blend;
	memset(&blend, 0, sizeof(blend));
	blend.blend_enable = 1;
	blend.src_color_factor = ABYSSAL_BLEND_FACTOR_SRC_ALPHA;
	blend.dst_color_factor = ABYSSAL_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
	blend.src_alpha_factor = ABYSSAL_BLEND_FACTOR_ONE;
	blend.color_write_mask = ABYSSAL_COLOR_WRITE_ALL;
	const abyssal_engine_format formats[1] = { ABYSSAL_FORMAT_SWAPCHAIN };
	abyssal_engine_graphics_pipeline_desc attr_desc = frame;
	attr_desc.layout.push_constant_ranges = &k_push;
	attr_desc.layout.push_constant_range_count = 1;
	attr_desc.vertex_input.bindings = &binding;
	attr_desc.vertex_input.binding_count = 1;
	attr_desc.vertex_input.attributes = attributes;
	attr_desc.vertex_input.attribute_count = 2;
	attr_desc.state.topology = ABYSSAL_PRIMITIVE_TOPOLOGY_LINE_LIST;
	attr_desc.state.color_blend_attachments = &blend;
	attr_desc.state.color_blend_attachment_count = 1;
	attr_desc.attachments.color_formats = formats;
	attr_desc.attachments.color_attachment_count = 1;

	/* Structurally valid (no attribute reads it), above the GPU stride limit */
	const abyssal_engine_vertex_binding_desc huge = { 0, HUGE_STRIDE, ABYSSAL_VERTEX_INPUT_RATE_VERTEX };
	abyssal_engine_graphics_pipeline_desc bad_desc = attr_desc;
	bad_desc.vertex_input.bindings = &huge;
	bad_desc.vertex_input.attributes = NULL;
	bad_desc.vertex_input.attribute_count = 0;

	/* The application: init creates the drawn pipeline, render draws with it, shutdown destroys it */
	test_app app;
	memset(&app, 0, sizeof(app));
	app.desc = frame;
	app.push = !negative;
	abyssal_engine_app callbacks;
	memset(&callbacks, 0, sizeof(callbacks));
	callbacks.user = &app;
	callbacks.init = app_init;
	callbacks.update = app_update;
	callbacks.render = app_render;
	callbacks.shutdown = app_shutdown;

	abyssal_engine_config config;
	abyssal_engine_config_init(&config);
	memset(&(config.settings), 0, sizeof(config.settings));
	config.settings.debug = validation;
	(void)gpu_test_select(&(config.settings));
	config.app = &callbacks;
	test_allocator_user test_alloc;
	memset(&test_alloc, 0, sizeof(test_alloc));
	config.allocator.user = &test_alloc;
	config.allocator.allocate = test_allocate;
	config.allocator.release = test_release;

	abyssal_engine* engine = NULL;
	abyssal_engine_status status = abyssal_engine_create(&host, &config, &engine);
	CHECK(RETURN_SUCCESS == status, "engine created");
	if(RETURN_SUCCESS == status)
	{
		if(negative)
		{
			abyssal_platform_glfw_run_summary summary;
			run_frames(platform, engine, 3, 0, &summary);
		}
		else
			scenario_pipelines(platform, engine, &app, &attr_desc, &bad_desc);
		fprintf(stderr, "  application: %llu updates, %llu renders, %llu pass errors\n", (unsigned long long)app.updates,
		        (unsigned long long)app.renders, (unsigned long long)app.pass_errors);

		CHECK(engine->memory.accounting.category[MEMORY_CATEGORY_HOST].current == test_alloc.live_bytes,
		      "HOST memory accounting current matches allocator live_bytes");
		abyssal_engine_destroy(engine);
		CHECK(0 == test_alloc.live_blocks && 0 == test_alloc.live_bytes, "every engine host allocation released at destroy");
		CHECK(test_alloc.total_allocations > 0, "allocator recorded allocations");
		CHECK((negative ? 0 : 2) == log_ctx.leak_warning_count,
		      "one leak warning per pipeline alive at destroy (attr and late; the application's own pipeline is destroyed by its shutdown)");
	}
	abyssal_platform_glfw_shutdown(platform);
	abyssal_platform_glfw_free_shaders(shaders, 2);
	fflush(stdout);

	const int messages = count_validation_messages(log_path);
	if(negative)
	{
		CHECK(messages > 0, "negative control: the validation layer reports the missing push-constant range");
	}
	else if(validation)
	{
		CHECK(0 == messages, "no validation message (create, rebuild, destroy, teardown with live pipelines)");
	}
	else
		fprintf(stderr, "  note: VK_LAYER_KHRONOS_validation not installed, validation not checked\n");

	if(0 != failures)
	{
		fprintf(stderr, "%d failure(s), engine output in %s\n", failures, log_path);
		return 1;
	}
	fprintf(stderr, "All GPU run-time pipeline tests passed%s\n", negative ? " (negative control)" : "");
	return 0;
}
