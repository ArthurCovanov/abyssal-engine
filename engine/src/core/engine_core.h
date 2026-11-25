/**
 * @file    engine_core.h
 * @brief   INTERNAL: private struct abyssal_engine and frame orchestration.
 *
 * @details Never installed. api/engine.c checks the public arguments and
 *          forwards here. The engine lives entirely in the host-provided
 *          memory block (memory layout below); no platform type and no
 *          Vulkan type appear here: the renderer is reached only through
 *          rendering/renderer.h.
 *
 * @par Français
 *          Interne : struct abyssal_engine privée et orchestration de la
 *          frame. Le moteur vit entièrement dans le bloc mémoire fourni par
 *          l'hôte ; aucun type plateforme ni Vulkan ici.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ABYSSAL_ENGINE_CORE_H_
#define _INC_ABYSSAL_ENGINE_CORE_H_

#include <stddef.h>
#include <stdint.h>

#include "api/engine.h"
#include "core/return_codes.h"
#include "rendering/renderer.h"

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
	abyssal_engine_config config;             /**< Copy; strings point into the block. */
	AbyssalReturnInfo last_error;

	renderer* renderer;                       /**< In the block; untouched until the first surface. */
	uint32_t drawable_width, drawable_height; /**< From the last surface event. */
	uint8_t quit_requested;
	uint64_t frame_index;
};

/* ------------------------------------------------------------------ */
/* Memory layout: one block, carved once at create                     */
/* ------------------------------------------------------------------ */

typedef struct engine_memory_layout
{
	size_t engine_offset;     /**< struct abyssal_engine. */
	size_t renderer_offset;   /**< struct renderer (renderer_state_size()). */
	size_t strings_offset;    /**< Copies of settings strings + shaders dir. */
	size_t strings_size;
	size_t total;
	size_t alignment;
} engine_memory_layout;

/** Used by abyssal_engine_query_memory and abyssal_engine_create (same numbers).
 *  @return 0, or -1 when config is invalid (layout zeroed). */
int engine_memory_layout_compute(const abyssal_engine_config* config, engine_memory_layout* layout);

/** Carve the block, copy host/config/strings, set up the renderer (no Vulkan). */
abyssal_engine* engine_core_create(const abyssal_engine_host* host, const abyssal_engine_config* config,
                                   void* base, const engine_memory_layout* layout);

/**
 * Frame-level events: SURFACE_* -> renderer lifecycle (sets stats->surface_changed),
 * QUIT -> quit flag, input -> ignored until B3. Bounded: O(event_count).
 */
abyssal_engine_status engine_process_events(abyssal_engine* engine,
                                            const abyssal_engine_event* events,
                                            uint32_t event_count,
                                            abyssal_engine_frame_stats* stats);

abyssal_engine_status engine_core_frame(abyssal_engine* engine, uint64_t now_ns,
                                        const abyssal_engine_event* events, uint32_t event_count,
                                        abyssal_engine_frame_stats* stats);

abyssal_engine_status engine_core_render(abyssal_engine* engine,
                                         const abyssal_engine_render_extract* previous,
                                         const abyssal_engine_render_extract* current,
                                         float alpha, abyssal_engine_frame_stats* stats);

void engine_core_destroy(abyssal_engine* engine);

/** Record a failure as the instance last error and return its code. */
abyssal_engine_status engine_fail(abyssal_engine* engine, AbyssalReturnInfo info);

/** printf-style diagnostics through host.log (stdout/stderr when NULL). No allocation. */
void engine_log(const abyssal_engine* engine, abyssal_engine_log_level level, const char* format, ...);

#endif /* _INC_ABYSSAL_ENGINE_CORE_H_ */
