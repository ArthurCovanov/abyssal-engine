/**
 * @file    sampler_store.c
 * @brief   Run-time samplers in a resource pool (CPU side, see sampler_store.h).
 *
 * @par Français
 *          Samplers dans un pool de ressources (côté CPU).
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <string.h>

#include "rendering/texture/sampler_store.h"

static size_t align_size(size_t value)
{
	const size_t alignment = ENGINE_MEMORY_DEFAULT_ALIGNMENT;
	return (value + (alignment - 1u)) & ~(alignment - 1u);
}

void sampler_store_init(sampler_store* store, engine_memory* memory, size_t renderer_part_size, uint32_t chunk_slots)
{
	memset(store, 0, sizeof(*store));
	store->renderer_offset = align_size(sizeof(sampler_entry));
	resource_pool_init(&(store->pool), memory, store->renderer_offset + renderer_part_size, chunk_slots);
}

sampler_entry* sampler_store_entry(const sampler_store* store, uint32_t index)
{
	return (sampler_entry*)resource_pool_payload(&(store->pool), index);
}

renderer_sampler* sampler_store_backend(const sampler_store* store, uint32_t index)
{
	return (renderer_sampler*)((unsigned char*)resource_pool_payload(&(store->pool), index) + store->renderer_offset);
}

abyssal_engine_sampler sampler_store_handle(const sampler_store* store, uint32_t index)
{
	abyssal_engine_sampler handle;
	handle.id = resource_pool_handle(&(store->pool), index);
	return handle;
}

int sampler_store_find(const sampler_store* store, abyssal_engine_sampler handle, uint32_t* index)
{
	return resource_pool_resolve(&(store->pool), handle.id, index);
}

sampler_entry* sampler_store_entry_of_link(retire_link* link)
{
	return (sampler_entry*)((unsigned char*)link - offsetof(sampler_entry, retire));
}

abyssal_engine_status sampler_store_add(sampler_store* store, const abyssal_engine_sampler_desc* desc, uint32_t* index)
{
	uint32_t slot = 0;
	abyssal_engine_status status = resource_pool_acquire(&(store->pool), &slot);
	if(RETURN_SUCCESS != status)
		return status;
	sampler_entry* entry = sampler_store_entry(store, slot);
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
	entry->desc = *desc;
	entry->desc.debug_name = entry->debug_name;
	entry->state = DEVICE_OBJECT_PENDING;
	entry->failure = RETURN_SUCCESS;
	entry->slot = slot;
	store->pending_device++;
	*index = slot;
	return RETURN_SUCCESS;
}

void sampler_store_set_state(sampler_store* store, sampler_entry* entry, device_object_state state)
{
	if(DEVICE_OBJECT_PENDING == entry->state)
		store->pending_device--;
	if(DEVICE_OBJECT_PENDING == state)
		store->pending_device++;
	entry->state = (uint8_t)state;
}

static void release_entry(sampler_store* store, uint32_t index)
{
	sampler_entry* entry = sampler_store_entry(store, index);
	if(NULL != entry->debug_name)
		engine_memory_free(store->pool.memory, MEMORY_CATEGORY_HOST, entry->debug_name, entry->debug_name_size, 1u);
	if(DEVICE_OBJECT_PENDING == entry->state)
		store->pending_device--;
	memset(entry, 0, sizeof(*entry));
}

void sampler_store_defer(sampler_store* store, uint32_t index)
{
	resource_pool_defer(&(store->pool), index);
}

void sampler_store_reclaim(sampler_store* store, uint32_t index)
{
	release_entry(store, index);
	resource_pool_reclaim(&(store->pool), index);
}

void sampler_store_rollback(sampler_store* store, uint32_t index)
{
	release_entry(store, index);
	resource_pool_rollback(&(store->pool), index);
}

void sampler_store_remove(sampler_store* store, uint32_t index)
{
	release_entry(store, index);
	resource_pool_release(&(store->pool), index);
}

void sampler_store_destroy(sampler_store* store)
{
	const uint32_t count = resource_pool_slot_count(&(store->pool));
	uint32_t i = 0;
	for(i = 0; i < count; i++)
	{
		if(resource_pool_is_live(&(store->pool), i))
			sampler_store_remove(store, i);
		else if(resource_pool_is_deferred(&(store->pool), i))
			sampler_store_reclaim(store, i);
	}
	resource_pool_destroy(&(store->pool));
	store->pending_device = 0;
}
