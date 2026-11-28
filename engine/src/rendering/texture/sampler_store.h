/**
 * @file    sampler_store.h
 * @brief   INTERNAL: samplers created at run time, in a resource pool (CPU
 *          side, backend neutral) (engine API v13, DESIGN-0003 step S6).
 *
 * @details Each sampler is a slot of a resource_pool: a sampler_entry (copy
 *          of the description, state, debug name, intrusive retire link) and,
 *          at renderer_offset, the backend part (renderer_sampler_size()
 *          bytes). Samplers own no GPU memory: only the slot and the name are
 *          counted (HOST). No Vulkan.
 *
 * @par Français
 *          Samplers créés à l'exécution dans un pool (côté CPU) ; aucune
 *          mémoire GPU, seuls l'emplacement et le nom sont comptés.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_SAMPLER_STORE_H_
#define _INC_SAMPLER_STORE_H_

#include <stddef.h>
#include <stdint.h>

#include "api/engine.h"
#include "memory/allocator.h"
#include "rendering/device_object_state.h"
#include "rendering/renderer.h"
#include "resources/core/resource_pool.h"
#include "resources/core/retire_queue.h"

/** CPU part of a sampler. */
typedef struct sampler_entry
{
	abyssal_engine_sampler_desc desc;    /**< Copy (debug_name points to the copy below). */
	char* debug_name;
	size_t debug_name_size;
	abyssal_engine_status failure;       /**< Status of the failed creation (FAILED). */
	uint8_t state;                       /**< device_object_state. */
	retire_link retire;
	uint32_t slot;
} sampler_entry;

/** The run-time samplers of an engine. */
typedef struct sampler_store
{
	resource_pool pool;
	size_t renderer_offset;
	uint32_t pending_device;       /**< Samplers in DEVICE_OBJECT_PENDING. */
} sampler_store;

void sampler_store_init(sampler_store* store, engine_memory* memory, size_t renderer_part_size, uint32_t chunk_slots);

/** Take a slot, copy desc (validated) and its debug name. State PENDING.
 *  @return RETURN_SUCCESS or MEMORY_ALLOCATION_EXCEPTION (nothing kept). */
abyssal_engine_status sampler_store_add(sampler_store* store, const abyssal_engine_sampler_desc* desc, uint32_t* index);

sampler_entry* sampler_store_entry(const sampler_store* store, uint32_t index);
renderer_sampler* sampler_store_backend(const sampler_store* store, uint32_t index);
abyssal_engine_sampler sampler_store_handle(const sampler_store* store, uint32_t index);
int sampler_store_find(const sampler_store* store, abyssal_engine_sampler handle, uint32_t* index);
sampler_entry* sampler_store_entry_of_link(retire_link* link);
void sampler_store_set_state(sampler_store* store, sampler_entry* entry, device_object_state state);
void sampler_store_defer(sampler_store* store, uint32_t index);
void sampler_store_reclaim(sampler_store* store, uint32_t index);
void sampler_store_rollback(sampler_store* store, uint32_t index);
void sampler_store_remove(sampler_store* store, uint32_t index);
void sampler_store_destroy(sampler_store* store);

#endif /* _INC_SAMPLER_STORE_H_ */
