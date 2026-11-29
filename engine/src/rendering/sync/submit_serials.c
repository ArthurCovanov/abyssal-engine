/**
 * @file    submit_serials.c
 * @brief   Serials of the renderer queue submits (see submit_serials.h).
 *
 * @par Français
 *          Numéros de série des soumissions du renderer.
 *
 * @note    Abyssal Engine
 */

#include <string.h>

#include "rendering/sync/submit_serials.h"

void submit_serials_init(submit_serials* serials)
{
	memset(serials, 0, sizeof(*serials));
}

uint64_t submit_serials_submit(submit_serials* serials, uint32_t slot)
{
	if(slot >= SUBMIT_SERIALS_SLOTS)
		return 0;
	serials->submitted++;
	serials->slot[slot] = serials->submitted;
	return serials->submitted;
}

void submit_serials_slot_signalled(submit_serials* serials, uint32_t slot)
{
	if(slot < SUBMIT_SERIALS_SLOTS && serials->completed < serials->slot[slot])
		serials->completed = serials->slot[slot];
}

void submit_serials_device_idle(submit_serials* serials)
{
	serials->completed = serials->submitted;
}

int submit_serials_is_complete(const submit_serials* serials, uint64_t serial)
{
	return serial <= serials->completed;
}

uint32_t submit_serials_image_wait(const submit_serials* serials, uint64_t image_serial)
{
	uint32_t slot = 0;
	if(submit_serials_is_complete(serials, image_serial))
		return SUBMIT_SERIALS_NO_WAIT;
	for(slot = 0; slot < SUBMIT_SERIALS_SLOTS; slot++)
	{
		// Still the last submit of its slot: that fence signals it / encore la dernière soumission du créneau
		if(serials->slot[slot] == image_serial)
			return slot;
	}
	// Superseded on its slot: the slot fence was waited before the reuse / remplacée : fence déjà attendue
	return SUBMIT_SERIALS_NO_WAIT;
}

uint32_t submit_serials_pending(const submit_serials* serials)
{
	uint32_t slot = 0;
	uint32_t pending = 0;
	for(slot = 0; slot < SUBMIT_SERIALS_SLOTS; slot++)
		pending += (uint32_t)(serials->slot[slot] > serials->completed);
	return pending;
}
