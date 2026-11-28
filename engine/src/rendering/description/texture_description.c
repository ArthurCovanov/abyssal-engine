/**
 * @file    texture_description.c
 * @brief   Pure checks of texture descriptions (see texture_description.h).
 *
 * @details STUB written by the lead to fix the build wiring: the
 *          implementation is delegated (DESIGN-0003 step S6).
 *
 * @par Français
 *          Contrôles purs des descriptions de textures.
 *
 * @note    Abyssal Engine
 */

#include "rendering/description/texture_description.h"

uint32_t texture_format_texel_size(abyssal_engine_format format) { (void)format; return 0; }
int texture_format_is_depth(abyssal_engine_format format) { (void)format; return 0; }
uint32_t texture_full_mip_count(uint32_t width, uint32_t height) { (void)width; (void)height; return 0; }
uint32_t texture_mip_count(const abyssal_engine_texture_desc* desc) { (void)desc; return 0; }
uint32_t texture_level_extent(uint32_t size, uint32_t level) { (void)size; (void)level; return 0; }
abyssal_engine_status texture_desc_validate(const abyssal_engine_texture_desc* desc) { (void)desc; return GRAPHICS_TEXTURE_EXCEPTION; }
abyssal_engine_status texture_desc_check_device(const abyssal_engine_texture_desc* desc, const texture_device_caps* caps)
{ (void)desc; (void)caps; return GRAPHICS_TEXTURE_EXCEPTION; }
uint64_t texture_region_bytes(abyssal_engine_format format, uint32_t width, uint32_t height) { (void)format; (void)width; (void)height; return 0; }
uint64_t texture_estimate_bytes(const abyssal_engine_texture_desc* desc) { (void)desc; return 0; }
abyssal_engine_status texture_region_resolve(uint32_t width, uint32_t height, uint32_t mip_count,
                                             const abyssal_engine_texture_region* region, abyssal_engine_texture_region* out)
{ (void)width; (void)height; (void)mip_count; (void)region; (void)out; return GRAPHICS_TEXTURE_EXCEPTION; }
