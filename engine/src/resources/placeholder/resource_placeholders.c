/**
 * @file    resource_placeholders.c
 * @brief   INTERNAL: per-type placeholder table (store, find, pop, totals).
 *
 * @details Linear table of at most RES_MAX_LOADERS entries; no allocation,
 *          no destruction (the manager destroys payloads with the owning
 *          loader, see resource_placeholders.h).
 *
 * @par Français
 *          Table linéaire des placeholders ; ni allocation ni destruction
 *          (le gestionnaire détruit via le loader propriétaire).
 *
 * @note    Abyssal Engine
 */

#include "resources/placeholder/resource_placeholders.h"

#include <string.h>

void resource_placeholders_init(resource_placeholder_table* table)
{
	if(NULL != table)
	{
		memset(table, 0, sizeof(*table));
	}
}

AbyssalReturnCode resource_placeholders_add(resource_placeholder_table* table, resource_type type, void* payload,
	size_t cpu_bytes, size_t gpu_bytes)
{
	resource_placeholder* item;
	if(NULL == table || NULL == payload)
	{
		return NULL_POINTER_EXCEPTION;
	}
	if(RES_NONE == type || NULL != resource_placeholders_find(table, type))
	{
		return INVALID_PARAMETER_EXCEPTION;
	}
	if(table->count >= RES_MAX_LOADERS)
	{
		return RESOURCE_TABLE_FULL_EXCEPTION;
	}
	item = &table->items[table->count++];
	item->type = type;
	item->payload = payload;
	item->cpu_bytes = cpu_bytes;
	item->gpu_bytes = gpu_bytes;
	return RETURN_SUCCESS;
}

const void* resource_placeholders_find(const resource_placeholder_table* table, resource_type type)
{
	uint32_t i;
	if(NULL == table)
	{
		return NULL;
	}
	for(i = 0; i < table->count; i++)
	{
		if(table->items[i].type == type)
		{
			return table->items[i].payload;
		}
	}
	return NULL;
}

int resource_placeholders_pop(resource_placeholder_table* table, resource_placeholder* out)
{
	if(NULL == table || NULL == out || 0u == table->count)
	{
		return 0;
	}
	table->count--;
	*out = table->items[table->count];
	memset(&table->items[table->count], 0, sizeof(table->items[table->count]));
	return 1;
}

void resource_placeholders_totals(const resource_placeholder_table* table, uint32_t* count, size_t* cpu_bytes,
	size_t* gpu_bytes)
{
	uint32_t i;
	size_t cpu = 0, gpu = 0;
	uint32_t n = (NULL == table) ? 0u : table->count;
	for(i = 0; i < n; i++)
	{
		cpu += table->items[i].cpu_bytes;
		gpu += table->items[i].gpu_bytes;
	}
	if(NULL != count)
	{
		*count = n;
	}
	if(NULL != cpu_bytes)
	{
		*cpu_bytes = cpu;
	}
	if(NULL != gpu_bytes)
	{
		*gpu_bytes = gpu;
	}
}
