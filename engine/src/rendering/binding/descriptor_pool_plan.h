/**
 * @file    descriptor_pool_plan.h
 * @brief   INTERNAL: capacity arithmetic of the EXTENSIBLE descriptor pools
 *          (engine API v13, DESIGN-0003 step S6).
 *
 * @details Pure logic, no Vulkan, no allocation. The engine keeps a list of
 *          descriptor pools (core/engine_bindings.c); each one has a capacity
 *          (sets + descriptors per type) and a usage. A descriptor set needs
 *          one set and the descriptor counts of its layout. A set goes to the
 *          first pool where it fits; when none has room, a NEW pool is created
 *          with descriptor_pool_size_for (there is no fixed number of pools,
 *          nor of sets). The sizes come from engine_tuning (starting values,
 *          never assumed by this logic). Index = abyssal_engine_descriptor_type.
 *
 * @par Français
 *          Arithmétique de capacité des pools de descripteurs extensibles :
 *          besoin d'un set, place dans un pool, taille d'un nouveau pool.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_DESCRIPTOR_POOL_PLAN_H_
#define _INC_DESCRIPTOR_POOL_PLAN_H_

#include <stdint.h>

#include "api/engine.h"

#ifdef __cplusplus
extern "C"
{
#endif

/** Sets and descriptors per type: a pool capacity, a pool usage or the need of one set. */
typedef struct descriptor_pool_counts
{
	uint32_t sets;
	uint32_t descriptors[ABYSSAL_DESCRIPTOR_TYPE_COUNT];
} descriptor_pool_counts;

/** Need of ONE descriptor set whose layout has type_counts[t] descriptors of
 *  type t: sets = 1, descriptors = type_counts. */
void descriptor_pool_need(const uint32_t type_counts[ABYSSAL_DESCRIPTOR_TYPE_COUNT], descriptor_pool_counts* need);

/** 1 when used + need fits capacity for the sets and for every type
 *  (overflow-safe), 0 otherwise. */
int descriptor_pool_fits(const descriptor_pool_counts* capacity, const descriptor_pool_counts* used,
                         const descriptor_pool_counts* need);

/** used += need (the caller checked descriptor_pool_fits). */
void descriptor_pool_take(descriptor_pool_counts* used, const descriptor_pool_counts* need);

/** used -= need (saturating at 0: a mismatched give never wraps). */
void descriptor_pool_give(descriptor_pool_counts* used, const descriptor_pool_counts* need);

/** 1 when used holds no set and no descriptor. */
int descriptor_pool_is_empty(const descriptor_pool_counts* used);

/**
 * @brief   Capacity of a new pool able to hold need: sets = max(1,
 *          sets_per_pool); for every type t, descriptors[t] = max(need[t],
 *          sets x descriptors_per_set) (saturating at UINT32_MAX). So every
 *          pool can hold any set of the default size of every type, and a set
 *          larger than that gets a pool of its own size.
 *
 * @param[in]  need                 Need of the set that did not fit anywhere.
 * @param[in]  sets_per_pool        engine_tuning.descriptor_pool_sets.
 * @param[in]  descriptors_per_set  engine_tuning.descriptor_pool_descriptors_per_set.
 * @param[out] capacity             Capacity of the new pool.
 */
void descriptor_pool_size_for(const descriptor_pool_counts* need, uint32_t sets_per_pool, uint32_t descriptors_per_set,
                              descriptor_pool_counts* capacity);

#ifdef __cplusplus
}
#endif

#endif /* _INC_DESCRIPTOR_POOL_PLAN_H_ */
