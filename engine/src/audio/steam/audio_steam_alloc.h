/**
 * @file    audio_steam_alloc.h
 * @brief   INTERNAL: allocator bridge of the optional Steam Audio backend
 *          (Mission 0011 stage 2, audit exceptions X6 and X8).
 *
 * @details Steam Audio's IPLAllocateFunction / IPLFreeFunction carry no user
 *          pointer, so the two trampolines handed to iplContextCreate reach
 *          their engine through ONE process-wide slot (X6): exactly one
 *          spatial context per process. The owner thread claims the slot
 *          (compare-exchange), carves an immutable descriptor at the head of
 *          one budget-admitted AUDIO block (the arena, allocated by the owner
 *          with engine_memory_alloc before the SDK is entered), then
 *          release-publishes it. The trampolines acquire-load it and:
 *            - allocate from a monotonic bump cursor (relaxed CAS, never
 *              rewound, no lock, honours alignments 1..4096 from the actual
 *              address, size 0 = one byte, distinct and writable);
 *            - when the arena cannot serve a request (full, alignment above
 *              4096 or not a power of two), SPILL to plain malloc with a
 *              header (X8, the only malloc / free of this bridge, in
 *              spill_system_alloc / spill_system_free), charged to a lock-free
 *              ledger and latching the generation's sticky overflow flag;
 *            - never return NULL: a failed spill malloc, an unrepresentable
 *              size or alignment writes one fixed line to stderr (low level
 *              write, no stdio, no allocation) and aborts the process.
 *          A free inside the arena only counts; a spill free checks magic and
 *          generation, uncharges once and frees the original base. A free
 *          that matches neither, or arrives while no descriptor is published,
 *          is a diagnostic lifetime fault: counted, never a guessed free.
 *          The admit / in-flight gate (one 32-bit atomic: closed bit + count,
 *          entry and count in one fetch_add) lets the owner cut admission,
 *          drain admitted SDK calls to zero, then unpublish, free the arena
 *          and release the slot. A failed drain pins the generation (slot
 *          kept claimed, arena kept: later opens see the slot busy).
 *          The spill ledger tags current and peak with a 24-bit epoch so a
 *          peak reset (owner, any time) linearises against concurrent spills:
 *          a delayed update of an older epoch never resurrects a retired peak,
 *          a post-cut high is never lost.
 *          No engine pointer, no engine allocation, no log and no policy
 *          callback is reachable from the trampolines.
 *
 * @par Français
 *          Pont d'allocation de Steam Audio : un emplacement par processus
 *          (X6), arène AUDIO à curseur monotone, débordement malloc compté
 *          (X8), jamais NULL (abandon du processus sur un vrai manque de
 *          mémoire), porte d'admission et registre sans verrou.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_AUDIO_STEAM_ALLOC_H_
#define _INC_AUDIO_STEAM_ALLOC_H_

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

/** Highest alignment the arena serves (larger alignments spill). */
#define STEAM_ALLOC_MAX_ARENA_ALIGNMENT 4096u

/** Alignment of the arena block requested from the engine allocator. */
#define STEAM_ALLOC_BLOCK_ALIGNMENT 64u

/** Fixed fatal diagnostic line (no formatter, written with a raw write to fd 2). */
#define STEAM_ALLOC_FATAL_LINE "Steam Audio spill allocation failed.\n"

/** Bits of the epoch-tagged ledger words: low 40 bits = bytes, high 24 bits = epoch. */
#define STEAM_LEDGER_BYTE_BITS 40u
#define STEAM_LEDGER_BYTE_MASK ((((uint64_t)1) << STEAM_LEDGER_BYTE_BITS) - 1u)

/** Lock-free spill ledger of one generation (charged sizes include header, padding and the minimum byte). */
typedef struct steam_spill_ledger
{
	atomic_uint_least64_t current;     /**< epoch << 40 | live charged bytes. */
	atomic_uint_least64_t peak;        /**< epoch << 40 | highest current of that epoch. */
	atomic_uint_least64_t total;       /**< Cumulative charged bytes. */
	atomic_uint_least64_t allocations; /**< Successful spills. */
	atomic_uint_least64_t frees;       /**< Spill frees. */
	atomic_uint_least64_t failures;    /**< Failed spill mallocs (counted immediately before the abort). */
	atomic_uint_least32_t overflow;    /**< Sticky: 1 once a spill was charged (release after the charge). */
	uint32_t reserved;
} steam_spill_ledger;

/** Arena descriptor: head of the AUDIO block, immutable once published (except its atomics). */
typedef struct steam_arena
{
	uint32_t magic;                    /**< STEAM_ARENA_MAGIC while valid. */
	uint32_t generation;               /**< Process-unique, never 0. */
	unsigned char* base;               /**< First usable byte (after this header). */
	size_t usable;                     /**< Bytes from base. */
	void* block;                       /**< The engine allocation holding this arena (freed by the owner). */
	size_t block_size;                 /**< Its size (the full backing reservation, counted once in AUDIO). */
	atomic_size_t cursor;              /**< Bump offset from base (monotonic). */
	atomic_uint_least64_t arena_allocations; /**< Requests served by the arena. */
	atomic_uint_least64_t arena_frees;       /**< Frees of arena pointers (no reuse). */
	atomic_uint_least64_t faults;      /**< Invalid frees seen while published (header or ownership mismatch). */
	atomic_uint_least32_t gate;        /**< STEAM_GATE_CLOSED | admitted calls in flight. */
	uint32_t reserved;
	steam_spill_ledger spill;
} steam_arena;

/** steam_arena.magic ("SARN"). */
#define STEAM_ARENA_MAGIC 0x4E524153u
/** Closed bit of steam_arena.gate. */
#define STEAM_GATE_CLOSED 0x80000000u

/** Result of steam_alloc_claim. */
typedef enum steam_claim_result
{
	STEAM_CLAIM_OK = 0,   /**< This owner holds the process slot. */
	STEAM_CLAIM_BUSY      /**< Another owner (or a pinned generation) holds it: SPATIAL_CONTEXT_BUSY. */
} steam_claim_result;

/** Snapshot of a ledger (owner side; counters are individually atomic, not a coherent snapshot). */
typedef struct steam_spill_sample
{
	uint64_t current;
	uint64_t peak;
	uint64_t total;
	uint64_t allocations;
	uint64_t frees;
	uint64_t failures;
	uint32_t overflow;
	uint32_t epoch;
} steam_spill_sample;

/* ------------------------------------------------------------------ */
/* Owner thread                                                        */
/* ------------------------------------------------------------------ */

/** @brief Claim the process-wide slot (compare-exchange, no wait). @return STEAM_CLAIM_OK or STEAM_CLAIM_BUSY. */
steam_claim_result steam_alloc_claim(void);

/** @brief 1 while some owner (or a pinned generation) holds the process slot (acquire). */
int steam_alloc_claimed(void);

/** @brief Release a claimed slot that has nothing published (failed open before publish, or after unpublish). */
void steam_alloc_release_claim(void);

/** @brief Bytes of the engine block for an arena of usable bytes (header and base padding included). */
size_t steam_alloc_block_size(size_t usable);

/**
 * @brief   Carve an arena at the head of block (owner, slot claimed, nothing
 *          published): descriptor, new generation, zeroed counters. Not yet
 *          visible to the trampolines.
 * @param   block       Engine AUDIO allocation (STEAM_ALLOC_BLOCK_ALIGNMENT aligned).
 * @param   block_size  steam_alloc_block_size(usable) or more.
 * @return  The arena (inside block).
 */
steam_arena* steam_alloc_init(void* block, size_t block_size);

/** @brief Release-publish arena: the trampolines start serving it. */
void steam_alloc_publish(steam_arena* arena);

/** @brief Unpublish (release store of NULL). Only after a successful drain and the last SDK release. */
void steam_alloc_unpublish(void);

/** @brief The published arena (acquire), NULL when none. */
steam_arena* steam_alloc_published(void);

/** @brief Close admission of arena's gate (idempotent). */
void steam_alloc_close_admission(steam_arena* arena);

/** @brief Admitted calls still in flight (acquire). */
uint32_t steam_alloc_in_flight(const steam_arena* arena);

/**
 * @brief   Close admission, then poll (bounded, no sleep) until no admitted
 *          call is in flight. Nothing is unpublished or freed here.
 * @param   arena  Published arena of this owner.
 * @param   polls  Upper bound of in-flight polls (engine_tuning).
 * @return  1 drained (the caller may release SDK objects, then call
 *          steam_alloc_retire); 0 not drained: the generation must stay pinned
 *          (descriptor published, arena kept, slot claimed). Retry later.
 */
int steam_alloc_drain(steam_arena* arena, uint32_t polls);

/**
 * @brief   After a successful drain and the last SDK release: unpublish the
 *          descriptor and release the slot. The caller frees arena->block
 *          AFTER this call (no trampoline can reach it any more).
 */
void steam_alloc_retire(steam_arena* arena);

/** @brief Sample the ledger of arena (owner; relaxed counters, acquire overflow flag). */
void steam_alloc_sample(const steam_arena* arena, steam_spill_sample* out);

/**
 * @brief   Cut a new spill peak epoch (owner, any state, no wait): the peak is
 *          seeded with the live charge at the cut; concurrent spills linearise
 *          on one side of it.
 */
void steam_alloc_reset_peak(steam_arena* arena);

/** @brief Unpublished-descriptor frees seen by the trampoline since process start (diagnostic). */
uint64_t steam_alloc_unpublished_faults(void);

/* ------------------------------------------------------------------ */
/* Any thread                                                           */
/* ------------------------------------------------------------------ */

/**
 * @brief   Gate entry shared by steam_alloc_admit and the render hook: entry and
 *          count in ONE fetch_add, undone at once when admission is closed.
 * @return  1 admitted, 0 closed.
 */
static inline int steam_alloc_gate_enter(atomic_uint_least32_t* gate)
{
	const uint_least32_t before = atomic_fetch_add_explicit(gate, 1u, memory_order_acquire);
	if(0u != (before & STEAM_GATE_CLOSED))
	{
		atomic_fetch_sub_explicit(gate, 1u, memory_order_release);
		return 0;
	}
	return 1;
}

/** @brief Gate exit (release: every use of generation storage happens before). */
static inline void steam_alloc_gate_leave(atomic_uint_least32_t* gate)
{
	atomic_fetch_sub_explicit(gate, 1u, memory_order_release);
}

/**
 * @brief   Admit one call into arena's generation: entry and count in one
 *          atomic step. @return 1 admitted (call steam_alloc_leave when done),
 *          0 admission closed.
 */
int steam_alloc_admit(steam_arena* arena);

/** @brief End of an admitted call (release). */
void steam_alloc_leave(steam_arena* arena);

/** @brief SDK allocate trampoline (IPLAllocateFunction shape): never NULL, may abort on real OOM. */
void* steam_alloc_allocate(size_t size, size_t alignment);

/** @brief SDK free trampoline (IPLFreeFunction shape). NULL is a no-op. */
void steam_alloc_free(void* pointer);

#endif /* _INC_AUDIO_STEAM_ALLOC_H_ */
