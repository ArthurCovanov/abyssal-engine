/**
 * @file    timing.h
 * @brief   INTERNAL: fixed-timestep accumulator (integer nanoseconds).
 *
 * @details The engine never reads a clock: the host passes now_ns to every
 *          frame. engine_update_timing turns the elapsed time into a number
 *          of fixed simulation steps (0..max_steps), drops the excess
 *          (catch-up clamp, no spiral of death) and gives the interpolation
 *          factor alpha = remaining / step in [0, 1).
 *
 * @par Français
 *          Accumulateur à pas fixe en nanosecondes entières. Le moteur ne lit
 *          pas d'horloge : l'hôte fournit now_ns.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ABYSSAL_ENGINE_TIMING_H_
#define _INC_ABYSSAL_ENGINE_TIMING_H_

#include <stdint.h>

typedef struct engine_timing
{
	uint64_t step_ns;         /**< Fixed simulation step (> 0). */
	uint32_t max_steps;       /**< Catch-up clamp per frame (> 0). */
	uint64_t accumulator_ns;  /**< Time not yet simulated, always < step_ns after an update. */
	uint64_t last_now_ns;     /**< now_ns of the previous frame. */
	uint8_t started;          /**< 0 until the first update (first frame runs 0 steps). */
} engine_timing;

typedef struct engine_timing_result
{
	uint64_t frame_dt_ns;     /**< now - previous now; 0 on the first frame or when time went back. */
	uint32_t steps;           /**< Steps to run now (0..max_steps). */
	uint32_t steps_dropped;   /**< Whole steps discarded by the clamp. */
	float alpha;              /**< accumulator / step after the steps, [0, 1). */
} engine_timing_result;

/** step_ns == 0 or max_steps == 0 are replaced by 1 (callers pass resolved defaults). */
void engine_timing_init(engine_timing* timing, uint64_t step_ns, uint32_t max_steps);

/**
 * Advance the accumulator to now_ns. A now_ns lower than the previous one
 * (non-monotonic host clock) counts as dt = 0 and re-bases the clock.
 */
void engine_update_timing(engine_timing* timing, uint64_t now_ns, engine_timing_result* result);

#endif /* _INC_ABYSSAL_ENGINE_TIMING_H_ */
