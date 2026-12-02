/**
 * @file    renderer_swapchain.c
 * @brief   Swapchain: format/present mode/extent choice, swapchain and image views, swapchain render pass and framebuffers, per-image sync, swapchain memory estimate, swapchain-level create/destroy, surface destruction.
 *
 * @details Part of the Vulkan renderer split out of vulkan_renderer.c
 *          (Mission 0005); shared declarations in renderer_internal.h.
 *
 * @par Français
 *          Swapchain : choix format/mode/étendue, vues, render pass et framebuffers, synchronisation par image, création/destruction niveau swapchain.
 *
 * @note    Abyssal Engine
 */
#include "rendering/vulkan/renderer/renderer_internal.h"

/* ------------------------------------------------------------------ */
/* Swapchain (EN / FR)                                                */
/* ------------------------------------------------------------------ */

/**
 * @brief	Prefer B8G8R8A8_UNORM + SRGB nonlinear; else first format.
 *
 * @par Français
 *		Préfère B8G8R8A8_UNORM + SRGB non linéaire ; sinon le premier format.
 *
 * @param[in]	availableFormats	Surface formats array.
 * @param[in]	availableFormatsCount	Element count.
 *
 * @return	Chosen VkSurfaceFormatKHR.
 */
static VkSurfaceFormatKHR chooseSwapSurfaceFormat(VkSurfaceFormatKHR* availableFormats, uint32_t availableFormatsCount)
{
	VkSurfaceFormatKHR result = {};
	if(availableFormatsCount == 1 && availableFormats[0].format == VK_FORMAT_UNDEFINED)
	{
		result.format = VK_FORMAT_B8G8R8A8_UNORM;
		result.colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
		return result;
	}

	uint32_t i = 0;
	for(i = 0; i < availableFormatsCount; i++)
	{
		if(VK_FORMAT_B8G8R8A8_UNORM == availableFormats[i].format && VK_COLOR_SPACE_SRGB_NONLINEAR_KHR == availableFormats[i].colorSpace)
		{
			return availableFormats[i];
		}
	}

	return availableFormats[0];
}

/**
 * @brief	Prefer MAILBOX, else IMMEDIATE if seen, else FIFO.
 *
 * @par Français
 *		Préfère MAILBOX, sinon IMMEDIATE si vu, sinon FIFO.
 *
 * @param[in]	availablePresentModes	Present modes array.
 * @param[in]	availablePresentModessCount	Element count (note spelling).
 *
 * @return	Chosen VkPresentModeKHR.
 */
static VkPresentModeKHR chooseSwapPresentMode(VkPresentModeKHR* availablePresentModes, uint32_t availablePresentModessCount)
{
	VkPresentModeKHR bestMode = VK_PRESENT_MODE_FIFO_KHR;

	uint32_t i = 0;
	for(i = 0; i < availablePresentModessCount; i++)
	{
		if(availablePresentModes[i] == VK_PRESENT_MODE_MAILBOX_KHR)
		{
			return availablePresentModes[i];
		}
		else if(availablePresentModes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR)
		{
			bestMode = availablePresentModes[i];
		}
	}

	return bestMode;
}

/**
 * @brief	Pick swapchain extent from surface caps or the drawable size clamped.
 *
 * @par Français
 *		Choisit l'étendue swapchain depuis les caps ou la taille du drawable bornée.
 *
 * @param[in]	capabilities	Surface capabilities.
 * @param[in]	widthPx	Drawable width (last surface event).
 * @param[in]	heightPx	Drawable height (last surface event).
 *
 * @return	VkExtent2D to use for the swapchain.
 */
static VkExtent2D chooseSwapExtent(const VkSurfaceCapabilitiesKHR* capabilities, uint32_t widthPx, uint32_t heightPx)
{
	if(capabilities->currentExtent.width != ((uint32_t)~0))
	{
		return capabilities->currentExtent;
	}
	else
	{
		VkExtent2D actualExtent = { widthPx, heightPx };

		actualExtent.width = (capabilities->minImageExtent.width > actualExtent.width) ? 
			capabilities->minImageExtent.width : 
			(capabilities->maxImageExtent.width < actualExtent.width) ? 
				capabilities->maxImageExtent.width : 
				actualExtent.width;

		actualExtent.height = (capabilities->minImageExtent.height > actualExtent.height) ? 
			capabilities->minImageExtent.height : 
			(capabilities->maxImageExtent.height < actualExtent.height) ? 
				capabilities->maxImageExtent.height : 
				actualExtent.height;

		return actualExtent;
	}
}

/**
 * @brief	Retrieve swapchain images into a malloc'd array.
 *
 * @par Français
 *		Récupère les images de la swapchain dans un tableau malloc.
 *
 * @param[in]	device	Logical device.
 * @param[in]	swapchain	Swapchain handle.
 * @param[out]	swapchainImageCount	Receives image count.
 * @param[out]	swapchainImage	Receives owned image array.
 *
 * @return	VkResult from vkGetSwapchainImagesKHR.
 */
static VkResult vkuEnumerateSwapchainImagesKHR(const VkDevice device, VkSwapchainKHR swapchain, uint32_t* swapchainImageCount, VkImage** swapchainImage)
{
	VkResult result; //<- Will contains results of Vulkan functions
	result = vkGetSwapchainImagesKHR(device, swapchain, swapchainImageCount, NULL);
	if(result != VK_SUCCESS)
		return result;

	*swapchainImage = NULL;
	if(0u == *swapchainImageCount)
		return VK_ERROR_INITIALIZATION_FAILED;
	*swapchainImage = (VkImage*) calloc(*swapchainImageCount, sizeof(VkImage));
	if(NULL == *swapchainImage)
	{
		*swapchainImageCount = 0;
		return VK_ERROR_OUT_OF_HOST_MEMORY;
	}
	result = vkGetSwapchainImagesKHR(device, swapchain, swapchainImageCount, *swapchainImage);
	if(result != VK_SUCCESS)
	{
		free(*swapchainImage);
		*swapchainImage = NULL;
		*swapchainImageCount = 0;
	}
	return result;
}

/**
 * @brief	Fill a VkSwapchainCreateInfoKHR with common color-attachment defaults.
 *
 * @par Français
 *		Remplit un VkSwapchainCreateInfoKHR avec défauts color-attachment.
 *
 * @param[in]	surface	Target surface.
 * @param[in]	surfaceFormat	Image format/color space.
 * @param[in]	presentMode	Present mode.
 * @param[in]	extent	Image extent.
 * @param[in]	imageCount	minImageCount.
 * @param[in]	currentTransform	preTransform flag.
 *
 * @return	Swapchain create-info (sharing mode left unset).
 */
static VkSwapchainCreateInfoKHR initVkSwapchainCreateInfoKHR(VkSurfaceKHR surface, VkSurfaceFormatKHR surfaceFormat, VkPresentModeKHR presentMode, VkExtent2D extent, uint32_t imageCount, VkSurfaceTransformFlagBitsKHR currentTransform)
{
	VkSwapchainCreateInfoKHR swapchainCreateInfo = {};
	swapchainCreateInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
	swapchainCreateInfo.surface = surface;

	swapchainCreateInfo.minImageCount = imageCount;
	swapchainCreateInfo.imageFormat = surfaceFormat.format;
	swapchainCreateInfo.imageColorSpace = surfaceFormat.colorSpace;
	swapchainCreateInfo.imageExtent = extent;
	swapchainCreateInfo.imageArrayLayers = 1;
	swapchainCreateInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;

	swapchainCreateInfo.preTransform = currentTransform;
	swapchainCreateInfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
	swapchainCreateInfo.presentMode = presentMode;
	swapchainCreateInfo.clipped = VK_TRUE;

	swapchainCreateInfo.oldSwapchain = VK_NULL_HANDLE;
	return swapchainCreateInfo;
}

/**
 * @brief	Query support details and build full swapchain create-info.
 *
 * @par Français
 *		Interroge le support et construit le create-info swapchain complet.
 *
 * @warning pQueueFamilyIndices may dangle after concurrent path returns (stack array).
 *
 * @param[in,out]	vulkanDatas	Sets swapChainImageFormat and swapChainExtent.
 *
 * @return	Filled VkSwapchainCreateInfoKHR.
 */
static VkSwapchainCreateInfoKHR createVkSwapchainCreateInfoKHR(VulkanDatas *vulkanDatas)// VkSurfaceKHR surface, VkSurfaceFormatKHR surfaceFormat, VkPresentModeKHR presentMode, VkExtent2D extent, uint32_t imageCount, VkSurfaceTransformFlagBitsKHR currentTransform)
{
	SwapChainSupportDetails swapChainSupportDetails = vkr_initSwapChainSupportDetails(vulkanDatas->physicalDevices[vulkanDatas->pickedPhysicalDevice], vulkanDatas);
	if(0u == swapChainSupportDetails.surfaceFormatsCount || 0u == swapChainSupportDetails.presentModesCount)
	{
		// Query failed (host memory or surface): sType stays 0, the caller fails the step
		// Requête en échec : sType reste 0, l'appelant fait échouer l'étape
		VkSwapchainCreateInfoKHR failed;
		memset(&failed, 0, sizeof(failed));
		vkr_destroySwapChainSupportDetails(&swapChainSupportDetails);
		return failed;
	}

	VkSurfaceFormatKHR surfaceFormat = chooseSwapSurfaceFormat(swapChainSupportDetails.surfaceFormats, swapChainSupportDetails.surfaceFormatsCount);
	VkPresentModeKHR presentMode = chooseSwapPresentMode(swapChainSupportDetails.presentModes, swapChainSupportDetails.presentModesCount);
	VkExtent2D extent = chooseSwapExtent(&(swapChainSupportDetails.capabilities), vulkanDatas->drawableExtent.width, vulkanDatas->drawableExtent.height);

	uint32_t imageCount = swapChainSupportDetails.capabilities.minImageCount + 1;
	if(swapChainSupportDetails.capabilities.maxImageCount > 0 && imageCount > swapChainSupportDetails.capabilities.maxImageCount)
	{
		imageCount = swapChainSupportDetails.capabilities.maxImageCount;
	}


	VkSwapchainCreateInfoKHR swapchainCreateInfo = initVkSwapchainCreateInfoKHR(vulkanDatas->surface, surfaceFormat, presentMode, extent, imageCount, swapChainSupportDetails.capabilities.currentTransform);

	QueueFamilyIndices indices = vulkanDatas->queueFamilyIndices;
	vulkanDatas->concurrentQueueFamilyIndices[0] = indices.graphicsFamily;
	vulkanDatas->concurrentQueueFamilyIndices[1] = indices.presentationFamily;

	if(indices.graphicsFamily != indices.presentationFamily)
	{
		swapchainCreateInfo.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
		swapchainCreateInfo.queueFamilyIndexCount = 2;
		swapchainCreateInfo.pQueueFamilyIndices = vulkanDatas->concurrentQueueFamilyIndices;
	}
	else
	{
		swapchainCreateInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
		swapchainCreateInfo.queueFamilyIndexCount = 0;
		swapchainCreateInfo.pQueueFamilyIndices = NULL;
	}

	swapchainCreateInfo.oldSwapchain = vulkanDatas->swapChain;

	vkr_destroySwapChainSupportDetails(&swapChainSupportDetails);
	vulkanDatas->swapChainImageFormat = surfaceFormat.format;
	vulkanDatas->swapChainExtent = extent;
	return swapchainCreateInfo;
}

/**
 * @brief	Store createVkSwapchainCreateInfoKHR into vulkanDatas.
 *
 * @par Français
 *		Stocke createVkSwapchainCreateInfoKHR dans vulkanDatas.
 *
 * @param[in,out]	vulkanDatas	Receives swapchainCreateInfo.
 */
static int initSwapchainCreateInfo(VulkanDatas *vulkanDatas)
{
	vulkanDatas->swapchainCreateInfo =  createVkSwapchainCreateInfoKHR(vulkanDatas);
	// sType 0: the surface support query failed (host memory or surface) / requête de support en échec
	return (VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR == vulkanDatas->swapchainCreateInfo.sType) ? 0 : 12;
}

/**
 * @brief	Create the swapchain and enumerate its images.
 *
 * @details The new handle goes to *created only on full success:
 *          vulkanDatas->swapChain (the old swapchain, oldSwapchain of the
 *          create info) is never overwritten here, and a handle left by a
 *          failed vkCreateSwapchainKHR is never used. If the image enumeration
 *          fails the new swapchain is destroyed here (never used, no image
 *          acquired).
 *
 * @par Français
 *		Crée la swapchain et énumère ses images ; *created n'est écrit qu'en
 *		cas de succès complet, la swapchain courante n'est jamais écrasée.
 *
 * @param[in,out]	vulkanDatas	Uses swapchainCreateInfo; receives the images.
 * @param[out]		created		New swapchain (VK_NULL_HANDLE on failure).
 *
 * @return	0 on success; 12 create failure; 13 image enumerate failure.
 */
static int createSwapChain(VulkanDatas *vulkanDatas, VkSwapchainKHR *created)
{
	VkSwapchainKHR swapchain = VK_NULL_HANDLE;
	*created = VK_NULL_HANDLE;
	const VkResult result = vkr_takeFault(vulkanDatas, RENDERER_FAULT_SWAPCHAIN_CREATE)
	                        ? VK_ERROR_OUT_OF_DEVICE_MEMORY
	                        : vkCreateSwapchainKHR(vulkanDatas->logicalDevice, &(vulkanDatas->swapchainCreateInfo), NULL, &swapchain);
	if(result != VK_SUCCESS)
	{
		fprintf(stderr, "failed to create swap chain (%d): extent %u x %u, %u images, format %d, present mode %d\n",
		        (int)result, vulkanDatas->swapchainCreateInfo.imageExtent.width,
		        vulkanDatas->swapchainCreateInfo.imageExtent.height, vulkanDatas->swapchainCreateInfo.minImageCount,
		        (int)vulkanDatas->swapchainCreateInfo.imageFormat, (int)vulkanDatas->swapchainCreateInfo.presentMode);
		return 12;
	}
	const VkResult enumerated = vkr_takeFault(vulkanDatas, RENDERER_FAULT_SWAPCHAIN_IMAGES)
	                            ? VK_ERROR_OUT_OF_HOST_MEMORY
	                            : vkuEnumerateSwapchainImagesKHR(vulkanDatas->logicalDevice, swapchain,
	                                                             &(vulkanDatas->swapChainImagesCount),
	                                                             &(vulkanDatas->swapChainImages));
	if(VK_SUCCESS != enumerated)
	{
		fprintf(stderr, "failed to enumerate swapchain images (%d)!\n", (int)enumerated);
		free(vulkanDatas->swapChainImages);
		vulkanDatas->swapChainImages = NULL;
		vulkanDatas->swapChainImagesCount = 0;
		// Never used, no image acquired: destroyed at once / jamais utilisée : détruite tout de suite
		vkDestroySwapchainKHR(vulkanDatas->logicalDevice, swapchain, NULL);
		return 13;
	}
	*created = swapchain;
	return 0;
}

/* ------------------------------------------------------------------ */
/* Image views (EN / FR)                                              */
/* ------------------------------------------------------------------ */

/**
 * @brief	Create a 2D color image view per swapchain image.
 *
 * @par Français
 *		Crée une vue d'image 2D couleur par image de swapchain.
 *
 * @param[in,out]	vulkanDatas	Receives swapChainImageViews array.
 *
 * @return	0 on success; 14 if any vkCreateImageView fails.
 */
static int createImageViews(VulkanDatas *vulkanDatas)
{
	// Zeroed array and count set first: a partial failure is released by vkr_destroySwapchainLevelObjects
	// Tableau à zéro et compte fixé d'abord : un échec partiel est libéré par la destruction
	vulkanDatas->swapChainImageViews = (VkImageView*)calloc(vulkanDatas->swapChainImagesCount, sizeof(VkImageView));
	if(NULL == vulkanDatas->swapChainImageViews)
	{
		fprintf(stderr, "out of host memory for the swapchain image views!\n");
		return RENDERER_HOST_ALLOCATION_FAILURE;
	}
	vulkanDatas->swapChainImageViewsCount = vulkanDatas->swapChainImagesCount;

	uint32_t i = 0;
	for(i = 0; i < vulkanDatas->swapChainImagesCount; i++)
	{
		VkImageViewCreateInfo createInfo = { };
		createInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
		createInfo.image = (vulkanDatas->swapChainImages)[i];
		createInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
		createInfo.format = vulkanDatas->swapChainImageFormat;
		createInfo.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
		createInfo.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
		createInfo.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
		createInfo.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
		createInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		createInfo.subresourceRange.baseMipLevel = 0;
		createInfo.subresourceRange.levelCount = 1;
		createInfo.subresourceRange.baseArrayLayer = 0;
		createInfo.subresourceRange.layerCount = 1;

		if(vkCreateImageView(vulkanDatas->logicalDevice, &createInfo, NULL, &((vulkanDatas->swapChainImageViews)[i])) != VK_SUCCESS)
		{
			fprintf(stderr, "failed to create image views!\n");
			vulkanDatas->swapChainImageViews[i] = VK_NULL_HANDLE;
			return 14;
		}
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* Render pass (EN / FR)                                              */
/* ------------------------------------------------------------------ */

/**
 * @brief	Create a single-subpass color render pass for the swapchain format.
 *
 * @par Français
 *		Crée une render pass mono-sous-passe couleur au format swapchain.
 *
 * @param[in,out]	vulkanDatas	Receives renderPass handle.
 *
 * @return	0 on success; 15 on vkCreateRenderPass failure.
 */
int vkr_createRenderPass(VulkanDatas *vulkanDatas)
{
	// The classic render pass lives in rendering/vulkan/vulkan_rendering.c (DESIGN-0003 3.7)
	// La render pass classique vit dans vulkan_rendering.c
	return vulkan_rendering_create_swapchain_pass(vulkanDatas->logicalDevice, vulkanDatas->swapChainImageFormat, &(vulkanDatas->renderPass));
}

/* ------------------------------------------------------------------ */
/* Framebuffers (EN / FR)                                             */
/* ------------------------------------------------------------------ */

/**
 * @brief	Create one framebuffer per swapchain image view.
 *
 * @par Français
 *		Crée un framebuffer par vue d'image swapchain.
 *
 * @param[in,out]	vulkanDatas	Receives swapChainFramebuffers.
 *
 * @return	0 on success; 19 if any vkCreateFramebuffer fails.
 */
static int createFramebuffers(VulkanDatas *vulkanDatas)
{
	vulkanDatas->swapChainFramebuffers = (VkFramebuffer*)calloc(vulkanDatas->swapChainImageViewsCount, sizeof(VkFramebuffer));
	if(NULL == vulkanDatas->swapChainFramebuffers)
	{
		fprintf(stderr, "failed to allocate the framebuffer array!\n");
		return VULKAN_RENDERING_FRAMEBUFFER_FAILURE;
	}
	vulkanDatas->swapChainFramebuffersCount = vulkanDatas->swapChainImageViewsCount;
	return vulkan_rendering_create_swapchain_framebuffers(vulkanDatas->logicalDevice, vulkanDatas->renderPass, vulkanDatas->swapChainImageViews,
	                                                      vulkanDatas->swapChainImageViewsCount, vulkanDatas->swapChainExtent,
	                                                      vulkanDatas->swapChainFramebuffers);
}

/**
 * @brief	Create one render-finished semaphore per swapchain image (+ the per-image submit serials, all 0 = never used).
 */
static int createSwapchainSyncObjects(VulkanDatas *vulkanDatas)
{
	uint32_t i = 0;
	VkSemaphoreCreateInfo semaphoreInfo = { };
	semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

	vulkanDatas->renderFinishedSemaphores = (VkSemaphore*)calloc(vulkanDatas->swapChainImagesCount, sizeof(VkSemaphore));
	vulkanDatas->imageSubmitSerials = (uint64_t*)calloc(vulkanDatas->swapChainImagesCount, sizeof(uint64_t));
	if(NULL == vulkanDatas->renderFinishedSemaphores || NULL == vulkanDatas->imageSubmitSerials)
	{
		fprintf(stderr, "failed to allocate swapchain sync arrays!\n");
		free(vulkanDatas->renderFinishedSemaphores);
		free(vulkanDatas->imageSubmitSerials);
		vulkanDatas->renderFinishedSemaphores = NULL;
		vulkanDatas->imageSubmitSerials = NULL;
		return 23;
	}
	vulkanDatas->renderFinishedSemaphoresCount = vulkanDatas->swapChainImagesCount;

	for(i = 0; i < vulkanDatas->swapChainImagesCount; i++)
	{
		if(vkCreateSemaphore(vulkanDatas->logicalDevice, &semaphoreInfo, NULL, &vulkanDatas->renderFinishedSemaphores[i]) != VK_SUCCESS)
		{
			fprintf(stderr, "failed to create render finished semaphore!\n");
			return 23;
		}
	}
	return 0;
}

/**
 * @brief	Destroy swapchain-level objects only (surface optional, device kept).
 * @param destroy_swapchain_handle 0 when the handle is consumed as oldSwapchain of a new create.
 */
/** Bytes of one texel of a swapchain format (estimate of the presentation images; 4 for the 8-bit formats). */
static uint64_t swapchainTexelBytes(VkFormat format)
{
	switch(format)
	{
	case VK_FORMAT_R16G16B16A16_SFLOAT:
	case VK_FORMAT_R16G16B16A16_UNORM:
		return 8u;
	case VK_FORMAT_R32G32B32A32_SFLOAT:
		return 16u;
	case VK_FORMAT_R5G6B5_UNORM_PACK16:
	case VK_FORMAT_B5G6R5_UNORM_PACK16:
	case VK_FORMAT_A1R5G5B5_UNORM_PACK16:
		return 2u;
	default:
		return 4u;
	}
}

/**
 * @brief	Count the swapchain images in the GPU category as forced
 *		infrastructure (DESIGN-0003 A.1 SWAPCHAIN): their memory belongs to
 *		the presentation engine, so the size is ESTIMATED. Never refused,
 *		an overrun is reported by the engine. Arithmetic only (safe when the
 *		swapchain is recreated on the frame path).
 * @par Français
 *		Compte les images swapchain (estimées) en infrastructure forcée.
 */
static void accountSwapchainImages(VulkanDatas *vulkanDatas)
{
	const VkExtent2D extent = vulkanDatas->swapChainExtent;
	const uint64_t bytes = (uint64_t)extent.width * (uint64_t)extent.height * swapchainTexelBytes(vulkanDatas->swapChainImageFormat)
	                       * (uint64_t)vulkanDatas->swapChainImagesCount;
	if(NULL == vulkanDatas->engineMemory || 0u != vulkanDatas->swapChainEstimateBytes || 0u == bytes)
		return;
	if(engine_memory_account_infra(vulkanDatas->engineMemory, MEMORY_CATEGORY_GPU, bytes, ENGINE_INFRA_SWAPCHAIN))
		vulkanDatas->swapChainEstimateBytes = bytes;
}

/** @brief	Undo accountSwapchainImages (images destroyed or about to be replaced). */
static void unaccountSwapchainImages(VulkanDatas *vulkanDatas)
{
	if(NULL == vulkanDatas->engineMemory || 0u == vulkanDatas->swapChainEstimateBytes)
		return;
	engine_memory_unaccount_infra(vulkanDatas->engineMemory, MEMORY_CATEGORY_GPU, vulkanDatas->swapChainEstimateBytes);
	vulkanDatas->swapChainEstimateBytes = 0;
}

void vkr_destroySwapchainLevelObjects(VulkanDatas *vulkanDatas, int destroy_swapchain_handle)
{
	size_t i = 0;
	if(VK_NULL_HANDLE == vulkanDatas->logicalDevice)
		return;
	// Abandoned device (LOST at teardown): host arrays and accounting only, no Vulkan call
	// Device abandonné : tableaux hôte et comptabilité seulement, aucun appel Vulkan
	const VkDevice device = vulkan_destroy_device(vulkanDatas);

	for(i = 0; i < vulkanDatas->swapChainFramebuffersCount; i++)
	{
		if(VK_NULL_HANDLE != vulkanDatas->swapChainFramebuffers[i] && VK_NULL_HANDLE != device)
			vkDestroyFramebuffer(device, vulkanDatas->swapChainFramebuffers[i], NULL);
	}
	free(vulkanDatas->swapChainFramebuffers);
	vulkanDatas->swapChainFramebuffers = NULL;
	vulkanDatas->swapChainFramebuffersCount = 0;

	for(i = 0; i < vulkanDatas->renderFinishedSemaphoresCount; i++)
	{
		if(VK_NULL_HANDLE != vulkanDatas->renderFinishedSemaphores[i] && VK_NULL_HANDLE != device)
			vkDestroySemaphore(device, vulkanDatas->renderFinishedSemaphores[i], NULL);
	}
	free(vulkanDatas->renderFinishedSemaphores);
	vulkanDatas->renderFinishedSemaphores = NULL;
	vulkanDatas->renderFinishedSemaphoresCount = 0;
	free(vulkanDatas->imageSubmitSerials);
	vulkanDatas->imageSubmitSerials = NULL;

	for(i = 0; i < vulkanDatas->swapChainImageViewsCount; i++)
	{
		if(VK_NULL_HANDLE == vulkanDatas->swapChainImageViews[i])
			continue; // partial creation / création partielle
		// Cached framebuffers of application passes on this image first / framebuffers en cache d'abord
		vulkan_rendering_forget_view(&(vulkanDatas->passCache), device, vulkanDatas->swapChainImageViews[i]);
		if(VK_NULL_HANDLE != device)
			vkDestroyImageView(device, vulkanDatas->swapChainImageViews[i], NULL);
	}
	free(vulkanDatas->swapChainImageViews);
	vulkanDatas->swapChainImageViews = NULL;
	vulkanDatas->swapChainImageViewsCount = 0;

	free(vulkanDatas->swapChainImages);
	vulkanDatas->swapChainImages = NULL;
	vulkanDatas->swapChainImagesCount = 0;
	unaccountSwapchainImages(vulkanDatas);

	if(destroy_swapchain_handle && VK_NULL_HANDLE != vulkanDatas->swapChain)
	{
		if(VK_NULL_HANDLE != device)
			vkDestroySwapchainKHR(device, vulkanDatas->swapChain, NULL);
		vulkanDatas->swapChain = VK_NULL_HANDLE;
	}
}

/**
 * @brief	Destroy surface only (instance-level object). Abandoned device: the surface is left to the driver
 *		with the swapchain built on it (never destroyed before its swapchain).
 */
void vkr_destroySurfaceObject(VulkanDatas *vulkanDatas)
{
	if(VK_NULL_HANDLE != vulkanDatas->surface && VK_NULL_HANDLE != vulkanDatas->instance && !vulkanDatas->deviceAbandoned)
		vkDestroySurfaceKHR(vulkanDatas->instance, vulkanDatas->surface, NULL);
	vulkanDatas->surface = VK_NULL_HANDLE;
}

/**
 * @brief	Build swapchain + views + framebuffers + cmd buffers + image sync.
 *
 * @details Precondition: the device is idle (confirmed by the caller with
 *          vkr_waitDeviceIdle): the old swapchain and its dependents may be
 *          destroyed here. The old handle is passed as oldSwapchain; a
 *          vkCreateSwapchainKHR call retires it even when it fails, so after
 *          any create attempt the old swapchain is destroyed (this also
 *          releases an image acquired on it and never presented) and
 *          vulkanDatas->swapChain is VK_NULL_HANDLE until the new one is
 *          fully created. If the surface query fails before any create, the
 *          old swapchain is not retired and stays in vulkanDatas->swapChain,
 *          valid and owned. On any failure the caller destroys the leftovers
 *          with vkr_destroySwapchainLevelObjects(vulkanDatas, 1); no handle in
 *          vulkanDatas is ever undefined.
 * @par Français
 *		Précondition : device inactif confirmé. Toute tentative de création
 *		retire l'ancienne swapchain : elle est détruite (ce qui libère une image
 *		acquise) ; aucun handle indéfini n'est jamais conservé.
 */
int vkr_createSwapchainLevelObjects(VulkanDatas *vulkanDatas)
{
	int code = 0;
	VkSwapchainKHR oldSwapchain = vulkanDatas->swapChain;
	VkSwapchainKHR created = VK_NULL_HANDLE;

	/* Tear down dependents of the old swapchain but keep the handle for oldSwapchain. */
	if(VK_NULL_HANDLE != oldSwapchain)
		vkr_destroySwapchainLevelObjects(vulkanDatas, 0);
	vulkanDatas->swapChain = oldSwapchain;

	if(0 != (code = initSwapchainCreateInfo(vulkanDatas)))
	{
		// No create call: the old swapchain is not retired, kept valid and owned / ancienne swapchain intacte
		fprintf(stderr, "failed to query the swapchain support of the surface!\n");
		return code;
	}
	if(0 == vulkanDatas->swapchainCreateInfo.imageExtent.width || 0 == vulkanDatas->swapchainCreateInfo.imageExtent.height)
	{
		// Minimized (zero extent): a swapchain cannot exist; defer until a non-zero resize
		// Minimisé (étendue nulle) : swapchain impossible, différée jusqu'à un redimensionnement
		if(VK_NULL_HANDLE != oldSwapchain)
			vkDestroySwapchainKHR(vulkanDatas->logicalDevice, oldSwapchain, NULL);
		vulkanDatas->swapChain = VK_NULL_HANDLE;
		return SWAPCHAIN_DEFERRED;
	}
	code = createSwapChain(vulkanDatas, &created);
	// Retired by the create call, success or not: destroyed now (device idle) / retirée par l'appel : détruite
	if(VK_NULL_HANDLE != oldSwapchain)
		vkDestroySwapchainKHR(vulkanDatas->logicalDevice, oldSwapchain, NULL);
	vulkanDatas->swapChain = created;
	if(0 != code)
		return code;
	accountSwapchainImages(vulkanDatas);

	if(0 != (code = createImageViews(vulkanDatas)))
		return code;
	if(0 != (code = vkr_ensureRenderPassAndPipelines(vulkanDatas)))
		return code;
	if(0 != (code = createFramebuffers(vulkanDatas)))
		return code;
	if(0 != (code = createSwapchainSyncObjects(vulkanDatas)))
		return code;
	return 0;
}
