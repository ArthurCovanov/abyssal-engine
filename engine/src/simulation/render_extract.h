/**
 * @file    render_extract.h
 * @brief   INTERNAL: RenderExtract, the renderer's only input.
 *
 * @details Built from the SimState after each simulation step
 *          (engine_build_render_extract). POD, fixed size, no pointer: two
 *          instances live in the engine block and `previous`/`current`
 *          pointers are swapped at each step (no copy). The renderer
 *          includes this header, never sim_state.h.
 *
 * @par Français
 *          RenderExtract : seule entrée du renderer, construite depuis le
 *          SimState après chaque pas. Deux instances dans le bloc, pointeurs
 *          précédent/courant échangés à chaque pas.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ABYSSAL_ENGINE_RENDER_EXTRACT_H_
#define _INC_ABYSSAL_ENGINE_RENDER_EXTRACT_H_

#include <stdint.h>

#include "api/engine.h"

struct abyssal_engine_render_extract
{
	uint64_t tick;            /**< Simulation tick that produced it. */
	uint32_t angle_q32;       /**< Triangle rotation, fraction of a turn (wraps). */
	uint32_t reserved;        /**< Keeps the layout explicit (always 0). */
	float clear_color[4];     /**< RGBA clear colour. */
};

struct engine_sim_state;

/** SimState -> RenderExtract (pure, no allocation). */
void engine_build_render_extract(const struct engine_sim_state* sim, abyssal_engine_render_extract* out);

/**
 * Interpolated rotation in radians between previous and current
 * (shortest way across the wrap), alpha in [0, 1]. previous NULL = current.
 */
float render_extract_angle_radians(const abyssal_engine_render_extract* previous,
                                   const abyssal_engine_render_extract* current,
                                   float alpha);

#endif /* _INC_ABYSSAL_ENGINE_RENDER_EXTRACT_H_ */
