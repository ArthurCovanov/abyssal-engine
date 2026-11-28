/**
 * @file    allocator.h
 * @brief   INTERNAL: the single host allocation point of the engine (hook +
 *          default allocator + accounting).
 *
 * @details engine_memory binds the host allocator of
 *          abyssal_engine_config.allocator (or the default one: C library,
 *          aligned) to the accounting of the instance. Every host allocation
 *          of the engine core goes through engine_memory_alloc /
 *          engine_memory_free, which count (memory/memory_accounting.h)
 *          then delegate to the hook. memory/allocator.c is the only file of
 *          the engine core allowed to call malloc / free (default allocator),
 *          enforced by tst/check_frame_alloc.sh. No realloc: pools grow by
 *          blocks that never move.
 *          Not on the frame path: allocations happen on the creation path
 *          only (create, create_* / destroy_*, surface events).
 *
 * @par Français
 *          Point unique d'allocation hôte du moteur : crochet de l'hôte (ou
 *          allocateur par défaut aligné) + comptabilité. Seul allocator.c
 *          appelle malloc / free.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ENGINE_ALLOCATOR_H_
#define _INC_ENGINE_ALLOCATOR_H_

#include <stddef.h>
#include <stdint.h>

#include "api/engine.h"
#include "memory/memory_accounting.h"
#include "memory/memory_infra.h"

/** Alignment of an allocation without a stricter need (malloc's). */
#define ENGINE_MEMORY_DEFAULT_ALIGNMENT _Alignof(max_align_t)

/** Host allocator of an instance and its accounting (copyable: no self pointer). */
typedef struct engine_memory
{
	abyssal_engine_allocator allocator;  /**< Resolved: both callbacks always set. */
	memory_accounting accounting;        /**< Bytes per category (HOST for this allocator). */
} engine_memory;

/**
 * @brief   Bind allocator (NULL or both callbacks NULL = default) and zero the accounting.
 *
 * @par Français
 *          Lie l'allocateur (NULL ou deux callbacks NULL = défaut) et remet
 *          la comptabilité à zéro.
 *
 * @return  RETURN_SUCCESS or INVALID_PARAMETER_EXCEPTION (only one callback set).
 */
abyssal_engine_status engine_memory_init(engine_memory* memory, const abyssal_engine_allocator* allocator);

/**
 * @brief   Allocate size bytes aligned on alignment (power of two), counted in category.
 *
 * @par Français
 *          Alloue size octets alignés, comptés dans category.
 *
 * @return  The block, or NULL when size is 0 (nothing counted), when the
 *          CONTROLLED policy refused the reservation (nothing counted but the
 *          refusal detail, memory_failure_sequence changes) or when the
 *          allocator failed (reservation cancelled, failure counted).
 */
void* engine_memory_alloc(engine_memory* memory, memory_category category, size_t size, size_t alignment);

/**
 * @brief   Release a block of engine_memory_alloc with the same category, size
 *          and alignment. NULL is a no-op. Never allocates.
 *
 * @par Français
 *          Libère un bloc avec la même catégorie, taille et alignement.
 */
void engine_memory_free(engine_memory* memory, memory_category category, void* pointer, size_t size, size_t alignment);

/**
 * @brief   FORCED allocation of the closed infrastructure list
 *          (memory/memory_infra.h): never refused by the budgets, counted in
 *          category and in its infra_current; an overrun starts an episode.
 *          Callers are whitelisted by tst/check_frame_alloc.sh.
 *
 * @par Français
 *          Allocation forcée de la liste fermée d'infrastructure : jamais
 *          refusée, toujours comptée ; appelants en liste blanche.
 *
 * @return  The block, or NULL (size 0, kind outside the list, allocator failure).
 */
void* engine_memory_alloc_infra(engine_memory* memory, memory_category category, size_t size, size_t alignment,
                                engine_infra_kind kind);

/** Release a block of engine_memory_alloc_infra (same category, size, alignment). NULL is a no-op. */
void engine_memory_free_infra(engine_memory* memory, memory_category category, void* pointer, size_t size, size_t alignment);

/**
 * @brief   Count bytes the engine does not allocate itself but must budget
 *          as infrastructure (the swapchain images the presentation engine
 *          owns: ESTIMATED size). Forced like engine_memory_alloc_infra; no
 *          allocator call, so it is safe on the frame path (swapchain
 *          recreation). Callers whitelisted by tst/check_frame_alloc.sh.
 *
 * @par Français
 *          Compte des octets d'infrastructure que le moteur n'alloue pas
 *          lui-même (images swapchain estimées) ; sans allocation.
 *
 * @return  1 when counted, 0 when kind is outside the closed list.
 */
int engine_memory_account_infra(engine_memory* memory, memory_category category, uint64_t bytes, engine_infra_kind kind);

/** Undo engine_memory_account_infra (same category and bytes). */
void engine_memory_unaccount_infra(engine_memory* memory, memory_category category, uint64_t bytes);

#endif /* _INC_ENGINE_ALLOCATOR_H_ */
