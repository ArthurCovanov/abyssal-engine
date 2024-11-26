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

	char*launcher_font_path;
	char*launcher_font;
	char*launcher_main_window_font_path;
	char*launcher_main_window_font;

	char* gpu;
	int gpu_calculation;
	int available_gpu_calculation;

	char* lang;
	char** langs;
	char** locale_langs;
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


/* TODO
AUDIO EGINE
GRAPHICS ENGINE
RESSOURCES ENGINE
PERIPHERAL ENGINE
GAME ENGINE
*/