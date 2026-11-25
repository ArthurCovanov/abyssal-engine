/**
 * @file    event_queue.h
 * @brief   INTERNAL: pending input events, fixed capacity, no lock, no malloc.
 *
 * @details Input events received by a frame are appended here and consumed
 *          by the next simulation step (a frame running 0 steps keeps them
 *          for the next frame). Storage is carved from the engine block at
 *          create (config.max_pending_events). When full, new events are
 *          counted in `dropped` (never blocks, never overwrites older input).
 *
 * @par Français
 *          File d'événements d'entrée en attente, capacité fixe, sans verrou
 *          ni allocation. Pleine : les nouveaux événements sont comptés dans
 *          `dropped`.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ABYSSAL_ENGINE_EVENT_QUEUE_H_
#define _INC_ABYSSAL_ENGINE_EVENT_QUEUE_H_

#include <stdint.h>

#include "api/engine.h"

typedef struct engine_event_queue
{
	abyssal_engine_event* items;  /**< capacity slots inside the engine block. */
	uint32_t capacity;
	uint32_t count;               /**< items[0..count) in arrival order. */
	uint64_t dropped;             /**< Total events rejected because the queue was full. */
} engine_event_queue;

void engine_event_queue_init(engine_event_queue* queue, abyssal_engine_event* storage, uint32_t capacity);

/** Append a copy. @return 1 if stored, 0 if dropped (queue full). */
int engine_event_queue_push(engine_event_queue* queue, const abyssal_engine_event* event);

/** Forget the stored events (dropped total kept). */
void engine_event_queue_clear(engine_event_queue* queue);

/** 1 for events that go to the simulation (keys, mouse, gamepad); 0 for frame-level ones. */
int engine_event_is_input(const abyssal_engine_event* event);

#endif /* _INC_ABYSSAL_ENGINE_EVENT_QUEUE_H_ */
