/**
 * @file    audio_spatial.h
 * @brief   INTERNAL: owner-thread LOW spatial math (Mission 0011 stage 1).
 *
 * @details Pose validation, inverse-clamped distance attenuation and azimuth
 *          to pan. All floats live on the owner thread only; the render path
 *          still receives Q16 gains via audio_mixer_gains (bit-exact mix).
 *          Determinism: float on the owner is deterministic per build/CPU
 *          (IEEE); spatial voices are not bit-exact across SIMD/CPU variants.
 *          Non-spatial voices keep the integer pan path (061/062 goldens).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_AUDIO_SPATIAL_H_
#define _INC_AUDIO_SPATIAL_H_

#include <stdint.h>

#include "api/engine/audio.h"

/** Absolute unit-length / orthogonality tolerance for pose axes. */
#define AUDIO_SPATIAL_ORTHONORMAL_EPS 1.0e-3f

/**
 * @brief Fill pose with the default listener: origin, forward -Z, up +Y
 *        (right-handed, metres). NULL = no-op.
 */
void audio_spatial_pose_init(abyssal_engine_audio_pose* pose);

/**
 * @brief 1 when every component is finite and (forward, up) are unit and
 *        nearly orthonormal within AUDIO_SPATIAL_ORTHONORMAL_EPS.
 */
int audio_spatial_pose_valid(const abyssal_engine_audio_pose* pose);

/**
 * @brief Distance attenuation in [0, 1]: 1 at d <= min_d, 0 at d >= max_d,
 *        inverse * linear fade between. min_d must be > 0 and max_d > min_d.
 */
float audio_spatial_distance_atten(float distance, float min_distance, float max_distance);

/**
 * @brief Constant-power pan in [-1, 1] from listener and emitter positions
 *        (sin of horizontal azimuth in the listener frame). 0 when coincident
 *        or vertical-only offset.
 */
float audio_spatial_pan(const abyssal_engine_audio_pose* listener, const abyssal_engine_audio_pose* emitter);

/**
 * @brief Q16 stereo gains for a spatial voice: distance atten * volume, then
 *        audio_mixer_gains(channels, effective_volume, pan). Pure owner helper.
 * @param channels  Output channel count.
 * @param volume    Voice volume in [0, 1].
 * @param listener  Listener pose (NULL = identity).
 * @param emitter   Emitter pose (NULL = identity).
 * @param min_distance  Reference distance (> 0).
 * @param max_distance  Silence beyond (> min_distance).
 */
uint64_t audio_spatial_gains(uint32_t channels, float volume, const abyssal_engine_audio_pose* listener,
                             const abyssal_engine_audio_pose* emitter, float min_distance, float max_distance);

#endif /* _INC_AUDIO_SPATIAL_H_ */