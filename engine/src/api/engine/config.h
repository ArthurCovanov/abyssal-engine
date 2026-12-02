#ifndef ABYSSAL_ENGINE_API_CONFIG_H
#define ABYSSAL_ENGINE_API_CONFIG_H

#include "events.h"
#include "memory_types.h"

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
extern "C"
{
#endif
/* ------------------------------------------------------------------ */
/* Host services                                                       */
/* ------------------------------------------------------------------ */

typedef enum
{
	ABYSSAL_LOG_DEBUG, ABYSSAL_LOG_INFO, ABYSSAL_LOG_WARNING, ABYSSAL_LOG_ERROR
} abyssal_engine_log_level;

/**
 * Services the engine needs from the platform. Copied by value at create;
 * every pointer must stay valid until abyssal_engine_destroy returns.
 * Called only from engine functions, on the calling thread, a bounded
 * number of times per frame (never per entity).
 */
typedef struct abyssal_engine_host
{
	void* user;  /**< Passed back to every callback. */

	/** Frame boundary, called once per rendered frame after the GPU submit.
	 *  NULL = no-op. Vulkan hosts leave it NULL (the renderer presents with
	 *  vkQueuePresentKHR inside abyssal_engine_frame); a GL/EGL host would
	 *  swap buffers here. */
	void (*present)(void* user);

	/** Diagnostics sink. NULL = stdout (INFO/DEBUG) / stderr (WARNING/ERROR). */
	void (*log)(void* user, abyssal_engine_log_level level, const char* message);

	/* Vulkan surface bridge. All zero/NULL = headless (no Vulkan call at all). */
	const char* const* vk_instance_extensions;  /**< WSI surface extensions required by the window system (e.g. VK_KHR_surface + VK_KHR_win32_surface / VK_KHR_android_surface). */
	uint32_t vk_instance_extension_count;
	/** Create the VkSurfaceKHR of the current native window.
	 *  vk_instance is a VkInstance, *vk_surface receives a VkSurfaceKHR
	 *  (kept as void* / uint64_t so this header does not need vulkan.h).
	 *  The engine destroys the surface (vkDestroySurfaceKHR) when it
	 *  processes ABYSSAL_EV_SURFACE_DESTROYED or in abyssal_engine_destroy. */
	abyssal_engine_status (*vk_create_surface)(void* user, void* vk_instance, uint64_t* vk_surface);

	/** Identifier of the calling thread (e.g. GetCurrentThreadId, gettid).
	 *  NULL = no thread check. With settings.debug, called at create (the
	 *  engine thread) and at every entry point: another value refuses the call
	 *  with ENGINE_THREAD_EXCEPTION. Never called without settings.debug. */
	uint64_t (*thread_id)(void* user);
} abyssal_engine_host;

/* ------------------------------------------------------------------ */
/* Engine-driven mode: application callbacks                           */
/* ------------------------------------------------------------------ */

/** One fixed simulation step, given to abyssal_engine_app.update. */
typedef struct abyssal_engine_step_info
{
	uint64_t index;                      /**< 0-based number of this step since create (frames and abyssal_engine_step). */
	uint64_t step_ns;                    /**< Fixed step duration (config.sim_step_ns resolved). */
	const abyssal_engine_event* inputs;  /**< Input events applied by this step (only the first step of a frame has
	                                          some), valid during the call; NULL when input_count is 0. */
	uint32_t input_count;
} abyssal_engine_step_info;

/**
 * Callbacks of an application driven by the engine (config.app). Every
 * callback is optional (NULL = nothing to do) and is called on the engine
 * thread from inside the engine call that triggers it:
 *   - init: at the end of abyssal_engine_create, once the instance is
 *     complete (create the pipelines, load what the application needs). A
 *     failure makes create fail with that status: init must then undo its own
 *     work (shutdown is not called); objects it created are destroyed by the
 *     engine (one WARNING each);
 *   - update: once per fixed step, from abyssal_engine_frame (0 ..
 *     max_steps_per_frame times) and from abyssal_engine_step;
 *   - render: once per abyssal_engine_frame whose frame is not skipped
 *     (ABYSSAL_FRAME_RENDERED), with the acquired frame and the
 *     interpolation factor alpha in [0, 1); it opens its passes itself
 *     (abyssal_engine_pass_begin(frame, NULL, &cmd) ... pass_end);
 *   - shutdown: at the start of abyssal_engine_destroy when init succeeded
 *     (destroy what init created).
 * The application-driven mode uses no callback: config.app NULL.
 */
typedef struct abyssal_engine_app
{
	void* user;  /**< Passed back to every callback. */
	abyssal_engine_status (*init)(void* user, abyssal_engine* engine);
	void (*update)(void* user, abyssal_engine* engine, const abyssal_engine_step_info* step);
	void (*render)(void* user, abyssal_engine* engine, abyssal_engine_acquired_frame* frame, float alpha);
	void (*shutdown)(void* user, abyssal_engine* engine);
} abyssal_engine_app;

/** Growth policy of the transient uniform ring (config.transient_growth). */
typedef enum abyssal_engine_transient_growth
{
	ABYSSAL_TRANSIENT_GROWTH_AUTO = 0,  /**< Default: a refused request makes the ring grow at the next frame_begin
	                                        (the only allocation of the frame path, documented exception). */
	ABYSSAL_TRANSIENT_GROWTH_NONE,      /**< Fixed size: requests that do not fit are refused, nothing ever grows on
	                                        the frame path (abyssal_engine_reserve_transient still works). */
	ABYSSAL_TRANSIENT_GROWTH_COUNT      /**< Number of policies, not a policy. */
} abyssal_engine_transient_growth;

/* ------------------------------------------------------------------ */
/* Asset source and cache (API v15, see "Assets" below)                */
/* ------------------------------------------------------------------ */

/**
 * Where the asset layer reads its files. Provided by the host: the engine does
 * no file IO (the PC platform reads files relative to the game directory, the
 * Android platform reads APK assets). Copied at create; user and the callbacks
 * must stay valid until abyssal_engine_destroy returns. Called on the engine
 * thread, only from abyssal_engine_load_asset (never on the frame path).
 */
typedef struct abyssal_engine_file_source
{
	void* user;  /**< Passed back to both callbacks. */
	/** Read the whole file at path (the path given to abyssal_engine_load_asset).
	 *  On success *data and *size are set (*data may be NULL when *size is 0)
	 *  and *data is later given to release. A missing file returns
	 *  FILE_NOT_FOUND_EXCEPTION; any other error status is passed through to
	 *  the caller of load_asset. NULL = no source: no asset layer. */
	abyssal_engine_status (*read)(void* user, const char* path, void** data, size_t* size);
	/** Release a buffer returned by read (data may be NULL). Required with read. */
	void (*release)(void* user, void* data, size_t size);
} abyssal_engine_file_source;

/** Asset layer settings (abyssal_engine_config.assets). All zero = no asset
 *  layer: load_asset returns ENGINE_STATE_EXCEPTION. */
typedef struct abyssal_engine_asset_config
{
	abyssal_engine_file_source source;  /**< read NULL = no asset layer; read without release: create returns
	                                         INVALID_PARAMETER_EXCEPTION. */
	uint64_t cache_max_bytes;           /**< Assets without reference are kept for reuse up to this many bytes (the
	                                         bytes counted for them, every category); the oldest released leave first.
	                                         0 = the engine default (64 MiB, a tunable starting value),
	                                         ABYSSAL_MEMORY_UNLIMITED = no limit. Changed at run time with
	                                         abyssal_engine_set_asset_cache_limit. */
} abyssal_engine_asset_config;

typedef struct abyssal_engine_config
{
	uint32_t api_version;              /**< Must be ABYSSAL_ENGINE_API_VERSION. */
	abyssal_engine_settings settings;  /**< Resolved settings. */
	abyssal_engine_allocator allocator; /**< Host allocator; all zero = engine default. */
	const abyssal_engine_app* app;     /**< Engine-driven callbacks, copied at create; NULL = none (application-driven). */
	uint64_t sim_step_ns;              /**< Fixed timestep; 0 = 16 666 667 (60 Hz). */
	uint32_t max_steps_per_frame;      /**< Catch-up clamp; 0 = 5. */
	uint32_t max_pending_events;       /**< Input events kept until the next step; 0 = 256, at most 65536. */
	abyssal_engine_memory_config memory; /**< Memory policy and budgets; all zero = FREE, no budget (API v12). */
	/* Transient uniform ring (API v13): ONE host-visible buffer of one segment per frame in flight, reserved by
	   create in the STAGING category like any resource (refusable: create returns
	   MEMORY_BUDGET_EXCEEDED_EXCEPTION, no exemption), created on the device with the first surface. */
	uint64_t transient_ring_bytes;      /**< Initial bytes per segment; 0 = the engine default (1 MiB, a tunable
	                                         starting value). Rounded up to 256. Above 2^31 bytes: create returns
	                                         INVALID_PARAMETER_EXCEPTION. */
	uint64_t transient_ring_max_bytes;  /**< Growth ceiling per segment, rounded up to 256; 0 = 2^31 bytes (the
	                                         largest: dynamic offsets are 32-bit). An initial size above the ceiling
	                                         is clamped to it. The budgets limit the growth too. Above 2^31 bytes:
	                                         create returns INVALID_PARAMETER_EXCEPTION. */
	abyssal_engine_transient_growth transient_growth; /**< AUTO (default) or NONE; any other value: create returns
	                                                       INVALID_PARAMETER_EXCEPTION. */
	abyssal_engine_asset_config assets; /**< Asset layer (API v15): host file source and cache limit; all zero = none. */
} abyssal_engine_config;

/** Fill config with the defaults above (api_version set, strings NULL,
 *  default allocator, no app callbacks, FREE memory policy without budget,
 *  default transient ring with automatic growth). */
void abyssal_engine_config_init(abyssal_engine_config* config);

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
}
#endif

#endif /* ABYSSAL_ENGINE_API_CONFIG_H */
