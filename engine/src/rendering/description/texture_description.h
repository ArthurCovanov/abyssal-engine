/**
 * @file    texture_description.h
 * @brief   INTERNAL: pure checks and arithmetic of texture descriptions
 *          (engine API v13, DESIGN-0003 step S6).
 *
 * @details No Vulkan, no allocation, no engine state. The device-dependent
 *          rules use texture_device_caps, a backend-neutral copy of what the
 *          picked GPU supports (filled by the Vulkan backend from
 *          vkGetPhysicalDeviceFormatProperties / limits, by the tests by hand).
 *
 * @par Français
 *          Contrôles purs et calculs des descriptions de textures (formats,
 *          niveaux de mip, régions, capacités du GPU), sans Vulkan ni
 *          allocation.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_TEXTURE_DESCRIPTION_H_
#define _INC_TEXTURE_DESCRIPTION_H_

#include <stdint.h>

#include "api/engine.h"

#ifdef __cplusplus
extern "C"
{
#endif

/** Largest width / height accepted by texture_desc_validate (the device limit is checked apart). */
#define TEXTURE_DESC_MAX_DIMENSION 16384u

/* Format features of the picked GPU (texture_device_caps.format_features, optimal tiling). */
#define TEXTURE_FEATURE_SAMPLED       0x1u   /**< Can be sampled (VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT). */
#define TEXTURE_FEATURE_FILTER_LINEAR 0x2u   /**< Linear filtering (..._SAMPLED_IMAGE_FILTER_LINEAR_BIT). */
#define TEXTURE_FEATURE_BLIT_SRC      0x4u   /**< Blit source (VK_FORMAT_FEATURE_BLIT_SRC_BIT). */
#define TEXTURE_FEATURE_BLIT_DST      0x8u   /**< Blit destination (VK_FORMAT_FEATURE_BLIT_DST_BIT). */
#define TEXTURE_FEATURE_TRANSFER_DST  0x10u  /**< Copy destination (VK_FORMAT_FEATURE_TRANSFER_DST_BIT, core 1.1). */
#define TEXTURE_FEATURE_COLOR_ATTACHMENT 0x20u /**< Colour render target (VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT, API v14). */
#define TEXTURE_FEATURE_DEPTH_ATTACHMENT 0x40u /**< Depth render target (..._DEPTH_STENCIL_ATTACHMENT_BIT, API v14). */
#define TEXTURE_FEATURE_TRANSFER_SRC  0x80u  /**< Copy source (VK_FORMAT_FEATURE_TRANSFER_SRC_BIT): render targets get
                                                  the transfer source usage when present (test read-back). */

/** What the picked GPU supports for textures (backend neutral). */
typedef struct texture_device_caps
{
	uint32_t max_dimension_2d;                        /**< maxImageDimension2D. */
	uint32_t format_features[ABYSSAL_FORMAT_COUNT];   /**< TEXTURE_FEATURE_* per format (index = abyssal_engine_format). */
} texture_device_caps;

/** Bytes of one texel of format: RGBA8/BGRA8 (UNORM, SRGB) 4, RGBA16_FLOAT 8,
 *  R32_FLOAT 4, D32_FLOAT 4, D24_UNORM_S8_UINT 4, D16_UNORM 2, R8_UNORM 1,
 *  RG8_UNORM 2, RGBA32_FLOAT 16; 0 for ABYSSAL_FORMAT_SWAPCHAIN and any value
 *  >= ABYSSAL_FORMAT_COUNT. */
uint32_t texture_format_texel_size(abyssal_engine_format format);

/** 1 for the depth / stencil formats (D32_FLOAT, D24_UNORM_S8_UINT, D16_UNORM), 0 otherwise. */
int texture_format_is_depth(abyssal_engine_format format);

/** Levels of the full mip chain of a width x height image:
 *  floor(log2(max(width, height))) + 1; 0 when width or height is 0. */
uint32_t texture_full_mip_count(uint32_t width, uint32_t height);

/** Levels of a description: mip_levels, or the full chain when mip_levels is
 *  ABYSSAL_TEXTURE_MIP_FULL_CHAIN. The description must be valid. */
uint32_t texture_mip_count(const abyssal_engine_texture_desc* desc);

/** Size of level `level` along one axis: max(1, size >> level); 1 when level >= 32. */
uint32_t texture_level_extent(uint32_t size, uint32_t level);

/**
 * @brief   Structural check of a texture description (api/engine.h rules), in
 *          this order: format (< COUNT, not SWAPCHAIN), size_mode (< COUNT),
 *          usage (not 0, known bits only), depth format (only RENDER_TARGET
 *          without SAMPLED: unsupported otherwise), size (FIXED: width and
 *          height 1 .. TEXTURE_DESC_MAX_DIMENSION, mip_levels 0 or 1 .. the
 *          full chain; SWAPCHAIN: RENDER_TARGET with width = height = 0),
 *          generate_mips (0 or 1), RENDER_TARGET (mip_levels 1, generate_mips
 *          0, no initial_data), else generate_mips 1 needs at least 2 levels.
 *
 * @par Français
 *          Contrôle structurel d'une description de texture.
 *
 * @return  RETURN_SUCCESS, NULL_POINTER_EXCEPTION (desc NULL),
 *          GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION (depth format not allowed) or
 *          GRAPHICS_TEXTURE_EXCEPTION (any other broken rule).
 */
abyssal_engine_status texture_desc_validate(const abyssal_engine_texture_desc* desc);

/**
 * @brief   Check a VALID description against the picked GPU: width and height
 *          <= caps->max_dimension_2d (GRAPHICS_TEXTURE_EXCEPTION; a
 *          swapchain-sized texture is checked with its resolved size); a
 *          SAMPLED texture needs TEXTURE_FEATURE_SAMPLED (and
 *          TEXTURE_FEATURE_TRANSFER_DST unless it is a render target) on its
 *          format; a RENDER_TARGET texture needs TEXTURE_FEATURE_COLOR_ATTACHMENT
 *          (or TEXTURE_FEATURE_DEPTH_ATTACHMENT for a depth format);
 *          generate_mips needs TEXTURE_FEATURE_FILTER_LINEAR,
 *          TEXTURE_FEATURE_BLIT_SRC and TEXTURE_FEATURE_BLIT_DST
 *          (GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION).
 *
 * @return  RETURN_SUCCESS or the status of the first broken rule (dimension first).
 */
abyssal_engine_status texture_desc_check_device(const abyssal_engine_texture_desc* desc, const texture_device_caps* caps);

/** Bytes of a tightly packed width x height region of format (texel size x
 *  width x height, 64-bit, no overflow for the accepted dimensions); 0 for a
 *  format without texel size. */
uint64_t texture_region_bytes(abyssal_engine_format format, uint32_t width, uint32_t height);

/** Uncompressed bytes of every level of a VALID description (sum over the
 *  levels of texture_region_bytes): the GPU estimate counted before the
 *  device exists. */
uint64_t texture_estimate_bytes(const abyssal_engine_texture_desc* desc);

/**
 * @brief   Resolve and check the region of an update of a width x height
 *          texture with mip_count levels. region NULL = the whole level 0.
 *          Valid region: mip_level < mip_count, width and height > 0,
 *          x + width <= level width and y + height <= level height
 *          (overflow-safe: x or y near UINT32_MAX is refused).
 *
 * @par Français
 *          Résout (NULL = tout le niveau 0) et contrôle une région de mise à jour.
 *
 * @param region  Region of the texture level to update (NULL = whole level 0).
 * @param width         Texture width in pixels.
 * @param height        Texture height in pixels.
 * @param mip_count     Number of mip levels of the texture.
 * @param[out] out  The resolved region (unchanged on error).
 * @return  RETURN_SUCCESS or GRAPHICS_TEXTURE_EXCEPTION.
 */
abyssal_engine_status texture_region_resolve(uint32_t width, uint32_t height, uint32_t mip_count,
                                             const abyssal_engine_texture_region* region, abyssal_engine_texture_region* out);

#ifdef __cplusplus
}
#endif

#endif /* _INC_TEXTURE_DESCRIPTION_H_ */
