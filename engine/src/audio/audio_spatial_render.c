/**
 * @file    audio_spatial_render.c
 * @brief   Render side of the binaural hook (see audio_spatial_render.h).
 *
 * @details Real-time path: no allocation, no lock, no system call, no libm
 *          call (manual rounding), no log. The only external callee is the
 *          Steam Audio apply entry point (rule 7 audit: compiled with
 *          AUDIO_SPATIAL_RULE7_AUDIT the table call becomes a direct call so
 *          tst/check_audio_render.sh sees it as an undefined symbol).
 *
 * @par Français
 *          Rendu binaural : aucune allocation, aucun verrou, aucun appel
 *          système ; seul appel externe : l'application Steam Audio.
 *
 * @note    Abyssal Engine
 */

#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#include <phonon.h>

#include "audio/audio_spatial_render.h"

#if defined(AUDIO_SPATIAL_RULE7_AUDIT)
/* Audit build only: the table call is spelled as the direct SDK call it stands for */
#define SPATIAL_APPLY(api) ((void)(api), iplBinauralEffectApply)
#else
/** Exact SDK type of the stored entry point. */
typedef IPLAudioEffectState(IPLCALL* spatial_apply_fn)(IPLBinauralEffect effect, IPLBinauralEffectParams* params,
                                                       IPLAudioBuffer* in, IPLAudioBuffer* out);
#define SPATIAL_APPLY(api) ((spatial_apply_fn)(api)->binaural_effect_apply)
#endif

int audio_spatial_render_begin(audio_spatial_stream* spatial)
{
	return steam_alloc_gate_enter(&(spatial->arena->gate));
}

void audio_spatial_render_end(audio_spatial_stream* spatial)
{
	steam_alloc_gate_leave(&(spatial->arena->gate));
}

/** Q15 component of a unit-range float (owner side), rounded to nearest, clamped. */
static int32_t q15_of(float v)
{
	float scaled = v * 32767.0f;
	if(scaled > 32767.0f)
		scaled = 32767.0f;
	else if(scaled < -32767.0f)
		scaled = -32767.0f;
	return (int32_t)(scaled + ((scaled >= 0.0f) ? 0.5f : -0.5f));
}

uint64_t audio_spatial_word(uint32_t effect_index, float x, float y, float z)
{
	const uint64_t qx = (uint64_t)(uint16_t)(int16_t)q15_of(x);
	const uint64_t qy = (uint64_t)(uint16_t)(int16_t)q15_of(y);
	const uint64_t qz = (uint64_t)(uint16_t)(int16_t)q15_of(z);
	return (uint64_t)((effect_index + 1u) & AUDIO_SPATIAL_EFFECT_MASK) | (qx << 16) | (qy << 32) | (qz << 48);
}

static float component(uint64_t word, uint32_t shift)
{
	return (float)(int16_t)(uint16_t)((word >> shift) & 0xFFFFu) * (1.0f / 32767.0f);
}

/** Linear interpolation of a and b at fraction / 65536 (same law as the integer mixer). */
static int32_t lerp16(int32_t a, int32_t b, int32_t fraction)
{
	return a + (int32_t)(((int64_t)(b - a) * fraction) >> 16);
}

/** Next block of the voice as mono float (gain applied); 1 when a one-shot source ended inside it. */
static int source_block(audio_voice* voice, float* out, uint32_t frames)
{
	const uint64_t end = voice->frames << 32;
	const uint64_t last = voice->frames - 1u;
	const float gain = (float)voice->gain_left * (1.0f / (65536.0f * 32768.0f));
	uint32_t i = 0;
	for(i = 0; i < frames; i++)
	{
		const uint64_t index = voice->position >> 32;
		const uint64_t next = (index < last) ? index + 1u : (voice->loop ? 0u : index);
		const int32_t fraction = (int32_t)((voice->position >> 16) & 0xFFFFu);
		int32_t sample = 0;
		if(1u == voice->channels)
			sample = lerp16(voice->samples[index], voice->samples[next], fraction);
		else
			sample = (lerp16(voice->samples[2u * index], voice->samples[2u * next], fraction)
			          + lerp16(voice->samples[2u * index + 1u], voice->samples[2u * next + 1u], fraction))
			         / 2;
		out[i] = (float)sample * gain;
		voice->position += voice->step;
		if(voice->position >= end)
		{
			if(!voice->loop)
			{
				for(i = i + 1u; i < frames; i++)
					out[i] = 0.0f;
				return 1;
			}
			voice->position %= end;
		}
	}
	return 0;
}

/** Q15 of a float sample in the accumulator's int32 range (manual rounding, no libm). */
static int32_t acc_sample(float v)
{
	float scaled = v * 32768.0f;
	if(scaled > 16777216.0f)
		scaled = 16777216.0f;
	else if(scaled < -16777216.0f)
		scaled = -16777216.0f;
	return (int32_t)(scaled + ((scaled >= 0.0f) ? 0.5f : -0.5f));
}

int audio_spatial_render(audio_spatial_stream* spatial, audio_voice* voice, int32_t* acc, uint32_t frames)
{
	const uint32_t index = (uint32_t)(voice->spatial & AUDIO_SPATIAL_EFFECT_MASK) - 1u;
	audio_spatial_effect* fx = &(spatial->effects[index]);
	uint32_t produced = 0;
	if(fx->gen != voice->gen)
	{
		// A new voice on this effect: forget the previous one's block
		fx->gen = voice->gen;
		fx->read = 0u;
		fx->fill = 0u;
		fx->ended = 0u;
	}
	while(produced < frames)
	{
		if(fx->read == fx->fill)
		{
			if(fx->ended)
				return 1;
			float* outs[2] = { fx->out_left, fx->out_right };
			float* ins[1] = { fx->in };
			IPLAudioBuffer in_buffer;
			IPLAudioBuffer out_buffer;
			IPLBinauralEffectParams params;
			memset(&params, 0, sizeof(params));
			fx->ended = (uint32_t)source_block(voice, fx->in, AUDIO_SPATIAL_BLOCK);
			in_buffer.numChannels = 1;
			in_buffer.numSamples = (IPLint32)AUDIO_SPATIAL_BLOCK;
			in_buffer.data = ins;
			out_buffer.numChannels = 2;
			out_buffer.numSamples = (IPLint32)AUDIO_SPATIAL_BLOCK;
			out_buffer.data = outs;
			params.direction.x = component(voice->spatial, 16u);
			params.direction.y = component(voice->spatial, 32u);
			params.direction.z = component(voice->spatial, 48u);
			params.interpolation = IPL_HRTFINTERPOLATION_BILINEAR;
			params.spatialBlend = 1.0f;
			params.hrtf = (IPLHRTF)spatial->hrtf;
			params.peakDelays = NULL;
			(void)SPATIAL_APPLY(spatial->api)((IPLBinauralEffect)fx->effect, &params, &in_buffer, &out_buffer);
			fx->read = 0u;
			fx->fill = AUDIO_SPATIAL_BLOCK;
		}
		uint32_t n = frames - produced;
		if(n > fx->fill - fx->read)
			n = fx->fill - fx->read;
		for(uint32_t i = 0; i < n; i++)
		{
			acc[2u * (produced + i)] += acc_sample(fx->out_left[fx->read + i]);
			acc[2u * (produced + i) + 1u] += acc_sample(fx->out_right[fx->read + i]);
		}
		fx->read += n;
		produced += n;
	}
	return (fx->ended && fx->read == fx->fill) ? 1 : 0;
}
