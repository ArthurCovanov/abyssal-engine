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
	abyssal_engine_config config;
	abyssal_engine_config_init(&config);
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
	abyssal_engine_frame_stats stats;
	if(RETURN_SUCCESS != abyssal_engine_frame(engine, 1000u, nullptr, 0u, &stats) || 0u != stats.frame_index)
	{
		std::fprintf(stderr, "  FAIL headless frame from C++\n");
		failures++;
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
