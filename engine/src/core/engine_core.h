/**
 * @file    engine_core.h
 * @brief   INTERNAL: private struct abyssal_engine and frame orchestration.
 *
 * @details Never installed. api/engine.c checks the public arguments and
 *          forwards here. The engine lives entirely in the host-provided
 *          memory block, carved by memory/arena (same code to measure and to
 *          carve). No platform type and no Vulkan type appear here: the
 *          renderer is reached only through rendering/renderer.h, and it
 *          only ever receives RenderExtracts (never the SimState).
 *
 * @par Français
 *          Interne : struct abyssal_engine privée et orchestration de la
 *          frame. Le moteur vit entièrement dans le bloc mémoire de l'hôte.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ABYSSAL_ENGINE_CORE_H_
#define _INC_ABYSSAL_ENGINE_CORE_H_

#include <stddef.h>
#include <stdint.h>

#include "api/engine.h"
#include "core/return_codes.h"
#include "core/timing.h"
#include "events/event_queue.h"
#include "rendering/description/graphics_pipeline_description.h"
#include "rendering/pipeline/pipeline_table.h"
#include "rendering/renderer.h"
#include "simulation/render_extract.h"
#include "simulation/sim_state.h"

/** Defaults applied when the matching config field is 0 (engine.h). */
#define ENGINE_DEFAULT_STEP_NS            16666667ull
#define ENGINE_DEFAULT_MAX_STEPS          5u
#define ENGINE_DEFAULT_MAX_PENDING_EVENTS 256u

/** Upper bound of config.graphics_pipeline_bytes (64 MiB: keeps the block size sane). */
#define ENGINE_MAX_GRAPHICS_PIPELINE_BYTES (64u * 1024u * 1024u)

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
	abyssal_engine_config config;             /**< Copy; strings and graphics_pipeline point into the block; tunables resolved. */
	AbyssalReturnInfo last_error;

	/* Core */
	engine_timing timing;                     /**< Fixed-timestep accumulator. */
	engine_event_queue pending;               /**< Input waiting for the next step (storage in the block). */
	engine_sim_state* sim;                    /**< SimState (block). */
	abyssal_engine_render_extract* previous;  /**< Extract of the step before `current` (block). */
	abyssal_engine_render_extract* current;   /**< Extract of the last step (block). */
	uint64_t frame_index;
	uint8_t quit_requested;                   /**< EV_QUIT received. */

	/* Rendering */
	renderer* renderer;                       /**< In the block; untouched until the first surface. */
	pipeline_table pipelines;                 /**< Pipeline descriptions (slot 0 = config.graphics_pipeline), slots in the block. */
	uint32_t drawable_width, drawable_height; /**< From the last surface event. */
};

/* ------------------------------------------------------------------ */
/* Memory: one block, carved once at create                            */
/* ------------------------------------------------------------------ */

/** Block alignment (alignof(max_align_t): malloc is enough). */
size_t engine_memory_alignment(void);

/**
 * Carve (or, with base == NULL, only measure) the engine block for config.
 * *required receives the block size (0 when config is invalid).
 * @return the engine pointer (sub-blocks wired, contents zero) when base is
 *         not NULL and size is enough; NULL otherwise.
 */
abyssal_engine* engine_memory_carve(const abyssal_engine_config* config, void* base, size_t size, size_t* required);

/** Fill a carved engine: host/config copies, timing, SimState, first extract, renderer setup (no Vulkan). */
void engine_core_init(abyssal_engine* engine, const abyssal_engine_host* host, const abyssal_engine_config* config);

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

void engine_core_destroy(abyssal_engine* engine);

/* ------------------------------------------------------------------ */
/* Graphics pipelines created at run time                              */
/* ------------------------------------------------------------------ */

/** Validate desc, copy it into a free slot, register it with the renderer (built now when the render pass exists). */
abyssal_engine_status engine_core_create_pipeline(abyssal_engine* engine, const abyssal_engine_graphics_pipeline_desc* desc,
                                                  abyssal_engine_graphics_pipeline* out);

/** Release the renderer objects of a live handle (GPU idle first), then its slot. */
abyssal_engine_status engine_core_destroy_pipeline(abyssal_engine* engine, abyssal_engine_graphics_pipeline pipeline);

/** Record a failure as the instance last error and return its code. */
abyssal_engine_status engine_fail(abyssal_engine* engine, AbyssalReturnInfo info);

/** printf-style diagnostics through host.log (stdout/stderr when NULL). No allocation. */
void engine_log(const abyssal_engine* engine, abyssal_engine_log_level level, const char* format, ...);

#endif /* _INC_ABYSSAL_ENGINE_CORE_H_ */
