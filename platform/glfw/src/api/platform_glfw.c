/**
 * @file    platform_glfw.c
 * @brief   PC runtime library: window, event ring, clock, host bridge, run loop.
 *
 * @details Implements platform_glfw.h. Owns the GLFW window, a fixed event ring
 *          (filled by glfw_input callbacks), monotonic now_ns, fill_host WSI
 *          bridge, and the poll/frame run loop with optional debug schedules.
 *
 * @par Français
 *          Runtime PC : fenêtre, anneau d'événements, horloge, pont host et
 *          boucle poll/frame (options de debug surface-cycle / resize-test).
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <pthread.h>
#endif

#include <GLFW/glfw3.h>

#include "api/platform_glfw.h"
#include "config/config.h"
#include "config/cli.h"
#include "input/glfw_input.h"
#include "window/glfw_window.h"
#include "window/glfw_surface.h"

/** Opaque platform state. */
struct abyssal_platform_glfw
{
	GLFWwindow* window;                      /**< Main window. */
	abyssal_platform_glfw_config config;     /**< Copy of init config. */
	glfw_event_ring ring;                    /**< Event FIFO. */
	abyssal_engine_event* ring_storage;      /**< Owned ring backing store. */
	glfw_input_state input;                  /**< Callbacks + pad state. */
	glfw_window_mode window_mode;            /**< Deferred window mode and restore geometry. */
	int overflow_warned;                     /**< One-shot ring overflow message. */
	uint32_t drops_at_last_poll;             /**< ring.dropped snapshot for summary. */
};

GLFWwindow* abyssal_platform_glfw_window_of(void* user)
{
	return (NULL != user) ? ((abyssal_platform_glfw*)user)->window : NULL;
}

void abyssal_platform_glfw_config_init(abyssal_platform_glfw_config* config)
{
	if(NULL == config)
		return;
	memset(config, 0, sizeof(*config));
	config->fullscreen = 1;
}

abyssal_engine_status abyssal_platform_glfw_init(const abyssal_platform_glfw_config* config,
                                                 abyssal_platform_glfw** out)
{
	abyssal_platform_glfw* platform = NULL;
	abyssal_platform_glfw_config local;
	glfw_window_params params;
	uint32_t capacity = 1024u;
	abyssal_engine_event created;
	int fb_w = 0;
	int fb_h = 0;

	if(NULL != out)
		*out = NULL;
	if(NULL == config || NULL == out)
		return NULL_POINTER_EXCEPTION;

	abyssal_platform_glfw_config_init(&local);
	local = *config;
	if(0u == local.event_capacity)
		local.event_capacity = 1024u;
	capacity = local.event_capacity;
	if(NULL == local.title || '\0' == local.title[0])
		local.title = "Abyssal";

	platform = (abyssal_platform_glfw*)calloc(1, sizeof(*platform));
	if(NULL == platform)
		return MEMORY_ALLOCATION_EXCEPTION;

	platform->ring_storage = (abyssal_engine_event*)malloc((size_t)capacity * sizeof(abyssal_engine_event));
	if(NULL == platform->ring_storage)
	{
		free(platform);
		return MEMORY_ALLOCATION_EXCEPTION;
	}

	if(!glfwInit())
	{
		fprintf(stderr, "failed to init Glfw\n");
		free(platform->ring_storage);
		free(platform);
		return WINDOW_LAYER_EXCEPTION;
	}

	params.title = local.title;
	params.fullscreen = local.fullscreen;
	params.width = local.width;
	params.height = local.height;
	params.resizable = local.resizable;
	platform->window = glfw_window_create(&params);
	if(NULL == platform->window)
	{
		glfwTerminate();
		free(platform->ring_storage);
		free(platform);
		return WINDOW_LAYER_EXCEPTION;
	}

	platform->config = local;
	glfw_event_ring_init(&platform->ring, platform->ring_storage, capacity);
	glfw_input_attach(&platform->input, platform->window, &platform->ring);

	/* First poll must deliver SURFACE_CREATED with the drawable size. */
	memset(&created, 0, sizeof(created));
	created.timestamp_ns = abyssal_platform_glfw_now_ns();
	created.type = ABYSSAL_EV_SURFACE_CREATED;
	glfwGetFramebufferSize(platform->window, &fb_w, &fb_h);
	created.data.surface.width_px = (0 > fb_w) ? 0u : (uint32_t)fb_w;
	created.data.surface.height_px = (0 > fb_h) ? 0u : (uint32_t)fb_h;
	platform->input.width_px = created.data.surface.width_px;
	platform->input.height_px = created.data.surface.height_px;
	(void)glfw_event_ring_push(&platform->ring, &created);

	*out = platform;
	return RETURN_SUCCESS;
}

void abyssal_platform_glfw_shutdown(abyssal_platform_glfw* platform)
{
	if(NULL == platform)
		return;
	glfw_window_destroy(platform->window);
	platform->window = NULL;
	glfwTerminate();
	free(platform->ring_storage);
	platform->ring_storage = NULL;
	free(platform);
}

/**
 * @brief   host.thread_id: identifier of the calling OS thread.
 *
 * @par Français
 *          host.thread_id : identifiant du thread OS appelant.
 */
static uint64_t current_thread_id(void* user)
{
	(void)user;
#ifdef _WIN32
	return (uint64_t)GetCurrentThreadId();
#else
	return (uint64_t)(uintptr_t)pthread_self();
#endif
}

void abyssal_platform_glfw_fill_host(abyssal_platform_glfw* platform, abyssal_engine_host* host)
{
	uint32_t count = 0;

	if(NULL == host)
		return;
	memset(host, 0, sizeof(*host));
	if(NULL == platform)
		return;
	host->user = platform;
	host->present = NULL;
	host->log = NULL;
	host->thread_id = current_thread_id;
	host->vk_instance_extensions = glfw_surface_instance_extensions(&count);
	host->vk_instance_extension_count = count;
	host->vk_create_surface = glfw_surface_create;
}

void abyssal_platform_glfw_poll_events(abyssal_platform_glfw* platform,
                                       abyssal_engine_event* events,
                                       uint32_t capacity,
                                       uint32_t* event_count)
{
	if(NULL != event_count)
		*event_count = 0;
	if(NULL == platform || NULL == events || NULL == event_count || 0u == capacity)
		return;

	glfwPollEvents();
	if(!platform->input.quit_pending && platform->ring.count < platform->ring.capacity)
		glfw_window_mode_apply(platform->window, &platform->window_mode,
		                       platform->config.width, platform->config.height);
	glfw_input_poll_gamepads(&platform->input);
	if(0u != platform->ring.dropped && !platform->overflow_warned)
	{
		fprintf(stderr, "abyssal_platform_glfw: event ring overflow (dropping newest events)\n");
		fflush(stderr);
		platform->overflow_warned = 1;
	}
	*event_count = glfw_input_drain(&platform->input, events, capacity);
}

void abyssal_platform_glfw_request_fullscreen_toggle(abyssal_platform_glfw* platform)
{
	if(NULL != platform)
		platform->window_mode.toggle_pending = 1;
}

int abyssal_platform_glfw_push_event(abyssal_platform_glfw* platform, const abyssal_engine_event* event)
{
	int rc;

	if(NULL == platform || NULL == event)
		return -1;
	rc = glfw_event_ring_push(&platform->ring, event);
	if(0 != rc && !platform->overflow_warned)
	{
		fprintf(stderr, "abyssal_platform_glfw: event ring overflow (dropping newest events)\n");
		fflush(stderr);
		platform->overflow_warned = 1;
	}
	return rc;
}

uint64_t abyssal_platform_glfw_now_ns(void)
{
	uint64_t value = glfwGetTimerValue();
	uint64_t freq = glfwGetTimerFrequency();
	uint64_t seconds;
	uint64_t rem;

	if(0ull == freq)
		return 0ull;
	seconds = value / freq;
	rem = value % freq;
	return seconds * 1000000000ull + (rem * 1000000000ull) / freq;
}

void abyssal_platform_glfw_get_drawable_size(const abyssal_platform_glfw* platform,
                                             uint32_t* width_px, uint32_t* height_px)
{
	int w = 0;
	int h = 0;

	if(NULL != width_px)
		*width_px = 0u;
	if(NULL != height_px)
		*height_px = 0u;
	if(NULL == platform || NULL == platform->window)
		return;
	glfwGetFramebufferSize(platform->window, &w, &h);
	if(NULL != width_px)
		*width_px = (0 > w) ? 0u : (uint32_t)w;
	if(NULL != height_px)
		*height_px = (0 > h) ? 0u : (uint32_t)h;
}

/**
 * @brief   Print one run summary line on stdout.
 *
 * @param[in] summary  Accumulated run stats.
 */
static void print_summary(const abyssal_platform_glfw_run_summary* summary)
{
	double avg_ms = 0.0;
	uint64_t normal = 0ull;

	if(NULL == summary)
		return;
	normal = (summary->frames > summary->surface_frames)
		? (summary->frames - summary->surface_frames)
		: 0ull;
	if(0ull != normal && 0ull != summary->normal_frame_ns)
		avg_ms = ((double)summary->normal_frame_ns / (double)normal) / 1.0e6;

	printf("Run summary: frames=%llu rendered=%llu skipped=%llu surface_frames=%llu steps=%llu "
		"steps_dropped=%llu events=%llu events_dropped=%llu pipeline_failures=%llu avg_frame_ms=%.3f "
		"status=%d (%s) quit=%d\n",
		(unsigned long long)summary->frames,
		(unsigned long long)summary->rendered,
		(unsigned long long)summary->skipped,
		(unsigned long long)summary->surface_frames,
		(unsigned long long)summary->steps,
		(unsigned long long)summary->steps_dropped,
		(unsigned long long)summary->events,
		(unsigned long long)summary->events_dropped,
		(unsigned long long)summary->pipeline_failures,
		avg_ms,
		(int)summary->status,
		abyssal_engine_status_string(summary->status),
		summary->quit_requested);
	fflush(stdout);
}

abyssal_engine_status abyssal_platform_glfw_run(abyssal_platform_glfw* platform,
                                                abyssal_engine* engine,
                                                const abyssal_platform_glfw_run_options* options,
                                                abyssal_platform_glfw_run_summary* summary)
{
	abyssal_platform_glfw_run_options opts;
	abyssal_platform_glfw_run_summary local;
	abyssal_platform_glfw_run_summary* sum;
	abyssal_engine_event events[256];
	uint64_t t_loop0;
	uint64_t frames = 0ull;
	uint32_t drops_base = 0u;

	memset(&opts, 0, sizeof(opts));
	if(NULL != options)
		opts = *options;

	memset(&local, 0, sizeof(local));
	local.status = RETURN_SUCCESS;
	sum = (NULL != summary) ? summary : &local;
	if(NULL != summary)
		*summary = local;

	if(NULL == platform || NULL == engine)
	{
		sum->status = NULL_POINTER_EXCEPTION;
		return sum->status;
	}

	if(NULL != platform->window)
	{
		glfwShowWindow(platform->window);
		glfwFocusWindow(platform->window);
		logGlfwWindowState("run-start", platform->window);
	}

	drops_base = platform->ring.dropped;
	t_loop0 = abyssal_platform_glfw_now_ns();

	for(;;)
	{
		uint32_t n = 0u;
		uint64_t t0;
		uint64_t t1;
		abyssal_engine_status status;
		abyssal_engine_frame_stats stats;

		if(0ull != opts.max_frames && frames >= opts.max_frames)
			break;

		if(0ull != opts.surface_cycle && 0ull < frames && 0ull == (frames % opts.surface_cycle))
		{
			abyssal_engine_event ev;
			uint32_t w = 0u;
			uint32_t h = 0u;

			memset(&ev, 0, sizeof(ev));
			ev.timestamp_ns = abyssal_platform_glfw_now_ns();
			ev.type = ABYSSAL_EV_SURFACE_DESTROYED;
			(void)abyssal_platform_glfw_push_event(platform, &ev);

			abyssal_platform_glfw_get_drawable_size(platform, &w, &h);
			memset(&ev, 0, sizeof(ev));
			ev.timestamp_ns = abyssal_platform_glfw_now_ns();
			ev.type = ABYSSAL_EV_SURFACE_CREATED;
			ev.data.surface.width_px = w;
			ev.data.surface.height_px = h;
			(void)abyssal_platform_glfw_push_event(platform, &ev);
		}

		if(opts.resize_test && NULL != platform->window && NULL == glfwGetWindowMonitor(platform->window))
		{
			if(30ull == frames)
				glfwSetWindowSize(platform->window, 960, 540);
			else if(60ull == frames)
				glfwSetWindowSize(platform->window, 1280, 720);
			else if(90ull == frames)
				glfwSetWindowSize(platform->window, 800, 600);
			else if(120ull == frames)
				glfwIconifyWindow(platform->window);
			else if(150ull == frames)
				glfwRestoreWindow(platform->window);
		}

		abyssal_platform_glfw_poll_events(platform, events, 256u, &n);
		memset(&stats, 0, sizeof(stats));
		t0 = abyssal_platform_glfw_now_ns();
		status = abyssal_engine_frame(engine, t0, events, n, &stats, sizeof(stats));
		t1 = abyssal_platform_glfw_now_ns();

		sum->frames += 1ull;
		sum->events += (uint64_t)n;
		if(ABYSSAL_FRAME_RENDERED != stats.skip_reason && ABYSSAL_FRAME_SKIP_ERROR != stats.skip_reason)
			sum->skipped += 1ull;
		if(RETURN_SUCCESS != stats.pipeline_failure)
		{
			// Deferred pipeline build failure: reported once, not a frame failure (see platform_glfw.h)
			// Échec de construction différé : signalé une fois, pas un échec de frame
			sum->pipeline_failures += 1ull;
			fprintf(stderr, "Warning: graphics pipeline 0x%016llx build failed: %s (the run continues)\n",
			        (unsigned long long)stats.failed_pipeline.id, abyssal_engine_status_string(stats.pipeline_failure));
			fflush(stderr);
		}
		sum->events_dropped += (uint64_t)stats.events_dropped;
		sum->steps += (uint64_t)stats.steps;
		sum->steps_dropped += (uint64_t)stats.steps_dropped;
		if(stats.rendered)
			sum->rendered += 1ull;
		if(stats.surface_changed)
			sum->surface_frames += 1ull;
		else
			sum->normal_frame_ns += (t1 - t0);

		if(RETURN_SUCCESS != status)
		{
			sum->status = status;
			fprintf(stderr, "Engine frame failed: %s\n", abyssal_engine_status_string(status));
			fflush(stderr);
			break;
		}
		if(stats.quit_requested)
		{
			sum->quit_requested = 1;
			break;
		}
		frames += 1ull;
	}

	sum->events_dropped += (uint64_t)(platform->ring.dropped - drops_base);
	sum->elapsed_ns = abyssal_platform_glfw_now_ns() - t_loop0;

	if(opts.print_summary)
		print_summary(sum);

	return sum->status;
}

abyssal_engine_status abyssal_platform_glfw_load_settings(const char* config_path,
                                                          int argc, char** argv,
                                                          abyssal_engine_settings* settings)
{
	cli_options_t options;
	const char* path = CONFIG_DEFAULT_PATH;
	char* resolved = NULL;
	int rc;

	if(NULL == settings)
		return NULL_POINTER_EXCEPTION;
	memset(&options, 0, sizeof(options));
	memset(settings, 0, sizeof(*settings));

	if(0 < argc && NULL != argv)
	{
		if(0 != cli_parse(argc, argv, &options, stderr))
			return INVALID_PARAMETER_EXCEPTION;
		if(options.help || options.list_gpus)
			return INVALID_PARAMETER_EXCEPTION;
	}

	/* cli --config (absolute) > config_path param > CONFIG_DEFAULT_PATH */
	if(NULL != options.config_path && '\0' != options.config_path[0])
	{
		resolved = cli_absolute_path(options.config_path);
		if(NULL == resolved)
			return RETURN_ERROR;
		path = resolved;
	}
	else if(NULL != config_path && '\0' != config_path[0])
		path = config_path;

	rc = load_settings(settings, path, &options);
	free(resolved);
	if(0 > rc)
		return RETURN_ERROR;
	return RETURN_SUCCESS;
}

void abyssal_platform_glfw_free_settings(abyssal_engine_settings* settings)
{
	if(NULL == settings)
		return;
	free_config(settings);
}

int abyssal_platform_glfw_print_gpus(FILE* out)
{
	abyssal_engine_gpu gpus[64];
	size_t count = 0;
	size_t i;
	size_t n;
	abyssal_engine_status status;

	if(NULL == out)
		out = stdout;

	status = abyssal_engine_list_gpus(gpus, sizeof(gpus[0]), 64u, &count);
	if(RETURN_SUCCESS != status)
		return 1;

	n = (count > 64u) ? 64u : count;
	for(i = 0; i < n; i++)
	{
		fprintf(out, "%u\t%04x\t%04x\t%s\n",
			(unsigned)i,
			gpus[i].vendor_id,
			gpus[i].device_id,
			gpus[i].name);
	}
	fflush(out);
	return 0;
}
