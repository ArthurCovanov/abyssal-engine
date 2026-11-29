/**
 * @file    sampler_description.h
 * @brief   INTERNAL: pure checks of sampler descriptions (engine API v13,
 *          DESIGN-0003 step S6).
 *
 * @details No Vulkan, no allocation. sampler_device_caps is the backend
 *          neutral copy of the picked GPU sampler capabilities (the
 *          samplerAnisotropy feature is enabled on the device only when the GPU
 *          has it: DESIGN-0003 A.7).
 *
 * @par Français
 *          Contrôles purs des descriptions de samplers, sans Vulkan ni
 *          allocation.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_SAMPLER_DESCRIPTION_H_
#define _INC_SAMPLER_DESCRIPTION_H_

#include <stdint.h>

#include "api/engine.h"

#ifdef __cplusplus
extern "C"
{
#endif

/** Largest |mip_lod_bias| accepted (the maxSamplerLodBias every Vulkan device supports). */
#define SAMPLER_MAX_LOD_BIAS 2.0f

/** Sampler capabilities of the picked GPU (backend neutral). */
typedef struct sampler_device_caps
{
	uint8_t anisotropy;      /**< samplerAnisotropy is enabled on the device. */
	float max_anisotropy;    /**< maxSamplerAnisotropy (>= 1; meaningful when anisotropy is 1). */
} sampler_device_caps;

/**
 * @brief   Structural check of a sampler description (api/engine.h rules), in
 *          this order: filters, mipmap mode, address modes (below their COUNT),
 *          max_anisotropy (finite, 0 or >= 1), min_lod (finite, >= 0), max_lod
 *          (finite, 0 or >= min_lod), mip_lod_bias (finite, |bias| <=
 *          SAMPLER_MAX_LOD_BIAS). NaN and infinities are refused.
 *
 * @par Français
 *          Contrôle structurel d'une description de sampler.
 *
 * @return  RETURN_SUCCESS, NULL_POINTER_EXCEPTION (desc NULL) or GRAPHICS_SAMPLER_EXCEPTION.
 */
abyssal_engine_status sampler_desc_validate(const abyssal_engine_sampler_desc* desc);

/**
 * @brief   Check a VALID description against the GPU: max_anisotropy > 1 needs
 *          caps->anisotropy (GRAPHICS_SAMPLER_UNSUPPORTED_EXCEPTION otherwise).
 *
 * @return  RETURN_SUCCESS or GRAPHICS_SAMPLER_EXCEPTION.
 */
abyssal_engine_status sampler_desc_check_device(const abyssal_engine_sampler_desc* desc, const sampler_device_caps* caps);

/** Anisotropy given to the device for a VALID description accepted by
 *  sampler_desc_check_device: 1 when off (0 or 1), otherwise
 *  min(desc->max_anisotropy, caps->max_anisotropy). */
float sampler_effective_anisotropy(const abyssal_engine_sampler_desc* desc, const sampler_device_caps* caps);

#ifdef __cplusplus
}
#endif

#endif /* _INC_SAMPLER_DESCRIPTION_H_ */
