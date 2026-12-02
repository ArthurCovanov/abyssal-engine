/**
 * @file    renderer_internal.h
 * @brief   Internal declarations shared by the Vulkan renderer translation
 *          units (vulkan_renderer.c + renderer/renderer_*.c). Not public.
 *
 * @details Functions that were file-static in the former single
 *          vulkan_renderer.c and are now used across files carry the vkr_
 *          prefix (internal linkage is impossible across translation units;
 *          the prefix keeps them out of the way of application symbols).
 *
 * @par Français
 *          Déclarations internes partagées par les unités du renderer Vulkan
 *          (préfixe vkr_ pour les fonctions devenues inter-fichiers).
 *
 * @note    Abyssal Engine
 */
#ifndef ABYSSAL_VULKAN_RENDERER_INTERNAL_H
#define ABYSSAL_VULKAN_RENDERER_INTERNAL_H

#include <stdio.h>
#include <stdlib.h>

#include "rendering/vulkan/vulkan_renderer.h"
#include "rendering/description/graphics_pipeline_description.h"
#include "rendering/vulkan/vulkan_binding.h"
#include "rendering/vulkan/vulkan_buffer.h"
#include "rendering/vulkan/vulkan_texture.h"
#include "rendering/vulkan/vulkan_shader.h"
#include "rendering/vulkan/vulkan_version.h"

/** Step code: no device reaches Vulkan 1.1 (pickPhysicalDevice) -> GRAPHICS_VULKAN_VERSION_EXCEPTION. */
#define RENDERER_VULKAN_VERSION_FAILURE 26

/**
 * @brief	Cached swapchain support query results for a physical device.
 *
 * @par Français
 *		Résultats mis en cache de la requête de support swapchain pour un
 *		périphérique physique.
 */
typedef struct
{
	VkSurfaceCapabilitiesKHR capabilities;
	VkSurfaceFormatKHR* surfaceFormats;
	uint32_t surfaceFormatsCount;
	VkPresentModeKHR* presentModes;
	uint32_t presentModesCount;
}SwapChainSupportDetails;

/** createSwapchainLevelObjects result: zero drawable extent, nothing built (not an error). */
#define SWAPCHAIN_DEFERRED (-1)

/* renderer_instance.c */
int vkr_createInstance(VulkanDatas *vulkanDatas);
uint32_t vkr_negotiateInstanceVersion(void);
void vkr_initVulkanDatas(VulkanDatas *vulkanDatas, const abyssal_engine_host *host, int debug, uint32_t apiVersion);
void vkr_DestroyDebugReportCallbackEXT(VkInstance instance, VkDebugReportCallbackEXT callback, const VkAllocationCallbacks* pAllocator);
int vkr_setupDebugCallback(VulkanDatas* vulkanDatas);
void vkr_destroyVulkanDatas(VulkanDatas *vulkanDatas);

/* renderer_device.c */
SwapChainSupportDetails vkr_initSwapChainSupportDetails(VkPhysicalDevice device, VulkanDatas* vulkanDatas);
void vkr_destroySwapChainSupportDetails(SwapChainSupportDetails* swapChainSupportDetails);
void vkr_waitDeviceIdle(VulkanDatas *vulkanDatas);
void vkr_destroyDeviceLevelObjects(VulkanDatas *vulkanDatas);
int vkr_createDeviceLevelObjects(VulkanDatas *vulkanDatas);
int vkr_verifyPresentSupport(VulkanDatas *vulkanDatas);

/* renderer_swapchain.c */
int vkr_createRenderPass(VulkanDatas *vulkanDatas);
void vkr_destroySwapchainLevelObjects(VulkanDatas *vulkanDatas, int destroy_swapchain_handle);
void vkr_destroySurfaceObject(VulkanDatas *vulkanDatas);
int vkr_createSwapchainLevelObjects(VulkanDatas *vulkanDatas);

/* renderer_pipelines.c */
AbyssalReturnCode vkr_stepFailureStatus(int code);
void vkr_destroyRenderPassAndPipelines(VulkanDatas *vulkanDatas);
int vkr_ensureRenderPassAndPipelines(VulkanDatas *vulkanDatas);

/* renderer_frame.c */
int vkr_recreateInFlightFenceSignaled(VulkanDatas *vulkanDatas, uint32_t frame);

#endif /* ABYSSAL_VULKAN_RENDERER_INTERNAL_H */
