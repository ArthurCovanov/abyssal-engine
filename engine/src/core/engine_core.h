/**
 * @file    engine_core.h
 * @brief   INTERNAL: private struct abyssal_engine and frame orchestration.
 *
 * @details Never installed. api/engine.c checks the public arguments and
 *          forwards here. The central state is ONE allocation from the host
 *          allocator (memory/allocator.h, category HOST), carved by
 *          memory/arena (same code to measure and to carve); run-time
 *          pipelines live in a resource pool (rendering/pipeline/pipeline_store.h)
 *          allocated through the same allocator. The frame state machine
 *          (core/frame/engine_frame.h) and the command encoder
 *          (rendering/cmd/command_encoder.h) live in this struct. No platform
 *          type and no Vulkan type appear here: the renderer is reached only
 *          through rendering/renderer.h. The engine has no simulation: the
 *          application callbacks (config.app) are kept and called by
 *          abyssal_engine_create / _frame / _step / _destroy.
 *
 * @par Français
 *          Interne : struct abyssal_engine privée et orchestration de la
 *          frame. L'état central est une allocation de l'allocateur hôte.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ABYSSAL_ENGINE_CORE_H_
#define _INC_ABYSSAL_ENGINE_CORE_H_

#include <stddef.h>
#include <stdint.h>

#include "api/engine.h"
#include "audio/audio_quality.h"
#include "audio/steam/audio_steam.h"
#include "core/engine_assets.h"
#include "core/engine_audio.h"
#include "core/engine_memory_control.h"
#include "core/engine_tuning.h"
#include "core/frame/frame_serial.h"
#include "core/return_codes.h"
#include "core/timing.h"
#include "events/event_queue.h"
#include "memory/allocator.h"
#include "core/engine_bindings.h"
#include "core/engine_transient.h"
#include "rendering/binding/binding_set_store.h"
#include "rendering/binding/set_layout_cache.h"
#include "rendering/buffer/buffer_store.h"
#include "rendering/cmd/command_encoder.h"
#include "rendering/description/graphics_pipeline_description.h"
#include "rendering/pipeline/pipeline_store.h"
#include "rendering/renderer.h"
#include "rendering/texture/sampler_store.h"
#include "rendering/texture/texture_store.h"
#include "resources/core/retire_queue.h"

/** Defaults applied when the matching config field is 0 (engine.h). */
#define ENGINE_DEFAULT_STEP_NS            16666667ull
#define ENGINE_DEFAULT_MAX_STEPS          5u
#define ENGINE_DEFAULT_MAX_PENDING_EVENTS 256u

/** Lifecycle state of an engine instance. / État de cycle de vie. */
typedef enum
{
	ENGINE_STATE_READY,       /**< Created (CPU state); GPU objects only while a surface exists. */
	ENGINE_STATE_DESTROYED    /**< abyssal_engine_destroy was called. */
} engine_state;

/** Phase of the frame state machine (api/engine.h "Frame primitives"). */
typedef enum engine_frame_phase
{
	ENGINE_FRAME_IDLE = 0,    /**< No frame open. */
	ENGINE_FRAME_UPDATING,    /**< frame_begin done, frame_acquire not called yet. */
	ENGINE_FRAME_ACQUIRED,    /**< frame_acquire done (image acquired or skipped), no pass open. */
	ENGINE_FRAME_RECORDING    /**< A pass is open. */
} engine_frame_phase;

/** The acquired frame handed to the application (public opaque type). */
struct abyssal_engine_acquired_frame
{
	abyssal_engine* engine;   /**< Owner. */
	uint64_t frame_index;     /**< Frame it belongs to: stale after its frame_end. */
	uint32_t width_px;        /**< Acquired image extent. */
	uint32_t height_px;
	uint8_t live;             /**< Between a successful acquire and frame_end. */
};

/** State of the frame being processed (reset by frame_begin). */
typedef struct engine_frame
{
	engine_frame_phase phase;
	abyssal_engine_frame_info info;       /**< Returned by frame_begin (inputs point into the pending queue). */
	abyssal_engine_status error;          /**< First error of the frame (frame_end returns it). */
	uint32_t skip_reason;                 /**< abyssal_engine_frame_skip. */
	uint32_t passes;                      /**< Passes recorded. */
	uint32_t swapchain_passes;            /**< Passes recorded on the swapchain image (API v14: offscreen passes do not
	                                           bring it to the present layout). */
	command_frame_counters commands;      /**< Commands and first command error. */
	uint8_t surface_changed;              /**< A surface event or a swapchain recreation in this frame. */
	uint8_t rendered;                     /**< The acquired image was submitted and presented. */
	uint64_t serial;                      /**< GPU serial of the frame (frame_serial.recording): the
	                                           destroy serial of every resource destroyed during it. */
	struct abyssal_engine_acquired_frame acquired; /**< Handed out by frame_acquire. */
} engine_frame;

/** Magic value of a live instance (catches use of a stale/foreign block). */
#define ENGINE_MAGIC 0x4142594Eu /* "ABYN" */

struct abyssal_engine
{
	uint32_t magic;                           /**< ENGINE_MAGIC while alive. */
	engine_state state;
	abyssal_engine_host host;                 /**< Copy of the host table. */
	abyssal_engine_config config;             /**< Copy; strings point into the central state; tunables resolved. */
	AbyssalReturnInfo last_error;

	/* Memory */
	engine_memory memory;                     /**< Host allocator + accounting (every host byte of the instance). */
	size_t state_size;                        /**< Bytes of the central state allocation (this struct and its sub-blocks). */
	engine_tuning tuning;                     /**< Tunable parameters (initial values: engine_tuning_defaults). */
	engine_reclaimer* reclaimers;             /**< Memory reclaimers (HOST array, grown by doubling). */
	uint32_t reclaimer_count;
	uint32_t reclaimer_capacity;
	uint8_t reclaiming;                       /**< A reclaim pass runs: no nested pass. */
	uint64_t memory_mark;                     /**< Failure sequence at the start of the current public call. */

	/* Application (engine-driven mode) */
	abyssal_engine_app app;                   /**< Copy of *config.app (all zero = none). */
	uint8_t app_initialized;                  /**< app.init succeeded: app.shutdown is due at destroy. */

	/* Threads (Q12) */
	uint64_t thread_id;                       /**< host.thread_id() at create (checked only with settings.debug). */
	uint8_t check_thread;                     /**< settings.debug && host.thread_id. */

	/* Core */
	engine_timing timing;                     /**< Fixed-timestep accumulator. */
	engine_event_queue pending;               /**< Input waiting for the next step (storage in the block). */
	uint64_t frame_count;                     /**< Frames opened so far (next frame_index). */
	uint64_t step_count;                      /**< Fixed steps so far (next step index). */
	uint8_t quit_requested;                   /**< EV_QUIT received or request_quit (sticky). */
	uint8_t surface_changed_pending;          /**< Surface event processed by handle_events: reported by the next frame. */
	uint32_t events_dropped_pending;          /**< Input drops of handle_events / step: reported by the next frame. */
	engine_frame frame;                       /**< Frame state machine (core/frame/engine_frame.c). */
	struct abyssal_engine_cmd encoder;        /**< Command encoder of the open pass. */

	/* Rendering */
	renderer* renderer;                       /**< In the central state; untouched until the first surface. */
	pipeline_store pipelines;                 /**< Pipelines created at run time (resource pool). */
	buffer_store buffers;                     /**< Buffers created at run time (resource pool) + pending uploads. */
	texture_store textures;                   /**< Textures created at run time (resource pool) + pending uploads (API v13). */
	sampler_store samplers;                   /**< Samplers created at run time (resource pool, API v13). */
	set_layout_cache set_layouts;             /**< Descriptor set layouts by content, shared by pipelines and binding sets. */
	binding_set_store binding_sets;           /**< Binding sets created at run time (resource pool, API v13). */
	engine_descriptor_pools descriptor_pools; /**< Extensible list of descriptor pools (core/engine_bindings.h). */
	engine_transient transient;               /**< Transient uniform ring (core/engine_transient.h, DESIGN-0003 A.3). */
	renderer_device_caps caps;                /**< Device capabilities (valid once caps_ready). */
	uint8_t caps_ready;                       /**< caps were read from the device. */
	uint64_t destroy_epoch;                   /**< +1 at every destroy of a buffer, texture or sampler: binding sets
	                                               re-check the liveness of what they name when it moved. */
	uint32_t drawable_width, drawable_height; /**< From the last surface event. */

	/* Deferred destruction (DESIGN-0003 A.4) */
	frame_serial serials;                     /**< GPU frame serials (recording / submitted / completed). */
	retire_queue retire;                      /**< Destroyed resources waiting for their serial (intrusive links). */
	uint64_t idle_seen;                       /**< renderer_idle_count when last checked (engine_retire_after_idle). */
	/* Asset layer (API v15, DESIGN-0003 S8) */
	engine_assets* assets;                    /**< NULL without config.assets.source.read (core/engine_assets.h). */
	/* Audio mixer (Mission 0009) */
	engine_audio* audio;                      /**< NULL until abyssal_engine_audio_open (core/engine_audio.h). */
	engine_audio* audio_pinned;               /**< Closed mixer block a pinned spatial generation still reads (a close
	                                               that did not drain); freed by the next audio close that drains. */
	/* Audio quality (Mission 0011): requested (resolved) and effective settings, reasons of the gap */
	abyssal_engine_audio_settings requested_audio_settings; /**< Last valid request (OFF at create). */
	abyssal_engine_audio_settings effective_audio_settings; /**< Requested AND available (engine_audio_recompute). */
	uint32_t audio_reasons;                                 /**< ABYSSAL_AUDIO_REASON_* of the gap. */
	audio_steam_state steam;                                /**< Optional Steam Audio backend (owner thread). */

	uint8_t retire_immediately;               /**< TEST ONLY, white box (never set by the API): destroy releases
	                                               at once, the unsafe behaviour the GPU negative control needs. */
};

/* ------------------------------------------------------------------ */
/* Memory: one central state allocation, carved once at create         */
/* ------------------------------------------------------------------ */

/**
 * Carve (or, with base == NULL, only measure) the central state for config.
 * *required receives its size (0 when config is invalid).
 * @return the engine pointer (sub-blocks wired, contents zero) when base is
 *         not NULL and size is enough; NULL otherwise.
 */
abyssal_engine* engine_memory_carve(const abyssal_engine_config* config, void* base, size_t size, size_t* required);

/**
 * Create an instance: bind the allocator (INVALID_PARAMETER_EXCEPTION when only
 * one callback is set), allocate the central state (MEMORY_ALLOCATION_EXCEPTION),
 * carve it and fill it (host/config/app copies, timing, renderer setup,
 * encoder: no Vulkan call), then app.init. config is already validated by the
 * caller. On failure nothing is kept.
 */
abyssal_engine_status engine_core_create(const abyssal_engine_host* host, const abyssal_engine_config* config, abyssal_engine** out);

/* ------------------------------------------------------------------ */
/* Events and threads                                                  */
/* ------------------------------------------------------------------ */

/**
 * SURFACE_* -> renderer lifecycle (*surface_changed = 1), QUIT -> flag,
 * input -> pending queue (overflow counted in *events_dropped).
 * Bounded: O(event_count). Returns the first error, keeps processing.
 * Allocates only for surface events (renderer creation path).
 */
abyssal_engine_status engine_process_events(abyssal_engine* engine,
                                            const abyssal_engine_event* events,
                                            uint32_t event_count,
                                            uint8_t* surface_changed,
                                            uint32_t* events_dropped);

/** RETURN_SUCCESS on the engine thread (or when not checked), ENGINE_THREAD_EXCEPTION otherwise. */
abyssal_engine_status engine_check_thread(const abyssal_engine* engine);

/** app.shutdown (when init succeeded), end an open frame, destroy live
 *  pipelines and buffers (one WARNING each), shut the renderer down (GPU
 *  allocator included), release every allocation (central state last).
 *  engine is invalid afterwards. */
void engine_core_destroy(abyssal_engine* engine);

/* ------------------------------------------------------------------ */
/* Graphics pipelines created at run time                              */
/* ------------------------------------------------------------------ */

/** Validate desc, store it (pool slot + exact-size copy), register it with the renderer (built now when the render pass exists). */
abyssal_engine_status engine_core_create_pipeline(abyssal_engine* engine, const abyssal_engine_graphics_pipeline_desc* desc,
                                                  abyssal_engine_graphics_pipeline* out);

/** Invalidate a live handle at once and queue its slot for deferred
 *  destruction (serial = recording serial): renderer objects, copy and slot
 *  are released by the retire queue once the GPU finished. Never allocates,
 *  never waits for the GPU; allowed in every frame state. */
abyssal_engine_status engine_core_destroy_pipeline(abyssal_engine* engine, abyssal_engine_graphics_pipeline pipeline);

/** Usability of a pipeline (api/engine.h abyssal_engine_graphics_pipeline_status). */
abyssal_engine_status engine_core_pipeline_status(const abyssal_engine* engine, abyssal_engine_graphics_pipeline pipeline);

/* ------------------------------------------------------------------ */
/* Deferred destruction                                                */
/* ------------------------------------------------------------------ */

/** Release at most limit queued resources whose serial is complete. @return released. */
uint32_t engine_retire_collect(abyssal_engine* engine, uint32_t limit);

/** After renderer calls that may wait for the whole device (surface events,
 *  acquire, frame end): when renderer_idle_count moved, every submit is
 *  complete and every ready entry is released, without bound. @return released. */
uint32_t engine_retire_after_idle(abyssal_engine* engine);

/** Record a failure as the instance last error and return its code. */
abyssal_engine_status engine_fail(abyssal_engine* engine, AbyssalReturnInfo info);

/** printf-style diagnostics through host.log (stdout/stderr when NULL). No allocation. */
void engine_log(const abyssal_engine* engine, abyssal_engine_log_level level, const char* format, ...);

#endif /* _INC_ABYSSAL_ENGINE_CORE_H_ */
