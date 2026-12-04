/**
 * @file    engine_audio.h
 * @brief   INTERNAL: owner side of the audio mixer (engine thread): open /
 *          close, voices, asset pinning, voice stealing, statistics.
 *
 * @details The public layer (api/engine.c) checks the engine, the thread and
 *          the pointers, then forwards here. One AUDIO allocation per open
 *          mixer holds this state, the owner slot table and the render stream
 *          (audio/audio_mixer.h). The render side is reached only through the
 *          audio_mixer_* mailbox functions. Each voice holds one asset
 *          reference until the renderer acknowledged its end (done_gen); the
 *          acknowledged slots are reclaimed by every call here and by
 *          frame_begin (engine_audio_collect). Nothing here allocates after
 *          open.
 *
 * @par Français
 *          Côté propriétaire du mélangeur (thread engine) : ouverture,
 *          voix, épinglage des assets, vol de voix, statistiques. Une seule
 *          allocation AUDIO par mélangeur ouvert.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ENGINE_AUDIO_H_
#define _INC_ENGINE_AUDIO_H_

#include <stdint.h>

#include "api/engine.h"

/** Owner state of an open mixer (inside its AUDIO allocation). */
typedef struct engine_audio engine_audio;

/** Open the mixer (desc already non-NULL or NULL = defaults; validated here). One allocation; nothing kept on error. */
abyssal_engine_status engine_audio_open(abyssal_engine* engine, const abyssal_engine_audio_desc* desc,
                                        abyssal_engine_audio_stream** stream);

/** Negotiate an owned device (backend SYSTEM / NULL), open the mixer at its actual rate, start it.
 *  Every failure rolls back in reverse order (nothing left open). */
abyssal_engine_status engine_audio_open_device(abyssal_engine* engine, const abyssal_engine_audio_desc* desc,
                                               uint32_t backend);
/** Start (run = 1) or stop and drain (run = 0) the owned device; idempotent. ENGINE_STATE_EXCEPTION without one. */
abyssal_engine_status engine_audio_device_running(abyssal_engine* engine, uint32_t run);
/** Fill the device info of abyssal_engine_audio_get_device_info (zeroed first; closed => sample_rate 0). */
void engine_audio_device_info(abyssal_engine* engine, abyssal_engine_audio_device_info* info);

/** Close an open mixer (every voice released). No-op when not open. Manual stream: the host renderer must be
 *  stopped. Owned device: drained first; AUDIO_PLAYING_EXCEPTION when the device did not confirm its stop
 *  (quarantined: its block is kept, the mixer is still closed and freed, audio is closed). */
abyssal_engine_status engine_audio_close(abyssal_engine* engine);

/** 1 when the mixer is open. */
int engine_audio_is_open(const abyssal_engine* engine);

/** Reclaim the slots acknowledged by the renderer (asset references released). No-op when not open. Never allocates. */
void engine_audio_collect(abyssal_engine* engine);

/** Voice operations (see api/engine/audio.h); the mixer is open (checked by the caller). Never allocate. */
abyssal_engine_status engine_audio_play(abyssal_engine* engine, abyssal_engine_asset asset, const abyssal_engine_play_desc* desc,
                                        abyssal_engine_voice* voice);
/** Spatial play (LOW): same as play, pose required and validated; desc pan ignored. */
abyssal_engine_status engine_audio_play_spatial(abyssal_engine* engine, abyssal_engine_asset asset,
                                                const abyssal_engine_play_desc* desc, const abyssal_engine_audio_pose* pose,
                                                abyssal_engine_voice* voice);
abyssal_engine_status engine_audio_stop(abyssal_engine* engine, abyssal_engine_voice voice);
void engine_audio_stop_all(abyssal_engine* engine);
abyssal_engine_status engine_audio_set_paused(abyssal_engine* engine, abyssal_engine_voice voice, uint32_t paused);
abyssal_engine_status engine_audio_set_volume(abyssal_engine* engine, abyssal_engine_voice voice, float volume);
abyssal_engine_status engine_audio_set_pan(abyssal_engine* engine, abyssal_engine_voice voice, float pan);
abyssal_engine_status engine_audio_set_pitch(abyssal_engine* engine, abyssal_engine_voice voice, float pitch);
abyssal_engine_status engine_audio_set_master_volume(abyssal_engine* engine, float volume);
abyssal_engine_status engine_audio_set_listener(abyssal_engine* engine, const abyssal_engine_audio_pose* pose);
abyssal_engine_status engine_audio_set_voice_pose(abyssal_engine* engine, abyssal_engine_voice voice,
                                                  const abyssal_engine_audio_pose* pose);
abyssal_engine_status engine_audio_voice_state(abyssal_engine* engine, abyssal_engine_voice voice, abyssal_engine_voice_state* state);

/** Counters (all zero when not open). Never allocates. */
void engine_audio_stats(abyssal_engine* engine, abyssal_engine_audio_stats* stats);

/* Audio quality API (Mission 0011, Stage 0) */
abyssal_engine_status engine_audio_get_preset(abyssal_engine* engine, uint32_t level, abyssal_engine_audio_settings* out);
abyssal_engine_status engine_audio_set_settings(abyssal_engine* engine, const abyssal_engine_audio_settings* requested);
abyssal_engine_status engine_audio_set_quality(abyssal_engine* engine, uint32_t level);
abyssal_engine_status engine_audio_get_settings(abyssal_engine* engine, abyssal_engine_audio_settings* requested, abyssal_engine_audio_settings* effective);
abyssal_engine_status engine_audio_get_quality(abyssal_engine* engine, uint32_t* level);
abyssal_engine_status engine_audio_get_capabilities(abyssal_engine* engine, abyssal_engine_audio_capabilities* caps, uint32_t size);

#endif /* _INC_ENGINE_AUDIO_H_ */
