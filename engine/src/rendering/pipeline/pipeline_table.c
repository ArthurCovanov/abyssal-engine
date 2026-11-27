/**
 * @file    pipeline_table.c
 * @brief   Fixed-capacity table of graphics pipeline descriptions (pure).
 *
 * @details No allocation, no IO, no Vulkan: slots and their storage are
 *          carved in the engine block; checked by tst/check_frame_alloc.sh.
 *
 * @par Français
 *          Table de descriptions de pipelines graphiques, sans allocation.
 *
 * @note    Abyssal Engine
 */

#include <string.h>

#include "memory/arena.h"
#include "rendering/description/graphics_pipeline_description.h"
#include "rendering/pipeline/pipeline_table.h"

/** Handle id = generation (high 16 bits) | slot index (low 16 bits, >= 1: id 0 never valid). */
#define PIPELINE_HANDLE_SLOT_MASK 0xFFFFu
#define PIPELINE_HANDLE_GENERATION_SHIFT 16u

_Static_assert(ABYSSAL_ENGINE_MAX_GRAPHICS_PIPELINES < PIPELINE_HANDLE_SLOT_MASK, "slot indices fit the low 16 bits of a handle");

abyssal_engine_status pipeline_table_add(pipeline_table* table, const abyssal_engine_graphics_pipeline_desc* desc, uint32_t* slot)
{
	const size_t size = graphics_pipeline_desc_copy_size(desc);
	uint32_t i = 0;
	for(i = PIPELINE_TABLE_FRAME_SLOT + 1u; i < table->count; i++)
	{
		pipeline_slot* candidate = &(table->slots[i]);
		if(candidate->live || candidate->retired)
			continue;
		// Every run-time slot has the same storage: a description that does not fit one fits none
		// Tous les emplacements ont le même stockage : une description trop grande n'entre nulle part
		if(0 == size || size > candidate->storage_size)
			return GRAPHICS_PIPELINE_CAPACITY_EXCEPTION;
		engine_arena arena;
		engine_arena_init(&arena, candidate->storage, candidate->storage_size);
		candidate->desc = graphics_pipeline_desc_copy(&arena, desc);
		candidate->live = 1;
		*slot = i;
		return RETURN_SUCCESS;
	}
	return GRAPHICS_PIPELINE_CAPACITY_EXCEPTION;
}

void pipeline_table_rollback(pipeline_table* table, uint32_t slot)
{
	pipeline_slot* entry = &(table->slots[slot]);
	memset(&(entry->desc), 0, sizeof(entry->desc));
	entry->live = 0;
}

void pipeline_table_remove(pipeline_table* table, uint32_t slot)
{
	pipeline_slot* entry = &(table->slots[slot]);
	pipeline_table_rollback(table, slot);
	// A wrapped generation would make an old handle valid again: retire the slot
	// Une génération qui reboucle rendrait une ancienne poignée valide : emplacement retiré
	if(UINT16_MAX == entry->generation)
		entry->retired = 1;
	else
		entry->generation++;
}

abyssal_engine_graphics_pipeline pipeline_table_handle(const pipeline_table* table, uint32_t slot)
{
	abyssal_engine_graphics_pipeline handle;
	handle.id = ((uint32_t)table->slots[slot].generation << PIPELINE_HANDLE_GENERATION_SHIFT) | slot;
	return handle;
}

int pipeline_table_find(const pipeline_table* table, abyssal_engine_graphics_pipeline handle, uint32_t* slot)
{
	const uint32_t index = handle.id & PIPELINE_HANDLE_SLOT_MASK;
	if(PIPELINE_TABLE_FRAME_SLOT == index || index >= table->count)
		return 0;
	const pipeline_slot* entry = &(table->slots[index]);
	if(!entry->live || (handle.id >> PIPELINE_HANDLE_GENERATION_SHIFT) != (uint32_t)entry->generation)
		return 0;
	*slot = index;
	return 1;
}
