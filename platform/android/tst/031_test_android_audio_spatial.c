/**
 * @file    031_test_android_audio_spatial.c
 * @brief   On-device LOW spatial math proof (Mission 0011 stage 1).
 *
 * @details Pure owner-thread pose/atten/pan + integer mixer gains on arm64.
 *          No Steam Audio, no APK, no audible playback — silence only. Run via
 *          tst/run_device_tests.sh (adb shell). Exit 0 = every check passed.
 *
 * @note    Abyssal Engine
 */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "audio/audio_mixer.h"
#include "audio/audio_spatial.h"

#define CHECK(expr, what) do { if(expr) printf("  ok   %s\n", what); \
	else { printf("  FAIL %s (line %d: %s)\n", what, __LINE__, #expr); (*failures)++; } } while(0)

#define STEP_ONE ((uint64_t)1 << 32)
#define TEST_BLOCK 4096u
#define TEST_SLOTS 2u

static int approx(float a, float b, float eps)
{
	return fabsf(a - b) <= eps;
}

/** Every check of the proof; failures counted through the caller's counter (no file-scope state). */
static void run_checks(int* failures)
{
	abyssal_engine_audio_pose listener;
	abyssal_engine_audio_pose right;
	abyssal_engine_audio_pose left;
	abyssal_engine_audio_pose far_right;
	unsigned char block[TEST_BLOCK];
	abyssal_engine_audio_stream* stream = NULL;
	int16_t mono[4] = {10000, 10000, 10000, 10000};
	int16_t out[8];
	uint64_t near_g = 0;
	uint64_t far_g = 0;
	uint32_t nl = 0, nr = 0, fl = 0, fr = 0;

	audio_spatial_pose_init(&listener);
	CHECK(audio_spatial_pose_valid(&listener), "default listener pose valid");
	listener.forward[0] = 2.0f;
	CHECK(!audio_spatial_pose_valid(&listener), "non-unit forward refused");
	audio_spatial_pose_init(&listener);

	CHECK(approx(audio_spatial_distance_atten(1.0f, 1.0f, 50.0f), 1.0f, 1e-5f), "d=min full");
	CHECK(approx(audio_spatial_distance_atten(50.0f, 1.0f, 50.0f), 0.0f, 1e-5f), "d=max silent");
	CHECK(audio_spatial_distance_atten(5.0f, 1.0f, 50.0f)
	      > audio_spatial_distance_atten(20.0f, 1.0f, 50.0f), "farther quieter");

	audio_spatial_pose_init(&right);
	right.position[0] = 10.0f;
	CHECK(approx(audio_spatial_pan(&listener, &right), 1.0f, 1e-4f), "pure right pan");
	audio_spatial_pose_init(&left);
	left.position[0] = -10.0f;
	CHECK(approx(audio_spatial_pan(&listener, &left), -1.0f, 1e-4f), "pure left pan");

	audio_spatial_pose_init(&right);
	right.position[0] = 2.0f;
	audio_spatial_pose_init(&far_right);
	far_right.position[0] = 30.0f;
	near_g = audio_spatial_gains(1u, 1.0f, &listener, &right, 1.0f, 50.0f);
	far_g = audio_spatial_gains(1u, 1.0f, &listener, &far_right, 1.0f, 50.0f);
	nl = (uint32_t)(near_g & 0xffffffffu);
	nr = (uint32_t)(near_g >> 32);
	fl = (uint32_t)(far_g & 0xffffffffu);
	fr = (uint32_t)(far_g >> 32);
	CHECK(nr > nl, "near-right: right gain > left");
	CHECK((uint64_t)nl + (uint64_t)nr > (uint64_t)fl + (uint64_t)fr, "near louder than far");

	CHECK(audio_mixer_size(TEST_SLOTS) <= TEST_BLOCK, "mixer fits block");
	stream = audio_mixer_init(block, 48000u, TEST_SLOTS);
	CHECK(NULL != stream, "mixer init");
	audio_mixer_publish_play(stream, 0u, 1u, mono, 4u, 1u, 0u, near_g, STEP_ONE, 0u);
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 4u), "render near-right");
	CHECK(out[1] > 0, "right channel audible");
	CHECK(out[1] > out[0], "right louder than left");

	/* Non-spatial centre mono stays bit-exact on arm64 (OFF path). */
	{
		const uint64_t centre = audio_mixer_gains(1u, 1.0f, 0.0f);
		const int32_t expected = (int32_t)(((int64_t)10000 * (int64_t)(uint32_t)(centre & 0xffffffffu)) >> 16);
		stream = audio_mixer_init(block, 48000u, TEST_SLOTS);
		audio_mixer_publish_play(stream, 0u, 1u, mono, 1u, 1u, 0u, centre, STEP_ONE, 0u);
		CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(stream, out, 1u), "render centre");
		CHECK(out[0] == (int16_t)expected && out[1] == (int16_t)expected, "non-spatial centre bit-exact");
	}
}

int main(void)
{
	int failures = 0;
	printf("031 android LOW spatial (A065 proof)\n");
	run_checks(&failures);
	printf("%s (%d failure%s)\n", failures ? "FAILED" : "All 031 android spatial checks passed", failures,
	       failures == 1 ? "" : "s");
	return failures ? 1 : 0;
}
