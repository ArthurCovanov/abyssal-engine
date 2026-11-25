/**
 * @file    render_extract.c
 * @brief   SimState -> RenderExtract and interpolation helpers.
 *
 * @par Français
 *          SimState -> RenderExtract et aides d'interpolation.
 *
 * @note    Abyssal Engine
 */

#include <string.h>

#include "simulation/render_extract.h"
#include "simulation/sim_state.h"

static const float k_palette[4][4] = {
	{ 0.00f, 0.00f, 0.00f, 1.0f },  /* black (pre-B3 look) */
	{ 0.05f, 0.05f, 0.20f, 1.0f },  /* abyssal blue */
	{ 0.15f, 0.02f, 0.02f, 1.0f },  /* dark red */
	{ 0.02f, 0.12f, 0.05f, 1.0f },  /* dark green */
};

void engine_build_render_extract(const struct engine_sim_state* sim, abyssal_engine_render_extract* out)
{
	memset(out, 0, sizeof(*out));
	out->tick = sim->tick;
	out->angle_q32 = sim->angle_q32;
	memcpy(out->clear_color, k_palette[sim->color_index % 4u], sizeof(out->clear_color));
}

float render_extract_angle_radians(const abyssal_engine_render_extract* previous,
                                   const abyssal_engine_render_extract* current,
                                   float alpha)
{
	const double turn_to_rad = 6.283185307179586 / 4294967296.0;
	if(NULL == current)
		return 0.0f;
	if(NULL == previous)
		previous = current;
	// signed shortest delta across the wrap / delta signé le plus court
	int32_t delta = (int32_t)(current->angle_q32 - previous->angle_q32);
	double angle = (double)previous->angle_q32 + (double)alpha * (double)delta;
	return (float)(angle * turn_to_rad);
}
