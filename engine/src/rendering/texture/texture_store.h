/**
 * @file    texture_store.h
 * @brief   INTERNAL: textures created at run time, in a resource pool (CPU
 *          side, backend neutral), with their pending uploads (engine API
 *          v13, DESIGN-0003 step S6).
 *
 * @details Each texture is a slot of a resource_pool: the payload holds a
 *          texture_entry (resolved description, state, debug name, the
 *          intrusive retire link: a destroy never allocates) and, at
 *          renderer_offset, the backend part (renderer_texture_size() bytes).
 *          An upload is ONE host allocation holding a texture_upload record
 *          and the backend part of its staging buffer (unused for an
 *          INITIALIZE record, which only moves a texture without data to the
 *          shader-read layout). Before the device exists, the bytes of an
 *          upload wait in a CPU copy (STAGING category); the staging buffer is
 *          created with the texture. Pending uploads form a FIFO recorded at
 *          the head of the next frame, then each record waits in the retire
 *          queue for its frame serial. Allocations (HOST: pool blocks, names,
 *          records; STAGING: CPU copies) go through engine_memory, on the
 *          creation path only. No Vulkan, no GPU accounting
 *          (core/engine_textures.c does it).
 *
 * @par Français
 *          Textures créées à l'exécution dans un pool (côté CPU) : état, nom,
 *          maillon de retrait intrusif, envois en attente (copie CPU avant le
 *          device, puis staging).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_TEXTURE_STORE_H_
#define _INC_TEXTURE_STORE_H_

#include <stddef.h>
#include <stdint.h>

#include "api/engine.h"
#include "memory/allocator.h"
#include "rendering/device_object_state.h"
#include "rendering/renderer.h"
#include "resources/core/resource_pool.h"
#include "resources/core/retire_queue.h"

/** CPU part of a texture. / Partie CPU d'une texture. */
typedef struct texture_entry
{
	renderer_texture_desc desc;          /**< Resolved description (mip_levels = level count). */
	char* debug_name;                    /**< Copy of desc.debug_name (NULL = none). */
	size_t debug_name_size;
	uint64_t logical_bytes;              /**< GPU bytes counted: estimate while PENDING, driver size when READY. */
	abyssal_engine_status failure;       /**< Status of the failed creation (FAILED). */
	uint8_t state;                       /**< device_object_state. */
	uint32_t pending_uploads;            /**< Uploads not recorded yet that target this texture. */
	uint8_t asset_owned;                 /**< Created by the asset layer (API v15): the public destroy refuses it. */
	uint8_t swapchain_sized;             /**< ABYSSAL_TEXTURE_SIZE_SWAPCHAIN render target (API v14): desc width / height =
	                                          the swapchain extent it was built for (0 x 0 before any swapchain). */
	retire_link retire;                  /**< Intrusive retire queue link (allocated with the slot). */
	uint32_t slot;                       /**< Own slot index. */
} texture_entry;

/** What an upload record does. */
typedef enum texture_upload_kind
{
	TEXTURE_UPLOAD_COPY = 0,     /**< Copy region from the staging buffer (+ mip regeneration). */
	TEXTURE_UPLOAD_INITIALIZE    /**< Only the transition of a texture without data to the shader-read layout. */
} texture_upload_kind;

/** One pending or recorded texture upload. */
typedef struct texture_upload
{
	retire_link retire;                  /**< Retire queue link once recorded. */
	struct texture_upload* next;         /**< Pending FIFO / detached chain link. */
	texture_entry* target;               /**< Texture written (live while the upload is pending). */
	abyssal_engine_texture_region region; /**< Region written (COPY). */
	uint8_t kind;                        /**< texture_upload_kind. */
	uint8_t regenerate_mips;             /**< COPY of level 0 of a texture generating its mips. */
	uint64_t logical_bytes;              /**< STAGING bytes counted for the staging buffer (0 = none yet). */
	unsigned char* cpu_data;             /**< Bytes waiting for the device (STAGING host memory), NULL otherwise. */
	size_t cpu_size;                     /**< Bytes of cpu_data (= the tightly packed region). */
} texture_upload;

/** The run-time textures of an engine. */
typedef struct texture_store
{
	resource_pool pool;            /**< One slot per texture. */
	size_t renderer_offset;        /**< Payload offset of the backend part. */
	size_t upload_backend_offset;  /**< Offset of the staging backend part in an upload record. */
	size_t upload_record_size;     /**< Bytes of one upload record allocation. */
	texture_upload* uploads_head;  /**< Pending uploads, oldest first. */
	texture_upload* uploads_tail;
	uint32_t upload_count;         /**< Pending uploads. */
	uint32_t pending_device;       /**< Textures in DEVICE_OBJECT_PENDING. */
	uint32_t sized_width;          /**< Swapchain extent the swapchain-sized textures were last built for. */
	uint32_t sized_height;
	uint8_t sized_check;           /**< A swapchain-sized texture waits for its first image (engine_textures_follow_swapchain). */
} texture_store;

/** Empty store (no allocation): backend parts of texture_part_size bytes, staging parts of buffer_part_size. */
void texture_store_init(texture_store* store, engine_memory* memory, size_t texture_part_size, size_t buffer_part_size,
                        uint32_t chunk_slots);

/** Take a slot for desc (resolved) and copy debug_name. State PENDING, backend
 *  part zeroed. @return RETURN_SUCCESS or MEMORY_ALLOCATION_EXCEPTION (nothing kept). */
abyssal_engine_status texture_store_add(texture_store* store, const renderer_texture_desc* desc, const char* debug_name,
                                        uint32_t* index);

texture_entry* texture_store_entry(const texture_store* store, uint32_t index);
renderer_texture* texture_store_backend(const texture_store* store, uint32_t index);
abyssal_engine_texture texture_store_handle(const texture_store* store, uint32_t index);
/** 1 and *index when handle names a live texture; 0 otherwise. */
int texture_store_find(const texture_store* store, abyssal_engine_texture handle, uint32_t* index);
texture_entry* texture_store_entry_of_link(retire_link* link);

/** Change the state of entry (keeps pending_device exact). */
void texture_store_set_state(texture_store* store, texture_entry* entry, device_object_state state);

/** Deferred destruction, first half: handle stale at once, slot kept. Never allocates. */
void texture_store_defer(texture_store* store, uint32_t index);
/** Second half: release the name, free the slot. Never allocates. */
void texture_store_reclaim(texture_store* store, uint32_t index);
/** Free a slot whose handle was never returned. */
void texture_store_rollback(texture_store* store, uint32_t index);
/** Release a live slot whose handle was published (teardown leak path). */
void texture_store_remove(texture_store* store, uint32_t index);

/* ---- Uploads ---- */

/** New zeroed upload record (HOST) of kind for target; with cpu_size > 0 a CPU
 *  copy of cpu_size bytes (STAGING) is allocated too (cpu_data). @return NULL
 *  on allocation failure (nothing kept). */
texture_upload* texture_store_new_upload(texture_store* store, texture_entry* target, texture_upload_kind kind, size_t cpu_size);
/** Backend part (staging renderer_buffer) of a record. */
renderer_buffer* texture_store_upload_backend(const texture_store* store, const texture_upload* upload);
/** Release the CPU copy of a record (no-op without one). */
void texture_store_free_upload_cpu(texture_store* store, texture_upload* upload);
/** Release a record and its CPU copy (its staging buffer released by the caller first). Never allocates. */
void texture_store_free_upload(texture_store* store, texture_upload* upload);
texture_upload* texture_store_upload_of_link(retire_link* link);
/** Append to the pending FIFO (target->pending_uploads++). */
void texture_store_push_upload(texture_store* store, texture_upload* upload);
/** Detach the whole pending FIFO (oldest first, linked by next); target counters decremented. */
texture_upload* texture_store_take_uploads(texture_store* store);
/** Detach the pending uploads of entry (chain linked by next), keep the others in order. */
texture_upload* texture_store_take_uploads_of(texture_store* store, texture_entry* entry);

/** Release every remaining slot (names) and the pool; pending upload records
 *  must have been released by the owner. */
void texture_store_destroy(texture_store* store);

#endif /* _INC_TEXTURE_STORE_H_ */
