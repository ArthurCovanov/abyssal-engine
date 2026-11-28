/**
 * @file    texture_store.c
 * @brief   Run-time textures in a resource pool and their pending uploads
 *          (CPU side, see texture_store.h).
 *
 * @details Allocates only in texture_store_add (pool block, name copy) and
 *          texture_store_new_upload (record, CPU copy), through the engine
 *          host allocator. No Vulkan, no IO.
 *
 * @par Français
 *          Textures dans un pool de ressources et envois en attente (côté CPU).
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <string.h>

#include "rendering/texture/texture_store.h"

static size_t align_size(size_t value)
{
	const size_t alignment = ENGINE_MEMORY_DEFAULT_ALIGNMENT;
	return (value + (alignment - 1u)) & ~(alignment - 1u);
}

void texture_store_init(texture_store* store, engine_memory* memory, size_t texture_part_size, size_t buffer_part_size,
                        uint32_t chunk_slots)
{
	memset(store, 0, sizeof(*store));
	store->renderer_offset = align_size(sizeof(texture_entry));
	store->upload_backend_offset = align_size(sizeof(texture_upload));
	store->upload_record_size = store->upload_backend_offset + buffer_part_size;
	resource_pool_init(&(store->pool), memory, store->renderer_offset + texture_part_size, chunk_slots);
}

texture_entry* texture_store_entry(const texture_store* store, uint32_t index)
{
	return (texture_entry*)resource_pool_payload(&(store->pool), index);
}

renderer_texture* texture_store_backend(const texture_store* store, uint32_t index)
{
	return (renderer_texture*)((unsigned char*)resource_pool_payload(&(store->pool), index) + store->renderer_offset);
}

abyssal_engine_texture texture_store_handle(const texture_store* store, uint32_t index)
{
	abyssal_engine_texture handle;
	handle.id = resource_pool_handle(&(store->pool), index);
	return handle;
}

int texture_store_find(const texture_store* store, abyssal_engine_texture handle, uint32_t* index)
{
	return resource_pool_resolve(&(store->pool), handle.id, index);
}

texture_entry* texture_store_entry_of_link(retire_link* link)
{
	return (texture_entry*)((unsigned char*)link - offsetof(texture_entry, retire));
}

abyssal_engine_status texture_store_add(texture_store* store, const renderer_texture_desc* desc, const char* debug_name,
                                        uint32_t* index)
{
	uint32_t slot = 0;
	abyssal_engine_status status = resource_pool_acquire(&(store->pool), &slot);
	if(RETURN_SUCCESS != status)
		return status;
	texture_entry* entry = texture_store_entry(store, slot);
	if(NULL != debug_name)
	{
		const size_t size = strlen(debug_name) + 1u;
		entry->debug_name = (char*)engine_memory_alloc(store->pool.memory, MEMORY_CATEGORY_HOST, size, 1u);
		if(NULL == entry->debug_name)
		{
			resource_pool_rollback(&(store->pool), slot);
			return MEMORY_ALLOCATION_EXCEPTION;
		}
		memcpy(entry->debug_name, debug_name, size);
		entry->debug_name_size = size;
	}
	entry->desc = *desc;
	entry->state = DEVICE_OBJECT_PENDING;
	entry->failure = RETURN_SUCCESS;
	entry->slot = slot;
	store->pending_device++;
	*index = slot;
	return RETURN_SUCCESS;
}

void texture_store_set_state(texture_store* store, texture_entry* entry, device_object_state state)
{
	if(DEVICE_OBJECT_PENDING == entry->state)
		store->pending_device--;
	if(DEVICE_OBJECT_PENDING == state)
		store->pending_device++;
	entry->state = (uint8_t)state;
}

/** Release what the CPU part owns (name) and zero it. */
static void release_entry(texture_store* store, uint32_t index)
{
	texture_entry* entry = texture_store_entry(store, index);
	if(NULL != entry->debug_name)
		engine_memory_free(store->pool.memory, MEMORY_CATEGORY_HOST, entry->debug_name, entry->debug_name_size, 1u);
	if(DEVICE_OBJECT_PENDING == entry->state)
		store->pending_device--;
	memset(entry, 0, sizeof(*entry));
}

void texture_store_defer(texture_store* store, uint32_t index)
{
	resource_pool_defer(&(store->pool), index);
}

void texture_store_reclaim(texture_store* store, uint32_t index)
{
	release_entry(store, index);
	resource_pool_reclaim(&(store->pool), index);
}

void texture_store_rollback(texture_store* store, uint32_t index)
{
	release_entry(store, index);
	resource_pool_rollback(&(store->pool), index);
}

void texture_store_remove(texture_store* store, uint32_t index)
{
	release_entry(store, index);
	resource_pool_release(&(store->pool), index);
}

/* ------------------------------------------------------------------ */
/* Uploads                                                             */
/* ------------------------------------------------------------------ */

texture_upload* texture_store_new_upload(texture_store* store, texture_entry* target, texture_upload_kind kind, size_t cpu_size)
{
	texture_upload* upload = (texture_upload*)engine_memory_alloc(store->pool.memory, MEMORY_CATEGORY_HOST, store->upload_record_size,
	                                                             ENGINE_MEMORY_DEFAULT_ALIGNMENT);
	if(NULL == upload)
		return NULL;
	memset(upload, 0, store->upload_record_size);
	upload->target = target;
	upload->kind = (uint8_t)kind;
	if(0u != cpu_size)
	{
		upload->cpu_data = (unsigned char*)engine_memory_alloc(store->pool.memory, MEMORY_CATEGORY_STAGING, cpu_size,
		                                                       ENGINE_MEMORY_DEFAULT_ALIGNMENT);
		if(NULL == upload->cpu_data)
		{
			engine_memory_free(store->pool.memory, MEMORY_CATEGORY_HOST, upload, store->upload_record_size, ENGINE_MEMORY_DEFAULT_ALIGNMENT);
			return NULL;
		}
		upload->cpu_size = cpu_size;
	}
	return upload;
}

renderer_buffer* texture_store_upload_backend(const texture_store* store, const texture_upload* upload)
{
	return (renderer_buffer*)((unsigned char*)upload + store->upload_backend_offset);
}

void texture_store_free_upload_cpu(texture_store* store, texture_upload* upload)
{
	if(NULL == upload->cpu_data)
		return;
	engine_memory_free(store->pool.memory, MEMORY_CATEGORY_STAGING, upload->cpu_data, upload->cpu_size, ENGINE_MEMORY_DEFAULT_ALIGNMENT);
	upload->cpu_data = NULL;
	upload->cpu_size = 0;
}

void texture_store_free_upload(texture_store* store, texture_upload* upload)
{
	texture_store_free_upload_cpu(store, upload);
	engine_memory_free(store->pool.memory, MEMORY_CATEGORY_HOST, upload, store->upload_record_size, ENGINE_MEMORY_DEFAULT_ALIGNMENT);
}

texture_upload* texture_store_upload_of_link(retire_link* link)
{
	return (texture_upload*)((unsigned char*)link - offsetof(texture_upload, retire));
}

void texture_store_push_upload(texture_store* store, texture_upload* upload)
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

texture_upload* texture_store_take_uploads(texture_store* store)
{
	texture_upload* chain = store->uploads_head;
	texture_upload* upload = NULL;
	for(upload = chain; NULL != upload; upload = upload->next)
		upload->target->pending_uploads--;
	store->uploads_head = NULL;
	store->uploads_tail = NULL;
	store->upload_count = 0;
	return chain;
}

texture_upload* texture_store_take_uploads_of(texture_store* store, texture_entry* entry)
{
	texture_upload* taken_head = NULL;
	texture_upload* taken_tail = NULL;
	texture_upload* kept_tail = NULL;
	texture_upload* upload = store->uploads_head;
	store->uploads_head = NULL;
	store->uploads_tail = NULL;
	while(NULL != upload)
	{
		texture_upload* next = upload->next;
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

void texture_store_destroy(texture_store* store)
{
	const uint32_t count = resource_pool_slot_count(&(store->pool));
	uint32_t i = 0;
	for(i = 0; i < count; i++)
	{
		if(resource_pool_is_live(&(store->pool), i))
			texture_store_remove(store, i);
		else if(resource_pool_is_deferred(&(store->pool), i))
			texture_store_reclaim(store, i);
	}
	resource_pool_destroy(&(store->pool));
	store->pending_device = 0;
}
