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

/*
 * Step codes of the renderer (int results of the create helpers, mapped to a public status by
 * vkr_stepFailureStatus). They share one number space with VULKAN_PIPELINE_* (16-18, 24-27) and
 * VULKAN_RENDERING_* (15, 19): every value must stay unique. Bare numbers still used by the
 * helpers: 1, 8-14, 20, 21, 23.
 * Codes d'étape du renderer : même espace que VULKAN_PIPELINE_* et VULKAN_RENDERING_*, valeurs uniques.
 */
/** vkCreateInstance failed. */
#define RENDERER_INSTANCE_FAILURE 5
/** The debug-report callback could not be created. */
#define RENDERER_DEBUG_CALLBACK_FAILURE 6
/** A host (C library) allocation of the Vulkan setup failed -> GRAPHICS_INIT_EXCEPTION, full rollback. */
#define RENDERER_HOST_ALLOCATION_FAILURE 7
/** Step code: no device reaches Vulkan 1.1 (pickPhysicalDevice) -> GRAPHICS_VULKAN_VERSION_EXCEPTION.
 *  (Was 26, the value of VULKAN_PIPELINE_ATTACHMENT_LIMIT_FAILURE: that pipeline failure was reported as
 *  a Vulkan version failure.) */
#define RENDERER_VULKAN_VERSION_FAILURE 28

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
int vkr_initVulkanDatas(VulkanDatas *vulkanDatas, const abyssal_engine_host *host, int debug, uint32_t apiVersion);
void vkr_DestroyDebugReportCallbackEXT(VkInstance instance, VkDebugReportCallbackEXT callback, const VkAllocationCallbacks* pAllocator);
int vkr_setupDebugCallback(VulkanDatas* vulkanDatas);
void vkr_destroyVulkanDatas(VulkanDatas *vulkanDatas);

/* renderer_device.c */
SwapChainSupportDetails vkr_initSwapChainSupportDetails(VkPhysicalDevice device, VulkanDatas* vulkanDatas);
void vkr_destroySwapChainSupportDetails(SwapChainSupportDetails* swapChainSupportDetails);
VkResult vkr_waitDeviceIdle(VulkanDatas *vulkanDatas);
void vkr_settleLostDevice(VulkanDatas *vulkanDatas);
uint64_t vkr_frameWaitTimeout(const VulkanDatas *vulkanDatas);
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
/* Frame-path error policy (docs/design/frame-error-policy.md) */
#ifdef ABYSSAL_TEST_HOOKS
int vkr_takeFault(VulkanDatas *vulkanDatas, renderer_test_fault point);
#else
/** Production build: no fault injection, the check folds away. / Build de production : jamais de faute. */
static inline int vkr_takeFault(VulkanDatas *vulkanDatas, renderer_test_fault point)
{
	(void)vulkanDatas;
	(void)point;
	return 0;
}
#endif
AbyssalReturnInfo vkr_markLost(VulkanDatas *vulkanDatas, const char *why);
AbyssalReturnInfo vkr_noteFailure(VulkanDatas *vulkanDatas, AbyssalReturnCode code);

#endif /* ABYSSAL_VULKAN_RENDERER_INTERNAL_H */
