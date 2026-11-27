/**
 * @file    021_test_shader_description.c
 * @brief   Unit tests of the pure shader description validator
 *          (rendering/description/shader_description.c).
 *
 * @details Linked with shader_description.c only: no Vulkan, no engine
 *          instance, no allocation. Covers one rule per case: valid sets
 *          (pair, any order, custom entry points, longest entry point), NULL
 *          / empty / misaligned / wrong-magic code, unknown stage, each
 *          declared-but-unsupported stage, NULL / empty / too long entry
 *          point, entry point absent from the module (other name, prefix,
 *          other execution model, header-only, malformed instruction
 *          stream, unterminated literal), count 0 / NULL array / above the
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
#include "shader_test_module.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/* Minimal SPIR-V: header (magic, version, generator, bound, schema) + OpEntryPoint
   Vertex "main" + OpEntryPoint Fragment "main" ("main" = 0x6e69616d, then NUL word). */
static const uint32_t k_spv[15] = {
	0x07230203u, 0x00010000u, 0, 8, 0,
	0x0005000Fu, 0, 1, 0x6e69616du, 0,
	0x0005000Fu, 4, 2, 0x6e69616du, 0
};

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
	uint32_t custom[32];
	uint32_t long_words[32];

	CHECK(SHADER_CHECK_OK == shader_set_check(NULL, 0), "count 0, NULL array: no shaders");
	valid_pair(set);
	CHECK(SHADER_CHECK_OK == shader_set_check(set, 0), "count 0, array given: no shaders");
	CHECK(SHADER_CHECK_OK == shader_set_check(set, 2), "VERTEX + FRAGMENT");
	CHECK(SHADER_CHECK_OK == shader_desc_check(&(set[0])), "single valid VERTEX description");

	set[0] = desc_of(ABYSSAL_SHADER_STAGE_FRAGMENT);
	set[1] = desc_of(ABYSSAL_SHADER_STAGE_VERTEX);
	CHECK(SHADER_CHECK_OK == shader_set_check(set, 2), "FRAGMENT + VERTEX (order free)");

	/* One module, several entry points: each description picks its own */
	const shader_test_entry custom_eps[] = {
		{ SHADER_TEST_MODEL_FRAGMENT, "fs" }, { SHADER_TEST_MODEL_VERTEX, "vs_main" }
	};
	size_t custom_size = shader_test_module(custom, 32, custom_eps, 2);
	CHECK(0 != custom_size, "build custom module");
	valid_pair(set);
	set[0].code = custom;
	set[0].size_bytes = custom_size;
	set[0].entry_point = "vs_main";
	set[1].code = custom;
	set[1].size_bytes = custom_size;
	set[1].entry_point = "fs";
	CHECK(SHADER_CHECK_OK == shader_set_check(set, 2), "custom entry points in one module");

	memset(longest, 'e', sizeof(longest) - 1);
	longest[sizeof(longest) - 1] = '\0';
	const shader_test_entry long_ep = { SHADER_TEST_MODEL_VERTEX, longest };
	size_t long_size = shader_test_module(long_words, 32, &long_ep, 1);
	CHECK(0 != long_size, "build longest-name module");
	valid_pair(set);
	set[0].code = long_words;
	set[0].size_bytes = long_size;
	set[0].entry_point = longest;
	CHECK(SHADER_CHECK_OK == shader_set_check(set, 2), "entry point of ABYSSAL_SHADER_ENTRY_POINT_MAX - 1 chars");
	printf("  ok valid sets\n");
}

static void test_bad_code(int* failures)
{
	abyssal_engine_shader_desc set[2];
	uint32_t bad_magic[15];
	uint32_t swapped[15];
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

static void test_entry_point_lookup(int* failures)
{
	abyssal_engine_shader_desc set[2];
	uint32_t frag_only[16];
	uint32_t broken[15];
	const shader_test_entry frag_ep = { SHADER_TEST_MODEL_FRAGMENT, "main" };
	size_t frag_size = shader_test_module(frag_only, 16, &frag_ep, 1);
	CHECK(0 != frag_size, "build fragment-only module");

	valid_pair(set);
	set[0].entry_point = "vs_main";
	CHECK(SHADER_CHECK_ENTRY_POINT_NOT_FOUND == shader_set_check(set, 2), "name not declared by the module");
	valid_pair(set);
	set[0].entry_point = "mai";
	CHECK(SHADER_CHECK_ENTRY_POINT_NOT_FOUND == shader_set_check(set, 2), "prefix of a declared name");
	valid_pair(set);
	set[1].entry_point = "main2";
	CHECK(SHADER_CHECK_ENTRY_POINT_NOT_FOUND == shader_set_check(set, 2), "declared name is a prefix of the entry point");
	valid_pair(set);
	set[0].code = frag_only;
	set[0].size_bytes = frag_size;
	CHECK(SHADER_CHECK_ENTRY_POINT_NOT_FOUND == shader_set_check(set, 2), "VERTEX stage, module only has a Fragment main");
	valid_pair(set);
	set[0].size_bytes = ABYSSAL_SPIRV_MIN_SIZE;
	CHECK(SHADER_CHECK_ENTRY_POINT_NOT_FOUND == shader_set_check(set, 2), "header-only module (no OpEntryPoint)");

	memcpy(broken, k_spv, sizeof(broken));
	broken[5] = 15u; /* OpEntryPoint with word count 0 */
	valid_pair(set);
	set[0].code = broken;
	CHECK(SHADER_CHECK_ENTRY_POINT_NOT_FOUND == shader_set_check(set, 2), "instruction word count 0 (malformed)");
	memcpy(broken, k_spv, sizeof(broken));
	broken[5] = (20u << 16) | 15u; /* runs past the end of the module */
	CHECK(SHADER_CHECK_ENTRY_POINT_NOT_FOUND == shader_set_check(set, 2), "instruction past the end (malformed)");
	memcpy(broken, k_spv, sizeof(broken));
	broken[5] = (4u << 16) | 15u; /* name literal cut to "main" without NUL word */
	broken[9] = (1u << 16) | 0u;  /* the old NUL word becomes an OpNop */
	CHECK(SHADER_CHECK_ENTRY_POINT_NOT_FOUND == shader_set_check(set, 2), "unterminated name literal");
	printf("  ok entry point lookup (name, prefix, model, header only, malformed, unterminated)\n");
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
	CHECK(GRAPHICS_SHADER_EXCEPTION == shader_check_status(SHADER_CHECK_ENTRY_POINT_NOT_FOUND),
	      "ENTRY_POINT_NOT_FOUND -> GRAPHICS_SHADER_EXCEPTION");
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
	test_entry_point_lookup(failures);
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
