/**
 * @file    binding_set_store.c
 * @brief   Run-time binding sets in a resource pool (CPU side, see binding_set_store.h).
 *
 * @par Français
 *          Binding sets dans un pool de ressources (côté CPU).
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <string.h>

#include "rendering/binding/binding_set_store.h"

int binding_set_store_refs_alive(binding_set_entry* entry, uint64_t epoch, const buffer_store* buffers, const texture_store* textures,
                                 const sampler_store* samplers)
{
	uint32_t i = 0;
	uint32_t index = 0;
	if(entry->validated_epoch == epoch)
		return entry->refs_valid;
	entry->refs_valid = 1u;
	// Handles carry generations: a destroyed resource never resolves again
	// Les poignées portent une génération : une ressource détruite ne se résout plus jamais
	for(i = 0; i < entry->storage.entry_count && entry->refs_valid; i++)
	{
		const abyssal_engine_binding_set_entry* named = &(entry->storage.entries[i]);
		if(0u != named->buffer.id && !buffer_store_find(buffers, named->buffer, &index))
			entry->refs_valid = 0u;
		if(0u != named->texture.id && !texture_store_find(textures, named->texture, &index))
			entry->refs_valid = 0u;
		if(0u != named->sampler.id && !sampler_store_find(samplers, named->sampler, &index))
			entry->refs_valid = 0u;
	}
	entry->validated_epoch = epoch;
	return entry->refs_valid;
}

static size_t align_size(size_t value)
{
	const size_t alignment = ENGINE_MEMORY_DEFAULT_ALIGNMENT;
	return (value + (alignment - 1u)) & ~(alignment - 1u);
}

void binding_set_store_init(binding_set_store* store, engine_memory* memory, size_t renderer_part_size, uint32_t chunk_slots)
{
	memset(store, 0, sizeof(*store));
	store->renderer_offset = align_size(sizeof(binding_set_entry));
	store->retiree_backend_offset = align_size(sizeof(binding_set_retiree));
	store->retiree_size = store->retiree_backend_offset + renderer_part_size;
	resource_pool_init(&(store->pool), memory, store->renderer_offset + renderer_part_size, chunk_slots);
}

abyssal_engine_status binding_set_store_build_storage(binding_set_store* store, const set_layout_key* key,
                                                      const abyssal_engine_binding_set_entry* entries, uint32_t count,
                                                      binding_set_storage* out)
{
	uint32_t i = 0;
	uint32_t dynamic = 0;
	memset(out, 0, sizeof(*out));
	if(0u == count)
		return RETURN_SUCCESS;
	const size_t entries_bytes = align_size((size_t)count * sizeof(abyssal_engine_binding_set_entry));
	const size_t size = entries_bytes + (size_t)key->dynamic_count * sizeof(uint32_t);
	unsigned char* block = (unsigned char*)engine_memory_alloc(store->pool.memory, MEMORY_CATEGORY_HOST, size, ENGINE_MEMORY_DEFAULT_ALIGNMENT);
	if(NULL == block)
		return MEMORY_ALLOCATION_EXCEPTION;
	out->block = block;
	out->size = size;
	out->entries = (abyssal_engine_binding_set_entry*)block;
	out->dynamic_entries = (0u != key->dynamic_count) ? (uint32_t*)(block + entries_bytes) : NULL;
	out->entry_count = count;
	out->dynamic_count = key->dynamic_count;
	// Descriptor order (binding, then element): the check guaranteed one entry per descriptor
	// Ordre des descripteurs : le contrôle a garanti une entrée par descripteur
	for(i = 0; i < count; i++)
	{
		const uint32_t index = set_layout_key_descriptor_index(key, entries[i].binding, entries[i].array_element);
		out->entries[index] = entries[i];
	}
	for(i = 0; i < count; i++)
	{
		const uint32_t b = set_layout_key_find(key, out->entries[i].binding);
		if(ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC != key->bindings[b].type)
			continue;
		out->dynamic_entries[dynamic++] = i;
		if(0u == out->entries[i].buffer.id)
			out->uses_ring = 1u;
	}
	return RETURN_SUCCESS;
}

void binding_set_store_free_storage(binding_set_store* store, binding_set_storage* storage)
{
	if(NULL != storage->block)
		engine_memory_free(store->pool.memory, MEMORY_CATEGORY_HOST, storage->block, storage->size, ENGINE_MEMORY_DEFAULT_ALIGNMENT);
	memset(storage, 0, sizeof(*storage));
}

binding_set_entry* binding_set_store_entry(const binding_set_store* store, uint32_t index)
{
	return (binding_set_entry*)resource_pool_payload(&(store->pool), index);
}

renderer_binding_set* binding_set_store_backend(const binding_set_store* store, uint32_t index)
{
	return (renderer_binding_set*)((unsigned char*)resource_pool_payload(&(store->pool), index) + store->renderer_offset);
}

abyssal_engine_binding_set binding_set_store_handle(const binding_set_store* store, uint32_t index)
{
	abyssal_engine_binding_set handle;
	handle.id = resource_pool_handle(&(store->pool), index);
	return handle;
}

int binding_set_store_find(const binding_set_store* store, abyssal_engine_binding_set handle, uint32_t* index)
{
	return resource_pool_resolve(&(store->pool), handle.id, index);
}

binding_set_entry* binding_set_store_entry_of_link(retire_link* link)
{
	return (binding_set_entry*)((unsigned char*)link - offsetof(binding_set_entry, retire));
}

abyssal_engine_status binding_set_store_add(binding_set_store* store, set_layout_entry* layout, binding_set_storage* storage,
                                            const char* debug_name, uint8_t updatable, uint32_t* index)
{
	uint32_t slot = 0;
	abyssal_engine_status status = resource_pool_acquire(&(store->pool), &slot);
	if(RETURN_SUCCESS != status)
		return status;
	binding_set_entry* entry = binding_set_store_entry(store, slot);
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
	entry->layout = layout;
	entry->storage = *storage;
	memset(storage, 0, sizeof(*storage));
	entry->updatable = updatable;
	entry->state = DEVICE_OBJECT_PENDING;
	entry->failure = RETURN_SUCCESS;
	entry->slot = slot;
	store->pending_device++;
	*index = slot;
	return RETURN_SUCCESS;
}

void binding_set_store_set_state(binding_set_store* store, binding_set_entry* entry, device_object_state state)
{
	if(DEVICE_OBJECT_PENDING == entry->state)
		store->pending_device--;
	if(DEVICE_OBJECT_PENDING == state)
		store->pending_device++;
	entry->state = (uint8_t)state;
}

void binding_set_store_link_ring(binding_set_store* store, binding_set_entry* entry)
{
	if(entry->in_ring_list)
		return;
	entry->ring_prev = NULL;
	entry->ring_next = store->ring_head;
	if(NULL != store->ring_head)
		store->ring_head->ring_prev = entry;
	store->ring_head = entry;
	entry->in_ring_list = 1u;
}

void binding_set_store_unlink_ring(binding_set_store* store, binding_set_entry* entry)
{
	if(!entry->in_ring_list)
		return;
	if(NULL != entry->ring_prev)
		entry->ring_prev->ring_next = entry->ring_next;
	else
		store->ring_head = entry->ring_next;
	if(NULL != entry->ring_next)
		entry->ring_next->ring_prev = entry->ring_prev;
	entry->ring_next = NULL;
	entry->ring_prev = NULL;
	entry->in_ring_list = 0u;
}

/** Release what the CPU part owns (storage, name) and zero it. */
static void release_entry(binding_set_store* store, uint32_t index)
{
	binding_set_entry* entry = binding_set_store_entry(store, index);
	binding_set_store_unlink_ring(store, entry);
	binding_set_store_free_storage(store, &(entry->storage));
	if(NULL != entry->debug_name)
		engine_memory_free(store->pool.memory, MEMORY_CATEGORY_HOST, entry->debug_name, entry->debug_name_size, 1u);
	if(DEVICE_OBJECT_PENDING == entry->state)
		store->pending_device--;
	memset(entry, 0, sizeof(*entry));
}

void binding_set_store_defer(binding_set_store* store, uint32_t index)
{
	binding_set_store_unlink_ring(store, binding_set_store_entry(store, index));
	resource_pool_defer(&(store->pool), index);
}

void binding_set_store_reclaim(binding_set_store* store, uint32_t index)
{
	release_entry(store, index);
	resource_pool_reclaim(&(store->pool), index);
}

void binding_set_store_rollback(binding_set_store* store, uint32_t index)
{
	binding_set_entry* entry = binding_set_store_entry(store, index);
	// The caller keeps the storage it gave on a rollback / l'appelant garde sa copie lors d'un rollback
	memset(&(entry->storage), 0, sizeof(entry->storage));
	release_entry(store, index);
	resource_pool_rollback(&(store->pool), index);
}

void binding_set_store_remove(binding_set_store* store, uint32_t index)
{
	release_entry(store, index);
	resource_pool_release(&(store->pool), index);
}

binding_set_retiree* binding_set_store_new_retiree(binding_set_store* store)
{
	binding_set_retiree* retiree = (binding_set_retiree*)engine_memory_alloc(store->pool.memory, MEMORY_CATEGORY_HOST, store->retiree_size,
	                                                                        ENGINE_MEMORY_DEFAULT_ALIGNMENT);
	if(NULL != retiree)
		memset(retiree, 0, store->retiree_size);
	return retiree;
}

renderer_binding_set* binding_set_store_retiree_backend(const binding_set_store* store, const binding_set_retiree* retiree)
{
	return (renderer_binding_set*)((unsigned char*)retiree + store->retiree_backend_offset);
}

binding_set_retiree* binding_set_store_retiree_of_link(retire_link* link)
{
	return (binding_set_retiree*)((unsigned char*)link - offsetof(binding_set_retiree, retire));
}

void binding_set_store_free_retiree(binding_set_store* store, binding_set_retiree* retiree)
{
	engine_memory_free(store->pool.memory, MEMORY_CATEGORY_HOST, retiree, store->retiree_size, ENGINE_MEMORY_DEFAULT_ALIGNMENT);
}

void binding_set_store_destroy(binding_set_store* store)
{
	const uint32_t count = resource_pool_slot_count(&(store->pool));
	uint32_t i = 0;
	for(i = 0; i < count; i++)
	{
		if(resource_pool_is_live(&(store->pool), i))
			binding_set_store_remove(store, i);
		else if(resource_pool_is_deferred(&(store->pool), i))
			binding_set_store_reclaim(store, i);
	}
	resource_pool_destroy(&(store->pool));
	store->ring_head = NULL;
	store->pending_device = 0;
}
