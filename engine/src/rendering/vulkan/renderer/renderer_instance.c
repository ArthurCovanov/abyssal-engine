/**
 * @file    renderer_instance.c
 * @brief   Vulkan instance: string arrays, validation layers, instance version negotiation and creation, debug-report callback, GPU listing.
 *
 * @details Part of the Vulkan renderer split out of vulkan_renderer.c
 *          (Mission 0005); shared declarations in renderer_internal.h.
 *
 * @par Français
 *          Instance Vulkan : tableaux de chaînes, couches de validation, négociation de version, création, callback de debug, liste des GPU.
 *
 * @note    Abyssal Engine
 */
#include "rendering/vulkan/renderer/renderer_internal.h"


/* ------------------------------------------------------------------ */
/* String helpers, validation layers & instance (EN / FR)             */
/* ------------------------------------------------------------------ */

/**
 * @brief	Check that all requested validation layers are available.
 *
 * @par Français
 *		Vérifie que toutes les couches de validation demandées sont disponibles.
 *
 * @param[in]	vulkanDatas	Vulkan state holding validationLayers list.
 *
 * @return	true if every requested layer is present; false otherwise.
 */
static bool checkValidationLayerSupport(const VulkanDatas *vulkanDatas)
{
	uint32_t layerPropertiesCount = 0;
	VkLayerProperties *layerProperties = NULL;
	bool supported = true;
	int i = 0;
	uint32_t j = 0;

	// Every result checked (Mission-0004 A5): a failed or incomplete enumeration means "not available"
	// Chaque résultat vérifié : une énumération en échec ou incomplète vaut « indisponible »
	if(VK_SUCCESS != vkEnumerateInstanceLayerProperties(&layerPropertiesCount, NULL))
	{
		fprintf(stderr, "vkEnumerateInstanceLayerProperties failed: validation layers treated as missing.\n");
		return false;
	}
	if(0u == layerPropertiesCount)
		return 0 == vulkanDatas->validationLayers.count;
	layerProperties = (VkLayerProperties*)calloc(layerPropertiesCount, sizeof(VkLayerProperties));
	if(NULL == layerProperties)
	{
		fprintf(stderr, "out of host memory while listing the Vulkan layers: validation layers treated as missing.\n");
		return false;
	}
	if(VK_SUCCESS != vkEnumerateInstanceLayerProperties(&layerPropertiesCount, layerProperties))
	{
		fprintf(stderr, "vkEnumerateInstanceLayerProperties failed: validation layers treated as missing.\n");
		free(layerProperties);
		return false;
	}

	for(i = 0; supported && i < vulkanDatas->validationLayers.count; i++)
	{
		bool layerFound = false;
		for(j = 0; j < layerPropertiesCount && !layerFound; j++)
			layerFound = (0 == strcmp(vulkanDatas->validationLayers.strings[i], layerProperties[j].layerName));
		supported = layerFound;
	}
	free(layerProperties);
	return supported;
}

/**
 * @brief	Create the Vulkan instance from instanceCreateInfo.
 *
 * @par Français
 *		Crée l'instance Vulkan à partir de instanceCreateInfo.
 *
 * @param[in,out]	vulkanDatas	Holds create info and receives instance handle.
 *
 * @return	0 on success; RENDERER_INSTANCE_FAILURE if vkCreateInstance fails.
 */
int vkr_createInstance(VulkanDatas *vulkanDatas)
{
	VkInstance *instance = &(vulkanDatas->instance);
	if(vkCreateInstance(&(vulkanDatas->instanceCreateInfo), NULL, instance) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to create instance!\n");
		return RENDERER_INSTANCE_FAILURE;
	}
	return 0;
}

/**
 * @brief	Append a copy of string to a StringArray (grows with realloc).
 *
 * @par Français
 *		Ajoute une copie de string à un StringArray (croît via realloc).
 *
 * @param[in,out]	stringArray	Target array (unchanged on failure).
 * @param[in]	string	NUL-terminated string to copy.
 *
 * @return	0 on success; RENDERER_HOST_ALLOCATION_FAILURE when a host allocation failed.
 */
static int pushInStringArray(StringArray* stringArray, const char* string)
{
	char** grown = NULL;
	char* copy = NULL;
	size_t stringLength = 0;

	if(NULL == stringArray || NULL == string)
		return RENDERER_HOST_ALLOCATION_FAILURE;

	stringLength = strlen(string);
	copy = (char*)malloc((stringLength + 1) * sizeof(char));
	if(NULL == copy)
	{
		fprintf(stderr, "pushInStringArray: malloc failed for string copy\n");
		return RENDERER_HOST_ALLOCATION_FAILURE;
	}
	strcpy(copy, string);
	copy[stringLength] = '\0';

	grown = (char**)realloc(stringArray->strings, (size_t)(stringArray->count + 1) * sizeof(char*));
	if(NULL == grown)
	{
		fprintf(stderr, "pushInStringArray: realloc failed\n");
		free(copy);
		return RENDERER_HOST_ALLOCATION_FAILURE;
	}
	stringArray->strings = grown;
	stringArray->strings[stringArray->count] = copy;
	stringArray->count++;
	return 0;
}

/**
 * @brief	Free all strings and the pointer table of a StringArray.
 *
 * @par Français
 *		Libère toutes les chaînes et le tableau de pointeurs d'un StringArray.
 *
 * @param[in,out]	stringArray	Array to clear; count set to 0.
 */
static void freeStringArray(StringArray* stringArray)
{
	if(NULL == stringArray)
		return;
	int i=0;
	for(i=0; i < stringArray->count; i++)
	{
		free(stringArray->strings[i]);
	}
	free(stringArray->strings);
	stringArray->count = 0;
}



/**
 * @brief	Point instance create-info at createInfoExtensions strings.
 *
 * @par Français
 *		Fait pointer le create-info d'instance vers createInfoExtensions.
 *
 * @param[in,out]	instanceCreateInfo	Create info to fill.
 * @param[in]	vulkanDatas	Source of extension list.
 */
static void initVkInstanceCreateInfoExtensions(VkInstanceCreateInfo *instanceCreateInfo, VulkanDatas *vulkanDatas)
{
	if(NULL == vulkanDatas || NULL == vulkanDatas->createInfoExtensions.strings || 0 == vulkanDatas->createInfoExtensions.count)
		return;



	if (vulkanDatas->createInfoExtensions.count < 0)
		return;
	instanceCreateInfo->enabledExtensionCount = (uint32_t)vulkanDatas->createInfoExtensions.count;
	instanceCreateInfo->ppEnabledExtensionNames = (const char * const*)vulkanDatas->createInfoExtensions.strings;
}

/**
 * @brief	Point instance create-info at validationLayers strings.
 *
 * @par Français
 *		Fait pointer le create-info d'instance vers validationLayers.
 *
 * @param[in,out]	instanceCreateInfo	Create info to fill.
 * @param[in]	vulkanDatas	Source of layer list.
 */
static void initVkInstanceCreateInfoValidationLayers(VkInstanceCreateInfo *instanceCreateInfo, VulkanDatas *vulkanDatas)
{
	if(NULL == vulkanDatas || NULL == vulkanDatas->validationLayers.strings || 0 == vulkanDatas->validationLayers.count)
		return;

	if (vulkanDatas->validationLayers.count < 0)
		return;
	instanceCreateInfo->enabledLayerCount = (uint32_t)vulkanDatas->validationLayers.count;
	instanceCreateInfo->ppEnabledLayerNames = (const char * const*)vulkanDatas->validationLayers.strings;
}

/**
 * @brief	Build a default VkApplicationInfo for Abyssal / Simple Triangle.
 *
 * @par Français
 *		Construit un VkApplicationInfo par défaut pour Abyssal / Simple Triangle.
 *
 * @param[in]	apiVersion	Negotiated instance version (vkr_negotiateInstanceVersion).
 *
 * @return	Filled VkApplicationInfo.
 */
static VkApplicationInfo _initVkApplicationInfo(uint32_t apiVersion)
{
	VkApplicationInfo applicationInfo = {};
	applicationInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	applicationInfo.pNext = NULL;
	applicationInfo.pApplicationName = "Simple Triangle";
	applicationInfo.applicationVersion = VK_MAKE_API_VERSION(0, 1, 0, 0);
	applicationInfo.pEngineName = "Abyssal Engine";
	applicationInfo.engineVersion = VK_MAKE_API_VERSION(0, 1, 0, 0);
	applicationInfo.apiVersion = apiVersion;
	return applicationInfo;
}

/**
 * @brief	Public wrapper that returns _initVkApplicationInfo().
 *
 * @par Français
 *		Enveloppe publique qui renvoie _initVkApplicationInfo().
 *
 * @return	Filled VkApplicationInfo.
 */
static VkApplicationInfo createVkApplicationInfo(uint32_t apiVersion)
{
	return _initVkApplicationInfo(apiVersion);
}

/**
 * @brief	Instance apiVersion to request: min(loader version, 1.1), 0 when the
 *		loader is below Vulkan 1.1 (design A.7).
 *
 * @details	vkEnumerateInstanceVersion is a 1.1 loader entry point: it is
 *		looked up with vkGetInstanceProcAddr, its absence means a 1.0 loader.
 *
 * @par Français
 *		apiVersion à demander pour l'instance ; 0 si le loader est sous 1.1.
 */
uint32_t vkr_negotiateInstanceVersion(void)
{
	uint32_t loaderVersion = VK_API_VERSION_1_0;
	PFN_vkEnumerateInstanceVersion enumerateInstanceVersion =
		(PFN_vkEnumerateInstanceVersion)vkGetInstanceProcAddr(VK_NULL_HANDLE, "vkEnumerateInstanceVersion");
	if(NULL != enumerateInstanceVersion && VK_SUCCESS != enumerateInstanceVersion(&loaderVersion))
		loaderVersion = VK_API_VERSION_1_0;
	uint32_t request = vulkan_version_instance_request(loaderVersion);
	if(0 == request)
		fprintf(stderr, "Vulkan loader %u.%u is below 1.1: Vulkan 1.1 is required.\n",
		        VK_API_VERSION_MAJOR(loaderVersion), VK_API_VERSION_MINOR(loaderVersion));
	return request;
}

/**
 * @brief	Build a bare VkInstanceCreateInfo referencing applicationInfo.
 *
 * @par Français
 *		Construit un VkInstanceCreateInfo minimal référençant applicationInfo.
 *
 * @param[in]	applicationInfo	Application info pointer stored in create info.
 *
 * @return	VkInstanceCreateInfo with extensions/layers left empty.
 */
static VkInstanceCreateInfo _initVkInstanceCreateInfo(const VkApplicationInfo *applicationInfo)
{
	VkInstanceCreateInfo instanceCreateInfo = {};
	instanceCreateInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
	instanceCreateInfo.pNext = NULL;
	instanceCreateInfo.flags = 0;
	instanceCreateInfo.pApplicationInfo = applicationInfo;
	instanceCreateInfo.enabledExtensionCount = 0;
	instanceCreateInfo.ppEnabledExtensionNames = NULL;
	instanceCreateInfo.enabledLayerCount = 0;
	instanceCreateInfo.ppEnabledLayerNames = NULL;
	return instanceCreateInfo;
}

/**
 * @brief	Build instance create-info with extensions and validation layers.
 *
 * @par Français
 *		Construit le create-info d'instance avec extensions et couches.
 *
 * @param[in]	vulkanDatas	Provides applicationInfo and string lists.
 *
 * @return	Fully populated VkInstanceCreateInfo.
 */
static VkInstanceCreateInfo createVkInstanceCreateInfo(VulkanDatas *vulkanDatas)
{
	VkInstanceCreateInfo vkInstanceCreateInfo = _initVkInstanceCreateInfo(&(vulkanDatas->applicationInfo));
	initVkInstanceCreateInfoExtensions(&vkInstanceCreateInfo, vulkanDatas);
	initVkInstanceCreateInfoValidationLayers(&vkInstanceCreateInfo, vulkanDatas);
	return vkInstanceCreateInfo;
}

/**
 * @brief	Build debug-report callback create-info (errors and warnings).
 *
 * @par Français
 *		Construit le create-info du callback de debug (erreurs et warnings).
 *
 * @return	VkDebugReportCallbackCreateInfoEXT using debugCallback.
 */
static VkDebugReportCallbackCreateInfoEXT initVkDebugReportCallbackCreateInfoEXT()
{
	VkDebugReportCallbackCreateInfoEXT debugReportCallbackCreateInfo = {};
	debugReportCallbackCreateInfo.sType = VK_STRUCTURE_TYPE_DEBUG_REPORT_CALLBACK_CREATE_INFO_EXT;
	debugReportCallbackCreateInfo.pNext = NULL;
	debugReportCallbackCreateInfo.flags = VK_DEBUG_REPORT_ERROR_BIT_EXT | VK_DEBUG_REPORT_WARNING_BIT_EXT;
	debugReportCallbackCreateInfo.pfnCallback = debugCallback;
	debugReportCallbackCreateInfo.pUserData = NULL;
	return debugReportCallbackCreateInfo;
}

/**
 * @brief	Wrapper around initVkDebugReportCallbackCreateInfoEXT().
 *
 * @par Français
 *		Enveloppe autour de initVkDebugReportCallbackCreateInfoEXT().
 *
 * @return	Filled debug-report create-info.
 */
static VkDebugReportCallbackCreateInfoEXT createVkDebugReportCallbackCreateInfoEXT()
{
	return initVkDebugReportCallbackCreateInfoEXT();
}

/** The one feature settings.debug = ABYSSAL_ENGINE_DEBUG_SYNC enables / la fonctionnalité activée. */
static const VkValidationFeatureEnableEXT k_syncValidation[1] = { VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT };
/** Layer setting of the same mode: without it the synchronization validation ignores the buffers and images
 *  shaders access through descriptors (layer default); the heuristic reads them from the SPIR-V.
 *  Réglage de la couche : sans lui, les accès des shaders via les descripteurs sont ignorés. */
static const VkBool32 k_layerTrue = VK_TRUE;
static const VkLayerSettingEXT k_syncSettings[1] = {
	{ "VK_LAYER_KHRONOS_validation", "syncval_shader_accesses_heuristic", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1, &k_layerTrue }
};

/**
 * @brief	1 when the Khronos validation layer provides the instance extension name.
 *
 * @par Français
 *		1 quand la couche de validation Khronos fournit l'extension d'instance name.
 */
static int validationLayerHasExtension(const char* name)
{
	uint32_t count = 0;
	uint32_t i = 0;
	int found = 0;
	if(VK_SUCCESS != vkEnumerateInstanceExtensionProperties("VK_LAYER_KHRONOS_validation", &count, NULL) || 0u == count)
		return 0;
	VkExtensionProperties* properties = (VkExtensionProperties*)calloc(count, sizeof(VkExtensionProperties));
	if(NULL == properties)
		return 0;
	if(VK_SUCCESS == vkEnumerateInstanceExtensionProperties("VK_LAYER_KHRONOS_validation", &count, properties))
	{
		for(i = 0; i < count; i++)
			found |= (0 == strcmp(name, properties[i].extensionName));
	}
	free(properties);
	return found;
}

/**
 * @brief	Request the synchronization validation of the layer (settings.debug =
 *		ABYSSAL_ENGINE_DEBUG_SYNC): VK_EXT_validation_features + a
 *		VkValidationFeaturesEXT chained to the instance create info, and,
 *		when the layer has VK_EXT_layer_settings, its shader-access
 *		heuristic (descriptor accesses). A layer without
 *		VK_EXT_validation_features is a warning (core validation only).
 *
 * @par Français
 *		Demande la validation de synchronisation de la couche (+ l'heuristique
 *		des accès shader si VK_EXT_layer_settings) ; sans l'extension,
 *		avertissement (validation de base seulement).
 */
static int requestSyncValidation(VulkanDatas *vulkanDatas)
{
	if(!validationLayerHasExtension(VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME))
	{
		fprintf(stderr, "Warning: debug=2 but the validation layer has no VK_EXT_validation_features: no synchronization validation.\n");
		return 0;
	}
	if(0 != pushInStringArray(&(vulkanDatas->createInfoExtensions), VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME))
		return RENDERER_HOST_ALLOCATION_FAILURE;
	memset(&(vulkanDatas->validationFeatures), 0, sizeof(vulkanDatas->validationFeatures));
	vulkanDatas->validationFeatures.sType = VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT;
	vulkanDatas->validationFeatures.enabledValidationFeatureCount = 1;
	vulkanDatas->validationFeatures.pEnabledValidationFeatures = k_syncValidation;
	vulkanDatas->syncValidation = true;
	if(!validationLayerHasExtension(VK_EXT_LAYER_SETTINGS_EXTENSION_NAME))
	{
		fprintf(stderr, "Warning: debug=2 but the validation layer has no VK_EXT_layer_settings: shader descriptor accesses not validated.\n");
		return 0;
	}
	if(0 != pushInStringArray(&(vulkanDatas->createInfoExtensions), VK_EXT_LAYER_SETTINGS_EXTENSION_NAME))
		return RENDERER_HOST_ALLOCATION_FAILURE;
	memset(&(vulkanDatas->layerSettings), 0, sizeof(vulkanDatas->layerSettings));
	vulkanDatas->layerSettings.sType = VK_STRUCTURE_TYPE_LAYER_SETTINGS_CREATE_INFO_EXT;
	vulkanDatas->layerSettings.settingCount = 1;
	vulkanDatas->layerSettings.pSettings = k_syncSettings;
	vulkanDatas->validationFeatures.pNext = &(vulkanDatas->layerSettings);
	vulkanDatas->syncShaderAccesses = true;
	return 0;
}

/**
 * @brief	Populate extension/layer lists and instance-related create infos.
 *
 * @details Instance extensions = the surface extensions given by the host
 *		(abyssal_engine_host.vk_instance_extensions, as required by the
 *		window system of the platform) + VK_EXT_debug_report when
 *		validation is on. Validation is requested by settings.debug; a missing
 *		Khronos layer is a warning (validation disabled), not a failure.
 *
 * @par Français
 *		Extensions d'instance = extensions de surface fournies par l'hôte (+
 *		debug report si validation). La validation suit settings.debug ; une
 *		couche absente donne un avertissement, pas un échec.
 *
 * @param[in,out]	vulkanDatas	Vulkan state to initialize.
 * @param[in]	host	Host table (extension names), may be NULL (no extension).
 * @param[in]	debug	settings.debug (ABYSSAL_ENGINE_DEBUG_SYNC: + synchronization validation).
 * @param[in]	apiVersion	Negotiated instance version.
 *
 * @return	0 on success; RENDERER_HOST_ALLOCATION_FAILURE (lists partially filled: release
 *		them with vkr_destroyVulkanDatas).
 */
int vkr_initVulkanDatas(VulkanDatas *vulkanDatas, const abyssal_engine_host *host, int debug, uint32_t apiVersion)
{
	uint32_t i = 0;
	// Every list append is checked: on failure the caller releases the partial lists (vkr_destroyVulkanDatas)
	// Chaque ajout est vérifié : en cas d'échec l'appelant libère les listes partielles
	if(NULL != host && NULL != host->vk_instance_extensions)
	{
		for(i = 0; i < host->vk_instance_extension_count; i++)
		{
			if(0 != pushInStringArray(&(vulkanDatas->createInfoExtensions), host->vk_instance_extensions[i]))
				return RENDERER_HOST_ALLOCATION_FAILURE;
		}
	}
	vulkanDatas->enableValidationLayers = false;
	vulkanDatas->syncValidation = false;
	vulkanDatas->syncShaderAccesses = false;
	if(debug)
	{
		if(0 != pushInStringArray(&(vulkanDatas->validationLayers), "VK_LAYER_KHRONOS_validation"))
			return RENDERER_HOST_ALLOCATION_FAILURE;
		if(checkValidationLayerSupport(vulkanDatas))
		{
			vulkanDatas->enableValidationLayers = true;
			if(0 != pushInStringArray(&(vulkanDatas->createInfoExtensions), VK_EXT_DEBUG_REPORT_EXTENSION_NAME))
				return RENDERER_HOST_ALLOCATION_FAILURE;
			if(debug >= ABYSSAL_ENGINE_DEBUG_SYNC && 0 != requestSyncValidation(vulkanDatas))
				return RENDERER_HOST_ALLOCATION_FAILURE;
		}
		else
		{
			fprintf(stderr, "Warning: debug=1 but VK_LAYER_KHRONOS_validation is not installed: validation disabled.\n");
			freeStringArray(&(vulkanDatas->validationLayers));
			vulkanDatas->validationLayers.strings = NULL;
		}
	}
	// The only required device extension (no temporary array) / seule extension de device requise
	if(0 != pushInStringArray(&(vulkanDatas->deviceExtensions), VK_KHR_SWAPCHAIN_EXTENSION_NAME))
		return RENDERER_HOST_ALLOCATION_FAILURE;
	vulkanDatas->applicationInfo = createVkApplicationInfo(apiVersion);
	vulkanDatas->instanceCreateInfo = createVkInstanceCreateInfo(vulkanDatas);
	if(vulkanDatas->syncValidation)
		vulkanDatas->instanceCreateInfo.pNext = &(vulkanDatas->validationFeatures); // lives as long as vulkanDatas
	vulkanDatas->debugReportCallbackCreateInfo = createVkDebugReportCallbackCreateInfoEXT();
	return 0;
}

/* ------------------------------------------------------------------ */
/* Debug callback (EN / FR)                                           */
/* ------------------------------------------------------------------ */

/**
 * @brief	Destroy a debug-report callback via instance proc address.
 *
 * @par Français
 *		Détruit un callback de debug via l'adresse de procédure d'instance.
 *
 * @todo Move to vulkan_utils (existing TODO in source).
 *
 * @param[in]	instance	Vulkan instance.
 * @param[in]	callback	Callback handle to destroy.
 * @param[in]	pAllocator	Optional allocator (may be NULL).
 */
void vkr_DestroyDebugReportCallbackEXT(VkInstance instance, VkDebugReportCallbackEXT callback, const VkAllocationCallbacks* pAllocator)
{
	PFN_vkDestroyDebugReportCallbackEXT func = (PFN_vkDestroyDebugReportCallbackEXT) vkGetInstanceProcAddr(instance, "vkDestroyDebugReportCallbackEXT");
	if(func != NULL)
	{
		func(instance, callback, pAllocator);
	}
}

/**
 * @brief	Allocate and register the EXT debug-report callback if validation is on.
 *
 * @par Français
 *		Alloue et enregistre le callback EXT de debug si la validation est active.
 *
 * @param[in,out]	vulkanDatas	Receives debugReportCallback allocation.
 *
 * @return	0 on success or when validation off; RENDERER_DEBUG_CALLBACK_FAILURE on
 *		CreateDebugReportCallbackEXT failure.
 */
int vkr_setupDebugCallback(VulkanDatas* vulkanDatas)
{
	if(!vulkanDatas->enableValidationLayers)
		return 0;
	vulkanDatas->debugReportCallback = (VkDebugReportCallbackEXT*)malloc(sizeof(VkDebugReportCallbackEXT));
	if(NULL == vulkanDatas->debugReportCallback)
	{
		fprintf(stderr, "out of host memory for the debug callback handle!\n");
		return RENDERER_HOST_ALLOCATION_FAILURE;
	}

	if(CreateDebugReportCallbackEXT(vulkanDatas->instance, &(vulkanDatas->debugReportCallbackCreateInfo), NULL, vulkanDatas->debugReportCallback) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to set up debug callback!\n");
		return RENDERER_DEBUG_CALLBACK_FAILURE;
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* renderer.h entry points (EN / FR)                                  */
/* ------------------------------------------------------------------ */

/**
 * @brief	Free extension/layer StringArrays inside VulkanDatas.
 */
void vkr_destroyVulkanDatas(VulkanDatas *vulkanDatas)
{
	if(NULL == vulkanDatas)
		return;
	freeStringArray(&(vulkanDatas->createInfoExtensions));
	freeStringArray(&(vulkanDatas->validationLayers));
	freeStringArray(&(vulkanDatas->deviceExtensions));
	vulkanDatas->createInfoExtensions.strings = NULL;
	vulkanDatas->validationLayers.strings = NULL;
	vulkanDatas->deviceExtensions.strings = NULL;
}

AbyssalReturnInfo renderer_list_gpus(abyssal_engine_gpu* gpus, size_t stride, uint32_t gpu_bytes, size_t capacity,
                                     size_t* count)
{
	*count = 0;
	const uint32_t apiVersion = vkr_negotiateInstanceVersion();
	if(0 == apiVersion)
		return CREATE_RETURN_INFO(GRAPHICS_VULKAN_VERSION_EXCEPTION);
	VkApplicationInfo applicationInfo = createVkApplicationInfo(apiVersion);
	VkInstanceCreateInfo instanceCreateInfo = _initVkInstanceCreateInfo(&applicationInfo);
	VkInstance instance = VK_NULL_HANDLE;
	VkResult result = vkCreateInstance(&instanceCreateInfo, NULL, &instance);
	if(VK_SUCCESS != result)
	{
		fprintf(stderr, "VULKAN ERROR(%i): %s\n", result, vkuGetResultSignification(result));
		return CREATE_RETURN_INFO(GRAPHICS_INIT_EXCEPTION);
	}

	uint32_t total = 0;
	VkPhysicalDevice* devices = NULL;
	result = vkEnumeratePhysicalDevices(instance, &total, NULL);
	if(VK_SUCCESS == result && 0 < total)
	{
		devices = (VkPhysicalDevice*)malloc(total * sizeof(VkPhysicalDevice));
		if(NULL == devices)
			result = VK_ERROR_OUT_OF_HOST_MEMORY;
		else
			result = vkEnumeratePhysicalDevices(instance, &total, devices);
	}
	if(VK_SUCCESS != result && VK_INCOMPLETE != result)
	{
		fprintf(stderr, "VULKAN ERROR(%i): %s\n", result, vkuGetResultSignification(result));
		free(devices);
		vkDestroyInstance(instance, NULL);
		return CREATE_RETURN_INFO(GRAPHICS_INIT_EXCEPTION);
	}

	uint32_t i = 0;
	// The caller's stride and the negotiated prefix (API v16) / pas de l'appelant et préfixe négocié
	for(i = 0; i < total && i < capacity; i++)
	{
		VkPhysicalDeviceProperties properties;
		abyssal_engine_gpu gpu;
		memset(&gpu, 0, sizeof(gpu));
		vkGetPhysicalDeviceProperties(devices[i], &properties);
		gpu.vendor_id = properties.vendorID;
		gpu.device_id = properties.deviceID;
		snprintf(gpu.name, sizeof(gpu.name), "%s", properties.deviceName);
		memcpy((char*)gpus + (size_t)i * stride, &gpu, gpu_bytes);
	}
	*count = total;

	free(devices);
	vkDestroyInstance(instance, NULL);
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}
