/**
 * @file    test_simulation.h
 * @brief   TEST FIXTURE: the former demo simulation of the engine (rotating
 *          triangle driven by input), now an application-side simulation
 *          used by the scheduler / determinism / mode-equivalence tests.
 *
 * @details Since engine API v10 the engine has no simulation (DESIGN-0003
 *          Q3): it keeps the fixed-timestep scheduler and calls the
 *          application once per step. This fixture is such an application:
 *          POD state, zeroed once (memset), updated only by fixture_sim_step
 *          from (state, input events of the step). No clock, no allocation, no
 *          floating-point accumulation in the evolving state (angle and speed
 *          are fixed point): the same event log gives a bit-identical state
 *          (fixture_sim_hash). The apps carry their own copy of the scene.
 *
 * @par Français
 *          Fixture de test : l'ancienne simulation de démo de l'engine,
 *          désormais côté application (l'engine garde l'ordonnanceur à pas
 *          fixe). État POD, déterministe, haché par fixture_sim_hash.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_TEST_SIMULATION_H_
#define _INC_TEST_SIMULATION_H_

#include <stdint.h>

#include "api/engine.h"

/** Angles are unsigned 32-bit fractions of a turn (2^32 = 360 degrees, wraps). */
#define FIXTURE_SIM_TURN_Q32_PER_SECOND 1073741824u /**< A quarter turn per second. */

/** Current state of every input device, updated from input events. */
typedef struct fixture_input_state
{
	uint8_t keys[ABYSSAL_KEY_COUNT / 8u];                         /**< Bit set of pressed HID keys. */
	uint32_t mods;                                                 /**< ABYSSAL_MOD_* of the last key event. */
	float mouse_x, mouse_y;                                        /**< Drawable pixels (copied, never accumulated). */
	uint32_t mouse_buttons;                                        /**< Bit n = ABYSSAL_MOUSE_* n pressed. */
	int32_t wheel_x_q16, wheel_y_q16;                              /**< Wheel accumulated in 16.16 fixed point. */
	uint32_t pads_connected;                                       /**< Bit n = slot n connected. */
	uint32_t pad_buttons[ABYSSAL_PAD_SLOTS];                       /**< Bit b = abyssal_engine_pad_button b pressed. */
	float pad_axes[ABYSSAL_PAD_SLOTS][ABYSSAL_PAD_AXIS_COUNT];     /**< Last value (copied, never accumulated). */
} fixture_input_state;

typedef struct fixture_sim
{
	uint64_t tick;                 /**< Steps simulated since create. */
	uint64_t step_ns;              /**< Fixed step (config), used to scale speeds. */
	fixture_input_state input;

	/* Demo scene */
	uint32_t angle_q32;            /**< Triangle rotation, fraction of a turn. */
	int32_t speed_q32_per_step;    /**< Signed rotation per step. */
	uint32_t color_index;          /**< Clear colour palette index (Enter / pad A). */
	uint8_t paused;                /**< Space / pad START toggles. */
	uint8_t exit_requested;        /**< Escape / pad BACK: the frame reports quit_requested. */
} fixture_sim;

/** Zero the state (memset: padding included, so the state can be hashed) and set the demo defaults. */
void fixture_sim_init(fixture_sim* sim, uint64_t step_ns);

/** Apply the input events of this step in order, then advance the scene by one fixed step. */
void fixture_sim_step(fixture_sim* sim, const abyssal_engine_event* events, uint32_t event_count);

/** 64-bit FNV-1a of the whole state bytes. */
uint64_t fixture_sim_hash(const fixture_sim* sim);

/** Clear colour of the current palette entry (RGBA). */
void fixture_sim_clear_color(const fixture_sim* sim, float out[4]);

/** Interpolated rotation in radians from previous_q32 to current_q32 (shortest
 *  way across the wrap), alpha in [0, 1]. */
float fixture_sim_angle_radians(uint32_t previous_q32, uint32_t current_q32, float alpha);

#endif /* _INC_TEST_SIMULATION_H_ */
