/**
 * @file    vulkan_pipeline_state.h
 * @brief   INTERNAL: Vulkan translation of the application pipeline states.
 *
 * @details Turns a validated abyssal_engine_pipeline_state_desc (copied in
 *          the engine block, see
 *          rendering/description/pipeline_state_description.h) into the
 *          input assembly, rasterization, multisample, depth/stencil and
 *          colour blend states of a graphics pipeline. Pure translation (no
 *          Vulkan call, no allocation: fixed-size arrays), so it is testable
 *          without a GPU. Viewport and scissor stay dynamic and are not part
 *          of this module.
 *
 * @par Français
 *          Traduction Vulkan des états du pipeline décrits par l'application ;
 *          traduction pure, sans appel Vulkan ni allocation.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_VULKAN_PIPELINE_STATE_H_
#define _INC_VULKAN_PIPELINE_STATE_H_

#include <stdint.h>

#include <vulkan/vulkan.h>

#include "api/engine.h"
#include "rendering/description/pipeline_state_description.h"

#ifdef __cplusplus
extern "C"
{
#endif

/** Vulkan fixed-function states of one graphics pipeline. */
typedef struct vulkan_pipeline_state
{
	VkPipelineInputAssemblyStateCreateInfo input_assembly;
	VkPipelineRasterizationStateCreateInfo rasterization;
	VkPipelineMultisampleStateCreateInfo multisample;
	VkPipelineDepthStencilStateCreateInfo depth_stencil;  /**< Ignored by Vulkan while the render pass has no depth attachment. */
	VkPipelineColorBlendAttachmentState color_blend_attachments[ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS]; /**< One per colour attachment. */
	uint32_t color_blend_attachment_count;
} vulkan_pipeline_state;

/**
 * @brief   Translate validated pipeline states into Vulkan states.
 *
 * @details An empty colour blend array gives the default state (no
 *          blending, every channel written) for each colour attachment.
 *
 * @par Français
 *          Traduit des états validés en états Vulkan (tableau de blend vide =
 *          état par défaut pour chaque attachment couleur).
 *
 * @param[in]  desc                    States accepted by pipeline_state_desc_check.
 * @param[in]  color_attachment_count  Colour attachments of the pipeline
 *                                     (1..ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS).
 * @param[out] out                     Vulkan states (unused entries zeroed).
 */
void vulkan_pipeline_state_translate(const abyssal_engine_pipeline_state_desc* desc, uint32_t color_attachment_count,
                                     vulkan_pipeline_state* out);

/**
 * @brief   Colour blend state of a graphics pipeline pointing into state.
 *
 * @par Français
 *          État de blend couleur d'un pipeline, pointant dans state.
 *
 * @param[in] state  Translated states; must outlive the returned create info
 *                   (it points into state's attachment array).
 * @return  The colour blend state (no logic operation, blend constants 0).
 */
VkPipelineColorBlendStateCreateInfo vulkan_pipeline_color_blend_state(const vulkan_pipeline_state* state);

#ifdef __cplusplus
}
#endif

#endif /* _INC_VULKAN_PIPELINE_STATE_H_ */
