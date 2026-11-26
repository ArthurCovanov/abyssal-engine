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
 *          ones while a CPU/GPU byte budget is exceeded. Permanent entries
 *          and placeholders are never in the LRU.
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
	resource_entry* entry = &manager->entries[index];
	entry->link_prev = list->tail;
	entry->link_next = RES_INDEX_NONE;
	if(RES_INDEX_NONE == list->tail)
	{
		list->head = index;
	}
	else
	{
		manager->entries[list->tail].link_next = index;
	}
	list->tail = index;
	list->count++;
}

void resource_list_remove(resource_manager* manager, resource_list* list, uint32_t index)
{
	resource_entry* entry = &manager->entries[index];
	if(RES_INDEX_NONE == entry->link_prev)
	{
		list->head = entry->link_next;
	}
	else
	{
		manager->entries[entry->link_prev].link_next = entry->link_next;
	}
	if(RES_INDEX_NONE == entry->link_next)
	{
		list->tail = entry->link_prev;
	}
	else
	{
		manager->entries[entry->link_next].link_prev = entry->link_prev;
	}
	entry->link_prev = RES_INDEX_NONE;
	entry->link_next = RES_INDEX_NONE;
	list->count--;
}

static int cache_over_budget(const resource_manager* manager)
{
	return ((0u != manager->cpu_budget_bytes && manager->cpu_bytes > manager->cpu_budget_bytes)
		|| (0u != manager->gpu_budget_bytes && manager->gpu_bytes > manager->gpu_budget_bytes)) ? 1 : 0;
}

/** Destroy the payload (if any), drop dependencies and free the slot. */
void resource_cache_entry_destroy(resource_manager* manager, uint32_t index)
{
	resource_entry* entry = &manager->entries[index];
	if(entry->in_lru)
	{
		resource_list_remove(manager, &manager->lru, index);
		entry->in_lru = 0;
	}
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
	resource_entry* entry = &manager->entries[index];
	if(entry->permanent || RES_STAGE_RUNNING == entry->stage)
	{
		return;
	}
	if(RES_LOADED == entry->state)
	{
		entry->last_release_ns = manager->now_ns;
		entry->in_lru = 1;
		resource_list_push_back(manager, &manager->lru, index);
		return;
	}
	resource_cache_entry_destroy(manager, index);
}

void resource_cache_evict(resource_manager* manager, uint64_t now_ns)
{
	uint32_t unloads = 0;
	while(unloads < manager->max_unloads_per_update && RES_INDEX_NONE != manager->lru.head)
	{
		const resource_entry* oldest = &manager->entries[manager->lru.head];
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
