/**
 * @file    engine_core.h
 * @brief   INTERNAL: private struct abyssal_engine and frame orchestration.
 *
 * @details Never installed. api/engine.c checks the public arguments and
 *          forwards here. The central state is ONE allocation from the host
 *          allocator (memory/allocator.h, category HOST), carved by
 *          memory/arena (same code to measure and to carve); run-time
 *          pipelines live in a resource pool (rendering/pipeline/pipeline_store.h)
 *          allocated through the same allocator. No platform type and no
 *          Vulkan type appear here: the renderer is reached only through
 *          rendering/renderer.h, and it only ever receives RenderExtracts
 *          (never the SimState).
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
#include "core/engine_tuning.h"
#include "core/return_codes.h"
#include "core/timing.h"
#include "events/event_queue.h"
#include "memory/allocator.h"
#include "rendering/description/graphics_pipeline_description.h"
#include "rendering/pipeline/pipeline_store.h"
#include "rendering/renderer.h"
#include "simulation/render_extract.h"
#include "simulation/sim_state.h"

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

/** Magic value of a live instance (catches use of a stale/foreign block). */
#define ENGINE_MAGIC 0x4142594Eu /* "ABYN" */

struct abyssal_engine
{
	uint32_t magic;                           /**< ENGINE_MAGIC while alive. */
	engine_state state;
	abyssal_engine_host host;                 /**< Copy of the host table. */
	abyssal_engine_config config;             /**< Copy; strings and graphics_pipeline point into the central state; tunables resolved. */
	AbyssalReturnInfo last_error;

	/* Memory */
	engine_memory memory;                     /**< Host allocator + accounting (every host byte of the instance). */
	size_t state_size;                        /**< Bytes of the central state allocation (this struct and its sub-blocks). */
	engine_tuning tuning;                     /**< Tunable parameters (initial values: engine_tuning_defaults). */

	/* Core */
	engine_timing timing;                     /**< Fixed-timestep accumulator. */
	engine_event_queue pending;               /**< Input waiting for the next step (storage in the block). */
	engine_sim_state* sim;                    /**< SimState (block). */
	abyssal_engine_render_extract* previous;  /**< Extract of the step before `current` (block). */
	abyssal_engine_render_extract* current;   /**< Extract of the last step (block). */
	uint64_t frame_index;
	uint8_t quit_requested;                   /**< EV_QUIT received. */

	/* Rendering */
	renderer* renderer;                       /**< In the central state; untouched until the first surface. */
	renderer_pipeline* frame_pipeline;        /**< Backend part of config.graphics_pipeline (central state). */
	pipeline_store pipelines;                 /**< Pipelines created at run time (resource pool). */
	uint32_t drawable_width, drawable_height; /**< From the last surface event. */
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
 * carve it and fill it (host/config copies, timing, SimState, first extract,
 * renderer setup, registration of the drawn pipeline: no Vulkan call). config
 * is already validated by the caller. On failure nothing is kept.
 */
abyssal_engine_status engine_core_create(const abyssal_engine_host* host, const abyssal_engine_config* config, abyssal_engine** out);

/* ------------------------------------------------------------------ */
/* Frame pieces (mission names)                                        */
/* ------------------------------------------------------------------ */

/**
 * SURFACE_* -> renderer lifecycle (sets stats->surface_changed), QUIT -> flag,
 * input -> pending queue (overflow counted in stats->events_dropped).
 * Bounded: O(event_count). Returns the first error, keeps processing.
 */
abyssal_engine_status engine_process_events(abyssal_engine* engine,
                                            const abyssal_engine_event* events,
                                            uint32_t event_count,
                                            abyssal_engine_frame_stats* stats);

/** One fixed step: swap previous/current, sim_step(pending), clear pending, build current. */
void engine_core_step(abyssal_engine* engine);

/** Render previous/current with alpha once, then host.present. No-op without surface / when minimized. */
abyssal_engine_status engine_core_render(abyssal_engine* engine,
                                         const abyssal_engine_render_extract* previous,
                                         const abyssal_engine_render_extract* current,
                                         float alpha, abyssal_engine_frame_stats* stats);

/** Full frame: events -> timing -> N steps -> render -> present (stats zeroed by the caller). */
abyssal_engine_status engine_core_frame(abyssal_engine* engine, uint64_t now_ns,
                                        const abyssal_engine_event* events, uint32_t event_count,
                                        abyssal_engine_frame_stats* stats);

/** Destroy live pipelines (one WARNING each), shut the renderer down, release
 *  every allocation (central state last). engine is invalid afterwards. */
void engine_core_destroy(abyssal_engine* engine);

/* ------------------------------------------------------------------ */
/* Graphics pipelines created at run time                              */
/* ------------------------------------------------------------------ */

/** Validate desc, store it (pool slot + exact-size copy), register it with the renderer (built now when the render pass exists). */
abyssal_engine_status engine_core_create_pipeline(abyssal_engine* engine, const abyssal_engine_graphics_pipeline_desc* desc,
                                                  abyssal_engine_graphics_pipeline* out);

/** Release the renderer objects of a live handle (GPU idle first), then its copy and slot. */
abyssal_engine_status engine_core_destroy_pipeline(abyssal_engine* engine, abyssal_engine_graphics_pipeline pipeline);

/** Record a failure as the instance last error and return its code. */
abyssal_engine_status engine_fail(abyssal_engine* engine, AbyssalReturnInfo info);

/** printf-style diagnostics through host.log (stdout/stderr when NULL). No allocation. */
void engine_log(const abyssal_engine* engine, abyssal_engine_log_level level, const char* format, ...);

#endif /* _INC_ABYSSAL_ENGINE_CORE_H_ */
