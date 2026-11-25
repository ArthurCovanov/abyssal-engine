/**
 * @file    glfw_input.h
 * @brief   PRIVATE (platform/glfw): GLFW callbacks -> abyssal_engine_event ring.
 *
 * @details Fixed-capacity event ring (storage allocated once by the
 *          platform), GLFW key -> USB HID usage table, modifier mapping,
 *          window callbacks (key, char-less, mouse button/move, scroll,
 *          framebuffer size, iconify, close) and gamepad polling by diffing
 *          glfwGetGamepadState. No allocation after init, no mutex (GLFW
 *          callbacks run on the polling thread inside glfwPollEvents).
 *
 * @par Français
 *          Privé : callbacks GLFW -> anneau d'événements moteur, table
 *          touche GLFW -> usage HID, manettes par différence d'état.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_GLFW_INPUT_H_
#define _INC_GLFW_INPUT_H_

#include <stdint.h>

#include <GLFW/glfw3.h>

#include "engine.h"

/** Fixed-capacity FIFO of normalized events. / FIFO de capacité fixe. */
typedef struct glfw_event_ring
{
	abyssal_engine_event* items;  /**< capacity entries, owned by the caller. */
	uint32_t capacity;
	uint32_t head;                /**< Index of the oldest event. */
	uint32_t count;
	uint32_t dropped;             /**< Total events refused because the ring was full. */
} glfw_event_ring;

void glfw_event_ring_init(glfw_event_ring* ring, abyssal_engine_event* storage, uint32_t capacity);

/** 0 = queued, -1 = full (newest dropped, ring->dropped incremented). */
int glfw_event_ring_push(glfw_event_ring* ring, const abyssal_engine_event* event);

/** Move up to capacity oldest events into out; returns the number moved. */
uint32_t glfw_event_ring_drain(glfw_event_ring* ring, abyssal_engine_event* out, uint32_t capacity);

/** GLFW_KEY_* -> USB HID usage (page 0x07); 0 = unmapped (event not sent). */
uint32_t glfw_input_key_to_hid(int glfw_key);

/** GLFW_MOD_* bits -> ABYSSAL_MOD_* bits. */
uint32_t glfw_input_mods(int glfw_mods);

/** Per-window input state; glfwSetWindowUserPointer(window) points to it. */
typedef struct glfw_input_state
{
	glfw_event_ring* ring;        /**< Destination of every event. */
	uint32_t width_px, height_px; /**< Last framebuffer size sent. */
	int iconified;
	int quit_pending;             /**< Sticky: set by a window close, cleared once QUIT is drained. */
	struct
	{
		int connected;
		uint16_t buttons;                          /**< Bit per abyssal_engine_pad_button. */
		float axes[ABYSSAL_PAD_AXIS_COUNT];
	} pads[ABYSSAL_PAD_SLOTS];
} glfw_input_state;

/** Zero state, set ring, install every callback on window (user pointer = state). */
void glfw_input_attach(glfw_input_state* state, GLFWwindow* window, glfw_event_ring* ring);

/** Mark a quit as pending (window close). Never depends on ring space. */
void glfw_input_request_quit(glfw_input_state* state);

/** Drain up to capacity events into out, oldest first. While a quit is pending,
 *  one ABYSSAL_EV_QUIT is always delivered: it reserves the last output slot, so
 *  a full ring or a full batch cannot cut it off. It is delivered once, then the
 *  flag is cleared. Returns the number of events written. */
uint32_t glfw_input_drain(glfw_input_state* state, abyssal_engine_event* out, uint32_t capacity);

/** Diff the gamepads (GLFW_JOYSTICK_1..ABYSSAL_PAD_SLOTS) against the last
 *  state and push CONNECTED, DISCONNECTED, BUTTON_DOWN/UP and AXIS events (axis change
 *  threshold 1/256). Call once per poll. */
void glfw_input_poll_gamepads(glfw_input_state* state);

#endif /* _INC_GLFW_INPUT_H_ */
