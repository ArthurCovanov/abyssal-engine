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
{ (void)type_counts; memset(need, 0, sizeof(*need)); }
int descriptor_pool_fits(const descriptor_pool_counts* capacity, const descriptor_pool_counts* used, const descriptor_pool_counts* need)
{ (void)capacity; (void)used; (void)need; return 0; }
void descriptor_pool_take(descriptor_pool_counts* used, const descriptor_pool_counts* need) { (void)used; (void)need; }
void descriptor_pool_give(descriptor_pool_counts* used, const descriptor_pool_counts* need) { (void)used; (void)need; }
int descriptor_pool_is_empty(const descriptor_pool_counts* used) { (void)used; return 1; }
void descriptor_pool_size_for(const descriptor_pool_counts* need, uint32_t sets_per_pool, uint32_t descriptors_per_set,
                              descriptor_pool_counts* capacity)
{ (void)need; (void)sets_per_pool; (void)descriptors_per_set; memset(capacity, 0, sizeof(*capacity)); }
