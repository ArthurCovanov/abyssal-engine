/**
 * @file    068_test_audio_spatial.c
 * @brief   Mission 0011 stage 1: pure LOW spatial math and integer mixer gains.
 *
 * @details Pose validation, inverse-clamped distance attenuation, azimuth pan,
 *          Q16 gains into the existing mixer (render path unchanged). Documents
 *          determinism: owner float math is deterministic per build/CPU; the
 *          mix remains integer bit-exact once gains are fixed. Non-spatial
 *          centre mono golden stays bit-exact (061 path).
 *
 * @note    Abyssal Engine
 */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "audio/audio_mixer.h"
#include "audio/audio_spatial.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

#define GAINS(left, right) ((uint64_t)(left) | ((uint64_t)(right) << 32))
#define STEP_ONE ((uint64_t)1 << 32)
#define TEST_SLOTS 2u
#define TEST_BLOCK 4096u

typedef struct test_mixer
{
	_Alignas(64) unsigned char block[TEST_BLOCK];
	abyssal_engine_audio_stream* stream;
} test_mixer;

static void mixer_open(test_mixer* m, int* failures)
{
	CHECK(audio_mixer_size(TEST_SLOTS) <= TEST_BLOCK, "stream fits the test block");
	m->stream = audio_mixer_init(m->block, 48000u, TEST_SLOTS);
}

static float approx(float a, float b, float eps)
{
	return fabsf(a - b) <= eps;
}

static void test_pose_validation(int* failures)
{
	abyssal_engine_audio_pose pose;
	printf("pose validation\n");
	audio_spatial_pose_init(&pose);
	CHECK(audio_spatial_pose_valid(&pose), "default pose valid");
	pose.forward[0] = 2.0f;
	CHECK(!audio_spatial_pose_valid(&pose), "non-unit forward refused");
	audio_spatial_pose_init(&pose);
	pose.up[2] = 0.5f;
	CHECK(!audio_spatial_pose_valid(&pose), "non-orthogonal up refused");
	audio_spatial_pose_init(&pose);
	pose.position[1] = (float)NAN;
	CHECK(!audio_spatial_pose_valid(&pose), "NaN position refused");
	CHECK(!audio_spatial_pose_valid(NULL), "NULL pose refused");
}

static void test_attenuation(int* failures)
{
	printf("distance attenuation\n");
	CHECK(approx(audio_spatial_distance_atten(0.0f, 1.0f, 50.0f), 1.0f, 1e-6f), "d=0 full");
	CHECK(approx(audio_spatial_distance_atten(1.0f, 1.0f, 50.0f), 1.0f, 1e-6f), "d=min full");
	CHECK(approx(audio_spatial_distance_atten(50.0f, 1.0f, 50.0f), 0.0f, 1e-6f), "d=max silent");
	CHECK(approx(audio_spatial_distance_atten(100.0f, 1.0f, 50.0f), 0.0f, 1e-6f), "beyond max silent");
	CHECK(audio_spatial_distance_atten(10.0f, 1.0f, 50.0f) > 0.0f
	      && audio_spatial_distance_atten(10.0f, 1.0f, 50.0f) < 1.0f, "mid distance partial");
	CHECK(audio_spatial_distance_atten(5.0f, 1.0f, 50.0f)
	      > audio_spatial_distance_atten(20.0f, 1.0f, 50.0f), "farther is quieter");
	CHECK(approx(audio_spatial_distance_atten(-1.0f, 1.0f, 50.0f), 0.0f, 1e-6f), "negative distance 0");
}

static void test_pan(int* failures)
{
	abyssal_engine_audio_pose listener;
	abyssal_engine_audio_pose emitter;
	printf("azimuth pan\n");
	audio_spatial_pose_init(&listener);
	audio_spatial_pose_init(&emitter);
	emitter.position[0] = 10.0f; /* right of default listener */
	CHECK(approx(audio_spatial_pan(&listener, &emitter), 1.0f, 1e-5f), "pure right pan +1");
	emitter.position[0] = -10.0f;
	CHECK(approx(audio_spatial_pan(&listener, &emitter), -1.0f, 1e-5f), "pure left pan -1");
	emitter.position[0] = 0.0f;
	emitter.position[2] = -5.0f; /* dead ahead (-Z) */
	CHECK(approx(audio_spatial_pan(&listener, &emitter), 0.0f, 1e-5f), "ahead pan 0");
	emitter.position[2] = 0.0f;
	emitter.position[1] = 8.0f; /* above only */
	CHECK(approx(audio_spatial_pan(&listener, &emitter), 0.0f, 1e-5f), "vertical-only pan 0");
}

static void test_gains_and_mix(int* failures)
{
	test_mixer m;
	abyssal_engine_audio_pose listener;
	abyssal_engine_audio_pose near_right;
	abyssal_engine_audio_pose far_left;
	int16_t mono[4] = {10000, 10000, 10000, 10000};
	int16_t out[8];
	uint64_t near_g = 0;
	uint64_t far_g = 0;
	uint32_t near_l = 0, near_r = 0, far_l = 0, far_r = 0;
	printf("spatial gains into integer mixer\n");
	audio_spatial_pose_init(&listener);
	audio_spatial_pose_init(&near_right);
	audio_spatial_pose_init(&far_left);
	near_right.position[0] = 2.0f;
	far_left.position[0] = -30.0f;
	near_g = audio_spatial_gains(1u, 1.0f, &listener, &near_right, 1.0f, 50.0f);
	far_g = audio_spatial_gains(1u, 1.0f, &listener, &far_left, 1.0f, 50.0f);
	near_l = (uint32_t)(near_g & 0xffffffffu);
	near_r = (uint32_t)(near_g >> 32);
	far_l = (uint32_t)(far_g & 0xffffffffu);
	far_r = (uint32_t)(far_g >> 32);
	CHECK(near_r > near_l, "near-right: right gain > left");
	CHECK(far_l > far_r, "far-left: left gain > right");
	CHECK((uint64_t)near_l + (uint64_t)near_r > (uint64_t)far_l + (uint64_t)far_r, "near louder than far");

	mixer_open(&m, failures);
	audio_mixer_publish_play(m.stream, 0u, 1u, mono, 4u, 1u, 0u, near_g, STEP_ONE, 0u);
	CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(m.stream, out, 4u), "render near-right");
	CHECK(out[1] > 0, "near-right right channel audible");
	CHECK(out[0] < out[1], "first frame right channel louder");

	/* Non-spatial centre mono stays bit-exact (061 path). */
	{
		const uint64_t centre = audio_mixer_gains(1u, 1.0f, 0.0f);
		const int32_t expected = (int32_t)(((int64_t)10000 * (int64_t)(uint32_t)(centre & 0xffffffffu)) >> 16);
		mixer_open(&m, failures);
		audio_mixer_publish_play(m.stream, 0u, 1u, mono, 1u, 1u, 0u, centre, STEP_ONE, 0u);
		CHECK(RETURN_SUCCESS == abyssal_engine_audio_render(m.stream, out, 1u), "render centre");
		CHECK(out[0] == (int16_t)expected && out[1] == (int16_t)expected, "non-spatial centre bit-exact");
	}
}

int main(void)
{
	int failures = 0;
	printf("068 audio spatial LOW (pure)\n");
	test_pose_validation(&failures);
	test_attenuation(&failures);
	test_pan(&failures);
	test_gains_and_mix(&failures);
	printf("%s (%d failure%s)\n", failures ? "FAILED" : "All 068 spatial tests passed", failures,
	       failures == 1 ? "" : "s");
	return failures ? 1 : 0;
}