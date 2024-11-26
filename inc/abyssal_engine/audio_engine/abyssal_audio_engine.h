#ifndef _INC_ABYSSAL_AUDIO_ENGINE_H_
#define _INC_ABYSSAL_AUDIO_ENGINE_H_

#ifdef __cplusplus
extern "C"
{
#endif

typedef struct
{
} AbyssalAudioDatas;

typedef struct
{
    void (*initialize)(AbyssalAudioDatas* datas);
    void (*run)(AbyssalAudioDatas* datas);
    void (*shutdown)(AbyssalAudioDatas* datas);
    void (*clean)(AbyssalAudioDatas* datas);
	//void (*play_sound)(const char *sound_name);
	int (*play_sound)();
} AbyssalAudioEngine;

int playSword();
AbyssalAudioEngine abyssalAudioEngineCreation();

#ifdef __cplusplus
}
#endif

#endif /* INC_ABYSSAL_AUDIO_ENGINE_H_ */
