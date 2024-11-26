#ifndef _INC_ABYSSAL_AUDIO_ENGINE_H_
#define _INC_ABYSSAL_AUDIO_ENGINE_H_

#include "abyssal_engine/return_codes.h"

#ifdef __cplusplus
extern "C"
{
#endif

typedef struct AbyssalAudioDatas AbyssalAudioDatas;

typedef AbyssalReturnInfo (*AudioEngineFunction)(AbyssalAudioDatas* datas);

typedef struct AbyssalAudioEngine
{
	AudioEngineFunction initialize;
	AudioEngineFunction run;
	AudioEngineFunction shutdown;
	AudioEngineFunction clean;

	//void (*play_sound)(const char *sound_name);
	int (*play_sound)();
} AbyssalAudioEngine;

typedef struct AbyssalAudioDatas
{
	AbyssalAudioEngine audioEngine;
} AbyssalAudioDatas;

int playSword();
AbyssalAudioEngine abyssalAudioEngineCreation(AbyssalAudioDatas* datas);

#ifdef __cplusplus
}
#endif

#endif /* INC_ABYSSAL_AUDIO_ENGINE_H_ */
