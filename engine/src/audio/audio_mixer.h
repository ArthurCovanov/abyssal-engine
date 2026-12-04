/**
 * @file    audio_mixer.h
 * @brief   INTERNAL: render side of the audio mixer and the lock-free slot
 *          mailboxes shared with the engine thread (Mission 0009).
 *
 * @details One stream per engine instance, carved by the owner
 *          (core/engine_audio.c) inside its single AUDIO allocation. Two
 *          roles share it:
 *            - the OWNER (engine thread) publishes voices through the
 *              audio_mixer_publish_* / audio_mixer_set_* functions;
 *            - the RENDERER (one host thread at a time) calls
 *              abyssal_engine_audio_render, which reads the mailboxes,
 *              mixes and acknowledges.
 *          Every access shared between the two goes through this file:
 *            play_gen  owner: plain fields, parameters, then store RELEASE;
 *                      renderer: load ACQUIRE, adopts the voice when it moved.
 *            stop_gen  owner: store RELEASE; renderer: load ACQUIRE.
 *            done_gen  renderer: store RELEASE after its last read of the PCM;
 *                      owner: load ACQUIRE, then it may release the asset.
 *            gains, step, paused, master: RELAXED (independent values, the
 *                      last one wins; the gain pair is one 64-bit atomic).
 *            counters  single writer (renderer), RELAXED.
 *          The plain fields of a slot (PCM pointer, frames, channels, loop)
 *          are written by the owner only while the slot is free (its previous
 *          voice acknowledged by done_gen) and read by the renderer only
 *          between its acquire of play_gen and its release of done_gen. This
 *          file never allocates, never locks, never calls the system
 *          (checked by tst/check_frame_alloc.sh).
 *
 * @par Français
 *          Côté rendu du mélangeur audio et boîtes aux lettres sans verrou
 *          partagées avec le thread engine : publication release / acquire,
 *          aucun verrou, aucune allocation, aucun appel système.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_AUDIO_MIXER_H_
#define _INC_AUDIO_MIXER_H_

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

#include "api/engine.h"

/** Q16 unity gain. */
#define AUDIO_MIXER_UNITY_GAIN 65536u

/** Longest asset accepted by the mixer, frames: keeps the 32.32 position below 2^63 (no overflow). */
#define AUDIO_MIXER_MAX_FRAMES ((uint64_t)1 << 31)

/** Highest 32.32 step (256 source frames per output frame: far above rate x pitch limits). */
#define AUDIO_MIXER_MAX_STEP ((uint64_t)256 << 32)

/** Output frames mixed per pass of the stack accumulator (2 KiB of int32). */
#define AUDIO_MIXER_CHUNK_FRAMES 256u

/** Mailbox of one voice slot (shared between the owner and the renderer). */
typedef struct audio_slot
{
	atomic_uint_least32_t play_gen;   /**< Generation of the last voice published (0 = never). */
	atomic_uint_least32_t stop_gen;   /**< Generation of the last voice stopped. */
	atomic_uint_least32_t done_gen;   /**< Generation of the last voice acknowledged by the renderer. */
	atomic_uint_least32_t paused;     /**< 1 = paused. */
	atomic_uint_least64_t gains;      /**< Q16 left gain (low 32 bits) | Q16 right gain (high 32 bits). */
	atomic_uint_least64_t step;       /**< Source frames per output frame, 32.32 fixed point. */
	atomic_uint_least64_t spatial;    /**< Binaural word (audio_spatial_word; 0 = integer path, the default). */
	/* Plain fields: written by the owner while the slot is free, read by the renderer when it adopts the voice */
	const int16_t* samples;           /**< Interleaved PCM of the asset. */
	uint64_t frames;                  /**< Frames of samples (1 .. AUDIO_MIXER_MAX_FRAMES). */
	uint32_t channels;                /**< 1 or 2. */
	uint32_t loop;                    /**< 1 = loop. */
} audio_slot;

/** Private state of one voice on the renderer side (touched only by the renderer). */
typedef struct audio_voice
{
	uint32_t gen;              /**< Generation adopted (0 = none). */
	uint32_t active;           /**< Mixed by the next passes. */
	const int16_t* samples;
	uint64_t frames;
	uint32_t channels;
	uint32_t loop;
	uint64_t position;         /**< Read position, 32.32 fixed point frames. */
	uint32_t gain_left;        /**< Q16, read once per render call. */
	uint32_t gain_right;
	uint64_t step;             /**< 32.32, read once per render call. */
	uint32_t paused;           /**< Read once per render call. */
	uint32_t reserved;
	uint64_t spatial;          /**< Binaural word, read once per render call (0 = integer path). */
} audio_voice;

struct audio_spatial_stream;

/** Render side of the mixer (public opaque type of api/engine/audio.h). */
struct abyssal_engine_audio_stream
{
	uint32_t magic;                        /**< AUDIO_MIXER_MAGIC while open. */
	uint32_t sample_rate;                  /**< Output rate, Hz. */
	uint32_t slot_count;                   /**< Slots (2 x max_voices). */
	uint32_t reserved;
	audio_slot* slots;                     /**< slot_count mailboxes. */
	audio_voice* voices;                   /**< slot_count renderer states. */
	struct audio_spatial_stream* spatial;  /**< Binaural hook (Mission 0011): set by the owner before the stream is
	                                            handed out, NULL without a spatial context (then the render path is
	                                            exactly the integer mixer). */
	atomic_uint_least32_t master_gain;     /**< Q16. */
	atomic_uint_least64_t render_calls;    /**< Renderer counters (single writer). */
	atomic_uint_least64_t frames_rendered;
	atomic_uint_least64_t clipped_samples;
};

/** abyssal_engine_audio_stream.magic of an open stream ("AMIX"). */
#define AUDIO_MIXER_MAGIC 0x58494D41u

/** Counters of the renderer (relaxed snapshot). */
typedef struct audio_mixer_counters
{
	uint64_t render_calls;
	uint64_t frames_rendered;
	uint64_t clipped_samples;
} audio_mixer_counters;

/**
 * @brief   Bytes of a stream with slot_count slots (stream, slots, voices),
 *          every part aligned on 64 bytes.
 * @param   slot_count  Slots (> 0).
 * @return  Total size, the stream first.
 */
size_t audio_mixer_size(uint32_t slot_count);

/**
 * @brief   Carve and initialise a stream in block (audio_mixer_size bytes,
 *          64-byte aligned): every slot free, master gain unity, counters 0.
 * @param   block        Memory of the stream (owned by the caller).
 * @param   sample_rate  Output rate, Hz.
 * @param   slot_count   Slots.
 * @return  The stream (at the start of block).
 */
abyssal_engine_audio_stream* audio_mixer_init(void* block, uint32_t sample_rate, uint32_t slot_count);

/** @brief Mark the stream closed (magic cleared). Owner, after the renderer stopped. */
void audio_mixer_shutdown(abyssal_engine_audio_stream* stream);

/**
 * @brief   Owner: publish a new voice in a free slot (plain fields, then the
 *          parameters, then play_gen with release).
 * @param   stream    Stream.
 * @param   slot      Free slot (acknowledged by done_gen).
 * @param   gen       New generation of the slot (never 0, differs from the previous one).
 * @param   samples   PCM (pinned by the owner until acknowledged).
 * @param   frames    Frames (1 .. AUDIO_MIXER_MAX_FRAMES).
 * @param   channels  1 or 2.
 * @param   loop      1 = loop.
 * @param   gains     audio_mixer_gains().
 * @param   step      audio_mixer_step().
 * @param   paused    1 = start paused.
 */
void audio_mixer_publish_play(abyssal_engine_audio_stream* stream, uint32_t slot, uint32_t gen, const int16_t* samples,
                              uint64_t frames, uint32_t channels, uint32_t loop, uint64_t gains, uint64_t step,
                              uint32_t paused);

/** @brief Owner: stop the voice gen of slot (store release). */
void audio_mixer_publish_stop(abyssal_engine_audio_stream* stream, uint32_t slot, uint32_t gen);

/** @brief Owner: new gains of a slot (relaxed). */
void audio_mixer_set_gains(abyssal_engine_audio_stream* stream, uint32_t slot, uint64_t gains);

/** @brief Owner: new step of a slot (relaxed). */
void audio_mixer_set_step(abyssal_engine_audio_stream* stream, uint32_t slot, uint64_t step);

/** @brief Owner: pause flag of a slot (relaxed). */
void audio_mixer_set_paused(abyssal_engine_audio_stream* stream, uint32_t slot, uint32_t paused);

/** @brief Owner: binaural word of a slot (relaxed; 0 = integer path). */
void audio_mixer_set_spatial(abyssal_engine_audio_stream* stream, uint32_t slot, uint64_t word);

/** @brief Owner: master gain, Q16 (relaxed). */
void audio_mixer_set_master(abyssal_engine_audio_stream* stream, uint32_t gain);

/**
 * @brief   Owner: generation the renderer acknowledged last for slot (load
 *          acquire): equal to the voice's generation = the renderer will never
 *          read its PCM again.
 */
uint32_t audio_mixer_done(const abyssal_engine_audio_stream* stream, uint32_t slot);

/** @brief Owner: renderer counters (relaxed snapshot). */
void audio_mixer_read_counters(const abyssal_engine_audio_stream* stream, audio_mixer_counters* counters);

/**
 * @brief   Q16 gain pair of a voice (pure, deterministic: integer isqrt,
 *          bit-by-bit exact, no libm).
 * @param   channels  1 (constant-power pan) or 2 (balance).
 * @param   volume    [0, ABYSSAL_AUDIO_MAX_VOLUME].
 * @param   pan       [-1, 1].
 * @return  Left gain (low 32 bits) | right gain (high 32 bits), Q16.
 */
uint64_t audio_mixer_gains(uint32_t channels, float volume, float pan);

/**
 * @brief   32.32 step of a voice (pure): asset_rate / output_rate x pitch.
 * @param   asset_rate   Hz (> 0).
 * @param   output_rate  Hz (> 0).
 * @param   pitch        [ABYSSAL_AUDIO_MIN_PITCH, ABYSSAL_AUDIO_MAX_PITCH].
 * @return  Step, in [1, AUDIO_MIXER_MAX_STEP] (never stalls).
 */
uint64_t audio_mixer_step(uint32_t asset_rate, uint32_t output_rate, float pitch);

/** @brief Q16 of a volume in [0, ABYSSAL_AUDIO_MAX_VOLUME] (pure, rounded to nearest). */
uint32_t audio_mixer_q16(float volume);

#endif /* _INC_AUDIO_MIXER_H_ */
