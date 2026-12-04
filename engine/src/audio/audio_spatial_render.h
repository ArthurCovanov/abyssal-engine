/**
 * @file    audio_spatial_render.h
 * @brief   INTERNAL: render side of the binaural (HRTF) hook of the mixer
 *          (Mission 0011 stage 2, optional Steam Audio backend).
 *
 * @details Called by abyssal_engine_audio_render (audio/audio_mixer.c) for the
 *          voices whose slot mailbox carries a binaural effect index; every
 *          other voice stays on the integer path (bit-exact, goldens 061/062).
 *          Per effect a fixed block of AUDIO_SPATIAL_BLOCK frames is resampled
 *          to mono float, scaled by the voice's Q16 gain, rendered by
 *          iplBinauralEffectApply into stereo float, then converted to Q15 and
 *          added to the mixer's int32 accumulator (a block FIFO absorbs any
 *          render size; latency one block). The only external call is the
 *          Steam Audio apply entry point, reached through a function table the
 *          owner resolved at open (the library is loaded at run time, never
 *          linked). Rule 7: tst/check_audio_render.sh compiles this file with
 *          AUDIO_SPATIAL_RULE7_AUDIT, which turns the table calls into direct
 *          calls, and requires its undefined symbols to be within
 *          {memset} U {ipl*Apply}. Admission to the generation (the X6 arena
 *          gate) is taken once per render call (audio_spatial_render_begin).
 *          Float on this path: spatial voices are not bit-exact across SIMD
 *          levels or CPUs (spec §7); tests compare them with tolerances.
 *
 * @par Français
 *          Côté rendu du crochet binaural : bloc fixe, effet Steam Audio,
 *          conversion Q15 vers l'accumulateur entier ; voix non spatiales
 *          inchangées (bit-exactes).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_AUDIO_SPATIAL_RENDER_H_
#define _INC_AUDIO_SPATIAL_RENDER_H_

#include <stdint.h>

#include "audio/audio_mixer.h"
#include "audio/steam/audio_steam_alloc.h"

/** Frames per binaural block (the measured Steam Audio frame size, engine-contract / state file). */
#define AUDIO_SPATIAL_BLOCK 512u

/** Slot mailbox word: effect index + 1 in bits 0..7 (0 = LOW rendering), direction Q15 x / y / z in bits 16..63. */
#define AUDIO_SPATIAL_EFFECT_MASK 0xFFu

/** Generic entry point of the loaded library: stored untyped so that no engine header needs phonon.h (only
 *  audio_spatial_render.c and audio/steam/audio_steam.c include it and cast back to the exact SDK type). */
typedef void (*audio_spatial_fn)(void);

/** Apply entry points the render side may call (resolved by the owner from the loaded library). */
typedef struct audio_spatial_api
{
	audio_spatial_fn binaural_effect_apply; /**< iplBinauralEffectApply. */
} audio_spatial_api;

/** Render-owned state of one binaural effect (carved by the owner in the AUDIO block at open). */
typedef struct audio_spatial_effect
{
	void* effect;             /**< IPLBinauralEffect created by the owner at open, released after the drain. */
	uint32_t slot;            /**< Slot whose voice uses it (render bookkeeping). */
	uint32_t gen;             /**< Voice generation adopted (0 = none). */
	uint32_t read;            /**< Next frame of out_* to mix. */
	uint32_t fill;            /**< Frames available in out_* (0 or AUDIO_SPATIAL_BLOCK). */
	uint32_t ended;           /**< The source reached its end inside the last block. */
	uint32_t reserved;
	float in[AUDIO_SPATIAL_BLOCK];
	float out_left[AUDIO_SPATIAL_BLOCK];
	float out_right[AUDIO_SPATIAL_BLOCK];
} audio_spatial_effect;

/** Render side of the spatial backend (stream->spatial; NULL without a spatial context). */
typedef struct audio_spatial_stream
{
	const audio_spatial_api* api; /**< Apply table. */
	void* hrtf;                   /**< Shared IPLHRTF (created by the owner at open). */
	steam_arena* arena;           /**< Generation whose admission gate guards every apply. */
	uint32_t effect_count;
	uint32_t reserved;
	audio_spatial_effect* effects; /**< effect_count entries. */
} audio_spatial_stream;

/**
 * @brief   Admit this render call into the spatial generation (one atomic RMW).
 * @return  1 admitted (call audio_spatial_render_end), 0 closed: binaural voices
 *          fall back to the integer path for this call.
 */
int audio_spatial_render_begin(audio_spatial_stream* spatial);

/** @brief End of the admitted render call. */
void audio_spatial_render_end(audio_spatial_stream* spatial);

/**
 * @brief   Mix frames of a binaural voice into acc (2 x frames int32), through
 *          its effect's block FIFO.
 * @param   spatial  Admitted spatial stream.
 * @param   voice    Renderer state of the voice (position advanced here).
 * @param   acc      Accumulator chunk.
 * @param   frames   1 .. AUDIO_MIXER_CHUNK_FRAMES.
 * @return  1 when the one-shot voice is fully rendered (PCM never read again).
 */
int audio_spatial_render(audio_spatial_stream* spatial, audio_voice* voice, int32_t* acc, uint32_t frames);

/** @brief Pack the mailbox word of a binaural voice (owner side, pure). */
uint64_t audio_spatial_word(uint32_t effect_index, float x, float y, float z);

#endif /* _INC_AUDIO_SPATIAL_RENDER_H_ */
