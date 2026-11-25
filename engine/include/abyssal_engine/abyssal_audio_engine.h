/**
 * @file    abyssal_audio_engine.h
 * @brief   Audio engine vtable, datas container and playSword entry.
 *
 * @details Declares AbyssalAudioEngine lifecycle hooks plus a play_sound
 *          function pointer (currently wired to the demo playSword OGG
 *          playback helper). AbyssalAudioDatas holds the owned vtable copy.
 *
 * @par Français
 *          Vtable du moteur audio, conteneur de données et entrée playSword.
 *          Hooks de cycle de vie et pointeur play_sound (actuellement relié
 *          à la démo OGG playSword). AbyssalAudioDatas détient la vtable.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ABYSSAL_AUDIO_ENGINE_H_
#define _INC_ABYSSAL_AUDIO_ENGINE_H_

#include "abyssal_engine/return_codes.h"

#ifdef __cplusplus
extern "C"
{
#endif

typedef struct AbyssalAudioDatas AbyssalAudioDatas;

/** Lifecycle callback on audio datas. / Callback de cycle de vie audio. */
typedef AbyssalReturnInfo (*AudioEngineFunction)(AbyssalAudioDatas* datas);

/**
 * @brief   Audio engine function-pointer table.
 *
 * @par Français
 *          Table de pointeurs de fonctions du moteur audio.
 */
typedef struct AbyssalAudioEngine
{
	AudioEngineFunction initialize; /**< Open devices / context (stub). / Ouvre périphériques (stub). */
	AudioEngineFunction run;        /**< Runtime tick (stub). / Tick runtime (stub). */
	AudioEngineFunction shutdown;   /**< Stop playback (stub). / Arrêt lecture (stub). */
	AudioEngineFunction clean;      /**< Free AL resources (stub). / Libère OpenAL (stub). */

	//void (*play_sound)(const char *sound_name);
	int (*play_sound)(); /**< Demo sound trigger (playSword). / Déclencheur son démo. */
} AbyssalAudioEngine;

/**
 * @brief   Audio subsystem state held in AbyssalDatas.
 *
 * @par Français
 *          État du sous-système audio dans AbyssalDatas.
 */
typedef struct AbyssalAudioDatas
{
	AbyssalAudioEngine audioEngine; /**< Owned vtable copy. / Copie de vtable. */
} AbyssalAudioDatas;

/**
 * @brief   Play a hard-coded sword OGG via OpenAL (demo helper).
 *
 * @par Français
 *          Joue un OGG d'épée en dur via OpenAL (aide de démo).
 *
 * @return  0 on success, non-zero on failure.
 */
int playSword();

/**
 * @brief   Wire audio engine function pointers and store on datas.
 *
 * @par Français
 *          Branche les pointeurs du moteur audio et stocke dans datas.
 *
 * @param[in,out] datas  Audio datas to initialize.
 * @return  Configured AbyssalAudioEngine by value.
 */
AbyssalAudioEngine abyssalAudioEngineCreation(AbyssalAudioDatas* datas);

#ifdef __cplusplus
}
#endif

#endif /* _INC_ABYSSAL_AUDIO_ENGINE_H_ */
