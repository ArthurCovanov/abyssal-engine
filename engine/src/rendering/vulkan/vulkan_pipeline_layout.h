/**
 * @file    vulkan_pipeline_layout.h
 * @brief   INTERNAL: Vulkan translation of the application pipeline layout.
 *
 * @details Turns a validated abyssal_engine_pipeline_layout_desc (copied in
 *          the engine block, see
 *          rendering/description/pipeline_layout_description.h) into one
 *          VkDescriptorSetLayout per set and the VkPipelineLayout of the
 *          graphics pipeline. Device level: created once with the logical
 *          device, destroyed with it after the pipeline. Fixed-size arrays
 *          (engine maxima), so no allocation by the engine. Descriptor pools
 *          and sets (allocation, update, binding) are not part of this module.
 *
 * @par Français
 *          Traduction Vulkan du pipeline layout décrit par l'application :
 *          un VkDescriptorSetLayout par set + le VkPipelineLayout ; niveau
 *          device, tableaux de taille fixe, aucune allocation par le moteur.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_VULKAN_PIPELINE_LAYOUT_H_
#define _INC_VULKAN_PIPELINE_LAYOUT_H_

#include <stdint.h>

#include <vulkan/vulkan.h>

#include "api/engine.h"
#include "rendering/description/pipeline_layout_description.h"

#ifdef __cplusplus
extern "C"
{
#endif

/** Vulkan objects of one pipeline layout (all VK_NULL_HANDLE / 0 when not created). */
typedef struct vulkan_pipeline_layout
{
	VkDescriptorSetLayout set_layouts[ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS]; /**< One per described set, in set order. */
	uint32_t set_layout_count;  /**< Number of entries of set_layouts created or borrowed. */
	VkPipelineLayout layout;    /**< Pipeline layout referencing set_layouts. */
	uint8_t owns_set_layouts;   /**< 1: set_layouts were created here (destroyed with the layout); 0: borrowed
	                                from the engine set layout cache (API v13), never destroyed here. */
} vulkan_pipeline_layout;

/**
 * @brief   Backend-neutral descriptor limits of a GPU, from its Vulkan limits.
 *
 * @par Français
 *          Limites de descripteurs d'un GPU, à partir de ses limites Vulkan.
 *
 * @param[in]  device_limits  VkPhysicalDeviceProperties::limits of the picked GPU.
 * @param[out] limits         Limits for pipeline_layout_check_limits.
 */
void vulkan_pipeline_layout_limits(const VkPhysicalDeviceLimits* device_limits, pipeline_layout_limits* limits);

/** Vulkan descriptor type of an abyssal_engine_descriptor_type (VK_DESCRIPTOR_TYPE_MAX_ENUM when out of range). */
VkDescriptorType vulkan_descriptor_type(abyssal_engine_descriptor_type type);

/**
 * @brief   Create the set layouts, then the pipeline layout of a validated
 *          description.
 *
 * @par Français
 *          Crée les layouts de sets puis le pipeline layout d'une description validée.
 *
 * @param[in]  device  Logical device.
 * @param[in]  desc    Layout accepted by pipeline_layout_desc_check (and by
 *                     pipeline_layout_check_limits for this device).
 * @param[out] out     Created objects.
 * @return  1 on success; 0 when the driver fails (objects already created are
 *          destroyed, out is all VK_NULL_HANDLE / 0).
 */
int vulkan_pipeline_layout_create(VkDevice device, const abyssal_engine_pipeline_layout_desc* desc, vulkan_pipeline_layout* out);

/**
 * @brief   Create the pipeline layout of a validated description from set
 *          layouts that already exist (the engine set layout cache, API v13):
 *          shared_sets[i] is the VkDescriptorSetLayout of set i
 *          (desc->set_layout_count entries, none VK_NULL_HANDLE). They are
 *          borrowed: vulkan_pipeline_layout_destroy never destroys them.
 *
 * @par Français
 *          Crée le pipeline layout à partir de layouts de sets partagés (empruntés).
 *
 * @return  1 on success; 0 when the driver fails (out zeroed).
 */
int vulkan_pipeline_layout_create_shared(VkDevice device, const abyssal_engine_pipeline_layout_desc* desc,
                                         const VkDescriptorSetLayout* shared_sets, vulkan_pipeline_layout* out);

/**
 * @brief   Destroy the pipeline layout then the set layouts and reset out.
 *          Safe on a partially created or zeroed struct.
 *
 * @par Français
 *          Détruit le pipeline layout puis les layouts de sets ; sûr sur une
 *          structure partiellement créée ou nulle.
 */
void vulkan_pipeline_layout_destroy(VkDevice device, vulkan_pipeline_layout* layout);

#ifdef __cplusplus
}
#endif

#endif /* _INC_VULKAN_PIPELINE_LAYOUT_H_ */
