/**
 * @file    062_test_audio.c
 * @brief   Engine audio API (Mission 0009) on the fake renderer with exact raw
 *          PCM assets (tst/fixture/raw_audio_codec.c): open / close and their
 *          checks, golden renders through the public API (pan laws, rate
 *          conversion, pitch, pause / resume, volume, master, stop), handle
 *          staleness, play descriptions, voice stealing (priority, age,
 *          renderer stalled), asset unload while playing with a poisoning
 *          allocator (freed PCM never read), OOM and budget refusal on open
 *          (nothing kept), AUDIO accounting back to its value at close and
 *          destroy, zero allocation of play / setters / render / frame path
 *          (--wrap malloc + counting host allocator), size negotiation of
 *          abyssal_engine_audio_stats, and a threaded stress test (one
 *          renderer thread against the engine thread, invariants checked).
 *
 * @par Français
 *          API audio de l'engine sur le faux renderer avec des assets PCM
 *          bruts exacts : ouverture, rendus de référence, poignées
 *          périmées, vol de voix, déchargement pendant la lecture
 *          (allocateur empoisonneur), échecs mémoire, comptabilité, zéro
 *          allocation, négociation de taille, test de charge à deux threads.
 *
 * @note    Abyssal Engine
 */

#include <math.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api/engine.h"
#include "core/engine_core.h"
#include "fixture/fake_renderer.h"
#include "fixture/frame_test_support.h"
#include "fixture/raw_audio_codec.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/* ------------------------------------------------------------------ */
/* Allocation interception (ld --wrap; accepted exception X of          */
/* docs/audit-globals-and-jumps.md: the wrap-malloc test gate)          */
/* ------------------------------------------------------------------ */

static volatile int g_counting = 0;
static unsigned long g_alloc_calls = 0;

void* __real_malloc(size_t size);
void* __real_calloc(size_t count, size_t size);
void* __real_realloc(void* ptr, size_t size);
void __real_free(void* ptr);

/* Prototypes for ld --wrap interposers (must stay external). / Prototypes des interposeurs --wrap */
void* __wrap_malloc(size_t size);
void* __wrap_calloc(size_t count, size_t size);
void* __wrap_realloc(void* ptr, size_t size);
void __wrap_free(void* ptr);
void* __wrap_malloc(size_t size)
{
	if(g_counting)
		g_alloc_calls++;
	return __real_malloc(size);
}

void* __wrap_calloc(size_t count, size_t size)
{
	if(g_counting)
		g_alloc_calls++;
	return __real_calloc(count, size);
}

void* __wrap_realloc(void* ptr, size_t size)
{
	if(g_counting)
		g_alloc_calls++;
	return __real_realloc(ptr, size);
}

void __wrap_free(void* ptr)
{
	if(g_counting)
		g_alloc_calls++;
	__real_free(ptr);
}

/* ------------------------------------------------------------------ */
/* Host allocator: counting, failure injection, poisoning on release    */
/* ------------------------------------------------------------------ */

/** Value written over every released block: a freed PCM read would show it. */
#define POISON_BYTE 0x5Au
#define POISON_SAMPLE ((int16_t)0x5A5A)

typedef struct counting_allocator
{
	unsigned long calls;     /* allocate calls */
	unsigned long fail_at;   /* 0 = never; N = the N-th call returns NULL */
	size_t live_bytes;
	long live_blocks;
} counting_allocator;

static void* test_allocate(void* user, size_t size, size_t alignment)
{
	counting_allocator* a = (counting_allocator*)user;
	a->calls++;
	if(0u != a->fail_at && a->calls == a->fail_at)
		return NULL;
	void* p = __real_malloc(size + alignment + sizeof(void*));
	if(NULL == p)
		return NULL;
	a->live_bytes += size;
	a->live_blocks++;
	uintptr_t raw = (uintptr_t)p;
	uintptr_t aligned = (raw + sizeof(void*) + alignment - 1u) & ~(uintptr_t)(alignment - 1u);
	((void**)aligned)[-1] = p;
	return (void*)aligned;
}

static void test_release(void* user, void* pointer, size_t size, size_t alignment)
{
	counting_allocator* a = (counting_allocator*)user;
	(void)alignment;
	a->live_bytes -= size;
	a->live_blocks--;
	memset(pointer, (int)POISON_BYTE, size); // a later read of this block shows the poison / lecture ultérieure visible
	__real_free(((void**)pointer)[-1]);
}

/* ------------------------------------------------------------------ */
/* In-memory files: raw PCM assets with known samples                   */
/* ------------------------------------------------------------------ */

#define FILE_CAPACITY 20000u
#define LONG_FRAMES 4800u

typedef struct mem_file
{
	const char* path;
	unsigned char bytes[FILE_CAPACITY];
	size_t size;
} mem_file;

typedef struct mem_source
{
	mem_file files[6];
	uint32_t count;
	long outstanding;
} mem_source;

static void mem_add_raw(mem_source* s, const char* path, uint32_t channels, uint32_t rate, const int16_t* samples, uint32_t frames)
{
	mem_file* f = &(s->files[s->count++]);
	f->path = path;
	f->size = raw_audio_file(f->bytes, FILE_CAPACITY, channels, rate, samples, frames);
}

static void mem_add_bytes(mem_source* s, const char* path, const char* text)
{
	mem_file* f = &(s->files[s->count++]);
	f->path = path;
	f->size = strlen(text);
	memcpy(f->bytes, text, f->size);
}

static abyssal_engine_status mem_read(void* user, const char* path, void** data, size_t* size)
{
	mem_source* s = (mem_source*)user;
	uint32_t i = 0;
	for(i = 0; i < s->count; i++)
	{
		if(0 == strcmp(s->files[i].path, path))
		{
			unsigned char* copy = (unsigned char*)__real_malloc(s->files[i].size);
			if(NULL == copy)
				return MEMORY_ALLOCATION_EXCEPTION;
			memcpy(copy, s->files[i].bytes, s->files[i].size);
			*data = copy;
			*size = s->files[i].size;
			s->outstanding++;
			return RETURN_SUCCESS;
		}
	}
	return FILE_NOT_FOUND_EXCEPTION;
}

static void mem_release(void* user, void* data, size_t size)
{
	mem_source* s = (mem_source*)user;
	(void)size;
	if(NULL == data)
		return;
	s->outstanding--;
	__real_free(data);
}

/** Sample k of the long asset (small values: 8 voices never clip). */
static int16_t long_sample(uint32_t k)
{
	return (int16_t)((int32_t)(k % 100u) * 10 - 500);
}

/* ------------------------------------------------------------------ */
/* World: engine on the fake GPU (no surface) with the raw files        */
/* ------------------------------------------------------------------ */

typedef struct world
{
	fake_gpu* gpu;
	abyssal_engine* engine;
	counting_allocator allocator;
	mem_source files;
	abyssal_engine_asset mono;     /* 48000 Hz, 1000 2000 3000 */
	abyssal_engine_asset stereo;   /* 48000 Hz, (100, -100) (200, -201) */
	abyssal_engine_asset half;     /* 24000 Hz, 0 100 200 */
	abyssal_engine_asset longer;   /* 48000 Hz, LONG_FRAMES frames of long_sample */
	abyssal_engine_asset data;     /* DATA, not audio */
} world;

static void world_open(world* w, int* failures)
{
	static const int16_t mono[3] = { 1000, 2000, 3000 };
	static const int16_t stereo[4] = { 100, -100, 200, -201 };
	static const int16_t half[3] = { 0, 100, 200 };
	int16_t longer[LONG_FRAMES];
	abyssal_engine_host host;
	abyssal_engine_config config;
	uint32_t k = 0;
	memset(w, 0, sizeof(*w));
	for(k = 0; k < LONG_FRAMES; k++)
		longer[k] = long_sample(k);
	mem_add_raw(&(w->files), "mono.raw", 1u, 48000u, mono, 3u);
	mem_add_raw(&(w->files), "stereo.raw", 2u, 48000u, stereo, 2u);
	mem_add_raw(&(w->files), "half.raw", 1u, 24000u, half, 3u);
	mem_add_raw(&(w->files), "long.raw", 1u, 48000u, longer, LONG_FRAMES);
	mem_add_bytes(&(w->files), "data.bin", "not audio");
	w->gpu = frame_test_gpu_new();
	frame_test_host(&host, w->gpu);
	host.log = fake_gpu_log;
	abyssal_engine_config_init(&config);
	config.memory.policy = ABYSSAL_MEMORY_POLICY_CONTROLLED; /* no budget until a test sets one */
	config.allocator.user = &(w->allocator);
	config.allocator.allocate = test_allocate;
	config.allocator.release = test_release;
	config.assets.source.user = &(w->files);
	config.assets.source.read = mem_read;
	config.assets.source.release = mem_release;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &(w->engine)) && NULL != w->engine, "create engine");
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w->engine, ABYSSAL_ASSET_AUDIO, "mono.raw", &(w->mono)), "load mono");
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w->engine, ABYSSAL_ASSET_AUDIO, "stereo.raw", &(w->stereo)), "load stereo");
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w->engine, ABYSSAL_ASSET_AUDIO, "half.raw", &(w->half)), "load half");
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w->engine, ABYSSAL_ASSET_AUDIO, "long.raw", &(w->longer)), "load long");
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w->engine, ABYSSAL_ASSET_DATA, "data.bin", &(w->data)), "load data");
}

/** Release the test's asset references (handles already released are skipped by the caller with id 0). */
static void world_release_assets(world* w)
{
	abyssal_engine_asset* all[5] = { &(w->mono), &(w->stereo), &(w->half), &(w->longer), &(w->data) };
	uint32_t i = 0;
	for(i = 0; i < 5u; i++)
	{
		if(0u != all[i]->id)
			(void)abyssal_engine_release_asset(w->engine, *(all[i]));
		all[i]->id = 0;
	}
}

/** Release the assets, destroy: host allocator balance 0, files released, exactly warnings WARNING lines and no ERROR. */
static void world_close_expecting(world* w, uint32_t warnings, int* failures)
{
	world_release_assets(w);
	abyssal_engine_destroy(w->engine);
	CHECK(0 == w->allocator.live_blocks && 0u == w->allocator.live_bytes, "host allocator balance 0 after destroy");
	CHECK(0 == w->files.outstanding, "every file buffer released");
	if(warnings != w->gpu->log_warnings || 0u != w->gpu->log_errors)
		fprintf(stderr, "    %u warning(s), %u error(s), last log: %s\n", w->gpu->log_warnings, w->gpu->log_errors, w->gpu->last_log);
	CHECK(warnings == w->gpu->log_warnings && 0u == w->gpu->log_errors, "expected warnings only, no error (no leaked reference)");
	free(w->gpu);
}

static void world_close(world* w, int* failures)
{
	world_close_expecting(w, 0u, failures);
}

static uint64_t audio_bytes(const world* w)
{
	return w->engine->memory.accounting.category[MEMORY_CATEGORY_AUDIO].current;
}

static abyssal_engine_audio_stats stats_of(world* w, int* failures)
{
	abyssal_engine_audio_stats s;
	memset(&s, 0, sizeof(s));
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_stats(w->engine, &s, (uint32_t)sizeof(s)), "get_stats");
	return s;
}

static abyssal_engine_voice_state state_of(world* w, abyssal_engine_voice v, int* failures)
{
	abyssal_engine_voice_state s = ABYSSAL_VOICE_PLAYING;
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_voice_state(w->engine, v, &s), "voice_state");
	return s;
}

static abyssal_engine_play_desc desc_of(float volume, float pan, float pitch, uint8_t loop, uint8_t priority)
{
	abyssal_engine_play_desc d;
	abyssal_engine_play_desc_init(&d);
	d.volume = volume;
	d.pan = pan;
	d.pitch = pitch;
	d.loop = loop;
	d.priority = priority;
	return d;
}

/** The left channel of out equals expected (frames), the right is zero (pan -1 renders). */
static int left_equals(const int16_t* out, const int16_t* expected, uint32_t frames)
{
	uint32_t i = 0;
	for(i = 0; i < frames; i++)
	{
		if(out[2u * i] != expected[i] || 0 != out[2u * i + 1u])
		{
			fprintf(stderr, "    frame %u: got (%d, %d), expected (%d, 0)\n", i, out[2u * i], out[2u * i + 1u], expected[i]);
			return 0;
		}
	}
	return 1;
}

/* ------------------------------------------------------------------ */
/* 1. Open / close                                                       */
/* ------------------------------------------------------------------ */

static void test_open_close(int* failures)
{
	world w;
	abyssal_engine_audio_stream* stream = NULL;
	abyssal_engine_audio_desc desc;
	abyssal_engine_voice voice = { 77u };
	world_open(&w, failures);
	const uint64_t audio0 = audio_bytes(&w);
	CHECK(0u < audio0, "the loaded PCM is counted in AUDIO");
	CHECK(0u == stats_of(&w, failures).sample_rate, "stats before open: sample_rate 0");
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_audio_play(w.engine, w.mono, NULL, &voice) && 0u == voice.id,
	      "play before open: ENGINE_STATE_EXCEPTION, voice zeroed");
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_audio_close(w.engine), "close before open");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_audio_open(NULL, NULL, &stream), "open: NULL engine");
	memset(&desc, 0, sizeof(desc));
	desc.sample_rate = 7999u;
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_open(w.engine, &desc, &stream) && NULL == stream, "rate 7999 refused");
	desc.sample_rate = 192001u;
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_open(w.engine, &desc, &stream), "rate 192001 refused");
	desc.sample_rate = 0;
	desc.max_voices = ABYSSAL_AUDIO_MAX_VOICES + 1u;
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_open(w.engine, &desc, &stream), "257 voices refused");
	desc.max_voices = 0;
	desc.reserved[1] = 1u;
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_open(w.engine, &desc, &stream), "reserved field refused");
	CHECK(audio0 == audio_bytes(&w), "refused opens keep nothing");

	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(w.engine, NULL, &stream) && NULL != stream, "open with defaults");
	const uint64_t mixer_bytes = audio_bytes(&w) - audio0;
	CHECK(0u < mixer_bytes, "the mixer is counted in AUDIO");
	abyssal_engine_audio_stream* again = stream;
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_audio_open(w.engine, NULL, &again) && NULL == again, "open twice refused");
	abyssal_engine_audio_stats s = stats_of(&w, failures);
	CHECK(48000u == s.sample_rate && 32u == s.max_voices && 0u == s.active_voices, "defaults: 48000 Hz, 32 voices");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(w.engine), "close");
	CHECK(audio0 == audio_bytes(&w), "AUDIO back to its value before open");
	CHECK(0u == stats_of(&w, failures).sample_rate, "stats after close: zeros");

	desc.reserved[1] = 0;
	desc.sample_rate = 44100u;
	desc.max_voices = 4u;
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(w.engine, &desc, NULL), "open 44100 Hz, 4 voices (stream NULL accepted)");
	s = stats_of(&w, failures);
	CHECK(44100u == s.sample_rate && 4u == s.max_voices, "stats reflect the desc");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_play(w.engine, w.longer, NULL, &voice), "a voice still playing at destroy");
	world_close(&w, failures); // destroy closes the mixer before the asset layer / destroy ferme le mélangeur d'abord
	printf("  open / close: %llu bytes of mixer for 32 voices\n", (unsigned long long)mixer_bytes);
}

/* ------------------------------------------------------------------ */
/* 2. Golden renders through the public API                             */
/* ------------------------------------------------------------------ */

static void test_golden(int* failures)
{
	static const int16_t mono_left[4] = { 1000, 2000, 3000, 0 };
	static const int16_t half_up[7] = { 0, 50, 100, 150, 200, 200, 0 };
	static const int16_t pitched[7] = { 1000, 1500, 2000, 2500, 3000, 3000, 0 };
	static const int16_t halves[3] = { 500, 1000, 1500 };
	world w;
	abyssal_engine_audio_stream* stream = NULL;
	abyssal_engine_voice v = { 0 };
	abyssal_engine_play_desc d;
	int16_t out[32];
	world_open(&w, failures);
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(w.engine, NULL, &stream), "open");

	d = desc_of(1.0f, -1.0f, 1.0f, 0, 0);
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_play(w.engine, w.mono, &d, &v) && 0u != v.id, "play mono pan -1");
	CHECK(ABYSSAL_VOICE_PLAYING == state_of(&w, v, failures), "PLAYING before render");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 4u), "render");
	CHECK(left_equals(out, mono_left, 4u), "mono pan -1: 1000 2000 3000 then silence (bit-exact)");
	CHECK(ABYSSAL_VOICE_STOPPED == state_of(&w, v, failures), "one-shot STOPPED after its end");
	abyssal_engine_audio_stats s = stats_of(&w, failures);
	CHECK(1u == s.voices_started && 1u == s.voices_ended && 0u == s.active_voices && 0u == s.pending_voices, "ended voice reclaimed");

	CHECK(RETURN_SUCCESS == abyssal_engine_audio_play(w.engine, w.mono, NULL, &v), "play centre (NULL desc = defaults)");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 3u), "render");
	CHECK(707 == out[0] && 707 == out[1] && 1414 == out[2] && 1414 == out[3] && 2121 == out[4] && 2121 == out[5],
	      "mono centre constant power: 707 / 1414 / 2121 both sides");

	d = desc_of(1.0f, 0.5f, 1.0f, 0, 0);
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_play(w.engine, w.stereo, &d, &v), "play stereo pan +0.5");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 2u), "render");
	CHECK(50 == out[0] && -100 == out[1] && 100 == out[2] && -201 == out[3], "stereo balance +0.5: left halved, right kept");

	d = desc_of(1.0f, -1.0f, 1.0f, 0, 0);
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_play(w.engine, w.half, &d, &v), "play 24000 Hz asset on a 48000 Hz mixer");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 7u), "render");
	CHECK(left_equals(out, half_up, 7u), "rate conversion 24000 -> 48000: linear midpoints");

	d = desc_of(1.0f, -1.0f, 0.5f, 0, 0);
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_play(w.engine, w.mono, &d, &v), "play pitch 0.5");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 7u), "render");
	CHECK(left_equals(out, pitched, 7u), "pitch 0.5: twice as long, interpolated");

	d = desc_of(1.0f, -1.0f, 1.0f, 1, 0);
	d.paused = 1;
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_play(w.engine, w.mono, &d, &v), "play looped, paused");
	CHECK(ABYSSAL_VOICE_PAUSED == state_of(&w, v, failures), "PAUSED");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 4u) && 0 == out[0] && 0 == out[6], "paused: silent");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_resume(w.engine, v) && ABYSSAL_VOICE_PLAYING == state_of(&w, v, failures), "resume");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 4u) && 1000 == out[0] && 2000 == out[2] && 3000 == out[4]
	      && 1000 == out[6], "resumed from the start and looping");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_pause(w.engine, v) && RETURN_SUCCESS == abyssal_engine_audio_pause(w.engine, v),
	      "pause twice is fine");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 2u) && 0 == out[0], "paused again: silent");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_resume(w.engine, v), "resume");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 2u) && 2000 == out[0] && 3000 == out[2], "position kept across the pause");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_volume(w.engine, v, 0.5f), "set_volume 0.5");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 3u), "render");
	CHECK(left_equals(out, halves, 3u), "volume 0.5 applied at the next render");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_master_volume(w.engine, 2.0f), "master 2");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 1u) && 1000 == out[0], "volume 0.5 x master 2 = unity");
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_set_master_volume(w.engine, 4.5f)
	      && INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_set_master_volume(w.engine, NAN), "master out of range / NaN refused");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_master_volume(w.engine, 1.0f), "master 1");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_pan(w.engine, v, 1.0f), "set_pan +1");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 1u) && 0 == out[0] && 1000 == out[1], "pan +1 at volume 0.5: right only");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_pitch(w.engine, v, 2.0f) && RETURN_SUCCESS == abyssal_engine_audio_set_pan(w.engine, v, -1.0f)
	      && RETURN_SUCCESS == abyssal_engine_audio_set_volume(w.engine, v, 1.0f), "pitch 2, pan -1, volume 1");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 3u) && 3000 == out[0] && 2000 == out[2] && 1000 == out[4],
	      "pitch 2 skips every other frame of the loop");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_stop(w.engine, v) && ABYSSAL_VOICE_STOPPED == state_of(&w, v, failures),
	      "stop: STOPPED at once for the owner");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 4u) && 0 == out[0] && 0 == out[6], "stopped: silent");
	s = stats_of(&w, failures);
	CHECK(0u == s.active_voices && 0u == s.pending_voices && s.voices_started == s.voices_ended + s.voices_stopped,
	      "every voice accounted: started = ended + stopped");
	CHECK(0u == s.clipped_samples, "no clipping");
	world_close(&w, failures);
}

/* ------------------------------------------------------------------ */
/* 3. Handles, descriptions, asset errors, stats size                   */
/* ------------------------------------------------------------------ */

static void test_handles_and_checks(int* failures)
{
	world w;
	abyssal_engine_audio_stream* stream = NULL;
	abyssal_engine_voice v1 = { 0 }, v2 = { 0 }, bad = { 0 };
	abyssal_engine_voice_state st = ABYSSAL_VOICE_PLAYING;
	abyssal_engine_play_desc d;
	int16_t out[16];
	world_open(&w, failures);
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(w.engine, NULL, &stream), "open");

	bad.id = 0;
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_audio_stop(w.engine, bad), "stop id 0");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_audio_voice_state(w.engine, bad, &st) && ABYSSAL_VOICE_STOPPED == st,
	      "voice_state id 0: error, STOPPED");
	bad.id = ((uint64_t)1 << 32) | 9999u;
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_audio_set_volume(w.engine, bad, 1.0f), "slot out of range");
	bad.id = 3u;
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_audio_pause(w.engine, bad), "generation 0");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_audio_voice_state(w.engine, v1, NULL), "voice_state NULL state");

	CHECK(RETURN_SUCCESS == abyssal_engine_audio_play(w.engine, w.mono, NULL, &v1), "play v1");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 4u), "v1 to its end");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_stop(w.engine, v1), "stop of an ended voice: not an error");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_audio_set_volume(w.engine, v1, 1.0f)
	      && RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_audio_pause(w.engine, v1)
	      && RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_audio_resume(w.engine, v1)
	      && RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_audio_set_pan(w.engine, v1, 0.0f)
	      && RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_audio_set_pitch(w.engine, v1, 1.0f), "setters on an ended voice");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_play(w.engine, w.mono, NULL, &v2), "play v2 (same slot, next generation)");
	CHECK((v1.id & 0xFFFFFFFFu) == (v2.id & 0xFFFFFFFFu) && v1.id != v2.id, "slot reused with a new generation");
	CHECK(ABYSSAL_VOICE_STOPPED == state_of(&w, v1, failures) && ABYSSAL_VOICE_PLAYING == state_of(&w, v2, failures),
	      "the stale handle never reaches the new voice");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_audio_set_volume(w.engine, v1, 0.0f), "stale handle refused");
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_set_volume(w.engine, v2, -0.1f)
	      && INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_set_pan(w.engine, v2, 1.5f)
	      && INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_set_pitch(w.engine, v2, 8.5f), "setter ranges");

	const abyssal_engine_play_desc refused[] = {
		desc_of(-0.1f, 0.0f, 1.0f, 0, 0), desc_of(4.01f, 0.0f, 1.0f, 0, 0), desc_of(NAN, 0.0f, 1.0f, 0, 0),
		desc_of(1.0f, -1.01f, 1.0f, 0, 0), desc_of(1.0f, NAN, 1.0f, 0, 0), desc_of(1.0f, 0.0f, 0.1f, 0, 0),
		desc_of(1.0f, 0.0f, 8.01f, 0, 0), desc_of(1.0f, 0.0f, NAN, 0, 0), desc_of(1.0f, 0.0f, 1.0f, 2, 0)
	};
	uint32_t i = 0;
	for(i = 0; i < sizeof(refused) / sizeof(refused[0]); i++)
	{
		abyssal_engine_voice v = { 99u };
		CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_play(w.engine, w.mono, &refused[i], &v) && 0u == v.id,
		      "out-of-range play desc refused, voice zeroed");
	}
	d = desc_of(1.0f, 0.0f, 1.0f, 0, 0);
	d.reserved = 1;
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_play(w.engine, w.mono, &d, NULL), "reserved refused");
	CHECK(RESOURCE_TYPE_EXCEPTION == abyssal_engine_audio_play(w.engine, w.data, NULL, NULL), "a DATA asset is not playable");
	abyssal_engine_asset gone = w.half;
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, gone), "release half");
	w.half.id = 0;
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_audio_play(w.engine, gone, NULL, NULL), "released asset not playable");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_play(w.engine, w.mono, NULL, NULL), "fire and forget (voice NULL)");

	// Size negotiation of audio_stats (§8.20) / négociation de taille
	abyssal_engine_audio_stats s;
	unsigned char big[sizeof(abyssal_engine_audio_stats) + 16u];
	memset(&s, 0xAB, sizeof(s));
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_get_stats(w.engine, &s, 0u), "stats size 0 refused");
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_get_stats(w.engine, &s, (uint32_t)sizeof(s) - 4u), "stats size inside a field refused");
	CHECK(0xABABABABu == s.sample_rate, "a refused call writes nothing");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_audio_get_stats(w.engine, NULL, (uint32_t)sizeof(s)), "NULL stats");
	memset(big, 0xCD, sizeof(big));
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_stats(w.engine, (abyssal_engine_audio_stats*)(void*)big, (uint32_t)sizeof(big)),
	      "bigger caller struct accepted");
	memcpy(&s, big, sizeof(s));
	CHECK(48000u == s.sample_rate && 0xCD == big[sizeof(s)] && 0xCD == big[sizeof(big) - 1u], "current layout written, tail untouched");
	world_close(&w, failures);
}

/* ------------------------------------------------------------------ */
/* 4. Voice stealing                                                     */
/* ------------------------------------------------------------------ */

static void open_voices(world* w, uint32_t voices, abyssal_engine_audio_stream** stream, int* failures)
{
	abyssal_engine_audio_desc desc;
	memset(&desc, 0, sizeof(desc));
	desc.max_voices = voices;
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(w->engine, &desc, stream), "open with a voice limit");
}

static void test_stealing(int* failures)
{
	world w;
	abyssal_engine_audio_stream* stream = NULL;
	abyssal_engine_voice a = { 0 }, b = { 0 }, c = { 0 }, e = { 0 };
	abyssal_engine_play_desc p0 = desc_of(1.0f, 0.0f, 1.0f, 1, 0), p1 = desc_of(1.0f, 0.0f, 1.0f, 1, 1);
	int16_t out[8];
	world_open(&w, failures);
	open_voices(&w, 2u, &stream, failures);
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_play(w.engine, w.longer, &p1, &a), "A priority 1");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_play(w.engine, w.longer, &p0, &b), "B priority 0");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_play(w.engine, w.longer, &p0, &c), "C priority 0: steals");
	CHECK(ABYSSAL_VOICE_PLAYING == state_of(&w, a, failures) && ABYSSAL_VOICE_STOPPED == state_of(&w, b, failures)
	      && ABYSSAL_VOICE_PLAYING == state_of(&w, c, failures), "the lowest priority (B) was stolen, A kept");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_play(w.engine, w.longer, &p0, &e), "E priority 0: steals");
	CHECK(ABYSSAL_VOICE_STOPPED == state_of(&w, c, failures) && ABYSSAL_VOICE_PLAYING == state_of(&w, a, failures), "C stolen, A kept");
	abyssal_engine_audio_stats s = stats_of(&w, failures);
	CHECK(2u == s.voices_stolen && 2u == s.active_voices && 2u == s.pending_voices, "2 stolen, 2 live, 2 waiting for the renderer");
	// Renderer stalled: every slot is live or waiting for its acknowledgement -> refused, nothing changed
	// Rendu bloqué : toutes les cases vivantes ou en attente -> refusé, rien ne change
	abyssal_engine_voice f = { 5u }, g = { 5u }, h = { 5u }, i = { 0 };
	abyssal_engine_play_desc p2 = desc_of(1.0f, 0.0f, 1.0f, 1, 2);
	CHECK(AUDIO_PLAYING_EXCEPTION == abyssal_engine_audio_play(w.engine, w.longer, &p2, &f) && 0u == f.id,
	      "no free slot while the renderer has not acknowledged: AUDIO_PLAYING_EXCEPTION");
	CHECK(ABYSSAL_VOICE_PLAYING == state_of(&w, a, failures) && ABYSSAL_VOICE_PLAYING == state_of(&w, e, failures), "nothing changed");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 1u), "one render acknowledges the stolen voices");
	s = stats_of(&w, failures);
	CHECK(0u == s.pending_voices && 1u == s.plays_refused, "pending reclaimed; 1 refusal counted");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_play(w.engine, w.longer, &p2, &f), "F priority 2 steals the lowest (E, priority 0)");
	CHECK(ABYSSAL_VOICE_STOPPED == state_of(&w, e, failures) && ABYSSAL_VOICE_PLAYING == state_of(&w, a, failures), "E stolen, A kept");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_play(w.engine, w.longer, &p2, &g), "G priority 2 steals A (priority 1)");
	CHECK(ABYSSAL_VOICE_STOPPED == state_of(&w, a, failures) && ABYSSAL_VOICE_PLAYING == state_of(&w, f, failures), "A stolen, F kept");
	abyssal_engine_play_desc p1b = desc_of(1.0f, 0.0f, 1.0f, 0, 1);
	CHECK(AUDIO_PLAYING_EXCEPTION == abyssal_engine_audio_play(w.engine, w.longer, &p1b, &h) && 0u == h.id,
	      "priority 1 against two priority-2 voices: refused");
	CHECK(ABYSSAL_VOICE_PLAYING == state_of(&w, f, failures) && ABYSSAL_VOICE_PLAYING == state_of(&w, g, failures), "both kept");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 1u)
	      && RETURN_SUCCESS == abyssal_engine_audio_play(w.engine, w.longer, &p2, &i), "equal priority: the oldest goes");
	CHECK(ABYSSAL_VOICE_STOPPED == state_of(&w, f, failures) && ABYSSAL_VOICE_PLAYING == state_of(&w, g, failures)
	      && ABYSSAL_VOICE_PLAYING == state_of(&w, i, failures), "F (older) stolen, G kept");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_stop_all(w.engine), "stop_all");
	s = stats_of(&w, failures);
	CHECK(0u == s.active_voices && 2u == s.plays_refused, "stop_all: no live voice");
	world_close(&w, failures);
}

/* ------------------------------------------------------------------ */
/* 5. Asset unload while playing: pinned, never read after free          */
/* ------------------------------------------------------------------ */

/** No sample of out is the poison pattern. */
static int unpoisoned(const int16_t* out, uint32_t samples)
{
	uint32_t i = 0;
	for(i = 0; i < samples; i++)
	{
		if(POISON_SAMPLE == out[i])
			return 0;
	}
	return 1;
}

static void test_unload_while_playing(int* failures)
{
	world w;
	abyssal_engine_audio_stream* stream = NULL;
	abyssal_engine_voice v = { 0 };
	abyssal_engine_play_desc d = desc_of(1.0f, -1.0f, 1.0f, 1, 0);
	abyssal_engine_asset_stats as;
	int16_t out[2u * 200u];
	uint32_t count = 99u;
	uint32_t k = 0;
	int ok = 1;
	world_open(&w, failures);
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(w.engine, NULL, &stream), "open");
	const uint64_t long_pcm = (uint64_t)LONG_FRAMES * 2u;
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_play(w.engine, w.longer, &d, &v), "play the long asset, looped");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, w.longer), "the application releases its reference");
	w.longer.id = 0;
	CHECK(RETURN_SUCCESS == abyssal_engine_unload_unused_assets(w.engine, &count) && 0u == count, "unload_unused: the voice pins it");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_asset_cache_limit(w.engine, 0u), "cache limit 0 (evict at the last release)");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 200u), "render 200 frames");
	for(k = 0; k < 200u; k++)
		ok &= (out[2u * k] == long_sample(k));
	CHECK(ok, "the pinned PCM is still exact after the application's release");
	const uint64_t before_stop = audio_bytes(&w);
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_stop(w.engine, v), "stop");
	CHECK(RETURN_SUCCESS == abyssal_engine_unload_unused_assets(w.engine, &count) && 0u == count,
	      "stopped but not acknowledged: still pinned");
	CHECK(before_stop == audio_bytes(&w), "PCM still allocated until the renderer acknowledges");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 200u) && unpoisoned(out, 400u), "render: acknowledges, silent");
	CHECK(RETURN_SUCCESS == abyssal_engine_get_asset_stats(w.engine, &as, (uint32_t)sizeof(as)), "asset stats");
	abyssal_engine_audio_stats s = stats_of(&w, failures); // reclaims: the last reference goes, the cache limit 0 evicts
	CHECK(0u == s.pending_voices, "acknowledged slot reclaimed");
	CHECK(before_stop - audio_bytes(&w) >= long_pcm, "the PCM was freed after the acknowledgement (AUDIO dropped)");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 200u) && unpoisoned(out, 400u) && 0 == out[0] && 0 == out[398],
	      "renders after the free: silent, never the poison");
	world_close(&w, failures);
}

/* ------------------------------------------------------------------ */
/* 6. OOM and budget refusal on open                                    */
/* ------------------------------------------------------------------ */

static void test_open_failures(int* failures)
{
	world w;
	abyssal_engine_audio_stream* stream = NULL;
	abyssal_engine_memory_failure mf;
	world_open(&w, failures);
	const uint64_t audio0 = audio_bytes(&w);
	const long blocks0 = w.allocator.live_blocks;
	w.allocator.fail_at = w.allocator.calls + 1u;
	stream = (abyssal_engine_audio_stream*)(void*)&w;
	CHECK(MEMORY_ALLOCATION_EXCEPTION == abyssal_engine_audio_open(w.engine, NULL, &stream) && NULL == stream,
	      "host allocator failure: MEMORY_ALLOCATION_EXCEPTION, stream NULL");
	CHECK(audio0 == audio_bytes(&w) && blocks0 == w.allocator.live_blocks, "nothing kept after the failure");
	CHECK(0u == stats_of(&w, failures).sample_rate, "still closed");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_AUDIO, audio0 + 64u), "AUDIO budget: 64 bytes left");
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_audio_open(w.engine, NULL, &stream) && NULL == stream,
	      "budget refusal: MEMORY_BUDGET_EXCEEDED_EXCEPTION");
	CHECK(RETURN_SUCCESS == abyssal_engine_last_memory_failure(w.engine, &mf, (uint32_t)sizeof(mf))
	      && ABYSSAL_MEMORY_FAILURE_BUDGET == mf.reason && ABYSSAL_MEMORY_AUDIO == mf.category, "the refusal names the AUDIO budget");
	CHECK(audio0 == audio_bytes(&w) && blocks0 == w.allocator.live_blocks, "nothing kept after the refusal");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_AUDIO, ABYSSAL_MEMORY_UNLIMITED), "budget lifted");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(w.engine, NULL, &stream) && NULL != stream, "open succeeds afterwards");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(w.engine) && audio0 == audio_bytes(&w), "close: AUDIO back");
	world_close_expecting(&w, 1u, failures); // the budget refusal logs one WARNING (§8.15)
	// The asset layer keeps nothing either: AUDIO 0 once every asset is gone (checked through the allocator balance above)
}

/* ------------------------------------------------------------------ */
/* 7. Zero allocation: play, setters, stop, render, frame path           */
/* ------------------------------------------------------------------ */

static void test_zero_allocation(int* failures)
{
	world w;
	abyssal_engine_audio_stream* stream = NULL;
	abyssal_engine_voice v = { 0 }, l = { 0 };
	abyssal_engine_voice_state st;
	abyssal_engine_play_desc d = desc_of(0.8f, 0.2f, 1.3f, 1, 3);
	int16_t out[2u * 1024u];
	uint32_t round = 0;
	world_open(&w, failures);
	open_voices(&w, 4u, &stream, failures);
	const unsigned long host_calls = w.allocator.calls;
	g_alloc_calls = 0;
	g_counting = 1;
	for(round = 0; round < 50u; round++)
	{
		abyssal_engine_audio_stats s;
		(void)abyssal_engine_audio_play(w.engine, w.longer, &d, &l);
		(void)abyssal_engine_audio_play(w.engine, w.mono, NULL, &v);
		(void)abyssal_engine_audio_play(w.engine, w.stereo, NULL, NULL);
		(void)abyssal_engine_audio_set_volume(w.engine, l, 0.5f);
		(void)abyssal_engine_audio_set_pan(w.engine, l, -0.5f);
		(void)abyssal_engine_audio_set_pitch(w.engine, l, 0.75f);
		(void)abyssal_engine_audio_pause(w.engine, l);
		(void)abyssal_engine_audio_resume(w.engine, l);
		(void)abyssal_engine_audio_set_master_volume(w.engine, 0.9f);
		(void)abyssal_engine_audio_voice_state(w.engine, v, &st);
		(void)abyssal_engine_audio_get_stats(w.engine, &s, (uint32_t)sizeof(s));
		(void)abyssal_engine_audio_render(stream, out, 1024u);
		(void)abyssal_engine_audio_render(stream, out, 77u);
		(void)abyssal_engine_frame(w.engine, 1000u + (uint64_t)round * 16666667u, NULL, 0, NULL, 0); // collect on frame_begin
		(void)abyssal_engine_audio_stop(w.engine, v);
		if(0u == round % 10u)
			(void)abyssal_engine_audio_stop_all(w.engine);
	}
	g_counting = 0;
	CHECK(0u == g_alloc_calls, "no C library allocation in play / setters / stop / render / frame");
	CHECK(host_calls == w.allocator.calls, "no host allocator call either");
	abyssal_engine_audio_stats s = stats_of(&w, failures);
	CHECK(150u == s.voices_started + s.plays_refused, "every play accounted");
	printf("  zero allocation: %llu voices started, %llu stolen, %llu refused, %llu frames rendered\n",
	       (unsigned long long)s.voices_started, (unsigned long long)s.voices_stolen, (unsigned long long)s.plays_refused,
	       (unsigned long long)s.frames_rendered);
	world_close(&w, failures);
}

/* ------------------------------------------------------------------ */
/* 8. Threaded stress: renderer thread vs engine thread                  */
/* ------------------------------------------------------------------ */

#define STRESS_VOICES 8u
#define STRESS_OPS 40000u
#define STRESS_HANDLES 32u

typedef struct renderer_thread
{
	abyssal_engine_audio_stream* stream;
	atomic_int stop;
	uint64_t renders;
	uint64_t errors;
	uint64_t out_of_range;   /* samples beyond what 8 voices of these assets can produce */
	uint64_t poisoned;
	int64_t peak;
} renderer_thread;

static void* renderer_main(void* user)
{
	renderer_thread* r = (renderer_thread*)user;
	int16_t out[2u * 333u];
	uint32_t i = 0;
	while(0 == atomic_load_explicit(&(r->stop), memory_order_relaxed))
	{
		const uint32_t frames = 64u + (uint32_t)(r->renders % 270u); // uneven sizes / tailles irrégulières
		if(RETURN_SUCCESS != abyssal_engine_audio_render(r->stream, out, frames))
			r->errors++;
		for(i = 0; i < 2u * frames; i++)
		{
			const int64_t s = out[i] < 0 ? -(int64_t)out[i] : (int64_t)out[i];
			if(s > r->peak)
				r->peak = s;
			if(s > 8 * 3000)
				r->out_of_range++;
			if(POISON_SAMPLE == out[i])
				r->poisoned++;
		}
		r->renders++;
	}
	return NULL;
}

static void test_threaded_stress(int* failures)
{
	world w;
	renderer_thread r;
	pthread_t thread;
	abyssal_engine_voice handles[STRESS_HANDLES];
	abyssal_engine_asset assets[4];
	uint32_t x = 12345u;
	uint32_t op = 0;
	uint64_t unexpected = 0, invariant = 0, refused = 0;
	world_open(&w, failures);
	memset(&r, 0, sizeof(r));
	memset(handles, 0, sizeof(handles));
	atomic_init(&(r.stop), 0);
	open_voices(&w, STRESS_VOICES, &(r.stream), failures);
	assets[0] = w.mono;
	assets[1] = w.stereo;
	assets[2] = w.half;
	assets[3] = w.longer;
	CHECK(0 == pthread_create(&thread, NULL, renderer_main, &r), "renderer thread started");
	for(op = 0; op < STRESS_OPS; op++)
	{
		x = x * 1664525u + 1013904223u;
		const uint32_t pick = x >> 24;
		abyssal_engine_voice* h = &handles[(x >> 8) % STRESS_HANDLES];
		abyssal_engine_status st = RETURN_SUCCESS;
		switch(pick % 10u)
		{
			case 0:
			case 1:
			case 2:
			{
				abyssal_engine_play_desc d = desc_of((float)((x >> 4) % 100u) / 100.0f, (float)((int)((x >> 12) % 201u) - 100) / 100.0f,
				                                     0.5f + (float)((x >> 16) % 150u) / 100.0f, (uint8_t)((x >> 3) & 1u),
				                                     (uint8_t)((x >> 5) % 4u));
				st = abyssal_engine_audio_play(w.engine, assets[(x >> 20) % 4u], &d, h);
				if(AUDIO_PLAYING_EXCEPTION == st)
				{
					refused++;
					st = RETURN_SUCCESS;
				}
				break;
			}
			case 3:
				st = abyssal_engine_audio_stop(w.engine, *h);
				break;
			case 4:
				st = abyssal_engine_audio_set_volume(w.engine, *h, (float)((x >> 4) % 100u) / 100.0f);
				break;
			case 5:
				st = abyssal_engine_audio_set_pan(w.engine, *h, (float)((int)((x >> 12) % 201u) - 100) / 100.0f);
				break;
			case 6:
				st = abyssal_engine_audio_set_pitch(w.engine, *h, 0.5f + (float)((x >> 16) % 150u) / 100.0f);
				break;
			case 7:
				st = ((x >> 2) & 1u) ? abyssal_engine_audio_pause(w.engine, *h) : abyssal_engine_audio_resume(w.engine, *h);
				break;
			case 8:
			{
				abyssal_engine_voice_state vs;
				st = abyssal_engine_audio_voice_state(w.engine, *h, &vs);
				break;
			}
			default:
			{
				abyssal_engine_audio_stats s;
				st = abyssal_engine_audio_get_stats(w.engine, &s, (uint32_t)sizeof(s));
				if(s.active_voices > STRESS_VOICES || s.active_voices + s.pending_voices > 2u * STRESS_VOICES)
					invariant++;
				if(0u == (x >> 9) % 97u)
					st = abyssal_engine_audio_stop_all(w.engine);
				break;
			}
		}
		// A stale handle is the normal answer for a voice that ended meanwhile; id 0 = never played
		// Une poignée périmée est la réponse normale pour une voix terminée entre-temps
		if(RETURN_SUCCESS != st && RESOURCE_INVALID_HANDLE_EXCEPTION != st)
			unexpected++;
		if(0u == op % 64u)
			sched_yield();
	}
	atomic_store_explicit(&(r.stop), 1, memory_order_relaxed);
	CHECK(0 == pthread_join(thread, NULL), "renderer thread joined");
	int16_t out[64];
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_stop_all(w.engine) && RETURN_SUCCESS == abyssal_engine_audio_render(r.stream, out, 32u),
	      "stop_all + one render after the join");
	abyssal_engine_audio_stats s = stats_of(&w, failures);
	printf("  stress: %u ops, %llu renders, %llu voices started (%llu ended, %llu stopped, %llu stolen), %llu refused, peak %lld\n",
	       STRESS_OPS, (unsigned long long)r.renders, (unsigned long long)s.voices_started, (unsigned long long)s.voices_ended,
	       (unsigned long long)s.voices_stopped, (unsigned long long)s.voices_stolen, (unsigned long long)refused, (long long)r.peak);
	CHECK(0u == unexpected, "only RETURN_SUCCESS / stale handle / no voice available");
	CHECK(0u == invariant, "live <= max_voices and live + pending <= 2 x max_voices at every check");
	CHECK(0u == r.errors && 0u == r.out_of_range && 0u == r.poisoned, "renderer: no error, no impossible sample, no poison");
	CHECK(0u == s.active_voices && 0u == s.pending_voices, "everything stopped and acknowledged");
	CHECK(s.voices_started == s.voices_ended + s.voices_stopped, "started = ended + stopped");
	CHECK(s.render_calls == r.renders + 1u, "every render call counted");
	CHECK(0u < r.renders && 100u < s.voices_started, "the two threads really interleaved");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(w.engine), "close");
	world_release_assets(&w);
	uint32_t evicted = 0;
	CHECK(RETURN_SUCCESS == abyssal_engine_unload_unused_assets(w.engine, &evicted), "unload every asset");
	CHECK(0u == audio_bytes(&w), "AUDIO back to 0: no reference leaked by the voices");
	world_close(&w, failures);
}

int main(void)
{
	int failures = 0;
	printf("Abyssal Engine audio API tests (062)\n");
	test_open_close(&failures);
	test_golden(&failures);
	test_handles_and_checks(&failures);
	test_stealing(&failures);
	test_unload_while_playing(&failures);
	test_open_failures(&failures);
	test_zero_allocation(&failures);
	test_threaded_stress(&failures);
	if(0 != failures)
	{
		printf("%d failure(s)\n", failures);
		return 1;
	}
	printf("All tests passed\n");
	return 0;
}
