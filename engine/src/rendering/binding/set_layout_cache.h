/**
 * @file    set_layout_cache.h
 * @brief   INTERNAL: the engine cache of descriptor set layouts BY CONTENT
 *          (engine API v13, DESIGN-0003 step S6).
 *
 * @details One entry per distinct set_layout_key (bindings sorted by number):
 *          pipelines (one reference per set of their layout) and binding sets
 *          (one reference) that declare equal layouts share ONE entry, so the
 *          compatibility of a binding set with a pipeline set is a pointer
 *          comparison. Entries live in a resource_pool slot (stable address)
 *          with the backend part (renderer_set_layout, the Vulkan object
 *          created on demand) and an intrusive retire link: when the last
 *          reference goes, the owner marks the entry dying (never returned by
 *          a lookup again; a new equal layout gets a new entry) and retires it
 *          by frame serial. Lookup is a linear scan with a hash pre-check
 *          (creation path only; the number of distinct layouts is small).
 *          Allocations: pool blocks (HOST) on the creation path. No Vulkan.
 *
 * @par Français
 *          Cache des layouts de sets par contenu : une entrée par contenu
 *          distinct, partagée par pipelines et binding sets, comptée par
 *          références, retirée par numéro de série.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_SET_LAYOUT_CACHE_H_
#define _INC_SET_LAYOUT_CACHE_H_

#include <stddef.h>
#include <stdint.h>

#include "api/engine.h"
#include "memory/allocator.h"
#include "rendering/description/binding_set_description.h"
#include "rendering/renderer.h"
#include "resources/core/resource_pool.h"
#include "resources/core/retire_queue.h"

/** One cached set layout. */
typedef struct set_layout_entry
{
	set_layout_key key;     /**< Normalized content (the renderer part points to it). */
	uint32_t refs;          /**< Pipelines + binding sets holding it. */
	uint8_t dying;          /**< refs reached 0: retired, never shared again. */
	retire_link retire;     /**< Intrusive retire link (allocated with the slot). */
	uint32_t slot;
} set_layout_entry;

/** The set layout cache of an engine. */
typedef struct set_layout_cache
{
	resource_pool pool;
	size_t renderer_offset;
	uint32_t live;          /**< Entries not dying (distinct layouts in use). */
	uint64_t shared;        /**< Acquisitions served by an existing entry (statistics, tests). */
} set_layout_cache;

void set_layout_cache_init(set_layout_cache* cache, engine_memory* memory, size_t renderer_part_size, uint32_t chunk_slots);

/**
 * @brief   Reference the entry of key: an existing live entry with an equal
 *          key (refs + 1), or a new one (refs 1, backend part bound to its key
 *          with renderer_set_layout_init, no Vulkan call).
 *
 * @return  RETURN_SUCCESS and *out, or MEMORY_ALLOCATION_EXCEPTION (nothing kept).
 */
abyssal_engine_status set_layout_cache_acquire(set_layout_cache* cache, const set_layout_key* key, set_layout_entry** out);

/** One more reference on a live entry. */
void set_layout_cache_add_ref(set_layout_entry* entry);

/** One reference less. @return 1 when it was the last (the entry is now dying:
 *  the caller retires it, then calls set_layout_cache_reclaim), 0 otherwise. */
int set_layout_cache_release(set_layout_cache* cache, set_layout_entry* entry);

renderer_set_layout* set_layout_cache_backend(const set_layout_cache* cache, const set_layout_entry* entry);
set_layout_entry* set_layout_cache_entry_of_link(retire_link* link);

/** Free the slot of a dying entry (its backend part released by the caller). Never allocates. */
void set_layout_cache_reclaim(set_layout_cache* cache, set_layout_entry* entry);

/** Call visit(context, entry) for every slot still in use (live or dying). */
void set_layout_cache_for_each(set_layout_cache* cache, void (*visit)(void* context, set_layout_entry* entry), void* context);

/** Release the pool (every backend part released by the owner first). */
void set_layout_cache_destroy(set_layout_cache* cache);

#endif /* _INC_SET_LAYOUT_CACHE_H_ */
