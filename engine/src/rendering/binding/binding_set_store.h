/**
 * @file    binding_set_store.h
 * @brief   INTERNAL: binding sets created at run time, in a resource pool
 *          (CPU side, backend neutral) (engine API v13, DESIGN-0003 step S6).
 *
 * @details Each binding set is a slot of a resource_pool: a binding_set_entry
 *          (its cached layout, a copy of its entries in DESCRIPTOR order: entry
 *          i is descriptor i of the layout key, plus the list of its dynamic
 *          descriptors in dynamic offset order, state, debug name, the pool of
 *          its current descriptor set, the intrusive retire link) and, at
 *          renderer_offset, the backend part (renderer_binding_set). The
 *          entries live in ONE host allocation (binding_set_storage) built
 *          before it replaces the previous one, so an update that fails keeps
 *          the set unchanged. A descriptor set replaced by an update or by a
 *          growth of the transient ring is retired through a binding_set_retiree
 *          record (one HOST allocation: retire link + backend part), on the
 *          creation path (or the documented ring growth). Binding sets naming
 *          the transient ring are linked in a list (rewritten when the ring
 *          buffer is replaced). No Vulkan, no accounting beyond the host bytes.
 *
 * @par Français
 *          Binding sets créés à l'exécution dans un pool (côté CPU) : layout
 *          partagé, copie des entrées dans l'ordre des descripteurs, liste des
 *          descripteurs dynamiques, sets remplacés retirés par enregistrement,
 *          liste des sets qui nomment l'anneau transitoire.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_BINDING_SET_STORE_H_
#define _INC_BINDING_SET_STORE_H_

#include <stddef.h>
#include <stdint.h>

#include "api/engine.h"
#include "memory/allocator.h"
#include "rendering/binding/descriptor_pool_plan.h"
#include "rendering/binding/set_layout_cache.h"
#include "rendering/buffer/buffer_store.h"
#include "rendering/device_object_state.h"
#include "rendering/renderer.h"
#include "resources/core/resource_pool.h"
#include "resources/core/retire_queue.h"
#include "rendering/texture/sampler_store.h"
#include "rendering/texture/texture_store.h"

struct descriptor_pool_record;

/** The entries of a binding set (one host allocation). */
typedef struct binding_set_storage
{
	void* block;                                 /**< The allocation (NULL for an empty layout). */
	size_t size;                                 /**< Its bytes. */
	abyssal_engine_binding_set_entry* entries;   /**< entry_count entries, descriptor order. */
	uint32_t* dynamic_entries;                   /**< dynamic_count indices into entries, dynamic offset order. */
	uint32_t entry_count;
	uint32_t dynamic_count;
	uint8_t uses_ring;                           /**< An entry names the transient ring. */
} binding_set_storage;

/** CPU part of a binding set. */
typedef struct binding_set_entry
{
	set_layout_entry* layout;                    /**< Cached layout (one reference held). */
	binding_set_storage storage;                 /**< Entries. */
	char* debug_name;
	size_t debug_name_size;
	struct descriptor_pool_record* pool;         /**< Pool of the current descriptor set (NULL = none allocated). */
	abyssal_engine_status failure;               /**< Status of the failed creation on the device (FAILED). */
	uint8_t state;                               /**< device_object_state. */
	uint8_t updatable;                           /**< abyssal_engine_update_binding_set allowed. */
	uint8_t refs_valid;                          /**< Every named resource was alive at validated_epoch. */
	uint8_t in_ring_list;                        /**< Linked in the list of ring users. */
	uint8_t names_render_target;                 /**< A named texture is a RENDER_TARGET (API v14): its readiness and
	                                                  the targets of the pass are checked at bind. */
	uint64_t validated_epoch;                    /**< Destroy epoch of the last liveness check. */
	struct binding_set_entry* ring_next;         /**< Ring user list links. */
	struct binding_set_entry* ring_prev;
	retire_link retire;
	uint32_t slot;
} binding_set_entry;

/** A replaced descriptor set waiting for the GPU (one HOST allocation; backend part after it). */
typedef struct binding_set_retiree
{
	retire_link retire;
	struct descriptor_pool_record* pool;         /**< Pool the set goes back to. */
	descriptor_pool_counts need;                 /**< Counts given back to that pool. */
} binding_set_retiree;

/** The run-time binding sets of an engine. */
typedef struct binding_set_store
{
	resource_pool pool;
	size_t renderer_offset;
	size_t retiree_backend_offset;
	size_t retiree_size;
	binding_set_entry* ring_head;    /**< Binding sets whose entries name the transient ring (READY ones). */
	uint32_t pending_device;         /**< Binding sets in DEVICE_OBJECT_PENDING. */
} binding_set_store;

void binding_set_store_init(binding_set_store* store, engine_memory* memory, size_t renderer_part_size, uint32_t chunk_slots);

/**
 * @brief   Copy entries (checked by binding_entries_check against key) into a
 *          new storage in descriptor order, with the dynamic descriptor list.
 *
 * @return  RETURN_SUCCESS or MEMORY_ALLOCATION_EXCEPTION (out zeroed).
 */
abyssal_engine_status binding_set_store_build_storage(binding_set_store* store, const set_layout_key* key,
                                                      const abyssal_engine_binding_set_entry* entries, uint32_t count,
                                                      binding_set_storage* out);

/** Release a storage (no-op for a zeroed one) and zero it. */
void binding_set_store_free_storage(binding_set_store* store, binding_set_storage* storage);

/** Take a slot with layout (the caller's reference moves to it), storage
 *  (moved in) and the debug name copy. State PENDING. On failure nothing is
 *  taken (the caller keeps its reference and storage).
 *  @return RETURN_SUCCESS or MEMORY_ALLOCATION_EXCEPTION. */
abyssal_engine_status binding_set_store_add(binding_set_store* store, set_layout_entry* layout, binding_set_storage* storage,
                                            const char* debug_name, uint8_t updatable, uint32_t* index);

binding_set_entry* binding_set_store_entry(const binding_set_store* store, uint32_t index);
renderer_binding_set* binding_set_store_backend(const binding_set_store* store, uint32_t index);
abyssal_engine_binding_set binding_set_store_handle(const binding_set_store* store, uint32_t index);
int binding_set_store_find(const binding_set_store* store, abyssal_engine_binding_set handle, uint32_t* index);
binding_set_entry* binding_set_store_entry_of_link(retire_link* link);
void binding_set_store_set_state(binding_set_store* store, binding_set_entry* entry, device_object_state state);

/**
 * @brief   Every buffer, texture and sampler named by entry is still live:
 *          re-checked (O(entries), handle lookups only, no allocation) when
 *          epoch differs from entry->validated_epoch, cached otherwise.
 *
 * @return  1 when every named resource is live, 0 otherwise.
 */
int binding_set_store_refs_alive(binding_set_entry* entry, uint64_t epoch, const buffer_store* buffers, const texture_store* textures,
                                 const sampler_store* samplers);

/** Link / unlink entry in the ring user list (idempotent). */
void binding_set_store_link_ring(binding_set_store* store, binding_set_entry* entry);
void binding_set_store_unlink_ring(binding_set_store* store, binding_set_entry* entry);

/** Deferred destruction halves, rollback, teardown removal (layout reference
 *  NOT released here: the owner releases it). Never allocate. */
void binding_set_store_defer(binding_set_store* store, uint32_t index);
void binding_set_store_reclaim(binding_set_store* store, uint32_t index);
void binding_set_store_rollback(binding_set_store* store, uint32_t index);
void binding_set_store_remove(binding_set_store* store, uint32_t index);

/** New zeroed retiree record (HOST). @return NULL on failure. */
binding_set_retiree* binding_set_store_new_retiree(binding_set_store* store);
renderer_binding_set* binding_set_store_retiree_backend(const binding_set_store* store, const binding_set_retiree* retiree);
binding_set_retiree* binding_set_store_retiree_of_link(retire_link* link);
void binding_set_store_free_retiree(binding_set_store* store, binding_set_retiree* retiree);

/** Release every remaining slot (storage, names) and the pool (layouts and
 *  descriptor sets released by the owner first). */
void binding_set_store_destroy(binding_set_store* store);

#endif /* _INC_BINDING_SET_STORE_H_ */
