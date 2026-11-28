/**
 * @file    descriptor_pool_plan.c
 * @brief   Capacity arithmetic of the descriptor pools (see descriptor_pool_plan.h).
 *
 * @details STUB written by the lead to fix the build wiring: the
 *          implementation is delegated (DESIGN-0003 step S6).
 *
 * @par Français
 *          Arithmétique de capacité des pools de descripteurs.
 *
 * @note    Abyssal Engine
 */

#include "rendering/binding/descriptor_pool_plan.h"

#include <string.h>

void descriptor_pool_need(const uint32_t type_counts[ABYSSAL_DESCRIPTOR_TYPE_COUNT], descriptor_pool_counts* need)
{
	if(need == NULL)
	{
		return;
	}
	need->sets = 1u;
	if(type_counts != NULL)
	{
		for(uint32_t t = 0u; t < (uint32_t)ABYSSAL_DESCRIPTOR_TYPE_COUNT; t++)
		{
			need->descriptors[t] = type_counts[t];
		}
	}
	else
	{
		for(uint32_t t = 0u; t < (uint32_t)ABYSSAL_DESCRIPTOR_TYPE_COUNT; t++)
		{
			need->descriptors[t] = 0u;
		}
	}
}

int descriptor_pool_fits(const descriptor_pool_counts* capacity, const descriptor_pool_counts* used,
                         const descriptor_pool_counts* need)
{
	if(capacity == NULL || used == NULL || need == NULL)
	{
		return 0;
	}

	/* Check sets with overflow protection / safe addition */
	if((uint64_t)used->sets + (uint64_t)need->sets > (uint64_t)capacity->sets)
	{
		return 0;
	}

	/* Check descriptors per type */
	for(uint32_t t = 0u; t < (uint32_t)ABYSSAL_DESCRIPTOR_TYPE_COUNT; t++)
	{
		if((uint64_t)used->descriptors[t] + (uint64_t)need->descriptors[t] > (uint64_t)capacity->descriptors[t])
		{
			return 0;
		}
	}

	return 1;
}

void descriptor_pool_take(descriptor_pool_counts* used, const descriptor_pool_counts* need)
{
	if(used == NULL || need == NULL)
	{
		return;
	}
	used->sets += need->sets;
	for(uint32_t t = 0u; t < (uint32_t)ABYSSAL_DESCRIPTOR_TYPE_COUNT; t++)
	{
		used->descriptors[t] += need->descriptors[t];
	}
}

void descriptor_pool_give(descriptor_pool_counts* used, const descriptor_pool_counts* need)
{
	if(used == NULL || need == NULL)
	{
		return;
	}
	if(used->sets < need->sets)
	{
		used->sets = 0u;
	}
	else
	{
		used->sets -= need->sets;
	}

	for(uint32_t t = 0u; t < (uint32_t)ABYSSAL_DESCRIPTOR_TYPE_COUNT; t++)
	{
		if(used->descriptors[t] < need->descriptors[t])
		{
			used->descriptors[t] = 0u;
		}
		else
		{
			used->descriptors[t] -= need->descriptors[t];
		}
	}
}

int descriptor_pool_is_empty(const descriptor_pool_counts* used)
{
	if(used == NULL)
	{
		return 1;
	}
	if(used->sets != 0u)
	{
		return 0;
	}
	for(uint32_t t = 0u; t < (uint32_t)ABYSSAL_DESCRIPTOR_TYPE_COUNT; t++)
	{
		if(used->descriptors[t] != 0u)
		{
			return 0;
		}
	}
	return 1;
}

void descriptor_pool_size_for(const descriptor_pool_counts* need, uint32_t sets_per_pool, uint32_t descriptors_per_set,
                              descriptor_pool_counts* capacity)
{
	uint32_t sets = (sets_per_pool == 0u) ? 1u : sets_per_pool;
	if(capacity == NULL)
	{
		return;
	}
	capacity->sets = sets;

	for(uint32_t t = 0u; t < (uint32_t)ABYSSAL_DESCRIPTOR_TYPE_COUNT; t++)
	{
		uint32_t need_val = (need != NULL) ? need->descriptors[t] : 0u;
		uint32_t default_desc = 0u;

		if(descriptors_per_set != 0u && sets != 0u)
		{
			if(sets > UINT32_MAX / descriptors_per_set)
			{
				default_desc = UINT32_MAX;
			}
			else
			{
				default_desc = sets * descriptors_per_set;
			}
		}

		if(need_val > default_desc)
		{
			capacity->descriptors[t] = need_val;
		}
		else
		{
			capacity->descriptors[t] = default_desc;
		}
	}
}
