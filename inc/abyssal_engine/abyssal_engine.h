#ifndef _INC_ABYSSAL_ENGINE_H_
#define _INC_ABYSSAL_ENGINE_H_

#include "abyssal_engine/return_codes.h"

#include "abyssal_engine/layers/configuration_layer.h"
#include "abyssal_engine/layers/window_layer.h"

#include "abyssal_engine/audio_engine/abyssal_audio_engine.h"
#include "abyssal_engine/graphic_engine/abyssal_graphic_engine.h"

#ifdef __cplusplus
extern "C"
{
#endif

typedef struct AbyssalDatas AbyssalDatas;

typedef AbyssalReturnInfo (*EngineFunction)(AbyssalDatas* datas);

typedef struct AbyssalEngine
{
	/*int state;
	AbyssalDatas datas;*/

	AbyssalAudioEngine audioEngine;
	AbyssalGraphicEngine graphicEngine;
	//AbyssalConfigurationLayer configurationLayer;

	/*void (*initialize)(AbyssalDatas* datas);
	void (*run)(AbyssalDatas* datas);
	void (*clean)(AbyssalDatas* datas);*/

	EngineFunction initialize;
	EngineFunction run;
	EngineFunction clean;
} AbyssalEngine;

typedef struct AbyssalDatas
{
	AbyssalConfigurationDatas configurationDatas;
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
