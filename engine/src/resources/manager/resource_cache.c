/**
 * @file    resource_cache.c
 * @brief   INTERNAL: queue / LRU lists, reference drop, unload and eviction.
 *
 * @details Intrusive doubly linked lists over the slot table (queue of
 *          pending requests, LRU of unreferenced LOADED entries ordered by
 *          release time). When a reference count reaches 0 a LOADED entry
 *          enters the LRU with the last clock seen by update; a FAILED or
 *          never processed entry is freed at once. Eviction (bounded per
 *          update) unloads LRU entries whose ttl expired, then the oldest
 *          ones while a CPU/GPU byte budget is exceeded and eviction can
 *          still meet it (not when in-use bytes alone exceed it). Permanent
 *          entries and placeholders are never in the LRU.
 *
 * @par Français
 *          Listes intrusives (file des requêtes, LRU des entrées LOADED sans
 *          référence), passage à 0 référence, déchargement, éviction bornée
 *          par ttl puis par budget mémoire. Les entrées permanentes et les
 *          placeholders ne sont jamais dans la LRU.
 *
 * @note    Abyssal Engine
 */

#include "resources/manager/resource_manager_internal.h"

#include <stddef.h>

void resource_list_push_back(resource_manager* manager, resource_list* list, uint32_t index)
{
	resource_entry* entry = resource_manager_slot(manager, index);
	entry->link_prev = list->tail;
	entry->link_next = RES_INDEX_NONE;
	if(RES_INDEX_NONE == list->tail)
	{
		list->head = index;
	}
	else
	{
		resource_manager_slot(manager, list->tail)->link_next = index;
	}
	list->tail = index;
	list->count++;
}

void resource_list_remove(resource_manager* manager, resource_list* list, uint32_t index)
{
	resource_entry* entry = resource_manager_slot(manager, index);
	if(RES_INDEX_NONE == entry->link_prev)
	{
		list->head = entry->link_next;
	}
	else
	{
		resource_manager_slot(manager, entry->link_prev)->link_next = entry->link_next;
	}
	if(RES_INDEX_NONE == entry->link_next)
	{
		list->tail = entry->link_prev;
	}
	else
	{
		resource_manager_slot(manager, entry->link_next)->link_prev = entry->link_prev;
	}
	entry->link_prev = RES_INDEX_NONE;
	entry->link_next = RES_INDEX_NONE;
	list->count--;
}

/** One byte dimension: over its budget, and can evicting cached entries bring it back under? */
static int cache_dimension_evictable(size_t budget, size_t total, size_t unused)
{
	return (0u != budget && total > budget && total - unused <= budget) ? 1 : 0;
}

/**
 * 1 when a byte budget is exceeded AND evicting cached entries can meet it.
 * When the referenced (in-use) bytes alone exceed a budget, eviction cannot
 * meet it: the cache is then kept (it is still emptied by the ttl), since
 * flushing it would only turn later requests into reloads without reaching
 * the target (decision m7).
 */
static int cache_over_budget(const resource_manager* manager)
{
	return (cache_dimension_evictable(manager->cache_max_cpu_bytes, manager->cpu_bytes, manager->unused_cpu_bytes)
		|| cache_dimension_evictable(manager->cache_max_gpu_bytes, manager->gpu_bytes, manager->unused_gpu_bytes)) ? 1 : 0;
}

static void cache_lru_add(resource_manager* manager, uint32_t index)
{
	resource_entry* entry = resource_manager_slot(manager, index);
	entry->in_lru = 1;
	resource_list_push_back(manager, &manager->lru, index);
	manager->unused_cpu_bytes += entry->cpu_bytes;
	manager->unused_gpu_bytes += entry->gpu_bytes;
}

void resource_cache_lru_remove(resource_manager* manager, uint32_t index)
{
	resource_entry* entry = resource_manager_slot(manager, index);
	if(!entry->in_lru)
	{
		return;
	}
	resource_list_remove(manager, &manager->lru, index);
	entry->in_lru = 0;
	manager->unused_cpu_bytes -= entry->cpu_bytes;
	manager->unused_gpu_bytes -= entry->gpu_bytes;
}

/** Destroy the payload (if any), drop dependencies and free the slot. */
void resource_cache_entry_destroy(resource_manager* manager, uint32_t index)
{
	resource_entry* entry = resource_manager_slot(manager, index);
	resource_cache_lru_remove(manager, index);
	if(RES_STAGE_QUEUED == entry->stage)
	{
		resource_list_remove(manager, &manager->queue, index);
	}
	if(RES_LOADED == entry->state && NULL != entry->payload)
	{
		resource_loader_slot* slot = &manager->loaders[entry->loader];
		resource_loader_ctx ctx;
		resource_manager_ctx_init(&ctx, manager, entry->path);
		slot->loader.destroy(slot->loader.user, &ctx, entry->payload);
		entry->payload = NULL;
		manager->unloads++;
	}
	if(RES_LOADED == entry->state)
	{
		manager->cpu_bytes -= entry->cpu_bytes;
		manager->gpu_bytes -= entry->gpu_bytes;
	}
	resource_deps_release(manager, entry);
	resource_manager_slot_free(manager, index);
}

/** refcount reached 0: LOADED -> cache, FAILED / not processed -> freed, permanent -> kept. */
void resource_cache_ref_dropped(resource_manager* manager, uint32_t index)
{
	resource_entry* entry = resource_manager_slot(manager, index);
	if(entry->permanent || RES_STAGE_RUNNING == entry->stage)
	{
		return;
	}
	if(RES_LOADED == entry->state)
	{
		entry->last_release_ns = manager->now_ns;
		cache_lru_add(manager, index);
		return;
	}
	resource_cache_entry_destroy(manager, index);
}

void resource_cache_evict(resource_manager* manager, uint64_t now_ns)
{
	uint32_t unloads = 0;
	while(unloads < manager->max_unloads_per_update && RES_INDEX_NONE != manager->lru.head)
	{
		const resource_entry* oldest = resource_manager_slot(manager, manager->lru.head);
		int expired = (now_ns >= oldest->last_release_ns && now_ns - oldest->last_release_ns >= manager->cache_ttl_ns);
		if(!expired && !cache_over_budget(manager))
		{
			break;
		}
		resource_manager_log(manager, RES_LOG_DEBUG, "resource '%s' unloaded (%s)", oldest->path,
			expired ? "cache ttl expired" : "memory budget");
		resource_cache_entry_destroy(manager, manager->lru.head);
		unloads++;
	}
}

resource_handle resource_cache_oldest(const resource_manager* manager)
{
	resource_handle handle = resource_handle_invalid();
	if(NULL != manager && RES_INDEX_NONE != manager->lru.head)
	{
		handle.index = manager->lru.head;
		handle.generation = resource_manager_slot(manager, manager->lru.head)->generation;
	}
	return handle;
}

AbyssalReturnCode resource_unload(resource_manager* manager, resource_handle handle)
{
	resource_entry* entry;
	if(NULL == manager)
	{
		return NULL_POINTER_EXCEPTION;
	}
	entry = resource_manager_entry(manager, handle);
	if(NULL == entry)
	{
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	}
	if(!entry->in_lru)
	{
		return INVALID_PARAMETER_EXCEPTION;
	}
	resource_manager_log(manager, RES_LOG_DEBUG, "resource '%s' unloaded (requested)", entry->path);
	resource_cache_entry_destroy(manager, handle.index);
	return RETURN_SUCCESS;
}

void resource_cache_bytes(const resource_manager* manager, size_t* cpu_bytes, size_t* gpu_bytes)
{
	if(NULL != cpu_bytes)
	{
		*cpu_bytes = (NULL != manager) ? manager->unused_cpu_bytes : 0u;
	}
	if(NULL != gpu_bytes)
	{
		*gpu_bytes = (NULL != manager) ? manager->unused_gpu_bytes : 0u;
	}
}

void resource_memory_of(const resource_manager* manager, resource_handle handle, size_t* cpu_bytes, size_t* gpu_bytes)
{
	const resource_entry* entry = resource_manager_entry(manager, handle);
	const int loaded = (NULL != entry && RES_LOADED == entry->state);
	if(NULL != cpu_bytes)
	{
		*cpu_bytes = loaded ? entry->cpu_bytes : 0u;
	}
	if(NULL != gpu_bytes)
	{
		*gpu_bytes = loaded ? entry->gpu_bytes : 0u;
	}
}

size_t resource_unload_unused(resource_manager* manager)
{
	size_t count = 0;
	if(NULL == manager)
	{
		return 0;
	}
	while(RES_INDEX_NONE != manager->lru.head)
	{
		resource_cache_entry_destroy(manager, manager->lru.head);
		count++;
	}
	return count;
}
