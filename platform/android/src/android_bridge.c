/**
 * @file    android_bridge.c
 * @brief   Android runtime: android_main, lifecycle -> engine events, frame loop.
 *
 * @details Android counterpart of platform/glfw (platform_glfw.c + glfw_main.c),
 *          driving the SAME engine through the SAME public API (engine.h):
 *
 *          - GameActivity (androidx.games:games-activity, native_app_glue)
 *            runs android_main on its own native thread; that thread is the
 *            only engine thread (create, every frame, destroy).
 *          - Engine (API v10, engine-driven mode): created once at start (CPU
 *            only) with the APPLICATION's callbacks: the bridge calls the
 *            application symbol abyssal_android_app (android_app.h, Q11 of
 *            DESIGN-0003) and passes the callbacks as config.app; the
 *            application's init (inside create) reads its shaders from the APK
 *            assets and creates its pipeline, update runs per fixed step,
 *            render records its passes, shutdown runs inside destroy. The
 *            engine is destroyed when android_main returns. Pause/resume and
 *            window loss never destroy it.
 *          - Surface lifecycle (pixel sizes from ANativeWindow):
 *              APP_CMD_INIT_WINDOW  -> ABYSSAL_EV_SURFACE_CREATED
 *              APP_CMD_TERM_WINDOW  -> ABYSSAL_EV_SURFACE_DESTROYED, delivered
 *                                      at once by abyssal_engine_handle_events
 *                                      (outside a frame, no rendering) so the
 *                                      engine releases the VkSurfaceKHR /
 *                                      swapchain while the ANativeWindow still
 *                                      exists
 *              WINDOW_RESIZED / CONTENT_RECT_CHANGED / CONFIG_CHANGED, and a
 *              per-frame size check -> ABYSSAL_EV_SURFACE_RESIZED
 *          - Frame loop owned by the platform: ALooper_pollOnce (non blocking
 *            while resumed with a window, blocking otherwise), input from
 *            GameActivity mapped by android_input.c, now_ns from
 *            clock_gettime(CLOCK_MONOTONIC), one abyssal_engine_frame per
 *            iteration. The engine presents (vkQueuePresentKHR); there is no
 *            EGL and host.present is NULL.
 *          - EV_QUIT (back key) or abyssal_engine_request_quit from the
 *            application -> stats.quit_requested -> GameActivity_finish.
 *          - Frame status: a non-success frame finishes the activity; a
 *            pipeline whose deferred build fails is reported once in
 *            stats.pipeline_failure (frame status RETURN_SUCCESS) and only
 *            logged, like abyssal_platform_glfw_run on PC.
 *          - host.thread_id = gettid() (engine debug thread check).
 *
 * @par Français
 *          Runtime Android : android_main, cycle de vie de la surface converti
 *          en événements moteur, boucle de frames possédée par la plateforme.
 *
 * @note    Abyssal Engine
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <android/input.h>
#include <android/log.h>
#include <android/looper.h>

#include <game-activity/GameActivity.h>
#include <game-activity/native_app_glue/android_native_app_glue.h>

#include "engine.h"
#include "android_app.h"
#include "android_assets.h"
#include "android_input.h"
#include "android_stdio.h"
#include "android_surface.h"

#define BRIDGE_LOG_TAG "AbyssalAndroid"
#define ENGINE_LOG_TAG "AbyssalEngine"

#define BRIDGE_LOGI(...) __android_log_print(ANDROID_LOG_INFO, BRIDGE_LOG_TAG, __VA_ARGS__)
#define BRIDGE_LOGW(...) __android_log_print(ANDROID_LOG_WARN, BRIDGE_LOG_TAG, __VA_ARGS__)
#define BRIDGE_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, BRIDGE_LOG_TAG, __VA_ARGS__)

/** Events gathered between two frames (surface + input). */
#define BRIDGE_EVENT_CAPACITY 256u

/** Log a stats line every N frames. */
#define BRIDGE_STATS_PERIOD 600u

/** Whole Android runtime state (heap block owned by android_main). */
typedef struct android_bridge
{
	struct android_app* app;
	abyssal_engine* engine;
	abyssal_engine_host host;
	abyssal_engine_app callbacks;     /**< Filled by the application (abyssal_android_app), passed as config.app. */
	android_surface surface;          /**< host.user: current ANativeWindow. */
	android_input_state input;
	abyssal_engine_event events[BRIDGE_EVENT_CAPACITY];
	uint32_t event_count;
	uint64_t events_dropped;
	uint32_t width_px;                /**< Last size sent to the engine. */
	uint32_t height_px;
	int resumed;
	int finishing;                    /**< GameActivity_finish already called. */
	uint64_t frames;
	uint64_t rendered;
	uint64_t surface_frames;
	uint64_t steps_dropped;
	uint64_t pipeline_failures;
} android_bridge;

/** Monotonic clock in nanoseconds (same clock for now_ns and event timestamps). */
static uint64_t bridge_now_ns(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

/** host.thread_id: the calling thread (the engine thread is the android_main thread). */
static uint64_t bridge_thread_id(void* user)
{
	(void)user;
	return (uint64_t)gettid();
}

/** host.log: engine diagnostics -> logcat. */
static void bridge_engine_log(void* user, abyssal_engine_log_level level, const char* message)
{
	int priority = ANDROID_LOG_INFO;

	(void)user;
	switch(level)
	{
	case ABYSSAL_LOG_DEBUG:   priority = ANDROID_LOG_DEBUG; break;
	case ABYSSAL_LOG_INFO:    priority = ANDROID_LOG_INFO;  break;
	case ABYSSAL_LOG_WARNING: priority = ANDROID_LOG_WARN;  break;
	case ABYSSAL_LOG_ERROR:   priority = ANDROID_LOG_ERROR; break;
	default: break;
	}
	__android_log_write(priority, ENGINE_LOG_TAG, (NULL != message) ? message : "(null)");
}

/** Queue one event for the next frame (dropped and counted when full). */
static void bridge_push(android_bridge* bridge, const abyssal_engine_event* event)
{
	if(bridge->event_count >= BRIDGE_EVENT_CAPACITY)
	{
		if(0u == bridge->events_dropped)
			BRIDGE_LOGW("event batch full, dropping events");
		bridge->events_dropped++;
		return;
	}
	bridge->events[bridge->event_count++] = *event;
}

static void bridge_push_surface(android_bridge* bridge, uint32_t type, uint32_t width_px, uint32_t height_px)
{
	abyssal_engine_event ev;

	memset(&ev, 0, sizeof(ev));
	ev.timestamp_ns = bridge_now_ns();
	ev.type = type;
	ev.data.surface.width_px = width_px;
	ev.data.surface.height_px = height_px;
	bridge_push(bridge, &ev);
}

/** Close the activity once (back key / engine quit / fatal error). */
static void bridge_finish(android_bridge* bridge, const char* reason)
{
	if(bridge->finishing)
		return;
	bridge->finishing = 1;
	BRIDGE_LOGI("finishing activity (%s)", reason);
	GameActivity_finish(bridge->app->activity);
}

/** Deliver the queued events and run one engine frame. */
static void bridge_frame(android_bridge* bridge)
{
	abyssal_engine_frame_stats stats;
	abyssal_engine_status status;
	const uint32_t count = bridge->event_count;

	if(NULL == bridge->engine)
	{
		bridge->event_count = 0u;
		return;
	}
	memset(&stats, 0, sizeof(stats));
	status = abyssal_engine_frame(bridge->engine, bridge_now_ns(), bridge->events, count, &stats, sizeof(stats));
	bridge->event_count = 0u;

	bridge->frames++;
	bridge->steps_dropped += stats.steps_dropped;
	if(stats.rendered)
		bridge->rendered++;
	if(stats.surface_changed)
	{
		bridge->surface_frames++;
		BRIDGE_LOGI("frame %llu: surface changed (has_surface=%u rendered=%u size=%ux%u)",
		            (unsigned long long)stats.frame_index, (unsigned)stats.has_surface,
		            (unsigned)stats.rendered, bridge->width_px, bridge->height_px);
	}
	if(RETURN_SUCCESS != stats.pipeline_failure)
	{
		// Deferred build failure: reported once, not a frame failure / échec différé : signalé une fois
		bridge->pipeline_failures++;
		BRIDGE_LOGW("graphics pipeline 0x%016llx build failed: %s (frames continue)",
		            (unsigned long long)stats.failed_pipeline.id, abyssal_engine_status_string(stats.pipeline_failure));
	}
	if(1u == bridge->rendered && stats.rendered)
		BRIDGE_LOGI("first frame rendered (frame %llu)", (unsigned long long)stats.frame_index);
	if(0u == (bridge->frames % BRIDGE_STATS_PERIOD))
		BRIDGE_LOGI("stats: frames=%llu rendered=%llu surface_frames=%llu steps_dropped=%llu events_dropped=%llu",
		            (unsigned long long)bridge->frames, (unsigned long long)bridge->rendered,
		            (unsigned long long)bridge->surface_frames, (unsigned long long)bridge->steps_dropped,
		            (unsigned long long)bridge->events_dropped);

	if(RETURN_SUCCESS != status)
	{
		const AbyssalReturnInfo info = abyssal_engine_last_error(bridge->engine);

		BRIDGE_LOGE("engine frame failed: %s (code %d at %s:%d)", abyssal_engine_status_string(status),
		            (int)info.code, (NULL != info.file) ? info.file : "?", (int)info.line);
		bridge_finish(bridge, "engine error");
		return;
	}
	if(stats.quit_requested)
		bridge_finish(bridge, "quit requested");
}

/** Deliver the queued events outside a frame (abyssal_engine_handle_events). */
static void bridge_handle_events(android_bridge* bridge)
{
	abyssal_engine_status status;
	const uint32_t count = bridge->event_count;

	bridge->event_count = 0u;
	if(NULL == bridge->engine)
		return;
	status = abyssal_engine_handle_events(bridge->engine, bridge->events, count);
	if(RETURN_SUCCESS != status)
		BRIDGE_LOGE("handle_events failed: %s", abyssal_engine_status_string(status));
}

/** Send SURFACE_RESIZED when the window size differs from the last one sent. */
static void bridge_check_size(android_bridge* bridge)
{
	uint32_t w = 0u;
	uint32_t h = 0u;

	if(NULL == bridge->surface.window)
		return;
	android_surface_size(&bridge->surface, &w, &h);
	if(w == bridge->width_px && h == bridge->height_px)
		return;
	BRIDGE_LOGI("surface resized %ux%u -> %ux%u", bridge->width_px, bridge->height_px, w, h);
	bridge->width_px = w;
	bridge->height_px = h;
	bridge_push_surface(bridge, ABYSSAL_EV_SURFACE_RESIZED, w, h);
}

/** native_app_glue command handler (runs on the android_main thread). */
static void bridge_on_cmd(struct android_app* app, int32_t cmd)
{
	android_bridge* bridge = (android_bridge*)app->userData;

	if(NULL == bridge)
		return;
	switch(cmd)
	{
	case APP_CMD_INIT_WINDOW:
		bridge->surface.window = app->window;
		android_surface_size(&bridge->surface, &bridge->width_px, &bridge->height_px);
		BRIDGE_LOGI("APP_CMD_INIT_WINDOW -> SURFACE_CREATED %ux%u", bridge->width_px, bridge->height_px);
		bridge_push_surface(bridge, ABYSSAL_EV_SURFACE_CREATED, bridge->width_px, bridge->height_px);
		break;

	case APP_CMD_TERM_WINDOW:
		/* The window dies when this handler returns: the engine must release
		 * its Vulkan surface now, so deliver the queued events and
		 * SURFACE_DESTROYED immediately, without a frame (handle_events: no
		 * step, no rendering; inputs stay pending for the next step). */
		BRIDGE_LOGI("APP_CMD_TERM_WINDOW -> SURFACE_DESTROYED (handle_events)");
		bridge->width_px = 0u;
		bridge->height_px = 0u;
		bridge_push_surface(bridge, ABYSSAL_EV_SURFACE_DESTROYED, 0u, 0u);
		bridge_handle_events(bridge);
		bridge->surface.window = NULL;
		break;

	case APP_CMD_WINDOW_RESIZED:
	case APP_CMD_CONTENT_RECT_CHANGED:
	case APP_CMD_CONFIG_CHANGED:
		bridge_check_size(bridge);
		break;

	case APP_CMD_RESUME:
		BRIDGE_LOGI("APP_CMD_RESUME");
		bridge->resumed = 1;
		break;

	case APP_CMD_PAUSE:
		BRIDGE_LOGI("APP_CMD_PAUSE (frames stop, engine kept)");
		bridge->resumed = 0;
		break;

	case APP_CMD_START:
		BRIDGE_LOGI("APP_CMD_START");
		break;

	case APP_CMD_STOP:
		BRIDGE_LOGI("APP_CMD_STOP");
		break;

	case APP_CMD_DESTROY:
		BRIDGE_LOGI("APP_CMD_DESTROY");
		break;

	default:
		break;
	}
}

/** Accept every pointer device (touch screen, mouse, stylus), not only touch. */
static bool bridge_motion_filter(const GameActivityMotionEvent* event)
{
	return 0 != (event->source & AINPUT_SOURCE_CLASS_POINTER);
}

/** Map the GameActivity input buffered since the last frame. */
static void bridge_process_input(android_bridge* bridge)
{
	struct android_input_buffer* buffer = android_app_swap_input_buffers(bridge->app);
	const uint64_t now = bridge_now_ns();
	uint64_t i;

	if(NULL == buffer)
		return;

	for(i = 0u; i < buffer->motionEventsCount; i++)
	{
		const GameActivityMotionEvent* motion = &buffer->motionEvents[i];
		android_input_pointer pointers[GAMEACTIVITY_MAX_NUM_POINTERS_IN_MOTION_EVENT];
		uint32_t count = motion->pointerCount;
		uint32_t p;

		if(count > GAMEACTIVITY_MAX_NUM_POINTERS_IN_MOTION_EVENT)
			count = GAMEACTIVITY_MAX_NUM_POINTERS_IN_MOTION_EVENT;
		for(p = 0u; p < count; p++)
		{
			/* Same as GameActivityPointerAxes_getX/Y (inline C++ helpers) */
			pointers[p].id = motion->pointers[p].id;
			pointers[p].x = motion->pointers[p].axisValues[AMOTION_EVENT_AXIS_X];
			pointers[p].y = motion->pointers[p].axisValues[AMOTION_EVENT_AXIS_Y];
		}
		if(BRIDGE_EVENT_CAPACITY - bridge->event_count < 2u)
		{
			bridge->events_dropped++;
			continue;
		}
		bridge->event_count += android_input_map_motion(&bridge->input, motion->action, motion->source,
		                                                pointers, count, now,
		                                                &bridge->events[bridge->event_count],
		                                                BRIDGE_EVENT_CAPACITY - bridge->event_count);
	}
	android_app_clear_motion_events(buffer);

	for(i = 0u; i < buffer->keyEventsCount; i++)
	{
		const GameActivityKeyEvent* key = &buffer->keyEvents[i];

		if(BRIDGE_EVENT_CAPACITY - bridge->event_count < 2u)
		{
			bridge->events_dropped++;
			continue;
		}
		bridge->event_count += android_input_map_key(&bridge->input, key->action, key->keyCode, key->metaState,
		                                             key->repeatCount, key->source, now,
		                                             &bridge->events[bridge->event_count],
		                                             BRIDGE_EVENT_CAPACITY - bridge->event_count);
	}
	android_app_clear_key_events(buffer);
}

/** Get the application callbacks and create the engine with them (CPU only, default host allocator). */
static abyssal_engine_status bridge_create_engine(android_bridge* bridge)
{
	/* Local buffer: abyssal_engine_create copies the config strings. */
	char version[] = "android";
	abyssal_engine_config config;
	abyssal_android_context context;
	abyssal_engine_status status;
	uint32_t ext_count = 0u;

	abyssal_engine_config_init(&config);
	config.settings.version = version;

	/* The application (abyssal_android_app, android_app.h) owns its scene: its init,
	 * called inside create, reads its shaders from the APK assets and creates its
	 * pipeline. config.allocator stays zero: the engine default host allocator. */
	memset(&context, 0, sizeof(context));
	context.assets = bridge->app->activity->assetManager;
	status = abyssal_android_app(&context, &bridge->callbacks);
	if(RETURN_SUCCESS != status)
	{
		BRIDGE_LOGE("abyssal_android_app failed: %s", abyssal_engine_status_string(status));
		return status;
	}
	config.app = &bridge->callbacks;
	/* Asset layer (engine API v15) on the APK assets: abyssal_engine_load_asset paths are asset paths */
	android_assets_file_source(bridge->app->activity->assetManager, &config.assets.source);

	memset(&bridge->host, 0, sizeof(bridge->host));
	bridge->host.user = &bridge->surface;
	bridge->host.present = NULL;  /* Vulkan: the engine presents (vkQueuePresentKHR) */
	bridge->host.log = bridge_engine_log;
	bridge->host.vk_instance_extensions = android_surface_instance_extensions(&ext_count);
	bridge->host.vk_instance_extension_count = ext_count;
	bridge->host.vk_create_surface = android_surface_create;
	bridge->host.thread_id = bridge_thread_id;

	status = abyssal_engine_create(&bridge->host, &config, &bridge->engine);
	if(RETURN_SUCCESS != status)
	{
		BRIDGE_LOGE("abyssal_engine_create failed: %s", abyssal_engine_status_string(status));
		bridge->engine = NULL;
		return status;
	}
	BRIDGE_LOGI("engine %s created (API v%d)", abyssal_engine_version(), ABYSSAL_ENGINE_API_VERSION);
	return RETURN_SUCCESS;
}

static void bridge_destroy_engine(android_bridge* bridge)
{
	if(NULL != bridge->engine)
	{
		abyssal_engine_destroy(bridge->engine);
		bridge->engine = NULL;
		BRIDGE_LOGI("engine destroyed (frames=%llu rendered=%llu surface_frames=%llu)",
		            (unsigned long long)bridge->frames, (unsigned long long)bridge->rendered,
		            (unsigned long long)bridge->surface_frames);
	}
}

/** True when frames must run: resumed with a window and a live engine. */
static int bridge_active(const android_bridge* bridge)
{
	return bridge->resumed && NULL != bridge->surface.window && NULL != bridge->engine && !bridge->finishing;
}

/** Allocation failure of the bridge: finish the activity and let the glue run
 * until it asks android_main to return (no engine, no frame). */
static void bridge_drain_until_destroyed(struct android_app* app)
{
	GameActivity_finish(app->activity);
	while(!app->destroyRequested)
	{
		struct android_poll_source* source = NULL;

		if(ALOOPER_POLL_ERROR == ALooper_pollOnce(-1, NULL, NULL, (void**)&source))
			break;
		if(NULL != source)
			source->process(app, source);
	}
}

/** Body of android_main on a zero-initialised bridge. */
static void bridge_run(android_bridge* bridge, struct android_app* app)
{
	bridge->app = app;
	android_input_init(&bridge->input);
	app->userData = bridge;
	app->onAppCmd = bridge_on_cmd;
	android_app_set_motion_event_filter(app, bridge_motion_filter);

	BRIDGE_LOGI("android_main: start");
	if(RETURN_SUCCESS != bridge_create_engine(bridge))
		bridge_finish(bridge, "engine creation failed");

	while(!app->destroyRequested)
	{
		struct android_poll_source* source = NULL;
		const int timeout = (bridge_active(bridge) || 0u != bridge->event_count) ? 0 : -1;
		const int result = ALooper_pollOnce(timeout, NULL, NULL, (void**)&source);

		if(ALOOPER_POLL_ERROR == result)
		{
			BRIDGE_LOGE("ALooper_pollOnce error");
			break;
		}
		if(NULL != source)
			source->process(app, source);
		if(0 <= result || ALOOPER_POLL_CALLBACK == result)
			continue;  /* drain the queue before the frame */

		if(NULL != bridge->engine && NULL != bridge->surface.window)
		{
			bridge_process_input(bridge);
			bridge_check_size(bridge);
		}
		if(bridge_active(bridge) || 0u != bridge->event_count)
			bridge_frame(bridge);
	}

	/* Window normally gone already (TERM_WINDOW released the surface) */
	if(NULL != bridge->surface.window)
	{
		bridge_push_surface(bridge, ABYSSAL_EV_SURFACE_DESTROYED, 0u, 0u);
		bridge_frame(bridge);
		bridge->surface.window = NULL;
	}
	bridge_destroy_engine(bridge);
	app->userData = NULL;
	BRIDGE_LOGI("android_main: end");
}

void android_main(struct android_app* app)
{
	/* Heap block, not a static: too big for comfort on the glue thread stack,
	 * and no state survives android_main (one bridge per activity run). */
	android_bridge* bridge;

	(void)android_stdio_redirect();
	bridge = calloc(1u, sizeof(*bridge));
	if(NULL == bridge)
	{
		BRIDGE_LOGE("android_main: out of memory (bridge, %zu bytes)", sizeof(android_bridge));
		bridge_drain_until_destroyed(app);
		return;
	}
	bridge_run(bridge, app);
	free(bridge);
}
