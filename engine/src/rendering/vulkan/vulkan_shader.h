/**
 * @file    vulkan_shader.h
 * @brief   INTERNAL: Vulkan translation of the application shader descriptions.
 *
 * @details Translates stage masks (pipeline layout) and turns a validated
 *          abyssal_engine_shader_desc array (copied in the
 *          engine block, see rendering/description/shader_description.h) into
 *          VkShaderModules and VkPipelineShaderStageCreateInfos. The modules
 *          are only needed while vkCreateGraphicsPipelines runs: the caller
 *          destroys them right after. Arrays are caller-provided (at most
 *          ABYSSAL_ENGINE_MAX_SHADERS entries): no allocation by the engine.
 *
 * @par Français
 *          Traduction Vulkan des descriptions de shaders de l'application
 *          (modules + infos d'étages) ; tableaux fournis par l'appelant,
 *          aucune allocation par le moteur.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_VULKAN_SHADER_H_
#define _INC_VULKAN_SHADER_H_

#include <stdint.h>

#include <vulkan/vulkan.h>

#include "api/engine.h"

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * @brief   Vulkan stage flags of an ABYSSAL_SHADER_STAGE_BIT mask (bits of
 *          undeclared stages are ignored: masks are validated before).
 *
 * @par Français
 *          Drapeaux d'étages Vulkan d'un masque ABYSSAL_SHADER_STAGE_BIT.
 */
VkShaderStageFlags vulkan_shader_stage_flags(uint32_t stage_flags);

/**
 * @brief   Create one VkShaderModule per description and fill the matching
 *          stage create info (stage bit, module, entry point of the copy).
 *
 * @par Français
 *          Crée un VkShaderModule par description et remplit l'info d'étage
 *          correspondante (bit d'étage, module, point d'entrée).
 *
 * @param[in]  device   Logical device.
 * @param[in]  shaders  count validated descriptions; they must outlive the
 *                      pipeline creation (pName points to their entry_point).
 * @param[in]  count    1..ABYSSAL_ENGINE_MAX_SHADERS.
 * @param[out] modules  count handles (VK_NULL_HANDLE on failure).
 * @param[out] stages   count stage create infos.
 *
 * @return  1 on success; 0 when the driver rejects a module (the modules
 *          already created are destroyed, every handle is VK_NULL_HANDLE).
 */
int vulkan_shader_stages_create(VkDevice device,
                                const abyssal_engine_shader_desc* shaders,
                                uint32_t count,
                                VkShaderModule* modules,
                                VkPipelineShaderStageCreateInfo* stages);

/**
 * @brief   Destroy count modules (VK_NULL_HANDLE entries skipped) and reset
 *          them to VK_NULL_HANDLE. Safe on a partially filled array.
 *
 * @par Français
 *          Détruit count modules (les VK_NULL_HANDLE sont ignorés) et les remet
 *          à VK_NULL_HANDLE ; sûr sur un tableau partiellement rempli.
 */
void vulkan_shader_modules_destroy(VkDevice device, VkShaderModule* modules, uint32_t count);

#ifdef __cplusplus
}
#endif

#endif /* _INC_VULKAN_SHADER_H_ */
