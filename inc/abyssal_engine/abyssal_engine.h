#ifndef _INC_ABYSSAL_ENGINE_H_
#define _INC_ABYSSAL_ENGINE_H_

#include "abyssal_engine/audio_engine/abyssal_audio_engine.h"
#include "abyssal_engine/graphic_engine/abyssal_graphic_engine.h"

#ifdef __cplusplus
extern "C"
{
#endif

// Declarations for structure autoinclude
typedef struct AbyssalDatas AbyssalDatas;

typedef struct AbyssalEngine
{
    /*int state;
	AbyssalDatas datas;*/

    AbyssalAudioEngine audio;
    AbyssalGraphicEngine graphic;

    void (*initialize)(AbyssalDatas* datas);
    void (*run)(AbyssalDatas* datas);
    void (*clean)(AbyssalDatas* datas);
} AbyssalEngine;

typedef struct AbyssalDatas
{
	AbyssalEngine engine;
} AbyssalDatas;

AbyssalEngine abyssalEngineCreation(AbyssalDatas *datas);

#ifdef __cplusplus
}
#endif

#endif /* INC_ABYSSAL_ENGINE_H_ */
