/**
 * @file    buffer_description.h
 * @brief   INTERNAL: pure checks of buffer descriptions, updates and index
 *          types (no Vulkan, no allocation).
 *
 * @details Rules of api/engine.h (abyssal_engine_buffer_desc,
 *          abyssal_engine_update_buffer, abyssal_engine_index_type). The size
 *          bound is an overflow guard (copies of a DYNAMIC buffer, alignment
 *          padding), not a capacity: no buffer comes near it.
 *
 * @par Français
 *          Contrôles purs des descriptions de buffers, des mises à jour et
 *          des types d'index.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_BUFFER_DESCRIPTION_H_
#define _INC_BUFFER_DESCRIPTION_H_

#include <stdint.h>

#include "api/engine.h"

/** Largest accepted buffer size (overflow guard of the size arithmetic, 2^56 - 1 bytes). */
#define BUFFER_DESC_SIZE_LIMIT (UINT64_MAX >> 8)

/**
 * @brief   Check a buffer description.
 *
 * @return  RETURN_SUCCESS, NULL_POINTER_EXCEPTION (desc NULL) or
 *          GRAPHICS_BUFFER_EXCEPTION (size 0 or above BUFFER_DESC_SIZE_LIMIT,
 *          usage 0 or with unknown bits, unknown update rate).
 */
abyssal_engine_status buffer_desc_validate(const abyssal_engine_buffer_desc* desc);

/** 1 when [offset, offset + size) is a non-empty range inside a buffer of buffer_size bytes. */
int buffer_range_valid(uint64_t buffer_size, uint64_t offset, uint64_t size);

/** Bytes of one index of type (2 or 4), 0 for an unknown type. */
uint32_t buffer_index_size(abyssal_engine_index_type type);

#endif /* _INC_BUFFER_DESCRIPTION_H_ */
