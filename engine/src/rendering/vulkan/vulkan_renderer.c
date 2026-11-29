/**
 * @file    vulkan_renderer.c
 * @brief   Vulkan graphic engine implementation (instance through draw).
 *
 * @details Implements the Abyssal graphic subsystem as a vulkan-tutorial-style
 *          setup: instance and validation layers, debug callback, physical
 *          device selection, logical device and queues, swapchain, image
 *          views, render pass, graphics pipeline, framebuffers, command
 *          pool/buffers, semaphores, and drawFrame. Lifecycle hooks
 *          (preInitialize, initialize, run, shutdown, clean) are wired by
 *          abyssalGraphicEngineCreation into AbyssalGraphicEngine.
 *
 * @par Français
 *          Implémentation du moteur graphique Vulkan. Suit une séquence de
 *          type vulkan-tutorial : instance et couches de validation, callback
 *          de debug, choix du GPU, device logique et files, swapchain, vues
 *          d'images, render pass, pipeline, framebuffers, pool/tampons de
 *          commandes, sémaphores et drawFrame. Les hooks de cycle de vie sont
 *          reliés par abyssalGraphicEngineCreation.
 *
 * @note    Abyssal Engine
 */
#include <stdio.h>
#include <stdlib.h>

#include "rendering/vulkan/vulkan_renderer.h"
#include "rendering/description/graphics_pipeline_description.h"
#include "rendering/vulkan/vulkan_binding.h"
#include "rendering/vulkan/vulkan_buffer.h"
#include "rendering/vulkan/vulkan_texture.h"
#include "rendering/vulkan/vulkan_shader.h"
#include "rendering/vulkan/vulkan_version.h"

/* VkSurfaceKHR travels as uint64_t through abyssal_engine_host (engine.h has no vulkan.h). */
_Static_assert(sizeof(VkSurfaceKHR) <= sizeof(uint64_t), "VkSurfaceKHR must fit in uint64_t");

/** Step code: no device reaches Vulkan 1.1 (pickPhysicalDevice) -> GRAPHICS_VULKAN_VERSION_EXCEPTION. */
#define RENDERER_VULKAN_VERSION_FAILURE 26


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
	uint32_t layerCount;
	vkEnumerateInstanceLayerProperties(&layerCount, NULL);

	uint32_t layerPropertiesCount;
	VkLayerProperties *layerProperties;
	vkuGetInstanceLayerProperties(&layerPropertiesCount, &layerProperties);

	int i = 0;
	uint32_t j = 0;
	for(i = 0; i < vulkanDatas->validationLayers.count; i++)
	{
		bool layerFound = false;
		for(j = 0; j < layerPropertiesCount; j++)
		{
			if(strcmp(vulkanDatas->validationLayers.strings[i], layerProperties[j].layerName) == 0)
			{
				layerFound = true;
				break;
			}
		}

		if(!layerFound)
		{
			return false;
		}
	}

	return true;
}

/**
 * @brief	Create the Vulkan instance from instanceCreateInfo.
 *
 * @par Français
 *		Crée l'instance Vulkan à partir de instanceCreateInfo.
 *
 * @warning Return codes are bare ints, not AbyssalReturnInfo.
 *
 * @param[in,out]	vulkanDatas	Holds create info and receives instance handle.
 *
 * @return	0 on success; 4 if layers missing; 5 if vkCreateInstance fails.
 */
static int createInstance(VulkanDatas *vulkanDatas)
{
	VkInstance *instance = &(vulkanDatas->instance);
	if(vkCreateInstance(&(vulkanDatas->instanceCreateInfo), NULL, instance) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to create instance!\n");
		return 5;
	}
	return 0;
}

/**
 * @brief	Allocate required device extension names (swapchain).
 *
 * @par Français
 *		Alloue les noms d'extensions de périphérique requis (swapchain).
 *
 * @note Local variable is misnamed requiredValidationLayers.
 *
 * @return	Owned NULL-terminated char** containing VK_KHR_swapchain.
 */
static char** getRequiredDeviceExtensions()
{
	char** requiredValidationLayers = (char**)malloc(2*sizeof(char*));
	requiredValidationLayers[0] = (char*)malloc(sizeof(VK_KHR_SWAPCHAIN_EXTENSION_NAME)*sizeof(char));
	strcpy(requiredValidationLayers[0], VK_KHR_SWAPCHAIN_EXTENSION_NAME);
	requiredValidationLayers[1] = NULL;
	return requiredValidationLayers;
}

/**
 * @brief	Free a NULL-terminated owned string array from the getRequired* helpers.
 *
 * @par Français
 *		Libère un tableau de chaînes possédé terminé par NULL des helpers getRequired*.
 *
 * @param[in]	requiredValidationLayers	Array to free; NULL is a no-op.
 */
static void freeRequiredStringArray(char** requiredValidationLayers)
{
	if(NULL == requiredValidationLayers)
		return;

	int i=0;
	for(i=0; NULL != requiredValidationLayers[i]; i++)
	{
		free(requiredValidationLayers[i]);
	}
	free(requiredValidationLayers);
}

/**
 * @brief	Append a copy of string to a StringArray (grows with realloc).
 *
 * @par Français
 *		Ajoute une copie de string à un StringArray (croît via realloc).
 *
 * @param[in,out]	stringArray	Target array.
 * @param[in]	string	NUL-terminated string to copy.
 */
static void pushInStringArray(StringArray* stringArray, const char* string)
{
	char** grown = NULL;
	char* copy = NULL;
	size_t stringLength = 0;

	if(NULL == stringArray || NULL == string)
		return;

	stringLength = strlen(string);
	copy = (char*)malloc((stringLength + 1) * sizeof(char));
	if(NULL == copy)
	{
		fprintf(stderr, "pushInStringArray: malloc failed for string copy\n");
		return;
	}
	strcpy(copy, string);
	copy[stringLength] = '\0';

	grown = (char**)realloc(stringArray->strings, (size_t)(stringArray->count + 1) * sizeof(char*));
	if(NULL == grown)
	{
		fprintf(stderr, "pushInStringArray: realloc failed\n");
		free(copy);
		return;
	}
	stringArray->strings = grown;
	stringArray->strings[stringArray->count] = copy;
	stringArray->count++;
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
 * @brief	Fill a StringArray from a getRequired*-style callback then free it.
 *
 * @par Français
 *		Remplit un StringArray depuis un callback style getRequired* puis le libère.
 *
 * @param[out]	stringArray	Destination array (starts empty).
 * @param[in]	callback	Returns owned NULL-terminated char**.
 */
static void initStringArray(StringArray* stringArray, char** (*callback)())
{
	if(NULL == stringArray || NULL == callback)
		return;
	char** requiredDeviceExtensions = (*callback)();
	if(NULL == requiredDeviceExtensions)
	{
		stringArray->count=0;
		stringArray->strings=NULL;
		return;
	}

	int i=0;
	for(i=0; NULL != requiredDeviceExtensions[i]; i++)
	{
		pushInStringArray(stringArray, requiredDeviceExtensions[i]);
	}
	freeRequiredStringArray(requiredDeviceExtensions);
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



	instanceCreateInfo->enabledExtensionCount = vulkanDatas->createInfoExtensions.count;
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

	instanceCreateInfo->enabledLayerCount = vulkanDatas->validationLayers.count;
	instanceCreateInfo->ppEnabledLayerNames = (const char * const*)vulkanDatas->validationLayers.strings;
}

/**
 * @brief	Build a default VkApplicationInfo for Abyssal / Simple Triangle.
 *
 * @par Français
 *		Construit un VkApplicationInfo par défaut pour Abyssal / Simple Triangle.
 *
 * @param[in]	apiVersion	Negotiated instance version (negotiateInstanceVersion).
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
static uint32_t negotiateInstanceVersion(void)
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
static void requestSyncValidation(VulkanDatas *vulkanDatas)
{
	if(!validationLayerHasExtension(VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME))
	{
		fprintf(stderr, "Warning: debug=2 but the validation layer has no VK_EXT_validation_features: no synchronization validation.\n");
		return;
	}
	pushInStringArray(&(vulkanDatas->createInfoExtensions), VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME);
	memset(&(vulkanDatas->validationFeatures), 0, sizeof(vulkanDatas->validationFeatures));
	vulkanDatas->validationFeatures.sType = VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT;
	vulkanDatas->validationFeatures.enabledValidationFeatureCount = 1;
	vulkanDatas->validationFeatures.pEnabledValidationFeatures = k_syncValidation;
	vulkanDatas->syncValidation = true;
	if(!validationLayerHasExtension(VK_EXT_LAYER_SETTINGS_EXTENSION_NAME))
	{
		fprintf(stderr, "Warning: debug=2 but the validation layer has no VK_EXT_layer_settings: shader descriptor accesses not validated.\n");
		return;
	}
	pushInStringArray(&(vulkanDatas->createInfoExtensions), VK_EXT_LAYER_SETTINGS_EXTENSION_NAME);
	memset(&(vulkanDatas->layerSettings), 0, sizeof(vulkanDatas->layerSettings));
	vulkanDatas->layerSettings.sType = VK_STRUCTURE_TYPE_LAYER_SETTINGS_CREATE_INFO_EXT;
	vulkanDatas->layerSettings.settingCount = 1;
	vulkanDatas->layerSettings.pSettings = k_syncSettings;
	vulkanDatas->validationFeatures.pNext = &(vulkanDatas->layerSettings);
	vulkanDatas->syncShaderAccesses = true;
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
 */
static void _initVulkanDatas(VulkanDatas *vulkanDatas, const abyssal_engine_host *host, int debug, uint32_t apiVersion)
{
	uint32_t i = 0;
	if(NULL != host && NULL != host->vk_instance_extensions)
	{
		for(i = 0; i < host->vk_instance_extension_count; i++)
			pushInStringArray(&(vulkanDatas->createInfoExtensions), host->vk_instance_extensions[i]);
	}
	vulkanDatas->enableValidationLayers = false;
	vulkanDatas->syncValidation = false;
	vulkanDatas->syncShaderAccesses = false;
	if(debug)
	{
		pushInStringArray(&(vulkanDatas->validationLayers), "VK_LAYER_KHRONOS_validation");
		if(checkValidationLayerSupport(vulkanDatas))
		{
			vulkanDatas->enableValidationLayers = true;
			pushInStringArray(&(vulkanDatas->createInfoExtensions), VK_EXT_DEBUG_REPORT_EXTENSION_NAME);
			if(debug >= ABYSSAL_ENGINE_DEBUG_SYNC)
				requestSyncValidation(vulkanDatas);
		}
		else
		{
			fprintf(stderr, "Warning: debug=1 but VK_LAYER_KHRONOS_validation is not installed: validation disabled.\n");
			freeStringArray(&(vulkanDatas->validationLayers));
			vulkanDatas->validationLayers.strings = NULL;
		}
	}
	initStringArray(&(vulkanDatas->deviceExtensions), &getRequiredDeviceExtensions);
	vulkanDatas->applicationInfo = createVkApplicationInfo(apiVersion);
	vulkanDatas->instanceCreateInfo = createVkInstanceCreateInfo(vulkanDatas);
	if(vulkanDatas->syncValidation)
		vulkanDatas->instanceCreateInfo.pNext = &(vulkanDatas->validationFeatures); // lives as long as vulkanDatas
	vulkanDatas->debugReportCallbackCreateInfo = createVkDebugReportCallbackCreateInfoEXT();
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
static void DestroyDebugReportCallbackEXT(VkInstance instance, VkDebugReportCallbackEXT callback, const VkAllocationCallbacks* pAllocator)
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
 * @return	0 on success or when validation off; 6 on CreateDebugReportCallbackEXT failure.
 */
static int setupDebugCallback(VulkanDatas* vulkanDatas)
{
	if(!vulkanDatas->enableValidationLayers)
		return 0;
	vulkanDatas->debugReportCallback = (VkDebugReportCallbackEXT*)malloc(sizeof(VkDebugReportCallbackEXT));

	if(CreateDebugReportCallbackEXT(vulkanDatas->instance, &(vulkanDatas->debugReportCallbackCreateInfo), NULL, vulkanDatas->debugReportCallback) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to set up debug callback!\n");
		return 6;
	}
	return 0;
}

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
 * @param[out]	queueFamilyProperties	Receives owned array (caller frees).
 */
static void vkuGetPhysicalDeviceQueueFamilyProperties(const VkPhysicalDevice device, uint32_t* queueFamilyPropertiesCount, VkQueueFamilyProperties** queueFamilyProperties)
{
	vkGetPhysicalDeviceQueueFamilyProperties(device, queueFamilyPropertiesCount, NULL);

	*queueFamilyProperties = (VkQueueFamilyProperties*) malloc((*queueFamilyPropertiesCount) * sizeof(VkQueueFamilyProperties));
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
	QueueFamilyIndices indices = {-1, -1};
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

	*surfaceFormats = (VkSurfaceFormatKHR*) malloc((*surfaceFormatsCount) * sizeof(VkSurfaceFormatKHR));
	result = vkGetPhysicalDeviceSurfaceFormatsKHR(device, surface, surfaceFormatsCount, *surfaceFormats);
	if(result != VK_SUCCESS)
		free(*surfaceFormats);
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

	*presentModes = (VkPresentModeKHR*) malloc((*presentModesCount) * sizeof(VkPresentModeKHR));
	result = vkGetPhysicalDeviceSurfacePresentModesKHR(device, surface, presentModesCount, *presentModes);
	if(result != VK_SUCCESS)
		free(*presentModes);
	return result;
}

/**
 * @brief	Query surface capabilities, formats and present modes for a device.
 *
 * @par Français
 *		Interroge capacités, formats et modes de présentation pour un device.
 *
 * @warning On enumerate failure still returns partially filled struct (//TO CHANGE).
 *
 * @param[in]	device	Physical device.
 * @param[in]	vulkanDatas	Provides surface.
 *
 * @return	SwapChainSupportDetails; caller must destroySwapChainSupportDetails.
 */
static SwapChainSupportDetails initSwapChainSupportDetails(VkPhysicalDevice device, VulkanDatas* vulkanDatas)
{
	SwapChainSupportDetails swapChainSupportDetails;

	vkGetPhysicalDeviceSurfaceCapabilitiesKHR(device, vulkanDatas->surface, &swapChainSupportDetails.capabilities);

	if(VK_SUCCESS != vkuEnumeratePhysicalDeviceSurfaceFormatsKHR(device, vulkanDatas->surface, &(swapChainSupportDetails.surfaceFormatsCount), &(swapChainSupportDetails.surfaceFormats)))
	{
		fprintf(stderr, "failed to enumerate physical device surface formats!");
		return swapChainSupportDetails; //TO CHANGE
	}


	if(VK_SUCCESS != vkuEnumeratePhysicalDeviceSurfacePresentModesKHR(device, vulkanDatas->surface, &(swapChainSupportDetails.presentModesCount), &(swapChainSupportDetails.presentModes)))
	{
		fprintf(stderr, "failed to enumerate physical device surface present modes!");
		return swapChainSupportDetails; //TO CHANGE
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
static void destroySwapChainSupportDetails(SwapChainSupportDetails* swapChainSupportDetails)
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
		SwapChainSupportDetails swapChainSupportDetails = initSwapChainSupportDetails(device, vulkanDatas);
		swapChainAdequate = (swapChainSupportDetails.presentModesCount > 0 &&
				NULL != swapChainSupportDetails.presentModes &&
				swapChainSupportDetails.surfaceFormatsCount > 0 && NULL != swapChainSupportDetails.surfaceFormats);
		destroySwapChainSupportDetails(&swapChainSupportDetails);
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
	vulkanDatas->pickedPhysicalDevice = -1;
	if(VK_SUCCESS != vkuGetPhysicalDevices(&(vulkanDatas->instance), &(vulkanDatas->physicalDevicesCount), &(vulkanDatas->physicalDevices)))
	{
		fprintf(stderr, "failed to get physical devices!\n");
		return 8;
	}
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

	deviceCreateInfo->enabledExtensionCount = vulkanDatas->deviceExtensions.count;
	deviceCreateInfo->ppEnabledExtensionNames = (const char * const*)vulkanDatas->deviceExtensions.strings;
}



/**
 * @brief	Append newValue to a unique uint32_t set (malloc/realloc).
 *
 * @par Français
 *		Ajoute newValue à un ensemble unique de uint32_t (malloc/realloc).
 *
 * @warning Condition `newValue == *array[i]` parses as `*(array[i])` not `(*array)[i]`.
 *
 * @param[in,out]	array	Pointer to array pointer (may be uninitialized on first insert).
 * @param[in,out]	currentArraySize	In/out element count.
 * @param[in]	newValue	Value to insert if absent.
 *
 * @return	Possibly reallocated array pointer.
 */
static uint32_t* pushBackSet(uint32_t** array, uint32_t* currentArraySize, uint32_t newValue)
{
	uint32_t* result = NULL;
	if(NULL == array || NULL == *array || 0 == *currentArraySize)
	{
		*currentArraySize = 0;
		result = (uint32_t*)malloc(((*currentArraySize)+1)*sizeof(uint32_t));
		result[*currentArraySize] = newValue;
		(*currentArraySize) = (*currentArraySize)+1;
	}
	else
	{
		result = *array;
		uint32_t i = 0;
		for(i= 0; i < *currentArraySize; i++)
		{
			if(newValue == *array[i])
				break;
		}
		if(i >= *currentArraySize)
		{
			result = (uint32_t*)realloc(*array, ((*currentArraySize)+1)*sizeof(uint32_t));
			result[*currentArraySize] = newValue;
			(*currentArraySize) = (*currentArraySize)+1;
		}
	}
	return result;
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

	uint32_t* queueFamilyIndexSet = NULL;
	queueFamilyIndexSet = pushBackSet(&queueFamilyIndexSet, &(requiredDeviceQueueCreateInfoArray.count), queueFamilyIndices.graphicsFamily);
	queueFamilyIndexSet = pushBackSet(&queueFamilyIndexSet, &(requiredDeviceQueueCreateInfoArray.count), queueFamilyIndices.presentationFamily);

	vulkanDatas->queuePriority = 1.0f;
	requiredDeviceQueueCreateInfoArray.deviceQueueCreateInfos = (VkDeviceQueueCreateInfo*)malloc(requiredDeviceQueueCreateInfoArray.count*sizeof(VkDeviceQueueCreateInfo));
	uint32_t i=0;
	for(i=0; i < requiredDeviceQueueCreateInfoArray.count; i++)
	{
		requiredDeviceQueueCreateInfoArray.deviceQueueCreateInfos[i] = initVkDeviceQueueCreateInfo(queueFamilyIndexSet[i], 1, &vulkanDatas->queuePriority);
	}
	free(queueFamilyIndexSet);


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
static void initDeviceQueueCreateInfoArray(VulkanDatas *vulkanDatas)
{
	vulkanDatas->queueFamilyIndices = findRequiredQueueFamilyIndicesFromDevice((vulkanDatas->physicalDevices)[vulkanDatas->pickedPhysicalDevice], vulkanDatas);
	vulkanDatas->deviceQueueCreateInfoArray = createRequiredDeviceQueueCreateInfoArray(vulkanDatas);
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

	*swapchainImage = (VkImage*) malloc((*swapchainImageCount) * sizeof(VkImage));
	result = vkGetSwapchainImagesKHR(device, swapchain, swapchainImageCount, *swapchainImage);
	if(result != VK_SUCCESS)
		free(*swapchainImage);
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
	SwapChainSupportDetails swapChainSupportDetails = initSwapChainSupportDetails(vulkanDatas->physicalDevices[vulkanDatas->pickedPhysicalDevice], vulkanDatas);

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

	destroySwapChainSupportDetails(&swapChainSupportDetails);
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
static void initSwapchainCreateInfo(VulkanDatas *vulkanDatas)
{
	vulkanDatas->swapchainCreateInfo =  createVkSwapchainCreateInfoKHR(vulkanDatas);
}

/**
 * @brief	Create the swapchain and enumerate its images.
 *
 * @par Français
 *		Crée la swapchain et énumère ses images.
 *
 * @param[in,out]	vulkanDatas	Uses swapchainCreateInfo; receives swapChain/images.
 *
 * @return	0 on success; 12 create failure; 13 image enumerate failure.
 */
static int createSwapChain(VulkanDatas *vulkanDatas)
{
	VkResult result = vkCreateSwapchainKHR(vulkanDatas->logicalDevice, &(vulkanDatas->swapchainCreateInfo), NULL, &(vulkanDatas->swapChain));
	if(result != VK_SUCCESS)
	{
		printf("Extent: %u x %u\n", vulkanDatas->swapchainCreateInfo.imageExtent.width, vulkanDatas->swapchainCreateInfo.imageExtent.height);
		printf("Image count: %u\n", vulkanDatas->swapchainCreateInfo.minImageCount);
		printf("Surface format: %d\n", vulkanDatas->swapchainCreateInfo.imageFormat);
		printf("Present mode: %d\n", vulkanDatas->swapchainCreateInfo.presentMode);
		switch(result)
		{
		case VK_ERROR_OUT_OF_HOST_MEMORY:
			printf("VK_ERROR_OUT_OF_HOST_MEMORY\n");
		break;
		case VK_ERROR_OUT_OF_DEVICE_MEMORY:
			printf("VK_ERROR_OUT_OF_DEVICE_MEMORY\n");
		break;
		case VK_ERROR_DEVICE_LOST:
			printf("VK_ERROR_DEVICE_LOST\n");
		break;
		case VK_ERROR_SURFACE_LOST_KHR:
			printf("VK_ERROR_SURFACE_LOST_KHR\n");
		break;
		case VK_ERROR_NATIVE_WINDOW_IN_USE_KHR:
			printf("VK_ERROR_NATIVE_WINDOW_IN_USE_KHR\n");
		break;
		case VK_ERROR_INITIALIZATION_FAILED:
			printf("VK_ERROR_INITIALIZATION_FAILED\n");
		break;
		default:
			printf("UNEXPECTED SWAPCHAIN ERROR\n");
		break;
	}
		fprintf(stderr, "failed to create swap chain!\n");
		return 12;
	}
	if(VK_SUCCESS != vkuEnumerateSwapchainImagesKHR(vulkanDatas->logicalDevice, vulkanDatas->swapChain, &(vulkanDatas->swapChainImagesCount), &(vulkanDatas->swapChainImages)))
	{
		fprintf(stderr, "failed to enumerate swapchain imagess!\n");
		return 13;
	}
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
	vulkanDatas->swapChainImageViews = (VkImageView*)malloc((vulkanDatas->swapChainImagesCount)*sizeof(VkImageView));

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
			return 14;
		}
	}
	vulkanDatas->swapChainImageViewsCount = vulkanDatas->swapChainImagesCount;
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
static int createRenderPass(VulkanDatas *vulkanDatas)
{
	// The classic render pass lives in rendering/vulkan/vulkan_rendering.c (DESIGN-0003 3.7)
	// La render pass classique vit dans vulkan_rendering.c
	return vulkan_rendering_create_swapchain_pass(vulkanDatas->logicalDevice, vulkanDatas->swapChainImageFormat, &(vulkanDatas->renderPass));
}


/* ------------------------------------------------------------------ */
/* Graphics pipelines (EN / FR)                                       */
/* ------------------------------------------------------------------ */

/**
 * @brief	Public status of a failed device/swapchain/pipeline step code.
 *
 * @par Français
 *		Code de retour public d'une étape device/swapchain/pipeline en échec.
 */
static AbyssalReturnCode stepFailureStatus(int code)
{
	if(RENDERER_VULKAN_VERSION_FAILURE == code)
		return GRAPHICS_VULKAN_VERSION_EXCEPTION;
	if(VULKAN_PIPELINE_SHADER_FAILURE == code)
		return GRAPHICS_SHADER_EXCEPTION;
	if(VULKAN_PIPELINE_LAYOUT_LIMIT_FAILURE == code)
		return GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION;
	if(VULKAN_PIPELINE_VERTEX_LIMIT_FAILURE == code)
		return GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION;
	if(VULKAN_PIPELINE_ATTACHMENT_LIMIT_FAILURE == code)
		return GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION;
	return GRAPHICS_INIT_EXCEPTION;
}

/**
 * @brief	Build the Vulkan objects of a registered pipeline slot for the
 *		current render pass (rendering/vulkan/vulkan_graphics_pipeline.c:
 *		one code path for every pipeline).
 *
 * @par Français
 *		Construit les objets Vulkan d'un emplacement de pipeline enregistré.
 *
 * @return	0 on success or a VULKAN_PIPELINE_* step code.
 */
static int buildPipeline(VulkanDatas *vulkanDatas, renderer_pipeline *pipeline)
{
	VkPhysicalDeviceProperties properties;
	VkDescriptorSetLayout shared[ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS];
	const VkDescriptorSetLayout* sets = NULL;
	uint32_t i = 0;
	vkGetPhysicalDeviceProperties(vulkanDatas->physicalDevices[vulkanDatas->pickedPhysicalDevice], &properties);
	// Set layouts of the engine cache (one object per distinct content), created on demand
	// Layouts de sets du cache de l'engine (un objet par contenu distinct), créés à la demande
	if(0u < pipeline->desc->layout.set_layout_count && NULL != pipeline->set_layouts[0])
	{
		for(i = 0; i < pipeline->desc->layout.set_layout_count; i++)
		{
			shared[i] = vulkan_set_layout_handle(vulkanDatas->logicalDevice, pipeline->set_layouts[i]);
			if(VK_NULL_HANDLE == shared[i])
				return VULKAN_PIPELINE_LAYOUT_FAILURE;
		}
		sets = shared;
	}
	// Built against a render pass compatible with its attachments (the swapchain pass for the default ones)
	// Construit contre une render pass compatible avec ses attachments (la passe swapchain par défaut)
	VkRenderPass pass = vulkanDatas->renderPass;
	const abyssal_engine_pipeline_attachments_desc* attachments = &(pipeline->desc->attachments);
	const uint32_t color_count = graphics_pipeline_color_attachment_count(attachments);
	const int default_attachments = 1u == color_count && ABYSSAL_FORMAT_SWAPCHAIN == graphics_pipeline_color_format(attachments, 0)
	                                && ABYSSAL_FORMAT_NONE == attachments->depth_format;
	if(!default_attachments && color_count <= properties.limits.maxColorAttachments)
	{
		VkFormat colors[ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS];
		int host_failure = 0;
		for(i = 0; i < color_count && i < ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS; i++)
		{
			const abyssal_engine_format format = graphics_pipeline_color_format(attachments, i);
			colors[i] = (ABYSSAL_FORMAT_SWAPCHAIN == format) ? vulkanDatas->swapChainImageFormat : vulkan_texture_format(format);
		}
		pass = vulkan_rendering_compatible_pass(&(vulkanDatas->passCache), vulkanDatas->logicalDevice, colors, color_count,
		                                        (ABYSSAL_FORMAT_NONE == attachments->depth_format) ? VK_FORMAT_UNDEFINED
		                                                                                            : vulkan_texture_format(attachments->depth_format),
		                                        &host_failure);
		if(VK_NULL_HANDLE == pass)
			return VULKAN_PIPELINE_PASS_FAILURE;
	}
	return vulkan_graphics_pipeline_create(vulkanDatas->logicalDevice, &(properties.limits), pass, pipeline->desc, sets, &(pipeline->gpu));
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

/**
 * @brief	The ONLY full device wait of the backend: swapchain recreation,
 *		surface loss and teardown. Counted for renderer_idle_count.
 *
 * @par Français
 *		Seule attente complète du device (recréation de swapchain, perte de
 *		surface, démontage), comptée.
 */
static void waitDeviceIdle(VulkanDatas *vulkanDatas)
{
	vkDeviceWaitIdle(vulkanDatas->logicalDevice);
	vulkanDatas->deviceIdleWaits++;
	// Every submit is finished: no image needs a wait / toutes les soumissions sont terminées
	submit_serials_device_idle(&(vulkanDatas->submitSerials));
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
	vulkanDatas->currentFrame = 0;
	// New fences: nothing submitted yet / nouvelles fences : rien de soumis
	submit_serials_init(&(vulkanDatas->submitSerials));
	return 0;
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

/* ------------------------------------------------------------------ */
/* Pipeline helpers that need push constants / dynamic viewport       */
/* ------------------------------------------------------------------ */

/**
 * @brief	Destroy the Vulkan objects of every registered pipeline (pipeline,
 *		then layout), then the render pass. The pipelines stay registered:
 *		their descriptions rebuild them with the next render pass / device.
 */
static void destroyRenderPassAndPipelines(VulkanDatas *vulkanDatas)
{
	renderer_pipeline* pipeline = NULL;
	if(VK_NULL_HANDLE == vulkanDatas->logicalDevice)
		return;
	for(pipeline = vulkanDatas->pipelines; NULL != pipeline; pipeline = pipeline->next)
		vulkan_graphics_pipeline_destroy(vulkanDatas->logicalDevice, &(pipeline->gpu));
	if(VK_NULL_HANDLE != vulkanDatas->renderPass)
	{
		vkDestroyRenderPass(vulkanDatas->logicalDevice, vulkanDatas->renderPass, NULL);
		vulkanDatas->renderPass = VK_NULL_HANDLE;
	}
	vulkanDatas->renderPassFormat = VK_FORMAT_UNDEFINED;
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

static void destroySwapchainLevelObjects(VulkanDatas *vulkanDatas, int destroy_swapchain_handle)
{
	size_t i = 0;
	if(VK_NULL_HANDLE == vulkanDatas->logicalDevice)
		return;

	for(i = 0; i < vulkanDatas->swapChainFramebuffersCount; i++)
	{
		if(VK_NULL_HANDLE != vulkanDatas->swapChainFramebuffers[i])
			vkDestroyFramebuffer(vulkanDatas->logicalDevice, vulkanDatas->swapChainFramebuffers[i], NULL);
	}
	free(vulkanDatas->swapChainFramebuffers);
	vulkanDatas->swapChainFramebuffers = NULL;
	vulkanDatas->swapChainFramebuffersCount = 0;

	for(i = 0; i < vulkanDatas->renderFinishedSemaphoresCount; i++)
	{
		if(VK_NULL_HANDLE != vulkanDatas->renderFinishedSemaphores[i])
			vkDestroySemaphore(vulkanDatas->logicalDevice, vulkanDatas->renderFinishedSemaphores[i], NULL);
	}
	free(vulkanDatas->renderFinishedSemaphores);
	vulkanDatas->renderFinishedSemaphores = NULL;
	vulkanDatas->renderFinishedSemaphoresCount = 0;
	free(vulkanDatas->imageSubmitSerials);
	vulkanDatas->imageSubmitSerials = NULL;

	for(i = 0; i < vulkanDatas->swapChainImageViewsCount; i++)
	{
		// Cached framebuffers of application passes on this image first / framebuffers en cache d'abord
		vulkan_rendering_forget_view(&(vulkanDatas->passCache), vulkanDatas->logicalDevice, vulkanDatas->swapChainImageViews[i]);
		vkDestroyImageView(vulkanDatas->logicalDevice, vulkanDatas->swapChainImageViews[i], NULL);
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
		vkDestroySwapchainKHR(vulkanDatas->logicalDevice, vulkanDatas->swapChain, NULL);
		vulkanDatas->swapChain = VK_NULL_HANDLE;
	}
}

/**
 * @brief	Destroy surface only (instance-level object).
 */
static void destroySurfaceObject(VulkanDatas *vulkanDatas)
{
	if(VK_NULL_HANDLE != vulkanDatas->surface && VK_NULL_HANDLE != vulkanDatas->instance)
		vkDestroySurfaceKHR(vulkanDatas->instance, vulkanDatas->surface, NULL);
	vulkanDatas->surface = VK_NULL_HANDLE;
}

/**
 * @brief	Destroy device-level objects (after swapchain/surface are gone).
 */
static void destroyDeviceLevelObjects(VulkanDatas *vulkanDatas)
{
	uint32_t i = 0;
	if(VK_NULL_HANDLE != vulkanDatas->logicalDevice)
	{
		waitDeviceIdle(vulkanDatas);

		destroySwapchainLevelObjects(vulkanDatas, 1);
		destroyRenderPassAndPipelines(vulkanDatas);
		// Every pipeline built against a cached pass is destroyed above / pipelines détruits ci-dessus
		vulkan_rendering_destroy(&(vulkanDatas->passCache), vulkanDatas->logicalDevice);

		for(i = 0; i < ABYSSAL_MAX_FRAMES_IN_FLIGHT; i++)
		{
			if(VK_NULL_HANDLE != vulkanDatas->imageAvailableSemaphores[i])
			{
				vkDestroySemaphore(vulkanDatas->logicalDevice, vulkanDatas->imageAvailableSemaphores[i], NULL);
				vulkanDatas->imageAvailableSemaphores[i] = VK_NULL_HANDLE;
			}
			if(VK_NULL_HANDLE != vulkanDatas->inFlightFences[i])
			{
				vkDestroyFence(vulkanDatas->logicalDevice, vulkanDatas->inFlightFences[i], NULL);
				vulkanDatas->inFlightFences[i] = VK_NULL_HANDLE;
			}
		}
		submit_serials_init(&(vulkanDatas->submitSerials)); // fences gone: no submit to track / plus de soumission suivie

		if(VK_NULL_HANDLE != vulkanDatas->commandPool)
		{
			// Frees the frame slot command buffers too / libère aussi les command buffers des créneaux
			vkDestroyCommandPool(vulkanDatas->logicalDevice, vulkanDatas->commandPool, NULL);
			vulkanDatas->commandPool = VK_NULL_HANDLE;
		}
		memset(vulkanDatas->frameSlotCommandBuffers, 0, sizeof(vulkanDatas->frameSlotCommandBuffers));

		// Every buffer was released by the engine: a live allocation here is an internal bug
		// Chaque buffer a été libéré par le moteur : une allocation vivante ici est un bug interne
		const uint32_t leaked = vulkan_gpu_memory_shutdown(&(vulkanDatas->gpuMemory));
		if(0u != leaked)
			fprintf(stderr, "Warning: %u GPU allocation(s) still alive at device destruction: released.\n", (unsigned int)leaked);

		vkDestroyDevice(vulkanDatas->logicalDevice, NULL);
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
 * @brief	Ensure the render pass matches the swapchain format and every
 *		registered pipeline is built for it.
 *
 * @details	Format change: every pipeline and the render pass are destroyed
 *		and rebuilt from the copied descriptions. Same format: only the
 *		pipelines registered while no render pass existed are built.
 *		A pipeline whose build fails never fails the swapchain: it is
 *		marked (build_failure, reported once by
 *		renderer_take_pipeline_failure) and skipped until removed.
 *
 * @par Français
 *		Render pass au format de la swapchain et pipelines enregistrés
 *		construits pour elle (tous reconstruits si le format change). Un
 *		pipeline en échec est marqué et ignoré, il ne fait jamais échouer
 *		la swapchain.
 *
 * @return	0 on success; the step code of the render pass failure.
 */
static int ensureRenderPassAndPipelines(VulkanDatas *vulkanDatas)
{
	int code = 0;
	renderer_pipeline* pipeline = NULL;
	if(VK_NULL_HANDLE == vulkanDatas->renderPass || vulkanDatas->renderPassFormat != vulkanDatas->swapChainImageFormat)
	{
		destroyRenderPassAndPipelines(vulkanDatas);
		if(0 != (code = createRenderPass(vulkanDatas)))
			return code;
		vulkanDatas->renderPassFormat = vulkanDatas->swapChainImageFormat;
	}
	for(pipeline = vulkanDatas->pipelines; NULL != pipeline; pipeline = pipeline->next)
	{
		if(VK_NULL_HANDLE != pipeline->gpu.pipeline || 0 != pipeline->build_failure)
			continue;
		if(0 == (code = buildPipeline(vulkanDatas, pipeline)))
			continue;
		// Keep the swapchain, report the failure once / la swapchain reste, échec signalé une fois
		fprintf(stderr, "graphics pipeline 0x%016llx build failed (step code %d): not built until destroyed.\n",
		        (unsigned long long)pipeline->tag, code);
		pipeline->build_failure = code;
		pipeline->failure_reported = 0;
		vulkanDatas->pipelineFailurePending = 1;
	}
	return 0;
}

/** createSwapchainLevelObjects result: zero drawable extent, nothing built (not an error). */
#define SWAPCHAIN_DEFERRED (-1)

/**
 * @brief	Build swapchain + views + framebuffers + cmd buffers + image sync.
 * @details Uses oldSwapchain when present; destroys the old handle after success.
 */
static int createSwapchainLevelObjects(VulkanDatas *vulkanDatas)
{
	int code = 0;
	VkSwapchainKHR oldSwapchain = vulkanDatas->swapChain;

	/* Tear down dependents of the old swapchain but keep the handle for oldSwapchain. */
	if(VK_NULL_HANDLE != oldSwapchain)
		destroySwapchainLevelObjects(vulkanDatas, 0);
	vulkanDatas->swapChain = oldSwapchain;

	initSwapchainCreateInfo(vulkanDatas);
	if(0 == vulkanDatas->swapchainCreateInfo.imageExtent.width || 0 == vulkanDatas->swapchainCreateInfo.imageExtent.height)
	{
		// Minimized (zero extent): a swapchain cannot exist; defer until a non-zero resize
		// Minimisé (étendue nulle) : swapchain impossible, différée jusqu'à un redimensionnement
		if(VK_NULL_HANDLE != oldSwapchain)
			vkDestroySwapchainKHR(vulkanDatas->logicalDevice, oldSwapchain, NULL);
		vulkanDatas->swapChain = VK_NULL_HANDLE;
		return SWAPCHAIN_DEFERRED;
	}
	if(0 != (code = createSwapChain(vulkanDatas)))
	{
		/* createSwapChain replaced swapChain; if it failed the old one may still be set via create info only */
		return code;
	}

	/* After successful create, destroy the retired old swapchain handle. */
	if(VK_NULL_HANDLE != oldSwapchain && oldSwapchain != vulkanDatas->swapChain)
		vkDestroySwapchainKHR(vulkanDatas->logicalDevice, oldSwapchain, NULL);
	accountSwapchainImages(vulkanDatas);

	if(0 != (code = createImageViews(vulkanDatas)))
		return code;
	if(0 != (code = ensureRenderPassAndPipelines(vulkanDatas)))
		return code;
	if(0 != (code = createFramebuffers(vulkanDatas)))
		return code;
	if(0 != (code = createSwapchainSyncObjects(vulkanDatas)))
		return code;
	return 0;
}

/**
 * @brief	Create device-level objects once (physical pick through sync).
 */
static int createDeviceLevelObjects(VulkanDatas *vulkanDatas)
{
	int code = 0;
	if(0 != (code = pickPhysicalDevice(vulkanDatas)))
		return code;
	initDeviceQueueCreateInfoArray(vulkanDatas);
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
static int verifyPresentSupport(VulkanDatas *vulkanDatas)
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

/* ------------------------------------------------------------------ */
/* renderer.h entry points (EN / FR)                                  */
/* ------------------------------------------------------------------ */

/**
 * @brief	Free extension/layer StringArrays inside VulkanDatas.
 */
static void destroyVulkanDatas(VulkanDatas *vulkanDatas)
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

/** Insert a pipeline at the head of the registration list (no allocation). */
static void linkPipeline(VulkanDatas *vulkanDatas, renderer_pipeline *pipeline)
{
	pipeline->previous = NULL;
	pipeline->next = vulkanDatas->pipelines;
	if(NULL != vulkanDatas->pipelines)
		vulkanDatas->pipelines->previous = pipeline;
	vulkanDatas->pipelines = pipeline;
}

/** Remove a pipeline from the registration list. */
static void unlinkPipeline(VulkanDatas *vulkanDatas, renderer_pipeline *pipeline)
{
	if(NULL != pipeline->previous)
		pipeline->previous->next = pipeline->next;
	else
		vulkanDatas->pipelines = pipeline->next;
	if(NULL != pipeline->next)
		pipeline->next->previous = pipeline->previous;
	pipeline->previous = NULL;
	pipeline->next = NULL;
}

AbyssalReturnInfo renderer_add_pipeline(renderer* r, renderer_pipeline* pipeline, const abyssal_engine_graphics_pipeline_desc* desc,
                                        uint64_t tag, renderer_set_layout* const* set_layouts)
{
	uint32_t i = 0;
	pipeline->desc = desc;
	for(i = 0; i < ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS; i++)
		pipeline->set_layouts[i] = (NULL != set_layouts && i < desc->layout.set_layout_count) ? set_layouts[i] : NULL;
	pipeline->build_failure = 0;
	pipeline->failure_reported = 0;
	pipeline->tag = tag;
	linkPipeline(&(r->vk), pipeline);
	// No render pass yet (no device, no swapchain): built with the next swapchain
	// Pas encore de render pass : construit avec la prochaine swapchain
	if(VK_NULL_HANDLE == r->vk.renderPass)
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	int code = buildPipeline(&(r->vk), pipeline);
	if(0 != code)
	{
		fprintf(stderr, "graphics pipeline build failed (step code %d).\n", code);
		unlinkPipeline(&(r->vk), pipeline);
		pipeline->desc = NULL;
		return CREATE_RETURN_INFO(stepFailureStatus(code));
	}
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_unregister_pipeline(renderer* r, renderer_pipeline* pipeline)
{
	// The Vulkan objects stay: in-flight command buffers may use them (retire queue)
	// Les objets Vulkan restent : des command buffers en vol peuvent les utiliser
	unlinkPipeline(&(r->vk), pipeline);
	pipeline->desc = NULL;
	pipeline->build_failure = 0;
	pipeline->failure_reported = 0;
}

void renderer_release_pipeline(renderer* r, renderer_pipeline* pipeline)
{
	// No wait: the engine retires it once its serial is complete / pas d'attente : retiré par numéro de série
	if(VK_NULL_HANDLE != r->vk.logicalDevice)
		vulkan_graphics_pipeline_destroy(r->vk.logicalDevice, &(pipeline->gpu));
}

AbyssalReturnCode renderer_pipeline_status(const renderer_pipeline* pipeline)
{
	return (0 == pipeline->build_failure) ? RETURN_SUCCESS : stepFailureStatus(pipeline->build_failure);
}

int renderer_pipeline_is_built(const renderer_pipeline* pipeline)
{
	return VK_NULL_HANDLE != pipeline->gpu.pipeline;
}

AbyssalReturnInfo renderer_take_pipeline_failure(renderer* r, uint64_t* tag)
{
	renderer_pipeline* pipeline = NULL;
	if(!r->vk.pipelineFailurePending)
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	for(pipeline = r->vk.pipelines; NULL != pipeline; pipeline = pipeline->next)
	{
		if(0 == pipeline->build_failure || pipeline->failure_reported)
			continue;
		pipeline->failure_reported = 1;
		*tag = pipeline->tag;
		return CREATE_RETURN_INFO(stepFailureStatus(pipeline->build_failure));
	}
	r->vk.pipelineFailurePending = 0;
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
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
	const uint32_t apiVersion = negotiateInstanceVersion();
	if(0 == apiVersion)
		return CREATE_RETURN_INFO(GRAPHICS_VULKAN_VERSION_EXCEPTION);
	_initVulkanDatas(&(r->vk), r->desc.host, r->desc.debug, apiVersion);
	if(0 != createInstance(&(r->vk)))
	{
		destroyVulkanDatas(&(r->vk));
		return CREATE_RETURN_INFO(GRAPHICS_INIT_EXCEPTION);
	}
	if(0 != setupDebugCallback(&(r->vk)))
	{
		free(r->vk.debugReportCallback);
		r->vk.debugReportCallback = NULL;
		vkDestroyInstance(r->vk.instance, NULL);
		r->vk.instance = VK_NULL_HANDLE;
		destroyVulkanDatas(&(r->vk));
		return CREATE_RETURN_INFO(GRAPHICS_INIT_EXCEPTION);
	}
	r->instanceReady = 1;
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief	Tear down partial create_resources work after a device/swapchain step failed.
 *
 * @par Français
 *			Démontage après un échec de createDeviceLevelObjects / createSwapchainLevelObjects :
 *			même ordre et mêmes branches que l'ancien label failure (deviceReady lu à l'appel).
 */
static AbyssalReturnInfo renderer_fail_resources(renderer* r, int code)
{
	VulkanDatas* vulkanDatas = &(r->vk);

	fprintf(stderr, "Vulkan initialisation failed (step code %d).\n", code);
	AbyssalReturnCode failure_code = stepFailureStatus(code);
	if(r->deviceReady)
	{
		/* Keep the device; drop only surface/swapchain leftovers. */
		if(VK_NULL_HANDLE != vulkanDatas->logicalDevice)
			waitDeviceIdle(vulkanDatas);
		destroySwapchainLevelObjects(vulkanDatas, 1);
		destroySurfaceObject(vulkanDatas);
		r->swapchainReady = 0;
	}
	else
	{
		destroyDeviceLevelObjects(vulkanDatas);
		destroySurfaceObject(vulkanDatas);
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
		if(0 != (code = createDeviceLevelObjects(vulkanDatas)))
			return renderer_fail_resources(r, code);
		r->deviceReady = 1;
	}
	else
	{
		if(0 != verifyPresentSupport(vulkanDatas))
		{
			destroySurfaceObject(vulkanDatas);
			return CREATE_RETURN_INFO(GRAPHICS_SURFACE_EXCEPTION);
		}
	}

	code = createSwapchainLevelObjects(vulkanDatas);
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

	waitDeviceIdle(&(r->vk));
	int code = createSwapchainLevelObjects(&(r->vk));
	if(SWAPCHAIN_DEFERRED == code)
	{
		r->swapchainReady = 0;
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	}
	if(0 != code)
	{
		destroySwapchainLevelObjects(&(r->vk), 1);
		r->swapchainReady = 0;
		return CREATE_RETURN_INFO(stepFailureStatus(code));
	}
	r->swapchainReady = 1;
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_destroy_resources(renderer* r)
{
	if(!r->swapchainReady && VK_NULL_HANDLE == r->vk.surface && NULL == r->vk.swapChainImages)
		return;

	if(r->deviceReady && VK_NULL_HANDLE != r->vk.logicalDevice)
		waitDeviceIdle(&(r->vk));

	destroySwapchainLevelObjects(&(r->vk), 1);
	destroySurfaceObject(&(r->vk));
	r->swapchainReady = 0;
	/* deviceReady stays: device kept across SURFACE_DESTROYED. */
}

void renderer_wait_idle(renderer* r)
{
	if(r->deviceReady && VK_NULL_HANDLE != r->vk.logicalDevice)
		waitDeviceIdle(&(r->vk));
}

uint64_t renderer_idle_count(const renderer* r)
{
	return r->vk.deviceIdleWaits;
}

/**
 * @brief	Recreate one frame's image-available binary semaphore.
 *
 * Used after a successful acquire that is not consumed by a queue submit
 * (OUT_OF_DATE bail, record failure, submit failure). Binary semaphores must
 * not be left signalled, and some drivers leave the handle in an undefined
 * wait state after OUT_OF_DATE.
 *
 * @return	0 on success, non-zero on failure.
 */
static int recreateImageAvailableSemaphore(VulkanDatas *vulkanDatas, uint32_t frame)
{
	VkSemaphoreCreateInfo semaphoreInfo = { };
	semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

	if(VK_NULL_HANDLE != vulkanDatas->imageAvailableSemaphores[frame])
	{
		vkDestroySemaphore(vulkanDatas->logicalDevice,
		                   vulkanDatas->imageAvailableSemaphores[frame], NULL);
		vulkanDatas->imageAvailableSemaphores[frame] = VK_NULL_HANDLE;
	}
	if(vkCreateSemaphore(vulkanDatas->logicalDevice, &semaphoreInfo, NULL,
	                     &vulkanDatas->imageAvailableSemaphores[frame]) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to recreate image available semaphore!\n");
		return 1;
	}
	return 0;
}

/**
 * @brief	Recreate one in-flight fence already signalled (failure recovery).
 *
 * Call only when the previous fence handle is unsignalled and not pending on
 * the queue (reset without a successful submit). The submit serials need no
 * update: the failed submit took no serial, the last serial of this slot was
 * already complete (its fence was waited before the reset).
 *
 * @return	0 on success, non-zero on failure.
 */
static int recreateInFlightFenceSignaled(VulkanDatas *vulkanDatas, uint32_t frame)
{
	VkFence oldFence = vulkanDatas->inFlightFences[frame];
	VkFenceCreateInfo fenceInfo = { };

	fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
	fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

	if(VK_NULL_HANDLE != oldFence)
	{
		vkDestroyFence(vulkanDatas->logicalDevice, oldFence, NULL);
		vulkanDatas->inFlightFences[frame] = VK_NULL_HANDLE;
	}
	if(vkCreateFence(vulkanDatas->logicalDevice, &fenceInfo, NULL,
	                 &vulkanDatas->inFlightFences[frame]) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to recreate in-flight fence!\n");
		return 1;
	}
	return 0;
}

/**
 * @brief	Map vkWaitForFences result to a renderer return code.
 */
static AbyssalReturnInfo mapFenceWaitResult(VkResult waitResult, const char *what)
{
	if(VK_SUCCESS == waitResult)
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	if(VK_ERROR_DEVICE_LOST == waitResult)
		return CREATE_RETURN_INFO(GRAPHICS_DEVICE_LOST_EXCEPTION);
	fprintf(stderr, "vkWaitForFences(%s) failed (%d)\n", what, (int)waitResult);
	return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
}

/* ------------------------------------------------------------------ */
/* Frame path: wait, acquire, passes, commands, submit + present      */
/* ------------------------------------------------------------------ */

/**
 * @brief	Rebuild the swapchain-level objects after OUT_OF_DATE / SUBOPTIMAL
 *		(device idle first: the presentation engine is not covered by the
 *		fences). Documented creation-path exception of the frame path.
 *
 * @par Français
 *		Reconstruit la swapchain (device inactif d'abord) ; exception
 *		documentée du chemin de frame.
 */
static AbyssalReturnInfo recreateSwapchainInFrame(renderer* r)
{
	VulkanDatas* vk = &(r->vk);
	waitDeviceIdle(vk);
	int code = createSwapchainLevelObjects(vk);
	if(SWAPCHAIN_DEFERRED == code)
	{
		r->swapchainReady = 0;
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	}
	if(0 != code)
	{
		// Half-built swapchain: never render with it / swapchain incomplète : plus de rendu
		destroySwapchainLevelObjects(vk, 1);
		r->swapchainReady = 0;
		return CREATE_RETURN_INFO(stepFailureStatus(code));
	}
	r->swapchainReady = 1;
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo renderer_frame_wait(renderer* r, uint32_t* signalled_mask)
{
	VulkanDatas* vk = &(r->vk);
	uint32_t slot = 0;
	*signalled_mask = (1u << ABYSSAL_MAX_FRAMES_IN_FLIGHT) - 1u;
	if(!r->deviceReady || VK_NULL_HANDLE == vk->logicalDevice)
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	*signalled_mask = 0;
	// The fence is created signalled and re-signalled by the submit of this slot
	// La fence est créée signalée puis re-signalée par la soumission de ce créneau
	VkResult waitResult = vkWaitForFences(vk->logicalDevice, 1, &vk->inFlightFences[vk->currentFrame], VK_TRUE, UINT64_MAX);
	AbyssalReturnInfo info = mapFenceWaitResult(waitResult, "inFlight");
	if(RETURN_SUCCESS != info.code)
		return info;
	// The other slots are read without blocking: retirement progresses during skipped frames too
	// Les autres créneaux sont lus sans bloquer : le retrait progresse aussi pendant les frames ignorées
	for(slot = 0; slot < ABYSSAL_MAX_FRAMES_IN_FLIGHT; slot++)
	{
		if(slot == vk->currentFrame || VK_SUCCESS == vkGetFenceStatus(vk->logicalDevice, vk->inFlightFences[slot]))
		{
			*signalled_mask |= 1u << slot;
			submit_serials_slot_signalled(&(vk->submitSerials), slot);
		}
	}
	return info;
}

AbyssalReturnInfo renderer_frame_acquire(renderer* r, renderer_acquire_result* result)
{
	VulkanDatas* vk = &(r->vk);
	uint32_t imageIndex = 0;
	const uint32_t frame = vk->currentFrame;
	AbyssalReturnInfo waitInfo;

	memset(result, 0, sizeof(*result));
	if(!r->swapchainReady)
	{
		result->status = RENDERER_SKIP_NO_SURFACE;
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	}
	if(0 == vk->drawableExtent.width || 0 == vk->drawableExtent.height)
	{
		result->status = RENDERER_SKIP_MINIMIZED;
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	}

	/*
	 * Frame-loop order (imageCount may be <= or > ABYSSAL_MAX_FRAMES_IN_FLIGHT):
	 *  1) the fence of this slot was waited by renderer_frame_wait (its serial is complete)
	 *  2) acquire
	 *  3) wait only for the submit that rendered to this image LAST, through the fence of
	 *     the slot that made it, and only while that serial is not complete
	 *     (rendering/sync/submit_serials.h). A fence HANDLE per image would be re-submitted
	 *     meanwhile (3 images, 2 slots: the previous frame), and frames would not overlap.
	 *  4) begin the command buffer of the slot
	 *  5) (passes and commands) 6) renderer_frame_end resets the fence only
	 *     immediately before vkQueueSubmit and records the image's serial
	 */
	result->status = RENDERER_SKIP_ERROR;
	VkResult acquireResult = vkAcquireNextImageKHR(vk->logicalDevice, vk->swapChain, UINT64_MAX,
	                                               vk->imageAvailableSemaphores[frame], VK_NULL_HANDLE, &imageIndex);
	if(VK_ERROR_OUT_OF_DATE_KHR == acquireResult)
	{
		/*
		 * Acquire failed: fence stays signalled. Recreate the frame acquire
		 * semaphore so a driver-side signalled/pending binary handle cannot
		 * poison the next successful acquire on this slot.
		 */
		waitDeviceIdle(vk);
		if(0 != recreateImageAvailableSemaphore(vk, frame))
			return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
		result->swapchain_recreated = 1;
		AbyssalReturnInfo info = recreateSwapchainInFrame(r);
		if(RETURN_SUCCESS == info.code)
			result->status = RENDERER_SKIP_RECREATED;
		return info;
	}
	if(VK_ERROR_SURFACE_LOST_KHR == acquireResult)
	{
		// Surface loss: same sequence as SURFACE_DESTROYED (device kept), later frames skip
		// Perte de surface : même séquence que SURFACE_DESTROYED, les frames suivantes sont ignorées
		renderer_destroy_resources(r);
		return CREATE_RETURN_INFO(GRAPHICS_SURFACE_EXCEPTION);
	}
	if(VK_ERROR_DEVICE_LOST == acquireResult)
		return CREATE_RETURN_INFO(GRAPHICS_DEVICE_LOST_EXCEPTION);
	if(VK_SUCCESS != acquireResult && VK_SUBOPTIMAL_KHR != acquireResult)
	{
		fprintf(stderr, "vkAcquireNextImageKHR failed (%d)\n", (int)acquireResult);
		return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
	}

	/* The image may still be used by an earlier submit of the other slot. */
	const uint32_t waitSlot = (NULL != vk->imageSubmitSerials)
	                          ? submit_serials_image_wait(&(vk->submitSerials), vk->imageSubmitSerials[imageIndex])
	                          : SUBMIT_SERIALS_NO_WAIT;
	if(SUBMIT_SERIALS_NO_WAIT != waitSlot)
	{
		if(VK_NOT_READY == vkGetFenceStatus(vk->logicalDevice, vk->inFlightFences[waitSlot]))
			vk->imageWaitsBlocked++;
		VkResult waitResult = vkWaitForFences(vk->logicalDevice, 1, &vk->inFlightFences[waitSlot], VK_TRUE, UINT64_MAX);
		waitInfo = mapFenceWaitResult(waitResult, "swapchain image");
		if(RETURN_SUCCESS != waitInfo.code)
		{
			/* Acquire already signalled this slot's semaphore; drop it. */
			(void)recreateImageAvailableSemaphore(vk, frame);
			return waitInfo;
		}
		submit_serials_slot_signalled(&(vk->submitSerials), waitSlot);
	}

	// Command buffer of the frame slot: its fence was waited by renderer_frame_wait
	// Command buffer du créneau : sa fence a été attendue par renderer_frame_wait
	VkCommandBuffer cmd = vk->frameSlotCommandBuffers[frame];
	VkCommandBufferBeginInfo beginInfo = { 0 };
	beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	vkResetCommandBuffer(cmd, 0);
	if(VK_SUCCESS != vkBeginCommandBuffer(cmd, &beginInfo))
	{
		fprintf(stderr, "failed to begin command buffer!\n");
		/* Acquire succeeded but no submit will consume the semaphore. */
		(void)recreateImageAvailableSemaphore(vk, frame);
		return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
	}

	vk->frameAcquired = 1;
	vk->framePassOpen = 0;
	vk->frameSwapchainWritten = 0;
	vk->frameOpenPass.open = 0;
	vk->frameRecreateAfterPresent = (VK_SUBOPTIMAL_KHR == acquireResult) ? 1u : 0u;
	vk->frameImageIndex = imageIndex;
	vk->frameCommandBuffer = cmd;
	result->status = RENDERER_ACQUIRED;
	result->width_px = vk->swapChainExtent.width;
	result->height_px = vk->swapChainExtent.height;
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_pass_begin(renderer* r, const float clear[4])
{
	VulkanDatas* vk = &(r->vk);
	VkClearValue clearColor = { 0 };
	clearColor.color.float32[0] = clear[0];
	clearColor.color.float32[1] = clear[1];
	clearColor.color.float32[2] = clear[2];
	clearColor.color.float32[3] = clear[3];

	VkRenderPassBeginInfo renderPassInfo = { 0 };
	renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
	renderPassInfo.renderPass = vk->renderPass;
	renderPassInfo.framebuffer = vk->swapChainFramebuffers[vk->frameImageIndex];
	renderPassInfo.renderArea.extent = vk->swapChainExtent;
	renderPassInfo.clearValueCount = 1;
	renderPassInfo.pClearValues = &clearColor;
	vkCmdBeginRenderPass(vk->frameCommandBuffer, &renderPassInfo, VK_SUBPASS_CONTENTS_INLINE);
	vk->framePassOpen = 1;
	vk->frameSwapchainWritten = 1;
	vk->frameOpenPass.open = 0;

	// Whole target by default (dynamic states of every pipeline) / cible entière par défaut
	renderer_cmd_set_viewport(r, 0.0f, 0.0f, (float)vk->swapChainExtent.width, (float)vk->swapChainExtent.height);
	renderer_cmd_set_scissor(r, 0, 0, vk->swapChainExtent.width, vk->swapChainExtent.height);
}

AbyssalReturnInfo renderer_pass_begin_targets(renderer* r, const renderer_pass_targets* targets)
{
	VulkanDatas* vk = &(r->vk);
	vulkan_rendering_frame frame;
	frame.device = vk->logicalDevice;
	frame.cmd = vk->frameCommandBuffer;
	frame.swapchain_view = vk->swapChainImageViews[vk->frameImageIndex];
	frame.swapchain_format = vk->swapChainImageFormat;
	frame.swapchain_written = vk->frameSwapchainWritten;
	// A new combination of targets creates its cached objects here (creation-path exception, HOST)
	// Une nouvelle combinaison de cibles crée ses objets en cache ici (exception documentée)
	const AbyssalReturnCode code = vulkan_rendering_begin(&(vk->passCache), &frame, targets, &(vk->frameOpenPass));
	if(RETURN_SUCCESS != code)
		return CREATE_RETURN_INFO(code);
	vk->framePassOpen = 1;
	if(vulkan_rendering_uses_swapchain(targets))
		vk->frameSwapchainWritten = 1;
	renderer_cmd_set_viewport(r, 0.0f, 0.0f, (float)targets->width, (float)targets->height);
	renderer_cmd_set_scissor(r, 0, 0, targets->width, targets->height);
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_pass_end(renderer* r)
{
	// Application pass: sampled render targets to the shader-read layout / cibles échantillonnées en lecture shader
	vulkan_rendering_end(r->vk.frameCommandBuffer, &(r->vk.frameOpenPass));
	r->vk.framePassOpen = 0;
}

int renderer_swapchain_extent(const renderer* r, uint32_t* width, uint32_t* height)
{
	const int exists = r->swapchainReady && VK_NULL_HANDLE != r->vk.swapChain;
	*width = exists ? r->vk.swapChainExtent.width : 0u;
	*height = exists ? r->vk.swapChainExtent.height : 0u;
	return exists;
}

void renderer_get_pass_cache_counters(const renderer* r, renderer_pass_cache_counters* counters)
{
	memset(counters, 0, sizeof(*counters));
	counters->render_passes = r->vk.passCache.pass_count;
	counters->framebuffers = r->vk.passCache.framebuffer_count;
	counters->render_passes_created = r->vk.passCache.passes_created;
	counters->framebuffers_created = r->vk.passCache.framebuffers_created;
}

void renderer_cmd_bind_pipeline(renderer* r, const renderer_pipeline* pipeline)
{
	vkCmdBindPipeline(r->vk.frameCommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline->gpu.pipeline);
}

void renderer_cmd_push_constants(renderer* r, const renderer_pipeline* pipeline, uint32_t stage_flags,
                                 uint32_t offset, uint32_t size, const void* data)
{
	vkCmdPushConstants(r->vk.frameCommandBuffer, pipeline->gpu.layout.layout, vulkan_shader_stage_flags(stage_flags),
	                   offset, size, data);
}

void renderer_cmd_set_viewport(renderer* r, float x, float y, float width, float height)
{
	VkViewport viewport = { 0 };
	viewport.x = x;
	viewport.y = y;
	viewport.width = width;
	viewport.height = height;
	viewport.minDepth = 0.0f;
	viewport.maxDepth = 1.0f;
	vkCmdSetViewport(r->vk.frameCommandBuffer, 0, 1, &viewport);
}

void renderer_cmd_set_scissor(renderer* r, int32_t x, int32_t y, uint32_t width, uint32_t height)
{
	VkRect2D scissor = { 0 };
	scissor.offset.x = x;
	scissor.offset.y = y;
	scissor.extent.width = width;
	scissor.extent.height = height;
	vkCmdSetScissor(r->vk.frameCommandBuffer, 0, 1, &scissor);
}

void renderer_cmd_draw(renderer* r, uint32_t vertex_count, uint32_t instance_count,
                       uint32_t first_vertex, uint32_t first_instance)
{
	vkCmdDraw(r->vk.frameCommandBuffer, vertex_count, instance_count, first_vertex, first_instance);
}

/* ------------------------------------------------------------------ */
/* Buffers (engine API v11)                                            */
/* ------------------------------------------------------------------ */

size_t renderer_buffer_size(void)
{
	return sizeof(struct renderer_buffer);
}

int renderer_has_device(const renderer* r)
{
	return r->deviceReady;
}

uint32_t renderer_frame_slot(const renderer* r)
{
	return r->vk.currentFrame;
}

AbyssalReturnInfo renderer_buffer_prepare(renderer* r, renderer_buffer* buffer, const renderer_buffer_desc* desc,
                                          uint64_t* logical_bytes)
{
	if(!r->deviceReady || VK_NULL_HANDLE == r->vk.logicalDevice)
		return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
	return CREATE_RETURN_INFO(vulkan_buffer_prepare(r->vk.logicalDevice, buffer, desc, r->vk.bufferCopyAlignment, logical_bytes));
}

AbyssalReturnInfo renderer_buffer_bind_memory(renderer* r, renderer_buffer* buffer)
{
	return CREATE_RETURN_INFO(vulkan_buffer_bind(r->vk.logicalDevice, &(r->vk.gpuMemory), buffer));
}

void renderer_release_buffer(renderer* r, renderer_buffer* buffer)
{
	// No wait: the engine releases it once its serial is complete / pas d'attente
	if(VK_NULL_HANDLE != r->vk.logicalDevice)
		vulkan_buffer_release(r->vk.logicalDevice, &(r->vk.gpuMemory), buffer);
}

void* renderer_buffer_mapped(const renderer_buffer* buffer, uint32_t copy)
{
	return vulkan_buffer_mapped(buffer, copy);
}

void renderer_get_gpu_memory_counters(const renderer* r, renderer_gpu_memory_counters* counters)
{
	const gpu_allocator* allocator = &(r->vk.gpuMemory.allocator);
	uint32_t category = 0;
	memset(counters, 0, sizeof(*counters));
	if(VK_NULL_HANDLE == r->vk.gpuMemory.device)
		return;
	counters->driver_allocations = allocator->driver_allocations;
	counters->device_allocations = allocator->device_allocations;
	counters->allocation_limit = allocator->properties.max_allocation_count;
	counters->unified = allocator->unified;
	for(category = 0; category < GPU_CATEGORY_COUNT && category < 2u; category++)
	{
		counters->committed[category] = allocator->physical[category].committed;
		counters->committed_peak[category] = allocator->physical[category].committed_peak;
		counters->used[category] = allocator->physical[category].used;
		counters->used_peak[category] = allocator->physical[category].used_peak;
		counters->blocks[category] = allocator->physical[category].block_count;
		counters->dedicated[category] = allocator->physical[category].dedicated_count;
	}
}

void renderer_test_fail_gpu_allocations(renderer* r, uint32_t count)
{
	r->vk.gpuMemory.fail_next = count;
}

/** Every stage where draws use a buffer: vertex input (VERTEX / INDEX) and the shader stages the engine
 *  supports (UNIFORM / STORAGE through binding sets). / Étages où les dessins utilisent un buffer. */
#define BUFFER_DRAW_STAGES (VK_PIPELINE_STAGE_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT)
/** Every access of draws to a buffer at those stages. / Tous les accès des dessins à un buffer. */
#define BUFFER_DRAW_ACCESSES (VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT | VK_ACCESS_UNIFORM_READ_BIT \
                              | VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT)

void renderer_cmd_upload(renderer* r, const renderer_buffer* staging, const renderer_buffer* target, uint64_t offset,
                         uint64_t size, int first)
{
	VkMemoryBarrier barrier = { 0 };
	VkBufferCopy region = { 0 };
	barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
	// First copy: after every earlier use by draws and copies (earlier submissions included: frames in
	// flight on the same queue). Write-after-read needs an execution dependency only, so the source
	// STAGES list every reader (vertex input AND the shader stages reading UNIFORM / STORAGE buffers);
	// the source ACCESSES list only writes (copies, shader storage writes): read bits there would make
	// nothing available. Next copies: after the previous copies of the batch (overlapping ranges).
	// Première copie : après tous les usages antérieurs (étages de tous les lecteurs, accès = écritures
	// seulement) ; suivantes : après les copies précédentes du lot
	barrier.srcAccessMask = first ? (VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_WRITE_BIT) : VK_ACCESS_TRANSFER_WRITE_BIT;
	barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
	vkCmdPipelineBarrier(r->vk.frameCommandBuffer,
	                     first ? (BUFFER_DRAW_STAGES | VK_PIPELINE_STAGE_TRANSFER_BIT) : VK_PIPELINE_STAGE_TRANSFER_BIT,
	                     VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &barrier, 0, NULL, 0, NULL);
	region.srcOffset = 0;
	region.dstOffset = offset;
	region.size = size;
	vkCmdCopyBuffer(r->vk.frameCommandBuffer, staging->buffer, target->buffer, 1, &region);
}

void renderer_cmd_upload_finish(renderer* r)
{
	VkMemoryBarrier barrier = { 0 };
	barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
	// The copies visible to every use by the draws of the frame (vertex input AND shader reads of
	// UNIFORM / STORAGE buffers) / copies visibles pour tous les usages des dessins de la frame
	barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
	barrier.dstAccessMask = BUFFER_DRAW_ACCESSES;
	vkCmdPipelineBarrier(r->vk.frameCommandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT, BUFFER_DRAW_STAGES,
	                     0, 1, &barrier, 0, NULL, 0, NULL);
}

AbyssalReturnInfo renderer_upload_begin(renderer* r)
{
	VulkanDatas* vk = &(r->vk);
	VkCommandBufferBeginInfo beginInfo = { 0 };
	if(!r->deviceReady || vk->frameAcquired || vk->uploadRecording)
		return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
	// The fence of this slot was waited by renderer_frame_wait / fence du créneau attendue
	VkCommandBuffer cmd = vk->frameSlotCommandBuffers[vk->currentFrame];
	beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	vkResetCommandBuffer(cmd, 0);
	if(VK_SUCCESS != vkBeginCommandBuffer(cmd, &beginInfo))
	{
		fprintf(stderr, "failed to begin the upload command buffer!\n");
		return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
	}
	vk->frameCommandBuffer = cmd;
	vk->uploadRecording = 1;
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo renderer_upload_submit(renderer* r, renderer_frame_result* result)
{
	VulkanDatas* vk = &(r->vk);
	const uint32_t frame = vk->currentFrame;
	VkSubmitInfo submitInfo = { 0 };
	memset(result, 0, sizeof(*result));
	result->slot = frame;
	if(!vk->uploadRecording)
		return CREATE_RETURN_INFO(ENGINE_STATE_EXCEPTION);
	vk->uploadRecording = 0;
	if(VK_SUCCESS != vkEndCommandBuffer(vk->frameCommandBuffer))
	{
		fprintf(stderr, "failed to record the upload command buffer!\n");
		return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
	}
	submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	submitInfo.commandBufferCount = 1;
	submitInfo.pCommandBuffers = &vk->frameCommandBuffer;
	// Reset only right before the submit; on failure restore a signalled fence (as renderer_frame_end)
	// Remise à zéro juste avant la soumission ; en cas d'échec, fence recréée signalée
	vkResetFences(vk->logicalDevice, 1, &vk->inFlightFences[frame]);
	VkResult submitResult = vkQueueSubmit(vk->graphicsQueue, 1, &submitInfo, vk->inFlightFences[frame]);
	if(VK_SUCCESS != submitResult)
	{
		if(0 != recreateInFlightFenceSignaled(vk, frame))
			return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
		if(VK_ERROR_DEVICE_LOST == submitResult)
			return CREATE_RETURN_INFO(GRAPHICS_DEVICE_LOST_EXCEPTION);
		fprintf(stderr, "failed to submit the upload command buffer!\n");
		return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
	}
	(void)submit_serials_submit(&(vk->submitSerials), frame);
	result->submitted = 1;
	vk->currentFrame = (frame + 1) % ABYSSAL_MAX_FRAMES_IN_FLIGHT;
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_cmd_bind_vertex_buffers(renderer* r, uint32_t first, uint32_t count, const renderer_buffer* const* buffers,
                                      const uint64_t* offsets)
{
	VkBuffer handles[ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS];
	VkDeviceSize byteOffsets[ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS];
	uint32_t i = 0;
	for(i = 0; i < count && i < ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS; i++)
	{
		handles[i] = buffers[i]->buffer;
		// DYNAMIC: the copy of this frame slot / copie du créneau de la frame
		byteOffsets[i] = offsets[i] + vulkan_buffer_copy_offset(buffers[i], r->vk.currentFrame);
	}
	vkCmdBindVertexBuffers(r->vk.frameCommandBuffer, first, i, handles, byteOffsets);
}

void renderer_cmd_bind_index_buffer(renderer* r, const renderer_buffer* buffer, uint64_t offset, abyssal_engine_index_type type)
{
	vkCmdBindIndexBuffer(r->vk.frameCommandBuffer, buffer->buffer, offset + vulkan_buffer_copy_offset(buffer, r->vk.currentFrame),
	                     (ABYSSAL_INDEX_TYPE_UINT32 == type) ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16);
}

void renderer_cmd_draw_indexed(renderer* r, uint32_t index_count, uint32_t instance_count, uint32_t first_index,
                               int32_t vertex_offset, uint32_t first_instance)
{
	vkCmdDrawIndexed(r->vk.frameCommandBuffer, index_count, instance_count, first_index, vertex_offset, first_instance);
}

AbyssalReturnInfo renderer_frame_end(renderer* r, renderer_frame_result* result)
{
	VulkanDatas* vk = &(r->vk);
	const uint32_t frame = vk->currentFrame;
	const uint32_t imageIndex = vk->frameImageIndex;
	VkResult presentResult;

	result->rendered = 0;
	result->swapchain_recreated = 0;
	result->submitted = 0;
	result->slot = frame;
	if(!vk->frameAcquired)
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	vk->frameAcquired = 0;
	if(vk->framePassOpen)
		renderer_pass_end(r);
	if(VK_SUCCESS != vkEndCommandBuffer(vk->frameCommandBuffer))
	{
		fprintf(stderr, "failed to record command buffer!\n");
		/* Acquire succeeded but no submit will consume the semaphore. */
		(void)recreateImageAvailableSemaphore(vk, frame);
		return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
	}

	VkSubmitInfo submitInfo = { 0 };
	VkSemaphore waitSemaphores[] = { vk->imageAvailableSemaphores[frame] };
	VkPipelineStageFlags waitStages[] = { VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT };
	VkSemaphore signalSemaphores[] = { vk->renderFinishedSemaphores[imageIndex] };
	submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	submitInfo.waitSemaphoreCount = 1;
	submitInfo.pWaitSemaphores = waitSemaphores;
	submitInfo.pWaitDstStageMask = waitStages;
	submitInfo.commandBufferCount = 1;
	submitInfo.pCommandBuffers = &vk->frameCommandBuffer;
	submitInfo.signalSemaphoreCount = 1;
	submitInfo.pSignalSemaphores = signalSemaphores;

	/* Overlap measurement: a submit of another slot still running when this one is issued
	   (only slots whose last serial is not known complete are polled) */
	uint32_t pendingSlots = 0;
	for(uint32_t slot = 0; slot < ABYSSAL_MAX_FRAMES_IN_FLIGHT; slot++)
	{
		if(slot == frame || submit_serials_is_complete(&(vk->submitSerials), vk->submitSerials.slot[slot]))
			continue;
		if(VK_NOT_READY == vkGetFenceStatus(vk->logicalDevice, vk->inFlightFences[slot]))
			pendingSlots++;
		else
			submit_serials_slot_signalled(&(vk->submitSerials), slot);
	}

	/* Reset only immediately before submit; on failure restore signalled. */
	vkResetFences(vk->logicalDevice, 1, &vk->inFlightFences[frame]);
	VkResult submitResult = vkQueueSubmit(vk->graphicsQueue, 1, &submitInfo, vk->inFlightFences[frame]);
	if(VK_SUCCESS != submitResult)
	{
		/*
		 * Fence was reset but never queued: leave it signalled again so the
		 * next frame cannot hang on vkWaitForFences. Acquire semaphore was
		 * not waited — recreate it.
		 */
		if(0 != recreateInFlightFenceSignaled(vk, frame))
			return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
		if(0 != recreateImageAvailableSemaphore(vk, frame))
			return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
		if(VK_ERROR_DEVICE_LOST == submitResult)
			return CREATE_RETURN_INFO(GRAPHICS_DEVICE_LOST_EXCEPTION);
		fprintf(stderr, "failed to submit draw command buffer!\n");
		return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
	}
	// The image is used by this submit until its serial completes / l'image appartient à cette soumission
	const uint64_t serial = submit_serials_submit(&(vk->submitSerials), frame);
	if(NULL != vk->imageSubmitSerials && imageIndex < vk->swapChainImagesCount)
		vk->imageSubmitSerials[imageIndex] = serial;

	VkPresentInfoKHR presentInfo = { 0 };
	VkSwapchainKHR swapChains[] = { vk->swapChain };
	presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
	presentInfo.waitSemaphoreCount = 1;
	presentInfo.pWaitSemaphores = signalSemaphores;
	presentInfo.swapchainCount = 1;
	presentInfo.pSwapchains = swapChains;
	presentInfo.pImageIndices = &imageIndex;
	presentResult = vkQueuePresentKHR(vk->presentationQueue, &presentInfo);

	result->rendered = 1;
	result->submitted = 1;
	vk->frameSubmits++;
	if(0u < pendingSlots)
		vk->overlappedSubmits++;
	vk->currentFrame = (frame + 1) % ABYSSAL_MAX_FRAMES_IN_FLIGHT;

	if(VK_ERROR_OUT_OF_DATE_KHR == presentResult || VK_SUBOPTIMAL_KHR == presentResult || vk->frameRecreateAfterPresent)
	{
		vk->frameRecreateAfterPresent = 0;
		result->swapchain_recreated = 1;
		return recreateSwapchainInFrame(r);
	}
	if(VK_ERROR_SURFACE_LOST_KHR == presentResult)
	{
		renderer_destroy_resources(r);
		return CREATE_RETURN_INFO(GRAPHICS_SURFACE_EXCEPTION);
	}
	if(VK_ERROR_DEVICE_LOST == presentResult)
		return CREATE_RETURN_INFO(GRAPHICS_DEVICE_LOST_EXCEPTION);
	if(VK_SUCCESS != presentResult)
	{
		fprintf(stderr, "vkQueuePresentKHR failed (%d)\n", (int)presentResult);
		return CREATE_RETURN_INFO(GRAPHICS_RENDER_EXCEPTION);
	}
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

void renderer_shutdown(renderer* r)
{
	VulkanDatas* vulkanDatas = &(r->vk);
	renderer_destroy_resources(r);
	if(r->deviceReady)
	{
		destroyDeviceLevelObjects(vulkanDatas);
		r->deviceReady = 0;
	}
	if(!r->instanceReady)
		return;
	printf("Clean AbyssalGraphicEngine\n");
	if(NULL != vulkanDatas->debugReportCallback)
	{
		DestroyDebugReportCallbackEXT(vulkanDatas->instance, *(vulkanDatas->debugReportCallback), NULL);
		free(vulkanDatas->debugReportCallback);
		vulkanDatas->debugReportCallback = NULL;
	}
	vkDestroyInstance(vulkanDatas->instance, NULL);
	vulkanDatas->instance = VK_NULL_HANDLE;
	destroyVulkanDatas(vulkanDatas);
	r->instanceReady = 0;
}

AbyssalReturnInfo renderer_list_gpus(abyssal_engine_gpu* gpus, size_t capacity, size_t* count)
{
	*count = 0;
	const uint32_t apiVersion = negotiateInstanceVersion();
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
	for(i = 0; i < total && i < capacity; i++)
	{
		VkPhysicalDeviceProperties properties;
		vkGetPhysicalDeviceProperties(devices[i], &properties);
		gpus[i].vendor_id = properties.vendorID;
		gpus[i].device_id = properties.deviceID;
		snprintf(gpus[i].name, sizeof(gpus[i].name), "%s", properties.deviceName);
	}
	*count = total;

	free(devices);
	vkDestroyInstance(instance, NULL);
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}
