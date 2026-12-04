/**
 * @file    065_test_audio_owned.c
 * @brief   Engine-owned audio device through the public API (Mission 0010), on the fake renderer
 *          and the explicitly clocked null device (no physical device needed):
 *          - device info size negotiation (short size refused, nothing written);
 *          - invalid backend / manual backend / reserved fields refused with no audio state left;
 *          - CONTROLLED AUDIO budget refusal leaves nothing open and the AUDIO accounting at 0;
 *          - open / suspend / resume (idempotent) / close, accounting back to 0;
 *          - manual sink: exactly N frames advance per render, silent (no voice) included;
 *          - destroy with a running owned device (destroy order: drain before free).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api/engine.h"
#include "fixture/frame_test_support.h"

#define CHECK(x) do { if(!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while(0)

static uint64_t audio_bytes(abyssal_engine* engine)
{
	abyssal_engine_memory_stats stats;
	memset(&stats, 0, sizeof(stats));
	if(RETURN_SUCCESS != abyssal_engine_get_memory_stats(engine, &stats, sizeof(stats)))
		return UINT64_MAX;
	return stats.category[ABYSSAL_MEMORY_AUDIO].current;
}

int main(void)
{
	abyssal_engine_host host;
	abyssal_engine_config cfg;
	abyssal_engine* engine = NULL;
	fake_gpu* gpu = frame_test_gpu_new();
	frame_test_host(&host, gpu);
	abyssal_engine_config_init(&cfg);
	cfg.memory.policy = ABYSSAL_MEMORY_POLICY_CONTROLLED;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &cfg, &engine));

	/* Size negotiation: a short size is refused before any write. */
	abyssal_engine_audio_device_info info;
	memset(&info, 0x55, sizeof(info));
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_get_device_info(engine, &info, sizeof(info) - 1u));
	CHECK(info.backend == 0x55555555u);
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_device_info(engine, &info, sizeof(info)));
	CHECK(0u == info.sample_rate && 0u == info.has_device && '\0' == info.name[0]);
	CHECK(info.backend_mask & (1u << ABYSSAL_AUDIO_BACKEND_NULL));

	/* Refusals leave no audio state and no AUDIO bytes. */
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_open_device(engine, NULL, 7u));
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_open_device(engine, NULL, ABYSSAL_AUDIO_BACKEND_MANUAL));
	abyssal_engine_audio_desc bad;
	memset(&bad, 0, sizeof(bad));
	bad.reserved[0] = 1u;
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_audio_open_device(engine, &bad, ABYSSAL_AUDIO_BACKEND_NULL));
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_audio_device_suspend(engine));
	CHECK(0u == audio_bytes(engine));

	/* CONTROLLED budget on AUDIO: open refused, rolled back, accounting at 0. */
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(engine, ABYSSAL_MEMORY_AUDIO, 64u));
	abyssal_engine_status refused = abyssal_engine_audio_open_device(engine, NULL, ABYSSAL_AUDIO_BACKEND_NULL);
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == refused || MEMORY_ALLOCATION_EXCEPTION == refused);
	CHECK(0u == audio_bytes(engine));
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_device_info(engine, &info, sizeof(info)));
	CHECK(0u == info.sample_rate);
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(engine, ABYSSAL_MEMORY_AUDIO, 0u));

	/* Owned clocked null device: open, idempotent suspend/resume, close back to 0. */
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open_device(engine, NULL, ABYSSAL_AUDIO_BACKEND_NULL));
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_audio_open_device(engine, NULL, ABYSSAL_AUDIO_BACKEND_NULL));
	abyssal_engine_audio_stream* stream = NULL;
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_audio_open(engine, NULL, &stream));
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_device_info(engine, &info, sizeof(info)));
	CHECK(info.backend == ABYSSAL_AUDIO_BACKEND_NULL && !info.has_device && info.sample_rate > 0);
	CHECK('\0' != info.name[0]);
	CHECK(0 == strcmp(info.driver, "Null"));
	CHECK(audio_bytes(engine) > 0u);
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_device_suspend(engine));
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_device_suspend(engine));
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_device_resume(engine));
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_device_resume(engine));
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(engine));
	CHECK(0u == audio_bytes(engine));

	/* Manual sink: silent (no voice), the host advances exactly the frames it renders. */
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open(engine, NULL, &stream));
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_device_info(engine, &info, sizeof(info)));
	CHECK(info.backend == ABYSSAL_AUDIO_BACKEND_MANUAL && !info.has_device && info.sample_rate > 0);
	CHECK('\0' == info.name[0] && '\0' == info.driver[0]);
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_audio_device_suspend(engine));
	int16_t discard[2u * 64u];
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, discard, 37u));
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, discard, 64u));
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, discard, 1u));
	abyssal_engine_audio_stats stats;
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_get_stats(engine, &stats, sizeof(stats)));
	CHECK(stats.frames_rendered == 102u);
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_close(engine));
	CHECK(0u == audio_bytes(engine));

	/* Destroy with a running owned device: the engine drains the device before freeing the mixer. */
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_open_device(engine, NULL, ABYSSAL_AUDIO_BACKEND_NULL));
	abyssal_engine_destroy(engine);
	free(gpu);
	puts("All owned audio device tests passed");
	return 0;
}
