/**
 * @file    060_test_abi_sizes.c
 * @brief   Size negotiation of the caller-owned output structs of the public
 *          API (Mission 0008, docs/engine-contract.md §8.20), headless.
 *
 * @details Links only libabyssal_engine.a (no GLFW, no window; list_gpus
 *          touches Vulkan only on its success path). Every negotiated getter
 *          (get_memory_stats, last_memory_failure, frame_begin, frame_end,
 *          frame, get_asset_stats, asset_mesh, asset_audio, list_gpus, and
 *          audio_get_stats of Mission 0009, audio_get_device_info of Mission 0010) is
 *          called on a CANARY: one allocation, the struct at the front and
 *          0xA5 bytes after it (a later stack local would prove nothing).
 *          Checked for each:
 *            - size == sizeof: the struct is written, the canary is intact;
 *            - size > sizeof: only sizeof bytes written, the tail intact;
 *            - 0, 1..3, a size inside a field, a field boundary that is not a
 *              published snapshot, half the struct: INVALID_PARAMETER_EXCEPTION
 *              and the whole buffer (struct included) unchanged;
 *            - NULL output: NULL_POINTER_EXCEPTION, or accepted with any size
 *              where NULL is legal (frame_begin info, frame_end / frame stats);
 *            - NULL engine and another thread (debug thread check): refused,
 *              prefilled buffer unchanged.
 *          Plus: the frame state after a refused size (frame_begin opens no
 *          frame, frame_end leaves it open, frame opens none), list_gpus with
 *          the caller's stride, the published-prefix rule on a synthetic
 *          snapshot table through the helper the getters use
 *          (core/engine_abi.h, white box), and the old-layout proof of
 *          060_test_abi_sizes_old.c (separate translation unit). Runs in every
 *          gate lane, UBSan and hardening included.
 *
 * @par Français
 *          Négociation de taille des structures de sortie : canari (une seule
 *          allocation, structure en tête, 0xA5 derrière) pour chaque getter :
 *          taille exacte, plus grande, invalides (0, 1..3, milieu de champ,
 *          frontière non publiée), pointeur NULL, moteur NULL, autre thread ;
 *          état de la frame après un refus, pas de list_gpus, règle du préfixe
 *          publié sur une table synthétique, preuve « ancienne disposition ».
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api/engine.h"
#include "core/engine_abi.h" /* white box: the snapshot rule shared by the getters */
#include "060_test_abi_sizes.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

#define CANARY 0xA5u
#define TAIL 64u   /**< Canary bytes after the struct (or after the bigger size). */
#define EXTRA 40u  /**< size > sizeof case: the caller struct is EXTRA bytes bigger. */

/** One allocation of total bytes, all CANARY (the caller struct is at its front). */
static unsigned char* canary_block(size_t total)
{
	unsigned char* block = (unsigned char*)malloc(total);
	if(NULL != block)
		memset(block, (int)CANARY, total);
	return block;
}

/** 1 when the n bytes at p all equal CANARY. */
static int intact(const unsigned char* p, size_t n)
{
	size_t i = 0;
	for(i = 0; i < n; i++)
	{
		if(CANARY != p[i])
			return 0;
	}
	return 1;
}

/* ------------------------------------------------------------------ */
/* Getter adaptors: (engine, out, size) -> status                      */
/* ------------------------------------------------------------------ */

typedef abyssal_engine_status (*getter_call)(abyssal_engine* engine, void* out, uint32_t size);

static abyssal_engine_status call_memory_stats(abyssal_engine* engine, void* out, uint32_t size)
{
	return abyssal_engine_get_memory_stats(engine, (abyssal_engine_memory_stats*)out, size);
}

static abyssal_engine_status call_memory_failure(abyssal_engine* engine, void* out, uint32_t size)
{
	return abyssal_engine_last_memory_failure(engine, (abyssal_engine_memory_failure*)out, size);
}

/** frame_begin with info, then frame_end (no stats) when the frame opened. */
static abyssal_engine_status call_frame_info(abyssal_engine* engine, void* out, uint32_t size)
{
	const abyssal_engine_status status = abyssal_engine_frame_begin(engine, 1000u, NULL, 0u, (abyssal_engine_frame_info*)out, size);
	if(RETURN_SUCCESS == status)
		(void)abyssal_engine_frame_end(engine, NULL, 0u);
	return status;
}

/** frame_begin, then frame_end with stats; a refused frame_end is followed by a plain one (frame left open). */
static abyssal_engine_status call_frame_end(abyssal_engine* engine, void* out, uint32_t size)
{
	if(RETURN_SUCCESS != abyssal_engine_frame_begin(engine, 1000u, NULL, 0u, NULL, 0u))
		return abyssal_engine_frame_end(engine, (abyssal_engine_frame_stats*)out, size);
	const abyssal_engine_status status = abyssal_engine_frame_end(engine, (abyssal_engine_frame_stats*)out, size);
	if(RETURN_SUCCESS != status)
		(void)abyssal_engine_frame_end(engine, NULL, 0u);
	return status;
}

static abyssal_engine_status call_frame(abyssal_engine* engine, void* out, uint32_t size)
{
	return abyssal_engine_frame(engine, 1000u, NULL, 0u, (abyssal_engine_frame_stats*)out, size);
}

static abyssal_engine_status call_asset_stats(abyssal_engine* engine, void* out, uint32_t size)
{
	return abyssal_engine_get_asset_stats(engine, (abyssal_engine_asset_stats*)out, size);
}

/** Invalid handle: the accepted prefix is zeroed, the status is a handle error. */
static abyssal_engine_status call_asset_mesh(abyssal_engine* engine, void* out, uint32_t size)
{
	const abyssal_engine_asset none = { 0 };
	return abyssal_engine_asset_mesh(engine, none, (abyssal_engine_mesh_asset*)out, size);
}

static abyssal_engine_status call_asset_audio(abyssal_engine* engine, void* out, uint32_t size)
{
	const abyssal_engine_asset none = { 0 };
	return abyssal_engine_asset_audio(engine, none, (abyssal_engine_audio_asset*)out, size);
}

/** Mixer not open: an all-zero struct is written (Mission 0009). */
static abyssal_engine_status call_audio_stats(abyssal_engine* engine, void* out, uint32_t size)
{
	return abyssal_engine_audio_get_stats(engine, (abyssal_engine_audio_stats*)out, size);
}

static abyssal_engine_status call_audio_device_info(abyssal_engine* engine, void* out, uint32_t size)
{
	return abyssal_engine_audio_get_device_info(engine, (abyssal_engine_audio_device_info*)out, size);
}

/** One negotiated getter and the facts of its struct. */
typedef struct getter_case
{
	const char* name;
	getter_call call;
	uint32_t current;           /**< sizeof of the struct in this build. */
	uint32_t boundary;          /**< offsetof of a field: a field boundary that is no published snapshot. */
	abyssal_engine_status ok;   /**< Status of an accepted size (asset_mesh / audio: the handle error). */
	int null_legal;             /**< NULL output accepted (any size ignored). */
} getter_case;

/** Thread identity for the debug thread check (host.user). */
typedef struct thread_state
{
	uint64_t current;
} thread_state;

static uint64_t state_thread_id(void* user)
{
	return ((const thread_state*)user)->current;
}

/** Headless engine; debug + thread_id when thread is not NULL. */
static abyssal_engine* create_engine(abyssal_engine_host* host, thread_state* thread, int* failures)
{
	abyssal_engine_config config;
	abyssal_engine* engine = NULL;
	memset(host, 0, sizeof(*host));
	abyssal_engine_config_init(&config);
	if(NULL != thread)
	{
		host->user = thread;
		host->thread_id = state_thread_id;
		config.settings.debug = 1;
	}
	CHECK(RETURN_SUCCESS == abyssal_engine_create(host, &config, &engine) && NULL != engine, "create headless engine");
	return engine;
}

/** Every check of one getter on the live engine (and on the debug engine for the thread check). */
static void check_getter(const getter_case* c, abyssal_engine* engine, abyssal_engine* debug_engine, thread_state* thread,
                         int* failures)
{
	char what[160];
	const size_t base_total = (size_t)c->current + TAIL;
	unsigned char* block = canary_block(base_total + EXTRA);
	if(NULL == block)
	{
		CHECK(0, "canary allocation");
		return;
	}

	/* 1. size == sizeof: written, canary intact */
	abyssal_engine_status status = c->call(engine, block, c->current);
	snprintf(what, sizeof(what), "%s: sizeof accepted (status %d)", c->name, (int)status);
	CHECK(c->ok == status, what);
	snprintf(what, sizeof(what), "%s: sizeof writes the struct", c->name);
	CHECK(!intact(block, c->current), what);
	snprintf(what, sizeof(what), "%s: sizeof leaves the canary after the struct intact", c->name);
	CHECK(intact(block + c->current, TAIL + EXTRA), what);

	/* 2. size > sizeof: only sizeof written, the caller's tail intact */
	memset(block, (int)CANARY, base_total + EXTRA);
	status = c->call(engine, block, c->current + EXTRA);
	snprintf(what, sizeof(what), "%s: size past sizeof accepted", c->name);
	CHECK(c->ok == status, what);
	snprintf(what, sizeof(what), "%s: size past sizeof leaves the tail (and the canary) intact", c->name);
	CHECK(!intact(block, c->current) && intact(block + c->current, TAIL + EXTRA), what);

	/* 3. refused sizes: nothing written at all */
	const uint32_t refused[] = { 0u, 1u, 2u, 3u, c->current - 1u, c->boundary, c->current / 2u };
	size_t i = 0;
	for(i = 0; i < sizeof(refused) / sizeof(refused[0]); i++)
	{
		memset(block, (int)CANARY, base_total + EXTRA);
		status = c->call(engine, block, refused[i]);
		snprintf(what, sizeof(what), "%s: size %u -> INVALID_PARAMETER (status %d)", c->name, (unsigned)refused[i], (int)status);
		CHECK(INVALID_PARAMETER_EXCEPTION == status, what);
		snprintf(what, sizeof(what), "%s: refused size %u writes nothing", c->name, (unsigned)refused[i]);
		CHECK(intact(block, base_total + EXTRA), what);
	}

	/* 4. NULL output */
	if(c->null_legal)
	{
		snprintf(what, sizeof(what), "%s: NULL output legal, size ignored (0 and 1)", c->name);
		CHECK(RETURN_SUCCESS == c->call(engine, NULL, 0u) && RETURN_SUCCESS == c->call(engine, NULL, 1u), what);
	}
	else
	{
		snprintf(what, sizeof(what), "%s: NULL output -> NULL_POINTER", c->name);
		CHECK(NULL_POINTER_EXCEPTION == c->call(engine, NULL, c->current), what);
	}

	/* 5. NULL engine: prefilled buffer unchanged */
	memset(block, (int)CANARY, base_total + EXTRA);
	snprintf(what, sizeof(what), "%s: NULL engine refused, buffer unchanged", c->name);
	CHECK(NULL_POINTER_EXCEPTION == c->call(NULL, block, c->current) && intact(block, base_total + EXTRA), what);

	/* 6. another thread (debug thread check): prefilled buffer unchanged */
	if(NULL != debug_engine)
	{
		thread->current = 2u;
		status = c->call(debug_engine, block, c->current);
		thread->current = 1u;
		snprintf(what, sizeof(what), "%s: other thread refused, buffer unchanged (status %d)", c->name, (int)status);
		CHECK(ENGINE_THREAD_EXCEPTION == status && intact(block, base_total + EXTRA), what);
	}
	free(block);
	printf("  ok %s (%u bytes): sizeof, past sizeof, 7 refused sizes, NULL, NULL engine, other thread\n", c->name,
	       (unsigned)c->current);
}

static void test_getters(int* failures)
{
	abyssal_engine_host host;
	abyssal_engine_host debug_host;
	thread_state thread = { 1u };
	abyssal_engine* engine = create_engine(&host, NULL, failures);
	abyssal_engine* debug_engine = create_engine(&debug_host, &thread, failures);
	if(NULL == engine || NULL == debug_engine)
	{
		abyssal_engine_destroy(engine);
		abyssal_engine_destroy(debug_engine);
		return;
	}
	const getter_case cases[] = {
		{ "get_memory_stats", call_memory_stats, (uint32_t)sizeof(abyssal_engine_memory_stats),
		  (uint32_t)offsetof(abyssal_engine_memory_stats, over_release_count), RETURN_SUCCESS, 0 },
		{ "last_memory_failure", call_memory_failure, (uint32_t)sizeof(abyssal_engine_memory_failure),
		  (uint32_t)offsetof(abyssal_engine_memory_failure, sequence), RETURN_SUCCESS, 0 },
		{ "frame_begin info", call_frame_info, (uint32_t)sizeof(abyssal_engine_frame_info),
		  (uint32_t)offsetof(abyssal_engine_frame_info, transient_status), RETURN_SUCCESS, 1 },
		{ "frame_end stats", call_frame_end, (uint32_t)sizeof(abyssal_engine_frame_stats),
		  (uint32_t)offsetof(abyssal_engine_frame_stats, transient_used), RETURN_SUCCESS, 1 },
		{ "frame stats", call_frame, (uint32_t)sizeof(abyssal_engine_frame_stats),
		  (uint32_t)offsetof(abyssal_engine_frame_stats, over_budget_mask), RETURN_SUCCESS, 1 },
		{ "get_asset_stats", call_asset_stats, (uint32_t)sizeof(abyssal_engine_asset_stats),
		  (uint32_t)offsetof(abyssal_engine_asset_stats, budget_evictions), RETURN_SUCCESS, 0 },
		{ "asset_mesh", call_asset_mesh, (uint32_t)sizeof(abyssal_engine_mesh_asset),
		  (uint32_t)offsetof(abyssal_engine_mesh_asset, index_type), RESOURCE_INVALID_HANDLE_EXCEPTION, 0 },
		{ "asset_audio", call_asset_audio, (uint32_t)sizeof(abyssal_engine_audio_asset),
		  (uint32_t)offsetof(abyssal_engine_audio_asset, samples), RESOURCE_INVALID_HANDLE_EXCEPTION, 0 },
		{ "audio_get_stats", call_audio_stats, (uint32_t)sizeof(abyssal_engine_audio_stats),
		  (uint32_t)offsetof(abyssal_engine_audio_stats, clipped_samples), RETURN_SUCCESS, 0 },
		{ "audio_get_device_info", call_audio_device_info, (uint32_t)sizeof(abyssal_engine_audio_device_info),
		  (uint32_t)offsetof(abyssal_engine_audio_device_info, driver), RETURN_SUCCESS, 0 },
	};
	size_t i = 0;
	for(i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
		check_getter(&cases[i], engine, debug_engine, &thread, failures);
	abyssal_engine_destroy(debug_engine);
	abyssal_engine_destroy(engine);
}

/* ------------------------------------------------------------------ */
/* Frame state after a refused size                                    */
/* ------------------------------------------------------------------ */

static void test_frame_state_after_refusal(int* failures)
{
	abyssal_engine_host host;
	abyssal_engine* engine = create_engine(&host, NULL, failures);
	if(NULL == engine)
		return;
	abyssal_engine_frame_info info;
	abyssal_engine_frame_stats stats;
	memset(&stats, 0, sizeof(stats));

	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_frame_begin(engine, 1000u, NULL, 0u, &info, 7u),
	      "frame_begin: refused info size");
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_frame_end(engine, NULL, 0u), "frame_begin refused: no frame opened");

	CHECK(RETURN_SUCCESS == abyssal_engine_frame_begin(engine, 2000u, NULL, 0u, &info, (uint32_t)sizeof(info)), "frame_begin");
	const uint64_t opened = info.frame_index;
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_frame_end(engine, &stats, 3u), "frame_end: refused stats size");
	/* Still open: frame_end succeeds (it is ENGINE_STATE_EXCEPTION without a frame) and closes that same frame */
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_end(engine, &stats, (uint32_t)sizeof(stats)) && opened == stats.frame_index,
	      "frame_end refused: the frame stayed open, frame_end again with a valid size closes it");
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_frame_end(engine, NULL, 0u), "and no frame is open afterwards");

	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_frame(engine, 4000u, NULL, 0u, &stats, (uint32_t)sizeof(stats) - 4u),
	      "frame: refused stats size");
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_frame_end(engine, NULL, 0u), "frame refused: no frame opened");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 5000u, NULL, 0u, &stats, (uint32_t)sizeof(stats))
	          && opened + 1u == stats.frame_index,
	      "frame refused: no frame index consumed");
	abyssal_engine_destroy(engine);
	printf("  ok frame state after a refused size (begin opens none, end stays open, frame opens none)\n");
}

/* ------------------------------------------------------------------ */
/* list_gpus: element size and the caller's stride                     */
/* ------------------------------------------------------------------ */

static void test_list_gpus(int* failures)
{
	const uint32_t gpu = (uint32_t)sizeof(abyssal_engine_gpu);
	const uint32_t stride = gpu + 16u;
	const size_t total = 2u * (size_t)stride + TAIL;
	unsigned char* block = canary_block(total);
	size_t count = 77u;
	if(NULL == block)
	{
		CHECK(0, "canary allocation");
		return;
	}
	const uint32_t refused[] = { 0u, 1u, 3u, (uint32_t)offsetof(abyssal_engine_gpu, name), gpu - 1u };
	size_t i = 0;
	for(i = 0; i < sizeof(refused) / sizeof(refused[0]); i++)
	{
		CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_list_gpus((abyssal_engine_gpu*)(void*)block, refused[i], 2u, &count)
		          && 77u == count && intact(block, total),
		      "list_gpus: refused element size, nothing written (count included)");
	}
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_list_gpus(NULL, gpu, 2u, &count), "list_gpus: NULL array with capacity");

	const abyssal_engine_status status = abyssal_engine_list_gpus((abyssal_engine_gpu*)(void*)block, stride, 2u, &count);
	if(RETURN_SUCCESS == status)
	{
		const size_t written = (count < 2u) ? count : 2u;
		for(i = 0; i < written; i++)
		{
			const abyssal_engine_gpu* element = (const abyssal_engine_gpu*)(const void*)(block + i * stride);
			CHECK('\0' != element->name[0], "list_gpus: element written at the caller's stride");
			CHECK(intact(block + i * stride + gpu, stride - gpu), "list_gpus: bytes after each element untouched");
		}
		CHECK(intact(block + written * stride, total - written * stride), "list_gpus: canary after the last element intact");
		/* Counting only: NULL array, capacity 0, the element size is ignored */
		size_t counted = 0u;
		CHECK(RETURN_SUCCESS == abyssal_engine_list_gpus(NULL, 0u, 0u, &counted) && counted == count,
		      "list_gpus: count only (size ignored)");
		printf("  ok list_gpus element size (5 refused) and stride (%u devices)\n", (unsigned)count);
	}
	else
	{
		/* No Vulkan here: only the refusals (checked before Vulkan) are meaningful */
		CHECK(GRAPHICS_INIT_EXCEPTION == status || GRAPHICS_VULKAN_VERSION_EXCEPTION == status, "list_gpus: Vulkan error only");
		printf("  ok list_gpus element size (5 refused); note: no Vulkan, stride path not exercised\n");
	}
	free(block);
}

/* ------------------------------------------------------------------ */
/* Published snapshot rule (white box: the helper of the getters)      */
/* ------------------------------------------------------------------ */

/** A struct "of a later version": v1 = a (8 bytes), v2 = + b (16), current = + c (24). */
typedef struct later_struct
{
	uint64_t a;
	uint64_t b;
	uint64_t c;
} later_struct;

static void test_snapshot_rule(int* failures)
{
	const uint32_t snapshots[2] = { (uint32_t)offsetof(later_struct, b), (uint32_t)offsetof(later_struct, c) };
	const uint32_t current = (uint32_t)sizeof(later_struct);
	uint32_t size = 0;
	for(size = 0; size < current; size++)
	{
		const uint32_t expected = (8u == size || 16u == size) ? size : 0u;
		CHECK(expected == engine_abi_out_size(size, current, snapshots, 2u), "snapshot rule: only published prefixes below sizeof");
	}
	CHECK(current == engine_abi_out_size(current, current, snapshots, 2u), "snapshot rule: sizeof");
	CHECK(current == engine_abi_out_size(current + 1u, current, snapshots, 2u), "snapshot rule: bigger -> sizeof");
	CHECK(current == engine_abi_out_size(UINT32_MAX, current, snapshots, 2u), "snapshot rule: UINT32_MAX -> sizeof");
	CHECK(0u == engine_abi_out_size(8u, current, NULL, 0u) && 0u == engine_abi_out_size(16u, current, NULL, 0u),
	      "snapshot rule: no list = nothing below sizeof");
	CHECK(0u == ENGINE_ABI_OUT_SIZE(abyssal_engine_memory_stats, (uint32_t)offsetof(abyssal_engine_memory_stats, over_release_count)),
	      "v16: the v15 memory_stats size is no snapshot");

	/* A published prefix leaves the bytes beyond it untouched (same copy as the getters) */
	later_struct filled = { 1u, 2u, 3u };
	const size_t total = sizeof(later_struct) + TAIL;
	unsigned char* block = canary_block(total);
	if(NULL == block)
	{
		CHECK(0, "canary allocation");
		return;
	}
	const uint32_t bytes = engine_abi_out_size(snapshots[1], current, snapshots, 2u);
	engine_abi_copy_out(block, &filled, bytes);
	CHECK(16u == bytes && 0 == memcmp(block, &filled, 16u) && intact(block + 16u, total - 16u),
	      "published prefix: exactly that prefix written, bytes beyond it intact");
	free(block);
	printf("  ok published snapshot rule (synthetic table 8 / 16 of 24 bytes)\n");
}

static void test_old_layouts(int* failures)
{
	abyssal_engine_host host;
	abyssal_engine* engine = create_engine(&host, NULL, failures);
	if(NULL == engine)
		return;
	*failures += test_abi_old_layouts(engine, (int)INVALID_PARAMETER_EXCEPTION, (int)ENGINE_STATE_EXCEPTION);
	abyssal_engine_destroy(engine);
}

int main(void)
{
	int failure_count = 0;
	int* failures = &failure_count;
	printf("Abyssal Engine ABI size negotiation tests (headless)\n");
	test_getters(failures);
	test_frame_state_after_refusal(failures);
	test_list_gpus(failures);
	test_snapshot_rule(failures);
	test_old_layouts(failures);
	if(0 != failure_count)
	{
		printf("%d failure(s)\n", failure_count);
		return 1;
	}
	printf("All ABI size tests passed\n");
	return 0;
}
