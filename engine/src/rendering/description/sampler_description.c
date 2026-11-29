/**
 * @file    sampler_description.c
 * @brief   Pure checks of sampler descriptions (see sampler_description.h).
 *
 * @details No allocation, no Vulkan. The rules are the ones of api/engine.h
 *          (section textures, samplers, binding sets, API v13).
 *
 * @par Français
 *          Contrôles purs des descriptions de samplers : règles de api/engine.h,
 *          sans allocation ni Vulkan.
 *
 * @note    Abyssal Engine
 */

#include <math.h>
#include <stddef.h>

#include "rendering/description/sampler_description.h"

abyssal_engine_status sampler_desc_validate(const abyssal_engine_sampler_desc* desc)
{
	if(NULL == desc)
		return NULL_POINTER_EXCEPTION;
	if((uint32_t)desc->mag_filter >= (uint32_t)ABYSSAL_FILTER_COUNT)
		return GRAPHICS_SAMPLER_EXCEPTION;
	if((uint32_t)desc->min_filter >= (uint32_t)ABYSSAL_FILTER_COUNT)
		return GRAPHICS_SAMPLER_EXCEPTION;
	if((uint32_t)desc->mipmap_mode >= (uint32_t)ABYSSAL_MIPMAP_MODE_COUNT)
		return GRAPHICS_SAMPLER_EXCEPTION;
	if((uint32_t)desc->address_u >= (uint32_t)ABYSSAL_ADDRESS_MODE_COUNT)
		return GRAPHICS_SAMPLER_EXCEPTION;
	if((uint32_t)desc->address_v >= (uint32_t)ABYSSAL_ADDRESS_MODE_COUNT)
		return GRAPHICS_SAMPLER_EXCEPTION;
	if((uint32_t)desc->address_w >= (uint32_t)ABYSSAL_ADDRESS_MODE_COUNT)
		return GRAPHICS_SAMPLER_EXCEPTION;
	// 0 = off, otherwise >= 1 / 0 = désactivé, sinon >= 1
	if(!isfinite(desc->max_anisotropy) || (0.0f != desc->max_anisotropy && desc->max_anisotropy < 1.0f))
		return GRAPHICS_SAMPLER_EXCEPTION;
	if(!isfinite(desc->min_lod) || desc->min_lod < 0.0f)
		return GRAPHICS_SAMPLER_EXCEPTION;
	// 0 = no upper clamp / 0 = pas de borne haute
	if(!isfinite(desc->max_lod) || (0.0f != desc->max_lod && desc->max_lod < desc->min_lod))
		return GRAPHICS_SAMPLER_EXCEPTION;
	if(!isfinite(desc->mip_lod_bias) || fabsf(desc->mip_lod_bias) > SAMPLER_MAX_LOD_BIAS)
		return GRAPHICS_SAMPLER_EXCEPTION;
	return RETURN_SUCCESS;
}

abyssal_engine_status sampler_desc_check_device(const abyssal_engine_sampler_desc* desc, const sampler_device_caps* caps)
{
	// Anisotropy above 1 needs the feature / l'anisotropie au-delà de 1 exige la fonctionnalité
	// (its own status, not the description error: the same description is valid on another GPU)
	// (statut propre, pas l'erreur de description : la même description est valide sur un autre GPU)
	if(desc->max_anisotropy > 1.0f && 0u == caps->anisotropy)
		return GRAPHICS_SAMPLER_UNSUPPORTED_EXCEPTION;
	return RETURN_SUCCESS;
}

float sampler_effective_anisotropy(const abyssal_engine_sampler_desc* desc, const sampler_device_caps* caps)
{
	if(desc->max_anisotropy <= 1.0f)   // off / désactivé
		return 1.0f;
	return (desc->max_anisotropy < caps->max_anisotropy) ? desc->max_anisotropy : caps->max_anisotropy;
}
