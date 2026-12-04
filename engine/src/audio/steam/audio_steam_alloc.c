/**
 * @file    audio_steam_alloc.c
 * @brief   Allocator bridge of the optional Steam Audio backend (see
 *          audio_steam_alloc.h): process slot X6, bump arena, counted spill
 *          X8, admit / in-flight gate, epoch-tagged spill ledger.
 *
 * @details SDK-free: compiled into every engine build and unit-tested without
 *          Steam Audio (tst/070_test_steam_alloc.c, including its committed
 *          negative-control mutants selected by STEAM_ALLOC_TEST_MUTANT).
 *          Audit: docs/audit-globals-and-jumps.md rows X6 (g_steam_slot, the
 *          only mutable file-scope state) and X8 (malloc only in
 *          spill_system_alloc, free only in spill_system_free; checked by
 *          tst/check_frame_alloc.sh).
 *
 * @par Français
 *          Pont d'allocation Steam Audio : emplacement unique par processus,
 *          arène à curseur monotone, débordement malloc compté, jamais NULL.
 *
 * @note    Abyssal Engine
 */

#include <stdalign.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif

#include "audio/steam/audio_steam_alloc.h"

/* Test-only negative controls (tst/070_test_steam_alloc.c builds one executable per value; production: 0). */
#ifndef STEAM_ALLOC_TEST_MUTANT
#define STEAM_ALLOC_TEST_MUTANT 0
#endif
#define MUTANT_ZERO_SIZE 1    /* size 0 served as 0 bytes: simultaneous zero-size requests alias */
#define MUTANT_PADDING 2      /* padding from the arena offset instead of the actual address */
#define MUTANT_OWNERSHIP 3    /* spill free ignores the generation */
#define MUTANT_PEAK_EPOCH 4   /* peak update ignores the epoch (a delayed update resurrects a retired peak) */
#define MUTANT_GATE 5         /* admission does not look at the closed bit */
#define MUTANT_EARLY_UNPUBLISH 6  /* drain unpublishes the descriptor before admitted calls left */
#define MUTANT_PREMATURE_RETIRE 7 /* drain reports success without waiting for admitted calls */
#ifndef STEAM_ALLOC_TEST_PAUSE
#define STEAM_ALLOC_TEST_PAUSE() ((void)0)
#endif

_Static_assert(ATOMIC_POINTER_LOCK_FREE == 2, "pointer atomics must be lock-free (SDK threads, render path)");
_Static_assert(ATOMIC_LLONG_LOCK_FREE == 2 && sizeof(uint_least64_t) == sizeof(unsigned long long),
               "64-bit atomics must be lock-free");
_Static_assert(ATOMIC_INT_LOCK_FREE == 2 && sizeof(uint_least32_t) == sizeof(unsigned int), "32-bit atomics must be lock-free");
_Static_assert(sizeof(size_t) == sizeof(unsigned long long) || sizeof(size_t) == sizeof(unsigned int),
               "size_t atomics map to a lock-free width");

/** Header written immediately before every spill pointer. */
typedef struct steam_spill_header
{
	uint64_t magic;       /**< STEAM_SPILL_MAGIC while live. */
	uint32_t generation;  /**< Arena generation that charged it. */
	uint32_t reserved;
	void* raw;            /**< Pointer returned by malloc (the only thing ever freed). */
	uint64_t charged;     /**< Exact bytes asked from the system (header, padding, minimum byte included). */
} steam_spill_header;

#define STEAM_SPILL_MAGIC 0x4C4C495053414153ull /* "SASPILL" */

/**
 * X6 (docs/audit-globals-and-jumps.md): the SDK callbacks carry no user
 * pointer, so the one spatial context of the process is reached through this
 * slot. Written only by the owner thread of the claiming engine (claim,
 * publish, unpublish, release); read by the trampolines on any thread.
 */
typedef struct steam_process_slot
{
	_Atomic(steam_arena*) published;          /**< Descriptor served by the trampolines (NULL = none). */
	atomic_uint_least32_t claimed;            /**< 1 = an owner holds the slot (or a pinned generation). */
	atomic_uint_least32_t next_generation;    /**< Last generation handed out. */
	atomic_uint_least64_t unpublished_faults; /**< Frees that arrived with no published descriptor. */
} steam_process_slot;

static steam_process_slot g_steam_slot; /* X6: zero-initialised static storage */

/* ------------------------------------------------------------------ */
/* Fatal path and the two system primitives (X8)                       */
/* ------------------------------------------------------------------ */

/** One fixed line on fd 2 (no formatter, no stdio, no allocation), then abort: never a NULL for the SDK. */
static void spill_fatal(void)
{
	static const char line[] = STEAM_ALLOC_FATAL_LINE;
#if defined(_WIN32)
	(void)!_write(2, line, (unsigned int)(sizeof(line) - 1u));
#else
	(void)!write(2, line, sizeof(line) - 1u);
#endif
	abort();
}

/** X8: the only malloc of the bridge. */
static void* spill_system_alloc(size_t bytes)
{
	return malloc(bytes);
}

/** X8: the only free of the bridge (always the original base of a spill block). */
static void spill_system_free(void* raw)
{
	free(raw);
}

/* ------------------------------------------------------------------ */
/* Ledger                                                               */
/* ------------------------------------------------------------------ */

static uint32_t epoch_of(uint64_t word)
{
	return (uint32_t)(word >> STEAM_LEDGER_BYTE_BITS);
}

/** 1 when epoch a is newer than b (24-bit wrap-around). */
static int epoch_newer(uint32_t a, uint32_t b)
{
	const uint32_t diff = (a - b) & 0xFFFFFFu;
	return 0u != diff && diff < 0x800000u;
}

/** CAS-max of the peak with a post-add current word (same-epoch values only, see the header). */
static void peak_update(steam_spill_ledger* ledger, uint64_t post)
{
	uint64_t seen = atomic_load_explicit(&(ledger->peak), memory_order_relaxed);
	for(;;)
	{
		const uint32_t seen_epoch = epoch_of(seen);
		const uint32_t post_epoch = epoch_of(post);
		if(MUTANT_PEAK_EPOCH != STEAM_ALLOC_TEST_MUTANT && epoch_newer(seen_epoch, post_epoch))
			return; // our add linearised before the cut: the cut's seed already covers it if still live
		if(seen_epoch == post_epoch && (seen & STEAM_LEDGER_BYTE_MASK) >= (post & STEAM_LEDGER_BYTE_MASK))
			return;
		uint64_t desired = post;
		if(MUTANT_PEAK_EPOCH == STEAM_ALLOC_TEST_MUTANT)
			desired = (seen & ~STEAM_LEDGER_BYTE_MASK) | (post & STEAM_LEDGER_BYTE_MASK);
		if(atomic_compare_exchange_weak_explicit(&(ledger->peak), &seen, desired, memory_order_relaxed,
		                                         memory_order_relaxed))
			return;
	}
}

static void ledger_charge(steam_spill_ledger* ledger, uint64_t bytes)
{
	const uint64_t post = atomic_fetch_add_explicit(&(ledger->current), bytes, memory_order_relaxed) + bytes;
	if((post & STEAM_LEDGER_BYTE_MASK) < bytes)
		spill_fatal(); // the byte field would carry into the epoch: unrepresentable charge
	STEAM_ALLOC_TEST_PAUSE(); // test seam: park a charge between its add and its peak update (no-op in production)
	atomic_fetch_add_explicit(&(ledger->total), bytes, memory_order_relaxed);
	atomic_fetch_add_explicit(&(ledger->allocations), 1u, memory_order_relaxed);
	peak_update(ledger, post);
	// Sticky AFTER the charge (release): an acquire reader that sees it also sees the charge
	atomic_store_explicit(&(ledger->overflow), 1u, memory_order_release);
}

static void ledger_uncharge(steam_spill_ledger* ledger, uint64_t bytes)
{
	atomic_fetch_sub_explicit(&(ledger->current), bytes, memory_order_relaxed);
	atomic_fetch_add_explicit(&(ledger->frees), 1u, memory_order_relaxed);
}

/* ------------------------------------------------------------------ */
/* Owner side                                                           */
/* ------------------------------------------------------------------ */

steam_claim_result steam_alloc_claim(void)
{
	uint_least32_t expected = 0u;
	if(atomic_compare_exchange_strong_explicit(&(g_steam_slot.claimed), &expected, 1u, memory_order_acq_rel,
	                                           memory_order_acquire))
		return STEAM_CLAIM_OK;
	return STEAM_CLAIM_BUSY;
}

void steam_alloc_release_claim(void)
{
	atomic_store_explicit(&(g_steam_slot.claimed), 0u, memory_order_release);
}

/** Header bytes before the usable base, rounded so the base keeps the block alignment. */
static size_t header_bytes(void)
{
	return (sizeof(steam_arena) + (STEAM_ALLOC_BLOCK_ALIGNMENT - 1u)) & ~(size_t)(STEAM_ALLOC_BLOCK_ALIGNMENT - 1u);
}

size_t steam_alloc_block_size(size_t usable)
{
	const size_t head = header_bytes();
	if(usable > SIZE_MAX - head)
		return 0u;
	return head + usable;
}

steam_arena* steam_alloc_init(void* block, size_t block_size)
{
	steam_arena* arena = (steam_arena*)block;
	const size_t head = header_bytes();
	memset(arena, 0, sizeof(*arena));
	uint_least32_t generation = atomic_fetch_add_explicit(&(g_steam_slot.next_generation), 1u, memory_order_relaxed) + 1u;
	if(0u == generation) // never 0 (0 = no generation)
		generation = atomic_fetch_add_explicit(&(g_steam_slot.next_generation), 1u, memory_order_relaxed) + 1u;
	arena->magic = STEAM_ARENA_MAGIC;
	arena->generation = (uint32_t)generation;
	arena->base = (unsigned char*)block + head;
	arena->usable = (block_size > head) ? block_size - head : 0u;
	arena->block = block;
	arena->block_size = block_size;
	atomic_init(&(arena->cursor), 0u);
	atomic_init(&(arena->arena_allocations), 0u);
	atomic_init(&(arena->arena_frees), 0u);
	atomic_init(&(arena->faults), 0u);
	atomic_init(&(arena->gate), 0u);
	atomic_init(&(arena->spill.current), 0u);
	atomic_init(&(arena->spill.peak), 0u);
	atomic_init(&(arena->spill.total), 0u);
	atomic_init(&(arena->spill.allocations), 0u);
	atomic_init(&(arena->spill.frees), 0u);
	atomic_init(&(arena->spill.failures), 0u);
	atomic_init(&(arena->spill.overflow), 0u);
	return arena;
}

void steam_alloc_publish(steam_arena* arena)
{
	atomic_store_explicit(&(g_steam_slot.published), arena, memory_order_release);
}

void steam_alloc_unpublish(void)
{
	atomic_store_explicit(&(g_steam_slot.published), (steam_arena*)NULL, memory_order_release);
}

steam_arena* steam_alloc_published(void)
{
	return atomic_load_explicit(&(g_steam_slot.published), memory_order_acquire);
}

void steam_alloc_close_admission(steam_arena* arena)
{
	atomic_fetch_or_explicit(&(arena->gate), STEAM_GATE_CLOSED, memory_order_acq_rel);
}

uint32_t steam_alloc_in_flight(const steam_arena* arena)
{
	return (uint32_t)(atomic_load_explicit(&(arena->gate), memory_order_acquire) & ~(uint_least32_t)STEAM_GATE_CLOSED);
}

int steam_alloc_drain(steam_arena* arena, uint32_t polls)
{
	uint32_t i = 0;
	steam_alloc_close_admission(arena);
	if(MUTANT_EARLY_UNPUBLISH == STEAM_ALLOC_TEST_MUTANT)
		steam_alloc_unpublish();
	if(MUTANT_PREMATURE_RETIRE == STEAM_ALLOC_TEST_MUTANT)
		return 1;
	for(i = 0; i <= polls; i++)
	{
		if(0u == steam_alloc_in_flight(arena))
			return 1;
	}
	return 0;
}

void steam_alloc_retire(steam_arena* arena)
{
	(void)arena;
	steam_alloc_unpublish();
	steam_alloc_release_claim();
}

void steam_alloc_sample(const steam_arena* arena, steam_spill_sample* out)
{
	const steam_spill_ledger* ledger = &(arena->spill);
	const uint32_t overflow = (uint32_t)atomic_load_explicit(&(ledger->overflow), memory_order_acquire);
	const uint64_t current = atomic_load_explicit(&(ledger->current), memory_order_relaxed);
	const uint64_t peak = atomic_load_explicit(&(ledger->peak), memory_order_relaxed);
	memset(out, 0, sizeof(*out));
	out->overflow = overflow;
	out->epoch = epoch_of(current);
	out->current = current & STEAM_LEDGER_BYTE_MASK;
	out->peak = (epoch_of(peak) == out->epoch) ? (peak & STEAM_LEDGER_BYTE_MASK) : 0u;
	if(out->peak < out->current)
		out->peak = out->current; // an update not yet applied: the peak is at least the live charge
	out->total = atomic_load_explicit(&(ledger->total), memory_order_relaxed);
	out->allocations = atomic_load_explicit(&(ledger->allocations), memory_order_relaxed);
	out->frees = atomic_load_explicit(&(ledger->frees), memory_order_relaxed);
	out->failures = atomic_load_explicit(&(ledger->failures), memory_order_relaxed);
}

void steam_alloc_reset_peak(steam_arena* arena)
{
	steam_spill_ledger* ledger = &(arena->spill);
	// The cut: one RMW on current moves it to the next epoch; every add is on one side of it
	const uint64_t cut = atomic_fetch_add_explicit(&(ledger->current), ((uint64_t)1) << STEAM_LEDGER_BYTE_BITS,
	                                               memory_order_relaxed)
	                     + (((uint64_t)1) << STEAM_LEDGER_BYTE_BITS);
	uint64_t seen = atomic_load_explicit(&(ledger->peak), memory_order_relaxed);
	for(;;)
	{
		// A post-cut spill may already have raised the new epoch's peak: keep the higher value
		if(epoch_of(seen) == epoch_of(cut) && (seen & STEAM_LEDGER_BYTE_MASK) >= (cut & STEAM_LEDGER_BYTE_MASK))
			return;
		if(atomic_compare_exchange_weak_explicit(&(ledger->peak), &seen, cut, memory_order_relaxed, memory_order_relaxed))
			return;
	}
}

uint64_t steam_alloc_unpublished_faults(void)
{
	return atomic_load_explicit(&(g_steam_slot.unpublished_faults), memory_order_relaxed);
}

/* ------------------------------------------------------------------ */
/* Gate                                                                 */
/* ------------------------------------------------------------------ */

int steam_alloc_admit(steam_arena* arena)
{
	const uint_least32_t before = atomic_fetch_add_explicit(&(arena->gate), 1u, memory_order_acquire);
	if(MUTANT_GATE != STEAM_ALLOC_TEST_MUTANT && 0u != (before & STEAM_GATE_CLOSED))
	{
		atomic_fetch_sub_explicit(&(arena->gate), 1u, memory_order_release);
		return 0;
	}
	return 1;
}

void steam_alloc_leave(steam_arena* arena)
{
	atomic_fetch_sub_explicit(&(arena->gate), 1u, memory_order_release);
}

/* ------------------------------------------------------------------ */
/* Trampolines                                                          */
/* ------------------------------------------------------------------ */

static size_t gcd_size(size_t a, size_t b)
{
	while(0u != b)
	{
		const size_t t = a % b;
		a = b;
		b = t;
	}
	return a;
}

/** Spill path (X8): checked arithmetic, header before the result, charge, never NULL. */
static void* spill(steam_arena* arena, size_t payload, size_t alignment)
{
	const size_t header_align = alignof(steam_spill_header);
	// Common multiple of the requested and header alignments (checked; remainder rounding, never bit masks)
	const size_t g = gcd_size(alignment, header_align);
	const size_t step = alignment / g;
	if(step > SIZE_MAX / header_align)
		spill_fatal();
	const size_t a = step * header_align;
	if(payload > SIZE_MAX - sizeof(steam_spill_header) || a - 1u > SIZE_MAX - sizeof(steam_spill_header) - payload)
		spill_fatal();
	const size_t total = sizeof(steam_spill_header) + (a - 1u) + payload;
	unsigned char* raw = (unsigned char*)spill_system_alloc(total);
	if(NULL == raw)
	{
		atomic_fetch_add_explicit(&(arena->spill.failures), 1u, memory_order_relaxed);
		spill_fatal();
	}
	const uintptr_t first = (uintptr_t)(raw + sizeof(steam_spill_header));
	const size_t rem = (size_t)(first % (uintptr_t)a);
	unsigned char* result = raw + sizeof(steam_spill_header) + ((0u == rem) ? 0u : a - rem);
	steam_spill_header* header = (steam_spill_header*)(void*)(result - sizeof(steam_spill_header));
	header->magic = STEAM_SPILL_MAGIC;
	header->generation = arena->generation;
	header->reserved = 0u;
	header->raw = raw;
	header->charged = (uint64_t)total;
	ledger_charge(&(arena->spill), (uint64_t)total);
	return result;
}

void* steam_alloc_allocate(size_t size, size_t alignment)
{
	steam_arena* arena = steam_alloc_published();
	if(NULL == arena)
		spill_fatal(); // no descriptor: a lifetime fault, never a NULL for the SDK
	size_t payload = (0u == size) ? 1u : size; // distinct, aligned, writable addresses for size 0
	if(MUTANT_ZERO_SIZE == STEAM_ALLOC_TEST_MUTANT)
		payload = size;
	const size_t align = (0u == alignment) ? alignof(max_align_t) : alignment;
	const int power_of_two = 0u == (align & (align - 1u));
	if(!power_of_two || align > STEAM_ALLOC_MAX_ARENA_ALIGNMENT)
		return spill(arena, payload, align);
	size_t cursor = atomic_load_explicit(&(arena->cursor), memory_order_relaxed);
	for(;;)
	{
		if(cursor > arena->usable)
			return spill(arena, payload, align);
		const uintptr_t address = (uintptr_t)(arena->base + cursor);
		size_t pad = (size_t)((align - (size_t)(address & (uintptr_t)(align - 1u))) & (align - 1u));
		if(MUTANT_PADDING == STEAM_ALLOC_TEST_MUTANT)
			pad = (align - (cursor & (align - 1u))) & (align - 1u);
		if(pad > arena->usable - cursor || payload > arena->usable - cursor - pad)
			return spill(arena, payload, align); // a full arena is a budget event, not a failure
		if(atomic_compare_exchange_weak_explicit(&(arena->cursor), &cursor, cursor + pad + payload, memory_order_relaxed,
		                                         memory_order_relaxed))
		{
			atomic_fetch_add_explicit(&(arena->arena_allocations), 1u, memory_order_relaxed);
			return arena->base + cursor + pad;
		}
	}
}

void steam_alloc_free(void* pointer)
{
	if(NULL == pointer)
		return;
	steam_arena* arena = steam_alloc_published();
	if(NULL == arena)
	{
		// Lifetime fault: never inspect a header or guess a deallocator
		atomic_fetch_add_explicit(&(g_steam_slot.unpublished_faults), 1u, memory_order_relaxed);
		return;
	}
	const uintptr_t p = (uintptr_t)pointer;
	const uintptr_t base = (uintptr_t)arena->base;
	if(p >= base && p - base < (uintptr_t)arena->usable)
	{
		atomic_fetch_add_explicit(&(arena->arena_frees), 1u, memory_order_relaxed); // never rewinds the cursor
		return;
	}
	steam_spill_header* header = (steam_spill_header*)pointer - 1;
	const int generation_ok = (MUTANT_OWNERSHIP == STEAM_ALLOC_TEST_MUTANT) || header->generation == arena->generation;
	if(STEAM_SPILL_MAGIC != header->magic || !generation_ok)
	{
		atomic_fetch_add_explicit(&(arena->faults), 1u, memory_order_relaxed);
		return;
	}
	void* raw = header->raw;
	const uint64_t charged = header->charged;
	header->magic = 0u;
	ledger_uncharge(&(arena->spill), charged);
	spill_system_free(raw);
}
