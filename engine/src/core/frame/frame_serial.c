/**
 * @file    frame_serial.c
 * @brief   GPU frame serial numbers (see frame_serial.h).
 *
 * @par Français
 *          Numéros de série GPU des frames.
 *
 * @note    Abyssal Engine
 */

#include <string.h>

#include "core/frame/frame_serial.h"

void frame_serial_init(frame_serial* serials)
{
	memset(serials, 0, sizeof(*serials));
}

uint64_t frame_serial_begin(frame_serial* serials)
{
	serials->recording++;
	serials->open = 1u;
	return serials->recording;
}

void frame_serial_submitted(frame_serial* serials, uint32_t slot)
{
	if(slot >= FRAME_SERIAL_SLOTS)
		return;
	serials->slot_serial[slot] = serials->recording;
	serials->submitted = serials->recording;
}

/** Nothing submitted is pending: the serials without GPU work are finished too. */
static void complete_without_work(frame_serial* serials)
{
	if(serials->completed < serials->submitted)
		return;
	// The open frame may still submit: only the serials before it / la frame ouverte peut encore soumettre
	const uint64_t limit = serials->open ? (serials->recording - 1u) : serials->recording;
	if(serials->completed < limit)
		serials->completed = limit;
}

void frame_serial_fences(frame_serial* serials, uint32_t signalled_mask)
{
	uint32_t slot = 0;
	for(slot = 0; slot < FRAME_SERIAL_SLOTS; slot++)
	{
		if(0u != (signalled_mask & (1u << slot)) && serials->completed < serials->slot_serial[slot])
			serials->completed = serials->slot_serial[slot];
	}
	complete_without_work(serials);
}

void frame_serial_device_idle(frame_serial* serials)
{
	if(serials->completed < serials->submitted)
		serials->completed = serials->submitted;
	complete_without_work(serials);
}

void frame_serial_end(frame_serial* serials)
{
	serials->open = 0u;
}

uint64_t frame_serial_destroy_serial(const frame_serial* serials)
{
	return serials->recording;
}
