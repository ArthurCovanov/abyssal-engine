/*
 * STATUS: historical design draft (stage B1). Not built.
 * Superseded by docs/architecture.md and engine/src/api/engine.h (API v3).
 * Known differences from the code as implemented:
 *   - API version is 3 (this draft is 2 where versioned).
 *   - resources_dir removed; config.shaders (SPIR-V blobs) added.
 *   - host.read_file removed; engine does no file IO (host loads shaders).
 *   - create copies shader words into the memory block; pipeline at first
 *     ABYSSAL_EV_SURFACE_CREATED; GRAPHICS_SHADER_EXCEPTION on bad SPIR-V.
 *   - Shaders owned by apps/platform demo (build-time .spv); engine owns pipeline.
 *   - Public header: engine/src/api/engine.h -> abyssal_engine/engine.h.
 *   - Android host is Vulkan (not EGL), same engine.h API.
 *   - memory/arena (not memory_layout); input state in simulation/sim_state.
 * See docs/architecture.md, docs/engine-contract.md §8, docs/CONVENTIONS.md.
 */

/**
 * @file    platform_glfw.h
 * @brief   DRAFT (phase B1, not built) — public API of the PC runtime (GLFW).
 *
 * @details Target: platform/glfw/src/api/platform_glfw.{c,h}, library
 *          libabyssal_platform_glfw, installed as
 *          <prefix>/include/abyssal_platform_glfw/platform_glfw.h.
 *          Depends on libabyssal_engine (engine.h types and return codes),
 *          GLFW and Vulkan. Every GLFW call of the project lives under
 *          platform/glfw/src.
 *
 *          Private files (B2):
 *            window/glfw_window.{c,h}   window creation/destruction, state logs (from window_layer.c)
 *            window/glfw_surface.c      vk_create_surface callback (glfwCreateWindowSurface)
 *            input/glfw_input.{c,h}     GLFW callbacks -> abyssal_engine_event ring, key -> HID table,
 *                                       gamepad polling (glfwGetGamepadState diffs)
 *            config/config.{c,h}, config/cli.{c,h}   moved unchanged from engine/src/config
 *            runtime/glfw_main.c        abyssal_platform_glfw_main (bin/main.exe behaviour)
 *
 *          Typical loop (owned by the application):
 *
 *            abyssal_platform_glfw_init(&pcfg, &platform);
 *            abyssal_platform_glfw_fill_host(platform, &host);
 *            req = abyssal_engine_query_memory(&ecfg);
 *            memory.base = malloc(req.size); memory.size = req.size;  // alignment <= alignof(max_align_t)
 *            abyssal_engine_create(&host, &ecfg, &memory, &engine);
 *            do {
 *                abyssal_platform_glfw_poll_events(platform, events, CAP, &count);
 *                status = abyssal_engine_frame(engine, abyssal_platform_glfw_now_ns(),
 *                                              events, count, &stats);
 *            } while(RETURN_SUCCESS == status && !stats.quit_requested);
 *            abyssal_engine_destroy(engine);          // before the window goes
 *            abyssal_platform_glfw_shutdown(platform);  // glfwDestroyWindow + glfwTerminate
 *
 *          The first poll returns ABYSSAL_EV_SURFACE_CREATED (window created
 *          by init). No present call after the frame: the engine presents.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ABYSSAL_PLATFORM_GLFW_H_
#define _INC_ABYSSAL_PLATFORM_GLFW_H_

#include <stdint.h>
#include <stdio.h>

#include "api/engine.h"   /* installed: <abyssal_engine/engine.h> */

#ifdef __cplusplus
extern "C"
{
#endif

typedef struct abyssal_platform_glfw abyssal_platform_glfw;  /**< Opaque: GLFWwindow*, event ring, pads. */

typedef struct abyssal_platform_glfw_config
{
	const char* title;        /**< Window title; NULL = "Abyssal". */
	int fullscreen;           /**< 1 = primary monitor video mode (current behaviour), 0 = window. */
	uint32_t width, height;   /**< Window size when !fullscreen; 0 = 1280x720. */
	int resizable;            /**< Window resizable (needed by the resize test). */
	uint32_t event_capacity;  /**< Internal event ring; 0 = 1024. Overflow: newest dropped + one warning. */
} abyssal_platform_glfw_config;

void abyssal_platform_glfw_config_init(abyssal_platform_glfw_config* config);

/** glfwInit, window, callbacks; queues SURFACE_CREATED. Allocates once.
 *  Errors: WINDOW_LAYER_EXCEPTION, MEMORY_ALLOCATION_EXCEPTION. */
abyssal_engine_status abyssal_platform_glfw_init(const abyssal_platform_glfw_config* config,
                                                 abyssal_platform_glfw** out);

/** glfwDestroyWindow + glfwTerminate + free. Call after abyssal_engine_destroy. */
void abyssal_platform_glfw_shutdown(abyssal_platform_glfw* platform);

/** user = platform, vk_instance_extensions = glfwGetRequiredInstanceExtensions,
 *  vk_create_surface = glfwCreateWindowSurface wrapper, present/log/read_file = NULL. */
void abyssal_platform_glfw_fill_host(abyssal_platform_glfw* platform, abyssal_engine_host* host);

/** glfwPollEvents, then move up to capacity queued events into events
 *  (leftovers stay queued). Window close -> ABYSSAL_EV_QUIT; framebuffer
 *  size -> SURFACE_RESIZED (0x0 when iconified). No allocation. */
void abyssal_platform_glfw_poll_events(abyssal_platform_glfw* platform,
                                       abyssal_engine_event* events,
                                       uint32_t capacity,
                                       uint32_t* event_count);

/** Monotonic ns (glfwGetTimerValue / glfwGetTimerFrequency). After init. */
uint64_t abyssal_platform_glfw_now_ns(void);

/** Framebuffer size in pixels (glfwGetFramebufferSize). */
void abyssal_platform_glfw_get_drawable_size(const abyssal_platform_glfw* platform,
                                             uint32_t* width_px, uint32_t* height_px);

/* ------------------------------------------------------------------ */
/* PC runtime contract (docs/engine-contract.md): INI, CLI, --list-gpus */
/* ------------------------------------------------------------------ */

/** defaults < config file < argv overrides (argv may be NULL). --help and
 *  --list-gpus in argv are refused (INVALID_PARAMETER_EXCEPTION), as today
 *  in abyssal_engine_create. Strings of settings are malloc'd: free them
 *  with abyssal_platform_glfw_free_settings. */
abyssal_engine_status abyssal_platform_glfw_load_settings(const char* config_path,
                                                          int argc, char** argv,
                                                          abyssal_engine_settings* settings);

void abyssal_platform_glfw_free_settings(abyssal_engine_settings* settings);

/** `--list-gpus` output (TAB lines) built on abyssal_engine_list_gpus. 0 / 1. */
int abyssal_platform_glfw_print_gpus(FILE* out);

/** Whole bin/main.exe behaviour (old abyssal_engine_main): CLI, --help,
 *  --list-gpus, chdir <game>/, settings, window, loop, teardown.
 *  Exit codes 0 / 1 / 2 (contract §4). Adds --max-frames N and --windowed. */
int abyssal_platform_glfw_main(int argc, char** argv);

#ifdef __cplusplus
}
#endif

#endif /* _INC_ABYSSAL_PLATFORM_GLFW_H_ */
