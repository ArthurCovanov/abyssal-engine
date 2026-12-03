/**
 * @file    032_test_cxx_headers.cpp
 * @brief   C++ consumer check of the public engine headers (api/engine.h +
 *          core/return_codes.h).
 *
 * @details The engine is C; applications may be C++. This translation unit is
 *          compiled as C++ (-std=c++17 -pedantic) and LINKED against
 *          libabyssal_engine.a: a public function declared without the
 *          extern "C" guards would be name-mangled and fail to link. It calls
 *          one function of each public header and checks the results, and
 *          creates / destroys a headless engine through a C++ lambda-free
 *          allocator (plain static functions).
 *
 * @par Français
 *          Vérifie que les en-têtes publics sont utilisables depuis le C++
 *          (gardes extern "C") : compilé en C++ et lié à la bibliothèque.
 *
 * @note    Abyssal Engine
 */

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>

#include "api/engine.h"

static int g_live = 0;

static void* cxx_allocate(void* user, size_t size, size_t alignment)
{
	(void)user;
	if(alignment > alignof(std::max_align_t))
		return nullptr;
	void* pointer = std::malloc(size);
	if(nullptr != pointer)
		g_live++;
	return pointer;
}

static void cxx_release(void* user, void* pointer, size_t size, size_t alignment)
{
	(void)user;
	(void)size;
	(void)alignment;
	g_live--;
	std::free(pointer);
}

int main()
{
	int failures = 0;

	/* Original C++ header consumer checks */
	if(0 != std::strcmp("Success", abyssalReturnCodeToString(RETURN_SUCCESS)))
	{
		std::fprintf(stderr, "  FAIL abyssalReturnCodeToString from C++\n");
		failures++;
	}
	if(0 != std::strcmp("Success", abyssal_engine_status_string(RETURN_SUCCESS)))
	{
		std::fprintf(stderr, "  FAIL abyssal_engine_status_string from C++\n");
		failures++;
	}

	/* v12 Memory policy configuration */
	abyssal_engine_config config;
	abyssal_engine_config_init(&config);

	/* Configure memory policy: CONTROLLED with GPU budget, unlimited total */
	config.memory.policy = ABYSSAL_MEMORY_POLICY_CONTROLLED;
	config.memory.budget[ABYSSAL_MEMORY_GPU] = 1024;
	config.memory.total_budget = ABYSSAL_MEMORY_UNLIMITED;
	config.allocator.allocate = cxx_allocate;
	config.allocator.release = cxx_release;

	abyssal_engine_host host;
	std::memset(&host, 0, sizeof(host));
	abyssal_engine* engine = nullptr;
	if(RETURN_SUCCESS != abyssal_engine_create(&host, &config, &engine) || nullptr == engine || 1 != g_live)
	{
		std::fprintf(stderr, "  FAIL headless create from C++ (one allocation)\n");
		failures++;
	}

	/* Take addresses of all new v12 API functions within extern "C" */
	/* A missing extern "C" would cause undefined reference errors in C++ */
	abyssal_engine_status (*get_stats_fn)(const abyssal_engine*, abyssal_engine_memory_stats*, uint32_t) = &abyssal_engine_get_memory_stats;
	abyssal_engine_status (*reset_peaks_fn)(abyssal_engine*) = &abyssal_engine_reset_memory_peaks;
	abyssal_engine_status (*set_budget_fn)(abyssal_engine*, abyssal_engine_memory_category, uint64_t) = &abyssal_engine_set_memory_budget;
	abyssal_engine_status (*set_total_budget_fn)(abyssal_engine*, uint64_t) = &abyssal_engine_set_memory_total_budget;
	abyssal_engine_status (*last_fail_fn)(const abyssal_engine*, abyssal_engine_memory_failure*, uint32_t) = &abyssal_engine_last_memory_failure;
	abyssal_engine_status (*add_reclaim_fn)(abyssal_engine*, abyssal_engine_memory_reclaimer, void*) = &abyssal_engine_add_memory_reclaimer;
	abyssal_engine_status (*remove_reclaim_fn)(abyssal_engine*, abyssal_engine_memory_reclaimer, void*) = &abyssal_engine_remove_memory_reclaimer;

	/* The addresses must be resolved by the linker (extern "C" names) */
	(void)get_stats_fn;
	(void)reset_peaks_fn;
	(void)set_budget_fn;
	(void)set_total_budget_fn;
	(void)last_fail_fn;
	(void)add_reclaim_fn;
	(void)remove_reclaim_fn;

	/* Test: call abyssal_engine_get_memory_stats(NULL, &s) expecting NULL_POINTER_EXCEPTION */
	{
		abyssal_engine_memory_stats s;
		std::memset(&s, 0, sizeof(s));
		abyssal_engine_status status = abyssal_engine_get_memory_stats(NULL, &s, sizeof(s));
		if(status != NULL_POINTER_EXCEPTION)
		{
			std::fprintf(stderr, "  FAIL get_memory_stats(NULL) expected NULL_POINTER_EXCEPTION, got %d\n", (int)status);
			failures++;
		}
	}

	/* The v12 status is an abyssal_engine_status value with its own description */
	{
		const abyssal_engine_status refused = MEMORY_BUDGET_EXCEEDED_EXCEPTION;
		if(RETURN_SUCCESS == refused || 0 == std::strcmp(abyssal_engine_status_string(refused), abyssal_engine_status_string(RETURN_SUCCESS)))
		{
			std::fprintf(stderr, "  FAIL MEMORY_BUDGET_EXCEEDED_EXCEPTION from C++\n");
			failures++;
		}
	}

	/* C++ lambda without capture converted to abyssal_engine_memory_reclaimer */
	abyssal_engine_memory_reclaimer my_reclaimer = [](void* user, abyssal_engine* eng, const abyssal_engine_memory_failure* need)
	{
		(void)user;
		(void)eng;
		(void)need;
		/* no-op reclaimer: does not release any memory */
	};

	/* Register the reclaimer */
	abyssal_engine_status reclaim_status = abyssal_engine_add_memory_reclaimer(engine, my_reclaimer, nullptr);
	if(RETURN_SUCCESS != reclaim_status)
	{
		std::fprintf(stderr, "  FAIL add_memory_reclaimer with lambda returned %d\n", (int)reclaim_status);
		failures++;
	}

	/* Run a frame to trigger memory checks */
	abyssal_engine_frame_stats stats;
	if(RETURN_SUCCESS != abyssal_engine_frame(engine, 1000u, nullptr, 0u, &stats, sizeof(stats)) || 0u != stats.frame_index)
	{
		std::fprintf(stderr, "  FAIL headless frame from C++\n");
		failures++;
	}

	/* last_memory_failure test */
	{
		abyssal_engine_memory_failure failure;
		abyssal_engine_status last_status = abyssal_engine_last_memory_failure(engine, &failure, sizeof(failure));
		if(RETURN_SUCCESS != last_status)
		{
			std::fprintf(stderr, "  FAIL last_memory_failure returned %d\n", (int)last_status);
			failures++;
		}
	}

	/* reset_memory_peaks test */
	abyssal_engine_status peak_status = abyssal_engine_reset_memory_peaks(engine);
	if(RETURN_SUCCESS != peak_status)
	{
		std::fprintf(stderr, "  FAIL reset_memory_peaks returned %d\n", (int)peak_status);
		failures++;
	}

	/* set_memory_total_budget test */
	abyssal_engine_status total_budget_status = abyssal_engine_set_memory_total_budget(engine, ABYSSAL_MEMORY_UNLIMITED);
	if(RETURN_SUCCESS != total_budget_status)
	{
		std::fprintf(stderr, "  FAIL set_memory_total_budget returned %d\n", (int)total_budget_status);
		failures++;
	}

	/* set_memory_budget test (for a specific category) */
	abyssal_engine_status budget_status = abyssal_engine_set_memory_budget(engine, ABYSSAL_MEMORY_HOST, 0);
	abyssal_engine_memory_stats memory;
	if(RETURN_SUCCESS != budget_status || RETURN_SUCCESS != abyssal_engine_get_memory_stats(engine, &memory, sizeof(memory))
	   || ABYSSAL_MEMORY_POLICY_CONTROLLED != memory.policy || 1024u != memory.category[ABYSSAL_MEMORY_GPU].budget
	   || 0u == memory.category[ABYSSAL_MEMORY_HOST].infra_current)
	{
		std::fprintf(stderr, "  FAIL set_memory_budget returned %d\n", (int)budget_status);
		failures++;
	}

	/* API v15 asset layer from C++: types, constants, file source as capture-less lambdas, calls without a source */
	{
		abyssal_engine_file_source source = {};
		source.read = [](void* user, const char* path, void** data, size_t* size) -> abyssal_engine_status
		{
			(void)user;
			(void)path;
			*data = nullptr;
			*size = 0;
			return FILE_NOT_FOUND_EXCEPTION;
		};
		source.release = [](void* user, void* data, size_t size)
		{
			(void)user;
			(void)data;
			(void)size;
		};
		abyssal_engine_texture_file_header texture_header = {};
		abyssal_engine_mesh_file_header mesh_header = {};
		texture_header.magic = ABYSSAL_ASSET_TEXTURE_MAGIC;
		mesh_header.magic = ABYSSAL_ASSET_MESH_MAGIC;
		abyssal_engine_asset asset = {};
		abyssal_engine_asset_stats asset_stats = {};
		const abyssal_engine_status load_status = abyssal_engine_load_asset(engine, ABYSSAL_ASSET_TEXTURE, "a.atex", &asset);
		if(32u != sizeof(texture_header) || 32u != sizeof(mesh_header) || nullptr == source.read || nullptr == source.release
		   || ENGINE_STATE_EXCEPTION != load_status || 0u != asset.id
		   || RETURN_SUCCESS != abyssal_engine_get_asset_stats(engine, &asset_stats, sizeof(asset_stats)) || 0u != asset_stats.loads
		   || RETURN_SUCCESS == ASSET_UNSUPPORTED_EXCEPTION || 255u != ABYSSAL_ASSET_PATH_MAX)
		{
			std::fprintf(stderr, "  FAIL asset layer from C++ (load without source returned %d)\n", (int)load_status);
			failures++;
		}
	}

	abyssal_engine_destroy(engine);
	if(0 != g_live)
	{
		std::fprintf(stderr, "  FAIL allocations left after destroy\n");
		failures++;
	}
	if(0 != failures)
	{
		std::fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	std::printf("All C++ header consumer tests passed\n");
	return 0;
}
