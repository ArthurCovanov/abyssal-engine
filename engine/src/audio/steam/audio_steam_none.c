/**
 * @file    audio_steam_none.c
 * @brief   Steam Audio backend NOT compiled (the default build): every HRTF
 *          request is valid but not effective, reason NOT_COMPILED (see
 *          audio_steam.h). Selected by the build file (CONVENTIONS §7.7).
 *
 * @note    Abyssal Engine
 */

#include "audio/steam/audio_steam.h"

size_t audio_steam_arena_bytes(const engine_tuning* tuning, uint32_t effects)
{
	(void)tuning;
	(void)effects;
	return 0u;
}

uint32_t audio_steam_compiled(void)
{
	return 0u;
}

uint32_t audio_steam_probe(audio_steam_state* state)
{
	state->probed = 1u;
	return 0u;
}

uint32_t audio_steam_open(audio_steam_state* state, engine_memory* memory, const engine_tuning* tuning,
                          uint32_t sample_rate, uint32_t effects, audio_spatial_stream* stream,
                          audio_spatial_effect* storage)
{
	(void)state;
	(void)memory;
	(void)tuning;
	(void)sample_rate;
	(void)effects;
	(void)stream;
	(void)storage;
	return ABYSSAL_AUDIO_REASON_NOT_COMPILED;
}

int audio_steam_close(audio_steam_state* state, engine_memory* memory, const engine_tuning* tuning)
{
	(void)state;
	(void)memory;
	(void)tuning;
	return 1;
}

void audio_steam_unload(audio_steam_state* state)
{
	(void)state;
}
