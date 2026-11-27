/**
 * @file    test_simulation.c
 * @brief   TEST FIXTURE: deterministic application simulation (see
 *          test_simulation.h).
 *
 * @par Français
 *          Fixture de test : simulation déterministe côté application.
 *
 * @note    Abyssal Engine
 */

#include <string.h>

#include "fixture/test_simulation.h"

/** Palette size of the demo clear colour . */
#define FIXTURE_SIM_COLOR_COUNT 4u

static int32_t default_speed(uint64_t step_ns)
{
	// quarter turn per second scaled to one step, integer only
	// quart de tour par seconde ramené à un pas, entiers uniquement
	uint64_t q = ((uint64_t)FIXTURE_SIM_TURN_Q32_PER_SECOND * step_ns) / 1000000000ull;
	if(0 == q)
		q = 1;
	if(q > (uint64_t)INT32_MAX / 4u)
		q = (uint64_t)INT32_MAX / 4u;
	return (int32_t)q;
}

void fixture_sim_init(fixture_sim* sim, uint64_t step_ns)
{
	memset(sim, 0, sizeof(*sim));
	sim->step_ns = step_ns;
	sim->speed_q32_per_step = default_speed(step_ns);
}

static void set_bit8(uint8_t* bits, uint32_t index, int value)
{
	if(value)
		bits[index >> 3] = (uint8_t)(bits[index >> 3] | (1u << (index & 7u)));
	else
		bits[index >> 3] = (uint8_t)(bits[index >> 3] & ~(1u << (index & 7u)));
}

static uint32_t set_bit32(uint32_t bits, uint32_t index, int value)
{
	if(index >= 32u)
		return bits;
	return value ? (bits | (1u << index)) : (bits & ~(1u << index));
}

/** Demo reactions to a "press" (key down or pad button down). */
static void on_press(fixture_sim* sim, int faster, int slower, int toggle_pause, int next_color, int exit)
{
	const int32_t base = default_speed(sim->step_ns);
	const int32_t delta = (base / 4 > 0) ? base / 4 : 1;
	const int32_t limit = base * 4;
	if(faster && sim->speed_q32_per_step <= limit - delta)
		sim->speed_q32_per_step += delta;
	if(slower && sim->speed_q32_per_step >= -limit + delta)
		sim->speed_q32_per_step -= delta;
	if(toggle_pause)
		sim->paused = (uint8_t)!sim->paused;
	if(next_color)
		sim->color_index = (sim->color_index + 1u) % FIXTURE_SIM_COLOR_COUNT;
	if(exit)
		sim->exit_requested = 1;
}

static void apply_event(fixture_sim* sim, const abyssal_engine_event* ev)
{
	fixture_input_state* in = &(sim->input);
	const uint32_t slot = ev->device;
	switch(ev->type)
	{
	case ABYSSAL_EV_KEY_DOWN:
	case ABYSSAL_EV_KEY_UP:
	{
		const int down = (ABYSSAL_EV_KEY_DOWN == ev->type);
		const uint32_t key = ev->data.key.key;
		if(key >= ABYSSAL_KEY_COUNT)
			break;
		set_bit8(in->keys, key, down);
		in->mods = ev->data.key.mods;
		if(down && !ev->data.key.repeat)
			on_press(sim, ABYSSAL_KEY_RIGHT == key, ABYSSAL_KEY_LEFT == key, ABYSSAL_KEY_SPACE == key,
			         ABYSSAL_KEY_ENTER == key, ABYSSAL_KEY_ESCAPE == key);
		break;
	}
	case ABYSSAL_EV_MOUSE_MOVE:
		in->mouse_x = ev->data.mouse_move.x;
		in->mouse_y = ev->data.mouse_move.y;
		break;
	case ABYSSAL_EV_MOUSE_BUTTON_DOWN:
	case ABYSSAL_EV_MOUSE_BUTTON_UP:
		in->mouse_buttons = set_bit32(in->mouse_buttons, ev->data.mouse_button.button, ABYSSAL_EV_MOUSE_BUTTON_DOWN == ev->type);
		in->mouse_x = ev->data.mouse_button.x;
		in->mouse_y = ev->data.mouse_button.y;
		break;
	case ABYSSAL_EV_MOUSE_WHEEL:
		in->wheel_x_q16 += (int32_t)(ev->data.wheel.dx * 65536.0f);
		in->wheel_y_q16 += (int32_t)(ev->data.wheel.dy * 65536.0f);
		break;
	case ABYSSAL_EV_GAMEPAD_CONNECTED:
	case ABYSSAL_EV_GAMEPAD_DISCONNECTED:
		if(slot >= ABYSSAL_PAD_SLOTS)
			break;
		in->pads_connected = set_bit32(in->pads_connected, slot, ABYSSAL_EV_GAMEPAD_CONNECTED == ev->type);
		if(ABYSSAL_EV_GAMEPAD_DISCONNECTED == ev->type)
		{
			in->pad_buttons[slot] = 0;
			memset(in->pad_axes[slot], 0, sizeof(in->pad_axes[slot]));
		}
		break;
	case ABYSSAL_EV_GAMEPAD_BUTTON_DOWN:
	case ABYSSAL_EV_GAMEPAD_BUTTON_UP:
	{
		const uint32_t button = ev->data.gamepad_button.button;
		const int down = (ABYSSAL_EV_GAMEPAD_BUTTON_DOWN == ev->type);
		if(slot >= ABYSSAL_PAD_SLOTS || button >= ABYSSAL_PAD_BUTTON_COUNT)
			break;
		in->pad_buttons[slot] = set_bit32(in->pad_buttons[slot], button, down);
		if(down)
			on_press(sim, ABYSSAL_PAD_DPAD_RIGHT == button, ABYSSAL_PAD_DPAD_LEFT == button, ABYSSAL_PAD_START == button,
			         ABYSSAL_PAD_A == button, ABYSSAL_PAD_BACK == button);
		break;
	}
	case ABYSSAL_EV_GAMEPAD_AXIS:
		if(slot >= ABYSSAL_PAD_SLOTS || ev->data.gamepad_axis.axis >= ABYSSAL_PAD_AXIS_COUNT)
			break;
		in->pad_axes[slot][ev->data.gamepad_axis.axis] = ev->data.gamepad_axis.value;
		break;
	default:
		// Frame-level events never reach the simulation / jamais transmis à la simulation
		break;
	}
}

void fixture_sim_step(fixture_sim* sim, const abyssal_engine_event* events, uint32_t event_count)
{
	uint32_t i = 0;
	for(i = 0; i < event_count; i++)
		apply_event(sim, &(events[i]));
	if(!sim->paused)
		sim->angle_q32 += (uint32_t)sim->speed_q32_per_step; // unsigned wrap = modulo one turn
	sim->tick++;
}

uint64_t fixture_sim_hash(const fixture_sim* sim)
{
	const unsigned char* bytes = (const unsigned char*)sim;
	uint64_t hash = 14695981039346656037ull;
	size_t i = 0;
	for(i = 0; i < sizeof(*sim); i++)
	{
		hash ^= bytes[i];
		hash *= 1099511628211ull;
	}
	return hash;
}

static const float k_palette[FIXTURE_SIM_COLOR_COUNT][4] = {
	{ 0.00f, 0.00f, 0.00f, 1.0f },  /* black */
	{ 0.05f, 0.05f, 0.20f, 1.0f },  /* abyssal blue */
	{ 0.15f, 0.02f, 0.02f, 1.0f },  /* dark red */
	{ 0.02f, 0.12f, 0.05f, 1.0f },  /* dark green */
};

void fixture_sim_clear_color(const fixture_sim* sim, float out[4])
{
	memcpy(out, k_palette[sim->color_index % FIXTURE_SIM_COLOR_COUNT], 4u * sizeof(float));
}

float fixture_sim_angle_radians(uint32_t previous_q32, uint32_t current_q32, float alpha)
{
	const double turn_to_rad = 6.283185307179586 / 4294967296.0;
	// signed shortest delta across the wrap / delta signé le plus court
	int32_t delta = (int32_t)(current_q32 - previous_q32);
	double angle = (double)previous_q32 + (double)alpha * (double)delta;
	return (float)(angle * turn_to_rad);
}
