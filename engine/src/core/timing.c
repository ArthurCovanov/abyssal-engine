/**
 * @file    timing.c
 * @brief   Fixed-timestep accumulator (see timing.h).
 *
 * @par Français
 *          Accumulateur à pas fixe (voir timing.h).
 *
 * @note    Abyssal Engine
 */

#include <string.h>

#include "core/timing.h"

void engine_timing_init(engine_timing* timing, uint64_t step_ns, uint32_t max_steps)
{
	memset(timing, 0, sizeof(*timing));
	timing->step_ns = (0 != step_ns) ? step_ns : 1;
	timing->max_steps = (0 != max_steps) ? max_steps : 1;
}

void engine_update_timing(engine_timing* timing, uint64_t now_ns, engine_timing_result* result)
{
	uint64_t steps = 0;
	memset(result, 0, sizeof(*result));

	if(!timing->started || now_ns < timing->last_now_ns)
	{
		// First frame or clock went back: re-base, simulate nothing
		// Première frame ou horloge en arrière : on rebase, aucun pas
		timing->started = 1;
		timing->last_now_ns = now_ns;
	}
	else
	{
		result->frame_dt_ns = now_ns - timing->last_now_ns;
		timing->last_now_ns = now_ns;
		timing->accumulator_ns += result->frame_dt_ns;
	}

	steps = timing->accumulator_ns / timing->step_ns;
	timing->accumulator_ns -= steps * timing->step_ns;
	if(steps > timing->max_steps)
	{
		// Catch-up clamp: the excess simulated time is dropped
		// Bornage du rattrapage : le temps en excès est abandonné
		uint64_t dropped = steps - timing->max_steps;
		result->steps_dropped = (dropped > UINT32_MAX) ? UINT32_MAX : (uint32_t)dropped;
		steps = timing->max_steps;
	}
	result->steps = (uint32_t)steps;
	result->alpha = (float)((double)timing->accumulator_ns / (double)timing->step_ns);
	if(result->alpha >= 1.0f) // float rounding of a value just below 1
		result->alpha = 0.99999994f;
}
