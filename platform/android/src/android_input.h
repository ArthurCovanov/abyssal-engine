/**
 * @file    android_input.h
 * @brief   Android input -> normalized engine events (pure mapping, no NDK runtime call).
 *
 * @details Converts Android key and pointer data (AKEYCODE_*, AMETA_*,
 *          AMOTION_EVENT_ACTION_*, AINPUT_SOURCE_*) into abyssal_engine_event
 *          values, the Android counterpart of platform/glfw input/glfw_input.c.
 *          The functions only read <android/input.h> constants and call no NDK
 *          function, so the mapping compiles and is unit tested on the PC host
 *          (tst/010_test_android_input.c, NDK sysroot added with -idirafter).
 *          The GameActivity structures are unpacked by android_bridge.c.
 *
 *          v0 mapping (engine.h has no touch event):
 *          - keyboard keys -> ABYSSAL_EV_KEY_DOWN/UP with USB HID usages
 *            (letters, digits, Enter, Escape, Backspace, Tab, Space, F1..F12,
 *            arrows, Ctrl/Shift/Alt); D-pad keys of a non-gamepad device are
 *            the arrows, DPAD_CENTER is Enter; other keys are ignored;
 *          - BACK key down (first press) -> ABYSSAL_EV_QUIT;
 *          - gamepad buttons (source GAMEPAD) -> ABYSSAL_EV_GAMEPAD_BUTTON_*,
 *            slot 0, preceded once by ABYSSAL_EV_GAMEPAD_CONNECTED;
 *            gamepad axes are not mapped in v0;
 *          - pointer (touch, mouse, stylus): the FIRST pointer down acts as
 *            the left mouse button: MOUSE_MOVE + MOUSE_BUTTON_DOWN on down,
 *            MOUSE_MOVE while it moves, MOUSE_BUTTON_UP when it is lifted or
 *            the gesture is cancelled; other pointers are ignored; hover
 *            moves give MOUSE_MOVE; scroll is not mapped in v0.
 *          Coordinates are window pixels, top-left origin (= drawable pixels:
 *          the GameActivity surface covers the window).
 *
 * @par Français
 *          Conversion pure des entrées Android (touches, pointeurs) en
 *          événements normalisés du moteur ; testable sur PC.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ANDROID_INPUT_H_
#define _INC_ANDROID_INPUT_H_

#include <stdint.h>

#include "engine.h"

#ifdef __cplusplus
extern "C"
{
#endif

/** Pointer id meaning "no pointer tracked". */
#define ANDROID_INPUT_NO_POINTER (-1)

/** Mapping state kept between events (one per activity). */
typedef struct android_input_state
{
	int32_t tracked_pointer_id;  /**< Pointer acting as the left mouse button, or ANDROID_INPUT_NO_POINTER. */
	float last_x;                /**< Last position of the tracked pointer (window pixels). */
	float last_y;
	uint8_t pad_connected;       /**< GAMEPAD_CONNECTED already sent for slot 0. */
} android_input_state;

/** One pointer of a motion event (already in window pixels). */
typedef struct android_input_pointer
{
	int32_t id;  /**< Pointer id (stable during a gesture). */
	float x;
	float y;
} android_input_pointer;

/** Reset the state (no pointer tracked, no gamepad announced). */
void android_input_init(android_input_state* state);

/** AKEYCODE_* -> USB HID usage (ABYSSAL_KEY_*), 0 when the key is not mapped. */
uint32_t android_input_keycode_to_hid(int32_t keycode);

/** AMETA_* bit field -> ABYSSAL_MOD_* bit field. */
uint32_t android_input_meta_to_mods(int32_t meta_state);

/** AKEYCODE_BUTTON_* / DPAD -> abyssal_engine_pad_button, -1 when not a pad button. */
int32_t android_input_keycode_to_pad_button(int32_t keycode);

/**
 * Map one key event.
 *
 * @param[in,out] state        Mapping state.
 * @param[in]     action       AKEY_EVENT_ACTION_DOWN / _UP (others ignored).
 * @param[in]     keycode      AKEYCODE_*.
 * @param[in]     meta_state   AMETA_* bits.
 * @param[in]     repeat_count Android repeat count (> 0 = auto-repeat).
 * @param[in]     source       AINPUT_SOURCE_* of the device.
 * @param[in]     now_ns       Timestamp written in the events.
 * @param[out]    out          Destination events.
 * @param[in]     capacity     Room in out.
 * @return  Number of events written (0..2); 0 when nothing maps or no room.
 */
uint32_t android_input_map_key(android_input_state* state,
                               int32_t action, int32_t keycode, int32_t meta_state,
                               int32_t repeat_count, int32_t source, uint64_t now_ns,
                               abyssal_engine_event* out, uint32_t capacity);

/**
 * Map one motion event (touch / mouse / stylus).
 *
 * @param[in,out] state         Mapping state.
 * @param[in]     action        Full AMOTION_EVENT_ACTION_* value (pointer index bits included).
 * @param[in]     source        AINPUT_SOURCE_*; sources without AINPUT_SOURCE_CLASS_POINTER are ignored.
 * @param[in]     pointers      Pointers of the event.
 * @param[in]     pointer_count Number of pointers.
 * @param[in]     now_ns        Timestamp written in the events.
 * @param[out]    out           Destination events.
 * @param[in]     capacity      Room in out.
 * @return  Number of events written (0..2); events are all-or-nothing per call.
 */
uint32_t android_input_map_motion(android_input_state* state,
                                  int32_t action, int32_t source,
                                  const android_input_pointer* pointers, uint32_t pointer_count,
                                  uint64_t now_ns,
                                  abyssal_engine_event* out, uint32_t capacity);

#ifdef __cplusplus
}
#endif

#endif /* _INC_ANDROID_INPUT_H_ */
