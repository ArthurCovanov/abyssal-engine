/**
 * @file    vulkan_texture.c
 * @brief   Vulkan textures and samplers (see vulkan_texture.h).
 *
 * @details STUB written by the lead to fix the build wiring: the backend is
 *          delegated (DESIGN-0003 step S6). Every creation fails with
 *          GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION / GRAPHICS_SAMPLER_EXCEPTION.
 *
 * @par Français
 *          Textures et samplers Vulkan (ébauche).
 *
 * @note    Abyssal Engine
 */

#include <string.h>

#include "rendering/vulkan/vulkan_renderer.h"
#include "rendering/vulkan/vulkan_texture.h"

VkFormat vulkan_texture_format(abyssal_engine_format format)
{
	(void)format;
	return VK_FORMAT_UNDEFINED;
}

void vulkan_texture_device_caps(VkPhysicalDevice physical_device, texture_device_caps* caps)
{
	(void)physical_device;
	memset(caps, 0, sizeof(*caps));
}

size_t renderer_texture_size(void)
{
	return sizeof(struct renderer_texture);
}

AbyssalReturnInfo renderer_texture_prepare(renderer* r, renderer_texture* texture, const renderer_texture_desc* desc,
                                           uint64_t* logical_bytes)
{
	(void)r;
	(void)texture;
	(void)desc;
	*logical_bytes = 0;
	return CREATE_RETURN_INFO(GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION);
}

AbyssalReturnInfo renderer_texture_bind_memory(renderer* r, renderer_texture* texture)
{
	(void)r;
	(void)texture;
	return CREATE_RETURN_INFO(GPU_OUT_OF_MEMORY_EXCEPTION);
}

void renderer_release_texture(renderer* r, renderer_texture* texture)
{
	(void)r;
	memset(texture, 0, sizeof(*texture));
}

void renderer_cmd_texture_upload(renderer* r, const renderer_buffer* staging, renderer_texture* texture,
                                 const abyssal_engine_texture_region* region, int regenerate_mips)
{
	(void)r;
	(void)staging;
	(void)texture;
	(void)region;
	(void)regenerate_mips;
}

void renderer_cmd_texture_initialize(renderer* r, renderer_texture* texture)
{
	(void)r;
	(void)texture;
}

size_t renderer_sampler_size(void)
{
	return sizeof(struct renderer_sampler);
}

AbyssalReturnInfo renderer_sampler_create(renderer* r, renderer_sampler* sampler, const abyssal_engine_sampler_desc* desc,
                                          float anisotropy)
{
	(void)r;
	(void)sampler;
	(void)desc;
	(void)anisotropy;
	return CREATE_RETURN_INFO(GRAPHICS_SAMPLER_EXCEPTION);
}

void renderer_release_sampler(renderer* r, renderer_sampler* sampler)
{
	(void)r;
	memset(sampler, 0, sizeof(*sampler));
}

AbyssalReturnInfo renderer_test_read_texture(renderer* r, const renderer_texture* texture, uint32_t level, void* out, uint64_t size)
{
	(void)r;
	(void)texture;
	(void)level;
	(void)out;
	(void)size;
	return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
}
