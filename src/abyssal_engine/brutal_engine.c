#include <vulkan/vulkan.h>
#include <GLFW/glfw3.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>





const int WIDTH = 800;
const int HEIGHT = 600;

#define NDEBUG
#ifdef NDEBUG
const bool enableValidationLayers = false;
#else
const bool enableValidationLayers = true;
#endif

typedef struct
{
	int count;
	char** strings;
} StringArray;

typedef struct
{
	GLFWwindow* window;
	VkSurfaceKHR* surface;
} GlfwDatas;

GLFWwindow* initGlfwWindow(GLFWmonitor* monitor)
{

	glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
	glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);

	glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
	glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);
	//glfwWindowHint(GLFW_CENTER_CURSOR, GLFW_TRUE);
	glfwWindowHint(GLFW_TRANSPARENT_FRAMEBUFFER, GLFW_TRUE);
	glfwWindowHint(GLFW_DOUBLEBUFFER, GLFW_TRUE);

	return glfwCreateWindow(WIDTH, HEIGHT, "Vulkan", monitor, NULL);
}

void destroyGlfwWindow(GLFWwindow* window)
{
	glfwDestroyWindow(window);
	glfwTerminate();
}

int initGlfw(GlfwDatas* glfwDatas)
{
	if(!glfwInit())
	{
		fprintf(stderr, "failed to init Glfw\n");
		return 1;
	}

	// Obtenir le moniteur principal et ses dimensions
	GLFWmonitor* primaryMonitor = glfwGetPrimaryMonitor();
	glfwDatas->window = initGlfwWindow(primaryMonitor);
	if(NULL == glfwDatas->window)
	{
		fprintf(stderr, "failed to init Glfw\n");
		return 2;
	}

	glfwDatas->surface = (VkSurfaceKHR*)malloc(sizeof(VkSurfaceKHR));
	const GLFWvidmode* vidMode = glfwGetVideoMode(primaryMonitor);

	if(!vidMode)
	{
		fprintf(stderr, "Impossible d'obtenir les informations vidéo du moniteur\n");
		glfwDestroyWindow(glfwDatas->window);
		glfwTerminate();
		return 3;
	}

	// Calculer la position pour centrer la fenêtre
	int windowPosX = (vidMode->width -WIDTH) / 2;
	int windowPosY = (vidMode->height - HEIGHT) / 2;

	// Positionner la fenêtre
	glfwSetWindowPos(glfwDatas->window, windowPosX, windowPosY);
	return 0;
}

typedef struct
{
	uint32_t count;
	VkDeviceQueueCreateInfo* deviceQueueCreateInfos;

} DeviceQueueCreateInfoArray;

typedef struct
{
	uint32_t graphicsFamily;
	uint32_t presentationFamily;
} QueueFamilyIndices;

typedef struct
{
	StringArray createInfoExtensions;
	StringArray validationLayers;
	StringArray deviceExtensions;

	VkInstance instance;
	VkApplicationInfo applicationInfo;
	VkInstanceCreateInfo instanceCreateInfo;

	VkDebugReportCallbackCreateInfoEXT debugReportCallbackCreateInfo;
	VkDebugReportCallbackEXT* debugReportCallback;

	uint32_t physicalDevicesCount;
	VkPhysicalDevice *physicalDevices;
	uint32_t pickedPhysicalDevice;

	QueueFamilyIndices queueFamilyIndices;
	DeviceQueueCreateInfoArray deviceQueueCreateInfoArray;
	VkDeviceCreateInfo deviceCreateInfo;

	VkDevice logicalDevice;
	VkQueue graphicsQueue;
	VkQueue presentationQueue;

	VkSwapchainCreateInfoKHR swapchainCreateInfo;
	VkSwapchainKHR swapChain;
	uint32_t swapChainImagesCount;
	VkImage* swapChainImages;
	VkFormat swapChainImageFormat;
	VkExtent2D swapChainExtent;
	uint32_t swapChainImageViewsCount;
	VkImageView* swapChainImageViews;
	uint32_t swapChainFramebuffersCount;
	VkFramebuffer* swapChainFramebuffers;

	VkRenderPass renderPass;
	VkPipelineLayout pipelineLayout;
	VkPipeline graphicsPipeline;

	VkCommandPool commandPool;
	uint32_t commandBuffersCount;
	VkCommandBuffer* commandBuffers;

	VkSemaphore imageAvailableSemaphore;
	VkSemaphore renderFinishedSemaphore;
} VulkanDatas;

VkResult _vkuGetInstanceLayerProperties(uint32_t *layerPropertiesCount, VkLayerProperties **layerProperties)
{
	VkResult result; //<- Will contains results of Vulkan functions
	result = vkEnumerateInstanceLayerProperties(layerPropertiesCount, NULL);
	if(result != VK_SUCCESS)
		return result;
	if(*layerPropertiesCount > 0)
	{
		*layerProperties = (VkLayerProperties*) malloc((*layerPropertiesCount) * sizeof(VkLayerProperties));
		result = vkEnumerateInstanceLayerProperties(layerPropertiesCount, *layerProperties);
		if(result != VK_SUCCESS)
			free(*layerProperties);
	}
	return result;
}

bool checkValidationLayerSupport(const VulkanDatas *vulkanDatas)
{
	uint32_t layerCount;
	vkEnumerateInstanceLayerProperties(&layerCount, NULL);

	uint32_t layerPropertiesCount;
	VkLayerProperties *layerProperties;
	_vkuGetInstanceLayerProperties(&layerPropertiesCount, &layerProperties);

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

char** getRequiredDeviceExtensions()
{
	char** requiredValidationLayers = (char**)malloc(2*sizeof(char*));
	requiredValidationLayers[0] = (char*)malloc(sizeof(VK_KHR_SWAPCHAIN_EXTENSION_NAME)*sizeof(char));
	strcpy(requiredValidationLayers[0], VK_KHR_SWAPCHAIN_EXTENSION_NAME);
	requiredValidationLayers[1] = NULL;
	return requiredValidationLayers;
}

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

void initVkInstanceCreateInfoValidationLayers(VkInstanceCreateInfo *instanceCreateInfo, VulkanDatas *vulkanDatas)
{
	if(NULL == vulkanDatas || NULL == vulkanDatas->validationLayers.strings || 0 == vulkanDatas->validationLayers.count)
		return;

	instanceCreateInfo->enabledLayerCount = vulkanDatas->validationLayers.count;
	instanceCreateInfo->ppEnabledLayerNames = (const char * const*)vulkanDatas->validationLayers.strings;
}

// initialize the VkApplicationInfo structure
VkApplicationInfo _initVkApplicationInfo()
{
	VkApplicationInfo applicationInfo = {};
	applicationInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	applicationInfo.pNext = NULL;
	applicationInfo.pApplicationName = "Simple Triangle";
	applicationInfo.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
	applicationInfo.pEngineName = "No Engine";
	applicationInfo.engineVersion = VK_MAKE_VERSION(1, 0, 0);
	applicationInfo.apiVersion = VK_MAKE_VERSION(1, 2, 189); //VK_API_VERSION_1_0; //VK_MAKE_VERSION(1, 0, 0);
	return applicationInfo;
}

// initialize the VkApplicationInfo structure
VkApplicationInfo createVkApplicationInfo()
{
	return _initVkApplicationInfo();
}

// initialize the VkInstanceCreateInfo structure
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

VkInstanceCreateInfo createVkInstanceCreateInfo(VulkanDatas *vulkanDatas)
{
	VkInstanceCreateInfo vkInstanceCreateInfo = _initVkInstanceCreateInfo(&(vulkanDatas->applicationInfo));
	initVkInstanceCreateInfoExtensions(&vkInstanceCreateInfo, vulkanDatas);
	initVkInstanceCreateInfoValidationLayers(&vkInstanceCreateInfo, vulkanDatas);
	return vkInstanceCreateInfo;
}

VKAPI_ATTR VkBool32 VKAPI_CALL _debugCallback(VkDebugReportFlagsEXT flags, VkDebugReportObjectTypeEXT objType, uint64_t obj, size_t location, int32_t code, const char* layerPrefix, const char* msg, void* userData)
{
	fprintf(stderr, "validation layer: %s\n",  msg);
	return VK_FALSE;
}

VkDebugReportCallbackCreateInfoEXT initVkDebugReportCallbackCreateInfoEXT()
{
	VkDebugReportCallbackCreateInfoEXT debugReportCallbackCreateInfo = {};
	debugReportCallbackCreateInfo.sType = VK_STRUCTURE_TYPE_DEBUG_REPORT_CALLBACK_CREATE_INFO_EXT;
	debugReportCallbackCreateInfo.pNext = NULL;
	debugReportCallbackCreateInfo.flags = VK_DEBUG_REPORT_ERROR_BIT_EXT | VK_DEBUG_REPORT_WARNING_BIT_EXT;
	debugReportCallbackCreateInfo.pfnCallback = _debugCallback;
	debugReportCallbackCreateInfo.pUserData = NULL;
	return debugReportCallbackCreateInfo;
}

VkDebugReportCallbackCreateInfoEXT createVkDebugReportCallbackCreateInfoEXT()
{
	return initVkDebugReportCallbackCreateInfoEXT();
}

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

VkResult _CreateDebugReportCallbackEXT(VkInstance instance, const VkDebugReportCallbackCreateInfoEXT* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDebugReportCallbackEXT* pCallback)
{
	PFN_vkCreateDebugReportCallbackEXT func = (PFN_vkCreateDebugReportCallbackEXT) vkGetInstanceProcAddr(instance, "vkCreateDebugReportCallbackEXT");
	if(func != NULL)
	{
		return func(instance, pCreateInfo, pAllocator, pCallback);
	}
	else
	{
		return VK_ERROR_EXTENSION_NOT_PRESENT;
	}
}

void DestroyDebugReportCallbackEXT(VkInstance instance, VkDebugReportCallbackEXT callback, const VkAllocationCallbacks* pAllocator)
{
	PFN_vkDestroyDebugReportCallbackEXT func = (PFN_vkDestroyDebugReportCallbackEXT) vkGetInstanceProcAddr(instance, "vkDestroyDebugReportCallbackEXT");
	if(func != NULL)
	{
		func(instance, callback, pAllocator);
	}
}

int setupDebugCallback(VulkanDatas* vulkanDatas)
{
	if(!enableValidationLayers)
		return 0;
	vulkanDatas->debugReportCallback = (VkDebugReportCallbackEXT*)malloc(sizeof(VkDebugReportCallbackEXT));

	if(_CreateDebugReportCallbackEXT(vulkanDatas->instance, &(vulkanDatas->debugReportCallbackCreateInfo), NULL, vulkanDatas->debugReportCallback) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to set up debug callback!\n");
		return 6;
	}
	return 0;
}

int createSurface(VulkanDatas* vulkanDatas, GlfwDatas* glfwDatas)
{
	if(glfwCreateWindowSurface(vulkanDatas->instance, glfwDatas->window, NULL, glfwDatas->surface) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to create window surface!\n");
		return 7;
	}
	return 0;
}

VkResult _vkuGetPhysicalDevices(const VkInstance* instance, uint32_t* physicalDevicesCount, VkPhysicalDevice** physicalDevices)
{
	VkResult result; //<- Will contains results of Vulkan functions
	result = vkEnumeratePhysicalDevices(*instance, physicalDevicesCount, NULL);
	if(result != VK_SUCCESS)
		return result;

	*physicalDevices = (VkPhysicalDevice*) malloc((*physicalDevicesCount) * sizeof(VkPhysicalDevice));
	result = vkEnumeratePhysicalDevices(*instance, physicalDevicesCount, *physicalDevices);
	if(result != VK_SUCCESS)
		free(*physicalDevices);
	return result;
}

bool isCompleteQueueFamilyIndices(QueueFamilyIndices queueFamilyIndices)
{
	return queueFamilyIndices.graphicsFamily >= 0 && queueFamilyIndices.presentationFamily >= 0;
}

void vkuGetPhysicalDeviceQueueFamilyProperties(const VkPhysicalDevice device, uint32_t* queueFamilyPropertiesCount, VkQueueFamilyProperties** queueFamilyProperties)
{
	vkGetPhysicalDeviceQueueFamilyProperties(device, queueFamilyPropertiesCount, NULL);

	*queueFamilyProperties = (VkQueueFamilyProperties*) malloc((*queueFamilyPropertiesCount) * sizeof(VkQueueFamilyProperties));
	vkGetPhysicalDeviceQueueFamilyProperties(device, queueFamilyPropertiesCount, *queueFamilyProperties);
}

QueueFamilyIndices findRequiredQueueFamilyIndicesFromDevice(VkPhysicalDevice device, GlfwDatas *glfwDatas)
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
		vkGetPhysicalDeviceSurfaceSupportKHR(device, i, *(glfwDatas->surface), &presentSupport);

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

typedef struct
{
	VkSurfaceCapabilitiesKHR capabilities;
	VkSurfaceFormatKHR* surfaceFormats;
	uint32_t surfaceFormatsCount;
	VkPresentModeKHR* presentModes;
	uint32_t presentModesCount;
}SwapChainSupportDetails;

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

SwapChainSupportDetails initSwapChainSupportDetails(VkPhysicalDevice device, GlfwDatas *glfwDatas)
{
	SwapChainSupportDetails swapChainSupportDetails;

	vkGetPhysicalDeviceSurfaceCapabilitiesKHR(device, *(glfwDatas->surface), &swapChainSupportDetails.capabilities);

	/*uint32_t formatCount;
	vkGetPhysicalDeviceSurfaceFormatsKHR(device, *(glfwDatas->surface), &formatCount, NULL);

	if(formatCount != 0)
	{
		swapChainSupportDetails.formats.resize(formatCount);
		vkGetPhysicalDeviceSurfaceFormatsKHR(device, *(glfwDatas->surface), &formatCount, swapChainSupportDetails.formats.data());
	}*/

	if(VK_SUCCESS != vkuEnumeratePhysicalDeviceSurfaceFormatsKHR(device, *(glfwDatas->surface), &(swapChainSupportDetails.surfaceFormatsCount), &(swapChainSupportDetails.surfaceFormats)))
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

	if(VK_SUCCESS != vkuEnumeratePhysicalDeviceSurfacePresentModesKHR(device, *(glfwDatas->surface), &(swapChainSupportDetails.presentModesCount), &(swapChainSupportDetails.presentModes)))
	{
		fprintf(stderr, "failed to enumerate physical device surface present modes!");
		return swapChainSupportDetails; //TO CHANGE
	}

	return swapChainSupportDetails;
}

void destroySwapChainSupportDetails(SwapChainSupportDetails* swapChainSupportDetails)
{
	if(NULL == swapChainSupportDetails)
			return;
	if(NULL != swapChainSupportDetails->surfaceFormats)
		free(swapChainSupportDetails->surfaceFormats);
	if(NULL != swapChainSupportDetails->presentModes)
		free(swapChainSupportDetails->presentModes);
}

bool isDeviceSuitable(VkPhysicalDevice device, VulkanDatas *vulkanDatas, GlfwDatas *glfwDatas)
{
	QueueFamilyIndices indices = findRequiredQueueFamilyIndicesFromDevice(device, glfwDatas);

	bool extensionsSupported = checkDeviceExtensionSupport(device, vulkanDatas);

	bool swapChainAdequate = false;
	if(extensionsSupported)
	{
		SwapChainSupportDetails swapChainSupportDetails = initSwapChainSupportDetails(device, glfwDatas);
		swapChainAdequate = (swapChainSupportDetails.presentModesCount > 0 &&
				NULL != swapChainSupportDetails.presentModes &&
				swapChainSupportDetails.surfaceFormatsCount > 0 && NULL != swapChainSupportDetails.surfaceFormats);
		destroySwapChainSupportDetails(&swapChainSupportDetails);
	}

	return isCompleteQueueFamilyIndices(indices) && extensionsSupported && swapChainAdequate;
}

int pickPhysicalDevice(VulkanDatas *vulkanDatas, GlfwDatas *glfwDatas)
{
	vulkanDatas->pickedPhysicalDevice = -1;
	if(VK_SUCCESS != _vkuGetPhysicalDevices(&(vulkanDatas->instance), &(vulkanDatas->physicalDevicesCount), &(vulkanDatas->physicalDevices)))
	{
		fprintf(stderr, "failed to get physical devices!\n");
		return 8;
	}
	if(0 == vulkanDatas->physicalDevicesCount)
	{
		fprintf(stderr, "failed to get physical devices!\n");
		return 9;
	}

	uint32_t i=0;
	for(i = 0; i < vulkanDatas->physicalDevicesCount; i++)
	{
		if(isDeviceSuitable((vulkanDatas->physicalDevices)[i], vulkanDatas, glfwDatas))
		{
			vulkanDatas->pickedPhysicalDevice = i;
			break;
		}
	}

	if(0 > vulkanDatas->pickedPhysicalDevice)
	{
		fprintf(stderr, "failed to find a suitable GPU!\n");
		return 10;
	}
	return 0;
}

// initialize the VkDeviceQueueCreateInfo structure
VkDeviceQueueCreateInfo initVkDeviceQueueCreateInfo(uint32_t queueFamilyIndex, uint32_t queueCount, float* queuePrioritiesArray)
{
	VkDeviceQueueCreateInfo deviceQueueCreateInfo = {};
	deviceQueueCreateInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
	deviceQueueCreateInfo.pNext = NULL;
	deviceQueueCreateInfo.flags;
	deviceQueueCreateInfo.queueFamilyIndex = queueFamilyIndex;
	deviceQueueCreateInfo.queueCount = queueCount;
	deviceQueueCreateInfo.pQueuePriorities = queuePrioritiesArray;
	return deviceQueueCreateInfo;
}

// initialize the VkDeviceQueueCreateInfo structure
VkDeviceCreateInfo initVkDeviceCreateInfo()
{
	VkDeviceCreateInfo deviceCreateInfo = {0};
	deviceCreateInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
	deviceCreateInfo.pNext = NULL;
	deviceCreateInfo.flags;
	deviceCreateInfo.queueCreateInfoCount = 0;
	deviceCreateInfo.pQueueCreateInfos = NULL;
	deviceCreateInfo.enabledLayerCount = 0;
	deviceCreateInfo.ppEnabledLayerNames = NULL;
	deviceCreateInfo.enabledExtensionCount = 0;
	deviceCreateInfo.ppEnabledExtensionNames = NULL;
	deviceCreateInfo.pEnabledFeatures;
	return deviceCreateInfo;
}

void initVkDeviceCreateInfoEnabledExtensions(VkDeviceCreateInfo *deviceCreateInfo, VulkanDatas *vulkanDatas)
{
	if(NULL == vulkanDatas || NULL == vulkanDatas->deviceExtensions.strings || 0 == vulkanDatas->deviceExtensions.count)
		return;

	deviceCreateInfo->enabledExtensionCount = vulkanDatas->deviceExtensions.count;
	deviceCreateInfo->ppEnabledExtensionNames = (const char * const*)vulkanDatas->deviceExtensions.strings;
}

void initVkDeviceCreateInfoEnabledLayers(VkDeviceCreateInfo *deviceCreateInfo, VulkanDatas *vulkanDatas)
{
	if(NULL == vulkanDatas || NULL == vulkanDatas->validationLayers.strings || 0 == vulkanDatas->validationLayers.count)
		return;

	deviceCreateInfo->enabledLayerCount = vulkanDatas->validationLayers.count;
	deviceCreateInfo->ppEnabledLayerNames = (const char * const*)vulkanDatas->validationLayers.strings;
}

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

void initVkDeviceCreateInfoQueueCreateInfos(VkDeviceCreateInfo *deviceCreateInfo, VulkanDatas *vulkanDatas)
{
	if(NULL == vulkanDatas || NULL == vulkanDatas->deviceQueueCreateInfoArray.deviceQueueCreateInfos || 0 == vulkanDatas->deviceQueueCreateInfoArray.count)
		return;

	deviceCreateInfo->queueCreateInfoCount = vulkanDatas->deviceQueueCreateInfoArray.count;
	deviceCreateInfo->pQueueCreateInfos = vulkanDatas->deviceQueueCreateInfoArray.deviceQueueCreateInfos;
}

VkDeviceCreateInfo createVkDeviceCreateInfo(VulkanDatas *vulkanDatas)
{
	VkDeviceCreateInfo deviceCreateInfo = initVkDeviceCreateInfo();

	initVkDeviceCreateInfoQueueCreateInfos(&deviceCreateInfo, vulkanDatas);
	initVkDeviceCreateInfoEnabledExtensions(&deviceCreateInfo, vulkanDatas);
	initVkDeviceCreateInfoEnabledLayers(&deviceCreateInfo, vulkanDatas);

	return deviceCreateInfo;
}

void initDeviceQueueCreateInfoArray(VulkanDatas *vulkanDatas, GlfwDatas *glfwDatas)
{
	vulkanDatas->queueFamilyIndices = findRequiredQueueFamilyIndicesFromDevice((vulkanDatas->physicalDevices)[vulkanDatas->pickedPhysicalDevice], glfwDatas);
	vulkanDatas->deviceQueueCreateInfoArray = createRequiredDeviceQueueCreateInfoArray(vulkanDatas);
}

void destroyDeviceQueueCreateInfoArray(VulkanDatas *vulkanDatas)
{
	if(NULL != vulkanDatas->deviceQueueCreateInfoArray.deviceQueueCreateInfos)
		free(vulkanDatas->deviceQueueCreateInfoArray.deviceQueueCreateInfos);
}

void initDeviceCreateInfo(VulkanDatas *vulkanDatas)
{
	vulkanDatas->deviceCreateInfo = createVkDeviceCreateInfo(vulkanDatas);
}

int createLogicalDeviceWithQueues(VulkanDatas *vulkanDatas, GlfwDatas *glfwDatas)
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

VkSwapchainCreateInfoKHR createVkSwapchainCreateInfoKHR(VulkanDatas *vulkanDatas, GlfwDatas *glfwDatas)// VkSurfaceKHR surface, VkSurfaceFormatKHR surfaceFormat, VkPresentModeKHR presentMode, VkExtent2D extent, uint32_t imageCount, VkSurfaceTransformFlagBitsKHR currentTransform)
{
	SwapChainSupportDetails swapChainSupportDetails = initSwapChainSupportDetails(vulkanDatas->physicalDevices[vulkanDatas->pickedPhysicalDevice], glfwDatas);

	VkSurfaceFormatKHR surfaceFormat = chooseSwapSurfaceFormat(swapChainSupportDetails.surfaceFormats, swapChainSupportDetails.surfaceFormatsCount);
	VkPresentModeKHR presentMode = chooseSwapPresentMode(swapChainSupportDetails.presentModes, swapChainSupportDetails.presentModesCount);
	VkExtent2D extent = chooseSwapExtent(&(swapChainSupportDetails.capabilities));

	uint32_t imageCount = swapChainSupportDetails.capabilities.minImageCount + 1;
	if(swapChainSupportDetails.capabilities.maxImageCount > 0 && imageCount > swapChainSupportDetails.capabilities.maxImageCount)
	{
		imageCount = swapChainSupportDetails.capabilities.maxImageCount;
	}


	VkSwapchainCreateInfoKHR swapchainCreateInfo = initVkSwapchainCreateInfoKHR(*(glfwDatas->surface), surfaceFormat, presentMode, extent, imageCount, swapChainSupportDetails.capabilities.currentTransform);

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

void initSwapchainCreateInfo(VulkanDatas *vulkanDatas, GlfwDatas *glfwDatas)
{
	vulkanDatas->swapchainCreateInfo =  createVkSwapchainCreateInfoKHR(vulkanDatas, glfwDatas);//*(glfwDatas->surface), surfaceFormat, presentMode, extent, imageCount, swapChainSupportDetails.capabilities.currentTransform);
}

int createSwapChain(VulkanDatas *vulkanDatas)
{
	if(vkCreateSwapchainKHR(vulkanDatas->logicalDevice, &(vulkanDatas->swapchainCreateInfo), NULL, &(vulkanDatas->swapChain)) != VK_SUCCESS)
	{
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

char* readFile(const char* filename, size_t* fileSize)
{
    FILE* file = fopen(filename, "rb");
    if (!file)
    {
        fprintf(stderr, "Failed to open file!\n");
        return NULL;
    }

    // Aller à la fin du fichier pour déterminer sa taille
    fseek(file, 0, SEEK_END);
    *fileSize = (size_t) ftell(file);
    rewind(file); // Retour au début du fichier

    // Allouer un tampon pour contenir le fichier
    char* buffer = (char*)malloc(*fileSize);
    if (!buffer)
    {
        fprintf(stderr, "Failed to allocate memory for file buffer!\n");
        fclose(file);
        return NULL;
    }

    // Lire le fichier dans le tampon
    fread(buffer, 1, *fileSize, file);

    fclose(file);
    return buffer;
}

VkShaderModule createShaderModule(VkDevice device, const char* code, size_t fileSize)
{
	VkShaderModuleCreateInfo createInfo = { };
	createInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
	createInfo.codeSize = fileSize;
	createInfo.pCode = (const uint32_t*)code;

	VkShaderModule shaderModule;
	if(vkCreateShaderModule(device, &createInfo, NULL, &shaderModule) != VK_SUCCESS)
	{
		fprintf(stderr, "failed to create shader module!\n");
		return shaderModule; //TOCHANGE
	}

	return shaderModule;
}

int createGraphicsPipeline(VulkanDatas *vulkanDatas)
{
    size_t vertShaderFileSize;
    size_t fragShaderFileSize;
	char* vertShaderCode = readFile("assets/shaders/triangle.vert.spv", &vertShaderFileSize);
	char* fragShaderCode = readFile("assets/shaders/base.frag.spv", &fragShaderFileSize);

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

void initVulkanGlfw(VulkanDatas *vulkanDatas, GlfwDatas *glfwDatas)
{
	initGlfw(glfwDatas);
	_initVulkanDatas(vulkanDatas);

	createInstance(vulkanDatas);
	setupDebugCallback(vulkanDatas);
	createSurface(vulkanDatas, glfwDatas);
	pickPhysicalDevice(vulkanDatas, glfwDatas);
	initDeviceQueueCreateInfoArray(vulkanDatas, glfwDatas);
	initDeviceCreateInfo(vulkanDatas);
	createLogicalDeviceWithQueues(vulkanDatas, glfwDatas);
	initSwapchainCreateInfo(vulkanDatas, glfwDatas);
	createSwapChain(vulkanDatas);
	createImageViews(vulkanDatas);
	createRenderPass(vulkanDatas);
	createGraphicsPipeline(vulkanDatas);
	createFramebuffers(vulkanDatas);
	createCommandPool(vulkanDatas);
	createCommandBuffers(vulkanDatas);
	createSemaphores(vulkanDatas);
}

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

void destroyGlfwDatas(GlfwDatas *glfwDatas)
{
	destroyGlfwWindow(glfwDatas->window);
	free(glfwDatas->surface);
}

void cleanup(VulkanDatas *vulkanDatas, GlfwDatas *glfwDatas)
{
	size_t i = 0;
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
	vkDestroySurfaceKHR(vulkanDatas->instance, *(glfwDatas->surface), NULL);
	if(NULL != vulkanDatas->debugReportCallback)
	{
		DestroyDebugReportCallbackEXT(vulkanDatas->instance, *(vulkanDatas->debugReportCallback), NULL);
		free(vulkanDatas->debugReportCallback);
	}
	vkDestroyInstance(vulkanDatas->instance, NULL);

	destroyVulkanDatas(vulkanDatas);
	destroyGlfwDatas(glfwDatas);
}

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

int simpleTriangle()
{
	//GLFWwindow* window = initGlfwWindow();

	GlfwDatas glfwDatas = {0};
	VulkanDatas vulkanDatas = { 0 };
	vulkanDatas.queueFamilyIndices.graphicsFamily = -1;
	vulkanDatas.queueFamilyIndices.presentationFamily = -1;
	vulkanDatas.createInfoExtensions.count = 0;
	vulkanDatas.createInfoExtensions.strings = NULL;
	vulkanDatas.validationLayers.count = 0;
	vulkanDatas.validationLayers.strings = NULL;
	vulkanDatas.deviceExtensions.count = 0;
	vulkanDatas.deviceExtensions.strings = NULL;

	initVulkanGlfw(&vulkanDatas, &glfwDatas);

	while(!glfwWindowShouldClose(glfwDatas.window))
	{
		glfwPollEvents();
		drawFrame(&vulkanDatas);
	}
	//vkDeviceWaitIdle(device);
	cleanup(&vulkanDatas, &glfwDatas);
	return EXIT_SUCCESS;
}

int brutal_engine()
{
	return simpleTriangle();
}
