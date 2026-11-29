/**
 * @file    engine_bindings.h
 * @brief   INTERNAL: binding sets, the set layout cache wiring and the
 *          extensible descriptor pools of an engine instance (engine API v13,
 *          DESIGN-0003 step S6).
 *
 * @details Binding sets go through the central lifecycle: validate (layout
 *          key, entries, handles, ranges against the device limits or the
 *          limits every Vulkan device guarantees before the device exists) ->
 *          set layout reference (cache by content) -> slot + entry copy (HOST)
 *          -> descriptor set from the pools and descriptor writes (device
 *          present) -> handle; every step has its inverse. Descriptor pools
 *          form an EXTENSIBLE list: a set goes to the first pool with room, a
 *          new pool (engine_tuning.descriptor_pool_sets x
 *          descriptor_pool_descriptors_per_set, or the size of a larger set)
 *          is created when none has; a pool emptied by retired sets is
 *          destroyed when more than engine_tuning.descriptor_pools_empty_kept
 *          pools are empty. Destroyed binding sets and replaced descriptor
 *          sets (update, ring growth) wait in the retire queue. Pipelines take
 *          one reference per set of their layout (engine_bindings_acquire_
 *          pipeline_layouts) so equal layouts are ONE Vulkan object, and a
 *          binding set is compatible with a pipeline set by pointer equality.
 *          Set layouts are released when their last reference goes (always
 *          after the GPU finished with what used them: retire handlers,
 *          rollbacks). Only data types here (core/engine_core.h includes it).
 *
 * @par Français
 *          Binding sets, cache des layouts de sets et pools de descripteurs
 *          extensibles de l'instance.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ENGINE_BINDINGS_H_
#define _INC_ENGINE_BINDINGS_H_

#include <stddef.h>
#include <stdint.h>

#include "api/engine.h"
#include "rendering/binding/descriptor_pool_plan.h"

struct set_layout_entry;
struct pipeline_entry;

/** One descriptor pool: a HOST allocation holding this record then the backend part. */
typedef struct descriptor_pool_record
{
	struct descriptor_pool_record* next;  /**< List link. */
	descriptor_pool_counts capacity;      /**< What the pool was created for. */
	descriptor_pool_counts used;          /**< Sets and descriptors allocated from it. */
} descriptor_pool_record;

/** The descriptor pools of an engine (extensible list). */
typedef struct engine_descriptor_pools
{
	descriptor_pool_record* head;         /**< Pools, newest first. */
	size_t backend_offset;                /**< Offset of the backend part in a record allocation. */
	size_t record_size;                   /**< Bytes of one record allocation. */
	uint32_t count;                       /**< Pools alive. */
	uint32_t empty;                       /**< Pools without any set. */
	uint32_t sets;                        /**< Descriptor sets allocated (live binding sets + sets waiting for the GPU). */
} engine_descriptor_pools;

/** Stores, cache, pool list, retire handlers (no allocation). */
void engine_bindings_init(abyssal_engine* engine);

/** Pipeline creation: one cache reference per set of its layout (entry->set_layouts).
 *  @return RETURN_SUCCESS, GRAPHICS_PIPELINE_LAYOUT_EXCEPTION family (key build) or MEMORY_ALLOCATION_EXCEPTION (nothing kept). */
abyssal_engine_status engine_bindings_acquire_pipeline_layouts(abyssal_engine* engine, struct pipeline_entry* entry);

/** Release the references of a pipeline (destroyed after the GPU finished, rollback, teardown). */
void engine_bindings_release_pipeline_layouts(abyssal_engine* engine, struct pipeline_entry* entry);

abyssal_engine_status engine_core_create_binding_set(abyssal_engine* engine, const abyssal_engine_binding_set_desc* desc,
                                                     abyssal_engine_binding_set* out);
abyssal_engine_status engine_core_update_binding_set(abyssal_engine* engine, abyssal_engine_binding_set set,
                                                     const abyssal_engine_binding_set_entry* entries, uint32_t entry_count);
abyssal_engine_status engine_core_destroy_binding_set(abyssal_engine* engine, abyssal_engine_binding_set set);
abyssal_engine_status engine_core_binding_set_status(const abyssal_engine* engine, abyssal_engine_binding_set set);

/** Device arrival (after textures, samplers and the ring): descriptor sets of the PENDING binding sets. */
void engine_bindings_materialize_pending(abyssal_engine* engine);

/**
 * Ring growth, first half (before the new buffer replaces the old one): one
 * new descriptor set + retiree record per READY binding set naming the ring,
 * chained in *prepared. On failure nothing is kept.
 * @return RETURN_SUCCESS, MEMORY_ALLOCATION_EXCEPTION or GPU_OUT_OF_MEMORY_EXCEPTION.
 */
abyssal_engine_status engine_bindings_prepare_ring_users(abyssal_engine* engine, void** prepared);

/** Ring growth, second half (engine->transient.view names the new buffer):
 *  write the new sets, swap them in, retire the old ones by frame serial. */
void engine_bindings_commit_ring_users(abyssal_engine* engine, void* prepared);

/** Teardown (device idle, retire queue flushed): leaked binding sets (WARNING each), pools, set layouts. */
void engine_bindings_teardown(abyssal_engine* engine);

/**
 * Rewrite in place the descriptors of every READY binding set naming a render
 * target texture whose resources all have their image (API v14). Called after
 * swapchain-sized render targets were recreated: the device is idle, no
 * command buffer uses the sets. Never allocates.
 */
void engine_bindings_rewrite_render_targets(abyssal_engine* engine);

#endif /* _INC_ENGINE_BINDINGS_H_ */
