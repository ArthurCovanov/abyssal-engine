/**
 * @file    loader_audio.c
 * @brief   INTERNAL: built-in RES_AUDIO loader (Ogg Vorbis bytes -> 16-bit PCM), vorbisfile.
 *
 * @details The stream is opened with ov_open_callbacks over a memory cursor
 *          (no fopen; seekable, so ov_pcm_total gives the length) and decoded
 *          whole with the ov_read loop of audio/audio_engine.c load_ogg
 *          (signed 16-bit, host byte order). audio_engine.c is not used nor
 *          modified: this loader only produces PCM, the OpenAL buffer will be
 *          created by the audio backend later.
 *
 *          Accepted: 1 or 2 channels (the OpenAL mono16 / stereo16 formats of
 *          the engine), every chained link with the same channel count and
 *          rate. The first PCM reservation uses ov_pcm_total (a forgeable
 *          hint) capped to 64 x the input size (limits->audio_reserve_bytes
 *          overrides the cap); the buffer then grows by doubling (alloc +
 *          copy + free through the manager allocator; no realloc in
 *          resource_allocator) if the stream turns out longer; every size is
 *          checked against overflow and limits->audio_max_bytes. Inputs above
 *          LONG_MAX bytes are refused (long offsets in the vorbisfile
 *          callbacks).
 *          vorbisfile allocates its decoder state with its own malloc (not
 *          through the manager allocator); ov_clear frees it on every path.
 *
 *          Placeholder: one frame of silence, mono, 44100 Hz.
 *
 * @par Français
 *          Loader RES_AUDIO intégré : flux Ogg Vorbis ouvert par
 *          ov_open_callbacks sur un curseur mémoire, décodé entièrement en PCM
 *          16 bits (boucle ov_read de load_ogg, sans toucher audio_engine.c).
 *          1 ou 2 canaux ; tampon dimensionné par ov_pcm_total, agrandi par
 *          doublement si besoin, tailles bornées. Placeholder : une trame de
 *          silence, mono, 44100 Hz.
 *
 * @note    Abyssal Engine
 */

#include "resources/loader/resource_loader.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <vorbis/vorbisfile.h>

/** Sample rate of the placeholder. / Fréquence du placeholder. */
#define LOADER_AUDIO_PLACEHOLDER_RATE 44100u
/** Bytes asked per ov_read call. / Octets demandés par appel à ov_read. */
#define LOADER_AUDIO_READ_CHUNK 4096
/** Default cap of the first PCM reservation: this many times the compressed input size. */
#define LOADER_AUDIO_RESERVE_RATIO 64u

/** Memory cursor used as the vorbisfile datasource. / Curseur mémoire source de vorbisfile. */
typedef struct ogg_memory_source
{
	const unsigned char* bytes;
	size_t size;
	size_t offset;
} ogg_memory_source;

/** PCM being decoded (header + samples allocated together). */
typedef struct ogg_pcm_buffer
{
	resource_audio_pcm* pcm; /**< Current block (NULL before the first allocation). */
	size_t capacity;         /**< Sample bytes available after the header. */
	size_t used;             /**< Sample bytes written. */
	size_t max_bytes;        /**< limits->audio_max_bytes. */
	size_t reserve_cap;      /**< Largest first reservation (forged length hints stay bounded). */
} ogg_pcm_buffer;

static size_t ogg_memory_read(void* out, size_t size, size_t count, void* datasource)
{
	ogg_memory_source* source = (ogg_memory_source*)datasource;
	size_t left = source->size - source->offset;
	size_t items;
	if(0u == size)
	{
		return 0u;
	}
	items = left / size;
	if(items > count)
	{
		items = count;
	}
	memcpy(out, source->bytes + source->offset, items * size);
	source->offset += items * size;
	return items;
}

static int ogg_memory_seek(void* datasource, ogg_int64_t offset, int whence)
{
	ogg_memory_source* source = (ogg_memory_source*)datasource;
	ogg_int64_t base;
	ogg_int64_t target;
	if(SEEK_SET == whence)
	{
		base = 0;
	}
	else if(SEEK_CUR == whence)
	{
		base = (ogg_int64_t)source->offset;
	}
	else if(SEEK_END == whence)
	{
		base = (ogg_int64_t)source->size;
	}
	else
	{
		return -1;
	}
	if((offset > 0 && base > INT64_MAX - offset) || base + offset < 0)
	{
		return -1;
	}
	target = base + offset;
	if((uint64_t)target > (uint64_t)source->size)
	{
		return -1;
	}
	source->offset = (size_t)target;
	return 0;
}

static long ogg_memory_tell(void* datasource)
{
	const ogg_memory_source* source = (const ogg_memory_source*)datasource;
	return (long)source->offset;
}

/** Cap of the first reservation: limits->audio_reserve_bytes, else RATIO x input size (saturating). */
static size_t loader_audio_reserve_cap(const void* user, size_t input_size)
{
	const resource_loader_limits* limits = (const resource_loader_limits*)user;
	if(NULL != limits && 0u != limits->audio_reserve_bytes)
	{
		return limits->audio_reserve_bytes;
	}
	if(input_size > ((size_t)-1) / LOADER_AUDIO_RESERVE_RATIO)
	{
		return (size_t)-1;
	}
	return input_size * LOADER_AUDIO_RESERVE_RATIO;
}

static size_t loader_audio_max_bytes(const void* user)
{
	const resource_loader_limits* limits = (const resource_loader_limits*)user;
	if(NULL == limits || 0u == limits->audio_max_bytes)
	{
		return RES_AUDIO_MAX_BYTES_DEFAULT;
	}
	return limits->audio_max_bytes;
}

/** Make room for at least needed sample bytes (doubling, bounded). */
static AbyssalReturnCode ogg_pcm_reserve(resource_loader_ctx* ctx, ogg_pcm_buffer* buffer, size_t needed)
{
	resource_audio_pcm* grown;
	size_t capacity;
	if(NULL != buffer->pcm && needed <= buffer->capacity)
	{
		return RETURN_SUCCESS;
	}
	if(needed > buffer->max_bytes)
	{
		return RESOURCE_DECODE_EXCEPTION;
	}
	capacity = (NULL == buffer->pcm) ? needed : buffer->capacity;
	while(capacity < needed)
	{
		capacity = (capacity > buffer->max_bytes / 2u) ? buffer->max_bytes : capacity * 2u;
	}
	if(capacity > ((size_t)-1) - sizeof(resource_audio_pcm))
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	grown = (resource_audio_pcm*)resource_loader_alloc(ctx, sizeof(resource_audio_pcm) + capacity);
	if(NULL == grown)
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	memset(grown, 0, sizeof(*grown));
	grown->samples = (int16_t*)(grown + 1);
	if(NULL != buffer->pcm)
	{
		memcpy(grown->samples, buffer->pcm->samples, buffer->used);
		resource_loader_free(ctx, buffer->pcm);
	}
	buffer->pcm = grown;
	buffer->capacity = capacity;
	return RETURN_SUCCESS;
}

static int loader_audio_host_big_endian(void)
{
	const uint16_t probe = 1u;
	unsigned char first;
	memcpy(&first, &probe, 1u);
	return 0u == first;
}

/** Decode every packet of an opened stream into buffer. */
static AbyssalReturnCode ogg_decode_stream(resource_loader_ctx* ctx, OggVorbis_File* file, ogg_pcm_buffer* buffer,
	uint32_t* channels_out, uint32_t* rate_out)
{
	vorbis_info* info = ov_info(file, -1);
	ogg_int64_t total = ov_pcm_total(file, -1);
	int big_endian = loader_audio_host_big_endian();
	size_t frame_bytes;
	size_t estimate;
	AbyssalReturnCode code;
	if(NULL == info || info->channels < 1 || (uint32_t)info->channels > RES_AUDIO_MAX_CHANNELS || info->rate <= 0)
	{
		return RESOURCE_DECODE_EXCEPTION;
	}
	frame_bytes = (size_t)info->channels * sizeof(int16_t);
	/*
	 * First reservation. ov_pcm_total comes from the granule position of the
	 * last page: a crafted file can forge it, so it is only a hint.
	 * - A claimed length whose PCM exceeds max_bytes fails at once (the
	 *   stream says it is too long; no sentinel, so max_bytes == SIZE_MAX
	 *   cannot wrap).
	 * - Otherwise the reservation is min(claimed bytes, reserve_cap), with
	 *   reserve_cap = 64 x the compressed size by default, and at least one
	 *   frame. A real stream longer than the reservation goes through the
	 *   doubling growth of ogg_pcm_reserve, still bounded by max_bytes.
	 * So a tiny file claiming a huge length reserves at most reserve_cap.
	 */
	estimate = frame_bytes;
	if(total > 0)
	{
		if((uint64_t)total > (uint64_t)(buffer->max_bytes / frame_bytes))
		{
			return RESOURCE_DECODE_EXCEPTION;
		}
		estimate = (size_t)total * frame_bytes;
	}
	if(estimate > buffer->reserve_cap)
	{
		estimate = buffer->reserve_cap;
	}
	if(estimate < frame_bytes)
	{
		estimate = frame_bytes;
	}
	code = ogg_pcm_reserve(ctx, buffer, estimate);
	while(RETURN_SUCCESS == code)
	{
		char chunk[LOADER_AUDIO_READ_CHUNK];
		int section = 0;
		long got = ov_read(file, chunk, (int)sizeof(chunk), big_endian, 2, 1, &section);
		vorbis_info* link;
		if(0 == got)
		{
			break;
		}
		if(got < 0)
		{
			code = RESOURCE_DECODE_EXCEPTION;
			break;
		}
		link = ov_info(file, section);
		if(NULL == link || link->channels != info->channels || link->rate != info->rate)
		{
			code = RESOURCE_DECODE_EXCEPTION;
			break;
		}
		/* read into a chunk first so an exact estimate never grows at the end */
		code = ogg_pcm_reserve(ctx, buffer, buffer->used + (size_t)got);
		if(RETURN_SUCCESS == code)
		{
			memcpy((unsigned char*)buffer->pcm->samples + buffer->used, chunk, (size_t)got);
			buffer->used += (size_t)got;
		}
	}
	if(RETURN_SUCCESS != code)
	{
		return code;
	}
	if(0u == buffer->used || 0u != buffer->used % frame_bytes)
	{
		return RESOURCE_DECODE_EXCEPTION;
	}
	*channels_out = (uint32_t)info->channels;
	*rate_out = (uint32_t)info->rate;
	return RETURN_SUCCESS;
}

static AbyssalReturnCode loader_audio_decode(void* user, resource_loader_ctx* ctx, const void* bytes, size_t size,
	void** cpu_out)
{
	ogg_memory_source source;
	ogg_pcm_buffer buffer;
	OggVorbis_File file;
	ov_callbacks callbacks;
	uint32_t channels = 0;
	uint32_t rate = 0;
	AbyssalReturnCode code;
	if(NULL == cpu_out || (NULL == bytes && size > 0u))
	{
		return NULL_POINTER_EXCEPTION;
	}
	/* the vorbisfile tell / seek callbacks use long offsets (32-bit on Windows) */
	if(0u == size || size > (size_t)LONG_MAX)
	{
		return RESOURCE_DECODE_EXCEPTION;
	}
	source.bytes = (const unsigned char*)bytes;
	source.size = size;
	source.offset = 0;
	memset(&buffer, 0, sizeof(buffer));
	buffer.max_bytes = loader_audio_max_bytes(user);
	buffer.reserve_cap = loader_audio_reserve_cap(user, size);
	callbacks.read_func = ogg_memory_read;
	callbacks.seek_func = ogg_memory_seek;
	callbacks.close_func = NULL; /* the bytes belong to the manager */
	callbacks.tell_func = ogg_memory_tell;
	if(0 != ov_open_callbacks(&source, &file, NULL, 0, callbacks))
	{
		/* on failure ov_open_callbacks already cleared file */
		return RESOURCE_DECODE_EXCEPTION;
	}
	code = ogg_decode_stream(ctx, &file, &buffer, &channels, &rate);
	ov_clear(&file);
	if(RETURN_SUCCESS != code)
	{
		resource_loader_free(ctx, buffer.pcm);
		return code;
	}
	buffer.pcm->channels = channels;
	buffer.pcm->sample_rate = rate;
	buffer.pcm->frames = (uint64_t)(buffer.used / ((size_t)channels * sizeof(int16_t)));
	buffer.pcm->size = buffer.used;
	buffer.pcm->is_placeholder = 0;
	resource_loader_set_memory(ctx, sizeof(resource_audio_pcm) + buffer.capacity, 0);
	*cpu_out = buffer.pcm;
	return RETURN_SUCCESS;
}

static void loader_audio_destroy(void* user, resource_loader_ctx* ctx, void* payload)
{
	(void)user;
	resource_loader_free(ctx, payload);
}

static AbyssalReturnCode loader_audio_placeholder(void* user, resource_loader_ctx* ctx, void** payload_out)
{
	resource_audio_pcm* pcm;
	size_t total = sizeof(resource_audio_pcm) + sizeof(int16_t);
	(void)user;
	if(NULL == payload_out)
	{
		return NULL_POINTER_EXCEPTION;
	}
	pcm = (resource_audio_pcm*)resource_loader_alloc(ctx, total);
	if(NULL == pcm)
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	memset(pcm, 0, total);
	pcm->channels = 1u;
	pcm->sample_rate = LOADER_AUDIO_PLACEHOLDER_RATE;
	pcm->frames = 1u;
	pcm->is_placeholder = 1;
	pcm->size = sizeof(int16_t);
	pcm->samples = (int16_t*)(pcm + 1);
	resource_loader_set_memory(ctx, total, 0);
	*payload_out = pcm;
	return RETURN_SUCCESS;
}

void resource_loader_audio(resource_loader* out, const resource_loader_limits* limits)
{
	if(NULL == out)
	{
		return;
	}
	memset(out, 0, sizeof(*out));
	out->type = RES_AUDIO;
	out->name = "audio";
	out->user = (void*)limits;
	out->user_size = (NULL != limits) ? sizeof(*limits) : 0u; /* copied by the manager at registration */
	out->decode = loader_audio_decode;
	out->destroy_cpu = loader_audio_destroy;
	out->destroy = loader_audio_destroy;
	out->make_placeholder = loader_audio_placeholder;
}
