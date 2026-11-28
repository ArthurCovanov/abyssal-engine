/**
 * @file    texture_description.c
 * @brief   Pure checks and arithmetic of texture descriptions (see texture_description.h).
 *
 * @details No allocation, no Vulkan, no engine state. The rules are the ones of
 *          api/engine.h (section textures, samplers, binding sets, API v13;
 *          render targets and swapchain-sized textures, API v14).
 *
 * @par Français
 *          Contrôles purs et calculs des descriptions de textures : règles de
 *          api/engine.h, sans allocation ni Vulkan.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>

#include "rendering/description/texture_description.h"

uint32_t texture_format_texel_size(abyssal_engine_format format)
{
	switch(format)
	{
	case ABYSSAL_FORMAT_RGBA8_UNORM:       return 4u;
	case ABYSSAL_FORMAT_RGBA8_SRGB:        return 4u;
	case ABYSSAL_FORMAT_RGBA16_FLOAT:      return 8u;
	case ABYSSAL_FORMAT_R32_FLOAT:         return 4u;
	case ABYSSAL_FORMAT_D32_FLOAT:         return 4u;
	case ABYSSAL_FORMAT_D24_UNORM_S8_UINT: return 4u;
	case ABYSSAL_FORMAT_D16_UNORM:         return 2u;
	case ABYSSAL_FORMAT_R8_UNORM:          return 1u;
	case ABYSSAL_FORMAT_RG8_UNORM:         return 2u;
	case ABYSSAL_FORMAT_BGRA8_UNORM:       return 4u;
	case ABYSSAL_FORMAT_BGRA8_SRGB:        return 4u;
	case ABYSSAL_FORMAT_RGBA32_FLOAT:      return 16u;
	default:                               return 0u; // SWAPCHAIN or out of range / SWAPCHAIN ou hors plage
	}
}

int texture_format_is_depth(abyssal_engine_format format)
{
	switch(format)
	{
	case ABYSSAL_FORMAT_D32_FLOAT:
	case ABYSSAL_FORMAT_D24_UNORM_S8_UINT:
	case ABYSSAL_FORMAT_D16_UNORM:
		return 1;
	default:
		return 0;
	}
}

uint32_t texture_full_mip_count(uint32_t width, uint32_t height)
{
	uint32_t m = 0u;   // largest side / plus grand côté
	uint32_t count = 0u;

	if(0u == width || 0u == height)
		return 0u;
	m = (width > height) ? width : height;
	while(0u != m)     // one level per halving: floor(log2(m)) + 1 / un niveau par division par 2
	{
		count++;
		m >>= 1;
	}
	return count;
}

uint32_t texture_mip_count(const abyssal_engine_texture_desc* desc)
{
	if(ABYSSAL_TEXTURE_MIP_FULL_CHAIN == desc->mip_levels)
		return texture_full_mip_count(desc->width, desc->height);
	return desc->mip_levels;
}

uint32_t texture_level_extent(uint32_t size, uint32_t level)
{
	uint32_t extent = 0u;

	if(level >= 32u)   // shift by 32 is undefined in C / décalage de 32 indéfini en C
		return 1u;
	extent = size >> level;
	return (0u == extent) ? 1u : extent;
}

abyssal_engine_status texture_desc_validate(const abyssal_engine_texture_desc* desc)
{
	uint32_t full = 0u;

	if(NULL == desc)
		return NULL_POINTER_EXCEPTION;
	// Format below COUNT and not SWAPCHAIN / format < COUNT et différent de SWAPCHAIN
	if((uint32_t)desc->format >= (uint32_t)ABYSSAL_FORMAT_COUNT || ABYSSAL_FORMAT_SWAPCHAIN == desc->format)
		return GRAPHICS_TEXTURE_EXCEPTION;
	if((uint32_t)desc->size_mode >= (uint32_t)ABYSSAL_TEXTURE_SIZE_COUNT)
		return GRAPHICS_TEXTURE_EXCEPTION;
	if(0u == desc->usage || 0u != (desc->usage & ~(uint32_t)ABYSSAL_TEXTURE_USAGE_ALL))
		return GRAPHICS_TEXTURE_EXCEPTION;
	const int render_target = 0u != (desc->usage & ABYSSAL_TEXTURE_USAGE_RENDER_TARGET);
	// Depth formats: render targets that are not sampled (no depth sampling yet)
	// Formats de profondeur : cibles de rendu non échantillonnées (pas encore d'échantillonnage)
	if(0 != texture_format_is_depth(desc->format) && (!render_target || 0u != (desc->usage & ABYSSAL_TEXTURE_USAGE_SAMPLED)))
		return GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION;
	if(ABYSSAL_TEXTURE_SIZE_SWAPCHAIN == desc->size_mode)
	{
		// Sized by the swapchain: no size in the description / taille donnée par la swapchain
		if(!render_target || 0u != desc->width || 0u != desc->height)
			return GRAPHICS_TEXTURE_EXCEPTION;
	}
	else
	{
		if(0u == desc->width || TEXTURE_DESC_MAX_DIMENSION < desc->width)
			return GRAPHICS_TEXTURE_EXCEPTION;
		if(0u == desc->height || TEXTURE_DESC_MAX_DIMENSION < desc->height)
			return GRAPHICS_TEXTURE_EXCEPTION;
		full = texture_full_mip_count(desc->width, desc->height);
		if(ABYSSAL_TEXTURE_MIP_FULL_CHAIN != desc->mip_levels && desc->mip_levels > full)
			return GRAPHICS_TEXTURE_EXCEPTION;
	}
	if(desc->generate_mips > 1u)
		return GRAPHICS_TEXTURE_EXCEPTION;
	// Render targets: one level written by passes only / un niveau, écrit par les passes seulement
	if(render_target)
		return (1u == desc->mip_levels && 0u == desc->generate_mips && NULL == desc->initial_data) ? RETURN_SUCCESS
		                                                                                          : GRAPHICS_TEXTURE_EXCEPTION;
	// generate_mips needs two levels at least / il faut deux niveaux au moins pour générer les mips
	if(1u == desc->generate_mips && texture_mip_count(desc) < 2u)
		return GRAPHICS_TEXTURE_EXCEPTION;
	return RETURN_SUCCESS;
}

abyssal_engine_status texture_desc_check_device(const abyssal_engine_texture_desc* desc, const texture_device_caps* caps)
{
	uint32_t features = 0u;
	uint32_t needed = 0u;

	if(desc->width > caps->max_dimension_2d || desc->height > caps->max_dimension_2d)
		return GRAPHICS_TEXTURE_EXCEPTION;
	// Defensive: the format indexes the caps table / garde : le format indexe la table des capacités
	if((uint32_t)desc->format >= (uint32_t)ABYSSAL_FORMAT_COUNT)
		return GRAPHICS_TEXTURE_EXCEPTION;
	features = caps->format_features[desc->format];
	const int render_target = 0u != (desc->usage & ABYSSAL_TEXTURE_USAGE_RENDER_TARGET);
	if(0u != (desc->usage & ABYSSAL_TEXTURE_USAGE_SAMPLED))
	{
		// Uploaded textures are copy destinations; render targets are written by passes
		// Les textures envoyées sont destinations de copie ; les cibles sont écrites par les passes
		needed = TEXTURE_FEATURE_SAMPLED | (render_target ? 0u : TEXTURE_FEATURE_TRANSFER_DST);
		if(needed != (features & needed))
			return GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION;
	}
	if(render_target)
	{
		needed = texture_format_is_depth(desc->format) ? TEXTURE_FEATURE_DEPTH_ATTACHMENT : TEXTURE_FEATURE_COLOR_ATTACHMENT;
		if(needed != (features & needed))
			return GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION;
	}
	if(1u == desc->generate_mips)
	{
		needed = TEXTURE_FEATURE_FILTER_LINEAR | TEXTURE_FEATURE_BLIT_SRC | TEXTURE_FEATURE_BLIT_DST;
		if(needed != (features & needed))
			return GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION;
	}
	return RETURN_SUCCESS;
}

uint64_t texture_region_bytes(abyssal_engine_format format, uint32_t width, uint32_t height)
{
	uint32_t texel = texture_format_texel_size(format);

	if(0u == texel)
		return 0u;
	// 64-bit before each multiplication / multiplication en 64 bits
	return (uint64_t)texel * (uint64_t)width * (uint64_t)height;
}

uint64_t texture_estimate_bytes(const abyssal_engine_texture_desc* desc)
{
	uint32_t levels = texture_mip_count(desc);
	uint32_t level = 0u;
	uint64_t total = 0u;

	for(level = 0u; level < levels; level++)
	{
		total += texture_region_bytes(desc->format,
		                              texture_level_extent(desc->width, level),
		                              texture_level_extent(desc->height, level));
	}
	return total;
}

abyssal_engine_status texture_region_resolve(uint32_t width, uint32_t height, uint32_t mip_count,
                                             const abyssal_engine_texture_region* region, abyssal_engine_texture_region* out)
{
	abyssal_engine_texture_region resolved;
	uint32_t level_width = 0u;
	uint32_t level_height = 0u;

	if(NULL == out)
		return NULL_POINTER_EXCEPTION;
	if(NULL == region)
	{
		resolved.mip_level = 0u;
		resolved.x = 0u;
		resolved.y = 0u;
		resolved.width = width;
		resolved.height = height;
	}
	else
	{
		resolved = *region;
	}
	if(resolved.mip_level >= mip_count || 0u == resolved.width || 0u == resolved.height)
		return GRAPHICS_TEXTURE_EXCEPTION;
	level_width = texture_level_extent(width, resolved.mip_level);
	level_height = texture_level_extent(height, resolved.mip_level);
	// Subtraction form: x + width could wrap / forme soustractive : x + width peut déborder
	if(resolved.x > level_width || resolved.width > level_width - resolved.x)
		return GRAPHICS_TEXTURE_EXCEPTION;
	if(resolved.y > level_height || resolved.height > level_height - resolved.y)
		return GRAPHICS_TEXTURE_EXCEPTION;
	*out = resolved;
	return RETURN_SUCCESS;
}
