/**
 * @file    buffer_description.c
 * @brief   Pure checks of buffer descriptions, updates and index types.
 *
 * @par Français
 *          Contrôles purs des descriptions de buffers.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>

#include "rendering/description/buffer_description.h"

abyssal_engine_status buffer_desc_validate(const abyssal_engine_buffer_desc* desc)
{
	if(NULL == desc)
		return NULL_POINTER_EXCEPTION;
	if(0u == desc->size || desc->size > BUFFER_DESC_SIZE_LIMIT)
		return GRAPHICS_BUFFER_EXCEPTION;
	if(0u == desc->usage || 0u != (desc->usage & ~(uint32_t)ABYSSAL_BUFFER_USAGE_ALL))
		return GRAPHICS_BUFFER_EXCEPTION;
	if((uint32_t)desc->update_rate >= (uint32_t)ABYSSAL_UPDATE_RATE_COUNT)
		return GRAPHICS_BUFFER_EXCEPTION;
	return RETURN_SUCCESS;
}

int buffer_range_valid(uint64_t buffer_size, uint64_t offset, uint64_t size)
{
	return 0u < size && offset <= buffer_size && size <= buffer_size - offset;
}

uint32_t buffer_index_size(abyssal_engine_index_type type)
{
	switch(type)
	{
	case ABYSSAL_INDEX_TYPE_UINT16: return 2u;
	case ABYSSAL_INDEX_TYPE_UINT32: return 4u;
	default: return 0u;
	}
}
