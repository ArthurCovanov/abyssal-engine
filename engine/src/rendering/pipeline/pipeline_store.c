/**
 * @file    pipeline_store.c
 * @brief   Run-time graphics pipelines in a resource pool (CPU side).
 *
 * @details Allocates only in pipeline_store_add (pool block when no slot is
 *          free, exact-size copy of the description), through the engine
 *          host allocator. No Vulkan, no IO.
 *
 * @par Français
 *          Pipelines créés à l'exécution dans un pool de ressources.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <string.h>

#include "memory/arena.h"
#include "rendering/description/graphics_pipeline_description.h"
#include "rendering/pipeline/pipeline_store.h"

void pipeline_store_init(pipeline_store* store, engine_memory* memory, size_t renderer_part_size, uint32_t chunk_slots)
{
	const size_t alignment = ENGINE_MEMORY_DEFAULT_ALIGNMENT;
	store->renderer_offset = (sizeof(pipeline_entry) + (alignment - 1u)) & ~(alignment - 1u);
	resource_pool_init(&(store->pool), memory, store->renderer_offset + renderer_part_size, chunk_slots);
}

pipeline_entry* pipeline_store_entry(const pipeline_store* store, uint32_t index)
{
	return (pipeline_entry*)resource_pool_payload(&(store->pool), index);
}

void* pipeline_store_backend(const pipeline_store* store, uint32_t index)
{
	return (unsigned char*)resource_pool_payload(&(store->pool), index) + store->renderer_offset;
}

abyssal_engine_status pipeline_store_add(pipeline_store* store, const abyssal_engine_graphics_pipeline_desc* desc, uint32_t* index)
{
	uint32_t slot = 0;
	abyssal_engine_status status = resource_pool_acquire(&(store->pool), &slot);
	if(RETURN_SUCCESS != status)
		return status;
	pipeline_entry* entry = pipeline_store_entry(store, slot);
	const size_t size = graphics_pipeline_desc_copy_size(desc);
	entry->copy = engine_memory_alloc(store->pool.memory, MEMORY_CATEGORY_HOST, size, ENGINE_MEMORY_DEFAULT_ALIGNMENT);
	if(NULL == entry->copy)
	{
		resource_pool_rollback(&(store->pool), slot);
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	entry->copy_size = size;
	entry->slot = slot;
	engine_arena arena;
	engine_arena_init(&arena, entry->copy, size);
	entry->desc = graphics_pipeline_desc_copy(&arena, desc);
	*index = slot;
	return RETURN_SUCCESS;
}

abyssal_engine_graphics_pipeline pipeline_store_handle(const pipeline_store* store, uint32_t index)
{
	abyssal_engine_graphics_pipeline handle;
	handle.id = resource_pool_handle(&(store->pool), index);
	return handle;
}

int pipeline_store_find(const pipeline_store* store, abyssal_engine_graphics_pipeline handle, uint32_t* index)
{
	return resource_pool_resolve(&(store->pool), handle.id, index);
}

/** Release the copy of a live slot. */
static void release_copy(pipeline_store* store, uint32_t index)
{
	pipeline_entry* entry = pipeline_store_entry(store, index);
	engine_memory_free(store->pool.memory, MEMORY_CATEGORY_HOST, entry->copy, entry->copy_size, ENGINE_MEMORY_DEFAULT_ALIGNMENT);
	memset(entry, 0, sizeof(*entry));
}

void pipeline_store_remove(pipeline_store* store, uint32_t index)
{
	release_copy(store, index);
	resource_pool_release(&(store->pool), index);
}

void pipeline_store_defer(pipeline_store* store, uint32_t index)
{
	resource_pool_defer(&(store->pool), index);
}

pipeline_entry* pipeline_store_entry_of_link(retire_link* link)
{
	return (pipeline_entry*)((unsigned char*)link - offsetof(pipeline_entry, retire));
}

void pipeline_store_reclaim(pipeline_store* store, uint32_t index)
{
	release_copy(store, index);
	resource_pool_reclaim(&(store->pool), index);
}

void pipeline_store_rollback(pipeline_store* store, uint32_t index)
{
	release_copy(store, index);
	resource_pool_rollback(&(store->pool), index);
}

void pipeline_store_destroy(pipeline_store* store)
{
	const uint32_t count = resource_pool_slot_count(&(store->pool));
	uint32_t i = 0;
	for(i = 0; i < count; i++)
	{
		if(resource_pool_is_live(&(store->pool), i))
			pipeline_store_remove(store, i);
		else if(resource_pool_is_deferred(&(store->pool), i))
			pipeline_store_reclaim(store, i);
	}
	resource_pool_destroy(&(store->pool));
}
