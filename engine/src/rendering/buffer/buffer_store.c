/**
 * @file    buffer_store.c
 * @brief   Run-time buffers in a resource pool, pending uploads and dirty
 *          DYNAMIC buffers (CPU side, see buffer_store.h).
 *
 * @details Allocates only in buffer_store_add (pool block, name copy),
 *          buffer_store_alloc_shadow and buffer_store_new_upload, through the
 *          engine host allocator. No Vulkan, no IO.
 *
 * @par Français
 *          Buffers dans un pool de ressources, envois en attente, buffers
 *          DYNAMIC dont les copies diffèrent.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <string.h>

#include "rendering/buffer/buffer_store.h"

static size_t align_size(size_t value)
{
	const size_t alignment = ENGINE_MEMORY_DEFAULT_ALIGNMENT;
	return (value + (alignment - 1u)) & ~(alignment - 1u);
}

void buffer_store_init(buffer_store* store, engine_memory* memory, size_t renderer_part_size, uint32_t chunk_slots)
{
	memset(store, 0, sizeof(*store));
	store->renderer_offset = align_size(sizeof(buffer_entry));
	store->upload_backend_offset = align_size(sizeof(buffer_upload));
	store->upload_record_size = store->upload_backend_offset + renderer_part_size;
	resource_pool_init(&(store->pool), memory, store->renderer_offset + renderer_part_size, chunk_slots);
}

buffer_entry* buffer_store_entry(const buffer_store* store, uint32_t index)
{
	return (buffer_entry*)resource_pool_payload(&(store->pool), index);
}

renderer_buffer* buffer_store_backend(const buffer_store* store, uint32_t index)
{
	return (renderer_buffer*)((unsigned char*)resource_pool_payload(&(store->pool), index) + store->renderer_offset);
}

abyssal_engine_buffer buffer_store_handle(const buffer_store* store, uint32_t index)
{
	abyssal_engine_buffer handle;
	handle.id = resource_pool_handle(&(store->pool), index);
	return handle;
}

int buffer_store_find(const buffer_store* store, abyssal_engine_buffer handle, uint32_t* index)
{
	return resource_pool_resolve(&(store->pool), handle.id, index);
}

buffer_entry* buffer_store_entry_of_link(retire_link* link)
{
	return (buffer_entry*)((unsigned char*)link - offsetof(buffer_entry, retire));
}

abyssal_engine_status buffer_store_add(buffer_store* store, const abyssal_engine_buffer_desc* desc, uint32_t* index)
{
	uint32_t slot = 0;
	abyssal_engine_status status = resource_pool_acquire(&(store->pool), &slot);
	if(RETURN_SUCCESS != status)
		return status;
	buffer_entry* entry = buffer_store_entry(store, slot);
	if(NULL != desc->debug_name)
	{
		const size_t size = strlen(desc->debug_name) + 1u;
		entry->debug_name = (char*)engine_memory_alloc(store->pool.memory, MEMORY_CATEGORY_HOST, size, 1u);
		if(NULL == entry->debug_name)
		{
			resource_pool_rollback(&(store->pool), slot);
			return MEMORY_ALLOCATION_EXCEPTION;
		}
		memcpy(entry->debug_name, desc->debug_name, size);
		entry->debug_name_size = size;
	}
	entry->size = desc->size;
	entry->usage = desc->usage;
	entry->update_rate = (uint32_t)desc->update_rate;
	entry->state = BUFFER_STATE_PENDING_DEVICE;
	entry->failure = RETURN_SUCCESS;
	entry->slot = slot;
	store->pending_device++;
	*index = slot;
	return RETURN_SUCCESS;
}

void buffer_store_set_state(buffer_store* store, buffer_entry* entry, buffer_state state)
{
	if(BUFFER_STATE_PENDING_DEVICE == entry->state)
		store->pending_device--;
	if(BUFFER_STATE_PENDING_DEVICE == state)
		store->pending_device++;
	entry->state = (uint8_t)state;
}

abyssal_engine_status buffer_store_alloc_shadow(buffer_store* store, buffer_entry* entry, const void* data)
{
	const size_t size = (size_t)entry->size;
	entry->shadow = (unsigned char*)engine_memory_alloc(store->pool.memory, MEMORY_CATEGORY_STAGING, size, ENGINE_MEMORY_DEFAULT_ALIGNMENT);
	if(NULL == entry->shadow)
		return MEMORY_ALLOCATION_EXCEPTION;
	entry->shadow_size = size;
	if(NULL != data)
		memcpy(entry->shadow, data, size);
	else
		memset(entry->shadow, 0, size);
	return RETURN_SUCCESS;
}

void buffer_store_free_shadow(buffer_store* store, buffer_entry* entry)
{
	if(NULL == entry->shadow)
		return;
	engine_memory_free(store->pool.memory, MEMORY_CATEGORY_STAGING, entry->shadow, entry->shadow_size, ENGINE_MEMORY_DEFAULT_ALIGNMENT);
	entry->shadow = NULL;
	entry->shadow_size = 0;
}

/** Release what the CPU part owns (name, CPU copy) and zero it. */
static void release_entry(buffer_store* store, uint32_t index)
{
	buffer_entry* entry = buffer_store_entry(store, index);
	buffer_store_unlink_dirty(store, entry);
	buffer_store_free_shadow(store, entry);
	if(NULL != entry->debug_name)
		engine_memory_free(store->pool.memory, MEMORY_CATEGORY_HOST, entry->debug_name, entry->debug_name_size, 1u);
	if(BUFFER_STATE_PENDING_DEVICE == entry->state)
		store->pending_device--;
	memset(entry, 0, sizeof(*entry));
}

void buffer_store_defer(buffer_store* store, uint32_t index)
{
	resource_pool_defer(&(store->pool), index);
}

void buffer_store_reclaim(buffer_store* store, uint32_t index)
{
	release_entry(store, index);
	resource_pool_reclaim(&(store->pool), index);
}

void buffer_store_rollback(buffer_store* store, uint32_t index)
{
	release_entry(store, index);
	resource_pool_rollback(&(store->pool), index);
}

void buffer_store_remove(buffer_store* store, uint32_t index)
{
	release_entry(store, index);
	resource_pool_release(&(store->pool), index);
}

/* ------------------------------------------------------------------ */
/* Uploads                                                             */
/* ------------------------------------------------------------------ */

buffer_upload* buffer_store_new_upload(buffer_store* store)
{
	buffer_upload* upload = (buffer_upload*)engine_memory_alloc(store->pool.memory, MEMORY_CATEGORY_HOST, store->upload_record_size,
	                                                           ENGINE_MEMORY_DEFAULT_ALIGNMENT);
	if(NULL != upload)
		memset(upload, 0, store->upload_record_size);
	return upload;
}

renderer_buffer* buffer_store_upload_backend(const buffer_store* store, const buffer_upload* upload)
{
	return (renderer_buffer*)((unsigned char*)upload + store->upload_backend_offset);
}

void buffer_store_free_upload(buffer_store* store, buffer_upload* upload)
{
	engine_memory_free(store->pool.memory, MEMORY_CATEGORY_HOST, upload, store->upload_record_size, ENGINE_MEMORY_DEFAULT_ALIGNMENT);
}

buffer_upload* buffer_store_upload_of_link(retire_link* link)
{
	return (buffer_upload*)((unsigned char*)link - offsetof(buffer_upload, retire));
}

void buffer_store_push_upload(buffer_store* store, buffer_upload* upload)
{
	upload->next = NULL;
	if(NULL == store->uploads_tail)
		store->uploads_head = upload;
	else
		store->uploads_tail->next = upload;
	store->uploads_tail = upload;
	store->upload_count++;
	upload->target->pending_uploads++;
}

buffer_upload* buffer_store_take_uploads(buffer_store* store)
{
	buffer_upload* chain = store->uploads_head;
	buffer_upload* upload = NULL;
	for(upload = chain; NULL != upload; upload = upload->next)
		upload->target->pending_uploads--;
	store->uploads_head = NULL;
	store->uploads_tail = NULL;
	store->upload_count = 0;
	return chain;
}

buffer_upload* buffer_store_take_uploads_of(buffer_store* store, buffer_entry* entry)
{
	buffer_upload* taken_head = NULL;
	buffer_upload* taken_tail = NULL;
	buffer_upload* kept_tail = NULL;
	buffer_upload* upload = store->uploads_head;
	store->uploads_head = NULL;
	store->uploads_tail = NULL;
	while(NULL != upload)
	{
		buffer_upload* next = upload->next;
		upload->next = NULL;
		if(upload->target == entry)
		{
			entry->pending_uploads--;
			store->upload_count--;
			if(NULL == taken_tail)
				taken_head = upload;
			else
				taken_tail->next = upload;
			taken_tail = upload;
		}
		else
		{
			if(NULL == kept_tail)
				store->uploads_head = upload;
			else
				kept_tail->next = upload;
			kept_tail = upload;
		}
		upload = next;
	}
	store->uploads_tail = kept_tail;
	return taken_head;
}

/* ------------------------------------------------------------------ */
/* DYNAMIC copies                                                      */
/* ------------------------------------------------------------------ */

void buffer_store_mark_written(buffer_store* store, buffer_entry* entry, uint32_t copy, uint64_t offset, uint64_t size)
{
	uint32_t c = 0;
	const uint64_t end = offset + size;
	entry->last_copy = copy;
	for(c = 0; c < RENDERER_FRAMES_IN_FLIGHT; c++)
	{
		if(c == copy)
			continue;
		// Union of the stale ranges (one interval: may cover a few bytes too many, never too few)
		// Union des plages périmées (un seul intervalle : parfois un peu trop, jamais pas assez)
		if(entry->stale_begin[c] == entry->stale_end[c])
		{
			entry->stale_begin[c] = offset;
			entry->stale_end[c] = end;
		}
		else
		{
			if(offset < entry->stale_begin[c])
				entry->stale_begin[c] = offset;
			if(end > entry->stale_end[c])
				entry->stale_end[c] = end;
		}
	}
	if(!entry->dirty)
	{
		entry->dirty = 1;
		entry->dirty_next = store->dirty_head;
		store->dirty_head = entry;
	}
}

void buffer_store_unlink_dirty(buffer_store* store, buffer_entry* entry)
{
	buffer_entry** link = &(store->dirty_head);
	uint32_t c = 0;
	if(!entry->dirty)
		return;
	while(NULL != *link && *link != entry)
		link = &((*link)->dirty_next);
	if(NULL != *link)
		*link = entry->dirty_next;
	entry->dirty = 0;
	entry->dirty_next = NULL;
	for(c = 0; c < RENDERER_FRAMES_IN_FLIGHT; c++)
	{
		entry->stale_begin[c] = 0;
		entry->stale_end[c] = 0;
	}
}

void buffer_store_destroy(buffer_store* store)
{
	const uint32_t count = resource_pool_slot_count(&(store->pool));
	uint32_t i = 0;
	for(i = 0; i < count; i++)
	{
		if(resource_pool_is_live(&(store->pool), i))
			buffer_store_remove(store, i);
		else if(resource_pool_is_deferred(&(store->pool), i))
			buffer_store_reclaim(store, i);
	}
	resource_pool_destroy(&(store->pool));
	store->dirty_head = NULL;
	store->pending_device = 0;
}
