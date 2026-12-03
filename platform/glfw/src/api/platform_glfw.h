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
 *          callback), the event loop, the monotonic clock, the INI file,
 *          the command line of docs/engine-contract.md and the file reads
 *          (the engine does no file IO). It contains no gameplay and no
 *          rendering. The application owns its simulation, its shader code,
 *          its pipelines and its draw commands (engine API v10: the engine
 *          draws nothing by itself).
 *
 *          Engine-driven mode (the usual executable): the application gives
 *          its callbacks (abyssal_engine_app: init / update / render /
 *          shutdown) to abyssal_platform_glfw_run_app, which owns the whole
 *          process: command line, settings, window, engine, OS loop:
 *
 *            int main(int argc, char** argv)
 *            { return abyssal_platform_glfw_run_app(argc, argv, &desc, &app); }
 *
 *          Lower-level use (the OS loop still belongs to the platform):
 *
 *            abyssal_platform_glfw_init(&pcfg, &platform);
 *            abyssal_platform_glfw_fill_host(platform, &host);
 *            ecfg.app = &app;                              // callbacks (or NULL)
 *            abyssal_engine_create(&host, &ecfg, &engine); // app.init creates its pipelines
 *            abyssal_platform_glfw_run(platform, engine, &run, &summary);
 *              // = do { poll_events; abyssal_engine_frame(now_ns) } until quit
 *            abyssal_engine_destroy(engine);            // before the window goes
 *            abyssal_platform_glfw_shutdown(platform);  // glfwDestroyWindow + glfwTerminate
 *
 *          An application-driven host calls poll_events and the frame
 *          primitives (abyssal_engine_frame_begin ... frame_end) itself
 *          instead of abyssal_platform_glfw_run.
 *
 *          The first poll returns ABYSSAL_EV_SURFACE_CREATED (window created
 *          by init). No present call after the frame: the engine presents.
 *          Every function here runs on the thread that called init (GLFW main
 *          thread), which is also the engine thread.
 *
 * @par Français
 *          API publique du runtime PC (GLFW) : fenêtre, surface Vulkan via
 *          callback, boucle, horloge monotone, INI et ligne de commande ;
 *          abyssal_platform_glfw_run_app lance une application décrite par
 *          ses callbacks (mode piloté par l'engine).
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
 *  vk_create_surface = glfwCreateWindowSurface wrapper, thread_id = the
 *  calling OS thread (GetCurrentThreadId / pthread_self, used by the engine
 *  debug thread check), present/log = NULL. */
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
/* Files and shaders (the engine does no file IO)                       */
/* ------------------------------------------------------------------ */

/** Read a whole file into a malloc'd buffer (aligned for uint32_t, so a
 *  SPIR-V file can be passed as is). path is relative to the current
 *  directory. Free with abyssal_platform_glfw_free_file.
 *  Errors: NULL_POINTER_EXCEPTION, FILE_NOT_FOUND_EXCEPTION (open/size/read),
 *  EMPTY_DATAS_EXCEPTION (empty file), MEMORY_ALLOCATION_EXCEPTION. */
abyssal_engine_status abyssal_platform_glfw_read_file(const char* path, void** data, size_t* size);

/** free() of a buffer returned by abyssal_platform_glfw_read_file. NULL = no-op. */
void abyssal_platform_glfw_free_file(void* data);

/** Fill out with the host file source of the PC platform for the engine asset
 *  layer (abyssal_engine_config.assets.source, engine API v15): read =
 *  abyssal_platform_glfw_read_file (paths relative to the current directory:
 *  the game directory under abyssal_platform_glfw_run_app; an empty file is
 *  EMPTY_DATAS_EXCEPTION), release = free. user is NULL (no state). */
void abyssal_platform_glfw_file_source(abyssal_engine_file_source* out);

/** One compiled SPIR-V file of the application and how the engine uses it. */
typedef struct abyssal_platform_glfw_shader_file
{
	abyssal_engine_shader_stage stage;  /**< Pipeline stage of the module. */
	const char* path;                   /**< SPIR-V file, relative to the current directory. */
	const char* entry_point;            /**< Entry point name (stored as is in the description). */
} abyssal_platform_glfw_shader_file;

/** Read count SPIR-V files into shaders[0..count-1] (stage and entry_point
 *  copied from files[i], code/size_bytes = the file read). All or none:
 *  on error the buffers already read are freed and shaders[] is zeroed.
 *  The description checks (stage, size, magic, entry point) are done by
 *  abyssal_engine_create_graphics_pipeline, which copies everything: call
 *  abyssal_platform_glfw_free_shaders right after it (typically in the
 *  application's init callback). entry_point strings are not copied: they
 *  must outlive the create call.
 *  Errors: NULL_POINTER_EXCEPTION (files/shaders NULL with count > 0, a NULL
 *  path), those of abyssal_platform_glfw_read_file. */
abyssal_engine_status abyssal_platform_glfw_load_shaders(const abyssal_platform_glfw_shader_file* files,
                                                         uint32_t count,
                                                         abyssal_engine_shader_desc* shaders);

/** Free the code buffers of abyssal_platform_glfw_load_shaders and zero
 *  shaders[0..count-1]. NULL = no-op. */
void abyssal_platform_glfw_free_shaders(abyssal_engine_shader_desc* shaders, uint32_t count);

/* ------------------------------------------------------------------ */
/* Audio device (OpenAL backend, Mission 0009)                        */
/* ------------------------------------------------------------------ */

/**
 * @brief   Opaque handle of the GLFW audio backend (device + stream thread).
 *
 * @details The host owns the audio device: this backend opens the default
 *          OpenAL device, runs one stream thread that pulls interleaved
 *          stereo S16 PCM from the engine software mixer
 *          (abyssal_engine_audio_render) and feeds it to OpenAL. When no
 *          device exists, or silent mode is requested, the mixer is still
 *          pumped in real time into a discarded scratch buffer: voices
 *          progress and end exactly as with a device, output silent, and no
 *          OpenAL call is ever made. The engine and the application never
 *          see the difference.
 *
 * @par Français
 *          Handle opaque du backend audio GLFW (périphérique OpenAL + thread
 *          de flux). L'hôte possède le périphérique audio : le backend ouvre
 *          le périphérique OpenAL par défaut, fait tourner un thread de flux
 *          qui tire du PCM stéréo S16 intercalé du mélangeur logiciel du
 *          moteur (abyssal_engine_audio_render) et l'alimente dans OpenAL.
 *          Sans périphérique (ou en mode silencieux) le mélangeur est
 *          néanmoins pompé en temps réel dans un tampon rejeté : les voix
 *          progressent et se terminent comme avec un périphérique, sortie
 *          silencieuse, aucun appel OpenAL. Le moteur et l'application n'en
 *          voient pas la différence.
 */
typedef struct abyssal_platform_glfw_audio abyssal_platform_glfw_audio; /**< Opaque. */

/** Configuration of the audio backend: fill with abyssal_platform_glfw_audio_config_init. */
typedef struct abyssal_platform_glfw_audio_config
{
    uint32_t sample_rate; /**< Output rate in Hz; 0 = 48000. */
    uint32_t max_voices;  /**< Voices live at once; 0 = engine default (32). */
    uint32_t buffer_frames; /**< Frames per OpenAL buffer; 0 = 1024. */
    uint32_t buffer_count;  /**< OpenAL buffers queued on the source; 0 = 4 (min 2). */
    int silent;           /**< 1 = never open a device (run the mixer silently). */
} abyssal_platform_glfw_audio_config;

/** Counters of the audio backend (filled by abyssal_platform_glfw_audio_get_stats). */
typedef struct abyssal_platform_glfw_audio_stats
{
    int device_open;          /**< 1 = an OpenAL device is open, 0 = silent. */
    char device_name[256];    /**< Name of the OpenAL device, "" when silent. */
    uint32_t sample_rate;     /**< Mixer rate in Hz. */
    uint64_t buffers_queued;  /**< OpenAL buffers queued on the source (prime + refills). */
    uint64_t buffers_processed; /**< OpenAL buffers consumed by the device. */
    uint64_t underruns;       /**< Source restarted after running out of queued buffers. */
    uint64_t frames_rendered; /**< Frames the backend asked the mixer to render. */
} abyssal_platform_glfw_audio_stats;

/** Fill config with the defaults (sample_rate 48000, max_voices engine
 *  default, buffer_frames 1024, buffer_count 4, silent 0). NULL = no-op. */
void abyssal_platform_glfw_audio_config_init(abyssal_platform_glfw_audio_config* config);

/**
 * @brief   Open the engine mixer and the default OpenAL device, then start
 *          the stream thread (engine thread).
 *
 * @details Errors of abyssal_engine_audio_open are returned as is. Unless
 *          silent, alcOpenDevice(NULL) is tried; any OpenAL setup failure is
 *          logged once on stderr ("Audio: no output device (<reason>):
 *          running silent") and the backend keeps running silent: RETURN_SUCCESS
 *          is returned in both the device and the silent mode, so the engine
 *          and the application never see the difference. The only failure is
 *          a stream thread that cannot start: AUDIO_INIT_EXCEPTION after
 *          closing everything that was opened.
 *
 * @par Français
 *          Ouvre le mélangeur du moteur et le périphérique OpenAL par défaut,
 *          puis lance le thread de flux (thread engine). Les erreurs de
 *          abyssal_engine_audio_open sont retournées telles quelles. Sauf
 *          mode silencieux, alcOpenDevice(NULL) est tenté ; tout échec de
 *          configuration OpenAL est journalisé une fois sur stderr et le
 *          backend continue silencieusement : RETURN_SUCCESS est retourné
 *          dans les deux modes, périphérique et silencieux, le moteur et
 *          l'application n'en voient pas la différence. Seul échec : le thread
 *          de flux ne peut pas démarrer -> AUDIO_INIT_EXCEPTION après avoir
 *          fermé tout ce qui a été ouvert.
 */
abyssal_engine_status abyssal_platform_glfw_audio_start(abyssal_engine* engine,
                                                        const abyssal_platform_glfw_audio_config* config,
                                                        abyssal_platform_glfw_audio** out);

/**
 * @brief   Stop the stream thread and tear down the OpenAL device (engine
 *          thread, before abyssal_engine_destroy). NULL = no-op.
 *
 * @details Sets the stop flag, joins the stream thread, then on the calling
 *          thread stops the source, deletes the sources and buffers, drops
 *          the context and closes the device. It does NOT close the engine
 *          mixer (abyssal_engine_destroy does): app.shutdown may still call
 *          the audio API. After this call abyssal_engine_audio_render is
 *          never called again.
 *
 * @par Français
 *          Arrête le thread de flux et démonte le périphérique OpenAL
 *          (thread engine, avant abyssal_engine_destroy). NULL = sans effet.
 *          Pose le drapeau d'arrêt, rejoint le thread de flux, puis sur le
 *          thread appelant arrête la source, supprime les sources et les
 *          tampons, largue le contexte et ferme le périphérique. Il ne ferme
 *          PAS le mélangeur du moteur (abyssal_engine_destroy le fait) :
 *          app.shutdown peut encore appeler l'API audio. Après cet appel
 *          abyssal_engine_audio_render n'est plus jamais invoqué.
 */
void abyssal_platform_glfw_audio_stop(abyssal_platform_glfw_audio* audio);

/**
 * @brief   Fill stats with the backend counters (engine thread).
 *
 * @details Counters read from relaxed atomics (joined stream thread gives
 *          happens-before); device info was fixed at start. NULL audio or
 *          NULL stats = no-op.
 *
 * @par Français
 *          Remplit stats avec les compteurs du backend (thread engine).
 *          Les compteurs se lisent depuis des atomiques détendus (le thread
 *          de flux joint donne happens-before) ; les infos périphérique sont
 *          figées au démarrage. audio NULL ou stats NULL = sans effet.
 */
void abyssal_platform_glfw_audio_get_stats(const abyssal_platform_glfw_audio* audio,
                                           abyssal_platform_glfw_audio_stats* stats);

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
	uint64_t skipped;          /**< Frames not rendered (stats.skip_reason != ABYSSAL_FRAME_RENDERED, error excluded). */
	uint64_t pipeline_failures;/**< Pipeline build failures reported by the frames (stats.pipeline_failure). */
	abyssal_engine_status status; /**< First failing frame status (RETURN_SUCCESS otherwise). */
	int quit_requested;        /**< Loop ended on stats.quit_requested. */
} abyssal_platform_glfw_run_summary;

/** poll_events -> abyssal_engine_frame(now_ns) until quit / max_frames / error.
 *  Returns summary->status. summary may be NULL.
 *
 *  Stop rule: the loop stops on the first frame whose STATUS is not
 *  RETURN_SUCCESS (surface, device, submit / present, application command
 *  error, misuse). Skipped frames (no surface, minimized, swapchain
 *  recreated) return RETURN_SUCCESS and do not stop it. A pipeline whose
 *  deferred build fails (built with a later swapchain) is NOT a frame
 *  failure: the engine reports it once in stats.pipeline_failure /
 *  failed_pipeline with a frame status RETURN_SUCCESS; the loop prints one
 *  warning line on stderr, counts it in summary->pipeline_failures and keeps
 *  running (the application sees GRAPHICS_PIPELINE_UNBUILT_EXCEPTION if it
 *  keeps binding that pipeline, which then stops the loop). */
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

/** Platform side of an application run by abyssal_platform_glfw_run_app. */
typedef struct abyssal_platform_glfw_app_desc
{
	const char* title;                 /**< Window title; NULL = "Abyssal Engine". */
} abyssal_platform_glfw_app_desc;

/** Whole bin/main.exe behaviour in engine-driven mode: CLI, --help,
 *  --list-gpus, chdir <game>/ (parent of bin/, so the application's init
 *  reads its files relative to <game>/), settings, window, engine created
 *  with config.app = app (app->init runs inside abyssal_engine_create: it
 *  creates the application's pipelines, typically with
 *  abyssal_platform_glfw_load_shaders + abyssal_engine_create_graphics_pipeline),
 *  abyssal_platform_glfw_run (app->update per fixed step, app->render per
 *  rendered frame), abyssal_engine_destroy (app->shutdown), teardown.
 *  The engine uses its default host allocator and gets the asset layer on
 *  the platform file source (abyssal_platform_glfw_file_source: app->init can
 *  call abyssal_engine_load_asset with paths relative to <game>/). Exit codes 0 / 1 / 2
 *  (contract §4): 1 when app is NULL, app->init fails (create fails) or a
 *  frame fails. Platform options on top of the contract: --max-frames N,
 *  --windowed, --resizable, --surface-cycle N, --resize-test, --stats.
 *  desc may be NULL (defaults). app is copied by the engine; app->user must
 *  outlive the call. */
int abyssal_platform_glfw_run_app(int argc, char** argv, const abyssal_platform_glfw_app_desc* desc,
                                  const abyssal_engine_app* app);

#ifdef __cplusplus
}
#endif

#endif /* _INC_ABYSSAL_PLATFORM_GLFW_H_ */
