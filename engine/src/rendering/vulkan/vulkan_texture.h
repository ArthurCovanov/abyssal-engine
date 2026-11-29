/**
 * @file    vulkan_texture.h
 * @brief   INTERNAL: Vulkan textures and samplers of the renderer (struct
 *          renderer_texture and struct renderer_sampler behind
 *          rendering/renderer.h, engine API v13, DESIGN-0003 step S6).
 *
 * @details A texture is a 2D VkImage in optimal tiling created WITHOUT memory
 *          (renderer_texture_prepare: Vulkan 1.1 core
 *          vkGetImageMemoryRequirements2 + VkMemoryDedicatedRequirements give
 *          the logical size the engine counts before allocating), then bound to
 *          memory of the engine GPU allocator (GPU_KIND_OPTIMAL, intent
 *          GPU_ONLY, category GPU) with one sampled view of every level
 *          (renderer_texture_bind_memory). `layout` tracks the layout of every
 *          level between frames (UNDEFINED until the first upload or
 *          initialization, SHADER_READ_ONLY_OPTIMAL afterwards): uploads are
 *          recorded at the head of a frame (or of an upload-only submit),
 *          outside any render pass. A sampler is one VkSampler. Nothing here
 *          waits for the GPU or allocates host memory (the GPU allocator
 *          metadata goes through the engine allocator).
 *
 * @par Français
 *          Textures et samplers Vulkan du renderer : image sans mémoire,
 *          exigences du driver (cœur 1.1), mémoire de l'allocateur GPU, vue de
 *          tous les niveaux, layout suivi entre les frames ; un VkSampler.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_VULKAN_TEXTURE_H_
#define _INC_VULKAN_TEXTURE_H_

#include <stdint.h>

#include <vulkan/vulkan.h>

#include "rendering/description/texture_description.h"
#include "rendering/renderer.h"
#include "rendering/vulkan/vulkan_gpu_memory.h"

/** Backend state of one texture (storage owned by the engine, zeroed before prepare). */
struct renderer_texture
{
	VkImage image;                   /**< VK_NULL_HANDLE = nothing created. */
	VkImageView view;                /**< Sampled view of every level (VK_NULL_HANDLE before bind). */
	gpu_allocation allocation;       /**< memory == 0 = no memory. */
	VkMemoryRequirements requirements;
	VkFormat format;                 /**< Vulkan format of desc.format. */
	uint32_t width, height;          /**< Level 0 extent. */
	uint32_t mip_levels;             /**< Level count (>= 1). */
	VkImageLayout layout;            /**< Layout of every level as recorded so far (UNDEFINED, SHADER_READ_ONLY_OPTIMAL, or
	                                      COLOR / DEPTH_STENCIL_ATTACHMENT_OPTIMAL for render targets, API v14). */
	VkImageAspectFlags aspect;       /**< COLOR, DEPTH, or DEPTH | STENCIL (D24_UNORM_S8_UINT). */
	uint8_t render_target;           /**< ABYSSAL_TEXTURE_USAGE_RENDER_TARGET: written by passes. */
	uint8_t sampled;                 /**< ABYSSAL_TEXTURE_USAGE_SAMPLED. */
	uint8_t readable;                /**< Transfer source usage (render targets whose format allows it: test read-back). */
	uint32_t texel_size;             /**< Bytes per texel (tight rows). */
	uint8_t generate_mips;           /**< Levels > 0 blitted from level 0 (transfer source usage). */
	uint8_t requires_dedicated;
	uint8_t prefers_dedicated;
};

/** Backend state of one sampler (storage owned by the engine, zeroed before create). */
struct renderer_sampler
{
	VkSampler sampler;               /**< VK_NULL_HANDLE = not created. */
};

/** Vulkan format of a texture format, VK_FORMAT_UNDEFINED when there is none
 *  (ABYSSAL_FORMAT_SWAPCHAIN, out of range). */
VkFormat vulkan_texture_format(abyssal_engine_format format);

/** Fill caps from the physical device: maxImageDimension2D and, per
 *  abyssal_engine_format, the TEXTURE_FEATURE_* bits of its optimal tiling
 *  features (vkGetPhysicalDeviceFormatProperties). */
void vulkan_texture_device_caps(VkPhysicalDevice physical_device, texture_device_caps* caps);

/** Pure translation of a validated sampler description (anisotropy = the
 *  effective value, 1 = off; max_lod 0 = VK_LOD_CLAMP_NONE). */
void vulkan_sampler_info(const abyssal_engine_sampler_desc* desc, float anisotropy, VkSamplerCreateInfo* out);

#endif /* _INC_VULKAN_TEXTURE_H_ */
