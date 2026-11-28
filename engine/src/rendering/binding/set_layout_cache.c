/**
 * @file    set_layout_cache.c
 * @brief   Cache of descriptor set layouts by content (see set_layout_cache.h).
 *
 * @par Français
 *          Cache des layouts de sets par contenu.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <string.h>

#include "rendering/binding/set_layout_cache.h"

static size_t align_size(size_t value)
{
	const size_t alignment = ENGINE_MEMORY_DEFAULT_ALIGNMENT;
	return (value + (alignment - 1u)) & ~(alignment - 1u);
}

void set_layout_cache_init(set_layout_cache* cache, engine_memory* memory, size_t renderer_part_size, uint32_t chunk_slots)
{
	memset(cache, 0, sizeof(*cache));
	cache->renderer_offset = align_size(sizeof(set_layout_entry));
	resource_pool_init(&(cache->pool), memory, cache->renderer_offset + renderer_part_size, chunk_slots);
}

renderer_set_layout* set_layout_cache_backend(const set_layout_cache* cache, const set_layout_entry* entry)
{
	return (renderer_set_layout*)((unsigned char*)resource_pool_payload(&(cache->pool), entry->slot) + cache->renderer_offset);
}

set_layout_entry* set_layout_cache_entry_of_link(retire_link* link)
{
	return (set_layout_entry*)((unsigned char*)link - offsetof(set_layout_entry, retire));
}

abyssal_engine_status set_layout_cache_acquire(set_layout_cache* cache, const set_layout_key* key, set_layout_entry** out)
{
	const uint32_t count = resource_pool_slot_count(&(cache->pool));
	uint32_t slot = 0;
	// Equal content = the same layout: share it (hash first, then every field)
	// Même contenu = même layout : partagé (hachage d'abord, puis chaque champ)
	for(slot = 0; slot < count; slot++)
	{
		if(!resource_pool_is_live(&(cache->pool), slot))
			continue;
		set_layout_entry* entry = (set_layout_entry*)resource_pool_payload(&(cache->pool), slot);
		if(entry->dying || entry->key.hash != key->hash || !set_layout_key_equal(&(entry->key), key))
			continue;
		entry->refs++;
		cache->shared++;
		*out = entry;
		return RETURN_SUCCESS;
	}
	abyssal_engine_status status = resource_pool_acquire(&(cache->pool), &slot);
	if(RETURN_SUCCESS != status)
		return status;
	set_layout_entry* entry = (set_layout_entry*)resource_pool_payload(&(cache->pool), slot);
	entry->key = *key;
	entry->refs = 1u;
	entry->slot = slot;
	renderer_set_layout_init(set_layout_cache_backend(cache, entry), &(entry->key));
	cache->live++;
	*out = entry;
	return RETURN_SUCCESS;
}

void set_layout_cache_add_ref(set_layout_entry* entry)
{
	entry->refs++;
}

int set_layout_cache_release(set_layout_cache* cache, set_layout_entry* entry)
{
	if(0u == entry->refs || entry->dying)
		return 0;
	entry->refs--;
	if(0u != entry->refs)
		return 0;
	entry->dying = 1u;
	cache->live--;
	return 1;
}

void set_layout_cache_reclaim(set_layout_cache* cache, set_layout_entry* entry)
{
	const uint32_t slot = entry->slot;
	if(!entry->dying)
		cache->live--;
	memset(entry, 0, sizeof(*entry));
	// Internal objects: no handle was ever published, the slot is simply freed
	// Objets internes : aucune poignée publiée, l'emplacement est simplement libéré
	resource_pool_rollback(&(cache->pool), slot);
}

void set_layout_cache_for_each(set_layout_cache* cache, void (*visit)(void* context, set_layout_entry* entry), void* context)
{
	const uint32_t count = resource_pool_slot_count(&(cache->pool));
	uint32_t slot = 0;
	for(slot = 0; slot < count; slot++)
	{
		if(resource_pool_is_live(&(cache->pool), slot))
			visit(context, (set_layout_entry*)resource_pool_payload(&(cache->pool), slot));
	}
}

void set_layout_cache_destroy(set_layout_cache* cache)
{
	resource_pool_destroy(&(cache->pool));
	cache->live = 0;
}
