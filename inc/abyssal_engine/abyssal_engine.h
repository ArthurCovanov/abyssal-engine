#ifndef _INC_ABYSSAL_ENGINE_H_
#define _INC_ABYSSAL_ENGINE_H_

#include "abyssal_engine/return_codes.h"

#include "abyssal_engine/resources_manager.h"
#include "abyssal_engine/threads_manager.h"

#include "abyssal_engine/window_layer.h"

#include "abyssal_engine/abyssal_audio_engine.h"
#include "abyssal_engine/abyssal_graphic_engine.h"

#ifdef __cplusplus
extern "C"
{
#endif








typedef struct
{
	VkApplicationInfo applicationInfo;
	VkInstanceCreateInfo instanceCreateInfo;
	uint32_t physicalDevicesCount;
	char **physicalDevicesNames;
} vulkan_datas_t;

typedef struct
{
	char* version;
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
	char* config_ini;
	vulkan_datas_t vulkanDatas;

	int launch;
	int launcherless;
	int restart;
} main_datas_t;



typedef struct AbyssalDatas AbyssalDatas;

typedef AbyssalReturnInfo (*EngineFunction)(AbyssalDatas* datas);

typedef struct AbyssalEngine
{
	AbyssalResourcesManager resourcesManager;
	AbyssalThreadsManager threadsManager;

	AbyssalWindowLayer windowLayer;

	AbyssalAudioEngine audioEngine;
	AbyssalGraphicEngine graphicEngine;

	EngineFunction preInitialize;
	AbyssalReturnInfo (*start)(AbyssalDatas* datas, int argc, char** argv);
	EngineFunction initialize;
	EngineFunction run;
	EngineFunction shutdown;
	EngineFunction clean;
} AbyssalEngine;

typedef struct AbyssalDatas
{
	AbyssalResourcesDatas resourcesDatas;
	AbyssalThreadsDatas threadsDatas;

	AbyssalWindowDatas windowDatas;

	AbyssalAudioDatas audioDatas;
	AbyssalGraphicDatas graphicDatas;

	AbyssalEngine engine;

	config_t config;
	main_datas_t main_datas;
} AbyssalDatas;

AbyssalEngine abyssalEngineCreation(AbyssalDatas *datas);

#ifdef __cplusplus
}
#endif

#endif /* INC_ABYSSAL_ENGINE_H_ */
