/**
 * @file    pipeline_store.h
 * @brief   INTERNAL: graphics pipelines created at run time, in a resource
 *          pool (CPU side, backend neutral).
 *
 * @details Each pipeline is a slot of a resource_pool
 *          (resources/core/resource_pool.h): the payload holds a
 *          pipeline_entry (the copied description and its allocation) and,
 *          at renderer_offset, the backend part of the pipeline (opaque here,
 *          renderer_pipeline_size() bytes, built by the renderer from
 *          entry->desc). The copy of each description is ONE allocation of
 *          its exact size (category HOST). No count limit: the pool grows on
 *          demand. Handles are the pool handles (32-bit index + 32-bit
 *          generation, 0 never valid). Since engine API v10 every pipeline
 *          lives here (the engine has no built-in pipeline): the application
 *          binds them with abyssal_engine_cmd_bind_pipeline.
 *
 * @par Français
 *          Pipelines graphiques créés à l'exécution, dans un pool de
 *          ressources : copie de la description à sa taille exacte + partie
 *          backend dans l'emplacement.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_PIPELINE_STORE_H_
#define _INC_PIPELINE_STORE_H_

#include <stddef.h>
#include <stdint.h>

#include "api/engine.h"
#include "memory/allocator.h"
#include "resources/core/resource_pool.h"
#include "resources/core/retire_queue.h"

struct set_layout_entry;

/** CPU part of a stored pipeline. / Partie CPU d'un pipeline stocké. */
typedef struct pipeline_entry
{
	abyssal_engine_graphics_pipeline_desc desc;  /**< Copy; every pointer points into copy. */
	void* copy;                                  /**< Allocation holding the copied arrays, words and strings. */
	size_t copy_size;                            /**< Exact size of copy. */
	struct set_layout_entry* set_layouts[ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS]; /**< Cached set layout of each set of
	                                                  desc.layout (one reference each, API v13; NULL beyond the count). */
	retire_link retire;                          /**< Intrusive retire queue link: allocated with the
	                                                  slot, so a destroy never allocates. */
	uint64_t signature;                          /**< pass_signature_of_pipeline(desc.attachments): checked at
	                                                  cmd_bind_pipeline against the pass (API v14). */
	uint32_t slot;                               /**< Own slot index (found back from retire). */
} pipeline_entry;

/** The run-time pipelines of an engine. */
typedef struct pipeline_store
{
	resource_pool pool;      /**< One slot per pipeline. */
	size_t renderer_offset;  /**< Payload offset of the backend part. */
} pipeline_store;

/** Empty store (no allocation): backend parts of renderer_part_size bytes, pool blocks of chunk_slots. */
void pipeline_store_init(pipeline_store* store, engine_memory* memory, size_t renderer_part_size, uint32_t chunk_slots);

/**
 * @brief   Take a slot and copy desc (already validated) into one allocation
 *          of its exact size. The backend part is zeroed.
 *
 * @par Français
 *          Prend un emplacement et copie desc (déjà validée) à sa taille exacte.
 *
 * @return  RETURN_SUCCESS or MEMORY_ALLOCATION_EXCEPTION (nothing kept).
 */
abyssal_engine_status pipeline_store_add(pipeline_store* store, const abyssal_engine_graphics_pipeline_desc* desc, uint32_t* index);

/** CPU part of a live slot. */
pipeline_entry* pipeline_store_entry(const pipeline_store* store, uint32_t index);

/** Backend part of a live slot (never moves while live). */
void* pipeline_store_backend(const pipeline_store* store, uint32_t index);

/** Handle of a live slot. */
abyssal_engine_graphics_pipeline pipeline_store_handle(const pipeline_store* store, uint32_t index);

/** 1 and *index when handle names a live pipeline; 0 otherwise (0, stale, unknown). */
int pipeline_store_find(const pipeline_store* store, abyssal_engine_graphics_pipeline handle, uint32_t* index);

/** Release the copy and free a slot whose handle was published (stale afterwards). Never allocates. */
void pipeline_store_remove(pipeline_store* store, uint32_t index);

/** Deferred destruction, first half: the handle is stale at once, the slot
 *  (copy, backend part, retire link) stays until pipeline_store_reclaim.
 *  Never allocates. */
void pipeline_store_defer(pipeline_store* store, uint32_t index);

/** Entry holding a retire link queued by pipeline_store_defer's caller. */
pipeline_entry* pipeline_store_entry_of_link(retire_link* link);

/** Deferred destruction, second half: release the copy, the slot becomes free. Never allocates. */
void pipeline_store_reclaim(pipeline_store* store, uint32_t index);

/** Release the copy and free a slot whose handle was never returned. Never allocates. */
void pipeline_store_rollback(pipeline_store* store, uint32_t index);

/** Release the copies of the slots still live or deferred, then the pool
 *  (the owner retires its queued slots first). */
void pipeline_store_destroy(pipeline_store* store);

#endif /* _INC_PIPELINE_STORE_H_ */
