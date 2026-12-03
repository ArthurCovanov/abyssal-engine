/**
 * @file    raw_audio_codec.c
 * @brief   TEST codecs of the audio tests (062): asset_codec_audio decodes a
 *          raw PCM file so the expected samples are exact; asset_codec_image
 *          refuses everything (as asset_codecs_none.c).
 *
 * @details Raw file: "OggS" (4 bytes: the asset layer sniffs the Ogg capture
 *          pattern before it calls the audio codec; nothing else of Ogg), channels (u32 LE, 1 or 2), sample rate
 *          (u32 LE), frames (u32 LE), then frames x channels int16 LE samples,
 *          nothing after. Selected by the test build file instead of
 *          asset_codecs_none.c (CONVENTIONS 7.7: codecs chosen by the build).
 *
 * @par Français
 *          Codecs de TEST : PCM brut exact pour l'audio, image refusée.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "fixture/raw_audio_codec.h"
#include "resources/assets/asset_codecs.h"

static uint32_t read_u32(const unsigned char* p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static AbyssalReturnCode raw_decode(void* user, resource_loader_ctx* ctx, const void* bytes, size_t size, void** cpu_out)
{
	const unsigned char* b = (const unsigned char*)bytes;
	uint32_t i = 0;
	(void)user;
	*cpu_out = NULL;
	if(size < RAW_AUDIO_HEADER_BYTES || 0 != memcmp(b, "OggS", 4u))
		return ASSET_UNSUPPORTED_EXCEPTION;
	const uint32_t channels = read_u32(b + 4);
	const uint32_t rate = read_u32(b + 8);
	const uint32_t frames = read_u32(b + 12);
	const size_t sample_bytes = (size_t)frames * channels * sizeof(int16_t);
	if((1u != channels && 2u != channels) || 0u == rate || 0u == frames || size != RAW_AUDIO_HEADER_BYTES + sample_bytes)
		return RESOURCE_DECODE_EXCEPTION;
	const size_t total = sizeof(resource_audio_pcm) + sample_bytes;
	resource_audio_pcm* pcm = (resource_audio_pcm*)resource_loader_alloc(ctx, total);
	if(NULL == pcm)
		return MEMORY_ALLOCATION_EXCEPTION;
	memset(pcm, 0, sizeof(*pcm));
	pcm->channels = channels;
	pcm->sample_rate = rate;
	pcm->frames = frames;
	pcm->size = sample_bytes;
	pcm->samples = (int16_t*)(void*)(pcm + 1);
	for(i = 0; i < frames * channels; i++)
		pcm->samples[i] = (int16_t)(uint16_t)((uint32_t)b[RAW_AUDIO_HEADER_BYTES + 2u * i] | ((uint32_t)b[RAW_AUDIO_HEADER_BYTES + 2u * i + 1u] << 8));
	resource_loader_set_memory(ctx, total, 0);
	*cpu_out = pcm;
	return RETURN_SUCCESS;
}

static void raw_destroy(void* user, resource_loader_ctx* ctx, void* payload)
{
	(void)user;
	resource_loader_free(ctx, payload);
}

static AbyssalReturnCode none_decode(void* user, resource_loader_ctx* ctx, const void* bytes, size_t size, void** cpu_out)
{
	(void)user;
	(void)ctx;
	(void)bytes;
	(void)size;
	*cpu_out = NULL;
	return ASSET_UNSUPPORTED_EXCEPTION;
}

static void none_destroy(void* user, resource_loader_ctx* ctx, void* payload)
{
	(void)user;
	(void)ctx;
	(void)payload;
}

void asset_codec_image(resource_loader* out)
{
	memset(out, 0, sizeof(*out));
	out->type = RES_IMAGE;
	out->name = "image (no codec, test)";
	out->decode = none_decode;
	out->destroy = none_destroy;
}

void asset_codec_audio(resource_loader* out)
{
	memset(out, 0, sizeof(*out));
	out->type = RES_AUDIO;
	out->name = "audio (raw PCM, test)";
	out->decode = raw_decode;
	out->destroy = raw_destroy;
}

size_t raw_audio_file(unsigned char* out, size_t capacity, uint32_t channels, uint32_t rate, const int16_t* samples,
                      uint32_t frames)
{
	const size_t size = RAW_AUDIO_HEADER_BYTES + (size_t)frames * channels * 2u;
	const uint32_t header[3] = { channels, rate, frames };
	uint32_t i = 0;
	uint32_t k = 0;
	if(size > capacity)
		return 0;
	memcpy(out, "OggS", 4u);
	for(k = 0; k < 3u; k++)
	{
		for(i = 0; i < 4u; i++)
			out[4u + 4u * k + i] = (unsigned char)(header[k] >> (8u * i));
	}
	for(i = 0; i < frames * channels; i++)
	{
		const uint16_t v = (uint16_t)samples[i];
		out[RAW_AUDIO_HEADER_BYTES + 2u * i] = (unsigned char)(v & 0xFFu);
		out[RAW_AUDIO_HEADER_BYTES + 2u * i + 1u] = (unsigned char)(v >> 8);
	}
	return size;
}
