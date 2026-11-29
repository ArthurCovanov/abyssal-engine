/**
 * @file    buffer_store.h
 * @brief   INTERNAL: buffers created at run time, in a resource pool (CPU
 *          side, backend neutral), with their pending uploads and the list of
 *          DYNAMIC buffers whose frame copies differ.
 *
 * @details Each buffer is a slot of a resource_pool
 *          (resources/core/resource_pool.h): the payload holds a buffer_entry
 *          (description values, state, CPU copy while no device exists, the
 *          intrusive retire link: a destroy never allocates) and, at
 *          renderer_offset, the backend part (opaque here, renderer_buffer_size()
 *          bytes). An upload (STATIC update) is ONE host allocation holding a
 *          buffer_upload record and the backend part of its staging buffer;
 *          pending uploads form a FIFO recorded at the head of the next frame,
 *          then the record waits in the retire queue for its frame serial.
 *          Allocations: pool blocks, debug name copies and upload records
 *          (HOST), CPU copies of buffers created before the device (STAGING);
 *          all through engine_memory, on the creation path only. No Vulkan,
 *          no GPU accounting (core/engine_buffers.c does it).
 *
 * @par Français
 *          Buffers créés à l'exécution dans un pool de ressources (côté CPU) :
 *          état, copie CPU avant le device, maillon de retrait intrusif,
 *          envois (staging) en attente et liste des buffers DYNAMIC dont les
 *          copies par frame diffèrent.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_BUFFER_STORE_H_
#define _INC_BUFFER_STORE_H_

#include <stddef.h>
#include <stdint.h>

#include "api/engine.h"
#include "memory/allocator.h"
#include "rendering/renderer.h"
#include "resources/core/resource_pool.h"
#include "resources/core/retire_queue.h"

/** Life of a buffer's GPU storage. */
typedef enum buffer_state
{
	BUFFER_STATE_PENDING_DEVICE = 0,  /**< No device yet: data in the CPU copy, GPU buffer created with the device. */
	BUFFER_STATE_READY,               /**< GPU buffer bound to memory. */
	BUFFER_STATE_FAILED               /**< Its creation on the device failed: unusable until destroyed. */
} buffer_state;

/** CPU part of a buffer. / Partie CPU d'un buffer. */
typedef struct buffer_entry
{
	uint64_t size;                       /**< Bytes (desc.size). */
	uint32_t usage;                      /**< ABYSSAL_BUFFER_USAGE_* mask. */
	uint32_t update_rate;                /**< abyssal_engine_update_rate. */
	char* debug_name;                    /**< Copy of desc.debug_name (NULL = none). */
	size_t debug_name_size;              /**< Bytes of debug_name (terminator included). */
	unsigned char* shadow;               /**< CPU copy (size bytes) while PENDING_DEVICE, STAGING category. */
	size_t shadow_size;                  /**< Bytes of shadow. */
	uint64_t logical_bytes;              /**< GPU bytes counted (driver size, every copy) while READY. */
	abyssal_engine_status failure;       /**< Status of the failed creation (FAILED). */
	uint8_t state;                       /**< buffer_state. */
	uint8_t dirty;                       /**< In the dirty list (DYNAMIC copies differ). */
	uint8_t asset_owned;                 /**< Created by the asset layer (API v15): the public destroy refuses it. */
	uint32_t last_copy;                  /**< DYNAMIC: copy written last (complete). */
	uint64_t stale_begin[RENDERER_FRAMES_IN_FLIGHT];  /**< DYNAMIC: per copy, bytes [begin, end) older */
	uint64_t stale_end[RENDERER_FRAMES_IN_FLIGHT];    /**< than last_copy (begin == end: up to date). */
	struct buffer_entry* dirty_next;     /**< Dirty list link. */
	uint32_t pending_uploads;            /**< Uploads not recorded yet that target this buffer. */
	retire_link retire;                  /**< Intrusive retire queue link (allocated with the slot). */
	uint32_t slot;                       /**< Own slot index (found back from retire). */
} buffer_entry;

/** One STATIC update: staging buffer (backend part after the record) + target range. */
typedef struct buffer_upload
{
	retire_link retire;                  /**< Retire queue link once recorded. */
	struct buffer_upload* next;          /**< Pending FIFO / detached chain link. */
	buffer_entry* target;                /**< Buffer written (live while the upload is pending). */
	uint64_t offset;                     /**< Destination offset. */
	uint64_t size;                       /**< Bytes copied. */
	uint64_t logical_bytes;              /**< STAGING bytes counted for the staging buffer (0 = not counted). */
} buffer_upload;

/** The run-time buffers of an engine. */
typedef struct buffer_store
{
	resource_pool pool;            /**< One slot per buffer. */
	size_t renderer_offset;        /**< Payload offset of the backend part. */
	size_t upload_backend_offset;  /**< Offset of the staging backend part in an upload record. */
	size_t upload_record_size;     /**< Bytes of one upload record allocation. */
	buffer_upload* uploads_head;   /**< Pending uploads, oldest first. */
	buffer_upload* uploads_tail;
	uint32_t upload_count;         /**< Pending uploads. */
	buffer_entry* dirty_head;      /**< DYNAMIC buffers with stale copies. */
	uint32_t pending_device;       /**< Buffers in PENDING_DEVICE. */
} buffer_store;

/** Empty store (no allocation): backend parts of renderer_part_size bytes, pool blocks of chunk_slots. */
void buffer_store_init(buffer_store* store, engine_memory* memory, size_t renderer_part_size, uint32_t chunk_slots);

/**
 * @brief   Take a slot for desc (already validated) and copy its debug name.
 *          State PENDING_DEVICE, backend part zeroed, no CPU copy yet.
 *
 * @return  RETURN_SUCCESS or MEMORY_ALLOCATION_EXCEPTION (nothing kept).
 */
abyssal_engine_status buffer_store_add(buffer_store* store, const abyssal_engine_buffer_desc* desc, uint32_t* index);

buffer_entry* buffer_store_entry(const buffer_store* store, uint32_t index);
renderer_buffer* buffer_store_backend(const buffer_store* store, uint32_t index);
abyssal_engine_buffer buffer_store_handle(const buffer_store* store, uint32_t index);
/** 1 and *index when handle names a live buffer; 0 otherwise (0, stale, unknown). */
int buffer_store_find(const buffer_store* store, abyssal_engine_buffer handle, uint32_t* index);
buffer_entry* buffer_store_entry_of_link(retire_link* link);

/** Change the state of entry (keeps pending_device exact). */
void buffer_store_set_state(buffer_store* store, buffer_entry* entry, buffer_state state);

/** Allocate the CPU copy of a PENDING_DEVICE entry (size bytes, STAGING), filled
 *  from data or zeroed. @return RETURN_SUCCESS or MEMORY_ALLOCATION_EXCEPTION. */
abyssal_engine_status buffer_store_alloc_shadow(buffer_store* store, buffer_entry* entry, const void* data);
/** Release the CPU copy (no-op without one). */
void buffer_store_free_shadow(buffer_store* store, buffer_entry* entry);

/** Deferred destruction, first half: handle stale at once, slot kept (never allocates). */
void buffer_store_defer(buffer_store* store, uint32_t index);
/** Second half (or after a failed creation never published: rollback): release name + CPU copy, free the slot. */
void buffer_store_reclaim(buffer_store* store, uint32_t index);
void buffer_store_rollback(buffer_store* store, uint32_t index);
/** Release a live slot whose handle was published (teardown leak path). */
void buffer_store_remove(buffer_store* store, uint32_t index);

/* ---- Uploads ---- */

/** New zeroed upload record (HOST). @return NULL on allocation failure. */
buffer_upload* buffer_store_new_upload(buffer_store* store);
/** Backend part (staging renderer_buffer) of a record. */
renderer_buffer* buffer_store_upload_backend(const buffer_store* store, const buffer_upload* upload);
/** Release a record (its staging buffer released by the caller first). Never allocates. */
void buffer_store_free_upload(buffer_store* store, buffer_upload* upload);
buffer_upload* buffer_store_upload_of_link(retire_link* link);
/** Append to the pending FIFO (target->pending_uploads++). */
void buffer_store_push_upload(buffer_store* store, buffer_upload* upload);
/** Detach the whole pending FIFO (oldest first, linked by next); target counters decremented. */
buffer_upload* buffer_store_take_uploads(buffer_store* store);
/** Detach the pending uploads of entry (chain linked by next), keep the others in order. */
buffer_upload* buffer_store_take_uploads_of(buffer_store* store, buffer_entry* entry);

/* ---- DYNAMIC copies ---- */

/** Copy `copy` now holds [offset, offset + size) as written last: the other
 *  copies become stale on that range; the entry joins the dirty list. */
void buffer_store_mark_written(buffer_store* store, buffer_entry* entry, uint32_t copy, uint64_t offset, uint64_t size);
/** Remove entry from the dirty list (no-op when absent); stale ranges cleared. */
void buffer_store_unlink_dirty(buffer_store* store, buffer_entry* entry);

/** Release every remaining slot (names, CPU copies) and the pool; pending
 *  upload records must have been released by the owner. */
void buffer_store_destroy(buffer_store* store);

#endif /* _INC_BUFFER_STORE_H_ */
