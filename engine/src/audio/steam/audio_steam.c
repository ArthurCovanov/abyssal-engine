/**
 * @file    audio_steam.c
 * @brief   Optional Steam Audio backend (see audio_steam.h): compiled only with
 *          CMake ABYSSAL_AUDIO_STEAM=ON / Makefile AUDIO_STEAM=1.
 *
 * @details The library is loaded at run time (LoadLibraryA / dlopen) and only
 *          the entry points of the measured configuration are resolved; the
 *          engine never links it. The allocator trampolines below are the only
 *          callbacks handed to the SDK; they reach this engine through the X6
 *          process slot only (audio_steam_alloc.c).
 *
 * @par Français
 *          Backend Steam Audio optionnel : bibliothèque chargée à l'exécution,
 *          seule la configuration mesurée est créée.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include <phonon.h>

#include "audio/steam/audio_steam.h"
#include "core/return_codes.h"

/* Exact SDK types of the entry points stored untyped in audio_steam_owner_api / audio_spatial_api */
typedef IPLerror(IPLCALL* context_create_fn)(IPLContextSettings* settings, IPLContext* context);
typedef void(IPLCALL* context_release_fn)(IPLContext* context);
typedef IPLerror(IPLCALL* hrtf_create_fn)(IPLContext context, IPLAudioSettings* audio, IPLHRTFSettings* settings,
                                          IPLHRTF* hrtf);
typedef void(IPLCALL* hrtf_release_fn)(IPLHRTF* hrtf);
typedef IPLerror(IPLCALL* effect_create_fn)(IPLContext context, IPLAudioSettings* audio,
                                            IPLBinauralEffectSettings* settings, IPLBinauralEffect* effect);
typedef void(IPLCALL* effect_release_fn)(IPLBinauralEffect* effect);

/* ------------------------------------------------------------------ */
/* Library                                                              */
/* ------------------------------------------------------------------ */

#if defined(_WIN32)
#define STEAM_LIBRARY_NAME "phonon.dll"
static void* library_open(void)
{
	return (void*)LoadLibraryA(STEAM_LIBRARY_NAME);
}
static void* library_symbol(void* library, const char* name)
{
	// FARPROC to an object pointer through an integer: the documented way for run-time linking
	return (void*)(uintptr_t)GetProcAddress((HMODULE)library, name);
}
static void library_close(void* library)
{
	(void)FreeLibrary((HMODULE)library);
}
#else
#define STEAM_LIBRARY_NAME "libphonon.so"
static void* library_open(void)
{
	return dlopen(STEAM_LIBRARY_NAME, RTLD_NOW | RTLD_LOCAL);
}
static void* library_symbol(void* library, const char* name)
{
	return dlsym(library, name);
}
static void library_close(void* library)
{
	(void)dlclose(library);
}
#endif

/** Resolve one entry point into a typed function pointer slot (object-to-function through memcpy, no cast warning). */
static int resolve(void* library, const char* name, void* slot, size_t slot_size)
{
	void* symbol = library_symbol(library, name);
	if(NULL == symbol)
		return 0;
	memcpy(slot, &symbol, slot_size);
	return 1;
}

uint32_t audio_steam_compiled(void)
{
	return 1u;
}

uint32_t audio_steam_probe(audio_steam_state* state)
{
	if(state->probed)
		return state->library_ok;
	state->probed = 1u;
	state->version = (uint32_t)STEAMAUDIO_VERSION;
	state->library = library_open();
	if(NULL == state->library)
		return 0u;
	int ok = 1;
	ok &= resolve(state->library, "iplContextCreate", &(state->owner.context_create), sizeof(audio_spatial_fn));
	ok &= resolve(state->library, "iplContextRelease", &(state->owner.context_release), sizeof(audio_spatial_fn));
	ok &= resolve(state->library, "iplHRTFCreate", &(state->owner.hrtf_create), sizeof(audio_spatial_fn));
	ok &= resolve(state->library, "iplHRTFRelease", &(state->owner.hrtf_release), sizeof(audio_spatial_fn));
	ok &= resolve(state->library, "iplBinauralEffectCreate", &(state->owner.binaural_effect_create), sizeof(audio_spatial_fn));
	ok &= resolve(state->library, "iplBinauralEffectRelease", &(state->owner.binaural_effect_release), sizeof(audio_spatial_fn));
	ok &= resolve(state->library, "iplBinauralEffectApply", &(state->render_api.binaural_effect_apply), sizeof(audio_spatial_fn));
	if(!ok)
	{
		library_close(state->library);
		state->library = NULL;
		memset(&(state->owner), 0, sizeof(state->owner));
		memset(&(state->render_api), 0, sizeof(state->render_api));
		return 0u;
	}
	state->library_ok = 1u;
	return 1u;
}

void audio_steam_unload(audio_steam_state* state)
{
	if(NULL != state->library && !state->pinned)
	{
		library_close(state->library);
		state->library = NULL;
		state->library_ok = 0u;
		state->probed = 0u;
	}
}

/* ------------------------------------------------------------------ */
/* Allocator trampolines (X6): no engine pointer, no engine call        */
/* ------------------------------------------------------------------ */

static void* IPLCALL trampoline_allocate(IPLsize size, IPLsize alignment)
{
	return steam_alloc_allocate((size_t)size, (size_t)alignment);
}

static void IPLCALL trampoline_free(void* block)
{
	steam_alloc_free(block);
}

/* ------------------------------------------------------------------ */
/* Generation                                                           */
/* ------------------------------------------------------------------ */

size_t audio_steam_arena_bytes(const engine_tuning* tuning, uint32_t effects)
{
	if(effects <= 16u)
		return tuning->audio_steam_arena_bytes_16;
	if(effects <= 32u)
		return tuning->audio_steam_arena_bytes_32;
	return tuning->audio_steam_arena_bytes_64;
}

/** Ordered release of whatever exists (effects, HRTF, context): owner, after a successful drain. */
static void release_objects(audio_steam_state* state)
{
	uint32_t i = 0;
	if(NULL != state->stream)
	{
		for(i = 0; i < state->stream->effect_count; i++)
			if(NULL != state->stream->effects[i].effect)
			{
				IPLBinauralEffect effect = (IPLBinauralEffect)state->stream->effects[i].effect;
				((effect_release_fn)state->owner.binaural_effect_release)(&effect);
				state->stream->effects[i].effect = NULL;
			}
	}
	if(NULL != state->hrtf)
	{
		IPLHRTF hrtf = (IPLHRTF)state->hrtf;
		((hrtf_release_fn)state->owner.hrtf_release)(&hrtf);
		state->hrtf = NULL;
	}
	if(NULL != state->context)
	{
		IPLContext context = (IPLContext)state->context;
		((context_release_fn)state->owner.context_release)(&context);
		state->context = NULL;
	}
}

/** Retire the generation after its objects are released: unpublish, slot, then the arena block. */
static void retire(audio_steam_state* state, engine_memory* memory)
{
	steam_arena* arena = state->arena;
	void* block = arena->block;
	const size_t block_size = arena->block_size;
	steam_spill_sample sample;
	steam_alloc_sample(arena, &sample);
	state->closed_total += sample.total;
	state->closed_allocations += sample.allocations;
	state->closed_frees += sample.frees;
	state->closed_failures += sample.failures;
	steam_alloc_retire(arena);
	state->pinned = 0u; // drained and released: nothing is pinned any more, a later open may start a generation
	state->arena = NULL;
	state->stream = NULL;
	state->effect_count = 0u;
	engine_memory_free(memory, MEMORY_CATEGORY_AUDIO, block, block_size, STEAM_ALLOC_BLOCK_ALIGNMENT);
}

uint32_t audio_steam_open(audio_steam_state* state, engine_memory* memory, const engine_tuning* tuning,
                          uint32_t sample_rate, uint32_t effects, audio_spatial_stream* stream,
                          audio_spatial_effect* storage)
{
	uint32_t i = 0;
	if(!audio_steam_probe(state))
		return ABYSSAL_AUDIO_REASON_LIBRARY_MISSING;
	if(state->pinned || STEAM_CLAIM_OK != steam_alloc_claim())
		return ABYSSAL_AUDIO_REASON_SPATIAL_CONTEXT_BUSY;
	// The arena: one budget-admitted AUDIO allocation, on the owner thread, BEFORE any SDK call
	const size_t block_size = steam_alloc_block_size(audio_steam_arena_bytes(tuning, effects));
	void* block = (0u == block_size) ? NULL
	                                 : engine_memory_alloc(memory, MEMORY_CATEGORY_AUDIO, block_size, STEAM_ALLOC_BLOCK_ALIGNMENT);
	if(NULL == block)
	{
		steam_alloc_release_claim();
		return ABYSSAL_AUDIO_REASON_BUDGET;
	}
	state->arena = steam_alloc_init(block, block_size);
	steam_alloc_publish(state->arena);
	state->overflow_latched = 0u;
	state->overflow_logged = 0u;
	memset(stream, 0, sizeof(*stream));
	memset(storage, 0, sizeof(*storage) * (size_t)effects);
	stream->api = &(state->render_api);
	stream->arena = state->arena;
	stream->effects = storage;
	stream->effect_count = 0u;
	state->stream = stream;

	IPLContextSettings context_settings;
	memset(&context_settings, 0, sizeof(context_settings));
	context_settings.version = STEAMAUDIO_VERSION;
	context_settings.allocateCallback = trampoline_allocate;
	context_settings.freeCallback = trampoline_free;
	context_settings.simdLevel = IPL_SIMDLEVEL_AVX2; // the measured ceiling (ignored on ARM: NEON)
	IPLAudioSettings audio_settings;
	audio_settings.samplingRate = (IPLint32)sample_rate;
	audio_settings.frameSize = (IPLint32)AUDIO_SPATIAL_BLOCK;
	IPLHRTFSettings hrtf_settings;
	memset(&hrtf_settings, 0, sizeof(hrtf_settings));
	hrtf_settings.type = IPL_HRTFTYPE_DEFAULT;
	hrtf_settings.volume = 1.0f;
	IPLContext context = NULL;
	IPLHRTF hrtf = NULL;
	int ok = IPL_STATUS_SUCCESS == ((context_create_fn)state->owner.context_create)(&context_settings, &context)
	         && NULL != context;
	state->context = context;
	ok = ok && IPL_STATUS_SUCCESS == ((hrtf_create_fn)state->owner.hrtf_create)(context, &audio_settings, &hrtf_settings, &hrtf)
	     && NULL != hrtf;
	state->hrtf = hrtf;
	for(i = 0; ok && i < effects; i++)
	{
		IPLBinauralEffectSettings effect_settings;
		IPLBinauralEffect effect = NULL;
		effect_settings.hrtf = hrtf;
		ok = IPL_STATUS_SUCCESS
		         == ((effect_create_fn)state->owner.binaural_effect_create)(context, &audio_settings, &effect_settings, &effect)
		     && NULL != effect;
		storage[i].effect = effect;
		if(ok)
			stream->effect_count = i + 1u;
	}
	if(!ok)
	{
		// Partial open: the stream is not handed out, so only an SDK callback still inside the allocator can hold
		// the gate. Undrained: pin like a failed close (slot, descriptor, arena, SDK objects kept; the next
		// abyssal_engine_audio_close retries the drain). The library is loaded: never LIBRARY_MISSING.
		if(!steam_alloc_drain(state->arena, tuning->audio_steam_drain_polls))
		{
			state->pinned = 1u;
			return ABYSSAL_AUDIO_REASON_SPATIAL_INIT_FAILED;
		}
		release_objects(state);
		retire(state, memory);
		return ABYSSAL_AUDIO_REASON_SPATIAL_INIT_FAILED;
	}
	stream->hrtf = state->hrtf;
	state->effect_count = effects;
	return 0u;
}

int audio_steam_close(audio_steam_state* state, engine_memory* memory, const engine_tuning* tuning)
{
	if(NULL == state->arena)
		return 1;
	if(!steam_alloc_drain(state->arena, tuning->audio_steam_drain_polls))
	{
		state->pinned = 1u; // keep slot, descriptor, arena and SDK objects: never free under an admitted call
		return 0;
	}
	release_objects(state);
	retire(state, memory);
	return 1;
}
