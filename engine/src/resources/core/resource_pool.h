/**
 * @file    resource_pool.h
 * @brief   INTERNAL: generic dynamic pool of resource slots with generation
 *          handles (one instance per resource type, same code).
 *
 * @details Design DESIGN-0003 §3.3. Slots live in blocks ("chunks") of
 *          chunk_slots slots allocated through the engine host allocator
 *          (memory/allocator.h, category HOST) only when a slot is needed and
 *          none is free: on the creation path, never per frame. Chunks never
 *          move, so a payload pointer stays valid while its slot is live; the
 *          chunk directory doubles when full (new array + copy + release of
 *          the old one: no realloc). Release and rollback never allocate.
 *
 *          Handle id = generation (high 32 bits, >= 1) | slot index (low 32
 *          bits): id 0 is never valid. Resolution is O(1) without allocation
 *          (index -> chunk -> slot, then generation compare). The free list
 *          is FIFO (generations are consumed slowly). A slot whose generation
 *          would wrap is retired (never reused) so a stale handle can never
 *          become valid again. A handle of another pool is a different C
 *          handle type at the API level; at run time it is only rejected when
 *          its index or generation does not match.
 *
 * @par Français
 *          Pool générique et dynamique d'emplacements avec poignées à
 *          génération : blocs alloués au besoin, jamais déplacés ; libération
 *          sans allocation ; résolution O(1).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_RESOURCE_POOL_H_
#define _INC_RESOURCE_POOL_H_

#include <stddef.h>
#include <stdint.h>

#include "api/engine.h"
#include "memory/allocator.h"

/** End of the free list / no slot. Never a valid slot index. */
#define RESOURCE_POOL_NO_SLOT UINT32_MAX

/** Header in front of every payload. / En-tête devant chaque charge utile. */
typedef struct resource_slot_header
{
	uint32_t generation;  /**< Generation of the current or next handle of the slot (>= 1). */
	uint32_t next_free;   /**< Next slot of the free list (RESOURCE_POOL_NO_SLOT = last). */
	uint8_t live;         /**< 1 between acquire and release / rollback. */
	uint8_t retired;      /**< 1 once the generation is exhausted: never reused. */
	uint8_t deferred;     /**< 1 between resource_pool_defer and resource_pool_reclaim: handle
	                           already stale, payload kept (deferred destruction). */
} resource_slot_header;

/** A pool. Fields are read by tests; only the functions below modify them. */
typedef struct resource_pool
{
	engine_memory* memory;     /**< Host allocator + accounting of the owner (category HOST). */
	size_t payload_size;       /**< Bytes of payload per slot (zeroed at acquire). */
	size_t payload_offset;     /**< Bytes from a slot header to its payload. */
	size_t slot_size;          /**< Header + payload, rounded to ENGINE_MEMORY_DEFAULT_ALIGNMENT. */
	uint32_t chunk_slots;      /**< Slots per chunk (>= 1). */
	unsigned char** chunks;    /**< Chunk directory (chunk_capacity entries). */
	uint32_t chunk_count;      /**< Chunks allocated. */
	uint32_t chunk_capacity;   /**< Entries of the directory. */
	uint32_t free_head;        /**< First free slot (RESOURCE_POOL_NO_SLOT = none). */
	uint32_t free_tail;        /**< Last free slot. */
	uint32_t live_count;       /**< Live slots. */
	uint32_t retired_count;    /**< Retired slots. */
	uint32_t deferred_count;   /**< Slots between resource_pool_defer and resource_pool_reclaim. */
} resource_pool;

/**
 * @brief   Prepare an empty pool (no allocation). chunk_slots 0 is taken as 1.
 *
 * @par Français
 *          Prépare un pool vide (aucune allocation).
 */
void resource_pool_init(resource_pool* pool, engine_memory* memory, size_t payload_size, uint32_t chunk_slots);

/**
 * @brief   Take a free slot (FIFO), growing the pool by one chunk when none is
 *          free. The payload is zeroed. The handle of the slot
 *          (resource_pool_handle) is valid from now on.
 *
 * @par Français
 *          Prend un emplacement libre, en ajoutant un bloc s'il n'y en a pas.
 *
 * @param pool  Pool to allocate the slot from.
 * @param[out] index  Slot index.
 * @return  RETURN_SUCCESS or MEMORY_ALLOCATION_EXCEPTION (chunk or directory
 *          allocation failed, or 2^32 - 1 slots reached); the pool is then
 *          unchanged and still usable.
 */
abyssal_engine_status resource_pool_acquire(resource_pool* pool, uint32_t* index);

/**
 * @brief   Free a slot whose handle was published: generation + 1 (stale
 *          handles rejected), or retired when the generation would wrap.
 *          Never allocates.
 *
 * @par Français
 *          Libère un emplacement dont la poignée a été publiée.
 */
void resource_pool_release(resource_pool* pool, uint32_t index);

/**
 * @brief   First half of resource_pool_release for a deferred destruction:
 *          the handle becomes stale at once (generation + 1, or the slot is
 *          marked retired when the generation would wrap) but the slot is NOT
 *          free: its payload stays valid until resource_pool_reclaim. Never
 *          allocates.
 *
 * @par Français
 *          Poignée invalidée tout de suite, charge utile gardée jusqu'à
 *          resource_pool_reclaim (destruction différée).
 */
void resource_pool_defer(resource_pool* pool, uint32_t index);

/**
 * @brief   Second half: a deferred slot goes back to the free list (or stays
 *          retired forever when its generation is exhausted). Never allocates.
 *
 * @par Français
 *          L'emplacement différé redevient libre (ou reste retiré).
 */
void resource_pool_reclaim(resource_pool* pool, uint32_t index);

/** 1 when slot index (< resource_pool_slot_count) is deferred (stale handle, payload kept). */
int resource_pool_is_deferred(const resource_pool* pool, uint32_t index);

/**
 * @brief   Free a slot whose handle was never returned (failed creation):
 *          generation unchanged. Never allocates.
 *
 * @par Français
 *          Libère un emplacement dont la poignée n'a jamais été rendue.
 */
void resource_pool_rollback(resource_pool* pool, uint32_t index);

/** Payload of slot index (valid while the slot is live; never moves). */
void* resource_pool_payload(const resource_pool* pool, uint32_t index);

/** Handle id of slot index: generation << 32 | index (never 0). */
uint64_t resource_pool_handle(const resource_pool* pool, uint32_t index);

/**
 * @brief   Slot of a handle id, O(1), no allocation.
 *
 * @par Français
 *          Emplacement désigné par une poignée.
 *
 * @return  1 and *index when id names a live slot of this generation;
 *          0 otherwise (0, out of range, free, retired, stale).
 */
int resource_pool_resolve(const resource_pool* pool, uint64_t id, uint32_t* index);

/** Number of slot indices (chunks x chunk_slots): iteration bound. */
uint32_t resource_pool_slot_count(const resource_pool* pool);

/** 1 when slot index (< resource_pool_slot_count) is live. */
int resource_pool_is_live(const resource_pool* pool, uint32_t index);

/**
 * @brief   Release every chunk and the directory (the owner releases what
 *          its live payloads own first). The pool is empty and reusable.
 *
 * @par Français
 *          Libère tous les blocs et le répertoire.
 */
void resource_pool_destroy(resource_pool* pool);

#endif /* _INC_RESOURCE_POOL_H_ */
