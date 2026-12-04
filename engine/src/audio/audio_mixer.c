/**
 * @file    audio_mixer.c
 * @brief   Render side of the audio mixer: abyssal_engine_audio_render and the
 *          lock-free slot mailboxes (see audio_mixer.h for the protocol).
 *
 * @details Integer-only mixing: Q16 gains, 32.32 positions, linear
 *          interpolation with a 16-bit fraction, int32 accumulation in a stack
 *          chunk, int64 products, saturation to int16. Bit-exact on every
 *          compiler setting. No allocation, no lock, no system call: the
 *          render path is safe in a real-time device callback
 *          (tst/check_frame_alloc.sh rule 7). Arithmetic right shifts of
 *          negative values are relied upon (GCC / Clang: arithmetic).
 *
 * @par Français
 *          Côté rendu du mélangeur : mixage entier (gains Q16, positions
 *          32.32, interpolation linéaire), saturation int16, aucune
 *          allocation, aucun verrou, aucun appel système.
 *
 * @note    Abyssal Engine
 */

#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#include "audio/audio_mixer.h"
#include "audio/audio_spatial_render.h"

// Lock-free on every shipped target, else the render path could take a hidden lock
// Sans verrou sur toutes les cibles, sinon le rendu pourrait prendre un verrou caché
_Static_assert(ATOMIC_INT_LOCK_FREE == 2 && sizeof(uint_least32_t) == sizeof(unsigned int),
               "32-bit atomics must be lock-free on the audio render path");
_Static_assert(ATOMIC_LLONG_LOCK_FREE == 2 && sizeof(uint_least64_t) == sizeof(unsigned long long),
               "64-bit atomics must be lock-free on the audio render path");

/** Round size up to a multiple of 64. */
static size_t align64(size_t size)
{
	return (size + 63u) & ~(size_t)63u;
}

size_t audio_mixer_size(uint32_t slot_count)
{
	return align64(sizeof(abyssal_engine_audio_stream)) + align64(sizeof(audio_slot) * (size_t)slot_count)
	       + align64(sizeof(audio_voice) * (size_t)slot_count);
}

abyssal_engine_audio_stream* audio_mixer_init(void* block, uint32_t sample_rate, uint32_t slot_count)
{
	unsigned char* base = (unsigned char*)block;
	abyssal_engine_audio_stream* stream = (abyssal_engine_audio_stream*)block;
	uint32_t i = 0;
	memset(block, 0, audio_mixer_size(slot_count));
	stream->magic = AUDIO_MIXER_MAGIC;
	stream->sample_rate = sample_rate;
	stream->slot_count = slot_count;
	stream->slots = (audio_slot*)(void*)(base + align64(sizeof(abyssal_engine_audio_stream)));
	stream->voices = (audio_voice*)(void*)(base + align64(sizeof(abyssal_engine_audio_stream))
	                                       + align64(sizeof(audio_slot) * (size_t)slot_count));
	atomic_init(&(stream->master_gain), AUDIO_MIXER_UNITY_GAIN);
	atomic_init(&(stream->render_calls), 0u);
	atomic_init(&(stream->frames_rendered), 0u);
	atomic_init(&(stream->clipped_samples), 0u);
	for(i = 0; i < slot_count; i++)
	{
		audio_slot* slot = &(stream->slots[i]);
		atomic_init(&(slot->play_gen), 0u);
		atomic_init(&(slot->stop_gen), 0u);
		atomic_init(&(slot->done_gen), 0u);
		atomic_init(&(slot->paused), 0u);
		atomic_init(&(slot->gains), 0u);
		atomic_init(&(slot->step), 0u);
		atomic_init(&(slot->spatial), 0u);
	}
	return stream;
}

void audio_mixer_shutdown(abyssal_engine_audio_stream* stream)
{
	stream->magic = 0;
}

/* ------------------------------------------------------------------ */
/* Owner side: publication (engine thread)                              */
/* ------------------------------------------------------------------ */

void audio_mixer_publish_play(abyssal_engine_audio_stream* stream, uint32_t slot, uint32_t gen, const int16_t* samples,
                              uint64_t frames, uint32_t channels, uint32_t loop, uint64_t gains, uint64_t step,
                              uint32_t paused)
{
	audio_slot* target = &(stream->slots[slot]);
	// Plain fields: the slot is free, the renderer reads them only after the release below
	// Champs simples : la case est libre, le rendu ne les lit qu'après le release ci-dessous
	target->samples = samples;
	target->frames = frames;
	target->channels = channels;
	target->loop = loop;
	atomic_store_explicit(&(target->gains), gains, memory_order_relaxed);
	atomic_store_explicit(&(target->step), step, memory_order_relaxed);
	atomic_store_explicit(&(target->paused), paused, memory_order_relaxed);
	atomic_store_explicit(&(target->play_gen), gen, memory_order_release);
}

void audio_mixer_publish_stop(abyssal_engine_audio_stream* stream, uint32_t slot, uint32_t gen)
{
	atomic_store_explicit(&(stream->slots[slot].stop_gen), gen, memory_order_release);
}

void audio_mixer_set_gains(abyssal_engine_audio_stream* stream, uint32_t slot, uint64_t gains)
{
	atomic_store_explicit(&(stream->slots[slot].gains), gains, memory_order_relaxed);
}

void audio_mixer_set_step(abyssal_engine_audio_stream* stream, uint32_t slot, uint64_t step)
{
	atomic_store_explicit(&(stream->slots[slot].step), step, memory_order_relaxed);
}

void audio_mixer_set_paused(abyssal_engine_audio_stream* stream, uint32_t slot, uint32_t paused)
{
	atomic_store_explicit(&(stream->slots[slot].paused), paused, memory_order_relaxed);
}

void audio_mixer_set_spatial(abyssal_engine_audio_stream* stream, uint32_t slot, uint64_t word)
{
	atomic_store_explicit(&(stream->slots[slot].spatial), word, memory_order_relaxed);
}

void audio_mixer_set_master(abyssal_engine_audio_stream* stream, uint32_t gain)
{
	atomic_store_explicit(&(stream->master_gain), gain, memory_order_relaxed);
}

uint32_t audio_mixer_done(const abyssal_engine_audio_stream* stream, uint32_t slot)
{
	// Acquire: every read of the PCM by the renderer happens before what the owner does next (asset release)
	// Acquire : toute lecture du PCM par le rendu précède ce que fait ensuite le propriétaire
	return (uint32_t)atomic_load_explicit(&(stream->slots[slot].done_gen), memory_order_acquire);
}

void audio_mixer_read_counters(const abyssal_engine_audio_stream* stream, audio_mixer_counters* counters)
{
	counters->render_calls = (uint64_t)atomic_load_explicit(&(stream->render_calls), memory_order_relaxed);
	counters->frames_rendered = (uint64_t)atomic_load_explicit(&(stream->frames_rendered), memory_order_relaxed);
	counters->clipped_samples = (uint64_t)atomic_load_explicit(&(stream->clipped_samples), memory_order_relaxed);
}

/* ------------------------------------------------------------------ */
/* Pure parameter conversion (owner side, deterministic)                */
/* ------------------------------------------------------------------ */

/** floor(sqrt(value)) of a 64-bit integer (bit by bit, exact). */
static uint64_t isqrt64(uint64_t value)
{
	uint64_t result = 0;
	uint64_t bit = (uint64_t)1 << 62;
	while(bit > value)
		bit >>= 2;
	while(0u != bit)
	{
		if(value >= result + bit)
		{
			value -= result + bit;
			result = (result >> 1) + bit;
		}
		else
			result >>= 1;
		bit >>= 2;
	}
	return result;
}

/** Q16 of x in [0, 1] (rounded to nearest). */
static uint64_t unit_q16(double x)
{
	return (uint64_t)(x * 65536.0 + 0.5);
}

/** Q16 of sqrt(x), x in [0, 1]: isqrt of x in Q32 (exact integer sqrt, no libm). */
static uint64_t sqrt_q16(double x)
{
	return isqrt64((uint64_t)(x * 4294967296.0 + 0.5));
}

uint32_t audio_mixer_q16(float volume)
{
	return (uint32_t)((double)volume * 65536.0 + 0.5);
}

uint64_t audio_mixer_gains(uint32_t channels, float volume, float pan)
{
	const double p = (double)pan;
	const uint64_t vol = audio_mixer_q16(volume);
	uint64_t left = 0;
	uint64_t right = 0;
	if(1u == channels)
	{
		// Constant power: left^2 + right^2 = 1 / puissance constante
		left = sqrt_q16((1.0 - p) * 0.5);
		right = sqrt_q16((1.0 + p) * 0.5);
	}
	else
	{
		// Balance: the far channel is lowered, the near one stays at unity / balance
		left = (p > 0.0) ? unit_q16(1.0 - p) : AUDIO_MIXER_UNITY_GAIN;
		right = (p < 0.0) ? unit_q16(1.0 + p) : AUDIO_MIXER_UNITY_GAIN;
	}
	left = (left * vol + 32768u) >> 16;
	right = (right * vol + 32768u) >> 16;
	return left | (right << 32);
}

uint64_t audio_mixer_step(uint32_t asset_rate, uint32_t output_rate, float pitch)
{
	const double step = (double)asset_rate / (double)output_rate * (double)pitch * 4294967296.0;
	const uint64_t fixed = (uint64_t)(step + 0.5);
	if(0u == fixed)
		return 1u; // never stalls / ne s'arrête jamais
	return (fixed > AUDIO_MIXER_MAX_STEP) ? AUDIO_MIXER_MAX_STEP : fixed;
}

/* ------------------------------------------------------------------ */
/* Renderer                                                             */
/* ------------------------------------------------------------------ */

/** Renderer: adopt new voices, apply stops and read the parameters of every slot (start of a render call). */
static void read_mailboxes(abyssal_engine_audio_stream* stream)
{
	uint32_t i = 0;
	for(i = 0; i < stream->slot_count; i++)
	{
		audio_slot* slot = &(stream->slots[i]);
		audio_voice* voice = &(stream->voices[i]);
		const uint32_t gen = (uint32_t)atomic_load_explicit(&(slot->play_gen), memory_order_acquire);
		if(gen != voice->gen)
		{
			// A new voice: its plain fields are visible (acquire), the owner keeps them until done_gen == gen
			// Nouvelle voix : ses champs simples sont visibles (acquire)
			voice->gen = gen;
			voice->active = 1u;
			voice->samples = slot->samples;
			voice->frames = slot->frames;
			voice->channels = slot->channels;
			voice->loop = slot->loop;
			voice->position = 0;
		}
		if(0u == voice->active)
			continue;
		if((uint32_t)atomic_load_explicit(&(slot->stop_gen), memory_order_acquire) == voice->gen)
		{
			voice->active = 0;
			atomic_store_explicit(&(slot->done_gen), voice->gen, memory_order_release);
			continue;
		}
		const uint64_t gains = (uint64_t)atomic_load_explicit(&(slot->gains), memory_order_relaxed);
		voice->gain_left = (uint32_t)(gains & 0xFFFFFFFFu);
		voice->gain_right = (uint32_t)(gains >> 32);
		voice->step = (uint64_t)atomic_load_explicit(&(slot->step), memory_order_relaxed);
		voice->paused = (uint32_t)atomic_load_explicit(&(slot->paused), memory_order_relaxed);
		voice->spatial = (uint64_t)atomic_load_explicit(&(slot->spatial), memory_order_relaxed);
	}
}

/** Linear interpolation of a and b at fraction / 65536 (exact a when fraction is 0). */
static int32_t lerp16(int32_t a, int32_t b, int32_t fraction)
{
	return a + (int32_t)(((int64_t)(b - a) * fraction) >> 16);
}

/** Q16 gain applied to a sample (product in 64 bits). */
static int32_t apply_gain(int32_t sample, uint32_t gain)
{
	return (int32_t)(((int64_t)sample * (int64_t)gain) >> 16);
}

/** Add frames of voice into acc (2 x frames int32); 1 when the voice reached its end (one-shot). */
static int mix_voice(audio_voice* voice, int32_t* acc, uint32_t frames)
{
	const uint64_t end = voice->frames << 32;
	const uint64_t last = voice->frames - 1u;
	uint32_t i = 0;
	for(i = 0; i < frames; i++)
	{
		const uint64_t index = voice->position >> 32;
		const uint64_t next = (index < last) ? index + 1u : (voice->loop ? 0u : index);
		const int32_t fraction = (int32_t)((voice->position >> 16) & 0xFFFFu);
		int32_t left = 0;
		int32_t right = 0;
		if(1u == voice->channels)
		{
			const int32_t sample = lerp16(voice->samples[index], voice->samples[next], fraction);
			left = sample;
			right = sample;
		}
		else
		{
			left = lerp16(voice->samples[2u * index], voice->samples[2u * next], fraction);
			right = lerp16(voice->samples[2u * index + 1u], voice->samples[2u * next + 1u], fraction);
		}
		acc[2u * i] += apply_gain(left, voice->gain_left);
		acc[2u * i + 1u] += apply_gain(right, voice->gain_right);
		voice->position += voice->step;
		if(voice->position >= end)
		{
			if(!voice->loop)
				return 1;
			voice->position %= end; // keeps the fraction: no drift / garde la fraction
		}
	}
	return 0;
}

/** Master gain and saturation of a chunk into out; returns the samples clipped. */
static uint64_t write_chunk(const int32_t* acc, int16_t* out, uint32_t samples, uint32_t master)
{
	uint64_t clipped = 0;
	uint32_t i = 0;
	for(i = 0; i < samples; i++)
	{
		int64_t value = ((int64_t)acc[i] * (int64_t)master) >> 16;
		if(value > INT16_MAX)
		{
			value = INT16_MAX;
			clipped++;
		}
		else if(value < INT16_MIN)
		{
			value = INT16_MIN;
			clipped++;
		}
		out[i] = (int16_t)value;
	}
	return clipped;
}

abyssal_engine_status abyssal_engine_audio_render(abyssal_engine_audio_stream* stream, int16_t* out, uint32_t frame_count)
{
	int32_t acc[2u * AUDIO_MIXER_CHUNK_FRAMES];
	uint64_t clipped = 0;
	uint32_t done = 0;
	uint32_t i = 0;
	if(NULL == stream || (NULL == out && 0u < frame_count))
		return NULL_POINTER_EXCEPTION;
	if(AUDIO_MIXER_MAGIC != stream->magic)
		return INVALID_PARAMETER_EXCEPTION;
	read_mailboxes(stream);
	const uint32_t master = (uint32_t)atomic_load_explicit(&(stream->master_gain), memory_order_relaxed);
	// Binaural voices need the spatial generation admitted for this call; else they take the integer path
	// Les voix binaurales exigent l'admission de la génération spatiale ; sinon chemin entier
	const int spatial = (NULL != stream->spatial) && audio_spatial_render_begin(stream->spatial);
	while(done < frame_count)
	{
		const uint32_t frames = (frame_count - done < AUDIO_MIXER_CHUNK_FRAMES) ? frame_count - done : AUDIO_MIXER_CHUNK_FRAMES;
		memset(acc, 0, sizeof(int32_t) * 2u * frames);
		for(i = 0; i < stream->slot_count; i++)
		{
			audio_voice* voice = &(stream->voices[i]);
			if(0u == voice->active || 0u != voice->paused)
				continue;
			const int binaural = spatial && 0u != (voice->spatial & AUDIO_SPATIAL_EFFECT_MASK)
			                     && (voice->spatial & AUDIO_SPATIAL_EFFECT_MASK) <= stream->spatial->effect_count;
			if(binaural ? audio_spatial_render(stream->spatial, voice, acc, frames) : mix_voice(voice, acc, frames))
			{
				// Last read of this PCM done: the owner may release the asset after its acquire
				// Dernière lecture de ce PCM : le propriétaire peut libérer l'asset après son acquire
				voice->active = 0;
				atomic_store_explicit(&(stream->slots[i].done_gen), voice->gen, memory_order_release);
			}
		}
		clipped += write_chunk(acc, out + 2u * (size_t)done, 2u * frames, master);
		done += frames;
	}
	if(spatial)
		audio_spatial_render_end(stream->spatial);
	atomic_fetch_add_explicit(&(stream->render_calls), 1u, memory_order_relaxed);
	atomic_fetch_add_explicit(&(stream->frames_rendered), (uint64_t)frame_count, memory_order_relaxed);
	atomic_fetch_add_explicit(&(stream->clipped_samples), clipped, memory_order_relaxed);
	return RETURN_SUCCESS;
}
