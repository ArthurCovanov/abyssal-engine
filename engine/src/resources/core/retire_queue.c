/**
 * @file    retire_queue.c
 * @brief   Intrusive deferred destruction queue (see retire_queue.h).
 *
 * @details No allocation, no Vulkan, no IO: the links live in the resources.
 *
 * @par Français
 *          File de retrait intrusive, sans allocation.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdio.h>

#include "resources/core/retire_queue.h"

void retire_queue_init(retire_queue* queue, void* context)
{
	uint32_t kind = 0;
	queue->head = NULL;
	queue->tail = NULL;
	queue->count = 0;
	queue->pushed = 0;
	queue->released = 0;
	queue->pending_underflow_count = 0;
	queue->pending_underflow_bytes = 0;
	for(kind = 0; kind < (uint32_t)MEMORY_CATEGORY_COUNT; kind++)
		queue->pending_bytes[kind] = 0;
	for(kind = 0; kind < (uint32_t)RETIRE_KIND_COUNT; kind++)
		queue->handlers[kind] = NULL;
	queue->context = context;
}

void retire_queue_set_handler(retire_queue* queue, retire_kind kind, retire_handler handler)
{
	queue->handlers[kind] = handler;
}

void retire_queue_push(retire_queue* queue, retire_link* link, retire_kind kind, uint64_t serial)
{
	retire_queue_push_counted(queue, link, kind, serial, MEMORY_CATEGORY_HOST, 0u);
}

void retire_queue_push_counted(retire_queue* queue, retire_link* link, retire_kind kind, uint64_t serial,
                               memory_category category, uint64_t bytes)
{
	// Never earlier than an entry already queued: FIFO order stays serial order
	// Jamais avant une entrée déjà en file : l'ordre FIFO reste l'ordre des numéros
	if(NULL != queue->tail && serial < queue->tail->serial)
		serial = queue->tail->serial;
	link->next = NULL;
	link->serial = serial;
	link->kind = (uint32_t)kind;
	link->bytes = bytes;
	link->category = (uint32_t)category;
	link->queued = 1u;
	queue->pending_bytes[category] += bytes;
	if(NULL == queue->tail)
		queue->head = link;
	else
		queue->tail->next = link;
	queue->tail = link;
	queue->count++;
	queue->pushed++;
}

/** Unlink the head and hand it to its handler (which may release the link's memory). */
static void release_head(retire_queue* queue)
{
	retire_link* link = queue->head;
	queue->head = link->next;
	if(NULL == queue->head)
		queue->tail = NULL;
	queue->count--;
	queue->released++;
	link->next = NULL;
	link->queued = 0u;
	/* Saturate: never unsigned-wrap pending_bytes (same class as memory_release). */
	if(link->bytes > queue->pending_bytes[link->category])
	{
		const uint64_t excess = link->bytes - queue->pending_bytes[link->category];
		queue->pending_bytes[link->category] = 0;
		queue->pending_underflow_count++;
		queue->pending_underflow_bytes += excess;
#ifdef DEBUG
		fprintf(stderr,
		        "retire_queue: pending underflow on category %u (have less than %llu, excess %llu); saturating at 0\n",
		        (unsigned)link->category, (unsigned long long)link->bytes, (unsigned long long)excess);
#endif
	}
	else
		queue->pending_bytes[link->category] -= link->bytes;
	link->bytes = 0;
	const uint32_t kind = link->kind;
	if(kind < (uint32_t)RETIRE_KIND_COUNT && NULL != queue->handlers[kind])
		queue->handlers[kind](queue->context, link);
}

uint32_t retire_queue_collect(retire_queue* queue, uint64_t completed_serial, uint32_t limit)
{
	uint32_t released = 0;
	while(released < limit && NULL != queue->head && queue->head->serial <= completed_serial)
	{
		release_head(queue);
		released++;
	}
	return released;
}

uint32_t retire_queue_flush(retire_queue* queue)
{
	uint32_t released = 0;
	while(NULL != queue->head)
	{
		release_head(queue);
		released++;
	}
	return released;
}
