/**
 * @file    069_test_audio_spatial_api.c
 * @brief   Mission 0011 stage 1: public LOW spatial API on the fake renderer.
 *
 * @details play_spatial / set_listener / set_voice_pose / set_pan clearing
 *          spatial; pose validation; right-side louder than left through the
 *          public stream. Additive API only — does not touch quality settings.
 *
 * @note    Abyssal Engine
 */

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

#define FILE_CAPACITY 256u

typedef struct counting_allocator
{
	size_t live_bytes;
	long live_blocks;
} counting_allocator;

typedef struct mem_file
{
	const char* path;
	unsigned char bytes[FILE_CAPACITY];
	size_t size;
} mem_file;

typedef struct mem_source
{
	mem_file files[4];
	uint32_t count;
	long outstanding;
} mem_source;

typedef struct world
{
	counting_allocator allocator;
	mem_source files;
	fake_gpu* gpu;
	abyssal_engine* engine;
	abyssal_engine_asset mono;
} world;

static void* test_allocate(void* user, size_t size, size_t alignment)
{
	counting_allocator* a = (counting_allocator*)user;
	void* p = NULL;
	uintptr_t raw = 0;
	uintptr_t aligned = 0;
	p = malloc(size + alignment + sizeof(void*));
	if(NULL == p)
		return NULL;
	a->live_bytes += size;
	a->live_blocks++;
	raw = (uintptr_t)p;
	aligned = (raw + sizeof(void*) + alignment - 1u) & ~(uintptr_t)(alignment - 1u);
	((void**)aligned)[-1] = p;
	return (void*)aligned;
}

static void test_release(void* user, void* pointer, size_t size, size_t alignment)
{
	counting_allocator* a = (counting_allocator*)user;
	(void)alignment;
	a->live_bytes -= size;
	a->live_blocks--;
	free(((void**)pointer)[-1]);
}

static void mem_add_raw(mem_source* s, const char* path, uint32_t channels, uint32_t rate, const int16_t* samples,
                        uint32_t frames)
{
	mem_file* f = &(s->files[s->count++]);
	f->path = path;
	f->size = raw_audio_file(f->bytes, FILE_CAPACITY, channels, rate, samples, frames);
}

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
	free(data);
}

static void world_open(world* w, int* failures)
{
	abyssal_engine_host host;
	abyssal_engine_config config;
	const int16_t mono[8] = {8000, 8000, 8000, 8000, 8000, 8000, 8000, 8000};
	memset(w, 0, sizeof(*w));
	mem_add_raw(&(w->files), "mono.raw", 1u, 48000u, mono, 8u);
	w->gpu = frame_test_gpu_new();
	frame_test_host(&host, w->gpu);
	host.log = fake_gpu_log;
	abyssal_engine_config_init(&config);
	config.memory.policy = ABYSSAL_MEMORY_POLICY_CONTROLLED;
	config.allocator.user = &(w->allocator);
	config.allocator.allocate = test_allocate;
	config.allocator.release = test_release;
	config.assets.source.user = &(w->files);
	config.assets.source.read = mem_read;
	config.assets.source.release = mem_release;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &(w->engine)) && NULL != w->engine, "create");
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w->engine, ABYSSAL_ASSET_AUDIO, "mono.raw", &(w->mono)), "load mono");
}

static void world_close(world* w, int* failures)
{
	if(0u != w->mono.id)
		(void)abyssal_engine_release_asset(w->engine, w->mono);
	abyssal_engine_destroy(w->engine);
	CHECK(0 == w->allocator.live_blocks, "host allocator balance");
	CHECK(0 == w->files.outstanding, "files released");
	free(w->gpu);
}

static void pose_at(abyssal_engine_audio_pose* pose, float x, float y, float z)
{
	abyssal_engine_audio_pose_init(pose);
	pose->position[0] = x;
	pose->position[1] = y;
	pose->position[2] = z;
}

static void test_play_spatial_right(int* failures)
{
	world w;
	abyssal_engine_audio_stream* stream = NULL;
	abyssal_engine_audio_desc desc;
	abyssal_engine_play_desc play;
	abyssal_engine_audio_pose emitter;
	abyssal_engine_voice voice = {0};
	int16_t out[16];
	printf("play_spatial right louder\n");
	world_open(&w, failures);
	memset(&desc, 0, sizeof(desc));
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(w.engine, &desc, &stream) && NULL != stream, "open");
	abyssal_engine_play_desc_init(&play);
	play.volume = 1.0f;
	play.pan = 0.5f; /* ignored while spatial */
	pose_at(&emitter, 5.0f, 0.0f, 0.0f);
	CHECK(RETURN_SUCCESS == abyssal_engine_play_spatial(w.engine, w.mono, &play, &emitter, &voice), "play_spatial");
	CHECK(0u != voice.id, "voice id");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 4u), "render");
	CHECK(out[1] > 0, "right channel audible for +X emitter");
	CHECK(out[1] > out[0], "right > left for +X emitter");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(w.engine), "close");
	world_close(&w, failures);
}

static void test_listener_and_set_pose(int* failures)
{
	world w;
	abyssal_engine_audio_stream* stream = NULL;
	abyssal_engine_audio_desc desc;
	abyssal_engine_play_desc play;
	abyssal_engine_audio_pose emitter;
	abyssal_engine_audio_pose listener;
	abyssal_engine_voice voice = {0};
	int16_t out_b[16];
	printf("set_listener / set_voice_pose\n");
	world_open(&w, failures);
	memset(&desc, 0, sizeof(desc));
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(w.engine, &desc, &stream), "open");
	abyssal_engine_play_desc_init(&play);
	pose_at(&emitter, 0.0f, 0.0f, -2.0f);
	CHECK(RETURN_SUCCESS == abyssal_engine_play_spatial(w.engine, w.mono, &play, &emitter, &voice), "play");
	pose_at(&emitter, -8.0f, 0.0f, 0.0f);
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_voice_pose(w.engine, voice, &emitter), "set_voice_pose left");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out_b, 2u), "render left");
	CHECK(out_b[0] > out_b[1], "left louder after pose");
	abyssal_engine_audio_pose_init(&listener);
	listener.position[0] = -20.0f;
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_listener(w.engine, &listener), "set_listener");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(w.engine), "close");
	world_close(&w, failures);
}

static void test_set_pan_clears_spatial(int* failures)
{
	world w;
	abyssal_engine_audio_stream* stream = NULL;
	abyssal_engine_audio_desc desc;
	abyssal_engine_play_desc play;
	abyssal_engine_audio_pose emitter;
	abyssal_engine_voice voice = {0};
	int16_t out[16];
	printf("set_pan clears spatial\n");
	world_open(&w, failures);
	memset(&desc, 0, sizeof(desc));
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(w.engine, &desc, &stream), "open");
	abyssal_engine_play_desc_init(&play);
	pose_at(&emitter, 10.0f, 0.0f, 0.0f);
	CHECK(RETURN_SUCCESS == abyssal_engine_play_spatial(w.engine, w.mono, &play, &emitter, &voice), "play_spatial");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_set_pan(w.engine, voice, -1.0f), "set_pan hard left");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 2u), "render");
	CHECK(out[0] > 0 && 0 == out[1], "hard left after clear spatial");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(w.engine), "close");
	world_close(&w, failures);
}

static void test_pose_rejects(int* failures)
{
	world w;
	abyssal_engine_audio_stream* stream = NULL;
	abyssal_engine_audio_desc desc;
	abyssal_engine_play_desc play;
	abyssal_engine_audio_pose bad;
	abyssal_engine_voice voice = {0};
	printf("invalid pose rejected\n");
	world_open(&w, failures);
	memset(&desc, 0, sizeof(desc));
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(w.engine, &desc, &stream), "open");
	abyssal_engine_play_desc_init(&play);
	abyssal_engine_audio_pose_init(&bad);
	bad.forward[0] = 2.0f;
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_play_spatial(w.engine, w.mono, &play, &bad, &voice),
	      "bad play_spatial pose");
	CHECK(0u == voice.id, "voice stays 0");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_audio_set_listener(w.engine, NULL), "NULL listener refused");
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(w.engine), "close");
	world_close(&w, failures);
}

int main(void)
{
	int failures = 0;
	printf("069 audio spatial API LOW\n");
	test_play_spatial_right(&failures);
	test_listener_and_set_pose(&failures);
	test_set_pan_clears_spatial(&failures);
	test_pose_rejects(&failures);
	printf("%s (%d failure%s)\n", failures ? "FAILED" : "All 069 spatial API tests passed", failures,
	       failures == 1 ? "" : "s");
	return failures ? 1 : 0;
}
