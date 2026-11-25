/**
 * @file    sim_state.h
 * @brief   INTERNAL: SimState (simulation state) and the deterministic step.
 *
 * @details Read and written only by simulation/. The renderer never sees it:
 *          it gets RenderExtracts built from it (render_extract.h).
 *          The state is POD, zeroed once (memset) at create, and updated only
 *          by sim_step from (state, input events of the step). No clock, no
 *          host call, no allocation, no floating-point accumulation in the
 *          evolving state (angle and speed are fixed point): the same event
 *          log gives a bit-identical state (abyssal_engine_state_hash).
 *
 *          v0 content (design D9): input state + the demo scene (a rotating
 *          triangle driven by input). How a game plugs its own simulation is
 *          a later design.
 *
 * @par Français
 *          SimState et pas de simulation déterministe ; jamais vu par le
 *          renderer. POD, mis à zéro une fois, mis à jour uniquement par
 *          sim_step. v0 : état des entrées + scène de démo.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ABYSSAL_ENGINE_SIM_STATE_H_
#define _INC_ABYSSAL_ENGINE_SIM_STATE_H_

#include <stdint.h>

#include "api/engine.h"

/** Angles are unsigned 32-bit fractions of a turn (2^32 = 360 degrees, wraps). */
#define SIM_TURN_Q32_PER_SECOND_DEFAULT 1073741824u /**< A quarter turn per second. */

/** Current state of every input device, updated from input events. */
typedef struct engine_input_state
{
	uint8_t keys[ABYSSAL_KEY_COUNT / 8u];                         /**< Bit set of pressed HID keys. */
	uint32_t mods;                                                 /**< ABYSSAL_MOD_* of the last key event. */
	float mouse_x, mouse_y;                                        /**< Drawable pixels (copied, never accumulated). */
	uint32_t mouse_buttons;                                        /**< Bit n = ABYSSAL_MOUSE_* n pressed. */
	int32_t wheel_x_q16, wheel_y_q16;                              /**< Wheel accumulated in 16.16 fixed point. */
	uint32_t pads_connected;                                       /**< Bit n = slot n connected. */
	uint32_t pad_buttons[ABYSSAL_PAD_SLOTS];                       /**< Bit b = abyssal_engine_pad_button b pressed. */
	float pad_axes[ABYSSAL_PAD_SLOTS][ABYSSAL_PAD_AXIS_COUNT];     /**< Last value (copied, never accumulated). */
} engine_input_state;

typedef struct engine_sim_state
{
	uint64_t tick;                 /**< Steps simulated since create. */
	uint64_t step_ns;              /**< Fixed step (config), used to scale speeds. */
	engine_input_state input;

	/* Demo scene */
	uint32_t angle_q32;            /**< Triangle rotation, fraction of a turn. */
	int32_t speed_q32_per_step;    /**< Signed rotation per step. */
	uint32_t color_index;          /**< Clear colour palette index (Enter / pad A). */
	uint8_t paused;                /**< Space / pad START toggles. */
	uint8_t exit_requested;        /**< Escape / pad BACK: the frame reports quit_requested. */
} engine_sim_state;

/** Zero the state (memset: padding included, so the state can be hashed) and set the demo defaults. */
void sim_state_init(engine_sim_state* sim, uint64_t step_ns);

/** Apply the input events of this step in order, then advance the scene by one fixed step. */
void sim_step(engine_sim_state* sim, const abyssal_engine_event* events, uint32_t event_count);

/** 64-bit FNV-1a of the whole state bytes. */
uint64_t sim_state_hash(const engine_sim_state* sim);

#endif /* _INC_ABYSSAL_ENGINE_SIM_STATE_H_ */
