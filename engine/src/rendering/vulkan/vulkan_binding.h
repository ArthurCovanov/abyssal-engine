/**
 * @file    vulkan_binding.h
 * @brief   INTERNAL: Vulkan set layouts, descriptor pools and descriptor sets
 *          of the renderer (struct renderer_set_layout,
 *          renderer_descriptor_pool and renderer_binding_set behind
 *          rendering/renderer.h, engine API v13, DESIGN-0003 step S6).
 *
 * @details A set layout part points to the normalized key kept by the engine
 *          cache (rendering/binding/set_layout_cache.h) and creates its
 *          VkDescriptorSetLayout on demand (pipeline builds, descriptor set
 *          allocation): one Vulkan object per distinct content, shared by every
 *          pipeline layout and binding set that declare it. A descriptor pool
 *          is created with VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT
 *          (sets go back one by one); the engine keeps the extensible list
 *          and the counts. A binding set part is one VkDescriptorSet and the
 *          pool it came from. No wait, no host allocation.
 *
 * @par Français
 *          Layouts de sets (créés à la demande depuis la clé du cache),
 *          pools de descripteurs (sets libérés un par un) et descriptor sets.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_VULKAN_BINDING_H_
#define _INC_VULKAN_BINDING_H_

#include <stdint.h>

#include <vulkan/vulkan.h>

#include "rendering/description/binding_set_description.h"
#include "rendering/renderer.h"

/** Backend part of one cached set layout. */
struct renderer_set_layout
{
	const set_layout_key* key;       /**< Content (owned by the engine cache entry). */
	VkDescriptorSetLayout layout;    /**< VK_NULL_HANDLE until renderer_set_layout_ensure. */
};

/** Backend part of one descriptor pool. */
struct renderer_descriptor_pool
{
	VkDescriptorPool pool;           /**< VK_NULL_HANDLE = not created. */
};

/** Backend part of one binding set (descriptor set). */
struct renderer_binding_set
{
	VkDescriptorSet set;             /**< VK_NULL_HANDLE = not allocated. */
	VkDescriptorPool pool;           /**< Pool it was allocated from. */
};

/** VkDescriptorSetLayout of a cached layout, created when missing; VK_NULL_HANDLE on failure. */
VkDescriptorSetLayout vulkan_set_layout_handle(VkDevice device, struct renderer_set_layout* layout);

#endif /* _INC_VULKAN_BINDING_H_ */
