/**
 * @file    sampler_description.c
 * @brief   Pure checks of sampler descriptions (see sampler_description.h).
 *
 * @details STUB written by the lead to fix the build wiring: the
 *          implementation is delegated (DESIGN-0003 step S6).
 *
 * @par Français
 *          Contrôles purs des descriptions de samplers.
 *
 * @note    Abyssal Engine
 */

#include "rendering/description/sampler_description.h"

abyssal_engine_status sampler_desc_validate(const abyssal_engine_sampler_desc* desc) { (void)desc; return GRAPHICS_SAMPLER_EXCEPTION; }
abyssal_engine_status sampler_desc_check_device(const abyssal_engine_sampler_desc* desc, const sampler_device_caps* caps)
{ (void)desc; (void)caps; return GRAPHICS_SAMPLER_EXCEPTION; }
float sampler_effective_anisotropy(const abyssal_engine_sampler_desc* desc, const sampler_device_caps* caps) { (void)desc; (void)caps; return 1.0f; }
