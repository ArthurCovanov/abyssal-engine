/**
 * @file    renderer_device.c
 * @brief   Physical device selection (queue families, extensions, swapchain support, Vulkan 1.1 check), logical device and queues, command pool, frame-slot command buffers and fences, device idle wait, device-level create/destroy.
 *
 * @details Part of the Vulkan renderer split out of vulkan_renderer.c
 *          (Mission 0005); shared declarations in renderer_internal.h.
 *
 * @par Français
 *          Choix du GPU, device logique et files, pool de commandes, fences des créneaux, attente device, création/destruction niveau device.
 *
 * @note    Abyssal Engine
 */
#include "rendering/vulkan/renderer/renderer_internal.h"
#include <stdint.h>

/* The VkSurfaceKHR is created by the host callback (abyssal_engine_host.vk_create_surface). */

/* ------------------------------------------------------------------ */
/* Physical device pick & queue families (EN / FR)                    */
/* ------------------------------------------------------------------ */

/**
 * @brief	Return whether both graphics and presentation family indices are set.
 *
 * @par Français
 *		Indique si les indices des familles graphique et présentation sont fixés.
 *
 * @param[in]	queueFamilyIndices	Indices to test ((uint32_t)-1 = unset).
 *
 * @return	true if both families look valid.
 */
static bool isCompleteQueueFamilyIndices(QueueFamilyIndices queueFamilyIndices)
{
	return queueFamilyIndices.graphicsFamily != (uint32_t)-1 && queueFamilyIndices.presentationFamily != (uint32_t)-1;
}

/**
 * @brief	Enumerate queue family properties into a freshly malloc'd array.
 *
 * @par Français
 *		Énumère les propriétés de familles de files dans un tableau malloc.
 *
 * @param[in]	device	Physical device.
 * @param[out]	queueFamilyPropertiesCount	Receives count.
 * @param[out]	queueFamilyProperties	Receives owned array (caller frees); NULL and count 0
 *		when there is no family or the host allocation failed.
 */
static void vkuGetPhysicalDeviceQueueFamilyProperties(const VkPhysicalDevice device, uint32_t* queueFamilyPropertiesCount, VkQueueFamilyProperties** queueFamilyProperties)
{
	*queueFamilyProperties = NULL;
	vkGetPhysicalDeviceQueueFamilyProperties(device, queueFamilyPropertiesCount, NULL);
	if(0u == *queueFamilyPropertiesCount)
		return;
	*queueFamilyProperties = (VkQueueFamilyProperties*) calloc(*queueFamilyPropertiesCount, sizeof(VkQueueFamilyProperties));
	if(NULL == *queueFamilyProperties)
	{
		// Out of host memory: no family (the caller sees incomplete indices) / aucune famille
		fprintf(stderr, "out of host memory while listing the queue families!\n");
		*queueFamilyPropertiesCount = 0;
		return;
	}
	vkGetPhysicalDeviceQueueFamilyProperties(device, queueFamilyPropertiesCount, *queueFamilyProperties);
}

/**
 * @brief	Find graphics and presentation queue family indices on a device.
 *
 * @par Français
 *		Trouve les indices des familles graphique et présentation sur un device.
 *
 * @param[in]	device	Physical device to query.
 * @param[in]	vulkanDatas	Provides surface for present support.
 *
 * @return	QueueFamilyIndices (-1,-1) if incomplete.
 */
static QueueFamilyIndices findRequiredQueueFamilyIndicesFromDevice(VkPhysicalDevice device, VulkanDatas* vulkanDatas)
{
	/* Unset family sentinel is all-bits-one (UINT32_MAX), matching isCompleteQueueFamilyIndices. / sentinelle non fixée */
	QueueFamilyIndices indices = { UINT32_MAX, UINT32_MAX };
	uint32_t queueFamilyPropertiesCount;
	VkQueueFamilyProperties* queueFamilyProperties;
	vkuGetPhysicalDeviceQueueFamilyProperties(device, &queueFamilyPropertiesCount, &queueFamilyProperties);

	uint32_t i = 0;
	for(i = 0; i < queueFamilyPropertiesCount ; i++)
	{
		if(queueFamilyProperties[i].queueCount > 0 && (queueFamilyProperties[i].queueFlags & VK_QUEUE_GRAPHICS_BIT))
		{
			indices.graphicsFamily = i;
		}

		VkBool32 presentSupport = false;
		vkGetPhysicalDeviceSurfaceSupportKHR(device, i, vulkanDatas->surface, &presentSupport);

		if(queueFamilyProperties[i].queueCount > 0 && presentSupport)
		{
			indices.presentationFamily = i;
		}

		if(isCompleteQueueFamilyIndices(indices))
			break;
	}

	free(queueFamilyProperties);
	return indices;
}

/**
 * @brief	Enumerate device extension properties into a malloc'd array.
 *
 * @par Français
 *		Énumère les propriétés d'extensions device dans un tableau malloc.
 *
 * @param[in]	device	Physical device.
 * @param[out]	extensionPropertiesCount	Receives count.
 * @param[out]	extensionProperties	Receives owned array on success.
 *
 * @return	VkResult from vkEnumerateDeviceExtensionProperties.
 */
static VkResult vkuEnumerateDeviceExtensionProperties(const VkPhysicalDevice device, uint32_t* extensionPropertiesCount, VkExtensionProperties** extensionProperties)
{
	VkResult result; //<- Will contains results of Vulkan functions
	result = vkEnumerateDeviceExtensionProperties(device, NULL, extensionPropertiesCount, NULL);
	if(result != VK_SUCCESS)
		return result;

	*extensionProperties = (VkExtensionProperties*) malloc((*extensionPropertiesCount) * sizeof(VkExtensionProperties));
	if(NULL == *extensionProperties && 0 < *extensionPropertiesCount)
		return VK_ERROR_OUT_OF_HOST_MEMORY;
	result = vkEnumerateDeviceExtensionProperties(device, NULL, extensionPropertiesCount, *extensionProperties);
	if(result != VK_SUCCESS)
	{
		free(*extensionProperties);
		*extensionProperties = NULL;
	}
	return result;
}

/**
 * @brief	Verify the device exposes every required device extension.
 *
 * @details	The enumerated array is released on every path, before the
 *		answer is returned (it leaked when an extension was missing).
 *		Only the required extensions are ever enabled.
 *
 * @par Français
 *		Vérifie que le device expose chaque extension de périphérique requise ;
 *		le tableau énuméré est libéré sur tous les chemins.
 *
 * @param[in]	device	Physical device.
 * @param[in]	vulkanDatas	Holds deviceExtensions list.
 *
 * @return	true if all required extensions are present.
 */
static bool checkDeviceExtensionSupport(VkPhysicalDevice device, VulkanDatas *vulkanDatas)
{
	uint32_t deviceExtensionPropertiesCount = 0;
	VkExtensionProperties* deviceExtensionProperties = NULL;
	if(VK_SUCCESS != vkuEnumerateDeviceExtensionProperties(device, &deviceExtensionPropertiesCount, &deviceExtensionProperties))
	{
		fprintf(stderr, "failed enumerate device extension properties!\n");
		return false;
	}
	int missing = vulkan_extensions_missing((const char* const*)vulkanDatas->deviceExtensions.strings,
	                                        (uint32_t)vulkanDatas->deviceExtensions.count,
	                                        deviceExtensionProperties, deviceExtensionPropertiesCount);
	free(deviceExtensionProperties);
	return 0 > missing;
}

/**
 * @brief	Enumerate surface formats into a malloc'd array.
 *
 * @par Français
 *		Énumère les formats de surface dans un tableau malloc.
 *
 * @param[in]	device	Physical device.
 * @param[in]	surface	KHR surface.
 * @param[out]	surfaceFormatsCount	Receives count.
 * @param[out]	surfaceFormats	Receives owned array on success.
 *
 * @return	VkResult from vkGetPhysicalDeviceSurfaceFormatsKHR.
 */
static VkResult vkuEnumeratePhysicalDeviceSurfaceFormatsKHR(const VkPhysicalDevice device, VkSurfaceKHR surface, uint32_t* surfaceFormatsCount, VkSurfaceFormatKHR** surfaceFormats)
{
	VkResult result; //<- Will contains results of Vulkan functions
	result = vkGetPhysicalDeviceSurfaceFormatsKHR(device, surface, surfaceFormatsCount, NULL);
	if(result != VK_SUCCESS)
		return result;

	*surfaceFormats = NULL;
	if(0u == *surfaceFormatsCount)
		return VK_SUCCESS;
	*surfaceFormats = (VkSurfaceFormatKHR*) calloc(*surfaceFormatsCount, sizeof(VkSurfaceFormatKHR));
	if(NULL == *surfaceFormats)
	{
		*surfaceFormatsCount = 0;
		return VK_ERROR_OUT_OF_HOST_MEMORY;
	}
	result = vkGetPhysicalDeviceSurfaceFormatsKHR(device, surface, surfaceFormatsCount, *surfaceFormats);
	if(result != VK_SUCCESS)
	{
		free(*surfaceFormats);
		*surfaceFormats = NULL;
		*surfaceFormatsCount = 0;
	}
	return result;
}

/**
 * @brief	Enumerate present modes into a malloc'd array.
 *
 * @par Français
 *		Énumère les modes de présentation dans un tableau malloc.
 *
 * @param[in]	device	Physical device.
 * @param[in]	surface	KHR surface.
 * @param[out]	presentModesCount	Receives count.
 * @param[out]	presentModes	Receives owned array on success.
 *
 * @return	VkResult from vkGetPhysicalDeviceSurfacePresentModesKHR.
 */
static VkResult vkuEnumeratePhysicalDeviceSurfacePresentModesKHR(const VkPhysicalDevice device, VkSurfaceKHR surface, uint32_t* presentModesCount, VkPresentModeKHR** presentModes)
{
	VkResult result; //<- Will contains results of Vulkan functions
	result = vkGetPhysicalDeviceSurfacePresentModesKHR(device, surface, presentModesCount, NULL);
	if(result != VK_SUCCESS)
		return result;

	*presentModes = NULL;
	if(0u == *presentModesCount)
		return VK_SUCCESS;
	*presentModes = (VkPresentModeKHR*) calloc(*presentModesCount, sizeof(VkPresentModeKHR));
	if(NULL == *presentModes)
	{
		*presentModesCount = 0;
		return VK_ERROR_OUT_OF_HOST_MEMORY;
	}
	result = vkGetPhysicalDeviceSurfacePresentModesKHR(device, surface, presentModesCount, *presentModes);
	if(result != VK_SUCCESS)
	{
		free(*presentModes);
		*presentModes = NULL;
		*presentModesCount = 0;
	}
	return result;
}

/**
 * @brief	Query surface capabilities, formats and present modes for a device.
 *
 * @par Français
 *		Interroge capacités, formats et modes de présentation pour un device.
 *
 * @param[in]	device	Physical device.
 * @param[in]	vulkanDatas	Provides surface.
 *
 * @return	SwapChainSupportDetails; caller must vkr_destroySwapChainSupportDetails.
 */
SwapChainSupportDetails vkr_initSwapChainSupportDetails(VkPhysicalDevice device, VulkanDatas* vulkanDatas)
{
	SwapChainSupportDetails swapChainSupportDetails;
	// Zeroed first: on any failure the arrays are NULL with count 0 (callers test the counts)
	// Mis à zéro d'abord : en cas d'échec, tableaux NULL et compte 0
	memset(&swapChainSupportDetails, 0, sizeof(swapChainSupportDetails));

	if(VK_SUCCESS != vkGetPhysicalDeviceSurfaceCapabilitiesKHR(device, vulkanDatas->surface, &swapChainSupportDetails.capabilities))
	{
		fprintf(stderr, "failed to query the surface capabilities!\n");
		return swapChainSupportDetails;
	}
	if(VK_SUCCESS != vkuEnumeratePhysicalDeviceSurfaceFormatsKHR(device, vulkanDatas->surface, &(swapChainSupportDetails.surfaceFormatsCount), &(swapChainSupportDetails.surfaceFormats)))
	{
		fprintf(stderr, "failed to enumerate physical device surface formats!\n");
		return swapChainSupportDetails;
	}
	if(VK_SUCCESS != vkuEnumeratePhysicalDeviceSurfacePresentModesKHR(device, vulkanDatas->surface, &(swapChainSupportDetails.presentModesCount), &(swapChainSupportDetails.presentModes)))
	{
		fprintf(stderr, "failed to enumerate physical device surface present modes!\n");
		vkr_destroySwapChainSupportDetails(&swapChainSupportDetails);
		memset(&swapChainSupportDetails, 0, sizeof(swapChainSupportDetails));
	}
	return swapChainSupportDetails;
}

/**
 * @brief	Free format and present-mode arrays inside SwapChainSupportDetails.
 *
 * @par Français
 *		Libère les tableaux de formats et modes dans SwapChainSupportDetails.
 *
 * @param[in,out]	swapChainSupportDetails	Details to free (NULL-safe).
 */
void vkr_destroySwapChainSupportDetails(SwapChainSupportDetails* swapChainSupportDetails)
{
	if(NULL == swapChainSupportDetails)
			return;
	if(NULL != swapChainSupportDetails->surfaceFormats)
		free(swapChainSupportDetails->surfaceFormats);
	if(NULL != swapChainSupportDetails->presentModes)
		free(swapChainSupportDetails->presentModes);
}

/**
 * @brief	Test queue families, device extensions and swapchain adequacy.
 *
 * @par Français
 *		Teste familles de files, extensions device et adéquation swapchain.
 *
 * @param[in]	device	Candidate physical device.
 * @param[in]	vulkanDatas	Engine Vulkan state / surface.
 *
 * @return	true if the device can run the engine path.
 */
static bool isDeviceSuitable(VkPhysicalDevice device, VulkanDatas *vulkanDatas)
{
	// Vulkan 1.1 first: below it the engine must never use the device (design A.7)
	// Vulkan 1.1 d'abord : en dessous, le moteur n'utilise jamais le device
	VkPhysicalDeviceProperties properties;
	vkGetPhysicalDeviceProperties(device, &properties);
	if(!vulkan_version_supported(vulkan_version_effective(vulkanDatas->applicationInfo.apiVersion, properties.apiVersion)))
	{
		fprintf(stderr, "GPU '%s': Vulkan %u.%u is below 1.1, not suitable.\n", properties.deviceName,
		        VK_API_VERSION_MAJOR(properties.apiVersion), VK_API_VERSION_MINOR(properties.apiVersion));
		return false;
	}

	QueueFamilyIndices indices = findRequiredQueueFamilyIndicesFromDevice(device, vulkanDatas);

	bool extensionsSupported = checkDeviceExtensionSupport(device, vulkanDatas);

	bool swapChainAdequate = false;
	if(extensionsSupported)
	{
		SwapChainSupportDetails swapChainSupportDetails = vkr_initSwapChainSupportDetails(device, vulkanDatas);
		swapChainAdequate = (swapChainSupportDetails.presentModesCount > 0 &&
				NULL != swapChainSupportDetails.presentModes &&
				swapChainSupportDetails.surfaceFormatsCount > 0 && NULL != swapChainSupportDetails.surfaceFormats);
		vkr_destroySwapChainSupportDetails(&swapChainSupportDetails);
	}

	return isCompleteQueueFamilyIndices(indices) && extensionsSupported && swapChainAdequate;
}

/**
 * @brief	Enumerate GPUs and pick the requested one, else the first suitable.
 *
 * @par Français
 *		Énumère les GPU et choisit celui demandé, sinon le premier adapté.
 *
 * @details The request (vulkanDatas->gpuSelection, from config/CLI) is
 *		resolved by gpuSelectionFind (id + instance, else name). If it is
 *		not found or not suitable a warning is printed on stderr and the
 *		first suitable device is used. Prints one "Using GPU:" line on
 *		stdout (format in docs/engine-contract.md).
 *
 * @par Français
 *		La demande (vulkanDatas->gpuSelection, issue de la config/CLI) est
 *		résolue par gpuSelectionFind (id + instance, sinon nom). Si elle est
 *		introuvable ou inadaptée, un avertissement est écrit sur stderr et le
 *		premier périphérique adapté est utilisé. Écrit une ligne
 *		"Using GPU:" sur stdout.
 *
 * @param[in,out]	vulkanDatas	Receives physicalDevices and picked index.
 *
 * @return	0 on success; 8/9 enumerate failure; RENDERER_VULKAN_VERSION_FAILURE
 *		if no device reaches Vulkan 1.1; 10 if none is suitable otherwise.
 */
static int pickPhysicalDevice(VulkanDatas *vulkanDatas)
{
	vulkanDatas->pickedPhysicalDevice = UINT32_MAX; /* no pick yet / pas encore choisi */
	vulkanDatas->physicalDevices = NULL;
	vulkanDatas->physicalDevicesCount = 0;
	// Enumerated here with a checked allocation (vkuGetPhysicalDevices of vulkan_utils does not check
	// its malloc) / énumération locale avec allocation vérifiée
	uint32_t total = 0;
	VkResult enumerated = vkEnumeratePhysicalDevices(vulkanDatas->instance, &total, NULL);
	if(VK_SUCCESS == enumerated && 0u < total)
	{
		vulkanDatas->physicalDevices = (VkPhysicalDevice*)calloc(total, sizeof(VkPhysicalDevice));
		if(NULL == vulkanDatas->physicalDevices)
		{
			fprintf(stderr, "out of host memory while listing the physical devices!\n");
			return RENDERER_HOST_ALLOCATION_FAILURE;
		}
		enumerated = vkEnumeratePhysicalDevices(vulkanDatas->instance, &total, vulkanDatas->physicalDevices);
	}
	if(VK_SUCCESS != enumerated && VK_INCOMPLETE != enumerated)
	{
		fprintf(stderr, "failed to get physical devices!\n");
		free(vulkanDatas->physicalDevices);
		vulkanDatas->physicalDevices = NULL;
		return 8;
	}
	vulkanDatas->physicalDevicesCount = total;
	if(0 == vulkanDatas->physicalDevicesCount)
	{
		fprintf(stderr, "failed to get physical devices!\n");
		return 9;
	}

	uint32_t count = vulkanDatas->physicalDevicesCount;
	VkPhysicalDeviceProperties *properties = (VkPhysicalDeviceProperties*)malloc(count * sizeof(VkPhysicalDeviceProperties));
	GpuDescription *descriptions = (GpuDescription*)malloc(count * sizeof(GpuDescription));
	if(NULL == properties || NULL == descriptions)
	{
		free(properties);
		free(descriptions);
		fprintf(stderr, "failed to get physical devices!\n");
		return 8;
	}
	uint32_t i=0;
	uint32_t versionSupportedCount = 0;
	for(i = 0; i < count; i++)
	{
		vkGetPhysicalDeviceProperties((vulkanDatas->physicalDevices)[i], &(properties[i]));
		descriptions[i].vendorID = properties[i].vendorID;
		descriptions[i].deviceID = properties[i].deviceID;
		descriptions[i].name = properties[i].deviceName;
		if(vulkan_version_supported(vulkan_version_effective(vulkanDatas->applicationInfo.apiVersion, properties[i].apiVersion)))
			versionSupportedCount++;
	}

	int picked = -1;
	const GpuSelection *selection = &(vulkanDatas->gpuSelection);
	if(gpuSelectionIsRequested(selection))
	{
		int requested = gpuSelectionFind(descriptions, count, selection);
		if(0 > requested)
		{
			if(selection->hasId)
				fprintf(stderr, "Warning: requested GPU %04x:%04x instance %u not found, falling back to the default GPU.\n", selection->vendorID, selection->deviceID, selection->instance);
			else
				fprintf(stderr, "Warning: requested GPU '%s' not found, falling back to the default GPU.\n", selection->name);
		}
		else if(!isDeviceSuitable((vulkanDatas->physicalDevices)[requested], vulkanDatas))
			fprintf(stderr, "Warning: requested GPU '%s' is not suitable, falling back to the default GPU.\n", descriptions[requested].name);
		else
			picked = requested;
	}

	for(i = 0; 0 > picked && i < count; i++)
	{
		if(isDeviceSuitable((vulkanDatas->physicalDevices)[i], vulkanDatas))
			picked = (int)i;
	}

	if(0 > picked)
	{
		free(properties);
		free(descriptions);
		if(0 == versionSupportedCount)
		{
			fprintf(stderr, "failed to find a suitable GPU: no graphics device reaches Vulkan 1.1!\n");
			return RENDERER_VULKAN_VERSION_FAILURE;
		}
		fprintf(stderr, "failed to find a suitable GPU!\n");
		return 10;
	}

	vulkanDatas->pickedPhysicalDevice = (uint32_t)picked;
	printf("Using GPU: %s (%04x:%04x instance %u)\n", descriptions[picked].name, descriptions[picked].vendorID, descriptions[picked].deviceID, gpuSelectionInstanceOf(descriptions, count, (uint32_t)picked));
	fflush(stdout);

	free(properties);
	free(descriptions);
	return 0;
}

/* ------------------------------------------------------------------ */
/* Logical device and queues (EN / FR)                                */
/* ------------------------------------------------------------------ */

/**
 * @brief	Build a VkDeviceQueueCreateInfo for one queue family.
 *
 * @par Français
 *		Construit un VkDeviceQueueCreateInfo pour une famille de files.
 *
 * @param[in]	queueFamilyIndex	Family index.
 * @param[in]	queueCount	Number of queues.
 * @param[in]	queuePrioritiesArray	Priorities (must outlive create).
 *
 * @return	Filled VkDeviceQueueCreateInfo.
 */
static VkDeviceQueueCreateInfo initVkDeviceQueueCreateInfo(uint32_t queueFamilyIndex, uint32_t queueCount, float* queuePrioritiesArray)
{
	VkDeviceQueueCreateInfo deviceQueueCreateInfo = {};
	deviceQueueCreateInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
	deviceQueueCreateInfo.pNext = NULL;
	deviceQueueCreateInfo.flags = 0;
	deviceQueueCreateInfo.queueFamilyIndex = queueFamilyIndex;
	deviceQueueCreateInfo.queueCount = queueCount;
	deviceQueueCreateInfo.pQueuePriorities = queuePrioritiesArray;
	return deviceQueueCreateInfo;
}

/**
 * @brief	Build an empty VkDeviceCreateInfo skeleton.
 *
 * @par Français
 *		Construit un squelette VkDeviceCreateInfo vide.
 *
 * @note Existing comment above wrongly says DeviceQueueCreateInfo.
 *
 * @return	Zeroed create-info with sType set.
 */
static VkDeviceCreateInfo initVkDeviceCreateInfo()
{
	VkDeviceCreateInfo deviceCreateInfo = {0};
	deviceCreateInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
	deviceCreateInfo.pNext = NULL;
	deviceCreateInfo.flags = 0;
	deviceCreateInfo.queueCreateInfoCount = 0;
	deviceCreateInfo.pQueueCreateInfos = NULL;
	deviceCreateInfo.enabledLayerCount = 0;
	deviceCreateInfo.ppEnabledLayerNames = NULL;
	deviceCreateInfo.enabledExtensionCount = 0;
	deviceCreateInfo.ppEnabledExtensionNames = NULL;
	deviceCreateInfo.pEnabledFeatures = NULL;
	return deviceCreateInfo;
}

/**
 * @brief	Attach deviceExtensions list to the device create-info.
 *
 * @par Français
 *		Attache la liste deviceExtensions au create-info du device.
 *
 * @param[in,out]	deviceCreateInfo	Create info to update.
 * @param[in]	vulkanDatas	Source extension list.
 */
static void initVkDeviceCreateInfoEnabledExtensions(VkDeviceCreateInfo *deviceCreateInfo, VulkanDatas *vulkanDatas)
{
	if(NULL == vulkanDatas || NULL == vulkanDatas->deviceExtensions.strings || 0 == vulkanDatas->deviceExtensions.count)
		return;

	/* StringArray.count is non-negative int; Vulkan wants uint32_t. / count >= 0 */
	if (vulkanDatas->deviceExtensions.count < 0)
		return;
	deviceCreateInfo->enabledExtensionCount = (uint32_t)vulkanDatas->deviceExtensions.count;
	deviceCreateInfo->ppEnabledExtensionNames = (const char * const*)vulkanDatas->deviceExtensions.strings;
}



/**
 * @brief	Build unique queue create-infos for graphics and presentation families.
 *
 * @par Français
 *		Construit les create-infos uniques pour familles graphique et présentation.
 *
 * @param[in]	vulkanDatas	Must have queueFamilyIndices set.
 *
 * @return	DeviceQueueCreateInfoArray with owned deviceQueueCreateInfos.
 */
static DeviceQueueCreateInfoArray createRequiredDeviceQueueCreateInfoArray(VulkanDatas *vulkanDatas)
{
	QueueFamilyIndices queueFamilyIndices = vulkanDatas->queueFamilyIndices;
	DeviceQueueCreateInfoArray requiredDeviceQueueCreateInfoArray = {};
	// At most two distinct families (graphics, presentation): fixed set, no temporary allocation
	// (replaces pushBackSet, whose `*array[i]` test read past the set for a third element)
	// Au plus deux familles distinctes : ensemble fixe, sans allocation temporaire
	uint32_t queueFamilyIndexSet[2];
	uint32_t count = 0;
	queueFamilyIndexSet[count++] = queueFamilyIndices.graphicsFamily;
	if(queueFamilyIndices.presentationFamily != queueFamilyIndices.graphicsFamily)
		queueFamilyIndexSet[count++] = queueFamilyIndices.presentationFamily;

	vulkanDatas->queuePriority = 1.0f;
	requiredDeviceQueueCreateInfoArray.deviceQueueCreateInfos = (VkDeviceQueueCreateInfo*)calloc(count, sizeof(VkDeviceQueueCreateInfo));
	if(NULL == requiredDeviceQueueCreateInfoArray.deviceQueueCreateInfos)
		return requiredDeviceQueueCreateInfoArray; // count 0: the caller fails the step / compte 0 : échec
	requiredDeviceQueueCreateInfoArray.count = count;
	uint32_t i=0;
	for(i=0; i < count; i++)
	{
		requiredDeviceQueueCreateInfoArray.deviceQueueCreateInfos[i] = initVkDeviceQueueCreateInfo(queueFamilyIndexSet[i], 1, &vulkanDatas->queuePriority);
	}
	return requiredDeviceQueueCreateInfoArray;
}

/**
 * @brief	Point device create-info at deviceQueueCreateInfoArray.
 *
 * @par Français
 *		Fait pointer le create-info device vers deviceQueueCreateInfoArray.
 *
 * @param[in,out]	deviceCreateInfo	Create info to update.
 * @param[in]	vulkanDatas	Source queue create-info array.
 */
static void initVkDeviceCreateInfoQueueCreateInfos(VkDeviceCreateInfo *deviceCreateInfo, VulkanDatas *vulkanDatas)
{
	if(NULL == vulkanDatas || NULL == vulkanDatas->deviceQueueCreateInfoArray.deviceQueueCreateInfos || 0 == vulkanDatas->deviceQueueCreateInfoArray.count)
		return;

	deviceCreateInfo->queueCreateInfoCount = vulkanDatas->deviceQueueCreateInfoArray.count;
	deviceCreateInfo->pQueueCreateInfos = vulkanDatas->deviceQueueCreateInfoArray.deviceQueueCreateInfos;
}

/**
 * @brief	Assemble full logical-device create-info (queues, extensions, layers).
 *
 * @par Français
 *		Assemble le create-info complet du device logique (files, extensions, couches).
 *
 * @param[in]	vulkanDatas	Source of queue array and string lists.
 *
 * @return	Filled VkDeviceCreateInfo.
 */
static VkDeviceCreateInfo createVkDeviceCreateInfo(VulkanDatas *vulkanDatas)
{
	VkDeviceCreateInfo deviceCreateInfo = initVkDeviceCreateInfo();

	initVkDeviceCreateInfoQueueCreateInfos(&deviceCreateInfo, vulkanDatas);
	initVkDeviceCreateInfoEnabledExtensions(&deviceCreateInfo, vulkanDatas);
	// Device layers are legacy (VUID-VkDeviceCreateInfo-enabledLayerCount-12384):
	// validation is enabled on the instance only.
	// Couches de périphérique obsolètes : validation sur l'instance uniquement.

	return deviceCreateInfo;
}

/**
 * @brief	Resolve queue families then build deviceQueueCreateInfoArray.
 *
 * @par Français
 *		Résout les familles de files puis construit deviceQueueCreateInfoArray.
 *
 * @param[in,out]	vulkanDatas	Uses pickedPhysicalDevice; fills queue data.
 */
static int initDeviceQueueCreateInfoArray(VulkanDatas *vulkanDatas)
{
	vulkanDatas->queueFamilyIndices = findRequiredQueueFamilyIndicesFromDevice((vulkanDatas->physicalDevices)[vulkanDatas->pickedPhysicalDevice], vulkanDatas);
	// The picked device had both families: incomplete here means the host allocation failed
	// Le device choisi avait les deux familles : incomplet ici = allocation hôte en échec
	if(!isCompleteQueueFamilyIndices(vulkanDatas->queueFamilyIndices))
		return RENDERER_HOST_ALLOCATION_FAILURE;
	vulkanDatas->deviceQueueCreateInfoArray = createRequiredDeviceQueueCreateInfoArray(vulkanDatas);
	if(0u == vulkanDatas->deviceQueueCreateInfoArray.count)
	{
		fprintf(stderr, "out of host memory for the queue create infos!\n");
		return RENDERER_HOST_ALLOCATION_FAILURE;
	}
	return 0;
}

/**
 * @brief	Free deviceQueueCreateInfos storage.
 *
 * @par Français
 *		Libère le stockage de deviceQueueCreateInfos.
 *
 * @param[in,out]	vulkanDatas	Owner of the array.
 */
static void destroyDeviceQueueCreateInfoArray(VulkanDatas *vulkanDatas)
{
	if(NULL != vulkanDatas->deviceQueueCreateInfoArray.deviceQueueCreateInfos)
		free(vulkanDatas->deviceQueueCreateInfoArray.deviceQueueCreateInfos);
}

/**
 * @brief	Store createVkDeviceCreateInfo result into vulkanDatas.
 *
 * @par Français
 *		Stocke le résultat de createVkDeviceCreateInfo dans vulkanDatas.
 *
 * @param[in,out]	vulkanDatas	Receives deviceCreateInfo.
 */
static void initDeviceCreateInfo(VulkanDatas *vulkanDatas)
{
	VkPhysicalDeviceFeatures supported;
	vulkanDatas->deviceCreateInfo = createVkDeviceCreateInfo(vulkanDatas);
	// Optional features (API v13): anisotropic filtering only when the GPU has it (never required)
	// Fonctionnalités optionnelles : filtrage anisotrope seulement si le GPU l'a (jamais exigé)
	memset(&(vulkanDatas->enabledFeatures), 0, sizeof(vulkanDatas->enabledFeatures));
	memset(&supported, 0, sizeof(supported));
	vkGetPhysicalDeviceFeatures(vulkanDatas->physicalDevices[vulkanDatas->pickedPhysicalDevice], &supported);
	vulkanDatas->enabledFeatures.samplerAnisotropy = supported.samplerAnisotropy;
	vulkanDatas->deviceCreateInfo.pEnabledFeatures = &(vulkanDatas->enabledFeatures);
}

/**
 * @brief	Create the logical device and fetch graphics/presentation queues.
 *
 * @par Français
 *		Crée le device logique et récupère les files graphique/présentation.
 *
 * @param[in,out]	vulkanDatas	Uses deviceCreateInfo; receives handles.
 *
 * @return	0 on success; 11 if vkCreateDevice fails.
 */
static int createLogicalDeviceWithQueues(VulkanDatas *vulkanDatas)
{
	if(vkCreateDevice((vulkanDatas->physicalDevices)[vulkanDatas->pickedPhysicalDevice], &(vulkanDatas->deviceCreateInfo), NULL, &(vulkanDatas->logicalDevice)) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to create logical device!\n");
		return 11;
	}

	vkGetDeviceQueue(vulkanDatas->logicalDevice, vulkanDatas->queueFamilyIndices.graphicsFamily, 0, &(vulkanDatas->graphicsQueue));
	vkGetDeviceQueue(vulkanDatas->logicalDevice, vulkanDatas->queueFamilyIndices.presentationFamily, 0, &(vulkanDatas->presentationQueue));

	return 0;
}

/* ------------------------------------------------------------------ */
/* Pipeline cache (EN / FR)                                           */
/* ------------------------------------------------------------------ */

/**
 * @brief	Create the pipeline cache of the device (in memory, empty: no persistence, the engine does no file IO).
 *
 * @details A failure is not an error: pipelines are built without a cache (VK_NULL_HANDLE is valid for
 *          vkCreateGraphicsPipelines), one stderr line, pipelineCacheFailures + 1.
 * @par Français
 *		Cache de pipelines du device, en mémoire ; un échec dégrade en « sans cache » (compteur + une ligne).
 */
static void createPipelineCache(VulkanDatas *vulkanDatas)
{
	VkPipelineCacheCreateInfo info;
	memset(&info, 0, sizeof(info));
	info.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
	const VkResult result = vkr_takeFault(vulkanDatas, RENDERER_FAULT_PIPELINE_CACHE)
	                        ? VK_ERROR_OUT_OF_HOST_MEMORY
	                        : vkCreatePipelineCache(vulkanDatas->logicalDevice, &info, NULL, &(vulkanDatas->pipelineCache));
	if(VK_SUCCESS != result)
	{
		vulkanDatas->pipelineCache = VK_NULL_HANDLE;
		vulkanDatas->pipelineCacheFailures++;
		fprintf(stderr, "vkCreatePipelineCache failed (%d): graphics pipelines are built without a cache.\n", (int)result);
	}
}

/* ------------------------------------------------------------------ */
/* Command pool and buffers (EN / FR)                                 */
/* ------------------------------------------------------------------ */

/**
 * @brief	Create a resettable command pool for the graphics queue family.
 */
static int createCommandPool(VulkanDatas *vulkanDatas)
{
	QueueFamilyIndices queueFamilyIndices = vulkanDatas->queueFamilyIndices;

	VkCommandPoolCreateInfo poolInfo = {};
	poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
	poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	poolInfo.queueFamilyIndex = queueFamilyIndices.graphicsFamily;

	if(vkCreateCommandPool(vulkanDatas->logicalDevice, &poolInfo, NULL, &(vulkanDatas->commandPool)) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to create command pool!\n");
		return 20;
	}
	return 0;
}

/**
 * @brief	Allocate the primary command buffer of every frame slot (device
 *		level, fixed array: no host allocation; freed with the pool).
 *
 * @par Français
 *		Un command buffer primaire par créneau de frame en vol.
 */
static int allocateFrameSlotCommandBuffers(VulkanDatas *vulkanDatas)
{
	VkCommandBufferAllocateInfo allocInfo = {};
	allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	allocInfo.commandPool = vulkanDatas->commandPool;
	allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	allocInfo.commandBufferCount = ABYSSAL_MAX_FRAMES_IN_FLIGHT;

	if(vkAllocateCommandBuffers(vulkanDatas->logicalDevice, &allocInfo, vulkanDatas->frameSlotCommandBuffers) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to allocate command buffers!\n");
		memset(vulkanDatas->frameSlotCommandBuffers, 0, sizeof(vulkanDatas->frameSlotCommandBuffers));
		return 21;
	}
	return 0;
}

/** Bound of every frame-path fence wait and device idle (engine tuning, default 2 s). */
uint64_t vkr_frameWaitTimeout(const VulkanDatas *vulkanDatas)
{
	return (NULL != vulkanDatas->tuning && 0u != vulkanDatas->tuning->frame_wait_timeout_ns)
	       ? vulkanDatas->tuning->frame_wait_timeout_ns : 2000000000ull;
}

/**
 * @brief	Bounded device idle: the only device wait of the backend.
 *
 * @details vkDeviceWaitIdle has no timeout, so it is only called once every
 *          queue submit is known finished: first a bounded vkWaitForFences on
 *          every frame-slot fence (frame and upload submits) and on the
 *          release fence when an image release is pending, within
 *          frame_wait_timeout_ns. Then vkDeviceWaitIdle only drains the
 *          presentation requests, which wait on already-signalled semaphores.
 *          A timeout means the GPU is hung: the renderer is LOST and nothing
 *          was waited without a bound. Completion (idle count, submit
 *          serials) advances only on VK_SUCCESS.
 * @par Français
 *		Attente bornée de toutes les fences, puis vkDeviceWaitIdle seulement
 *		quand tout le travail soumis est terminé ; délai dépassé : PERDU.
 *
 * @return	VK_SUCCESS (device idle), VK_TIMEOUT (LOST), VK_ERROR_DEVICE_LOST (LOST) or the error of the wait.
 */
VkResult vkr_waitDeviceIdle(VulkanDatas *vulkanDatas)
{
	VkFence fences[ABYSSAL_MAX_FRAMES_IN_FLIGHT + 1u];
	uint32_t count = 0;
	uint32_t i = 0;
	// Abandoned device: never waited again (no Vulkan call) / device abandonné : plus aucune attente
	if(vulkanDatas->deviceAbandoned)
		return VK_ERROR_DEVICE_LOST;
	for(i = 0; i < ABYSSAL_MAX_FRAMES_IN_FLIGHT; i++)
	{
		if(VK_NULL_HANDLE != vulkanDatas->inFlightFences[i])
			fences[count++] = vulkanDatas->inFlightFences[i];
	}
	if(vulkanDatas->releasePending && VK_NULL_HANDLE != vulkanDatas->releaseFence)
		fences[count++] = vulkanDatas->releaseFence;
	VkResult result = VK_SUCCESS;
	if(vkr_takeFault(vulkanDatas, RENDERER_FAULT_IDLE_TIMEOUT))
		result = VK_TIMEOUT;
	else if(0u < count)
		result = vkWaitForFences(vulkanDatas->logicalDevice, count, fences, VK_TRUE, vkr_frameWaitTimeout(vulkanDatas));
	if(VK_SUCCESS != result)
	{
		if(VK_ERROR_DEVICE_LOST == result)
			(void)vkr_markLost(vulkanDatas, "device idle: vkWaitForFences returned VK_ERROR_DEVICE_LOST");
		else if(VK_TIMEOUT == result)
			(void)vkr_markLost(vulkanDatas, "device idle: submitted GPU work not finished within the frame wait bound (GPU hung)");
		else
			fprintf(stderr, "device idle: vkWaitForFences failed (%d): completion not advanced.\n", (int)result);
		return result;
	}
	if(vulkanDatas->releasePending)
	{
		// Ready for the next release (unsignalled) / prête pour la prochaine libération
		if(VK_SUCCESS != vkResetFences(vulkanDatas->logicalDevice, 1, &(vulkanDatas->releaseFence)))
		{
			(void)vkr_markLost(vulkanDatas, "the image release fence could not be reset");
			return VK_ERROR_DEVICE_LOST;
		}
		vulkanDatas->releasePending = 0;
	}
	// Every submit is finished: only presentation requests can remain / seules des présentations peuvent rester
	result = vkr_takeFault(vulkanDatas, RENDERER_FAULT_IDLE_DEVICE_LOST) ? VK_ERROR_DEVICE_LOST
	                                                                     : vkDeviceWaitIdle(vulkanDatas->logicalDevice);
	if(VK_SUCCESS != result)
	{
		if(VK_ERROR_DEVICE_LOST == result)
			(void)vkr_markLost(vulkanDatas, "vkDeviceWaitIdle returned VK_ERROR_DEVICE_LOST");
		else
			fprintf(stderr, "vkDeviceWaitIdle failed (%d): completion not advanced.\n", (int)result);
		return result;
	}
	vulkanDatas->deviceIdleWaits++;
	// Every submit is finished: no image needs a wait / toutes les soumissions sont terminées
	submit_serials_device_idle(&(vulkanDatas->submitSerials));
	return result;
}

/**
 * @brief	Teardown of a LOST renderer: decide once whether its device can still be destroyed.
 *
 * @details Called by every teardown entry point (renderer_wait_idle, renderer_destroy_resources,
 *          renderer_shutdown) before any destruction. Healthy renderer, or decision already taken: no-op.
 *          One bounded idle (vkr_waitDeviceIdle, frame_wait_timeout_ns, 2 s by default):
 *          - VK_SUCCESS: the device is usable (LOST by frame failures or acquire timeouts on a working GPU,
 *            or a GPU that finished its work late): normal teardown, every object destroyed;
 *          - otherwise (VK_TIMEOUT: GPU hung; VK_ERROR_DEVICE_LOST): the device is ABANDONED. From then on
 *            no Vulkan destroy, free or wait call is made on it (destroying objects still in use by a hung
 *            GPU is invalid usage, VUID-vkDestroyDevice-device-00377, and may block in the driver); every
 *            host allocation is still released. The Vulkan objects, the device and the instance are left
 *            to the driver: the process exit (or a device reset) reclaims them.
 * @par Français
 *		Démontage d'un renderer PERDU : une attente bornée décide. Device inactif : démontage normal ;
 *		sinon le device est abandonné (aucun appel Vulkan de destruction / d'attente, mémoire hôte libérée,
 *		objets Vulkan laissés au driver jusqu'à la fin du processus).
 */
void vkr_settleLostDevice(VulkanDatas *vulkanDatas)
{
	if(!vulkanDatas->deviceLost || vulkanDatas->deviceAbandoned || vulkanDatas->lostIdleConfirmed
	   || VK_NULL_HANDLE == vulkanDatas->logicalDevice)
		return;
	if(VK_SUCCESS == vkr_waitDeviceIdle(vulkanDatas))
	{
		vulkanDatas->lostIdleConfirmed = 1;
		fprintf(stderr, "renderer LOST but its device is idle: Vulkan objects destroyed normally.\n");
		return;
	}
	vulkanDatas->deviceAbandoned = 1;
	vulkan_gpu_memory_abandon(&(vulkanDatas->gpuMemory));
	fprintf(stderr, "renderer LOST and its device is not idle within the bound: no Vulkan object is destroyed "
	                "(left to the driver until the process exits), host memory released.\n");
}

/* ------------------------------------------------------------------ */
/* Sync objects (EN / FR)                                             */
/* ------------------------------------------------------------------ */

_Static_assert(SUBMIT_SERIALS_SLOTS == ABYSSAL_MAX_FRAMES_IN_FLIGHT, "one submit serial per frame slot");

/**
 * @brief	Create frames-in-flight acquire semaphores and fences (device level).
 */
static int createDeviceSyncObjects(VulkanDatas *vulkanDatas)
{
	VkSemaphoreCreateInfo semaphoreInfo = { };
	semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

	VkFenceCreateInfo fenceInfo = { };
	fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
	fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

	uint32_t i = 0;
	for(i = 0; i < ABYSSAL_MAX_FRAMES_IN_FLIGHT; i++)
	{
		if(vkCreateSemaphore(vulkanDatas->logicalDevice, &semaphoreInfo, NULL, &vulkanDatas->imageAvailableSemaphores[i]) != VK_SUCCESS
		|| vkCreateFence(vulkanDatas->logicalDevice, &fenceInfo, NULL, &vulkanDatas->inFlightFences[i]) != VK_SUCCESS)
		{
			fprintf(stderr, "failed to create frames-in-flight sync objects!\n");
			return 23;
		}
	}
	// Release fence: unsignalled, signalled only by an image-release batch / non signalée
	VkFenceCreateInfo releaseInfo = { };
	releaseInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
	if(vkCreateFence(vulkanDatas->logicalDevice, &releaseInfo, NULL, &vulkanDatas->releaseFence) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to create the image release fence!\n");
		return 23;
	}
	vulkanDatas->releasePending = 0;
	vulkanDatas->currentFrame = 0;
	vulkanDatas->slotReady = 1; // fences created signalled / fences créées signalées
	// New fences: nothing submitted yet / nouvelles fences : rien de soumis
	submit_serials_init(&(vulkanDatas->submitSerials));
	return 0;
}

/**
 * @brief	Destroy device-level objects (after swapchain/surface are gone).
 *
 * @details	Abandoned device (vkr_settleLostDevice): the same host releases (pass cache, GPU allocator
 *		metadata, swapchain arrays, lists) without any Vulkan call; the handles are forgotten.
 */
void vkr_destroyDeviceLevelObjects(VulkanDatas *vulkanDatas)
{
	uint32_t i = 0;
	if(VK_NULL_HANDLE != vulkanDatas->logicalDevice)
	{
		vkr_settleLostDevice(vulkanDatas);
		vkr_waitDeviceIdle(vulkanDatas); // returns at once on an abandoned device / immédiat si abandonné
		// VK_NULL_HANDLE when abandoned: no Vulkan call below / aucun appel Vulkan ci-dessous si abandonné
		const VkDevice device = vulkan_destroy_device(vulkanDatas);

		vkr_destroySwapchainLevelObjects(vulkanDatas, 1);
		vkr_destroyRenderPassAndPipelines(vulkanDatas);
		// Every pipeline built against a cached pass is destroyed above / pipelines détruits ci-dessus
		vulkan_rendering_destroy(&(vulkanDatas->passCache), device);
		// After the pipelines built with it; left to the driver when abandoned / laissé au driver si abandonné
		if(VK_NULL_HANDLE != vulkanDatas->pipelineCache && VK_NULL_HANDLE != device)
			vkDestroyPipelineCache(device, vulkanDatas->pipelineCache, NULL);
		vulkanDatas->pipelineCache = VK_NULL_HANDLE;

		for(i = 0; i < ABYSSAL_MAX_FRAMES_IN_FLIGHT; i++)
		{
			if(VK_NULL_HANDLE != vulkanDatas->imageAvailableSemaphores[i] && VK_NULL_HANDLE != device)
				vkDestroySemaphore(device, vulkanDatas->imageAvailableSemaphores[i], NULL);
			vulkanDatas->imageAvailableSemaphores[i] = VK_NULL_HANDLE;
			if(VK_NULL_HANDLE != vulkanDatas->inFlightFences[i] && VK_NULL_HANDLE != device)
				vkDestroyFence(device, vulkanDatas->inFlightFences[i], NULL);
			vulkanDatas->inFlightFences[i] = VK_NULL_HANDLE;
		}
		if(VK_NULL_HANDLE != vulkanDatas->releaseFence && VK_NULL_HANDLE != device)
			vkDestroyFence(device, vulkanDatas->releaseFence, NULL);
		vulkanDatas->releaseFence = VK_NULL_HANDLE;
		vulkanDatas->releasePending = 0;
		submit_serials_init(&(vulkanDatas->submitSerials)); // fences gone: no submit to track / plus de soumission suivie

		// Frees the frame slot command buffers too / libère aussi les command buffers des créneaux
		if(VK_NULL_HANDLE != vulkanDatas->commandPool && VK_NULL_HANDLE != device)
			vkDestroyCommandPool(device, vulkanDatas->commandPool, NULL);
		vulkanDatas->commandPool = VK_NULL_HANDLE;
		memset(vulkanDatas->frameSlotCommandBuffers, 0, sizeof(vulkanDatas->frameSlotCommandBuffers));

		// Every buffer was released by the engine: a live allocation here is an internal bug (abandoned
		// device: metadata released, no vkFreeMemory) / allocation vivante = bug interne
		const uint32_t leaked = vulkan_gpu_memory_shutdown(&(vulkanDatas->gpuMemory));
		if(0u != leaked)
			fprintf(stderr, "Warning: %u GPU allocation(s) still alive at device destruction: released.\n", (unsigned int)leaked);

		if(VK_NULL_HANDLE != device)
			vkDestroyDevice(device, NULL);
		vulkanDatas->logicalDevice = VK_NULL_HANDLE;
	}

	destroyDeviceQueueCreateInfoArray(vulkanDatas);
	vulkanDatas->deviceQueueCreateInfoArray.deviceQueueCreateInfos = NULL;
	vulkanDatas->deviceQueueCreateInfoArray.count = 0;
	free(vulkanDatas->physicalDevices);
	vulkanDatas->physicalDevices = NULL;
	vulkanDatas->physicalDevicesCount = 0;
	vulkanDatas->graphicsQueue = VK_NULL_HANDLE;
	vulkanDatas->presentationQueue = VK_NULL_HANDLE;
	vulkanDatas->currentFrame = 0;
}

/**
 * @brief	Create device-level objects once (physical pick through sync).
 */
int vkr_createDeviceLevelObjects(VulkanDatas *vulkanDatas)
{
	int code = 0;
	if(0 != (code = pickPhysicalDevice(vulkanDatas)))
		return code;
	if(0 != (code = initDeviceQueueCreateInfoArray(vulkanDatas)))
		return code;
	initDeviceCreateInfo(vulkanDatas);
	if(0 != (code = createLogicalDeviceWithQueues(vulkanDatas)))
		return code;
	// GPU allocator of the device (no Vulkan allocation yet) / allocateur GPU du device
	VkPhysicalDevice physicalDevice = vulkanDatas->physicalDevices[vulkanDatas->pickedPhysicalDevice];
	vulkan_gpu_memory_init(&(vulkanDatas->gpuMemory), physicalDevice, vulkanDatas->logicalDevice,
	                       vulkanDatas->engineMemory, vulkanDatas->tuning);
	VkPhysicalDeviceProperties deviceProperties;
	vkGetPhysicalDeviceProperties(physicalDevice, &deviceProperties);
	// Backend-neutral capabilities of the S6 resources, fixed with the device / capacités S6 fixées avec le device
	vulkan_texture_device_caps(physicalDevice, &(vulkanDatas->deviceCaps.texture));
	vulkanDatas->deviceCaps.sampler.anisotropy = (uint8_t)(VK_TRUE == vulkanDatas->enabledFeatures.samplerAnisotropy);
	vulkanDatas->deviceCaps.sampler.max_anisotropy =
		vulkanDatas->deviceCaps.sampler.anisotropy ? deviceProperties.limits.maxSamplerAnisotropy : 1.0f;
	vulkanDatas->deviceCaps.binding.min_uniform_offset_alignment = deviceProperties.limits.minUniformBufferOffsetAlignment;
	vulkanDatas->deviceCaps.binding.min_storage_offset_alignment = deviceProperties.limits.minStorageBufferOffsetAlignment;
	vulkanDatas->deviceCaps.binding.max_uniform_range = deviceProperties.limits.maxUniformBufferRange;
	vulkanDatas->deviceCaps.binding.max_storage_range = deviceProperties.limits.maxStorageBufferRange;
	vulkanDatas->deviceCaps.max_color_attachments = deviceProperties.limits.maxColorAttachments;
	vulkanDatas->bufferCopyAlignment = deviceProperties.limits.minUniformBufferOffsetAlignment;
	if(deviceProperties.limits.minStorageBufferOffsetAlignment > vulkanDatas->bufferCopyAlignment)
		vulkanDatas->bufferCopyAlignment = deviceProperties.limits.minStorageBufferOffsetAlignment;
	if(4u > vulkanDatas->bufferCopyAlignment)
		vulkanDatas->bufferCopyAlignment = 4u; // index offsets / décalages d'index
	createPipelineCache(vulkanDatas); // never fails the device: no cache instead / jamais bloquant
	if(0 != (code = createCommandPool(vulkanDatas)))
		return code;
	if(0 != (code = allocateFrameSlotCommandBuffers(vulkanDatas)))
		return code;
	if(0 != (code = createDeviceSyncObjects(vulkanDatas)))
		return code;
	return 0;
}

/**
 * @brief	Verify the existing present family can present to the current surface.
 */
int vkr_verifyPresentSupport(VulkanDatas *vulkanDatas)
{
	VkBool32 presentSupport = VK_FALSE;
	VkPhysicalDevice phys = vulkanDatas->physicalDevices[vulkanDatas->pickedPhysicalDevice];
	vkGetPhysicalDeviceSurfaceSupportKHR(phys, vulkanDatas->queueFamilyIndices.presentationFamily,
	                                     vulkanDatas->surface, &presentSupport);
	if(VK_TRUE != presentSupport)
	{
		fprintf(stderr, "surface does not support presentation on the selected queue family!\n");
		return 1;
	}
	return 0;
}
