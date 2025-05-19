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
} AbyssalDatas;

AbyssalEngine abyssalEngineCreation(AbyssalDatas *datas);

#ifdef __cplusplus
}
#endif

#endif /* INC_ABYSSAL_ENGINE_H_ */
