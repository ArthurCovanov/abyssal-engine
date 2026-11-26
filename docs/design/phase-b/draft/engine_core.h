/*
 * STATUS: historical design draft (stage B1). Not built.
 * Superseded by docs/architecture.md and engine/src/api/engine.h (API v3).
 * Known differences from the code as implemented:
 *   - API version is 3 (this draft is 2 where versioned).
 *   - resources_dir removed; config.shaders (SPIR-V blobs) added.
 *   - host.read_file removed; engine does no file IO (host loads shaders).
 *   - create copies shader words into the memory block; pipeline at first
 *     ABYSSAL_EV_SURFACE_CREATED; GRAPHICS_SHADER_EXCEPTION on bad SPIR-V.
 *   - Shaders owned by apps/platform demo (build-time .spv); engine owns pipeline.
 *   - Public header: engine/src/api/engine.h -> abyssal_engine/engine.h.
 *   - Android host is Vulkan (not EGL), same engine.h API.
 *   - memory/arena (not memory_layout); input state in simulation/sim_state.
 * See docs/architecture.md, docs/engine-contract.md §8, docs/CONVENTIONS.md.
 */

/**
 * @file    engine_core.h
 * @brief   DRAFT (phase B1, not built) — INTERNAL engine core API.
 *
 * @details Never installed. Gathers, for review, what B3 splits into files
 *          (one responsibility each, CONVENTIONS §4):
 *            core/timing.{c,h}              engine_timing, engine_update_timing
 *            events/event_queue.{c,h}       pending input queue (fixed capacity)
 *            events/input_state.{c,h}       input_state, input_state_apply
 *            simulation/sim_state.{c,h}     sim_state, sim_step
 *            simulation/render_extract.{c,h} struct abyssal_engine_render_extract,
 *                                           engine_build_render_extract
 *            memory/memory_layout.{c,h}     engine_memory_layout (query + carve)
 *            core/engine_core.{c,h}         struct abyssal_engine, engine_process_events,
 *                                           engine_core_step, engine_core_frame
 *          No platform type, no Vulkan type here: the renderer is reached
 *          only through rendering/renderer.h.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ENGINE_CORE_H_
#define _INC_ENGINE_CORE_H_

#include <stddef.h>
#include <stdint.h>

#include "api/engine.h"
#include "core/return_codes.h"
#include "rendering/renderer.h"

/* ------------------------------------------------------------------ */
/* core/timing — fixed timestep (integer ns: no float drift)          */
/* ------------------------------------------------------------------ */

typedef struct engine_timing
{
	uint64_t step_ns;         /**< Fixed step (config.sim_step_ns). */
	uint32_t max_steps;       /**< Clamp (config.max_steps_per_frame). */
	uint8_t started;          /**< last_now_ns is valid. */
	uint64_t last_now_ns;     /**< now_ns of the previous frame. */
	uint64_t accumulator_ns;  /**< Unsimulated time, < step_ns after a frame (unless clamped). */
} engine_timing;

typedef struct engine_timing_result
{
	uint64_t frame_dt_ns;     /**< now - last (0 on the first frame or if now < last). */
	uint32_t steps;           /**< Steps to run now, <= max_steps. */
	uint32_t steps_dropped;   /**< Whole steps discarded by the clamp (accumulator reset to the remainder). */
	float alpha;              /**< accumulator / step after the steps, [0, 1). */
} engine_timing_result;

void engine_timing_init(engine_timing* timing, uint64_t step_ns, uint32_t max_steps);

/** Pure: accumulate now_ns - last, compute steps/alpha, apply the clamp. */
void engine_update_timing(engine_timing* timing, uint64_t now_ns, engine_timing_result* result);

/* ------------------------------------------------------------------ */
/* events — pending input queue and input state                       */
/* ------------------------------------------------------------------ */

/** Fixed-capacity FIFO living in the engine memory block. */
typedef struct engine_event_queue
{
	abyssal_engine_event* items;  /**< capacity entries, carved from the block. */
	uint32_t capacity;
	uint32_t count;
	uint32_t dropped;             /**< Overflow since the last frame (newest dropped). */
} engine_event_queue;

/** Returns the number of events dropped (queue full). Input events only. */
uint32_t engine_event_queue_push(engine_event_queue* queue, const abyssal_engine_event* event);
void engine_event_queue_clear(engine_event_queue* queue);

/** Held input, part of the simulation state (deterministic). */
typedef struct input_state
{
	uint8_t keys[256 / 8];                                   /**< HID usage bitset. */
	uint32_t mouse_buttons;                                  /**< Bit per ABYSSAL_MOUSE_*. */
	float mouse_x, mouse_y;
	float wheel_dx, wheel_dy;                                /**< Accumulated during one step, reset after it. */
	struct { uint8_t connected; uint16_t buttons; float axes[ABYSSAL_PAD_AXIS_COUNT]; } pads[4];
} input_state;

void input_state_apply(input_state* input, const abyssal_engine_event* events, uint32_t count);

/* ------------------------------------------------------------------ */
/* simulation — SimState (never read by the renderer)                 */
/* ------------------------------------------------------------------ */

/**
 * v0 content = what the minimal triangle test needs to prove the pipeline
 * (input -> fixed step -> extract -> interpolated render). Game state will
 * be added here; it stays POD (no pointer) so it can be hashed/compared for
 * the determinism test.
 */
typedef struct sim_state
{
	uint64_t tick;            /**< Steps since create. */
	input_state input;        /**< Held input after the events of the last step. */
	float angle;              /**< Triangle rotation (radians). */
	float angular_speed;      /**< rad/step, changed by LEFT/RIGHT or the left stick. */
	uint32_t color_index;     /**< Cycled by SPACE / pad A: proves discrete input. */
	uint8_t exit_requested;   /**< ESC / pad START: reported as quit_requested. */
} sim_state;

void sim_state_init(sim_state* sim);

/** One deterministic step: apply events to input, then advance by step_ns. */
void sim_step(sim_state* sim, const abyssal_engine_event* events, uint32_t count, uint64_t step_ns);

/* ------------------------------------------------------------------ */
/* simulation — RenderExtract (the only thing the renderer reads)     */
/* ------------------------------------------------------------------ */

struct abyssal_engine_render_extract
{
	uint64_t tick;            /**< Sim tick that produced it. */
	float clear_color[4];     /**< RGBA. */
	float triangle_angle;     /**< Interpolated by the renderer between previous/current. */
};

void engine_build_render_extract(const sim_state* sim, abyssal_engine_render_extract* out);

/* ------------------------------------------------------------------ */
/* memory — one block, carved once at create                           */
/* ------------------------------------------------------------------ */

typedef struct engine_memory_layout
{
	size_t engine_offset;     /**< struct abyssal_engine. */
	size_t renderer_offset;   /**< struct renderer (renderer_state_size()). */
	size_t events_offset;     /**< max_pending_events * sizeof(abyssal_engine_event). */
	size_t strings_offset;    /**< Copies of settings strings + resources_dir. */
	size_t total;
	size_t alignment;
} engine_memory_layout;

/** Used by abyssal_engine_query_memory and abyssal_engine_create (same numbers). */
int engine_memory_layout_compute(const abyssal_engine_config* config, engine_memory_layout* layout);

/* ------------------------------------------------------------------ */
/* core — the private engine                                           */
/* ------------------------------------------------------------------ */

typedef enum
{
	ENGINE_STATE_READY,       /**< Created, CPU only (no surface). */
	ENGINE_STATE_SURFACE,     /**< Surface + swapchain resources alive. */
	ENGINE_STATE_FAILED,      /**< Fatal error: only destroy is allowed. */
	ENGINE_STATE_DESTROYED
} engine_state;

struct abyssal_engine
{
	abyssal_engine_host host;                 /**< Copy of the host table. */
	abyssal_engine_config config;             /**< Copy; strings point into the block. */
	engine_state state;
	AbyssalReturnInfo last_error;

	engine_timing timing;
	engine_event_queue pending;               /**< Input waiting for the next step. */

	sim_state sim;
	abyssal_engine_render_extract extracts[2];
	abyssal_engine_render_extract* previous;  /**< Swapped with current at every step (no copy). */
	abyssal_engine_render_extract* current;

	renderer* renderer;                       /**< In the block; untouched until the first surface. */
	uint8_t renderer_initialized;             /**< Instance/device created (survive surface loss). */
	uint32_t drawable_width, drawable_height; /**< From the last surface event. */
	uint8_t quit_requested;
	uint64_t frame_index;
};

/**
 * Frame-level events: SURFACE_* -> renderer lifecycle (sets stats->surface_changed),
 * QUIT -> quit flag, input -> pending queue. Bounded: O(event_count).
 */
abyssal_engine_status engine_process_events(abyssal_engine* engine,
                                            const abyssal_engine_event* events,
                                            uint32_t event_count,
                                            abyssal_engine_frame_stats* stats);

/** swap(previous, current); sim_step(pending); build current; clear pending. */
void engine_core_step(abyssal_engine* engine, abyssal_engine_render_extract* extract_out);

#endif /* _INC_ENGINE_CORE_H_ */
