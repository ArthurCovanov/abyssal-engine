#ifndef _INC_ABYSSAL_GRAPHIC_ENGINE_H_
#define _INC_ABYSSAL_GRAPHIC_ENGINE_H_

#include "abyssal_engine/return_codes.h"

#include <e_libs/vulkan/vulkan.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "vulkan_utils.h"

typedef struct
{
	int count;
	char** strings;
} StringArray;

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
	
    /*VkAndroidSurfaceCreateInfoKHR surfaceCreateInfo;*/
	VkSurfaceKHR surface;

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


#ifdef __cplusplus
extern "C"
{
#endif

#ifdef NEED_L_DEFINITION
	#include "abyssal_engine/window_layer.h"

	#ifdef NDEBUG
	const bool enableValidationLayers = false;
	#else
	const bool enableValidationLayers = true;
	#endif

#else
	typedef struct AbyssalWindowDatas AbyssalWindowDatas;
#endif
typedef struct AbyssalGraphicDatas AbyssalGraphicDatas;

typedef AbyssalReturnInfo (*GraphicEngineFunction)(AbyssalGraphicDatas* datas);

typedef struct AbyssalGraphicEngine
{
	//GraphicEngineFunction initialize;
	GraphicEngineFunction preinitialize;
	GraphicEngineFunction initialize;
	GraphicEngineFunction run;
	GraphicEngineFunction shutdown;
	//GraphicEngineFunction clean;
	AbyssalReturnInfo (*clean)(AbyssalGraphicDatas* datas);
} AbyssalGraphicEngine;

typedef struct AbyssalGraphicDatas
{
	AbyssalGraphicEngine graphicEngine;

	VulkanDatas vulkanDatas;
} AbyssalGraphicDatas;

AbyssalGraphicEngine abyssalGraphicEngineCreation(AbyssalGraphicDatas *datas);

#ifdef __cplusplus
}
#endif

#endif /* INC_ABYSSAL_GRAPHIC_ENGINE_H_ */
