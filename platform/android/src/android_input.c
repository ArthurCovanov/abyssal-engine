/**
 * @file    android_input.c
 * @brief   Android key / pointer data -> abyssal_engine_event (see android_input.h).
 *
 * @details Pure functions: they read <android/input.h> constants only, so the
 *          file builds with the NDK and with the PC host compiler (unit test).
 *
 * @par Français
 *          Conversion pure des touches et pointeurs Android en événements
 *          normalisés (aucun appel NDK, testable sur PC).
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <string.h>

#include <android/input.h>
#include <android/keycodes.h>

#include "android_input.h"

void android_input_init(android_input_state* state)
{
	if(NULL == state)
		return;
	memset(state, 0, sizeof(*state));
	state->tracked_pointer_id = ANDROID_INPUT_NO_POINTER;
}

uint32_t android_input_keycode_to_hid(int32_t keycode)
{
	if(keycode >= AKEYCODE_A && keycode <= AKEYCODE_Z)
		return ABYSSAL_KEY_A + (uint32_t)(keycode - AKEYCODE_A);
	if(keycode >= AKEYCODE_1 && keycode <= AKEYCODE_9)
		return ABYSSAL_KEY_1 + (uint32_t)(keycode - AKEYCODE_1);
	if(keycode >= AKEYCODE_F1 && keycode <= AKEYCODE_F12)
		return ABYSSAL_KEY_F1 + (uint32_t)(keycode - AKEYCODE_F1);

	switch(keycode)
	{
	case AKEYCODE_0:            return ABYSSAL_KEY_0;
	case AKEYCODE_ENTER:
	case AKEYCODE_NUMPAD_ENTER:
	case AKEYCODE_DPAD_CENTER:  return ABYSSAL_KEY_ENTER;
	case AKEYCODE_ESCAPE:       return ABYSSAL_KEY_ESCAPE;
	case AKEYCODE_DEL:          return ABYSSAL_KEY_BACKSPACE;  /* Android DEL = backspace */
	case AKEYCODE_TAB:          return ABYSSAL_KEY_TAB;
	case AKEYCODE_SPACE:        return ABYSSAL_KEY_SPACE;
	case AKEYCODE_DPAD_RIGHT:   return ABYSSAL_KEY_RIGHT;
	case AKEYCODE_DPAD_LEFT:    return ABYSSAL_KEY_LEFT;
	case AKEYCODE_DPAD_DOWN:    return ABYSSAL_KEY_DOWN;
	case AKEYCODE_DPAD_UP:      return ABYSSAL_KEY_UP;
	case AKEYCODE_CTRL_LEFT:    return ABYSSAL_KEY_LEFT_CTRL;
	case AKEYCODE_SHIFT_LEFT:   return ABYSSAL_KEY_LEFT_SHIFT;
	case AKEYCODE_ALT_LEFT:     return ABYSSAL_KEY_LEFT_ALT;
	case AKEYCODE_CTRL_RIGHT:   return ABYSSAL_KEY_RIGHT_CTRL;
	case AKEYCODE_SHIFT_RIGHT:  return ABYSSAL_KEY_RIGHT_SHIFT;
	case AKEYCODE_ALT_RIGHT:    return ABYSSAL_KEY_RIGHT_ALT;
	default:                    return 0u;
	}
}

uint32_t android_input_meta_to_mods(int32_t meta_state)
{
	uint32_t mods = 0u;

	if(0 != (meta_state & AMETA_SHIFT_ON))
		mods |= ABYSSAL_MOD_SHIFT;
	if(0 != (meta_state & AMETA_CTRL_ON))
		mods |= ABYSSAL_MOD_CTRL;
	if(0 != (meta_state & AMETA_ALT_ON))
		mods |= ABYSSAL_MOD_ALT;
	if(0 != (meta_state & AMETA_META_ON))
		mods |= ABYSSAL_MOD_SUPER;
	return mods;
}

int32_t android_input_keycode_to_pad_button(int32_t keycode)
{
	switch(keycode)
	{
	case AKEYCODE_BUTTON_A:      return ABYSSAL_PAD_A;
	case AKEYCODE_BUTTON_B:      return ABYSSAL_PAD_B;
	case AKEYCODE_BUTTON_X:      return ABYSSAL_PAD_X;
	case AKEYCODE_BUTTON_Y:      return ABYSSAL_PAD_Y;
	case AKEYCODE_BUTTON_L1:     return ABYSSAL_PAD_LEFT_BUMPER;
	case AKEYCODE_BUTTON_R1:     return ABYSSAL_PAD_RIGHT_BUMPER;
	case AKEYCODE_BUTTON_SELECT: return ABYSSAL_PAD_BACK;
	case AKEYCODE_BUTTON_START:  return ABYSSAL_PAD_START;
	case AKEYCODE_BUTTON_MODE:   return ABYSSAL_PAD_GUIDE;
	case AKEYCODE_BUTTON_THUMBL: return ABYSSAL_PAD_LEFT_THUMB;
	case AKEYCODE_BUTTON_THUMBR: return ABYSSAL_PAD_RIGHT_THUMB;
	case AKEYCODE_DPAD_UP:       return ABYSSAL_PAD_DPAD_UP;
	case AKEYCODE_DPAD_RIGHT:    return ABYSSAL_PAD_DPAD_RIGHT;
	case AKEYCODE_DPAD_DOWN:     return ABYSSAL_PAD_DPAD_DOWN;
	case AKEYCODE_DPAD_LEFT:     return ABYSSAL_PAD_DPAD_LEFT;
	default:                     return -1;
	}
}

/** Zeroed event with type, timestamp, device. */
static abyssal_engine_event make_event(uint32_t type, uint32_t device, uint64_t now_ns)
{
	abyssal_engine_event ev;

	memset(&ev, 0, sizeof(ev));
	ev.timestamp_ns = now_ns;
	ev.type = type;
	ev.device = device;
	return ev;
}

/** The key comes from a gamepad / joystick (not from a keyboard or a remote D-pad). */
static int is_pad_source(int32_t source)
{
	return (AINPUT_SOURCE_GAMEPAD == (source & AINPUT_SOURCE_GAMEPAD))
		|| (AINPUT_SOURCE_JOYSTICK == (source & AINPUT_SOURCE_JOYSTICK));
}

uint32_t android_input_map_key(android_input_state* state,
                               int32_t action, int32_t keycode, int32_t meta_state,
                               int32_t repeat_count, int32_t source, uint64_t now_ns,
                               abyssal_engine_event* out, uint32_t capacity)
{
	const int down = (AKEY_EVENT_ACTION_DOWN == action);
	int32_t pad_button;
	uint32_t hid;

	if(NULL == state || NULL == out || 0u == capacity)
		return 0u;
	if(AKEY_EVENT_ACTION_DOWN != action && AKEY_EVENT_ACTION_UP != action)
		return 0u;

	/* Back = close request (engine.h: EV_QUIT "window close, back button") */
	if(AKEYCODE_BACK == keycode)
	{
		if(!down || 0 < repeat_count)
			return 0u;
		out[0] = make_event(ABYSSAL_EV_QUIT, 0u, now_ns);
		return 1u;
	}

	/* Gamepad buttons: BUTTON_* from any device, D-pad only from a pad */
	pad_button = android_input_keycode_to_pad_button(keycode);
	if(0 <= pad_button && (keycode < AKEYCODE_DPAD_UP || keycode > AKEYCODE_DPAD_RIGHT || is_pad_source(source)))
	{
		uint32_t n = 0u;
		const uint32_t needed = state->pad_connected ? 1u : 2u;

		if(down && 0 < repeat_count)
			return 0u;  /* pad buttons have no auto-repeat */
		if(capacity < needed)
			return 0u;
		if(!state->pad_connected)
		{
			out[n++] = make_event(ABYSSAL_EV_GAMEPAD_CONNECTED, 0u, now_ns);
			state->pad_connected = 1u;
		}
		out[n] = make_event(down ? ABYSSAL_EV_GAMEPAD_BUTTON_DOWN : ABYSSAL_EV_GAMEPAD_BUTTON_UP, 0u, now_ns);
		out[n].data.gamepad_button.button = (uint32_t)pad_button;
		return n + 1u;
	}

	hid = android_input_keycode_to_hid(keycode);
	if(0u == hid)
		return 0u;
	out[0] = make_event(down ? ABYSSAL_EV_KEY_DOWN : ABYSSAL_EV_KEY_UP, 0u, now_ns);
	out[0].data.key.key = hid;
	out[0].data.key.mods = android_input_meta_to_mods(meta_state);
	out[0].data.key.repeat = (down && 0 < repeat_count) ? 1u : 0u;
	return 1u;
}

/** Index of pointer id in pointers, -1 if absent. */
static int32_t find_pointer(const android_input_pointer* pointers, uint32_t count, int32_t id)
{
	uint32_t i;

	for(i = 0u; i < count; i++)
	{
		if(pointers[i].id == id)
			return (int32_t)i;
	}
	return -1;
}

static abyssal_engine_event make_move(float x, float y, uint64_t now_ns)
{
	abyssal_engine_event ev = make_event(ABYSSAL_EV_MOUSE_MOVE, 0u, now_ns);

	ev.data.mouse_move.x = x;
	ev.data.mouse_move.y = y;
	return ev;
}

static abyssal_engine_event make_button(uint32_t type, float x, float y, uint64_t now_ns)
{
	abyssal_engine_event ev = make_event(type, 0u, now_ns);

	ev.data.mouse_button.button = ABYSSAL_MOUSE_LEFT;
	ev.data.mouse_button.mods = 0u;
	ev.data.mouse_button.x = x;
	ev.data.mouse_button.y = y;
	return ev;
}

uint32_t android_input_map_motion(android_input_state* state,
                                  int32_t action, int32_t source,
                                  const android_input_pointer* pointers, uint32_t pointer_count,
                                  uint64_t now_ns,
                                  abyssal_engine_event* out, uint32_t capacity)
{
	const int32_t masked = action & AMOTION_EVENT_ACTION_MASK;
	const uint32_t index = (uint32_t)((action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK)
	                                  >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT);
	int32_t at;

	if(NULL == state || NULL == out || 0u == capacity)
		return 0u;
	if(0 == (source & AINPUT_SOURCE_CLASS_POINTER))
		return 0u;
	if(0u < pointer_count && NULL == pointers)
		return 0u;

	switch(masked)
	{
	case AMOTION_EVENT_ACTION_DOWN:
		/* First finger: it becomes the left button (a stale gesture is replaced) */
		if(0u == pointer_count || capacity < 2u)
			return 0u;
		state->tracked_pointer_id = pointers[0].id;
		state->last_x = pointers[0].x;
		state->last_y = pointers[0].y;
		out[0] = make_move(pointers[0].x, pointers[0].y, now_ns);
		out[1] = make_button(ABYSSAL_EV_MOUSE_BUTTON_DOWN, pointers[0].x, pointers[0].y, now_ns);
		return 2u;

	case AMOTION_EVENT_ACTION_MOVE:
		if(ANDROID_INPUT_NO_POINTER == state->tracked_pointer_id)
			return 0u;
		at = find_pointer(pointers, pointer_count, state->tracked_pointer_id);
		if(0 > at)
			return 0u;
		state->last_x = pointers[at].x;
		state->last_y = pointers[at].y;
		out[0] = make_move(pointers[at].x, pointers[at].y, now_ns);
		return 1u;

	case AMOTION_EVENT_ACTION_HOVER_MOVE:
		if(0u == pointer_count)
			return 0u;
		out[0] = make_move(pointers[0].x, pointers[0].y, now_ns);
		return 1u;

	case AMOTION_EVENT_ACTION_POINTER_UP:
		/* A secondary finger lifted: only matters if it is the tracked one */
		if(ANDROID_INPUT_NO_POINTER == state->tracked_pointer_id || index >= pointer_count
		   || pointers[index].id != state->tracked_pointer_id)
			return 0u;
		out[0] = make_button(ABYSSAL_EV_MOUSE_BUTTON_UP, pointers[index].x, pointers[index].y, now_ns);
		state->tracked_pointer_id = ANDROID_INPUT_NO_POINTER;
		return 1u;

	case AMOTION_EVENT_ACTION_UP:
	case AMOTION_EVENT_ACTION_CANCEL:
	{
		float x = state->last_x;
		float y = state->last_y;

		if(ANDROID_INPUT_NO_POINTER == state->tracked_pointer_id)
			return 0u;
		at = find_pointer(pointers, pointer_count, state->tracked_pointer_id);
		if(0 <= at && AMOTION_EVENT_ACTION_UP == masked)
		{
			x = pointers[at].x;
			y = pointers[at].y;
		}
		out[0] = make_button(ABYSSAL_EV_MOUSE_BUTTON_UP, x, y, now_ns);
		state->tracked_pointer_id = ANDROID_INPUT_NO_POINTER;
		return 1u;
	}

	default:
		/* POINTER_DOWN (secondary finger), SCROLL, HOVER_ENTER/EXIT...: not mapped in v0 */
		return 0u;
	}
}
