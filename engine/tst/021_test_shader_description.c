/**
 * @file    021_test_shader_description.c
 * @brief   Unit tests of the pure shader description validator
 *          (rendering/description/shader_description.c).
 *
 * @details Linked with shader_description.c only: no Vulkan, no engine
 *          instance, no allocation. Covers one rule per case: valid sets
 *          (pair, any order, custom entry points, longest entry point), NULL
 *          / empty / misaligned / wrong-magic code, unknown stage, each
 *          declared-but-unsupported stage, NULL / empty / too long /
 *          unterminated entry point, count 0 / NULL array / above the
 *          maximum, duplicate stage, missing VERTEX or FRAGMENT, and the
 *          mapping of each result to the public status.
 *
 * @par Français
 *          Tests unitaires du validateur pur des descriptions de shaders :
 *          une règle par cas, sans Vulkan ni allocation.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "rendering/description/shader_description.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/* Fake SPIR-V header (magic, version, generator, bound, schema) + 3 words. */
static const uint32_t k_spv[8] = { 0x07230203u, 0x00010000u, 0, 8, 0, 0, 0, 0 };

static abyssal_engine_shader_desc desc_of(abyssal_engine_shader_stage stage)
{
	abyssal_engine_shader_desc desc;
	desc.stage = stage;
	desc.code = k_spv;
	desc.size_bytes = sizeof(k_spv);
	desc.entry_point = "main";
	return desc;
}

/** set[0] = VERTEX, set[1] = FRAGMENT, both valid. */
static void valid_pair(abyssal_engine_shader_desc* set)
{
	set[0] = desc_of(ABYSSAL_SHADER_STAGE_VERTEX);
	set[1] = desc_of(ABYSSAL_SHADER_STAGE_FRAGMENT);
}

static void test_valid_sets(int* failures)
{
	abyssal_engine_shader_desc set[2];
	char longest[ABYSSAL_SHADER_ENTRY_POINT_MAX];

	CHECK(SHADER_CHECK_OK == shader_set_check(NULL, 0), "count 0, NULL array: no shaders");
	valid_pair(set);
	CHECK(SHADER_CHECK_OK == shader_set_check(set, 0), "count 0, array given: no shaders");
	CHECK(SHADER_CHECK_OK == shader_set_check(set, 2), "VERTEX + FRAGMENT");
	CHECK(SHADER_CHECK_OK == shader_desc_check(&(set[0])), "single valid VERTEX description");

	set[0] = desc_of(ABYSSAL_SHADER_STAGE_FRAGMENT);
	set[1] = desc_of(ABYSSAL_SHADER_STAGE_VERTEX);
	CHECK(SHADER_CHECK_OK == shader_set_check(set, 2), "FRAGMENT + VERTEX (order free)");

	valid_pair(set);
	set[0].entry_point = "vs_main";
	set[1].entry_point = "fs";
	CHECK(SHADER_CHECK_OK == shader_set_check(set, 2), "custom entry points");

	memset(longest, 'e', sizeof(longest) - 1);
	longest[sizeof(longest) - 1] = '\0';
	set[0].entry_point = longest;
	CHECK(SHADER_CHECK_OK == shader_set_check(set, 2), "entry point of ABYSSAL_SHADER_ENTRY_POINT_MAX - 1 chars");

	valid_pair(set);
	set[0].size_bytes = ABYSSAL_SPIRV_MIN_SIZE;
	CHECK(SHADER_CHECK_OK == shader_set_check(set, 2), "code of exactly ABYSSAL_SPIRV_MIN_SIZE bytes");
	printf("  ok valid sets\n");
}

static void test_bad_code(int* failures)
{
	abyssal_engine_shader_desc set[2];
	uint32_t bad_magic[8];
	uint32_t swapped[8];
	memcpy(bad_magic, k_spv, sizeof(bad_magic));
	bad_magic[0] = 0x12345678u;
	memcpy(swapped, k_spv, sizeof(swapped));
	swapped[0] = 0x03022307u; /* other byte order: the host must swap it */

	valid_pair(set);
	set[0].code = NULL;
	CHECK(SHADER_CHECK_BAD_CODE == shader_set_check(set, 2), "code NULL");
	valid_pair(set);
	set[1].size_bytes = 0;
	CHECK(SHADER_CHECK_BAD_CODE == shader_set_check(set, 2), "size 0 (empty code)");
	valid_pair(set);
	set[1].size_bytes = 16;
	CHECK(SHADER_CHECK_BAD_CODE == shader_set_check(set, 2), "size 16 (< 20)");
	valid_pair(set);
	set[1].size_bytes = 30;
	CHECK(SHADER_CHECK_BAD_CODE == shader_set_check(set, 2), "size 30 (not a multiple of 4)");
	valid_pair(set);
	set[0].code = bad_magic;
	CHECK(SHADER_CHECK_BAD_CODE == shader_set_check(set, 2), "wrong magic");
	valid_pair(set);
	set[0].code = swapped;
	CHECK(SHADER_CHECK_BAD_CODE == shader_set_check(set, 2), "byte-swapped magic");
	printf("  ok bad code (NULL, empty, short, misaligned size, magic)\n");
}

static void test_stages(int* failures)
{
	abyssal_engine_shader_desc set[3];
	const abyssal_engine_shader_stage unsupported[] = {
		ABYSSAL_SHADER_STAGE_COMPUTE, ABYSSAL_SHADER_STAGE_GEOMETRY,
		ABYSSAL_SHADER_STAGE_TESSELLATION_CONTROL, ABYSSAL_SHADER_STAGE_TESSELLATION_EVALUATION
	};
	size_t i = 0;

	valid_pair(set);
	set[1].stage = (abyssal_engine_shader_stage)ABYSSAL_SHADER_STAGE_COUNT;
	CHECK(SHADER_CHECK_BAD_STAGE == shader_set_check(set, 2), "stage == ABYSSAL_SHADER_STAGE_COUNT");
	set[1].stage = (abyssal_engine_shader_stage)-1;
	CHECK(SHADER_CHECK_BAD_STAGE == shader_set_check(set, 2), "negative stage");
	set[1].stage = (abyssal_engine_shader_stage)99;
	CHECK(SHADER_CHECK_BAD_STAGE == shader_desc_check(&(set[1])), "stage 99 (single description)");

	for(i = 0; i < sizeof(unsupported) / sizeof(unsupported[0]); i++)
	{
		char msg[96];
		valid_pair(set);
		set[2] = desc_of(unsupported[i]);
		snprintf(msg, sizeof(msg), "declared stage %d rejected as unsupported", (int)unsupported[i]);
		CHECK(SHADER_CHECK_UNSUPPORTED_STAGE == shader_set_check(set, 3), msg);
		CHECK(SHADER_CHECK_UNSUPPORTED_STAGE == shader_desc_check(&(set[2])), msg);
	}

	valid_pair(set);
	set[1].stage = ABYSSAL_SHADER_STAGE_VERTEX;
	CHECK(SHADER_CHECK_DUPLICATE_STAGE == shader_set_check(set, 2), "VERTEX twice");
	valid_pair(set);
	set[2] = desc_of(ABYSSAL_SHADER_STAGE_FRAGMENT);
	CHECK(SHADER_CHECK_DUPLICATE_STAGE == shader_set_check(set, 3), "FRAGMENT twice in 3");
	printf("  ok stages (unknown, unsupported x4, duplicate)\n");
}

static void test_entry_points(int* failures)
{
	abyssal_engine_shader_desc set[2];
	char too_long[ABYSSAL_SHADER_ENTRY_POINT_MAX + 8];
	char unterminated[ABYSSAL_SHADER_ENTRY_POINT_MAX + 1];
	memset(too_long, 'e', sizeof(too_long) - 1);
	too_long[sizeof(too_long) - 1] = '\0';
	/* Exactly ABYSSAL_SHADER_ENTRY_POINT_MAX chars then NUL: one too many */
	memset(unterminated, 'u', ABYSSAL_SHADER_ENTRY_POINT_MAX);
	unterminated[ABYSSAL_SHADER_ENTRY_POINT_MAX] = '\0';

	valid_pair(set);
	set[0].entry_point = NULL;
	CHECK(SHADER_CHECK_BAD_ENTRY_POINT == shader_set_check(set, 2), "entry point NULL (missing)");
	valid_pair(set);
	set[1].entry_point = "";
	CHECK(SHADER_CHECK_BAD_ENTRY_POINT == shader_set_check(set, 2), "entry point empty");
	valid_pair(set);
	set[1].entry_point = too_long;
	CHECK(SHADER_CHECK_BAD_ENTRY_POINT == shader_set_check(set, 2), "entry point longer than the limit");
	valid_pair(set);
	set[0].entry_point = unterminated;
	CHECK(SHADER_CHECK_BAD_ENTRY_POINT == shader_set_check(set, 2), "entry point of exactly the limit (no room for NUL)");
	printf("  ok entry points (NULL, empty, too long)\n");
}

static void test_counts_and_pairs(int* failures)
{
	abyssal_engine_shader_desc set[ABYSSAL_ENGINE_MAX_SHADERS + 1];
	uint32_t i = 0;

	CHECK(SHADER_CHECK_NULL_ARRAY == shader_set_check(NULL, 2), "NULL array with count 2");
	for(i = 0; i <= ABYSSAL_ENGINE_MAX_SHADERS; i++)
		set[i] = desc_of(ABYSSAL_SHADER_STAGE_VERTEX);
	CHECK(SHADER_CHECK_TOO_MANY == shader_set_check(set, ABYSSAL_ENGINE_MAX_SHADERS + 1), "count above ABYSSAL_ENGINE_MAX_SHADERS");
	CHECK(SHADER_CHECK_TOO_MANY == shader_set_check(set, UINT32_MAX), "count UINT32_MAX");
	CHECK(ABYSSAL_ENGINE_MAX_SHADERS == (uint32_t)ABYSSAL_SHADER_STAGE_COUNT, "one shader per stage at most");

	valid_pair(set);
	CHECK(SHADER_CHECK_MISSING_STAGE == shader_set_check(set, 1), "VERTEX only: FRAGMENT missing");
	CHECK(SHADER_CHECK_MISSING_STAGE == shader_set_check(&(set[1]), 1), "FRAGMENT only: VERTEX missing");
	printf("  ok counts (0, NULL, too many) and VERTEX + FRAGMENT pair\n");
}

static void test_status_mapping(int* failures)
{
	CHECK(RETURN_SUCCESS == shader_check_status(SHADER_CHECK_OK), "OK -> RETURN_SUCCESS");
	CHECK(GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION == shader_check_status(SHADER_CHECK_UNSUPPORTED_STAGE),
	      "UNSUPPORTED_STAGE -> GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION");
	CHECK(GRAPHICS_SHADER_EXCEPTION == shader_check_status(SHADER_CHECK_NULL_ARRAY), "NULL_ARRAY -> GRAPHICS_SHADER_EXCEPTION");
	CHECK(GRAPHICS_SHADER_EXCEPTION == shader_check_status(SHADER_CHECK_TOO_MANY), "TOO_MANY -> GRAPHICS_SHADER_EXCEPTION");
	CHECK(GRAPHICS_SHADER_EXCEPTION == shader_check_status(SHADER_CHECK_BAD_STAGE), "BAD_STAGE -> GRAPHICS_SHADER_EXCEPTION");
	CHECK(GRAPHICS_SHADER_EXCEPTION == shader_check_status(SHADER_CHECK_DUPLICATE_STAGE), "DUPLICATE_STAGE -> GRAPHICS_SHADER_EXCEPTION");
	CHECK(GRAPHICS_SHADER_EXCEPTION == shader_check_status(SHADER_CHECK_BAD_CODE), "BAD_CODE -> GRAPHICS_SHADER_EXCEPTION");
	CHECK(GRAPHICS_SHADER_EXCEPTION == shader_check_status(SHADER_CHECK_BAD_ENTRY_POINT), "BAD_ENTRY_POINT -> GRAPHICS_SHADER_EXCEPTION");
	CHECK(GRAPHICS_SHADER_EXCEPTION == shader_check_status(SHADER_CHECK_MISSING_STAGE), "MISSING_STAGE -> GRAPHICS_SHADER_EXCEPTION");
	printf("  ok status mapping\n");
}

int main(void)
{
	int failure_count = 0;
	int* failures = &failure_count;

	printf("Abyssal Engine shader description tests\n");
	test_valid_sets(failures);
	test_bad_code(failures);
	test_stages(failures);
	test_entry_points(failures);
	test_counts_and_pairs(failures);
	test_status_mapping(failures);
	if(0 != failure_count)
	{
		fprintf(stderr, "%d failure(s)\n", failure_count);
		return 1;
	}
	printf("All shader description tests passed\n");
	return 0;
}
