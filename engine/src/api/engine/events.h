#ifndef ABYSSAL_ENGINE_API_EVENTS_H
#define ABYSSAL_ENGINE_API_EVENTS_H

#include "core.h"

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
extern "C"
{
#endif
/* ------------------------------------------------------------------ */
/* Events (POD, timestamped, 32 bytes)                                 */
/* ------------------------------------------------------------------ */

typedef enum abyssal_engine_event_type
{
	ABYSSAL_EV_NONE = 0,

	/* Surface lifecycle: frame level, never seen by the simulation */
	ABYSSAL_EV_SURFACE_CREATED,      /**< Native window usable; vk_create_surface may be called. data.surface */
	ABYSSAL_EV_SURFACE_DESTROYED,    /**< Native window about to go: GPU surface objects released in this call. */
	ABYSSAL_EV_SURFACE_RESIZED,      /**< Drawable size changed (0x0 = minimized, nothing rendered). data.surface */

	ABYSSAL_EV_QUIT,                 /**< Close request (window close, back button...). */

	/* Input: queued, applied at the next simulation step */
	ABYSSAL_EV_KEY_DOWN,             /**< data.key */
	ABYSSAL_EV_KEY_UP,               /**< data.key */
	ABYSSAL_EV_MOUSE_MOVE,           /**< data.mouse_move */
	ABYSSAL_EV_MOUSE_BUTTON_DOWN,    /**< data.mouse_button */
	ABYSSAL_EV_MOUSE_BUTTON_UP,      /**< data.mouse_button */
	ABYSSAL_EV_MOUSE_WHEEL,          /**< data.wheel */
	ABYSSAL_EV_GAMEPAD_CONNECTED,    /**< device = slot */
	ABYSSAL_EV_GAMEPAD_DISCONNECTED, /**< device = slot */
	ABYSSAL_EV_GAMEPAD_BUTTON_DOWN,  /**< data.gamepad_button */
	ABYSSAL_EV_GAMEPAD_BUTTON_UP,    /**< data.gamepad_button */
	ABYSSAL_EV_GAMEPAD_AXIS          /**< data.gamepad_axis */
} abyssal_engine_event_type;

/** Key codes are USB HID usages (page 0x07), platform neutral. */
#define ABYSSAL_KEY_A           0x04u  /**< Letters: ABYSSAL_KEY_A + n for a..z. */
#define ABYSSAL_KEY_1           0x1Eu  /**< Digits 1..9: ABYSSAL_KEY_1 + n (n = 0..8). */
#define ABYSSAL_KEY_0           0x27u
#define ABYSSAL_KEY_ENTER       0x28u
#define ABYSSAL_KEY_ESCAPE      0x29u
#define ABYSSAL_KEY_BACKSPACE   0x2Au
#define ABYSSAL_KEY_TAB         0x2Bu
#define ABYSSAL_KEY_SPACE       0x2Cu
#define ABYSSAL_KEY_F1          0x3Au  /**< F1..F12: ABYSSAL_KEY_F1 + n (n = 0..11). */
#define ABYSSAL_KEY_RIGHT       0x4Fu
#define ABYSSAL_KEY_LEFT        0x50u
#define ABYSSAL_KEY_DOWN        0x51u
#define ABYSSAL_KEY_UP          0x52u
#define ABYSSAL_KEY_LEFT_CTRL   0xE0u
#define ABYSSAL_KEY_LEFT_SHIFT  0xE1u
#define ABYSSAL_KEY_LEFT_ALT    0xE2u
#define ABYSSAL_KEY_RIGHT_CTRL  0xE4u
#define ABYSSAL_KEY_RIGHT_SHIFT 0xE5u
#define ABYSSAL_KEY_RIGHT_ALT   0xE6u
#define ABYSSAL_KEY_COUNT       256u   /**< Every key code is < ABYSSAL_KEY_COUNT. */

#define ABYSSAL_MOD_SHIFT   0x1u
#define ABYSSAL_MOD_CTRL    0x2u
#define ABYSSAL_MOD_ALT     0x4u
#define ABYSSAL_MOD_SUPER   0x8u

#define ABYSSAL_MOUSE_LEFT   0u
#define ABYSSAL_MOUSE_RIGHT  1u
#define ABYSSAL_MOUSE_MIDDLE 2u

/** Number of gamepad slots (event.device of gamepad events is < this). */
#define ABYSSAL_PAD_SLOTS 4u

/** Gamepad layout = standard (SDL / desktop toolkits / Android) layout. */
typedef enum
{
	ABYSSAL_PAD_A, ABYSSAL_PAD_B, ABYSSAL_PAD_X, ABYSSAL_PAD_Y,
	ABYSSAL_PAD_LEFT_BUMPER, ABYSSAL_PAD_RIGHT_BUMPER,
	ABYSSAL_PAD_BACK, ABYSSAL_PAD_START, ABYSSAL_PAD_GUIDE,
	ABYSSAL_PAD_LEFT_THUMB, ABYSSAL_PAD_RIGHT_THUMB,
	ABYSSAL_PAD_DPAD_UP, ABYSSAL_PAD_DPAD_RIGHT, ABYSSAL_PAD_DPAD_DOWN, ABYSSAL_PAD_DPAD_LEFT,
	ABYSSAL_PAD_BUTTON_COUNT
} abyssal_engine_pad_button;

typedef enum
{
	ABYSSAL_PAD_AXIS_LEFT_X, ABYSSAL_PAD_AXIS_LEFT_Y,
	ABYSSAL_PAD_AXIS_RIGHT_X, ABYSSAL_PAD_AXIS_RIGHT_Y,
	ABYSSAL_PAD_AXIS_LEFT_TRIGGER, ABYSSAL_PAD_AXIS_RIGHT_TRIGGER,
	ABYSSAL_PAD_AXIS_COUNT
} abyssal_engine_pad_axis;

typedef struct abyssal_engine_event
{
	uint64_t timestamp_ns;   /**< Same monotonic clock as now_ns (ordering/diagnostics only). */
	uint32_t type;           /**< abyssal_engine_event_type. */
	uint32_t device;         /**< 0 for keyboard/mouse/surface; gamepad slot otherwise. */
	union
	{
		struct { uint32_t width_px; uint32_t height_px; } surface;     /**< Drawable size in pixels. */
		struct { uint32_t key; uint32_t mods; uint32_t repeat; } key;  /**< HID usage, ABYSSAL_MOD_*. */
		struct { float x; float y; } mouse_move;                       /**< Drawable pixels, top-left origin. */
		struct { uint32_t button; uint32_t mods; float x; float y; } mouse_button;
		struct { float dx; float dy; } wheel;
		struct { uint32_t button; } gamepad_button;                    /**< abyssal_engine_pad_button. */
		struct { uint32_t axis; float value; } gamepad_axis;           /**< [-1, 1]. */
	} data;
} abyssal_engine_event;

#if defined(__cplusplus) && !defined(_INC_ABYSSAL_ENGINE_H_)
}
#endif

#endif /* ABYSSAL_ENGINE_API_EVENTS_H */
