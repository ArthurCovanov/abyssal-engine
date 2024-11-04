/***************************************/
/* Name        : main.cpp              */
/* Author      : Arthur Covanov        */
/* Version     : 0.1                   */
/* Copyright   : GPL                   */
/* Description : GLFW with Vulkan test */
/***************************************/

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>
//#include <vulkan/vulkan.h>
#include <iostream>
#include <cstdio>
#include <cstdlib>
#include <vector>



#define ASSERT_VULKAN(val)\
        if (val != VK_SUCCESS) {\
           __debugbreak();\
        }

// initialize the VkApplicationInfo structure
void initDefaultVkApplicationInfo(VkApplicationInfo *applicationInfo)
{
	applicationInfo->sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	applicationInfo->pNext = NULL;
	applicationInfo->pApplicationName = "VulkanApp";
	applicationInfo->applicationVersion = 1;
	applicationInfo->pEngineName = "VulkanApp";
	applicationInfo->engineVersion = 1;
	applicationInfo->apiVersion = VK_MAKE_VERSION(1, 1, 101); //VK_API_VERSION_1_0; //VK_MAKE_VERSION(1, 0, 0);
}


const std::vector<const char*> enabledExtensionNames = {
    "VK_KHR_surface"
};

// initialize the VkInstanceCreateInfo enabled extensions
void initVkInstanceCreateInfoEnabledExtensions(VkInstanceCreateInfo *instanceCreateInfo)
{
	uint32_t count = 0;
	const char** glfwExtensions = glfwGetRequiredInstanceExtensions(&count);

	for(int i = 0; i < count; i++)
		printf("%i - %s\n", i, glfwExtensions[i]);

	printf("\n");

	instanceCreateInfo->enabledExtensionCount = count;
	instanceCreateInfo->ppEnabledExtensionNames = glfwExtensions;
}

const std::vector<const char*> validationLayers = {
"VK_LAYER_LUNARG_standard_validation"
};

// initialize the VkInstanceCreateInfo structure
void initDefaultVkInstanceCreateInfo(VkInstanceCreateInfo *instanceCreateInfo, VkApplicationInfo *applicationInfo)
{
	instanceCreateInfo->sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
	instanceCreateInfo->pNext = NULL;
	instanceCreateInfo->flags = 0;
	instanceCreateInfo->pApplicationInfo = applicationInfo;
//	instanceCreateInfo->enabledExtensionCount = 0;
//	instanceCreateInfo->ppEnabledExtensionNames = NULL;
	initVkInstanceCreateInfoEnabledExtensions(instanceCreateInfo);
	instanceCreateInfo->enabledLayerCount = 0;
	instanceCreateInfo->ppEnabledLayerNames = NULL;
	instanceCreateInfo->enabledLayerCount = validationLayers.size();
	instanceCreateInfo->ppEnabledLayerNames = validationLayers.data();
}

// initialize the VkDeviceQueueCreateInfo structure
void initDefaultVkDeviceQueueCreateInfo(VkDeviceQueueCreateInfo *deviceQueueCreateInfo)
{
	float queue_priorities[1] = { 0.0 };
	deviceQueueCreateInfo->queueFamilyIndex = 0;
	deviceQueueCreateInfo->sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
	deviceQueueCreateInfo->pNext = NULL;
	deviceQueueCreateInfo->queueCount = 1;
	deviceQueueCreateInfo->pQueuePriorities = queue_priorities;
}

// initialize the VkDeviceCreateInfo structure
void initDefaultVkDeviceCreateInfo(VkDeviceCreateInfo *deviceCreateInfo, const VkDeviceQueueCreateInfo *deviceQueueCreateInfo)
{
	deviceCreateInfo->sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
	deviceCreateInfo->pNext = NULL;
	deviceCreateInfo->queueCreateInfoCount = 1;
	deviceCreateInfo->pQueueCreateInfos = deviceQueueCreateInfo;
	deviceCreateInfo->enabledExtensionCount = 0;
	deviceCreateInfo->ppEnabledExtensionNames = NULL;
	deviceCreateInfo->enabledLayerCount = 0;
	deviceCreateInfo->ppEnabledLayerNames = NULL;
	deviceCreateInfo->pEnabledFeatures = NULL;
}

const char* describeVkResult(const VkResult result)
{
	switch (result)
	{
		case VK_SUCCESS:
			return "Command successfully completed";
		break;
		case VK_NOT_READY:
			return "A fence or query has not yet completed";
		break;
		case VK_TIMEOUT:
			return "A wait operation has not completed in the specified time";
		break;
		case VK_EVENT_SET:
			return "An event is signaled";
		break;
		case VK_EVENT_RESET:
			return "An event is unsignaled";
		break;
		case VK_INCOMPLETE:
			return "A return array was too small for the result";
		break;
		case VK_ERROR_OUT_OF_HOST_MEMORY:
			return "A host memory allocation has failed.";
		break;
		case VK_ERROR_OUT_OF_DEVICE_MEMORY:
			return "A device memory allocation has failed.";
		break;
		case VK_ERROR_INITIALIZATION_FAILED:
			return "Initialization of an object could not be completed for implementation-specific reasons.";
		break;
		case VK_ERROR_DEVICE_LOST:
			return "The logical or physical device has been lost.";
		break;
		case VK_ERROR_MEMORY_MAP_FAILED:
			return "Mapping of a memory object has failed.";
		break;
		case VK_ERROR_LAYER_NOT_PRESENT:
			return "A requested layer is not present or could not be loaded.";
		break;
		case VK_ERROR_EXTENSION_NOT_PRESENT:
			return "A requested extension is not supported.";
		break;
		case VK_ERROR_FEATURE_NOT_PRESENT:
			return "A requested feature is not supported.";
		break;
		case VK_ERROR_INCOMPATIBLE_DRIVER:
			return "The requested version of Vulkan is not supported by the driver or is otherwise incompatible for implementation-specific reasons.";
		break;
		case VK_ERROR_TOO_MANY_OBJECTS:
			return "Too many objects of the type have already been created.";
		break;
		case VK_ERROR_FORMAT_NOT_SUPPORTED:
			return "A requested format is not supported on this device.";
		break;
		case VK_ERROR_FRAGMENTED_POOL:
			return "A requested pool allocation has failed due to fragmentation of the pool’s memory.";
		break;
	}
	return "FATAL ERROR - UNEXPECTED ERROR CODE!!!";
}

int testVulkan()
{
	VkResult result; //<- Will contains results of Vulkan functions
	VkInstance instance;

	/* CREATE VULKAN INSTANCE */
	VkApplicationInfo applicationInfo;
	initDefaultVkApplicationInfo(&applicationInfo);

	VkInstanceCreateInfo instanceCreateInfo;
	initDefaultVkInstanceCreateInfo(&instanceCreateInfo, &applicationInfo);

	result = vkCreateInstance(&instanceCreateInfo, NULL, &instance); // <- undefined Reference here

	if(result != VK_SUCCESS)
	{
		fprintf(stderr, "VULKAN ERROR(%i): %s\n", result, describeVkResult(result));
		return EXIT_FAILURE;
	}
	//std::cout << instance << std::endl;

	/* ENUMERATE PHYSICAL DEVICES */

	uint32_t gpu_count = 1;
	result = vkEnumeratePhysicalDevices(instance, &gpu_count, NULL);
	if(result != VK_SUCCESS)
	{
		fprintf(stderr, "VULKAN ERROR(%i): %s\n", result, describeVkResult(result));
		vkDestroyInstance(instance, NULL);						//Destroy Vulkan Instance
		return EXIT_FAILURE;
	}
	fprintf(stdout, "%i GPUs found\n", gpu_count);
	VkPhysicalDevice *GPUs = (VkPhysicalDevice*) malloc(gpu_count * sizeof(VkPhysicalDevice));
	result = vkEnumeratePhysicalDevices(instance, &gpu_count, GPUs);
	if(result != VK_SUCCESS)
	{
		fprintf(stderr, "VULKAN ERROR(%i): %s\n", result, describeVkResult(result));
		free(GPUs);												//Free VkPhysicalDevice[]
		vkDestroyInstance(instance, NULL);						//Destroy Vulkan Instance
		return EXIT_FAILURE;
	}

	for(int i = 0; i < gpu_count; i++)
	{
		fprintf(stdout, "GPU(%i):\n", i);
		VkPhysicalDeviceProperties propGPU;
		vkGetPhysicalDeviceProperties(GPUs[i], &propGPU);
		fprintf(stdout, "\tdeviceName: %s\n", propGPU.deviceName);
	}

	/* CREATE VULKAN DEVICE */

	/*VkPhysicalDeviceMemoryProperties PhysicalDeviceMemoryProperties;
	 vkGetPhysicalDeviceMemoryProperties(GPUs[0], &PhysicalDeviceMemoryProperties);
	 VkPhysicalDeviceProperties PhysicalDeviceProperties;
	 vkGetPhysicalDeviceProperties(GPUs[0], &PhysicalDeviceProperties);*/

	VkDeviceQueueCreateInfo deviceQueueCreateInfo;
	initDefaultVkDeviceQueueCreateInfo(&deviceQueueCreateInfo);

	VkDeviceCreateInfo deviceCreateInfo;
	initDefaultVkDeviceCreateInfo(&deviceCreateInfo, &deviceQueueCreateInfo);

	VkDevice device;
	result = vkCreateDevice(GPUs[0], &deviceCreateInfo, NULL, &device);
	if(result != VK_SUCCESS)
	{
		fprintf(stderr, "VULKAN ERROR(%i): %s\n", result, describeVkResult(result));
		vkDestroyDevice(device, NULL);							//Destroy Vulkan device
		free(GPUs);												//Free VkPhysicalDevice[]
		vkDestroyInstance(instance, NULL);						//Destroy Vulkan Instance
		return EXIT_FAILURE;
	}

	/* CREATE VULKAN COMMAND BUFFER AND COMMAND POOL */

	uint32_t queueFamilyCount;
	vkGetPhysicalDeviceQueueFamilyProperties(GPUs[0], &queueFamilyCount, NULL);
	VkQueueFamilyProperties queueFamilyProperties[queueFamilyCount];
	vkGetPhysicalDeviceQueueFamilyProperties(GPUs[0], &queueFamilyCount, queueFamilyProperties);

	uint32_t graphics_queue_family_index;
	for(unsigned int i = 0; i < queueFamilyCount; i++)
	{
		if(queueFamilyProperties[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)
		{
			graphics_queue_family_index = i;
			break;
		}
	}

	// Create a command pool to allocate our command buffer from
	VkCommandPoolCreateInfo cmd_pool_info;
	cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
	cmd_pool_info.pNext = NULL;
	cmd_pool_info.queueFamilyIndex = graphics_queue_family_index;
	cmd_pool_info.flags = 0;

	VkCommandPool cmd_pool;
	result = vkCreateCommandPool(device, &cmd_pool_info, NULL, &cmd_pool);
	if(result != VK_SUCCESS)
	{
		fprintf(stderr, "VULKAN ERROR(%i): %s\n", result, describeVkResult(result));
		vkDestroyCommandPool(device, cmd_pool, NULL);			//Destroy Vulkan command pool
		vkDestroyDevice(device, NULL);							//Destroy Vulkan device
		free(GPUs);												//Free VkPhysicalDevice[]
		vkDestroyInstance(instance, NULL);						//Destroy Vulkan Instance
		return EXIT_FAILURE;
	}

	// Create the command buffer from the command pool
	VkCommandBufferAllocateInfo commandBufferAllocateInfo;
	commandBufferAllocateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	commandBufferAllocateInfo.pNext = NULL;
	commandBufferAllocateInfo.commandPool = cmd_pool;
	commandBufferAllocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	commandBufferAllocateInfo.commandBufferCount = 1;

	VkCommandBuffer cmd;
	result = vkAllocateCommandBuffers(device, &commandBufferAllocateInfo, &cmd);
	if(result != VK_SUCCESS)
	{
		fprintf(stderr, "VULKAN ERROR(%i): %s\n", result, describeVkResult(result));
		VkCommandBuffer cmd_bufs[1] = { cmd };
		vkFreeCommandBuffers(device, cmd_pool, 1, cmd_bufs);	//Free Vulkan command buffer
		vkDestroyCommandPool(device, cmd_pool, NULL);			//Destroy Vulkan command pool
		vkDestroyDevice(device, NULL);							//Destroy Vulkan device
		free(GPUs);												//Free VkPhysicalDevice[]
		vkDestroyInstance(instance, NULL);						//Destroy Vulkan Instance
		return EXIT_FAILURE;
	}

	/* VULKAN END */
	VkCommandBuffer cmd_bufs[1] = { cmd };
	vkFreeCommandBuffers(device, cmd_pool, 1, cmd_bufs);	//Free Vulkan command buffer
	vkDestroyCommandPool(device, cmd_pool, NULL);			//Destroy Vulkan command pool
	vkDestroyDevice(device, NULL);							//Destroy Vulkan device
	free(GPUs);												//Free VkPhysicalDevice[]
	vkDestroyInstance(instance, NULL);						//Destroy Vulkan Instance

	return 0;
}

int testWithGlFW()
{
	if(glfwVulkanSupported()) //Check made by GLFW initialization, so must be after glfwInit()
	{
		printf("Vulkan supported :)\n");
	}

	//PFN_vkCreateDevice pfnCreateDevice = (PFN_vkCreateDevice) glfwGetInstanceProcAddress(instance, "vkCreateDevice");

	glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
	GLFWwindow* window = glfwCreateWindow(640, 480, "Window Title", NULL, NULL);
	if(!window)
	{
		glfwTerminate();
		return -1;
	}


	VkResult result; //<- Will contains results of Vulkan functions
	VkInstance instance;

	/* CREATE VULKAN INSTANCE */
	VkApplicationInfo applicationInfo;
	initDefaultVkApplicationInfo(&applicationInfo);

	VkInstanceCreateInfo instanceCreateInfo;
	initDefaultVkInstanceCreateInfo(&instanceCreateInfo, &applicationInfo);





    VkApplicationInfo appInfo;
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pNext = nullptr;
    appInfo.pApplicationName = "Vulkan";
    appInfo.applicationVersion = VK_MAKE_VERSION(0, 0, 0);
    appInfo.pEngineName = "enginetest";
    appInfo.engineVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.apiVersion = VK_API_VERSION_1_0;
 
    uint32_t amountOfLayers = 0;
    vkEnumerateInstanceLayerProperties(&amountOfLayers, nullptr);
    VkLayerProperties *layers = new VkLayerProperties[amountOfLayers];
    vkEnumerateInstanceLayerProperties(&amountOfLayers, layers);
 
    std::cout << "Amount of Instance Layers: " << amountOfLayers << std::endl;
 
    uint32_t amountOfExtensions = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &amountOfExtensions, nullptr);
    VkExtensionProperties *extensions = new VkExtensionProperties[amountOfExtensions];
    vkEnumerateInstanceExtensionProperties(nullptr, &amountOfExtensions, extensions);
 
    const std::vector<const char*> validationLayers = {
        "VK_LAYER_LUNARG_standard_validation"
    };
 
    uint32_t amountOfGlfwExtensions = 0;
    auto glfwExtensions = glfwGetRequiredInstanceExtensions(&amountOfGlfwExtensions);
 
    VkInstanceCreateInfo instanceInfo;
    instanceInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    instanceInfo.pNext = nullptr;
    instanceInfo.flags = 0;
    instanceInfo.pApplicationInfo = &appInfo;
    instanceInfo.enabledLayerCount = validationLayers.size();
    instanceInfo.ppEnabledLayerNames = validationLayers.data();
    instanceInfo.enabledExtensionCount = amountOfGlfwExtensions;
    instanceInfo.ppEnabledExtensionNames = glfwExtensions;










	result = vkCreateInstance(&instanceInfo, NULL, &instance); // <- undefined Reference here


	if(result != VK_SUCCESS)
	{
		fprintf(stderr, "1 VULKAN ERROR(%i): %s\n", result, describeVkResult(result));
		return EXIT_FAILURE;
	}

	VkSurfaceKHR surface;
	VkResult err = glfwCreateWindowSurface(instance, window, NULL, &surface);
	if(err)
	{
		printf("2 VULKAN ERROR(%i): %s\n", err, describeVkResult(err));
	}
	while (!glfwWindowShouldClose(window))
	{
		/* Render here */
		glfwPollEvents();
	}

	glfwTerminate();
	return VK_SUCCESS;
}

int main(int argc, char **argv)
{
	testVulkan();

	/*GLFWwindow* window;*/

	/* Initialize the library */
	if(!glfwInit())
		return -1;

	if(testWithGlFW() != VK_SUCCESS)
		return EXIT_FAILURE;
	printf("Everything ok :D\n");

	/* Create a windowed mode window and its OpenGL context */
	/*glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
	 window = glfwCreateWindow(640, 480, "Hello World", NULL, NULL);
	 if(!window)
	 {
	 glfwTerminate();
	 return -1;
	 }*/

	/* Make the window's context current */
	//glfwMakeContextCurrent(window);
	/* Loop until the user closes the window */
	/*while (!glfwWindowShouldClose(window))
	 {*/
	/* Render here */
	/*	glfwPollEvents();
	 }*/

	glfwTerminate();

	return EXIT_SUCCESS;
}
