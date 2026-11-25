/**
 * @file    glfw_input.c
 * @brief   PRIVATE (platform/glfw): GLFW callbacks -> abyssal_engine_event ring.
 *
 * @details Fixed-capacity event ring (no allocation), GLFW key -> USB HID
 *          usage table, modifier mapping, window callbacks (key, mouse
 *          button/move, scroll, framebuffer size, iconify, close) and
 *          gamepad polling by diffing glfwGetGamepadState. Every event is
 *          timestamped with abyssal_platform_glfw_now_ns().
 *
 * @par Français
 *          Anneau d'événements à capacité fixe (sans allocation), table
 *          touche GLFW -> usage HID, modificateurs, callbacks de fenêtre
 *          (clavier, souris, molette, taille du framebuffer, iconification,
 *          fermeture) et manettes par différence d'état. Chaque événement
 *          est horodaté avec abyssal_platform_glfw_now_ns().
 *
 * @note    Abyssal Engine
 */

#include <math.h>
#include <string.h>

#include "input/glfw_input.h"
#include "platform_glfw.h"

/* ------------------------------------------------------------------ */
/* Event ring                                                          */
/* ------------------------------------------------------------------ */

void glfw_event_ring_init(glfw_event_ring* ring, abyssal_engine_event* storage, uint32_t capacity)
{
	if (NULL == ring)
	{
		return;
	}
	ring->items = storage;
	ring->capacity = (NULL == storage) ? 0 : capacity;
	ring->head = 0;
	ring->count = 0;
	ring->dropped = 0;
}

int glfw_event_ring_push(glfw_event_ring* ring, const abyssal_engine_event* event)
{
	uint32_t tail;

	if (NULL == ring || NULL == event)
	{
		return -1;
	}
	if (ring->count >= ring->capacity)
	{
		ring->dropped++;
		return -1;
	}
	tail = (ring->head + ring->count) % ring->capacity;
	ring->items[tail] = *event;
	ring->count++;
	return 0;
}

uint32_t glfw_event_ring_drain(glfw_event_ring* ring, abyssal_engine_event* out, uint32_t capacity)
{
	uint32_t n, i;

	if (NULL == ring || NULL == out)
	{
		return 0;
	}
	n = (ring->count < capacity) ? ring->count : capacity;
	for (i = 0; i < n; i++)
	{
		out[i] = ring->items[ring->head];
		ring->head = (ring->head + 1) % ring->capacity;
	}
	ring->count -= n;
	return n;
}

/* ------------------------------------------------------------------ */
/* Keys and modifiers                                                  */
/* ------------------------------------------------------------------ */

uint32_t glfw_input_key_to_hid(int glfw_key)
{
	if (glfw_key >= GLFW_KEY_A && glfw_key <= GLFW_KEY_Z)
	{
		return ABYSSAL_KEY_A + (uint32_t)(glfw_key - GLFW_KEY_A);
	}
	if (glfw_key >= GLFW_KEY_1 && glfw_key <= GLFW_KEY_9)
	{
		return ABYSSAL_KEY_1 + (uint32_t)(glfw_key - GLFW_KEY_1);
	}
	if (glfw_key >= GLFW_KEY_F1 && glfw_key <= GLFW_KEY_F12)
	{
		return ABYSSAL_KEY_F1 + (uint32_t)(glfw_key - GLFW_KEY_F1);
	}
	if (glfw_key >= GLFW_KEY_F13 && glfw_key <= GLFW_KEY_F24)
	{
		return 0x68u + (uint32_t)(glfw_key - GLFW_KEY_F13);
	}
	if (glfw_key >= GLFW_KEY_KP_1 && glfw_key <= GLFW_KEY_KP_9)
	{
		return 0x59u + (uint32_t)(glfw_key - GLFW_KEY_KP_1);
	}

	switch (glfw_key)
	{
	case GLFW_KEY_0: return ABYSSAL_KEY_0;
	case GLFW_KEY_ENTER: return ABYSSAL_KEY_ENTER;
	case GLFW_KEY_ESCAPE: return ABYSSAL_KEY_ESCAPE;
	case GLFW_KEY_BACKSPACE: return ABYSSAL_KEY_BACKSPACE;
	case GLFW_KEY_TAB: return ABYSSAL_KEY_TAB;
	case GLFW_KEY_SPACE: return ABYSSAL_KEY_SPACE;
	case GLFW_KEY_MINUS: return 0x2Du;
	case GLFW_KEY_EQUAL: return 0x2Eu;
	case GLFW_KEY_LEFT_BRACKET: return 0x2Fu;
	case GLFW_KEY_RIGHT_BRACKET: return 0x30u;
	case GLFW_KEY_BACKSLASH: return 0x31u;
	case GLFW_KEY_SEMICOLON: return 0x33u;
	case GLFW_KEY_APOSTROPHE: return 0x34u;
	case GLFW_KEY_GRAVE_ACCENT: return 0x35u;
	case GLFW_KEY_COMMA: return 0x36u;
	case GLFW_KEY_PERIOD: return 0x37u;
	case GLFW_KEY_SLASH: return 0x38u;
	case GLFW_KEY_CAPS_LOCK: return 0x39u;
	case GLFW_KEY_PRINT_SCREEN: return 0x46u;
	case GLFW_KEY_SCROLL_LOCK: return 0x47u;
	case GLFW_KEY_PAUSE: return 0x48u;
	case GLFW_KEY_INSERT: return 0x49u;
	case GLFW_KEY_HOME: return 0x4Au;
	case GLFW_KEY_PAGE_UP: return 0x4Bu;
	case GLFW_KEY_DELETE: return 0x4Cu;
	case GLFW_KEY_END: return 0x4Du;
	case GLFW_KEY_PAGE_DOWN: return 0x4Eu;
	case GLFW_KEY_RIGHT: return ABYSSAL_KEY_RIGHT;
	case GLFW_KEY_LEFT: return ABYSSAL_KEY_LEFT;
	case GLFW_KEY_DOWN: return ABYSSAL_KEY_DOWN;
	case GLFW_KEY_UP: return ABYSSAL_KEY_UP;
	case GLFW_KEY_NUM_LOCK: return 0x53u;
	case GLFW_KEY_KP_DIVIDE: return 0x54u;
	case GLFW_KEY_KP_MULTIPLY: return 0x55u;
	case GLFW_KEY_KP_SUBTRACT: return 0x56u;
	case GLFW_KEY_KP_ADD: return 0x57u;
	case GLFW_KEY_KP_ENTER: return 0x58u;
	case GLFW_KEY_KP_0: return 0x62u;
	case GLFW_KEY_KP_DECIMAL: return 0x63u;
	case GLFW_KEY_WORLD_2: return 0x64u;
	case GLFW_KEY_MENU: return 0x65u;
	case GLFW_KEY_KP_EQUAL: return 0x67u;
	case GLFW_KEY_LEFT_CONTROL: return ABYSSAL_KEY_LEFT_CTRL;
	case GLFW_KEY_LEFT_SHIFT: return ABYSSAL_KEY_LEFT_SHIFT;
	case GLFW_KEY_LEFT_ALT: return ABYSSAL_KEY_LEFT_ALT;
	case GLFW_KEY_LEFT_SUPER: return 0xE3u;
	case GLFW_KEY_RIGHT_CONTROL: return ABYSSAL_KEY_RIGHT_CTRL;
	case GLFW_KEY_RIGHT_SHIFT: return ABYSSAL_KEY_RIGHT_SHIFT;
	case GLFW_KEY_RIGHT_ALT: return ABYSSAL_KEY_RIGHT_ALT;
	case GLFW_KEY_RIGHT_SUPER: return 0xE7u;
	default: return 0;
	}
}

uint32_t glfw_input_mods(int glfw_mods)
{
	uint32_t mods = 0;

	if (glfw_mods & GLFW_MOD_SHIFT)
	{
		mods |= ABYSSAL_MOD_SHIFT;
	}
	if (glfw_mods & GLFW_MOD_CONTROL)
	{
		mods |= ABYSSAL_MOD_CTRL;
	}
	if (glfw_mods & GLFW_MOD_ALT)
	{
		mods |= ABYSSAL_MOD_ALT;
	}
	if (glfw_mods & GLFW_MOD_SUPER)
	{
		mods |= ABYSSAL_MOD_SUPER;
	}
	return mods;
}

/* ------------------------------------------------------------------ */
/* Event helpers                                                       */
/* ------------------------------------------------------------------ */

/** Zeroed event of the given type; the timestamp is set by emit(). */
static void init_event(abyssal_engine_event* ev, uint32_t type, uint32_t device)
{
	memset(ev, 0, sizeof(*ev));
	ev->type = type;
	ev->device = device;
}

static void emit(glfw_input_state* state, abyssal_engine_event* ev)
{
	ev->timestamp_ns = abyssal_platform_glfw_now_ns();
	glfw_event_ring_push(state->ring, ev);
}

/** Cursor coordinates (window units) -> framebuffer pixels. */
static void window_to_px(GLFWwindow* window, double x, double y, float* out_x, float* out_y)
{
	int win_w = 0, win_h = 0, fb_w = 0, fb_h = 0;

	glfwGetWindowSize(window, &win_w, &win_h);
	glfwGetFramebufferSize(window, &fb_w, &fb_h);
	*out_x = (float)x;
	*out_y = (float)y;
	if (win_w > 0)
	{
		*out_x = (float)(x * fb_w / win_w);
	}
	if (win_h > 0)
	{
		*out_y = (float)(y * fb_h / win_h);
	}
}

/* ------------------------------------------------------------------ */
/* Window callbacks (run inside glfwPollEvents)                        */
/* ------------------------------------------------------------------ */

static void on_key(GLFWwindow* window, int key, int scancode, int action, int mods)
{
	glfw_input_state* state = (glfw_input_state*)glfwGetWindowUserPointer(window);
	abyssal_engine_event ev;
	uint32_t hid;

	(void)scancode;
	if (NULL == state)
	{
		return;
	}
	hid = glfw_input_key_to_hid(key);
	if (0 == hid)
	{
		return;
	}
	if (GLFW_RELEASE == action)
	{
		init_event(&ev, ABYSSAL_EV_KEY_UP, 0);
		ev.data.key.key = hid;
		ev.data.key.mods = glfw_input_mods(mods);
		ev.data.key.repeat = 0;
	}
	else if (GLFW_PRESS == action || GLFW_REPEAT == action)
	{
		init_event(&ev, ABYSSAL_EV_KEY_DOWN, 0);
		ev.data.key.key = hid;
		ev.data.key.mods = glfw_input_mods(mods);
		ev.data.key.repeat = (GLFW_REPEAT == action) ? 1u : 0u;
	}
	else
	{
		return;
	}
	emit(state, &ev);
}

static void on_mouse_button(GLFWwindow* window, int button, int action, int mods)
{
	glfw_input_state* state = (glfw_input_state*)glfwGetWindowUserPointer(window);
	abyssal_engine_event ev;
	double cx = 0.0, cy = 0.0;
	float x = 0.0f, y = 0.0f;

	if (NULL == state || (GLFW_PRESS != action && GLFW_RELEASE != action))
	{
		return;
	}
	/* GLFW_MOUSE_BUTTON_LEFT/RIGHT/MIDDLE are 0/1/2 = ABYSSAL_MOUSE_*; other buttons keep the GLFW index. */
	glfwGetCursorPos(window, &cx, &cy);
	window_to_px(window, cx, cy, &x, &y);
	init_event(&ev, (GLFW_PRESS == action) ? ABYSSAL_EV_MOUSE_BUTTON_DOWN : ABYSSAL_EV_MOUSE_BUTTON_UP, 0);
	ev.data.mouse_button.button = (uint32_t)button;
	ev.data.mouse_button.mods = glfw_input_mods(mods);
	ev.data.mouse_button.x = x;
	ev.data.mouse_button.y = y;
	emit(state, &ev);
}

static void on_cursor_pos(GLFWwindow* window, double xpos, double ypos)
{
	glfw_input_state* state = (glfw_input_state*)glfwGetWindowUserPointer(window);
	abyssal_engine_event ev;
	float x = 0.0f, y = 0.0f;

	if (NULL == state)
	{
		return;
	}
	window_to_px(window, xpos, ypos, &x, &y);
	init_event(&ev, ABYSSAL_EV_MOUSE_MOVE, 0);
	ev.data.mouse_move.x = x;
	ev.data.mouse_move.y = y;
	emit(state, &ev);
}

static void on_scroll(GLFWwindow* window, double xoffset, double yoffset)
{
	glfw_input_state* state = (glfw_input_state*)glfwGetWindowUserPointer(window);
	abyssal_engine_event ev;

	if (NULL == state)
	{
		return;
	}
	init_event(&ev, ABYSSAL_EV_MOUSE_WHEEL, 0);
	ev.data.wheel.dx = (float)xoffset;
	ev.data.wheel.dy = (float)yoffset;
	emit(state, &ev);
}

static void on_framebuffer_size(GLFWwindow* window, int width, int height)
{
	glfw_input_state* state = (glfw_input_state*)glfwGetWindowUserPointer(window);
	abyssal_engine_event ev;
	uint32_t w = (width > 0) ? (uint32_t)width : 0u;
	uint32_t h = (height > 0) ? (uint32_t)height : 0u;

	if (NULL == state || state->iconified)
	{
		return;
	}
	if (w == state->width_px && h == state->height_px)
	{
		return;
	}
	state->width_px = w;
	state->height_px = h;
	init_event(&ev, ABYSSAL_EV_SURFACE_RESIZED, 0);
	ev.data.surface.width_px = w;
	ev.data.surface.height_px = h;
	emit(state, &ev);
}

static void on_iconify(GLFWwindow* window, int iconified)
{
	glfw_input_state* state = (glfw_input_state*)glfwGetWindowUserPointer(window);
	abyssal_engine_event ev;
	int fb_w = 0, fb_h = 0;

	if (NULL == state)
	{
		return;
	}
	state->iconified = iconified ? 1 : 0;
	if (state->iconified)
	{
		state->width_px = 0;
		state->height_px = 0;
		init_event(&ev, ABYSSAL_EV_SURFACE_RESIZED, 0);
		emit(state, &ev);
		return;
	}
	glfwGetFramebufferSize(window, &fb_w, &fb_h);
	state->width_px = (fb_w > 0) ? (uint32_t)fb_w : 0u;
	state->height_px = (fb_h > 0) ? (uint32_t)fb_h : 0u;
	init_event(&ev, ABYSSAL_EV_SURFACE_RESIZED, 0);
	ev.data.surface.width_px = state->width_px;
	ev.data.surface.height_px = state->height_px;
	emit(state, &ev);
}

static void on_close(GLFWwindow* window)
{
	glfw_input_state* state = (glfw_input_state*)glfwGetWindowUserPointer(window);

	if (NULL == state)
	{
		return;
	}
	glfw_input_request_quit(state);
	/* The QUIT lives in state->quit_pending, not in the ring: it cannot be lost
	 * to a full ring, so GLFW's close flag is cleared as before. */
	glfwSetWindowShouldClose(window, GLFW_FALSE);
}

void glfw_input_request_quit(glfw_input_state* state)
{
	if (NULL != state)
	{
		state->quit_pending = 1;
	}
}

uint32_t glfw_input_drain(glfw_input_state* state, abyssal_engine_event* out, uint32_t capacity)
{
	uint32_t n;
	abyssal_engine_event quit;

	if (NULL == state || NULL == state->ring || NULL == out || 0u == capacity)
	{
		return 0;
	}
	if (!state->quit_pending)
	{
		return glfw_event_ring_drain(state->ring, out, capacity);
	}
	/* Reserve the last slot for QUIT. It is placed after the events moved in
	 * this batch; the platform loop stops at QUIT, so events still queued
	 * behind it are not needed. */
	n = glfw_event_ring_drain(state->ring, out, capacity - 1u);
	init_event(&quit, ABYSSAL_EV_QUIT, 0);
	quit.timestamp_ns = abyssal_platform_glfw_now_ns();
	out[n] = quit;
	n++;
	state->quit_pending = 0;
	return n;
}

void glfw_input_attach(glfw_input_state* state, GLFWwindow* window, glfw_event_ring* ring)
{
	int fb_w = 0, fb_h = 0;

	if (NULL == state || NULL == window)
	{
		return;
	}
	memset(state, 0, sizeof(*state));
	state->ring = ring;
	glfwGetFramebufferSize(window, &fb_w, &fb_h);
	state->width_px = (fb_w > 0) ? (uint32_t)fb_w : 0u;
	state->height_px = (fb_h > 0) ? (uint32_t)fb_h : 0u;
	state->iconified = (GLFW_TRUE == glfwGetWindowAttrib(window, GLFW_ICONIFIED)) ? 1 : 0;

	glfwSetWindowUserPointer(window, state);
	glfwSetKeyCallback(window, on_key);
	glfwSetMouseButtonCallback(window, on_mouse_button);
	glfwSetCursorPosCallback(window, on_cursor_pos);
	glfwSetScrollCallback(window, on_scroll);
	glfwSetFramebufferSizeCallback(window, on_framebuffer_size);
	glfwSetWindowIconifyCallback(window, on_iconify);
	glfwSetWindowCloseCallback(window, on_close);
}

/* ------------------------------------------------------------------ */
/* Gamepads                                                            */
/* ------------------------------------------------------------------ */

void glfw_input_poll_gamepads(glfw_input_state* state)
{
	uint32_t slot, i;

	if (NULL == state)
	{
		return;
	}
	for (slot = 0; slot < ABYSSAL_PAD_SLOTS; slot++)
	{
		int jid = GLFW_JOYSTICK_1 + (int)slot;
		int present = (GLFW_TRUE == glfwJoystickIsGamepad(jid));
		GLFWgamepadstate pad_state;
		int have_state = 0;
		abyssal_engine_event ev;

		if (!present)
		{
			if (state->pads[slot].connected)
			{
				init_event(&ev, ABYSSAL_EV_GAMEPAD_DISCONNECTED, slot);
				emit(state, &ev);
				memset(&state->pads[slot], 0, sizeof(state->pads[slot]));
			}
			continue;
		}

		have_state = (GLFW_TRUE == glfwGetGamepadState(jid, &pad_state));
		if (!state->pads[slot].connected)
		{
			state->pads[slot].connected = 1;
			state->pads[slot].buttons = 0;
			init_event(&ev, ABYSSAL_EV_GAMEPAD_CONNECTED, slot);
			emit(state, &ev);
			/* Baseline the axes on the current position: rest triggers read -1, not 0. */
			if (have_state)
			{
				for (i = 0; i < ABYSSAL_PAD_AXIS_COUNT; i++)
				{
					state->pads[slot].axes[i] = pad_state.axes[i];
				}
			}
		}
		if (!have_state)
		{
			continue;
		}

		for (i = 0; i < ABYSSAL_PAD_BUTTON_COUNT; i++)
		{
			uint16_t bit = (uint16_t)(1u << i);
			int now_down = (GLFW_PRESS == pad_state.buttons[i]);
			int was_down = (0 != (state->pads[slot].buttons & bit));

			if (now_down == was_down)
			{
				continue;
			}
			if (now_down)
			{
				state->pads[slot].buttons |= bit;
			}
			else
			{
				state->pads[slot].buttons &= (uint16_t)~bit;
			}
			init_event(&ev, now_down ? ABYSSAL_EV_GAMEPAD_BUTTON_DOWN : ABYSSAL_EV_GAMEPAD_BUTTON_UP, slot);
			ev.data.gamepad_button.button = i;
			emit(state, &ev);
		}

		for (i = 0; i < ABYSSAL_PAD_AXIS_COUNT; i++)
		{
			float value = pad_state.axes[i];

			if (fabsf(value - state->pads[slot].axes[i]) >= 1.0f / 256.0f)
			{
				state->pads[slot].axes[i] = value;
				init_event(&ev, ABYSSAL_EV_GAMEPAD_AXIS, slot);
				ev.data.gamepad_axis.axis = i;
				ev.data.gamepad_axis.value = value;
				emit(state, &ev);
			}
		}
	}
}
