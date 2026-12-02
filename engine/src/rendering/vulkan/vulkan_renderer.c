/**
 * @file    vulkan_renderer.c
 * @brief   Vulkan renderer lifecycle (renderer.h entry points): setup, init,
 *          create/resize/destroy resources, shutdown.
 *
 * @details The Vulkan backend is split by concern under renderer/
 *          (Mission 0005): renderer_instance.c, renderer_device.c,
 *          renderer_swapchain.c, renderer_pipelines.c, renderer_frame.c,
 *          renderer_commands.c; shared declarations in
 *          renderer/renderer_internal.h. Cross-file helpers carry the vkr_
 *          prefix.
 *
 * @par Français
 *          Cycle de vie du renderer Vulkan (points d'entrée de renderer.h).
 *          Le backend est découpé par thème sous renderer/ ; déclarations
 *          partagées dans renderer/renderer_internal.h (préfixe vkr_).
 *
 * @note    Abyssal Engine
 */
#include "rendering/vulkan/renderer/renderer_internal.h"

/* VkSurfaceKHR travels as uint64_t through abyssal_engine_host (engine.h has no vulkan.h). */
_Static_assert(sizeof(VkSurfaceKHR) <= sizeof(uint64_t), "VkSurfaceKHR must fit in uint64_t");

size_t renderer_state_size(void)
{
	return sizeof(struct renderer);
}

size_t renderer_pipeline_size(void)
{
	return sizeof(renderer_pipeline);
}

void renderer_setup(renderer* r, const renderer_desc* desc)
{
	memset(r, 0, sizeof(*r));
	r->desc = *desc;
	r->vk.queueFamilyIndices.graphicsFamily = (uint32_t)-1;
	r->vk.queueFamilyIndices.presentationFamily = (uint32_t)-1;
	r->vk.gpuSelection = desc->gpu_selection;
	r->vk.renderPassFormat = VK_FORMAT_UNDEFINED;
	r->vk.engineMemory = desc->memory;
	r->vk.tuning = desc->tuning;
	vulkan_rendering_init(&(r->vk.passCache), desc->memory);
}

int renderer_is_initialized(const renderer* r)
{
	return r->instanceReady;
}

int renderer_has_surface(const renderer* r)
{
	return r->swapchainReady;
}

AbyssalReturnInfo renderer_init(renderer* r)
{
	if(r->instanceReady)
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	printf("Initialize AbyssalGraphicEngine\n");
	const uint32_t apiVersion = vkr_negotiateInstanceVersion();
	if(0 == apiVersion)
		return CREATE_RETURN_INFO(GRAPHICS_VULKAN_VERSION_EXCEPTION);
	// Host allocation failures roll back the partial lists (no leak, nothing created yet)
	// Échec d'allocation hôte : listes partielles libérées, rien n'est encore créé
	if(0 != vkr_initVulkanDatas(&(r->vk), r->desc.host, r->desc.debug, apiVersion))
	{
		fprintf(stderr, "Vulkan initialisation failed: out of host memory.\n");
		vkr_destroyVulkanDatas(&(r->vk));
		return CREATE_RETURN_INFO(GRAPHICS_INIT_EXCEPTION);
	}
	if(0 != vkr_createInstance(&(r->vk)))
	{
		vkr_destroyVulkanDatas(&(r->vk));
		return CREATE_RETURN_INFO(GRAPHICS_INIT_EXCEPTION);
	}
	if(0 != vkr_setupDebugCallback(&(r->vk)))
	{
		free(r->vk.debugReportCallback);
		r->vk.debugReportCallback = NULL;
		vkDestroyInstance(r->vk.instance, NULL);
		r->vk.instance = VK_NULL_HANDLE;
		vkr_destroyVulkanDatas(&(r->vk));
		return CREATE_RETURN_INFO(GRAPHICS_INIT_EXCEPTION);
	}
	r->instanceReady = 1;
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief	Tear down partial create_resources work after a device/swapchain step failed.
 *
 * @par Français
 *			Démontage après un échec de vkr_createDeviceLevelObjects / vkr_createSwapchainLevelObjects :
 *			même ordre et mêmes branches que l'ancien label failure (deviceReady lu à l'appel).
 */
static AbyssalReturnInfo renderer_fail_resources(renderer* r, int code)
{
	VulkanDatas* vulkanDatas = &(r->vk);

	fprintf(stderr, "Vulkan initialisation failed (step code %d).\n", code);
	AbyssalReturnCode failure_code = vkr_stepFailureStatus(code);
	if(r->deviceReady)
	{
		/* Keep the device; drop only surface/swapchain leftovers. */
		if(VK_NULL_HANDLE != vulkanDatas->logicalDevice)
			vkr_waitDeviceIdle(vulkanDatas);
		vkr_destroySwapchainLevelObjects(vulkanDatas, 1);
		vkr_destroySurfaceObject(vulkanDatas);
		r->swapchainReady = 0;
	}
	else
	{
		vkr_destroyDeviceLevelObjects(vulkanDatas);
		vkr_destroySurfaceObject(vulkanDatas);
		r->deviceReady = 0;
		r->swapchainReady = 0;
	}
	return CREATE_RETURN_INFO(failure_code);
}

AbyssalReturnInfo renderer_create_resources(renderer* r, uint32_t width_px, uint32_t height_px)
{
	VulkanDatas* vulkanDatas = &(r->vk);
	const abyssal_engine_host* host = r->desc.host;
	int code = 0;

	if(!r->instanceReady)
		return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
	// LOST is sticky until shutdown: no new surface on it (its device may be abandoned)
	// PERDU jusqu'à l'arrêt : pas de nouvelle surface (le device peut être abandonné)
	if(r->vk.deviceLost)
		return CREATE_RETURN_INFO(GRAPHICS_DEVICE_LOST_EXCEPTION);
	if(r->swapchainReady)
		renderer_destroy_resources(r);
	if(NULL == host || NULL == host->vk_create_surface)
		return CREATE_RETURN_INFO(INVALID_PARAMETER_EXCEPTION);

	vulkanDatas->drawableExtent.width = width_px;
	vulkanDatas->drawableExtent.height = height_px;

	uint64_t surface = 0;
	abyssal_engine_status status = host->vk_create_surface(host->user, (void*)vulkanDatas->instance, &surface);
	if(RETURN_SUCCESS != status)
	{
		fprintf(stderr, "failed to create window surface! (%s)\n", abyssalReturnCodeToString(status));
		return CREATE_RETURN_INFO(GRAPHICS_SURFACE_EXCEPTION);
	}
	vulkanDatas->surface = (VkSurfaceKHR)surface;

	if(!r->deviceReady)
	{
		if(0 != (code = vkr_createDeviceLevelObjects(vulkanDatas)))
			return renderer_fail_resources(r, code);
		r->deviceReady = 1;
	}
	else
	{
		if(0 != vkr_verifyPresentSupport(vulkanDatas))
		{
			vkr_destroySurfaceObject(vulkanDatas);
			return CREATE_RETURN_INFO(GRAPHICS_SURFACE_EXCEPTION);
		}
	}

	code = vkr_createSwapchainLevelObjects(vulkanDatas);
	if(SWAPCHAIN_DEFERRED == code)
	{
		r->swapchainReady = 0; // surface kept, swapchain built by the next non-zero resize
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	}
	if(0 != code)
		return renderer_fail_resources(r, code);

	r->swapchainReady = 1;
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo renderer_resize(renderer* r, uint32_t width_px, uint32_t height_px)
{
	r->vk.drawableExtent.width = width_px;
	r->vk.drawableExtent.height = height_px;

	/* Minimized: keep resources, render path skips until non-zero size. */
	if(0 == width_px || 0 == height_px)
		return CREATE_RETURN_INFO(RETURN_SUCCESS);

	// No surface/device yet: the size is used at the next create_resources.
	// A surface whose swapchain failed earlier is rebuilt here (recovery).
	if(!r->deviceReady || VK_NULL_HANDLE == r->vk.surface)
		return CREATE_RETURN_INFO(RETURN_SUCCESS);

	// LOST: no wait at all; otherwise a bounded idle, checked (nothing is destroyed on a busy device)
	// Perdu : aucune attente ; sinon attente bornée vérifiée
	if(r->vk.deviceLost)
		return CREATE_RETURN_INFO(GRAPHICS_DEVICE_LOST_EXCEPTION);
	if(VK_SUCCESS != vkr_waitDeviceIdle(&(r->vk)))
		return CREATE_RETURN_INFO(r->vk.deviceLost ? GRAPHICS_DEVICE_LOST_EXCEPTION : GRAPHICS_RENDER_EXCEPTION);
	r->vk.swapchainRetry = 0;
	int code = vkr_createSwapchainLevelObjects(&(r->vk));
	if(SWAPCHAIN_DEFERRED == code)
	{
		r->swapchainReady = 0;
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	}
	if(0 != code)
	{
		vkr_destroySwapchainLevelObjects(&(r->vk), 1);
		r->swapchainReady = 0;
		return CREATE_RETURN_INFO(vkr_stepFailureStatus(code));
	}
	r->swapchainReady = 1;
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_destroy_resources(renderer* r)
{
	if(!r->swapchainReady && VK_NULL_HANDLE == r->vk.surface && NULL == r->vk.swapChainImages)
		return;

	// LOST: one bounded idle decides between a normal teardown and an abandoned device (no Vulkan call)
	// PERDU : une attente bornée choisit entre démontage normal et device abandonné
	vkr_settleLostDevice(&(r->vk));
	if(r->deviceReady && VK_NULL_HANDLE != r->vk.logicalDevice)
		vkr_waitDeviceIdle(&(r->vk));

	vkr_destroySwapchainLevelObjects(&(r->vk), 1);
	vkr_destroySurfaceObject(&(r->vk));
	r->swapchainReady = 0;
	r->vk.swapchainRetry = 0; // no surface: nothing to retry / plus de surface
	/* deviceReady stays: device kept across SURFACE_DESTROYED. */
}

void renderer_wait_idle(renderer* r)
{
	if(!r->deviceReady || VK_NULL_HANDLE == r->vk.logicalDevice)
		return;
	// Teardown of a LOST renderer: the bounded idle of the decision is the wait (no second one)
	// Démontage d'un renderer perdu : l'attente bornée de la décision suffit
	if(r->vk.deviceLost)
		vkr_settleLostDevice(&(r->vk));
	else
		vkr_waitDeviceIdle(&(r->vk));
}

uint64_t renderer_idle_count(const renderer* r)
{
	return r->vk.deviceIdleWaits;
}

void renderer_shutdown(renderer* r)
{
	VulkanDatas* vulkanDatas = &(r->vk);
	vkr_settleLostDevice(vulkanDatas); // LOST: normal teardown or abandoned device / démontage normal ou abandon
	renderer_destroy_resources(r);
	if(r->deviceReady)
	{
		vkr_destroyDeviceLevelObjects(vulkanDatas);
		r->deviceReady = 0;
	}
	if(!r->instanceReady)
		return;
	printf("Clean AbyssalGraphicEngine\n");
	// Abandoned device: the instance (debug callback, surface, device) is left to the driver too
	// Device abandonné : l'instance est aussi laissée au driver
	const int destroy = !vulkanDatas->deviceAbandoned;
	if(NULL != vulkanDatas->debugReportCallback)
	{
		if(destroy)
			vkr_DestroyDebugReportCallbackEXT(vulkanDatas->instance, *(vulkanDatas->debugReportCallback), NULL);
		free(vulkanDatas->debugReportCallback);
		vulkanDatas->debugReportCallback = NULL;
	}
	if(destroy)
		vkDestroyInstance(vulkanDatas->instance, NULL);
	vulkanDatas->instance = VK_NULL_HANDLE;
	vkr_destroyVulkanDatas(vulkanDatas);
	r->instanceReady = 0;
}
