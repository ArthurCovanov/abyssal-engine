#ifndef _INC_MAIN_H_
#define _INC_MAIN_H_

#include <vulkan/vulkan.h>

typedef struct
{
	VkApplicationInfo applicationInfo;
	VkInstanceCreateInfo instanceCreateInfo;
	uint32_t physicalDevicesCount;
	char **physicalDevicesNames;
} vulkan_datas_t;

typedef struct
{
	const char* version;
	int debug;
	char* lang;
	char** langs;
	char** locale_langs;
	char* gpu;
	int gpu_calculation;
	int available_gpu_calculation;
} config_t;

typedef struct
{
	const char* config_ini;
	config_t* config;
	vulkan_datas_t vulkanDatas;

	int launch;
	int launcherless;
	int restart;
} main_datas_t;

#endif /* INC_MAIN_H_ */
