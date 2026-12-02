/**
 * @file    vulkan_graphics_pipeline.h
 * @brief   INTERNAL: Vulkan objects of one graphics pipeline built from an
 *          application description.
 *
 * @details One code path for every pipeline (all created at run time by
 *          the application since engine API v10): GPU-limit checks of the layout and
 *          the vertex input, descriptor set layouts + pipeline layout,
 *          shader modules (destroyed right after the pipeline is created),
 *          translated vertex input and fixed-function states, pipeline object
 *          for the given render pass. Called on device / render pass
 *          (re)creation and by renderer_add_pipeline, never on the frame path.
 *
 * @par Français
 *          Objets Vulkan d'un pipeline graphique construits à partir d'une
 *          description de l'application, par un seul chemin de code.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_VULKAN_GRAPHICS_PIPELINE_H_
#define _INC_VULKAN_GRAPHICS_PIPELINE_H_

#include <stdint.h>

#include <vulkan/vulkan.h>

#include "api/engine.h"
#include "rendering/vulkan/vulkan_pipeline_layout.h"

#ifdef __cplusplus
extern "C"
{
#endif

/** Step codes of vulkan_graphics_pipeline_create (renderer step code space). */
#define VULKAN_PIPELINE_SHADER_FAILURE        16  /**< Shader module rejected by the driver. */
#define VULKAN_PIPELINE_LAYOUT_FAILURE        17  /**< Set layout or pipeline layout creation failed. */
#define VULKAN_PIPELINE_CREATE_FAILURE        18  /**< vkCreateGraphicsPipelines failed. */
#define VULKAN_PIPELINE_LAYOUT_LIMIT_FAILURE  24  /**< Layout above the descriptor limits of the GPU. */
#define VULKAN_PIPELINE_VERTEX_LIMIT_FAILURE  25  /**< Vertex input above the vertex input limits of the GPU. */
#define VULKAN_PIPELINE_ATTACHMENT_LIMIT_FAILURE 26 /**< Colour attachments above maxColorAttachments (API v14). */
#define VULKAN_PIPELINE_PASS_FAILURE          27  /**< No compatible render pass (cache storage or creation failed). */

/** Vulkan objects of one pipeline (all VK_NULL_HANDLE = not built). */
typedef struct vulkan_graphics_pipeline
{
	vulkan_pipeline_layout layout;        /**< Set layouts + pipeline layout. */
	VkPipeline pipeline;                  /**< Pipeline object (depends on the render pass). */
} vulkan_graphics_pipeline;

/**
 * @brief   Build the Vulkan objects of a validated description.
 *
 * @par Français
 *          Construit les objets Vulkan d'une description validée.
 *
 * @param[in]  device       Logical device.
 * @param[in]  cache        Pipeline cache of the device, or VK_NULL_HANDLE (no cache).
 * @param[in]  limits       Limits of the physical device of device.
 * @param[in]  render_pass  Render pass the pipeline is compatible with (subpass 0).
 * @param[in]  desc         Description copied in the engine block.
 * @param[in]  shared_sets  The set layouts of desc->layout from the engine set
 *                          layout cache (borrowed, API v13), or NULL: the set
 *                          layouts are then created and owned by the pipeline.
 * @param[out] out          Built objects; left all VK_NULL_HANDLE on failure
 *                          (nothing leaks).
 * @return  0 on success, or a VULKAN_PIPELINE_* step code.
 */
int vulkan_graphics_pipeline_create(VkDevice device, VkPipelineCache cache, const VkPhysicalDeviceLimits* limits,
                                    VkRenderPass render_pass, const abyssal_engine_graphics_pipeline_desc* desc,
                                    const VkDescriptorSetLayout* shared_sets, vulkan_graphics_pipeline* out);

/**
 * @brief   Destroy the pipeline object, then its layout and set layouts.
 *          Safe on a partially built or already destroyed pipeline. The
 *          caller guarantees the GPU no longer uses it (device idle).
 *
 * @par Français
 *          Détruit le pipeline puis son layout ; sûr sur un objet partiel.
 */
void vulkan_graphics_pipeline_destroy(VkDevice device, vulkan_graphics_pipeline* pipeline);

#ifdef __cplusplus
}
#endif

#endif /* _INC_VULKAN_GRAPHICS_PIPELINE_H_ */
