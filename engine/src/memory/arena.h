/**
 * @file    arena.h
 * @brief   INTERNAL: linear arena carving the host-provided engine block.
 *
 * @details The same carving code runs twice: once with base == NULL to
 *          measure (abyssal_engine_query_memory) and once on the real block
 *          (abyssal_engine_create). Sizes and offsets therefore cannot
 *          diverge. Never frees, never calls malloc.
 *
 * @par Français
 *          Arène linéaire qui découpe le bloc fourni par l'hôte. Le même
 *          code mesure (base NULL) puis découpe : les tailles ne peuvent pas
 *          diverger. Aucun malloc.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ABYSSAL_ENGINE_ARENA_H_
#define _INC_ABYSSAL_ENGINE_ARENA_H_

#include <stddef.h>

typedef struct engine_arena
{
	unsigned char* base;  /**< NULL = measuring pass. */
	size_t size;          /**< Usable bytes (ignored when measuring). */
	size_t offset;        /**< Bytes used so far (always advances). */
	int overflow;         /**< 1 once a push did not fit in size. */
} engine_arena;

/** Start a pass. base == NULL: measure only (every push returns NULL). */
void engine_arena_init(engine_arena* arena, void* base, size_t size);

/**
 * Reserve size bytes aligned on alignment (power of two, <= the block
 * alignment). Returns a zeroed pointer inside the block, or NULL when
 * measuring or when the block is too small (overflow set).
 */
void* engine_arena_push(engine_arena* arena, size_t size, size_t alignment);

/** Bytes used, rounded up to alignment (the block size to request). */
size_t engine_arena_used(const engine_arena* arena, size_t alignment);

#endif /* _INC_ABYSSAL_ENGINE_ARENA_H_ */
