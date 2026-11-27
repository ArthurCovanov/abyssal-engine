/**
 * @file    pipeline_table.h
 * @brief   INTERNAL: fixed-capacity table of the graphics pipeline
 *          descriptions of an engine (CPU side, backend neutral).
 *
 * @details Every slot lives in the engine memory block, sized at
 *          abyssal_engine_create: slot 0 holds the pipeline the engine draws
 *          (config.graphics_pipeline, copied by the carve at its exact size),
 *          slots 1..count-1 the pipelines created at run time, each with
 *          config.graphics_pipeline_bytes of storage for its copy. No
 *          allocation, no Vulkan: the renderer builds the GPU objects of a
 *          slot from slot.desc (rendering/renderer.h). Handles encode the slot
 *          index and a generation, so a destroyed handle is detected after
 *          its slot is reused.
 *
 * @par Français
 *          Table de capacité fixe des descriptions de pipelines graphiques
 *          (côté CPU, dans le bloc mémoire du moteur) ; poignées avec génération.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_PIPELINE_TABLE_H_
#define _INC_PIPELINE_TABLE_H_

#include <stddef.h>
#include <stdint.h>

#include "api/engine.h"

#ifdef __cplusplus
extern "C"
{
#endif

/** Slot of the pipeline the engine draws (config.graphics_pipeline). / Emplacement du pipeline dessiné. */
#define PIPELINE_TABLE_FRAME_SLOT 0u

/** One pipeline description and its storage. / Une description et son stockage. */
typedef struct pipeline_slot
{
	abyssal_engine_graphics_pipeline_desc desc;  /**< Copy; every pointer points into storage (or the block for slot 0). */
	unsigned char* storage;                      /**< Copy area of a run-time slot (NULL for slot 0). */
	size_t storage_size;                         /**< Bytes of storage. */
	uint16_t generation;                         /**< Bumped on every release (stale handle detection). */
	uint8_t live;                                /**< 1 while the slot holds a pipeline. */
} pipeline_slot;

/** The table: count slots carved in the engine block. */
typedef struct pipeline_table
{
	pipeline_slot* slots;
	uint32_t count;  /**< 1 + config.max_graphics_pipelines. */
} pipeline_table;

/**
 * @brief   Copy desc (already validated) into a free run-time slot.
 *
 * @par Français
 *          Copie desc (déjà validée) dans un emplacement libre.
 *
 * @param[out] slot  Index of the slot used (>= 1).
 * @return  RETURN_SUCCESS or GRAPHICS_PIPELINE_CAPACITY_EXCEPTION (no free
 *          slot, or the copy needs more than the slot storage).
 */
abyssal_engine_status pipeline_table_add(pipeline_table* table, const abyssal_engine_graphics_pipeline_desc* desc, uint32_t* slot);

/**
 * @brief   Free a slot: its description is cleared, its generation bumped.
 *
 * @par Français
 *          Libère un emplacement (description effacée, génération incrémentée).
 */
void pipeline_table_remove(pipeline_table* table, uint32_t slot);

/** Handle of a live run-time slot. / Poignée d'un emplacement vivant. */
abyssal_engine_graphics_pipeline pipeline_table_handle(const pipeline_table* table, uint32_t slot);

/**
 * @brief   Slot of a handle.
 *
 * @par Français
 *          Emplacement désigné par une poignée.
 *
 * @return  1 and *slot when handle names a live run-time slot of this
 *          generation; 0 otherwise (0, frame slot, out of range, stale).
 */
int pipeline_table_find(const pipeline_table* table, abyssal_engine_graphics_pipeline handle, uint32_t* slot);

#ifdef __cplusplus
}
#endif

#endif /* _INC_PIPELINE_TABLE_H_ */
