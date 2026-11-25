/**
 * @file    platform_glfw.h
 * @brief   Public API of the PC runtime (GLFW + Vulkan surface).
 *
 * @details Library libabyssal_platform_glfw, installed as
 *          <prefix>/include/abyssal_platform_glfw/platform_glfw.h. Depends on
 *          libabyssal_engine (engine.h types and return codes), GLFW and
 *          Vulkan. Every GLFW call of the project lives under platform/glfw.
 *
 *          The platform owns the window, the Vulkan surface creation (host
 *          callback), the event loop, the monotonic clock, the INI file and
 *          the command line of docs/engine-contract.md. It contains no
 *          gameplay and no rendering.
 *
 *          Typical use (the loop belongs to the platform, not the engine):
 *
 *            abyssal_platform_glfw_init(&pcfg, &platform);
 *            abyssal_platform_glfw_fill_host(platform, &host);
 *            req = abyssal_engine_query_memory(&ecfg);
 *            memory.base = malloc(req.size); memory.size = req.size;
 *            abyssal_engine_create(&host, &ecfg, &memory, &engine);
 *            abyssal_platform_glfw_run(platform, engine, &run, &summary);
 *              // = do { poll_events; abyssal_engine_frame(now_ns) } until quit
 *            abyssal_engine_destroy(engine);            // before the window goes
 *            abyssal_platform_glfw_shutdown(platform);  // glfwDestroyWindow + glfwTerminate
 *            free(memory.base);
 *
 *          The first poll returns ABYSSAL_EV_SURFACE_CREATED (window created
 *          by init). No present call after the frame: the engine presents.
 *
 * @par Français
 *          API publique du runtime PC (GLFW) : fenêtre, surface Vulkan via
 *          callback, boucle, horloge monotone, INI et ligne de commande.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ABYSSAL_PLATFORM_GLFW_H_
#define _INC_ABYSSAL_PLATFORM_GLFW_H_

#include <stdint.h>
#include <stdio.h>

/* In-tree: -I engine/src -I engine/src/api; installed: -I <prefix>/include/abyssal_engine */
#include "engine.h"

#ifdef __cplusplus
extern "C"
{
#endif

typedef struct abyssal_platform_glfw abyssal_platform_glfw;  /**< Opaque: GLFWwindow*, event ring, pads. */

typedef struct abyssal_platform_glfw_config
{
	const char* title;        /**< Window title; NULL = "Abyssal". */
	int fullscreen;           /**< 1 = primary monitor video mode (default, historical behaviour), 0 = window. */
	uint32_t width, height;   /**< Window size when !fullscreen; 0 = 1280x720. */
	int resizable;            /**< Window resizable (windowed only). */
	uint32_t event_capacity;  /**< Internal event ring; 0 = 1024. Overflow: newest dropped + one warning. */
} abyssal_platform_glfw_config;

/** Defaults above (fullscreen = 1). */
void abyssal_platform_glfw_config_init(abyssal_platform_glfw_config* config);

/** glfwInit, window, callbacks; queues SURFACE_CREATED. Allocates once.
 *  Errors: NULL_POINTER_EXCEPTION, WINDOW_LAYER_EXCEPTION, MEMORY_ALLOCATION_EXCEPTION. */
abyssal_engine_status abyssal_platform_glfw_init(const abyssal_platform_glfw_config* config,
                                                 abyssal_platform_glfw** out);

/** glfwDestroyWindow + glfwTerminate + free. Call after abyssal_engine_destroy. NULL = no-op. */
void abyssal_platform_glfw_shutdown(abyssal_platform_glfw* platform);

/** user = platform, vk_instance_extensions = glfwGetRequiredInstanceExtensions,
 *  vk_create_surface = glfwCreateWindowSurface wrapper, present/log/read_file = NULL. */
void abyssal_platform_glfw_fill_host(abyssal_platform_glfw* platform, abyssal_engine_host* host);

/** glfwPollEvents + gamepad polling, then move up to capacity queued events
 *  into events (leftovers stay queued). Window close -> ABYSSAL_EV_QUIT;
 *  framebuffer size -> SURFACE_RESIZED (0x0 when iconified). No allocation. */
void abyssal_platform_glfw_poll_events(abyssal_platform_glfw* platform,
                                       abyssal_engine_event* events,
                                       uint32_t capacity,
                                       uint32_t* event_count);

/** Queue an event as if it came from the window (debug/test hooks, e.g.
 *  surface cycling). 0 = queued, -1 = ring full (dropped). */
int abyssal_platform_glfw_push_event(abyssal_platform_glfw* platform, const abyssal_engine_event* event);

/** Monotonic ns (glfwGetTimerValue / glfwGetTimerFrequency). Valid after init. */
uint64_t abyssal_platform_glfw_now_ns(void);

/** Framebuffer size in pixels (glfwGetFramebufferSize). */
void abyssal_platform_glfw_get_drawable_size(const abyssal_platform_glfw* platform,
                                             uint32_t* width_px, uint32_t* height_px);

/* ------------------------------------------------------------------ */
/* Main loop (owned by the platform)                                    */
/* ------------------------------------------------------------------ */

typedef struct abyssal_platform_glfw_run_options
{
	uint64_t max_frames;      /**< Stop after N frames (0 = until quit). */
	uint64_t surface_cycle;   /**< Debug: every N frames send SURFACE_DESTROYED then SURFACE_CREATED (0 = off). */
	int resize_test;          /**< Debug: resize the window on a fixed schedule (windowed only). */
	int print_summary;        /**< Print the run summary on stdout at the end. */
} abyssal_platform_glfw_run_options;

typedef struct abyssal_platform_glfw_run_summary
{
	uint64_t frames;           /**< abyssal_engine_frame calls. */
	uint64_t rendered;         /**< Frames with stats.rendered. */
	uint64_t surface_frames;   /**< Frames with stats.surface_changed (excluded from perf). */
	uint64_t steps;            /**< Total simulation steps. */
	uint64_t steps_dropped;    /**< Total steps dropped by the clamp. */
	uint64_t events;           /**< Total events delivered. */
	uint64_t events_dropped;   /**< Platform ring + engine queue drops. */
	uint64_t elapsed_ns;       /**< Wall time of the loop. */
	uint64_t normal_frame_ns;  /**< Sum of frame call durations, surface frames excluded. */
	abyssal_engine_status status; /**< First failing frame status (RETURN_SUCCESS otherwise). */
	int quit_requested;        /**< Loop ended on stats.quit_requested. */
} abyssal_platform_glfw_run_summary;

/** poll_events -> abyssal_engine_frame(now_ns) until quit / max_frames / error.
 *  Returns summary->status. summary may be NULL. */
abyssal_engine_status abyssal_platform_glfw_run(abyssal_platform_glfw* platform,
                                                abyssal_engine* engine,
                                                const abyssal_platform_glfw_run_options* options,
                                                abyssal_platform_glfw_run_summary* summary);

/* ------------------------------------------------------------------ */
/* PC runtime contract (docs/engine-contract.md): INI, CLI, --list-gpus */
/* ------------------------------------------------------------------ */

/** defaults < config file (NULL = "etc/config.ini") < argv overrides
 *  (argv[0] skipped; argv may be NULL). --help and --list-gpus in argv are
 *  refused (INVALID_PARAMETER_EXCEPTION), as is any unknown option. Strings of
 *  settings are malloc'd: free them with abyssal_platform_glfw_free_settings. */
abyssal_engine_status abyssal_platform_glfw_load_settings(const char* config_path,
                                                          int argc, char** argv,
                                                          abyssal_engine_settings* settings);

void abyssal_platform_glfw_free_settings(abyssal_engine_settings* settings);

/** `--list-gpus` output (`<index>\t<vendor>\t<device>\t<name>` lines) built on
 *  abyssal_engine_list_gpus. Returns 0 / 1 (process exit code). */
int abyssal_platform_glfw_print_gpus(FILE* out);

/** Whole bin/main.exe behaviour (old abyssal_engine_main): CLI, --help,
 *  --list-gpus, chdir <game>/, settings, window, loop, teardown.
 *  Exit codes 0 / 1 / 2 (contract §4). Platform options on top of the
 *  contract: --max-frames N, --windowed, --resizable, --surface-cycle N,
 *  --resize-test, --stats. */
int abyssal_platform_glfw_main(int argc, char** argv);

#ifdef __cplusplus
}
#endif

#endif /* _INC_ABYSSAL_PLATFORM_GLFW_H_ */
