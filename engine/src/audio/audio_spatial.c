/**
 * @file    audio_spatial.c
 * @brief   Owner-thread LOW spatial math (see audio_spatial.h).
 *
 * @details Not on the render path: may use float. No allocation, no lock.
 *
 * @note    Abyssal Engine
 */

#include <math.h>
#include <stdint.h>
#include <string.h>

#include "audio/audio_mixer.h"
#include "audio/audio_spatial.h"

void audio_spatial_pose_init(abyssal_engine_audio_pose* pose)
{
	if(NULL == pose)
		return;
	memset(pose, 0, sizeof(*pose));
	pose->forward[2] = -1.0f;
	pose->up[1] = 1.0f;
}

static int finite3(const float v[3])
{
	return isfinite(v[0]) && isfinite(v[1]) && isfinite(v[2]);
}

static float dot3(const float a[3], const float b[3])
{
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static float length3(const float v[3])
{
	return sqrtf(dot3(v, v));
}

static void cross3(const float a[3], const float b[3], float out[3])
{
	out[0] = a[1] * b[2] - a[2] * b[1];
	out[1] = a[2] * b[0] - a[0] * b[2];
	out[2] = a[0] * b[1] - a[1] * b[0];
}

int audio_spatial_pose_valid(const abyssal_engine_audio_pose* pose)
{
	float flen = 0.0f;
	float ulen = 0.0f;
	float du = 0.0f;
	if(NULL == pose)
		return 0;
	if(!finite3(pose->position) || !finite3(pose->forward) || !finite3(pose->up))
		return 0;
	flen = length3(pose->forward);
	ulen = length3(pose->up);
	if(!(flen > 0.0f) || !(ulen > 0.0f))
		return 0;
	if(fabsf(flen - 1.0f) > AUDIO_SPATIAL_ORTHONORMAL_EPS || fabsf(ulen - 1.0f) > AUDIO_SPATIAL_ORTHONORMAL_EPS)
		return 0;
	du = dot3(pose->forward, pose->up);
	if(fabsf(du) > AUDIO_SPATIAL_ORTHONORMAL_EPS)
		return 0;
	return 1;
}

float audio_spatial_distance_atten(float distance, float min_distance, float max_distance)
{
	float inv = 0.0f;
	float t = 0.0f;
	if(!(min_distance > 0.0f) || !(max_distance > min_distance) || !isfinite(distance) || distance < 0.0f)
		return 0.0f;
	if(distance <= min_distance)
		return 1.0f;
	if(distance >= max_distance)
		return 0.0f;
	/* Inverse at d, faded linearly to 0 at max so the curve is continuous at min (1) and max (0). */
	inv = min_distance / distance;
	t = (max_distance - distance) / (max_distance - min_distance);
	return inv * t;
}

float audio_spatial_pan(const abyssal_engine_audio_pose* listener, const abyssal_engine_audio_pose* emitter)
{
	float right[3];
	float to[3];
	float x = 0.0f;
	float z = 0.0f;
	float horiz = 0.0f;
	if(NULL == listener || NULL == emitter)
		return 0.0f;
	/* Listener right = cross(forward, up); F=(0,0,-1), U=(0,1,0) => R=(1,0,0). */
	cross3(listener->forward, listener->up, right);
	to[0] = emitter->position[0] - listener->position[0];
	to[1] = emitter->position[1] - listener->position[1];
	to[2] = emitter->position[2] - listener->position[2];
	x = dot3(to, right);
	z = dot3(to, listener->forward);
	horiz = sqrtf(x * x + z * z);
	if(!(horiz > 1.0e-6f))
		return 0.0f;
	x = x / horiz;
	if(x > 1.0f)
		x = 1.0f;
	else if(x < -1.0f)
		x = -1.0f;
	return x;
}

uint64_t audio_spatial_gains(uint32_t channels, float volume, const abyssal_engine_audio_pose* listener,
                             const abyssal_engine_audio_pose* emitter, float min_distance, float max_distance)
{
	float to[3];
	float distance = 0.0f;
	float atten = 0.0f;
	float pan = 0.0f;
	float effective = 0.0f;
	if(NULL == listener || NULL == emitter)
		return 0u;
	to[0] = emitter->position[0] - listener->position[0];
	to[1] = emitter->position[1] - listener->position[1];
	to[2] = emitter->position[2] - listener->position[2];
	distance = length3(to);
	atten = audio_spatial_distance_atten(distance, min_distance, max_distance);
	pan = audio_spatial_pan(listener, emitter);
	effective = volume * atten;
	if(effective < 0.0f)
		effective = 0.0f;
	if(effective > ABYSSAL_AUDIO_MAX_VOLUME)
		effective = ABYSSAL_AUDIO_MAX_VOLUME;
	return audio_mixer_gains(channels, effective, pan);
}