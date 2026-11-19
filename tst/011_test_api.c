/**
 * @file    011_test_api.c
 * @brief   Unit tests of the public library API (no window, no GPU needed).
 *
 * @details Covers options_init, version, list_gpus argument checks and the
 *          option errors of abyssal_engine_create that must be reported
 *          before any subsystem is initialised.
 *
 * @par Français
 *          Tests unitaires de l'API publique (sans fenêtre ni GPU).
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <string.h>

#include "abyssal_engine/abyssal_engine_api.h"

static int failures = 0;

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); failures++; } } while(0)

static void test_options_and_version(void)
{
	AbyssalEngineOptions options;
	memset(&options, 0xAB, sizeof(options));
	abyssal_engine_options_init(&options);
	CHECK(NULL == options.base_dir && NULL == options.config_path && NULL == options.resources_dir, "options pointers zeroed");
	CHECK(0 == options.argc && NULL == options.argv && 0 == options.max_frames, "options scalars zeroed");
	CHECK(NULL != abyssal_engine_version() && '\0' != abyssal_engine_version()[0], "version string");
	printf("  ok options_init and version (%s)\n", abyssal_engine_version());
}

static void test_invalid_arguments(void)
{
	AbyssalEngineHandle* engine = (AbyssalEngineHandle*)1;
	AbyssalEngineOptions options;
	char* bad[] = { "app", "--no-such-option", NULL };
	char* help[] = { "app", "--help", NULL };
	char* list[] = { "app", "--list-gpus", NULL };
	char* badValue[] = { "app", "--gpu-id=zz", NULL };

	CHECK(ABYSSAL_ENGINE_USAGE == abyssal_engine_create(NULL, NULL), "create with NULL out");

	abyssal_engine_options_init(&options);
	options.argc = 2; options.argv = bad;
	CHECK(ABYSSAL_ENGINE_USAGE == abyssal_engine_create(&options, &engine), "unknown option refused");
	CHECK(NULL == engine, "out cleared on failure");

	options.argv = help;
	CHECK(ABYSSAL_ENGINE_USAGE == abyssal_engine_create(&options, &engine), "--help refused");
	options.argv = list;
	CHECK(ABYSSAL_ENGINE_USAGE == abyssal_engine_create(&options, &engine), "--list-gpus refused");
	options.argv = badValue;
	CHECK(ABYSSAL_ENGINE_USAGE == abyssal_engine_create(&options, &engine), "invalid value refused");

	CHECK(ABYSSAL_ENGINE_USAGE == abyssal_engine_list_gpus(NULL, 0, NULL), "list_gpus NULL count");
	size_t count = 0;
	CHECK(ABYSSAL_ENGINE_USAGE == abyssal_engine_list_gpus(NULL, 3, &count), "list_gpus NULL array with capacity");
	CHECK(ABYSSAL_ENGINE_FAILURE == abyssal_engine_run(NULL), "run NULL");
	abyssal_engine_destroy(NULL);
	printf("  ok invalid arguments rejected before any initialisation\n");
}

int main(void)
{
	test_options_and_version();
	test_invalid_arguments();
	if(0 != failures)
	{
		printf("%d failure(s)\n", failures);
		return 1;
	}
	printf("All API tests passed\n");
	return 0;
}
