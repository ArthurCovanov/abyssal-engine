/**
 * @file    vulkan_vertex_input.h
 * @brief   INTERNAL: Vulkan translation of the application vertex input.
 *
 * @details Turns a validated abyssal_engine_vertex_input_desc (copied in the
 *          engine block, see rendering/description/vertex_input_description.h)
 *          into the VkVertexInputBindingDescription and
 *          VkVertexInputAttributeDescription arrays of the graphics pipeline
 *          vertex input state. Pure translation (no Vulkan call, no
 *          allocation: fixed-size arrays at the engine maxima), so it is
 *          testable without a GPU. Vertex buffers (memory, binding commands)
 *          are not part of this module.
 *
 * @par Français
 *          Traduction Vulkan des entrées vertex décrites par l'application :
 *          tableaux de bindings et d'attributs de l'état vertex input du
 *          pipeline ; traduction pure, sans appel Vulkan ni allocation.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_VULKAN_VERTEX_INPUT_H_
#define _INC_VULKAN_VERTEX_INPUT_H_

#include <stdint.h>

#include <vulkan/vulkan.h>

#include "api/engine.h"
#include "rendering/description/vertex_input_description.h"

#ifdef __cplusplus
extern "C"
{
#endif

/** Vulkan vertex input descriptions of one pipeline (counts 0 = no vertex input). */
typedef struct vulkan_vertex_input
{
	VkVertexInputBindingDescription bindings[ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS];       /**< In description order. */
	uint32_t binding_count;
	VkVertexInputAttributeDescription attributes[ABYSSAL_ENGINE_MAX_VERTEX_ATTRIBUTES]; /**< In description order. */
	uint32_t attribute_count;
} vulkan_vertex_input;

/**
 * @brief   Vulkan format of an engine vertex format.
 *
 * @par Français
 *          Format Vulkan d'un format vertex du moteur.
 *
 * @param[in] format  Any value.
 * @return  The VkFormat; VK_FORMAT_UNDEFINED when format is not an
 *          abyssal_engine_vertex_format.
 */
VkFormat vulkan_vertex_format(abyssal_engine_vertex_format format);

/**
 * @brief   Vertex input limits of a GPU, from its Vulkan limits.
 *
 * @par Français
 *          Limites d'entrées vertex d'un GPU, à partir de ses limites Vulkan.
 *
 * @param[in]  device_limits  VkPhysicalDeviceProperties::limits of the picked GPU.
 * @param[out] limits         Limits for vertex_input_check_limits.
 */
void vulkan_vertex_input_limits(const VkPhysicalDeviceLimits* device_limits, vertex_input_limits* limits);

/**
 * @brief   Translate a validated vertex input into Vulkan descriptions.
 *
 * @par Français
 *          Traduit des entrées vertex validées en descriptions Vulkan.
 *
 * @param[in]  desc  Vertex input accepted by vertex_input_desc_check.
 * @param[out] out   Descriptions (unused entries zeroed).
 */
void vulkan_vertex_input_translate(const abyssal_engine_vertex_input_desc* desc, vulkan_vertex_input* out);

/**
 * @brief   Vertex input state of a graphics pipeline pointing into input.
 *
 * @par Français
 *          État vertex input d'un pipeline, pointant dans input.
 *
 * @param[in] input  Translated descriptions; must outlive the returned
 *                   state (it points into input's arrays).
 * @return  The state; NULL array pointers when the counts are 0.
 */
VkPipelineVertexInputStateCreateInfo vulkan_vertex_input_state(const vulkan_vertex_input* input);

#ifdef __cplusplus
}
#endif

#endif /* _INC_VULKAN_VERTEX_INPUT_H_ */
