/**
 * @file    010_test_android_input.c
 * @brief   Host (PC) unit test of the pure Android input mapping (src/android_input.c).
 *
 * @details Plain C, no framework. Built and run by tst/run_host_tests.sh, which adds the
 *          NDK sysroot with -idirafter (only <android/input.h> / <android/keycodes.h>
 *          constants are used). Exit code 0 = all checks passed.
 *
 * @par Français
 *          Test unitaire PC du mapping d'entrées Android (touches, pointeurs, pad).
 *
 * @note    Abyssal Engine
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <android/input.h>
#include <android/keycodes.h>

#include "android_input.h"

/** Check counters, owned by main and passed to every test (no globals). */
typedef struct test_counters
{
	unsigned checks;
	unsigned failures;
} test_counters;

/* Every function using CHECK has a `test_counters* tc` parameter. */
#define CHECK(cond)                                                                 \
	do {                                                                            \
		tc->checks++;                                                               \
		if(!(cond)) {                                                               \
			tc->failures++;                                                         \
			fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
		}                                                                           \
	} while(0)

#define SRC_KEYBOARD  AINPUT_SOURCE_KEYBOARD
#define SRC_GAMEPAD   AINPUT_SOURCE_GAMEPAD
#define SRC_JOYSTICK  AINPUT_SOURCE_JOYSTICK
#define SRC_TOUCH     AINPUT_SOURCE_TOUCHSCREEN
#define SRC_MOUSE     AINPUT_SOURCE_MOUSE

#define NOW 123456789ull

/* ---------------------------------------------------------------- init */

static void test_init(test_counters* tc)
{
	android_input_state st;

	memset(&st, 0xAB, sizeof(st));
	android_input_init(&st);
	CHECK(st.tracked_pointer_id == ANDROID_INPUT_NO_POINTER);
	CHECK(st.pad_connected == 0u);
	CHECK(st.last_x == 0.0f);
	CHECK(st.last_y == 0.0f);

	android_input_init(NULL);  /* must not crash */
	CHECK(1);
}

/* ---------------------------------------------------------- keycode_to_hid */

static void test_keycode_to_hid(test_counters* tc)
{
	/* Letters */
	CHECK(android_input_keycode_to_hid(AKEYCODE_A) == 0x04u);
	CHECK(android_input_keycode_to_hid(AKEYCODE_Z) == 0x1Du);
	/* Digits */
	CHECK(android_input_keycode_to_hid(AKEYCODE_0) == 0x27u);
	CHECK(android_input_keycode_to_hid(AKEYCODE_1) == 0x1Eu);
	CHECK(android_input_keycode_to_hid(AKEYCODE_9) == 0x26u);
	/* Function keys */
	CHECK(android_input_keycode_to_hid(AKEYCODE_F1) == 0x3Au);
	CHECK(android_input_keycode_to_hid(AKEYCODE_F12) == 0x45u);
	/* Editing / control */
	CHECK(android_input_keycode_to_hid(AKEYCODE_ENTER) == 0x28u);
	CHECK(android_input_keycode_to_hid(AKEYCODE_NUMPAD_ENTER) == 0x28u);
	CHECK(android_input_keycode_to_hid(AKEYCODE_DPAD_CENTER) == 0x28u);
	CHECK(android_input_keycode_to_hid(AKEYCODE_ESCAPE) == 0x29u);
	CHECK(android_input_keycode_to_hid(AKEYCODE_DEL) == 0x2Au);  /* DEL = backspace */
	CHECK(android_input_keycode_to_hid(AKEYCODE_TAB) == 0x2Bu);
	CHECK(android_input_keycode_to_hid(AKEYCODE_SPACE) == 0x2Cu);
	/* Arrows */
	CHECK(android_input_keycode_to_hid(AKEYCODE_DPAD_RIGHT) == 0x4Fu);
	CHECK(android_input_keycode_to_hid(AKEYCODE_DPAD_LEFT) == 0x50u);
	CHECK(android_input_keycode_to_hid(AKEYCODE_DPAD_DOWN) == 0x51u);
	CHECK(android_input_keycode_to_hid(AKEYCODE_DPAD_UP) == 0x52u);
	/* Modifiers */
	CHECK(android_input_keycode_to_hid(AKEYCODE_CTRL_LEFT) == 0xE0u);
	CHECK(android_input_keycode_to_hid(AKEYCODE_SHIFT_LEFT) == 0xE1u);
	CHECK(android_input_keycode_to_hid(AKEYCODE_ALT_LEFT) == 0xE2u);
	CHECK(android_input_keycode_to_hid(AKEYCODE_CTRL_RIGHT) == 0xE4u);
	CHECK(android_input_keycode_to_hid(AKEYCODE_SHIFT_RIGHT) == 0xE5u);
	CHECK(android_input_keycode_to_hid(AKEYCODE_ALT_RIGHT) == 0xE6u);
	/* Unmapped -> 0 */
	CHECK(android_input_keycode_to_hid(AKEYCODE_UNKNOWN) == 0u);
	CHECK(android_input_keycode_to_hid(AKEYCODE_BACK) == 0u);
	CHECK(android_input_keycode_to_hid(AKEYCODE_BUTTON_A) == 0u);
	CHECK(android_input_keycode_to_hid(AKEYCODE_VOLUME_UP) == 0u);
}

/* ------------------------------------------------------- meta_to_mods */

static void test_meta_to_mods(test_counters* tc)
{
	CHECK(android_input_meta_to_mods(0) == 0u);
	CHECK(android_input_meta_to_mods(AMETA_SHIFT_ON) == ABYSSAL_MOD_SHIFT);
	CHECK(android_input_meta_to_mods(AMETA_CTRL_ON) == ABYSSAL_MOD_CTRL);
	CHECK(android_input_meta_to_mods(AMETA_ALT_ON) == ABYSSAL_MOD_ALT);
	CHECK(android_input_meta_to_mods(AMETA_META_ON) == ABYSSAL_MOD_SUPER);
	CHECK(android_input_meta_to_mods(AMETA_SHIFT_ON | AMETA_CTRL_ON)
	      == (ABYSSAL_MOD_SHIFT | ABYSSAL_MOD_CTRL));
	CHECK(android_input_meta_to_mods(AMETA_SHIFT_ON | AMETA_CTRL_ON | AMETA_ALT_ON | AMETA_META_ON)
	      == (ABYSSAL_MOD_SHIFT | ABYSSAL_MOD_CTRL | ABYSSAL_MOD_ALT | ABYSSAL_MOD_SUPER));
}

/* -------------------------------------------------- keycode_to_pad_button */

static void test_keycode_to_pad_button(test_counters* tc)
{
	CHECK(android_input_keycode_to_pad_button(AKEYCODE_BUTTON_A) == ABYSSAL_PAD_A);
	CHECK(android_input_keycode_to_pad_button(AKEYCODE_BUTTON_B) == ABYSSAL_PAD_B);
	CHECK(android_input_keycode_to_pad_button(AKEYCODE_BUTTON_X) == ABYSSAL_PAD_X);
	CHECK(android_input_keycode_to_pad_button(AKEYCODE_BUTTON_Y) == ABYSSAL_PAD_Y);
	CHECK(android_input_keycode_to_pad_button(AKEYCODE_BUTTON_L1) == ABYSSAL_PAD_LEFT_BUMPER);
	CHECK(android_input_keycode_to_pad_button(AKEYCODE_BUTTON_R1) == ABYSSAL_PAD_RIGHT_BUMPER);
	CHECK(android_input_keycode_to_pad_button(AKEYCODE_BUTTON_SELECT) == ABYSSAL_PAD_BACK);
	CHECK(android_input_keycode_to_pad_button(AKEYCODE_BUTTON_START) == ABYSSAL_PAD_START);
	CHECK(android_input_keycode_to_pad_button(AKEYCODE_BUTTON_MODE) == ABYSSAL_PAD_GUIDE);
	CHECK(android_input_keycode_to_pad_button(AKEYCODE_BUTTON_THUMBL) == ABYSSAL_PAD_LEFT_THUMB);
	CHECK(android_input_keycode_to_pad_button(AKEYCODE_BUTTON_THUMBR) == ABYSSAL_PAD_RIGHT_THUMB);
	CHECK(android_input_keycode_to_pad_button(AKEYCODE_DPAD_UP) == ABYSSAL_PAD_DPAD_UP);
	CHECK(android_input_keycode_to_pad_button(AKEYCODE_DPAD_RIGHT) == ABYSSAL_PAD_DPAD_RIGHT);
	CHECK(android_input_keycode_to_pad_button(AKEYCODE_DPAD_DOWN) == ABYSSAL_PAD_DPAD_DOWN);
	CHECK(android_input_keycode_to_pad_button(AKEYCODE_DPAD_LEFT) == ABYSSAL_PAD_DPAD_LEFT);
	/* Unmapped -> -1 (DPAD_CENTER is a keyboard Enter, not a pad button) */
	CHECK(android_input_keycode_to_pad_button(AKEYCODE_DPAD_CENTER) == -1);
	CHECK(android_input_keycode_to_pad_button(AKEYCODE_ENTER) == -1);
	CHECK(android_input_keycode_to_pad_button(AKEYCODE_A) == -1);
	CHECK(android_input_keycode_to_pad_button(AKEYCODE_BACK) == -1);
}

/* ------------------------------------------------------------ map_key */

static void test_map_key_keyboard(test_counters* tc)
{
	android_input_state st;
	abyssal_engine_event ev[2];
	uint32_t n;

	android_input_init(&st);

	/* DOWN A with SHIFT, no repeat */
	memset(ev, 0, sizeof(ev));
	n = android_input_map_key(&st, AKEY_EVENT_ACTION_DOWN, AKEYCODE_A, AMETA_SHIFT_ON,
	                          0, SRC_KEYBOARD, NOW, ev, 2u);
	CHECK(n == 1u);
	CHECK(ev[0].type == ABYSSAL_EV_KEY_DOWN);
	CHECK(ev[0].device == 0u);
	CHECK(ev[0].timestamp_ns == NOW);
	CHECK(ev[0].data.key.key == 0x04u);
	CHECK(ev[0].data.key.mods == ABYSSAL_MOD_SHIFT);
	CHECK(ev[0].data.key.repeat == 0u);

	/* UP A */
	memset(ev, 0, sizeof(ev));
	n = android_input_map_key(&st, AKEY_EVENT_ACTION_UP, AKEYCODE_A, 0,
	                          0, SRC_KEYBOARD, NOW + 1u, ev, 2u);
	CHECK(n == 1u);
	CHECK(ev[0].type == ABYSSAL_EV_KEY_UP);
	CHECK(ev[0].data.key.key == 0x04u);
	CHECK(ev[0].data.key.mods == 0u);
	CHECK(ev[0].data.key.repeat == 0u);
	CHECK(ev[0].timestamp_ns == NOW + 1u);

	/* DOWN with auto-repeat -> repeat flag set */
	memset(ev, 0, sizeof(ev));
	n = android_input_map_key(&st, AKEY_EVENT_ACTION_DOWN, AKEYCODE_Z, AMETA_CTRL_ON,
	                          3, SRC_KEYBOARD, NOW, ev, 2u);
	CHECK(n == 1u);
	CHECK(ev[0].type == ABYSSAL_EV_KEY_DOWN);
	CHECK(ev[0].data.key.key == 0x1Du);
	CHECK(ev[0].data.key.mods == ABYSSAL_MOD_CTRL);
	CHECK(ev[0].data.key.repeat == 1u);

	/* Ignored action */
	n = android_input_map_key(&st, AKEY_EVENT_ACTION_MULTIPLE, AKEYCODE_A, 0,
	                          0, SRC_KEYBOARD, NOW, ev, 2u);
	CHECK(n == 0u);

	/* No room */
	n = android_input_map_key(&st, AKEY_EVENT_ACTION_DOWN, AKEYCODE_A, 0,
	                          0, SRC_KEYBOARD, NOW, ev, 0u);
	CHECK(n == 0u);

	/* Unmapped key */
	n = android_input_map_key(&st, AKEY_EVENT_ACTION_DOWN, AKEYCODE_VOLUME_UP, 0,
	                          0, SRC_KEYBOARD, NOW, ev, 2u);
	CHECK(n == 0u);

	/* Keyboard D-pad (not a gamepad) -> arrow keys, pad state untouched */
	memset(ev, 0, sizeof(ev));
	n = android_input_map_key(&st, AKEY_EVENT_ACTION_DOWN, AKEYCODE_DPAD_UP, 0,
	                          0, SRC_KEYBOARD, NOW, ev, 2u);
	CHECK(n == 1u);
	CHECK(ev[0].type == ABYSSAL_EV_KEY_DOWN);
	CHECK(ev[0].data.key.key == ABYSSAL_KEY_UP);
	CHECK(st.pad_connected == 0u);

	/* DPAD_CENTER from keyboard -> Enter */
	memset(ev, 0, sizeof(ev));
	n = android_input_map_key(&st, AKEY_EVENT_ACTION_UP, AKEYCODE_DPAD_CENTER, 0,
	                          0, SRC_KEYBOARD, NOW, ev, 2u);
	CHECK(n == 1u);
	CHECK(ev[0].type == ABYSSAL_EV_KEY_UP);
	CHECK(ev[0].data.key.key == ABYSSAL_KEY_ENTER);
}

static void test_map_key_back(test_counters* tc)
{
	android_input_state st;
	abyssal_engine_event ev[2];
	uint32_t n;

	android_input_init(&st);

	/* First press -> QUIT */
	memset(ev, 0, sizeof(ev));
	n = android_input_map_key(&st, AKEY_EVENT_ACTION_DOWN, AKEYCODE_BACK, 0,
	                          0, SRC_KEYBOARD, NOW, ev, 2u);
	CHECK(n == 1u);
	CHECK(ev[0].type == ABYSSAL_EV_QUIT);
	CHECK(ev[0].timestamp_ns == NOW);

	/* Auto-repeat -> nothing */
	n = android_input_map_key(&st, AKEY_EVENT_ACTION_DOWN, AKEYCODE_BACK, 0,
	                          1, SRC_KEYBOARD, NOW, ev, 2u);
	CHECK(n == 0u);

	/* Release -> nothing */
	n = android_input_map_key(&st, AKEY_EVENT_ACTION_UP, AKEYCODE_BACK, 0,
	                          0, SRC_KEYBOARD, NOW, ev, 2u);
	CHECK(n == 0u);
}

static void test_map_key_gamepad(test_counters* tc)
{
	android_input_state st;
	abyssal_engine_event ev[2];
	uint32_t n;

	android_input_init(&st);

	/* First pad event: CONNECTED then BUTTON_DOWN */
	memset(ev, 0, sizeof(ev));
	n = android_input_map_key(&st, AKEY_EVENT_ACTION_DOWN, AKEYCODE_BUTTON_A, 0,
	                          0, SRC_GAMEPAD, NOW, ev, 2u);
	CHECK(n == 2u);
	CHECK(ev[0].type == ABYSSAL_EV_GAMEPAD_CONNECTED);
	CHECK(ev[0].device == 0u);
	CHECK(ev[0].timestamp_ns == NOW);
	CHECK(ev[1].type == ABYSSAL_EV_GAMEPAD_BUTTON_DOWN);
	CHECK(ev[1].device == 0u);
	CHECK(ev[1].data.gamepad_button.button == (uint32_t)ABYSSAL_PAD_A);
	CHECK(ev[1].timestamp_ns == NOW);
	CHECK(st.pad_connected == 1u);

	/* Second pad event: only the button */
	memset(ev, 0, sizeof(ev));
	n = android_input_map_key(&st, AKEY_EVENT_ACTION_UP, AKEYCODE_BUTTON_A, 0,
	                          0, SRC_GAMEPAD, NOW + 1u, ev, 2u);
	CHECK(n == 1u);
	CHECK(ev[0].type == ABYSSAL_EV_GAMEPAD_BUTTON_UP);
	CHECK(ev[0].device == 0u);
	CHECK(ev[0].data.gamepad_button.button == (uint32_t)ABYSSAL_PAD_A);

	/* Room for one event only, on a not yet announced pad: nothing, pad not marked */
	android_input_init(&st);
	memset(ev, 0, sizeof(ev));
	n = android_input_map_key(&st, AKEY_EVENT_ACTION_DOWN, AKEYCODE_BUTTON_B, 0,
	                          0, SRC_GAMEPAD, NOW, ev, 1u);
	CHECK(n == 0u);
	CHECK(st.pad_connected == 0u);

	/* D-pad from a gamepad -> pad DPAD_UP (device 0) */
	android_input_init(&st);
	memset(ev, 0, sizeof(ev));
	n = android_input_map_key(&st, AKEY_EVENT_ACTION_DOWN, AKEYCODE_DPAD_UP, 0,
	                          0, SRC_GAMEPAD, NOW, ev, 2u);
	CHECK(n == 2u);
	CHECK(ev[0].type == ABYSSAL_EV_GAMEPAD_CONNECTED);
	CHECK(ev[1].type == ABYSSAL_EV_GAMEPAD_BUTTON_DOWN);
	CHECK(ev[1].data.gamepad_button.button == (uint32_t)ABYSSAL_PAD_DPAD_UP);

	/* Pad buttons have no auto-repeat */
	n = android_input_map_key(&st, AKEY_EVENT_ACTION_DOWN, AKEYCODE_BUTTON_A, 0,
	                          2, SRC_GAMEPAD, NOW, ev, 2u);
	CHECK(n == 0u);
}

static void test_map_key_timestamps(test_counters* tc)
{
	android_input_state st;
	abyssal_engine_event ev[2];
	const uint64_t t = 0xFFFFFFFFFFull;

	android_input_init(&st);
	memset(ev, 0, sizeof(ev));
	CHECK(android_input_map_key(&st, AKEY_EVENT_ACTION_DOWN, AKEYCODE_TAB, 0,
	                            0, SRC_KEYBOARD, t, ev, 2u) == 1u);
	CHECK(ev[0].timestamp_ns == t);
}

/* ------------------------------------------------------------ map_motion */

/** Pointer helper for readable test tables. */
static android_input_pointer ptr(int32_t id, float x, float y)
{
	android_input_pointer p;

	p.id = id;
	p.x = x;
	p.y = y;
	return p;
}

static void check_move(test_counters* tc, const abyssal_engine_event* e, float x, float y)
{
	CHECK(e->type == ABYSSAL_EV_MOUSE_MOVE);
	CHECK(e->device == 0u);
	CHECK(e->data.mouse_move.x == x);
	CHECK(e->data.mouse_move.y == y);
}

static void check_button(test_counters* tc, const abyssal_engine_event* e, uint32_t type, float x, float y)
{
	CHECK(e->type == type);
	CHECK(e->device == 0u);
	CHECK(e->data.mouse_button.button == (uint32_t)ABYSSAL_MOUSE_LEFT);
	CHECK(e->data.mouse_button.mods == 0u);
	CHECK(e->data.mouse_button.x == x);
	CHECK(e->data.mouse_button.y == y);
}

#define POINTER_ACTION(index) \
	(AMOTION_EVENT_ACTION_POINTER_DOWN | ((index) << AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT))

static void test_map_motion_gesture(test_counters* tc)
{
	android_input_state st;
	abyssal_engine_event ev[2];
	android_input_pointer p[2];
	uint32_t n;

	android_input_init(&st);

	/* DOWN: MOVE + BUTTON_DOWN at the finger */
	memset(ev, 0, sizeof(ev));
	p[0] = ptr(0, 10.0f, 20.0f);
	n = android_input_map_motion(&st, AMOTION_EVENT_ACTION_DOWN, SRC_TOUCH, p, 1u,
	                             NOW, ev, 2u);
	CHECK(n == 2u);
	check_move(tc, &ev[0], 10.0f, 20.0f);
	check_button(tc, &ev[1], ABYSSAL_EV_MOUSE_BUTTON_DOWN, 10.0f, 20.0f);
	CHECK(ev[0].timestamp_ns == NOW);
	CHECK(ev[1].timestamp_ns == NOW);
	CHECK(st.tracked_pointer_id == 0);

	/* MOVE of the tracked pointer */
	memset(ev, 0, sizeof(ev));
	p[0] = ptr(0, 15.0f, 25.0f);
	n = android_input_map_motion(&st, AMOTION_EVENT_ACTION_MOVE, SRC_TOUCH, p, 1u,
	                             NOW + 1u, ev, 2u);
	CHECK(n == 1u);
	check_move(tc, &ev[0], 15.0f, 25.0f);

	/* Second finger goes down: not mapped, tracking unchanged */
	memset(ev, 0, sizeof(ev));
	p[0] = ptr(0, 15.0f, 25.0f);
	p[1] = ptr(1, 100.0f, 100.0f);
	n = android_input_map_motion(&st, POINTER_ACTION(1), SRC_TOUCH, p, 2u,
	                             NOW + 2u, ev, 2u);
	CHECK(n == 0u);
	CHECK(st.tracked_pointer_id == 0);

	/* Tracked id now at index 1: MOVE uses its coordinates */
	memset(ev, 0, sizeof(ev));
	p[0] = ptr(1, 100.0f, 100.0f);
	p[1] = ptr(0, 30.0f, 40.0f);
	n = android_input_map_motion(&st, AMOTION_EVENT_ACTION_MOVE, SRC_TOUCH, p, 2u,
	                             NOW + 3u, ev, 2u);
	CHECK(n == 1u);
	check_move(tc, &ev[0], 30.0f, 40.0f);

	/* Non-tracked finger (id 1, index 0) lifted: ignored */
	memset(ev, 0, sizeof(ev));
	p[0] = ptr(1, 100.0f, 100.0f);
	p[1] = ptr(0, 30.0f, 40.0f);
	n = android_input_map_motion(&st, AMOTION_EVENT_ACTION_POINTER_UP | (0 << AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT),
	                             SRC_TOUCH, p, 2u, NOW + 4u, ev, 2u);
	CHECK(n == 0u);
	CHECK(st.tracked_pointer_id == 0);

	/* Tracked finger (id 0, index 1) lifted: BUTTON_UP at its position, then MOVE -> 0 */
	memset(ev, 0, sizeof(ev));
	n = android_input_map_motion(&st, AMOTION_EVENT_ACTION_POINTER_UP | (1 << AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT),
	                             SRC_TOUCH, p, 2u, NOW + 5u, ev, 2u);
	CHECK(n == 1u);
	check_button(tc, &ev[0], ABYSSAL_EV_MOUSE_BUTTON_UP, 30.0f, 40.0f);
	CHECK(st.tracked_pointer_id == ANDROID_INPUT_NO_POINTER);

	memset(ev, 0, sizeof(ev));
	p[0] = ptr(1, 100.0f, 100.0f);
	n = android_input_map_motion(&st, AMOTION_EVENT_ACTION_MOVE, SRC_TOUCH, p, 1u,
	                             NOW + 6u, ev, 2u);
	CHECK(n == 0u);
}

static void test_map_motion_up_cancel(test_counters* tc)
{
	android_input_state st;
	abyssal_engine_event ev[2];
	android_input_pointer p[1];
	uint32_t n;

	/* DOWN then UP -> BUTTON_UP at the lifted position */
	android_input_init(&st);
	p[0] = ptr(0, 10.0f, 10.0f);
	CHECK(android_input_map_motion(&st, AMOTION_EVENT_ACTION_DOWN, SRC_TOUCH, p, 1u,
	                               NOW, ev, 2u) == 2u);
	memset(ev, 0, sizeof(ev));
	p[0] = ptr(0, 50.0f, 60.0f);
	n = android_input_map_motion(&st, AMOTION_EVENT_ACTION_UP, SRC_TOUCH, p, 1u,
	                             NOW + 1u, ev, 2u);
	CHECK(n == 1u);
	check_button(tc, &ev[0], ABYSSAL_EV_MOUSE_BUTTON_UP, 50.0f, 60.0f);
	CHECK(st.tracked_pointer_id == ANDROID_INPUT_NO_POINTER);

	/* DOWN, MOVE, then CANCEL -> BUTTON_UP at the last known position */
	android_input_init(&st);
	p[0] = ptr(0, 10.0f, 10.0f);
	CHECK(android_input_map_motion(&st, AMOTION_EVENT_ACTION_DOWN, SRC_TOUCH, p, 1u,
	                               NOW, ev, 2u) == 2u);
	p[0] = ptr(0, 12.0f, 14.0f);
	CHECK(android_input_map_motion(&st, AMOTION_EVENT_ACTION_MOVE, SRC_TOUCH, p, 1u,
	                               NOW, ev, 2u) == 1u);
	memset(ev, 0, sizeof(ev));
	n = android_input_map_motion(&st, AMOTION_EVENT_ACTION_CANCEL, SRC_TOUCH, NULL, 0u,
	                             NOW + 2u, ev, 2u);
	CHECK(n == 1u);
	check_button(tc, &ev[0], ABYSSAL_EV_MOUSE_BUTTON_UP, 12.0f, 14.0f);
	CHECK(st.tracked_pointer_id == ANDROID_INPUT_NO_POINTER);

	/* UP / CANCEL without a tracked pointer -> 0 */
	android_input_init(&st);
	p[0] = ptr(0, 1.0f, 1.0f);
	CHECK(android_input_map_motion(&st, AMOTION_EVENT_ACTION_UP, SRC_TOUCH, p, 1u,
	                               NOW, ev, 2u) == 0u);
	CHECK(android_input_map_motion(&st, AMOTION_EVENT_ACTION_CANCEL, SRC_TOUCH, NULL, 0u,
	                               NOW, ev, 2u) == 0u);
}

static void test_map_motion_filters(test_counters* tc)
{
	android_input_state st;
	abyssal_engine_event ev[2];
	android_input_pointer p[1];

	/* Joystick source is not a pointer: ignored */
	android_input_init(&st);
	p[0] = ptr(0, 5.0f, 5.0f);
	CHECK(android_input_map_motion(&st, AMOTION_EVENT_ACTION_DOWN, SRC_JOYSTICK, p, 1u,
	                               NOW, ev, 2u) == 0u);
	CHECK(st.tracked_pointer_id == ANDROID_INPUT_NO_POINTER);

	/* Capacity 1 on DOWN (needs 2): nothing, and no pointer tracked (all-or-nothing) */
	android_input_init(&st);
	CHECK(android_input_map_motion(&st, AMOTION_EVENT_ACTION_DOWN, SRC_TOUCH, p, 1u,
	                               NOW, ev, 1u) == 0u);
	CHECK(st.tracked_pointer_id == ANDROID_INPUT_NO_POINTER);

	/* Hover move with a mouse: MOUSE_MOVE, no button */
	android_input_init(&st);
	p[0] = ptr(0, 5.0f, 6.0f);
	CHECK(android_input_map_motion(&st, AMOTION_EVENT_ACTION_HOVER_MOVE, SRC_MOUSE, p, 1u,
	                               NOW, ev, 2u) == 1u);
	check_move(tc, &ev[0], 5.0f, 6.0f);
	CHECK(st.tracked_pointer_id == ANDROID_INPUT_NO_POINTER);
}

int main(void)
{
	test_counters tc = { 0u, 0u };

	test_init(&tc);
	test_keycode_to_hid(&tc);
	test_meta_to_mods(&tc);
	test_keycode_to_pad_button(&tc);
	test_map_key_keyboard(&tc);
	test_map_key_back(&tc);
	test_map_key_gamepad(&tc);
	test_map_key_timestamps(&tc);
	test_map_motion_gesture(&tc);
	test_map_motion_up_cancel(&tc);
	test_map_motion_filters(&tc);

	printf("%u checks, %u failures\n", tc.checks, tc.failures);
	return tc.failures == 0u ? 0 : 1;
}
