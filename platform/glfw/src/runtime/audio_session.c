/** @file audio_session.c
 *  @brief Owner-thread audio session policy and clocked manual discard sink.
 */

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "api/platform_glfw.h"

#define NANOSECONDS_PER_SECOND 1000000000ull
#define MAX_SLEEP_NS 4000000ull
#define DISCARD_CHANNELS 2u

struct abyssal_platform_glfw_audio
{
	abyssal_engine* engine;
	abyssal_engine_audio_stream* manual;
	int16_t* discard;
	pthread_t worker;
	atomic_bool stopping;
	uint32_t frames;
	uint32_t catchup_limit;
	uint32_t rate;
};

static uint64_t monotonic_ns(void)
{
	struct timespec time;
	clock_gettime(CLOCK_MONOTONIC, &time);
	return (uint64_t)time.tv_sec * NANOSECONDS_PER_SECOND + (uint64_t)time.tv_nsec;
}

static void* discard_run(void* arg)
{
	abyssal_platform_glfw_audio* audio = arg;
	const uint64_t period = (uint64_t)audio->frames * NANOSECONDS_PER_SECOND / audio->rate;
	uint64_t due = monotonic_ns();
	uint32_t catchup = 0;
	while(!atomic_load_explicit(&audio->stopping, memory_order_relaxed))
	{
		const uint64_t now = monotonic_ns();
		if(now >= due)
		{
			(void)abyssal_engine_audio_render(audio->manual, audio->discard, audio->frames);
			due += period;
			if(++catchup >= audio->catchup_limit && now >= due)
				due = now + period; /* Drop backlog after a stall. */
		}
		else
		{
			const uint64_t remaining = due - now;
			struct timespec wait = { 0, (long)(remaining < MAX_SLEEP_NS ? remaining : MAX_SLEEP_NS) };
			catchup = 0;
			(void)nanosleep(&wait, NULL);
		}
	}
	return NULL;
}

static abyssal_engine_status start_manual(abyssal_platform_glfw_audio* audio,
                                           const abyssal_platform_glfw_audio_config* config,
                                           abyssal_engine_audio_desc* desc)
{
	audio->frames = config->buffer_frames ? config->buffer_frames : 1024u;
	audio->catchup_limit = config->buffer_count ? config->buffer_count : 4u;
	audio->rate = desc->sample_rate ? desc->sample_rate : 48000u;
	desc->sample_rate = audio->rate;
	const size_t frame_bytes = DISCARD_CHANNELS * sizeof(*audio->discard);
	if(SIZE_MAX / frame_bytes < audio->frames)
		return INVALID_PARAMETER_EXCEPTION;
	audio->discard = malloc((size_t)audio->frames * frame_bytes);
	if(NULL == audio->discard)
		return MEMORY_ALLOCATION_EXCEPTION;

	abyssal_engine_status status = abyssal_engine_audio_open(audio->engine, desc, &audio->manual);
	if(RETURN_SUCCESS != status)
		return status;
	atomic_init(&audio->stopping, 0);
	if(0 != pthread_create(&audio->worker, NULL, discard_run, audio))
	{
		(void)abyssal_engine_audio_close(audio->engine);
		return AUDIO_INIT_EXCEPTION;
	}
	return RETURN_SUCCESS;
}

void abyssal_platform_glfw_audio_config_init(abyssal_platform_glfw_audio_config* config)
{
	if(NULL != config)
		memset(config, 0, sizeof(*config));
}

abyssal_engine_status abyssal_platform_glfw_audio_start(abyssal_engine* engine,
                                                        const abyssal_platform_glfw_audio_config* config,
                                                        abyssal_platform_glfw_audio** out)
{
	if(NULL == out)
		return NULL_POINTER_EXCEPTION;
	*out = NULL;
	if(NULL == engine || NULL == config)
		return NULL_POINTER_EXCEPTION;

	abyssal_platform_glfw_audio* audio = calloc(1, sizeof(*audio));
	if(NULL == audio)
		return MEMORY_ALLOCATION_EXCEPTION;
	audio->engine = engine;
	abyssal_engine_audio_desc desc = { .sample_rate = config->sample_rate, .max_voices = config->max_voices };
	abyssal_engine_status status = config->silent ? AUDIO_INIT_EXCEPTION :
		abyssal_engine_audio_open_device(engine, &desc, ABYSSAL_AUDIO_BACKEND_SYSTEM);
	if(AUDIO_INIT_EXCEPTION == status)
	{
		status = start_manual(audio, config, &desc);
		if(RETURN_SUCCESS == status)
			fprintf(stderr, "Audio: no output device (%s): running silent\n",
			        config->silent ? "disabled" : "system playback unavailable");
	}
	else if(RETURN_SUCCESS == status)
	{
		abyssal_engine_audio_device_info info = {0};
		(void)abyssal_engine_audio_get_device_info(engine, &info, sizeof(info));
		printf("Audio: engine-owned device \"%s\" (%s) at %u Hz\n", info.name, info.driver, (unsigned)info.sample_rate);
		fflush(stdout);
	}
	if(RETURN_SUCCESS != status)
	{
		free(audio->discard);
		free(audio);
		return status;
	}
	*out = audio;
	return RETURN_SUCCESS;
}

void abyssal_platform_glfw_audio_stop(abyssal_platform_glfw_audio* audio)
{
	if(NULL == audio)
		return;
	if(NULL != audio->manual)
	{
		atomic_store_explicit(&audio->stopping, 1, memory_order_relaxed);
		(void)pthread_join(audio->worker, NULL);
	}
	else
	{
		abyssal_engine_status status = abyssal_engine_audio_device_suspend(audio->engine);
		if(RETURN_SUCCESS != status)
			fprintf(stderr, "Audio suspend failed: %s\n", abyssal_engine_status_string(status));
	}
	free(audio->discard);
	free(audio);
}

void abyssal_platform_glfw_audio_get_stats(const abyssal_platform_glfw_audio* audio,
                                           abyssal_platform_glfw_audio_stats* stats)
{
	if(NULL == audio || NULL == stats)
		return;
	memset(stats, 0, sizeof(*stats));
	abyssal_engine_audio_device_info info = {0};
	abyssal_engine_audio_stats mixer = {0};
	if(RETURN_SUCCESS == abyssal_engine_audio_get_device_info(audio->engine, &info, sizeof(info)))
	{
		stats->device_open = (int)info.has_device;
		stats->sample_rate = info.sample_rate;
		memcpy(stats->device_name, info.name, sizeof(stats->device_name));
	}
	if(RETURN_SUCCESS == abyssal_engine_audio_get_stats(audio->engine, &mixer, sizeof(mixer)))
		stats->frames_rendered = mixer.frames_rendered;
}
