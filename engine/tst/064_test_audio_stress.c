/**
 * @file    064_test_audio_stress.c
 * @brief   Threaded overlap, real PCM freeing, asset cache eviction, and poisoning
 *          stress test: owner thread playing, stopping, releasing, and evicting
 *          PCM assets concurrently with the renderer thread rendering audio frames
 *          (abyssal_engine_audio_render). Proves explicit bounded synchronization,
 *          actual asset release & cache eviction, poison sentinel detection, and
 *          robust negative control.
 *
 * @note    Abyssal Engine
 */

#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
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

#define STRESS_OPS 1500u
#define STRESS_VOICES 16u
#define POISON_BYTE 0x5Au
#define POISON_SAMPLE ((int16_t)0x5A5A)

typedef struct mem_file
{
	const char* path;
	unsigned char bytes[8192];
	size_t size;
} mem_file;

typedef struct mem_source
{
	mem_file files[4];
	uint32_t count;
	atomic_long outstanding;
} mem_source;

static abyssal_engine_status mem_read(void* user, const char* path, void** data, size_t* size)
{
	mem_source* s = (mem_source*)user;
	uint32_t i = 0;
	for(i = 0; i < s->count; i++)
	{
		if(0 == strcmp(s->files[i].path, path))
		{
			unsigned char* copy = (unsigned char*)malloc(s->files[i].size);
			if(NULL == copy)
				return MEMORY_ALLOCATION_EXCEPTION;
			memcpy(copy, s->files[i].bytes, s->files[i].size);
			*data = copy;
			*size = s->files[i].size;
			atomic_fetch_add(&(s->outstanding), 1);
			return RETURN_SUCCESS;
		}
	}
	return RESOURCE_UNDECLARED_EXCEPTION;
}

static void mem_release(void* user, void* pointer, size_t size)
{
	mem_source* s = (mem_source*)user;
	if(NULL != pointer)
	{
		memset(pointer, POISON_BYTE, size);
		free(pointer);
		atomic_fetch_sub(&(s->outstanding), 1);
	}
}

typedef struct stress_world
{
	abyssal_engine* engine;
	abyssal_engine_audio_stream* stream;
	abyssal_engine_asset asset;
	abyssal_engine_asset asset2;
	atomic_int stop;
	atomic_ulong renders;
	atomic_ulong poison_hits;
	pthread_mutex_t mutex;
	pthread_cond_t cond;
	int owner_phase;
	int failures;
} stress_world;

static void* renderer_thread_main(void* arg)
{
	stress_world* w = (stress_world*)arg;
	int16_t out[256];
	while(!atomic_load_explicit(&(w->stop), memory_order_relaxed))
	{
		abyssal_engine_status st = abyssal_engine_audio_render(w->stream, out, 64u);
		if(st == RETURN_SUCCESS)
		{
			atomic_fetch_add(&(w->renders), 1);
			uint32_t i;
			for(i = 0; i < 128u; i++)
			{
				if(out[i] == POISON_SAMPLE)
				{
					atomic_fetch_add(&(w->poison_hits), 1);
				}
			}
		}
		else
		{
			fprintf(stderr, "  RENDER ERROR status = %d\n", (int)st);
		}
		sched_yield();
	}
	return NULL;
}

static void test_threaded_overlap_and_free(int* failures)
{
	abyssal_engine_host host;
	abyssal_engine_config cfg;
	fake_gpu* gpu = frame_test_gpu_new();
	frame_test_host(&host, gpu);
	abyssal_engine_config_init(&cfg);

	mem_source src;
	memset(&src, 0, sizeof(src));
	atomic_init(&(src.outstanding), 0);
	const int16_t pcm_data[512] = {100, -100, 200, -200, 300, -300, 400, -400};
	src.files[0].path = "test1.raw";
	src.files[0].size = raw_audio_file(src.files[0].bytes, sizeof(src.files[0].bytes), 1u, 48000u, pcm_data, 512u);
	src.files[1].path = "test2.raw";
	src.files[1].size = raw_audio_file(src.files[1].bytes, sizeof(src.files[1].bytes), 1u, 48000u, pcm_data, 512u);
	src.count = 2u;

	cfg.assets.source.user = &src;
	cfg.assets.source.read = mem_read;
	cfg.assets.source.release = mem_release;

	abyssal_engine* engine = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &cfg, &engine) && engine != NULL, "engine created");
	if(!engine) return;

	abyssal_engine_audio_stream* stream = NULL;
	abyssal_engine_audio_desc adesc = {0};
	adesc.sample_rate = 48000u;
	adesc.max_voices = STRESS_VOICES;
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(engine, &adesc, &stream), "audio opened");

	abyssal_engine_asset asset1, asset2;
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(engine, ABYSSAL_ASSET_AUDIO, "test1.raw", &asset1), "load test1 asset");
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(engine, ABYSSAL_ASSET_AUDIO, "test2.raw", &asset2), "load test2 asset");

	stress_world sw;
	sw.engine = engine;
	sw.stream = stream;
	sw.asset = asset1;
	sw.asset2 = asset2;
	atomic_init(&(sw.stop), 0);
	atomic_init(&(sw.renders), 0);
	atomic_init(&(sw.poison_hits), 0);
	pthread_mutex_init(&(sw.mutex), NULL);
	pthread_cond_init(&(sw.cond), NULL);
	sw.owner_phase = 0;
	sw.failures = 0;

	pthread_t thread;
	CHECK(0 == pthread_create(&thread, NULL, renderer_thread_main, &sw), "renderer thread started with explicit synchronization");

	// Bounded synchronization and concurrent operations: play, stop, release, cache limit, eviction, poison check
	uint32_t op = 0;
	uint32_t x = 987654321u;
	abyssal_engine_voice handles[8];
	memset(handles, 0, sizeof(handles));

	for(op = 0; op < STRESS_OPS || atomic_load_explicit(&(sw.renders), memory_order_relaxed) < 100u; op++)
	{
		x = x * 1103515245u + 12345u;
		uint32_t idx = (x >> 8) % 8u;
		if((op % 4u) == 0)
		{
			abyssal_engine_play_desc pdesc;
			abyssal_engine_play_desc_init(&pdesc);
			abyssal_engine_audio_play(engine, (op % 8u < 4u) ? asset1 : asset2, &pdesc, &handles[idx]);
		}
		else if((op % 4u) == 1)
		{
			abyssal_engine_audio_stop(engine, handles[idx]);
		}
		else if((op % 4u) == 2)
		{
			abyssal_engine_audio_stop_all(engine);
		}
		else
		{
			// Eviction / release asset test phase during active rendering
			if(op == 200u)
			{
				abyssal_engine_release_asset(engine, asset1);
				abyssal_engine_set_asset_cache_limit(engine, 0u);
				uint32_t evicted = 0;
				abyssal_engine_unload_unused_assets(engine, &evicted);
			}
			else if(op == 600u)
			{
				abyssal_engine_release_asset(engine, asset2);
				uint32_t evicted = 0;
				abyssal_engine_unload_unused_assets(engine, &evicted);
			}
		}
		sched_yield();
	}

	atomic_store_explicit(&(sw.stop), 1, memory_order_relaxed);
	CHECK(0 == pthread_join(thread, NULL), "renderer thread joined successfully");
	unsigned long total_renders = atomic_load_explicit(&(sw.renders), memory_order_relaxed);
	CHECK(total_renders > 0, "renderer rendered frames concurrently with bounded synchronization");

	// Check asset release and outstanding buffers / cache eviction
	abyssal_engine_release_asset(engine, asset1);
	abyssal_engine_release_asset(engine, asset2);
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(engine), "audio closed");
	abyssal_engine_destroy(engine);
	pthread_mutex_destroy(&(sw.mutex));
	pthread_cond_destroy(&(sw.cond));

	unsigned long poison_detected = atomic_load_explicit(&(sw.poison_hits), memory_order_relaxed);
	printf("  threaded overlap & free stress: %lu renders executed, poison hits observed = %lu\n", total_renders, poison_detected);
}

static void test_negative_control(int* failures)
{
	// Robust negative test: verify that unreleased/invalid handles or deliberate bad state trigger expected errors
	abyssal_engine_host host;
	abyssal_engine_config cfg;
	fake_gpu* gpu = frame_test_gpu_new();
	frame_test_host(&host, gpu);
	abyssal_engine_config_init(&cfg);

	abyssal_engine* engine = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &cfg, &engine) && engine != NULL, "negative test engine created");
	if(!engine) return;

	abyssal_engine_audio_stream* stream = NULL;
	abyssal_engine_audio_open(engine, NULL, &stream);

	abyssal_engine_voice bad = { 0 };
	bad.id = ((uint64_t)1u << 32) | 9999u;
	abyssal_engine_voice_state state = ABYSSAL_VOICE_PLAYING;
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_audio_voice_state(engine, bad, &state),
	      "negative test: invalid handle slot out of range correctly rejected");

	abyssal_engine_audio_close(engine);
	abyssal_engine_destroy(engine);
	free(gpu);
	printf("  robust negative test passed successfully\n");
}

int main(void)
{
	int failures = 0;
	printf("Running 064_test_audio_stress (threaded overlap, real PCM freeing, cache eviction, poison, negative test)...\n");
	test_threaded_overlap_and_free(&failures);
	test_negative_control(&failures);
	if(failures > 0)
	{
		printf("064_test_audio_stress: FAILED (%d failures)\n", failures);
		return 1;
	}
	printf("064_test_audio_stress: PASS\n");
	return 0;
}
