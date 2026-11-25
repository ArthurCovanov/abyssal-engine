/**
 * @file    event_queue.c
 * @brief   Pending input events (see event_queue.h).
 *
 * @par Français
 *          Événements d'entrée en attente (voir event_queue.h).
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>

#include "events/event_queue.h"

void engine_event_queue_init(engine_event_queue* queue, abyssal_engine_event* storage, uint32_t capacity)
{
	queue->items = storage;
	queue->capacity = (NULL != storage) ? capacity : 0;
	queue->count = 0;
	queue->dropped = 0;
}

int engine_event_queue_push(engine_event_queue* queue, const abyssal_engine_event* event)
{
	if(queue->count >= queue->capacity)
	{
		queue->dropped++;
		return 0;
	}
	queue->items[queue->count++] = *event;
	return 1;
}

void engine_event_queue_clear(engine_event_queue* queue)
{
	queue->count = 0;
}

int engine_event_is_input(const abyssal_engine_event* event)
{
	return event->type >= ABYSSAL_EV_KEY_DOWN && event->type <= ABYSSAL_EV_GAMEPAD_AXIS;
}
