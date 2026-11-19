/**
 * @file    abyssal_graphic_engine.c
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

#include "abyssal_engine/abyssal_graphic_engine.h"
#include "abyssal_engine/window_layer.h"

/*const int WIDTH = 800;
const int HEIGHT = 600;*/
/* Default swap extent fallback width/height (EN) / Largeur/hauteur de repli (FR). */
static const int WIDTH = 1920;
static const int HEIGHT = 1080;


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
bool checkValidationLayerSupport(const VulkanDatas *vulkanDatas)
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
int createInstance(VulkanDatas *vulkanDatas)
{
	if(enableValidationLayers && !checkValidationLayerSupport(vulkanDatas))
	{
		fprintf(stderr, "validation layers requested, but not available!\n");
		return 4;
	}

	VkInstance *instance = &(vulkanDatas->instance);
	if(vkCreateInstance(&(vulkanDatas->instanceCreateInfo), NULL, instance) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to create instance!\n");
		return 5;
	}
	return 0;
}

/**
 * @brief	Allocate NULL-terminated list of required instance extensions.
 *
 * @par Français
 *		Alloue la liste terminée par NULL des extensions d'instance requises.
 *
 * @note    sizeof(VK_EXT_DEBUG_REPORT_EXTENSION_NAME) is the right size for the
 *          copy: sizeof on a string literal already counts the NUL terminator.
 *
 * @return	Owned char** (GLFW extensions plus debug report if validation on); free with freeRequiredStringArray.
 */
char** getRequiredCreateInfoExtensions()
{
	char** requiredCreateInfoExtensions = NULL;

	unsigned int glfwExtensionCount = 0;
	const char** glfwExtensions;
	glfwExtensions = glfwGetRequiredInstanceExtensions(&glfwExtensionCount);

	if(enableValidationLayers)
		requiredCreateInfoExtensions = (char**)malloc((glfwExtensionCount+2)*sizeof(char*));
	else
		requiredCreateInfoExtensions = (char**)malloc((glfwExtensionCount+1)*sizeof(char*));

	uint32_t i = 0;
	for(i = 0; i < glfwExtensionCount; i++)
	{
		size_t stringSize = strlen(glfwExtensions[i]);
		requiredCreateInfoExtensions[i] = (char*)malloc((stringSize+1)*sizeof(char));
		strcpy(requiredCreateInfoExtensions[i], glfwExtensions[i]);
		requiredCreateInfoExtensions[i][stringSize] = '\0';
	}
	if(enableValidationLayers)
	{
		requiredCreateInfoExtensions[i] = (char*)malloc(sizeof(VK_EXT_DEBUG_REPORT_EXTENSION_NAME)*sizeof(char));
		strcpy(requiredCreateInfoExtensions[i], VK_EXT_DEBUG_REPORT_EXTENSION_NAME);
		i++;
	}
	requiredCreateInfoExtensions[i] = NULL;

	return requiredCreateInfoExtensions;
}

/**
 * @brief	Allocate the Khronos validation layer name list when enabled.
 *
 * @par Français
 *		Alloue la liste du nom de couche Khronos si la validation est active.
 *
 * @return	Owned NULL-terminated char** or NULL when validation is disabled.
 */
char** getRequiredValidationLayers()
{
	if(enableValidationLayers)
	{
		char** requiredValidationLayers = (char**)malloc(2*sizeof(char*));
		requiredValidationLayers[0] = (char*)malloc(sizeof("VK_LAYER_KHRONOS_validation")*sizeof(char));
		strcpy(requiredValidationLayers[0], "VK_LAYER_KHRONOS_validation");
		requiredValidationLayers[1] = NULL;
		return requiredValidationLayers;
	}
	return NULL;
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
char** getRequiredDeviceExtensions()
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
void freeRequiredStringArray(char** requiredValidationLayers)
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
void pushInStringArray(StringArray* stringArray, const char* string)
{
	if(NULL == stringArray || NULL == string)
		return;
	if(NULL == stringArray->strings && 0 == stringArray->count)
	{
		stringArray->strings = (char**)malloc(sizeof(char*));
	}
	stringArray->count++;
	stringArray->strings = (char**)realloc(stringArray->strings, (stringArray->count)*sizeof(char*));
	size_t stringLength = strlen(string);
	(stringArray->strings)[stringArray->count-1] = (char*)malloc((stringLength+1)*sizeof(char));
	strcpy((stringArray->strings)[stringArray->count-1], string);
	(stringArray->strings)[stringArray->count-1][stringLength] = '\0';
}

/**
 * @brief	Free all strings and the pointer table of a StringArray.
 *
 * @par Français
 *		Libère toutes les chaînes et le tableau de pointeurs d'un StringArray.
 *
 * @param[in,out]	stringArray	Array to clear; count set to 0.
 */
void freeStringArray(StringArray* stringArray)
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
 * @brief	Print each entry of a StringArray to stdout.
 *
 * @par Français
 *		Affiche chaque entrée d'un StringArray sur stdout.
 *
 * @param[in]	stringArray	Array to print.
 */
void printStringArray(StringArray* stringArray)
{
	if(NULL == stringArray)
		return;
	int i=0;
	for(i=0; i < stringArray->count; i++)
	{
		printf("%i : %s\n", i, stringArray->strings[i]);
	}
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
void initStringArray(StringArray* stringArray, char** (*callback)())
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
	//printStringArray(deviceExtensions);
	int i=0;
	for(i=0; NULL != requiredDeviceExtensions[i]; i++)
	{
		pushInStringArray(stringArray, requiredDeviceExtensions[i]);
	}
	freeRequiredStringArray(requiredDeviceExtensions);
}

/**
 * @brief	Deep-copy StringArray entries into a new char** (not NULL-terminated).
 *
 * @par Français
 *		Copie profonde des entrées StringArray dans un nouveau char** (non NULL-terminé).
 *
 * @param[in]	stringArray	Source array.
 *
 * @return	Owned char** of count entries, or NULL if source empty.
 */
char** duplicateStringsFromStringArray(const StringArray* stringArray)
{
	if(NULL == stringArray || NULL==stringArray->strings)
		return NULL;

	char** result = (char**)malloc((stringArray->count)*sizeof(char*));
	int i = 0;
	for(i = 0; i < stringArray->count; i++)
	{
		size_t stringSize = strlen(stringArray->strings[i]);
		result[i] = (char*) malloc((stringSize+1)*sizeof(char));
		strcpy(result[i], stringArray->strings[i]);
		result[i][stringSize] = '\0';
	}
	return result;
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
void initVkInstanceCreateInfoExtensions(VkInstanceCreateInfo *instanceCreateInfo, VulkanDatas *vulkanDatas)
{
	if(NULL == vulkanDatas || NULL == vulkanDatas->createInfoExtensions.strings || 0 == vulkanDatas->createInfoExtensions.count)
		return;

	//char** extensions = duplicateStringsFromStringArray(&(vulkanDatas->createInfoExtensions));
	//instanceCreateInfo->enabledExtensionCount = vulkanDatas->createInfoExtensions.count;
	//instanceCreateInfo->ppEnabledExtensionNames = extensions;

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
void initVkInstanceCreateInfoValidationLayers(VkInstanceCreateInfo *instanceCreateInfo, VulkanDatas *vulkanDatas)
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
 * @return	Filled VkApplicationInfo (apiVersion 1.3.290).
 */
VkApplicationInfo _initVkApplicationInfo()
{
	VkApplicationInfo applicationInfo = {};
	applicationInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	applicationInfo.pNext = NULL;
	applicationInfo.pApplicationName = "Simple Triangle";
	applicationInfo.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
	applicationInfo.pEngineName = "Abyssal Engine";
	applicationInfo.engineVersion = VK_MAKE_VERSION(1, 0, 0);
	applicationInfo.apiVersion = VK_MAKE_VERSION(1, 3, 290); //VK_API_VERSION_1_0; //VK_MAKE_VERSION(1, 0, 0);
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
VkApplicationInfo createVkApplicationInfo()
{
	return _initVkApplicationInfo();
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
VkInstanceCreateInfo _initVkInstanceCreateInfo(const VkApplicationInfo *applicationInfo)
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
VkInstanceCreateInfo createVkInstanceCreateInfo(VulkanDatas *vulkanDatas)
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
VkDebugReportCallbackCreateInfoEXT initVkDebugReportCallbackCreateInfoEXT()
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
VkDebugReportCallbackCreateInfoEXT createVkDebugReportCallbackCreateInfoEXT()
{
	return initVkDebugReportCallbackCreateInfoEXT();
}

/**
 * @brief	Populate extension/layer lists and instance-related create infos.
 *
 * @par Français
 *		Remplit listes d'extensions/couches et create-infos liés à l'instance.
 *
 * @param[in,out]	vulkanDatas	Vulkan state to initialize.
 */
void _initVulkanDatas(VulkanDatas *vulkanDatas)
{
	initStringArray(&(vulkanDatas->createInfoExtensions), &getRequiredCreateInfoExtensions);
	initStringArray(&(vulkanDatas->validationLayers), &getRequiredValidationLayers);
	initStringArray(&(vulkanDatas->deviceExtensions), &getRequiredDeviceExtensions);
	/*printStringArray(&(vulkanDatas->createInfoExtensions));
	printStringArray(&(vulkanDatas->validationLayers));
	printStringArray(&(vulkanDatas->deviceExtensions));*/
	vulkanDatas->applicationInfo = createVkApplicationInfo();
	vulkanDatas->instanceCreateInfo = createVkInstanceCreateInfo(vulkanDatas);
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
void DestroyDebugReportCallbackEXT(VkInstance instance, VkDebugReportCallbackEXT callback, const VkAllocationCallbacks* pAllocator)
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
int setupDebugCallback(VulkanDatas* vulkanDatas)
{
	if(!enableValidationLayers)
		return 0;
	vulkanDatas->debugReportCallback = (VkDebugReportCallbackEXT*)malloc(sizeof(VkDebugReportCallbackEXT));

	if(CreateDebugReportCallbackEXT(vulkanDatas->instance, &(vulkanDatas->debugReportCallbackCreateInfo), NULL, vulkanDatas->debugReportCallback) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to set up debug callback!\n");
		return 6;
	}
	return 0;
}

/*int createSurface(VulkanDatas* vulkanDatas, GlfwDatas* glfwDatas)
{
	if(glfwCreateWindowSurface(vulkanDatas->instance, glfwDatas->window, NULL, &(vulkanDatas->surface)) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to create window surface!\n");
		return 7;
	}
	return 0;
}*/

/* ------------------------------------------------------------------ */
/* Physical device pick & queue families (EN / FR)                    */
/* ------------------------------------------------------------------ */

/**
 * @brief	Return whether both graphics and presentation family indices are set.
 *
 * @par Français
 *		Indique si les indices des familles graphique et présentation sont fixés.
 *
 * @warning Compares uint32_t indices with >= 0 (always true for unsigned).
 *
 * @param[in]	queueFamilyIndices	Indices to test (uses >= 0).
 *
 * @return	true if both families look valid.
 */
bool isCompleteQueueFamilyIndices(QueueFamilyIndices queueFamilyIndices)
{
	return queueFamilyIndices.graphicsFamily >= 0 && queueFamilyIndices.presentationFamily >= 0;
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
void vkuGetPhysicalDeviceQueueFamilyProperties(const VkPhysicalDevice device, uint32_t* queueFamilyPropertiesCount, VkQueueFamilyProperties** queueFamilyProperties)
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
QueueFamilyIndices findRequiredQueueFamilyIndicesFromDevice(VkPhysicalDevice device, VulkanDatas* vulkanDatas)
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
VkResult vkuEnumerateDeviceExtensionProperties(const VkPhysicalDevice device, uint32_t* extensionPropertiesCount, VkExtensionProperties** extensionProperties)
{
	VkResult result; //<- Will contains results of Vulkan functions
	result = vkEnumerateDeviceExtensionProperties(device, NULL, extensionPropertiesCount, NULL);
	if(result != VK_SUCCESS)
		return result;

	*extensionProperties = (VkExtensionProperties*) malloc((*extensionPropertiesCount) * sizeof(VkExtensionProperties));
	result = vkEnumerateDeviceExtensionProperties(device, NULL, extensionPropertiesCount, *extensionProperties);
	if(result != VK_SUCCESS)
		free(*extensionProperties);
	return result;
}

/**
 * @brief	Verify the device exposes every required device extension.
 *
 * @par Français
 *		Vérifie que le device expose chaque extension de périphérique requise.
 *
 * @param[in]	device	Physical device.
 * @param[in]	vulkanDatas	Holds deviceExtensions list.
 *
 * @return	true if all required extensions are present.
 */
bool checkDeviceExtensionSupport(VkPhysicalDevice device, VulkanDatas *vulkanDatas)
{
	uint32_t deviceExtensionPropertiesCount;
	VkExtensionProperties* devicExtensionProperties;
	if(VK_SUCCESS != vkuEnumerateDeviceExtensionProperties(device, &deviceExtensionPropertiesCount, &devicExtensionProperties))
	{
		fprintf(stderr, "failed enumerate device extension properties!");
		return false;
	}

	//char** requiredDeviceExtensions = vulkanDatas->deviceExtensions.strings;
	int i=0;
	uint32_t j=0;
	for(i=0; i < vulkanDatas->deviceExtensions.count; i++)
	{
		bool extensionFound = false;
		for(j=0; j < deviceExtensionPropertiesCount; j++)
		{
			if(0==strcmp((devicExtensionProperties[j]).extensionName,  vulkanDatas->deviceExtensions.strings[i]))
			{
				extensionFound = true;
				break;
			}
		}
		if(!extensionFound)
			return false;
	}
	free(devicExtensionProperties);
	return true;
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
VkResult vkuEnumeratePhysicalDeviceSurfaceFormatsKHR(const VkPhysicalDevice device, VkSurfaceKHR surface, uint32_t* surfaceFormatsCount, VkSurfaceFormatKHR** surfaceFormats)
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
VkResult vkuEnumeratePhysicalDeviceSurfacePresentModesKHR(const VkPhysicalDevice device, VkSurfaceKHR surface, uint32_t* presentModesCount, VkPresentModeKHR** presentModes)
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
SwapChainSupportDetails initSwapChainSupportDetails(VkPhysicalDevice device, VulkanDatas* vulkanDatas)
{
	SwapChainSupportDetails swapChainSupportDetails;

	vkGetPhysicalDeviceSurfaceCapabilitiesKHR(device, vulkanDatas->surface, &swapChainSupportDetails.capabilities);

	/*uint32_t formatCount;
	vkGetPhysicalDeviceSurfaceFormatsKHR(device, *(glfwDatas->surface), &formatCount, NULL);

	if(formatCount != 0)
	{
		swapChainSupportDetails.formats.resize(formatCount);
		vkGetPhysicalDeviceSurfaceFormatsKHR(device, *(glfwDatas->surface), &formatCount, swapChainSupportDetails.formats.data());
	}*/

	if(VK_SUCCESS != vkuEnumeratePhysicalDeviceSurfaceFormatsKHR(device, vulkanDatas->surface, &(swapChainSupportDetails.surfaceFormatsCount), &(swapChainSupportDetails.surfaceFormats)))
	{
		fprintf(stderr, "failed to enumerate physical device surface formats!");
		return swapChainSupportDetails; //TO CHANGE
	}


	/*uint32_t presentModeCount;
	vkGetPhysicalDeviceSurfacePresentModesKHR(device, *(glfwDatas->surface), &presentModeCount, NULL);

	if(presentModeCount != 0)
	{
		swapChainSupportDetails.presentModes.resize(presentModeCount);
		vkGetPhysicalDeviceSurfacePresentModesKHR(device, *(glfwDatas->surface), &presentModeCount, swapChainSupportDetails.presentModes.data());
	}*/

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
void destroySwapChainSupportDetails(SwapChainSupportDetails* swapChainSupportDetails)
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
bool isDeviceSuitable(VkPhysicalDevice device, VulkanDatas *vulkanDatas)
{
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
 * @return	0 on success; 8/9 enumerate failure; 10 if none suitable.
 */
int pickPhysicalDevice(VulkanDatas *vulkanDatas)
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
	for(i = 0; i < count; i++)
	{
		vkGetPhysicalDeviceProperties((vulkanDatas->physicalDevices)[i], &(properties[i]));
		descriptions[i].vendorID = properties[i].vendorID;
		descriptions[i].deviceID = properties[i].deviceID;
		descriptions[i].name = properties[i].deviceName;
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
VkDeviceQueueCreateInfo initVkDeviceQueueCreateInfo(uint32_t queueFamilyIndex, uint32_t queueCount, float* queuePrioritiesArray)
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
VkDeviceCreateInfo initVkDeviceCreateInfo()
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
void initVkDeviceCreateInfoEnabledExtensions(VkDeviceCreateInfo *deviceCreateInfo, VulkanDatas *vulkanDatas)
{
	if(NULL == vulkanDatas || NULL == vulkanDatas->deviceExtensions.strings || 0 == vulkanDatas->deviceExtensions.count)
		return;

	deviceCreateInfo->enabledExtensionCount = vulkanDatas->deviceExtensions.count;
	deviceCreateInfo->ppEnabledExtensionNames = (const char * const*)vulkanDatas->deviceExtensions.strings;
}

/**
 * @brief	Attach validationLayers list to the device create-info.
 *
 * @par Français
 *		Attache la liste validationLayers au create-info du device.
 *
 * @param[in,out]	deviceCreateInfo	Create info to update.
 * @param[in]	vulkanDatas	Source layer list.
 */
void initVkDeviceCreateInfoEnabledLayers(VkDeviceCreateInfo *deviceCreateInfo, VulkanDatas *vulkanDatas)
{
	if(NULL == vulkanDatas || NULL == vulkanDatas->validationLayers.strings || 0 == vulkanDatas->validationLayers.count)
		return;

	deviceCreateInfo->enabledLayerCount = vulkanDatas->validationLayers.count;
	deviceCreateInfo->ppEnabledLayerNames = (const char * const*)vulkanDatas->validationLayers.strings;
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
uint32_t* pushBackSet(uint32_t** array, uint32_t* currentArraySize, uint32_t newValue)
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
DeviceQueueCreateInfoArray createRequiredDeviceQueueCreateInfoArray(VulkanDatas *vulkanDatas)
{
	QueueFamilyIndices queueFamilyIndices = vulkanDatas->queueFamilyIndices;

	DeviceQueueCreateInfoArray requiredDeviceQueueCreateInfoArray = {};

	uint32_t* queueFamilyIndexSet = NULL;
	queueFamilyIndexSet = pushBackSet(&queueFamilyIndexSet, &(requiredDeviceQueueCreateInfoArray.count), queueFamilyIndices.graphicsFamily);
	queueFamilyIndexSet = pushBackSet(&queueFamilyIndexSet, &(requiredDeviceQueueCreateInfoArray.count), queueFamilyIndices.presentationFamily);

	float queuePriority []= { 1.0f };
	requiredDeviceQueueCreateInfoArray.deviceQueueCreateInfos = (VkDeviceQueueCreateInfo*)malloc(requiredDeviceQueueCreateInfoArray.count*sizeof(VkDeviceQueueCreateInfo));
	uint32_t i=0;
	for(i=0; i < requiredDeviceQueueCreateInfoArray.count; i++)
	{
		requiredDeviceQueueCreateInfoArray.deviceQueueCreateInfos[i] = initVkDeviceQueueCreateInfo(queueFamilyIndexSet[i], 1, queuePriority);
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
void initVkDeviceCreateInfoQueueCreateInfos(VkDeviceCreateInfo *deviceCreateInfo, VulkanDatas *vulkanDatas)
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
VkDeviceCreateInfo createVkDeviceCreateInfo(VulkanDatas *vulkanDatas)
{
	VkDeviceCreateInfo deviceCreateInfo = initVkDeviceCreateInfo();

	initVkDeviceCreateInfoQueueCreateInfos(&deviceCreateInfo, vulkanDatas);
	initVkDeviceCreateInfoEnabledExtensions(&deviceCreateInfo, vulkanDatas);
	initVkDeviceCreateInfoEnabledLayers(&deviceCreateInfo, vulkanDatas);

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
void initDeviceQueueCreateInfoArray(VulkanDatas *vulkanDatas)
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
void destroyDeviceQueueCreateInfoArray(VulkanDatas *vulkanDatas)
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
void initDeviceCreateInfo(VulkanDatas *vulkanDatas)
{
	vulkanDatas->deviceCreateInfo = createVkDeviceCreateInfo(vulkanDatas);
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
int createLogicalDeviceWithQueues(VulkanDatas *vulkanDatas)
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
VkSurfaceFormatKHR chooseSwapSurfaceFormat(VkSurfaceFormatKHR* availableFormats, uint32_t availableFormatsCount)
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
VkPresentModeKHR chooseSwapPresentMode(VkPresentModeKHR* availablePresentModes, uint32_t availablePresentModessCount)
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
 * @brief	Pick swapchain extent from surface caps or WIDTH/HEIGHT clamped.
 *
 * @par Français
 *		Choisit l'étendue swapchain depuis les caps ou WIDTH/HEIGHT bornés.
 *
 * @param[in]	capabilities	Surface capabilities.
 *
 * @return	VkExtent2D to use for the swapchain.
 */
VkExtent2D chooseSwapExtent(const VkSurfaceCapabilitiesKHR* capabilities)
{
	if(capabilities->currentExtent.width != ((uint32_t)~0))
	{
		return capabilities->currentExtent;
	}
	else
	{
		VkExtent2D actualExtent = { WIDTH, HEIGHT };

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
VkResult vkuEnumerateSwapchainImagesKHR(const VkDevice device, VkSwapchainKHR swapchain, uint32_t* swapchainImageCount, VkImage** swapchainImage)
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
VkSwapchainCreateInfoKHR initVkSwapchainCreateInfoKHR(VkSurfaceKHR surface, VkSurfaceFormatKHR surfaceFormat, VkPresentModeKHR presentMode, VkExtent2D extent, uint32_t imageCount, VkSurfaceTransformFlagBitsKHR currentTransform)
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
VkSwapchainCreateInfoKHR createVkSwapchainCreateInfoKHR(VulkanDatas *vulkanDatas)// VkSurfaceKHR surface, VkSurfaceFormatKHR surfaceFormat, VkPresentModeKHR presentMode, VkExtent2D extent, uint32_t imageCount, VkSurfaceTransformFlagBitsKHR currentTransform)
{
	SwapChainSupportDetails swapChainSupportDetails = initSwapChainSupportDetails(vulkanDatas->physicalDevices[vulkanDatas->pickedPhysicalDevice], vulkanDatas);

	VkSurfaceFormatKHR surfaceFormat = chooseSwapSurfaceFormat(swapChainSupportDetails.surfaceFormats, swapChainSupportDetails.surfaceFormatsCount);
	VkPresentModeKHR presentMode = chooseSwapPresentMode(swapChainSupportDetails.presentModes, swapChainSupportDetails.presentModesCount);
	VkExtent2D extent = chooseSwapExtent(&(swapChainSupportDetails.capabilities));

	uint32_t imageCount = swapChainSupportDetails.capabilities.minImageCount + 1;
	if(swapChainSupportDetails.capabilities.maxImageCount > 0 && imageCount > swapChainSupportDetails.capabilities.maxImageCount)
	{
		imageCount = swapChainSupportDetails.capabilities.maxImageCount;
	}


	VkSwapchainCreateInfoKHR swapchainCreateInfo = initVkSwapchainCreateInfoKHR(vulkanDatas->surface, surfaceFormat, presentMode, extent, imageCount, swapChainSupportDetails.capabilities.currentTransform);

	QueueFamilyIndices indices = vulkanDatas->queueFamilyIndices;
	uint32_t queueFamilyIndices[] = { (uint32_t) indices.graphicsFamily, (uint32_t) indices.presentationFamily };

	if(indices.graphicsFamily != indices.presentationFamily)
	{
		swapchainCreateInfo.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
		swapchainCreateInfo.queueFamilyIndexCount = 2;
		swapchainCreateInfo.pQueueFamilyIndices = queueFamilyIndices;
	}
	else
	{
		swapchainCreateInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
	}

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
void initSwapchainCreateInfo(VulkanDatas *vulkanDatas)
{
	vulkanDatas->swapchainCreateInfo =  createVkSwapchainCreateInfoKHR(vulkanDatas);//*(glfwDatas->surface), surfaceFormat, presentMode, extent, imageCount, swapChainSupportDetails.capabilities.currentTransform);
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
int createSwapChain(VulkanDatas *vulkanDatas)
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
int createImageViews(VulkanDatas *vulkanDatas)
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
int createRenderPass(VulkanDatas *vulkanDatas)
{
	VkAttachmentDescription colorAttachment = { };
	colorAttachment.format = vulkanDatas->swapChainImageFormat;
	colorAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
	colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
	colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	colorAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	colorAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
	colorAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	colorAttachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

	VkAttachmentReference colorAttachmentRef = { };
	colorAttachmentRef.attachment = 0;
	colorAttachmentRef.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

	VkSubpassDescription subpass = { };
	subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
	subpass.colorAttachmentCount = 1;
	subpass.pColorAttachments = &colorAttachmentRef;

	VkSubpassDependency dependency = { };
	dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
	dependency.dstSubpass = 0;
	dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
	dependency.srcAccessMask = 0;
	dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
	dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

	VkRenderPassCreateInfo renderPassInfo = { };
	renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
	renderPassInfo.attachmentCount = 1;
	renderPassInfo.pAttachments = &colorAttachment;
	renderPassInfo.subpassCount = 1;
	renderPassInfo.pSubpasses = &subpass;
	renderPassInfo.dependencyCount = 1;
	renderPassInfo.pDependencies = &dependency;

	if(vkCreateRenderPass(vulkanDatas->logicalDevice, &renderPassInfo, NULL, &(vulkanDatas->renderPass)) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to create render pass!\n");
		return 15;
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* Graphics pipeline & shaders (EN / FR)                              */
/* ------------------------------------------------------------------ */

/**
 * @brief	Load a binary SPIR-V file into a malloc'd buffer.
 *
 * @par Français
 *		Charge un fichier SPIR-V binaire dans un tampon malloc.
 *
 * @param[in]	filename	Path to .spv file.
 * @param[out]	fileSize	Receives byte size.
 *
 * @return	Owned uint32_t* buffer, or NULL on failure.
 */
uint32_t* readSPIRVFile(const char* filename, size_t* fileSize)
{
	FILE* file = fopen(filename, "rb");
	if (!file)
	{
		fprintf(stderr, "Failed to open file: %s\n", filename);
		return NULL;
	}

	// Obtenir la taille du fichier
	fseek(file, 0, SEEK_END);
	*fileSize = ftell(file);
	rewind(file);

	// Lire le contenu du fichier
	uint32_t* buffer = (uint32_t*)malloc(*fileSize);
	if (!buffer)
	{
		fprintf(stderr, "Failed to allocate memory for SPIR-V file.\n");
		fclose(file);
		return NULL;
	}
	fread(buffer, 1, *fileSize, file);
	fclose(file);

	return buffer;
}

/**
 * @brief	Create a VkShaderModule from SPIR-V bytes.
 *
 * @par Français
 *		Crée un VkShaderModule à partir d'octets SPIR-V.
 *
 * @param[in]	device	Logical device.
 * @param[in]	code	SPIR-V words.
 * @param[in]	fileSize	Byte size of code.
 *
 * @return	Shader module handle (may be undefined on failure; //TOCHANGE).
 */
VkShaderModule createShaderModule(VkDevice device, const uint32_t* code, size_t fileSize)
{
	VkShaderModuleCreateInfo createInfo = { };
	createInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
	createInfo.codeSize = fileSize;
	createInfo.pCode = code;

	VkShaderModule shaderModule;
	if(vkCreateShaderModule(device, &createInfo, NULL, &shaderModule) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to create shader module!\n");
		return shaderModule; //TOCHANGE
	}

	return shaderModule;
}

/**
 * @brief	Load triangle shaders and create layout plus graphics pipeline.
 *
 * @par Français
 *		Charge les shaders triangle et crée layout plus pipeline graphique.
 *
 * @warning Shader modules/code not checked for NULL before use.
 * @warning Missing return code 16 in the error sequence.
 *
 * @param[in,out]	vulkanDatas	Receives pipelineLayout and graphicsPipeline.
 *
 * @return	0 on success; 17 layout failure; 18 pipeline failure.
 */
int createGraphicsPipeline(VulkanDatas *vulkanDatas)
{
	size_t vertShaderFileSize = 0;
	size_t fragShaderFileSize = 0;
	const char* shadersDir = (NULL != vulkanDatas->shadersDir && '\0' != vulkanDatas->shadersDir[0]) ? vulkanDatas->shadersDir : "res/shaders";
	char vertShaderPath[1024];
	char fragShaderPath[1024];
	snprintf(vertShaderPath, sizeof(vertShaderPath), "%s/triangle.vert.spv", shadersDir);
	snprintf(fragShaderPath, sizeof(fragShaderPath), "%s/base.frag.spv", shadersDir);
	uint32_t* vertShaderCode = readSPIRVFile(vertShaderPath, &vertShaderFileSize);
	uint32_t* fragShaderCode = readSPIRVFile(fragShaderPath, &fragShaderFileSize);
	if(NULL == vertShaderCode || NULL == fragShaderCode)
	{
		// Missing shader: fail instead of creating a module from NULL
		// Shader manquant : échec au lieu de créer un module depuis NULL
		free(vertShaderCode);
		free(fragShaderCode);
		return 16;
	}

	VkShaderModule vertShaderModule = createShaderModule(vulkanDatas->logicalDevice, vertShaderCode, vertShaderFileSize);
	VkShaderModule fragShaderModule = createShaderModule(vulkanDatas->logicalDevice, fragShaderCode, fragShaderFileSize);

	free(vertShaderCode);
	free(fragShaderCode);

	VkPipelineShaderStageCreateInfo vertShaderStageInfo = { };
	vertShaderStageInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	vertShaderStageInfo.stage = VK_SHADER_STAGE_VERTEX_BIT;
	vertShaderStageInfo.module = vertShaderModule;
	vertShaderStageInfo.pName = "main";

	VkPipelineShaderStageCreateInfo fragShaderStageInfo = { };
	fragShaderStageInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	fragShaderStageInfo.stage = VK_SHADER_STAGE_FRAGMENT_BIT;
	fragShaderStageInfo.module = fragShaderModule;
	fragShaderStageInfo.pName = "main";

	VkPipelineShaderStageCreateInfo shaderStages[] = { vertShaderStageInfo, fragShaderStageInfo };

	VkPipelineVertexInputStateCreateInfo vertexInputInfo = { };
	vertexInputInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
	vertexInputInfo.vertexBindingDescriptionCount = 0;
	vertexInputInfo.vertexAttributeDescriptionCount = 0;

	VkPipelineInputAssemblyStateCreateInfo inputAssembly = { };
	inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
	inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	inputAssembly.primitiveRestartEnable = VK_FALSE;

	VkViewport viewport = { };
	viewport.x = 0.0f;
	viewport.y = 0.0f;
	viewport.width = (float) vulkanDatas->swapChainExtent.width;
	viewport.height = (float) vulkanDatas->swapChainExtent.height;
	viewport.minDepth = 0.0f;
	viewport.maxDepth = 1.0f;

	VkRect2D scissor = { 0 };
	scissor.extent = vulkanDatas->swapChainExtent;

	VkPipelineViewportStateCreateInfo viewportState = { };
	viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
	viewportState.viewportCount = 1;
	viewportState.pViewports = &viewport;
	viewportState.scissorCount = 1;
	viewportState.pScissors = &scissor;

	VkPipelineRasterizationStateCreateInfo rasterizer = { };
	rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
	rasterizer.depthClampEnable = VK_FALSE;
	rasterizer.rasterizerDiscardEnable = VK_FALSE;
	rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
	rasterizer.lineWidth = 1.0f;
	rasterizer.cullMode = VK_CULL_MODE_BACK_BIT;
	rasterizer.frontFace = VK_FRONT_FACE_CLOCKWISE;
	rasterizer.depthBiasEnable = VK_FALSE;

	VkPipelineMultisampleStateCreateInfo multisampling = { };
	multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
	multisampling.sampleShadingEnable = VK_FALSE;
	multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

	VkPipelineColorBlendAttachmentState colorBlendAttachment = { };
	colorBlendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
	colorBlendAttachment.blendEnable = VK_FALSE;

	VkPipelineColorBlendStateCreateInfo colorBlending = { };
	colorBlending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
	colorBlending.logicOpEnable = VK_FALSE;
	colorBlending.logicOp = VK_LOGIC_OP_COPY;
	colorBlending.attachmentCount = 1;
	colorBlending.pAttachments = &colorBlendAttachment;
	colorBlending.blendConstants[0] = 0.0f;
	colorBlending.blendConstants[1] = 0.0f;
	colorBlending.blendConstants[2] = 0.0f;
	colorBlending.blendConstants[3] = 0.0f;

	VkPipelineLayoutCreateInfo pipelineLayoutInfo = { };
	pipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
	pipelineLayoutInfo.setLayoutCount = 0;
	pipelineLayoutInfo.pushConstantRangeCount = 0;

	if(vkCreatePipelineLayout(vulkanDatas->logicalDevice, &pipelineLayoutInfo, NULL, &(vulkanDatas->pipelineLayout)) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to create pipeline layout!\n");
		return 17;
	}

	VkGraphicsPipelineCreateInfo pipelineInfo = { };
	pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
	pipelineInfo.stageCount = 2;
	pipelineInfo.pStages = shaderStages;
	pipelineInfo.pVertexInputState = &vertexInputInfo;
	pipelineInfo.pInputAssemblyState = &inputAssembly;
	pipelineInfo.pViewportState = &viewportState;
	pipelineInfo.pRasterizationState = &rasterizer;
	pipelineInfo.pMultisampleState = &multisampling;
	pipelineInfo.pColorBlendState = &colorBlending;
	pipelineInfo.layout = vulkanDatas->pipelineLayout;
	pipelineInfo.renderPass = vulkanDatas->renderPass;
	pipelineInfo.subpass = 0;
	pipelineInfo.basePipelineHandle = VK_NULL_HANDLE;

	if(vkCreateGraphicsPipelines(vulkanDatas->logicalDevice, VK_NULL_HANDLE, 1, &pipelineInfo, NULL, &(vulkanDatas->graphicsPipeline)) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to create graphics pipeline!\n");
		return 18;
	}


	vkDestroyShaderModule(vulkanDatas->logicalDevice, fragShaderModule, NULL);
	vkDestroyShaderModule(vulkanDatas->logicalDevice, vertShaderModule, NULL);

	return 0;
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
int createFramebuffers(VulkanDatas *vulkanDatas)
{
	vulkanDatas->swapChainFramebuffers=(VkFramebuffer*)malloc((vulkanDatas->swapChainImageViewsCount)*sizeof(VkFramebuffer));
	vulkanDatas->swapChainFramebuffersCount = vulkanDatas->swapChainImageViewsCount;

	size_t i = 0;
	for(i = 0; i < vulkanDatas->swapChainFramebuffersCount; i++)
	{
		VkImageView attachments[] = { vulkanDatas->swapChainImageViews[i] };

		VkFramebufferCreateInfo framebufferInfo = {};
		framebufferInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
		framebufferInfo.renderPass = vulkanDatas->renderPass;
		framebufferInfo.attachmentCount = 1;
		framebufferInfo.pAttachments = attachments;
		framebufferInfo.width = vulkanDatas->swapChainExtent.width;
		framebufferInfo.height = vulkanDatas->swapChainExtent.height;
		framebufferInfo.layers = 1;

		if(vkCreateFramebuffer(vulkanDatas->logicalDevice, &framebufferInfo, NULL, &vulkanDatas->swapChainFramebuffers[i]) != VK_SUCCESS)
		{
			fprintf(stderr, "failed to create framebuffer!\n");
			return 19;
		}
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* Command pool and buffers (EN / FR)                                 */
/* ------------------------------------------------------------------ */

/**
 * @brief	Create a command pool for the graphics queue family.
 *
 * @par Français
 *		Crée un pool de commandes pour la famille de file graphique.
 *
 * @param[in,out]	vulkanDatas	Receives commandPool.
 *
 * @return	0 on success; 20 on failure.
 */
int createCommandPool(VulkanDatas *vulkanDatas)
{
	QueueFamilyIndices queueFamilyIndices = vulkanDatas->queueFamilyIndices;

	VkCommandPoolCreateInfo poolInfo = {};
	poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
	poolInfo.queueFamilyIndex = queueFamilyIndices.graphicsFamily;

	if(vkCreateCommandPool(vulkanDatas->logicalDevice, &poolInfo, NULL, &(vulkanDatas->commandPool)) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to create command pool!\n");
		return 20;
	}
	return 0;
}

/**
 * @brief	Allocate and record primary command buffers (clear, bind, draw 3).
 *
 * @par Français
 *		Alloue et enregistre des command buffers primaires (clear, bind, draw 3).
 *
 * @param[in,out]	vulkanDatas	Receives commandBuffers array.
 *
 * @return	0 on success; 21 allocate failure; 22 record failure.
 */
int createCommandBuffers(VulkanDatas *vulkanDatas)
{
	vulkanDatas->commandBuffers=(VkCommandBuffer*)malloc((vulkanDatas->swapChainImageViewsCount)*sizeof(VkCommandBuffer));
	vulkanDatas->commandBuffersCount = vulkanDatas->swapChainImageViewsCount;

	VkCommandBufferAllocateInfo allocInfo = {};
	allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	allocInfo.commandPool = vulkanDatas->commandPool;
	allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	allocInfo.commandBufferCount = (uint32_t) vulkanDatas->commandBuffersCount;

	if(vkAllocateCommandBuffers(vulkanDatas->logicalDevice, &allocInfo, vulkanDatas->commandBuffers) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to allocate command buffers!\n");
		return 21;
	}

	size_t i = 0;
	for(i = 0; i < vulkanDatas->commandBuffersCount; i++)
	{
		VkCommandBufferBeginInfo beginInfo = {};
		beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
		beginInfo.flags = VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT;

		vkBeginCommandBuffer(vulkanDatas->commandBuffers[i], &beginInfo);

		VkRenderPassBeginInfo renderPassInfo = { 0 };
		renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
		renderPassInfo.renderPass = vulkanDatas->renderPass;
		renderPassInfo.framebuffer = vulkanDatas->swapChainFramebuffers[i];
		renderPassInfo.renderArea.extent = vulkanDatas->swapChainExtent;

		VkClearValue clearColor =  { 0 };
		clearColor.color.float32[3] = 1.0f; // Alpha
		renderPassInfo.clearValueCount = 1;
		renderPassInfo.pClearValues = &clearColor;

		vkCmdBeginRenderPass(vulkanDatas->commandBuffers[i], &renderPassInfo, VK_SUBPASS_CONTENTS_INLINE);

		vkCmdBindPipeline(vulkanDatas->commandBuffers[i], VK_PIPELINE_BIND_POINT_GRAPHICS, vulkanDatas->graphicsPipeline);

		vkCmdDraw(vulkanDatas->commandBuffers[i], 3, 1, 0, 0);

		vkCmdEndRenderPass(vulkanDatas->commandBuffers[i]);

		if(vkEndCommandBuffer(vulkanDatas->commandBuffers[i]) != VK_SUCCESS)
		{
			fprintf(stderr, "failed to record command buffer!\n");
			return 22;
		}
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* Semaphores and draw (EN / FR)                                      */
/* ------------------------------------------------------------------ */

/**
 * @brief	Create image-available and render-finished semaphores.
 *
 * @par Français
 *		Crée les sémaphores image-available et render-finished.
 *
 * @param[in,out]	vulkanDatas	Receives both semaphore handles.
 *
 * @return	0 on success; 23 on failure.
 */
int createSemaphores(VulkanDatas *vulkanDatas)
{
	VkSemaphoreCreateInfo semaphoreInfo = { };
	semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

	if(vkCreateSemaphore(vulkanDatas->logicalDevice, &semaphoreInfo, NULL, &(vulkanDatas->imageAvailableSemaphore)) != VK_SUCCESS
	|| vkCreateSemaphore(vulkanDatas->logicalDevice, &semaphoreInfo, NULL, &(vulkanDatas->renderFinishedSemaphore)) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to create semaphores!\n");
		return 23;
	}
	return 0;
}

/**
 * @brief	Acquire swapchain image, submit draw, present, then wait idle.
 *
 * @par Français
 *		Acquiert une image, soumet le draw, présente, puis attend idle.
 *
 * @param[in,out]	vulkanDatas	Uses queues, swapchain, command buffers, semaphores.
 *
 * @return	0 on success; 24 if vkQueueSubmit fails.
 */
int drawFrame(VulkanDatas *vulkanDatas)
{
	uint32_t imageIndex;
	vkAcquireNextImageKHR(vulkanDatas->logicalDevice, vulkanDatas->swapChain, UINT64_MAX, vulkanDatas->imageAvailableSemaphore, VK_NULL_HANDLE, &imageIndex);

	VkSubmitInfo submitInfo = { };
	submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;

	VkSemaphore waitSemaphores[] = { vulkanDatas->imageAvailableSemaphore };
	VkPipelineStageFlags waitStages[] = { VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT };
	submitInfo.waitSemaphoreCount = 1;
	submitInfo.pWaitSemaphores = waitSemaphores;
	submitInfo.pWaitDstStageMask = waitStages;

	submitInfo.commandBufferCount = 1;
	submitInfo.pCommandBuffers = &vulkanDatas->commandBuffers[imageIndex];

	VkSemaphore signalSemaphores[] = { vulkanDatas->renderFinishedSemaphore };
	submitInfo.signalSemaphoreCount = 1;
	submitInfo.pSignalSemaphores = signalSemaphores;

	if(vkQueueSubmit(vulkanDatas->graphicsQueue, 1, &submitInfo, VK_NULL_HANDLE) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to submit draw command buffer!\n");
		return 24;
	}

	VkPresentInfoKHR presentInfo = { };
	presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;

	presentInfo.waitSemaphoreCount = 1;
	presentInfo.pWaitSemaphores = signalSemaphores;

	VkSwapchainKHR swapChains[] = { vulkanDatas->swapChain };
	presentInfo.swapchainCount = 1;
	presentInfo.pSwapchains = swapChains;

	presentInfo.pImageIndices = &imageIndex;

	vkQueuePresentKHR(vulkanDatas->presentationQueue, &presentInfo);

	vkQueueWaitIdle(vulkanDatas->presentationQueue);

	return 0;
}


/* ------------------------------------------------------------------ */
/* Lifecycle hooks & cleanup (EN / FR)                                */
/* ------------------------------------------------------------------ */

/**
 * @brief	Reset string lists, init Vulkan datas, create instance and debug callback.
 *
 * @par Français
 *		Réinitialise les listes, init Vulkan, crée instance et callback de debug.
 *
 * @warning createInstance/setupDebugCallback return codes are discarded.
 *
 * @param[in,out]	datas	Graphic datas / vulkanDatas.
 *
 * @return	CREATE_RETURN_INFO(RETURN_SUCCESS) (createInstance errors currently ignored).
 */
AbyssalReturnInfo abyssalGraphicEnginePreInitialize(AbyssalGraphicDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Initialize AbyssalGraphicEngine\n");
	//GLFWwindow* window = initGlfwWindow();

	//VulkanDatas vulkanDatas = { 0 };
	datas->vulkanDatas.queueFamilyIndices.graphicsFamily = -1;
	datas->vulkanDatas.queueFamilyIndices.presentationFamily = -1;
	datas->vulkanDatas.createInfoExtensions.count = 0;
	datas->vulkanDatas.createInfoExtensions.strings = NULL;
	datas->vulkanDatas.validationLayers.count = 0;
	datas->vulkanDatas.validationLayers.strings = NULL;
	datas->vulkanDatas.deviceExtensions.count = 0;
	datas->vulkanDatas.deviceExtensions.strings = NULL;
	datas->vulkanDatas.debugReportCallback = NULL;

	_initVulkanDatas(&(datas->vulkanDatas));

	createInstance(&(datas->vulkanDatas));
	setupDebugCallback(&(datas->vulkanDatas));
	//createSurface(&(datas->vulkanDatas), &(windowDatas->glfwDatas));

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief	Pick device through createSemaphores (full remaining Vulkan setup).
 *
 * @par Français
 *		Choisit le device jusqu'à createSemaphores (reste de l'init Vulkan).
 *
 * @warning Individual create* return codes are not checked.
 *
 * @param[in,out]	datas	Graphic datas / vulkanDatas.
 *
 * @return	CREATE_RETURN_INFO(RETURN_SUCCESS) (step errors currently ignored).
 */
AbyssalReturnInfo abyssalGraphicEngineInitialize(AbyssalGraphicDatas* datas)
{
	VulkanDatas* vulkanDatas = &(datas->vulkanDatas);
	int code;

	// Each step returns 0 on success; stop at the first failure
	// Chaque étape renvoie 0 en cas de succès ; arrêt au premier échec
	if(0 != (code = pickPhysicalDevice(vulkanDatas))) goto failure;
	initDeviceQueueCreateInfoArray(vulkanDatas);
	initDeviceCreateInfo(vulkanDatas);
	if(0 != (code = createLogicalDeviceWithQueues(vulkanDatas))) goto failure;
	initSwapchainCreateInfo(vulkanDatas);
	if(0 != (code = createSwapChain(vulkanDatas))) goto failure;
	if(0 != (code = createImageViews(vulkanDatas))) goto failure;
	if(0 != (code = createRenderPass(vulkanDatas))) goto failure;
	if(0 != (code = createGraphicsPipeline(vulkanDatas))) goto failure;
	if(0 != (code = createFramebuffers(vulkanDatas))) goto failure;
	if(0 != (code = createCommandPool(vulkanDatas))) goto failure;
	if(0 != (code = createCommandBuffers(vulkanDatas))) goto failure;
	if(0 != (code = createSemaphores(vulkanDatas))) goto failure;

	return CREATE_RETURN_INFO(RETURN_SUCCESS);

failure:
	fprintf(stderr, "Vulkan initialisation failed (step code %d).\n", code);
	return CREATE_RETURN_INFO(GRAPHICS_INIT_EXCEPTION);
}

/**
 * @brief	Run one frame via drawFrame.
 *
 * @par Français
 *		Exécute une frame via drawFrame.
 *
 * @note Function name has a double "e" (Enginee).
 *
 * @param[in,out]	datas	Graphic datas.
 *
 * @return	CREATE_RETURN_INFO(RETURN_SUCCESS).
 */
AbyssalReturnInfo abyssalGraphicEngineeRun(AbyssalGraphicDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	//printf("Run AbyssalGraphicEngine\n");
	drawFrame(&(datas->vulkanDatas));
	//vkDeviceWaitIdle(device);

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief	Soft shutdown hook (currently logs only).
 *
 * @par Français
 *		Hook d'arrêt soft (journalise seulement pour l'instant).
 *
 * @param[in,out]	datas	Graphic datas (unused beyond signature).
 *
 * @return	CREATE_RETURN_INFO(RETURN_SUCCESS).
 */
AbyssalReturnInfo abyssalGraphicEngineShutdown(AbyssalGraphicDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Shutdown AbyssalGraphicEngine\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief	Free extension/layer StringArrays inside VulkanDatas.
 *
 * @par Français
 *		Libère les StringArray d'extensions/couches dans VulkanDatas.
 *
 * @param[in,out]	vulkanDatas	State whose string lists are freed.
 */
void destroyVulkanDatas(VulkanDatas *vulkanDatas)
{
	if(NULL == vulkanDatas)
		return;
	/*if(NULL != vulkanDatas->debugReportCallbackCreateInfo)
		free(vulkanDatas->debugReportCallbackCreateInfo);
	if(NULL != vulkanDatas->instanceCreateInfo)
		free(vulkanDatas->instanceCreateInfo);*/
	freeStringArray(&(vulkanDatas->createInfoExtensions));
	freeStringArray(&(vulkanDatas->validationLayers));
	freeStringArray(&(vulkanDatas->deviceExtensions));
}

/**
 * @brief	Destroy Vulkan objects in reverse init order then destroyVulkanDatas.
 *
 * @par Français
 *		Détruit les objets Vulkan en ordre inverse d'init puis destroyVulkanDatas.
 *
 * @param[in,out]	vulkanDatas	Fully initialized Vulkan state to tear down.
 */
void cleanup(VulkanDatas *vulkanDatas)
{
	size_t i = 0;
	// The last frame may still be in flight / La dernière image peut être en cours
	if(VK_NULL_HANDLE != vulkanDatas->logicalDevice)
		vkDeviceWaitIdle(vulkanDatas->logicalDevice);
	vkDestroySemaphore(vulkanDatas->logicalDevice, vulkanDatas->renderFinishedSemaphore, NULL);
	vkDestroySemaphore(vulkanDatas->logicalDevice, vulkanDatas->imageAvailableSemaphore, NULL);

	if(NULL != vulkanDatas->commandBuffers)
		free(vulkanDatas->commandBuffers);

	vkDestroyCommandPool(vulkanDatas->logicalDevice, vulkanDatas->commandPool, NULL);

	for(i = 0; i < vulkanDatas->swapChainFramebuffersCount; i++)
		vkDestroyFramebuffer(vulkanDatas->logicalDevice, vulkanDatas->swapChainFramebuffers[i], NULL);
	if(NULL != vulkanDatas->swapChainFramebuffers)
		free(vulkanDatas->swapChainFramebuffers);

	vkDestroyPipeline(vulkanDatas->logicalDevice, vulkanDatas->graphicsPipeline, NULL);
	vkDestroyPipelineLayout(vulkanDatas->logicalDevice, vulkanDatas->pipelineLayout, NULL);
	vkDestroyRenderPass(vulkanDatas->logicalDevice, vulkanDatas->renderPass, NULL);

	for(i = 0; i < vulkanDatas->swapChainImageViewsCount; i++)
		vkDestroyImageView(vulkanDatas->logicalDevice, (vulkanDatas->swapChainImageViews)[i], NULL);
	if(NULL != vulkanDatas->swapChainImageViews)
		free(vulkanDatas->swapChainImageViews);

	vkDestroySwapchainKHR(vulkanDatas->logicalDevice, vulkanDatas->swapChain, NULL);
	if(NULL != vulkanDatas->swapChainImages)
		free(vulkanDatas->swapChainImages);
	vkDestroyDevice(vulkanDatas->logicalDevice, NULL);
	destroyDeviceQueueCreateInfoArray(vulkanDatas);
	if(NULL != vulkanDatas->physicalDevices)
		free(vulkanDatas->physicalDevices);
	vkDestroySurfaceKHR(vulkanDatas->instance, vulkanDatas->surface, NULL);

	if(NULL != vulkanDatas->debugReportCallback)
	{
		DestroyDebugReportCallbackEXT(vulkanDatas->instance, *(vulkanDatas->debugReportCallback), NULL);
		free(vulkanDatas->debugReportCallback);
	}
	vkDestroyInstance(vulkanDatas->instance, NULL);

	destroyVulkanDatas(vulkanDatas);
	//destroyGlfwDatas(glfwDatas);
}

/**
 * @brief	Public clean hook: print and call cleanup on vulkanDatas.
 *
 * @par Français
 *		Hook clean public : affiche et appelle cleanup sur vulkanDatas.
 *
 * @param[in,out]	datas	Graphic datas to clean.
 *
 * @return	CREATE_RETURN_INFO(RETURN_SUCCESS).
 */
AbyssalReturnInfo abyssalGraphicEngineClean(AbyssalGraphicDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Clean AbyssalGraphicEngine\n");
	cleanup(&(datas->vulkanDatas));

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
	//return CREATE_RETURN_INFO(GRAPHICS_INIT_EXCEPTION);
}

/**
 * @brief	Wire lifecycle function pointers into the graphic engine vtable.
 *
 * @par Français
 *		Relie les pointeurs de cycle de vie dans la vtable du moteur graphique.
 *
 * @param[in,out]	datas	Receives datas->graphicEngine assignment.
 *
 * @return	Copy of the filled AbyssalGraphicEngine.
 */
AbyssalGraphicEngine abyssalGraphicEngineCreation(AbyssalGraphicDatas *datas)
{
	AbyssalGraphicEngine graphicEngine;

	graphicEngine.preinitialize = abyssalGraphicEnginePreInitialize;
	graphicEngine.initialize = abyssalGraphicEngineInitialize;
	graphicEngine.run = abyssalGraphicEngineeRun;
	graphicEngine.shutdown = abyssalGraphicEngineShutdown;
	graphicEngine.clean = abyssalGraphicEngineClean;

	datas->graphicEngine = graphicEngine;

	return graphicEngine;
}
