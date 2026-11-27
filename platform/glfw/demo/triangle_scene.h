/**
 * @file    triangle_scene.h
 * @brief   The rotating-triangle scene of the application, run by the engine
 *          through its callbacks (engine API v10, engine-driven mode).
 *
 * @details Since engine API v10 the engine has no simulation and draws
 *          nothing by itself: this scene is the application's code.
 *          - init: reads its two SPIR-V files (paths relative to the current
 *            directory) and creates its graphics pipeline (one VERTEX push
 *            constant range {float angle; float aspect;}, defaults for the
 *            rest), then frees the files (the engine copied them);
 *          - update: one call per fixed step of the engine scheduler, with the
 *            inputs of that step: Right / Left (pad D-pad) change the rotation
 *            speed, Space (pad Start) pauses, Enter (pad A) cycles the clear
 *            colour, Escape (pad Back) asks the engine to quit. The state is
 *            fixed point (no float accumulation): the same inputs give the
 *            same state, hashed by triangle_scene_hash;
 *          - render: one pass cleared with the scene colour, bind the
 *            pipeline, push {angle interpolated with alpha, aspect of the
 *            image}, draw 3 vertices (no vertex buffer: gl_VertexIndex);
 *          - shutdown: destroys the pipeline and prints the step count and
 *            the state hash.
 *
 * @par Français
 *          La scène du triangle tournant de l'application, exécutée par
 *          l'engine via ses callbacks (API v10, mode piloté par l'engine) :
 *          init crée le pipeline, update avance d'un pas fixe avec les
 *          entrées du pas, render enregistre une passe (bind, push, draw),
 *          shutdown détruit le pipeline et affiche le hash d'état.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_TRIANGLE_SCENE_H_
#define _INC_TRIANGLE_SCENE_H_

#include <stdint.h>

#include "engine.h"

/** Number of clear colours cycled by Enter / pad A. */
#define TRIANGLE_SCENE_COLOR_COUNT 4u

/** Scene state: the simulation (hashed) then what render needs. */
typedef struct triangle_scene
{
	/* Simulation (deterministic, updated only by the update callback) */
	uint64_t tick;                 /**< Steps simulated. */
	uint64_t step_ns;              /**< Engine fixed step, to scale the speed. */
	uint32_t angle_q32;            /**< Rotation, fraction of a turn (wraps). */
	uint32_t previous_angle_q32;   /**< Rotation before the last step (interpolation). */
	int32_t speed_q32_per_step;    /**< Signed rotation per step. */
	uint32_t color_index;          /**< Clear colour index. */
	uint32_t paused;               /**< Space / pad Start toggles. */

	/* Rendering (not part of the hashed state) */
	const char* vertex_path;       /**< SPIR-V file of the vertex shader. */
	const char* fragment_path;     /**< SPIR-V file of the fragment shader. */
	abyssal_engine_graphics_pipeline pipeline;
	uint64_t render_errors;        /**< Passes that returned an error (printed at shutdown). */
} triangle_scene;

/**
 * @brief   Zero the scene, keep the shader paths and fill app with its callbacks.
 *
 * @param[out] scene          Scene (must outlive the engine).
 * @param[in]  vertex_path    Vertex shader SPIR-V file (kept, not copied).
 * @param[in]  fragment_path  Fragment shader SPIR-V file (kept, not copied).
 * @param[in]  step_ns        Engine fixed step (abyssal_engine_config.sim_step_ns, 0 = engine default 60 Hz).
 * @param[out] app            Callbacks for abyssal_engine_config.app (user = scene).
 *
 * @par Français
 *          Met la scène à zéro et remplit app avec ses callbacks.
 */
void triangle_scene_app(triangle_scene* scene, const char* vertex_path, const char* fragment_path, uint64_t step_ns,
                        abyssal_engine_app* app);

/** 64-bit FNV-1a of the simulation fields (tick .. paused). */
uint64_t triangle_scene_hash(const triangle_scene* scene);

#endif /* _INC_TRIANGLE_SCENE_H_ */
