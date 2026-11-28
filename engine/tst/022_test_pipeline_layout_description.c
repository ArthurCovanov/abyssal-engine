/**
 * @file    022_test_pipeline_layout_description.c
 * @brief   Unit tests of the pure pipeline layout description validator
 *          (rendering/description/pipeline_layout_description.h and .c).
 *
 * @details Linked with pipeline_layout_description.c and shader_description.c only:
 *          no Vulkan, no engine instance, no allocation. Covers one rule per case:
 *          valid layouts (empty, push constant ranges, set layouts, bindings, types,
 *          counts), NULL arrays, too many ranges/sets/bindings, bad stages,
 *          unsupported stages (COMPUTE, GEOMETRY, TESSELLATION_*), bad ranges (alignment,
 *          size, bounds, overflow), shared stages, no engine push split rule (API v10), bad bindings,
 *          duplicate bindings, bad types, count 0, checking order (ranges before sets),
 *          GPU descriptor limits (per stage, per layout,
 *          resources excluding samplers, colour attachment counting on fragment only,
 *          overflow guard), and status mapping.
 *
 * @par Français
 *          Tests unitaires du validateur pur des descriptions de pipeline layout :
 *          une règle par cas, sans Vulkan ni allocation.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "rendering/description/pipeline_layout_description.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

static uint32_t stage_bit(abyssal_engine_shader_stage stage)
{
	return ABYSSAL_SHADER_STAGE_BIT(stage);
}

static void test_valid_layouts(int* failures)
{
	abyssal_engine_pipeline_layout_desc desc = { 0 };
	abyssal_engine_push_constant_range push_ranges[2];
	abyssal_engine_descriptor_set_layout_desc set_layouts[4];
	abyssal_engine_descriptor_binding bindings[16];
	uint32_t i = 0;

	/* 1. Empty layout (all zero) */
	CHECK(PIPELINE_LAYOUT_CHECK_OK == pipeline_layout_desc_check(&desc), "empty layout");

	/* 2. Vertex range {VERTEX, 0, 8} */
	push_ranges[0].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	push_ranges[0].offset = 0;
	push_ranges[0].size = 8;
	desc.push_constant_ranges = push_ranges;
	desc.push_constant_range_count = 1;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == pipeline_layout_desc_check(&desc), "vertex range {VERTEX, 0, 8}");

	/* 3. VERTEX | FRAGMENT range {0, 16} */
	push_ranges[0].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX) | stage_bit(ABYSSAL_SHADER_STAGE_FRAGMENT);
	push_ranges[0].offset = 0;
	push_ranges[0].size = 16;
	desc.push_constant_range_count = 1;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == pipeline_layout_desc_check(&desc), "VERTEX|FRAGMENT range {0, 16}");

	/* 4. Vertex {0, 8} + fragment {16, 16} (disjoint) */
	push_ranges[0].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	push_ranges[0].offset = 0;
	push_ranges[0].size = 8;
	push_ranges[1].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_FRAGMENT);
	push_ranges[1].offset = 16;
	push_ranges[1].size = 16;
	desc.push_constant_range_count = 2;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == pipeline_layout_desc_check(&desc), "vertex {0,8} + fragment {16,16}");

	/* 5. Vertex {0, 8} + fragment {0, 8} (two ranges both covering [0, 8)) */
	push_ranges[0].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	push_ranges[0].offset = 0;
	push_ranges[0].size = 8;
	push_ranges[1].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_FRAGMENT);
	push_ranges[1].offset = 0;
	push_ranges[1].size = 8;
	desc.push_constant_range_count = 2;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == pipeline_layout_desc_check(&desc), "vertex {0,8} + fragment {0,8} covering engine bytes");

	/* Reset push ranges */
	desc.push_constant_ranges = NULL;
	desc.push_constant_range_count = 0;

	/* 6. Set with 0 bindings (bindings NULL, count 0) */
	set_layouts[0].bindings = NULL;
	set_layouts[0].binding_count = 0;
	desc.set_layouts = set_layouts;
	desc.set_layout_count = 1;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == pipeline_layout_desc_check(&desc), "set with 0 bindings");

	/* 7. 4 sets (ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS) */
	set_layouts[0].bindings = NULL;
	set_layouts[0].binding_count = 0;
	set_layouts[1].bindings = NULL;
	set_layouts[1].binding_count = 0;
	set_layouts[2].bindings = NULL;
	set_layouts[2].binding_count = 0;
	set_layouts[3].bindings = NULL;
	set_layouts[3].binding_count = 0;
	desc.set_layout_count = ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == pipeline_layout_desc_check(&desc), "4 descriptor sets");

	/* 8. Set with 16 bindings numbered 0..15 in reverse order, all 5 descriptor types */
	for(i = 0; i < ABYSSAL_ENGINE_MAX_SET_BINDINGS; i++)
	{
		bindings[i].binding = ABYSSAL_ENGINE_MAX_SET_BINDINGS - 1 - i;
		bindings[i].type = (abyssal_engine_descriptor_type)(i % ABYSSAL_DESCRIPTOR_TYPE_COUNT);
		bindings[i].count = (i == 0) ? 1000u : 1u; /* test count 1000 and binding number 15 */
		bindings[i].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX) | stage_bit(ABYSSAL_SHADER_STAGE_FRAGMENT);
	}
	set_layouts[0].bindings = bindings;
	set_layouts[0].binding_count = ABYSSAL_ENGINE_MAX_SET_BINDINGS;
	desc.set_layout_count = 1;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == pipeline_layout_desc_check(&desc), "set with 16 reverse bindings, all types, count 1000, binding 15");

	printf("  ok valid layouts\n");
}

static void test_null_arrays(int* failures)
{
	abyssal_engine_pipeline_layout_desc desc = { 0 };
	abyssal_engine_push_constant_range pr = { 0 };
	abyssal_engine_descriptor_set_layout_desc sl = { 0 };

	/* ranges NULL with count 1 */
	desc.push_constant_ranges = NULL;
	desc.push_constant_range_count = 1;
	desc.set_layouts = NULL;
	desc.set_layout_count = 0;
	CHECK(PIPELINE_LAYOUT_CHECK_NULL_ARRAY == pipeline_layout_desc_check(&desc), "ranges NULL with count 1");

	/* set_layouts NULL with count 1 */
	desc.push_constant_ranges = NULL;
	desc.push_constant_range_count = 0;
	desc.set_layouts = NULL;
	desc.set_layout_count = 1;
	CHECK(PIPELINE_LAYOUT_CHECK_NULL_ARRAY == pipeline_layout_desc_check(&desc), "set_layouts NULL with count 1");

	/* bindings NULL with binding_count 1 */
	pr.stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	pr.offset = 0;
	pr.size = 8;
	desc.push_constant_ranges = &pr;
	desc.push_constant_range_count = 1;

	sl.bindings = NULL;
	sl.binding_count = 1;
	desc.set_layouts = &sl;
	desc.set_layout_count = 1;
	CHECK(PIPELINE_LAYOUT_CHECK_NULL_ARRAY == pipeline_layout_desc_check(&desc), "bindings NULL with binding_count 1");

	printf("  ok NULL arrays\n");
}

static void test_too_many(int* failures)
{
	abyssal_engine_pipeline_layout_desc desc = { 0 };
	abyssal_engine_push_constant_range pr[ABYSSAL_ENGINE_MAX_PUSH_CONSTANT_RANGES + 1];
	abyssal_engine_descriptor_set_layout_desc sl[ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS + 1];
	abyssal_engine_descriptor_binding b[ABYSSAL_ENGINE_MAX_SET_BINDINGS + 1];
	uint32_t i = 0;

	/* Too many push constant ranges */
	for(i = 0; i <= ABYSSAL_ENGINE_MAX_PUSH_CONSTANT_RANGES; i++)
	{
		pr[i].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
		pr[i].offset = i * 4;
		pr[i].size = 4;
	}
	desc.push_constant_ranges = pr;
	desc.push_constant_range_count = ABYSSAL_ENGINE_MAX_PUSH_CONSTANT_RANGES + 1;
	desc.set_layout_count = 0;
	CHECK(PIPELINE_LAYOUT_CHECK_TOO_MANY_RANGES == pipeline_layout_desc_check(&desc), "too many push constant ranges");

	/* Too many sets */
	desc.push_constant_ranges = NULL;
	desc.push_constant_range_count = 0;
	for(i = 0; i <= ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS; i++)
	{
		sl[i].bindings = NULL;
		sl[i].binding_count = 0;
	}
	desc.set_layouts = sl;
	desc.set_layout_count = ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS + 1;
	CHECK(PIPELINE_LAYOUT_CHECK_TOO_MANY_SETS == pipeline_layout_desc_check(&desc), "too many descriptor sets");

	/* Too many bindings */
	for(i = 0; i <= ABYSSAL_ENGINE_MAX_SET_BINDINGS; i++)
	{
		b[i].binding = i % ABYSSAL_ENGINE_MAX_SET_BINDINGS;
		b[i].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER;
		b[i].count = 1;
		b[i].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	}
	sl[0].bindings = b;
	sl[0].binding_count = ABYSSAL_ENGINE_MAX_SET_BINDINGS + 1;
	desc.set_layout_count = 1;
	CHECK(PIPELINE_LAYOUT_CHECK_TOO_MANY_BINDINGS == pipeline_layout_desc_check(&desc), "too many set bindings");

	printf("  ok too many (ranges, sets, bindings)\n");
}

static void test_bad_stages(int* failures)
{
	abyssal_engine_pipeline_layout_desc desc = { 0 };
	abyssal_engine_push_constant_range pr = { 0 };
	abyssal_engine_descriptor_set_layout_desc sl = { 0 };
	abyssal_engine_descriptor_binding b = { 0 };

	/* Range stage_flags 0 */
	pr.stage_flags = 0;
	pr.offset = 0;
	pr.size = 8;
	desc.push_constant_ranges = &pr;
	desc.push_constant_range_count = 1;
	CHECK(PIPELINE_LAYOUT_CHECK_BAD_STAGES == pipeline_layout_desc_check(&desc), "range stage_flags 0");

	/* Range stage_flags out of range (bit ABYSSAL_SHADER_STAGE_COUNT set, e.g. 1u << 6) */
	pr.stage_flags = 1u << ABYSSAL_SHADER_STAGE_COUNT;
	CHECK(PIPELINE_LAYOUT_CHECK_BAD_STAGES == pipeline_layout_desc_check(&desc), "range stage_flags out of range");

	/* Binding stage_flags 0 */
	desc.push_constant_range_count = 0;
	b.binding = 0;
	b.type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER;
	b.count = 1;
	b.stage_flags = 0;
	sl.bindings = &b;
	sl.binding_count = 1;
	desc.set_layouts = &sl;
	desc.set_layout_count = 1;
	CHECK(PIPELINE_LAYOUT_CHECK_BAD_STAGES == pipeline_layout_desc_check(&desc), "binding stage_flags 0");

	/* Binding stage_flags out of range */
	b.stage_flags = 1u << ABYSSAL_SHADER_STAGE_COUNT;
	CHECK(PIPELINE_LAYOUT_CHECK_BAD_STAGES == pipeline_layout_desc_check(&desc), "binding stage_flags out of range");

	printf("  ok bad stages\n");
}

static void test_unsupported_stages(int* failures)
{
	abyssal_engine_pipeline_layout_desc desc = { 0 };
	abyssal_engine_push_constant_range pr = { 0 };
	abyssal_engine_descriptor_set_layout_desc sl = { 0 };
	abyssal_engine_descriptor_binding b = { 0 };

	const abyssal_engine_shader_stage unsupported[] = {
		ABYSSAL_SHADER_STAGE_COMPUTE, ABYSSAL_SHADER_STAGE_GEOMETRY,
		ABYSSAL_SHADER_STAGE_TESSELLATION_CONTROL, ABYSSAL_SHADER_STAGE_TESSELLATION_EVALUATION
	};
	size_t i = 0;

	for(i = 0; i < sizeof(unsupported) / sizeof(unsupported[0]); i++)
	{
		char msg[96];
		/* Unsupported stage in range */
		pr.stage_flags = stage_bit(unsupported[i]);
		pr.offset = 0;
		pr.size = 8;
		desc.push_constant_ranges = &pr;
		desc.push_constant_range_count = 1;
		desc.set_layout_count = 0;
		snprintf(msg, sizeof(msg), "unsupported stage %d in push range", (int)unsupported[i]);
		CHECK(PIPELINE_LAYOUT_CHECK_UNSUPPORTED_STAGE == pipeline_layout_desc_check(&desc), msg);
		CHECK(GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION == pipeline_layout_check_status(PIPELINE_LAYOUT_CHECK_UNSUPPORTED_STAGE), msg);

		/* Unsupported stage in binding */
		desc.push_constant_range_count = 0;
		b.binding = 0;
		b.type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER;
		b.count = 1;
		b.stage_flags = stage_bit(unsupported[i]);
		sl.bindings = &b;
		sl.binding_count = 1;
		desc.set_layouts = &sl;
		desc.set_layout_count = 1;
		snprintf(msg, sizeof(msg), "unsupported stage %d in binding", (int)unsupported[i]);
		CHECK(PIPELINE_LAYOUT_CHECK_UNSUPPORTED_STAGE == pipeline_layout_desc_check(&desc), msg);
	}

	printf("  ok unsupported stages\n");
}

static void test_bad_ranges(int* failures)
{
	abyssal_engine_pipeline_layout_desc desc = { 0 };
	abyssal_engine_push_constant_range pr = { 0 };
	desc.push_constant_ranges = &pr;
	desc.push_constant_range_count = 1;
	pr.stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);

	/* Offset 2 (not multiple of 4) */
	pr.offset = 2;
	pr.size = 8;
	CHECK(PIPELINE_LAYOUT_CHECK_BAD_RANGE == pipeline_layout_desc_check(&desc), "offset 2 (not multiple of 4)");

	/* Size 6 (not multiple of 4) */
	pr.offset = 0;
	pr.size = 6;
	CHECK(PIPELINE_LAYOUT_CHECK_BAD_RANGE == pipeline_layout_desc_check(&desc), "size 6 (not multiple of 4)");

	/* Size 0 */
	pr.offset = 0;
	pr.size = 0;
	CHECK(PIPELINE_LAYOUT_CHECK_BAD_RANGE == pipeline_layout_desc_check(&desc), "size 0");

	/* Offset 0 size 132 (> MAX_PUSH_CONSTANT_BYTES) */
	pr.offset = 0;
	pr.size = 132;
	CHECK(PIPELINE_LAYOUT_CHECK_BAD_RANGE == pipeline_layout_desc_check(&desc), "offset 0 size 132");

	/* Offset 124 size 8 (end 132 > 128) */
	pr.offset = 124;
	pr.size = 8;
	CHECK(PIPELINE_LAYOUT_CHECK_BAD_RANGE == pipeline_layout_desc_check(&desc), "offset 124 size 8");

	/* Offset 0xFFFFFFFC size 8 (overflow guard) */
	pr.offset = 0xFFFFFFFC;
	pr.size = 8;
	CHECK(PIPELINE_LAYOUT_CHECK_BAD_RANGE == pipeline_layout_desc_check(&desc), "overflow offset 0xFFFFFFFC size 8");

	/* Offset 128 size 4 (offset == MAX) */
	pr.offset = 128;
	pr.size = 4;
	CHECK(PIPELINE_LAYOUT_CHECK_BAD_RANGE == pipeline_layout_desc_check(&desc), "offset 128 size 4");

	/* Valid edge: offset 120 size 8 */
	pr.offset = 120;
	pr.size = 8;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == pipeline_layout_desc_check(&desc), "valid edge offset 120 size 8");

	/* Valid edge: offset 0 size 128 */
	pr.offset = 0;
	pr.size = 128;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == pipeline_layout_desc_check(&desc), "valid edge offset 0 size 128");

	printf("  ok bad ranges\n");
}

static void test_shared_stage(int* failures)
{
	abyssal_engine_pipeline_layout_desc desc = { 0 };
	abyssal_engine_push_constant_range pr[2];
	desc.push_constant_ranges = pr;
	desc.push_constant_range_count = 2;

	pr[0].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	pr[0].offset = 0;
	pr[0].size = 8;

	pr[1].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX) | stage_bit(ABYSSAL_SHADER_STAGE_FRAGMENT);
	pr[1].offset = 16;
	pr[1].size = 4;

	CHECK(PIPELINE_LAYOUT_CHECK_SHARED_STAGE == pipeline_layout_desc_check(&desc), "shared stage VERTEX in two ranges");

	printf("  ok shared stage\n");
}

/** API v10: the engine no longer pushes [0,8) itself, so a range that only partly covers it is valid. */
static void test_no_engine_push_split_rule(int* failures)
{
	abyssal_engine_pipeline_layout_desc desc = { 0 };
	abyssal_engine_push_constant_range pr[2];
	desc.push_constant_ranges = pr;

	/* Vertex {0, 8} + fragment {4, 8}: refused before API v10 (engine push split) */
	desc.push_constant_range_count = 2;
	pr[0].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	pr[0].offset = 0;
	pr[0].size = 8;
	pr[1].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_FRAGMENT);
	pr[1].offset = 4;
	pr[1].size = 8;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == pipeline_layout_desc_check(&desc), "vertex {0,8} + fragment {4,8}: valid (no engine push since API v10)");

	/* Vertex {0, 8} + fragment {0, 4}: refused before API v10 */
	pr[1].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_FRAGMENT);
	pr[1].offset = 0;
	pr[1].size = 4;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == pipeline_layout_desc_check(&desc), "vertex {0,8} + fragment {0,4}: valid (no engine push since API v10)");

	/* NOT split (valid): vertex {0, 4} + fragment {0, 8}  */
	desc.push_constant_range_count = 2;
	pr[0].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	pr[0].offset = 0;
	pr[0].size = 4;
	pr[1].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_FRAGMENT);
	pr[1].offset = 0;
	pr[1].size = 8;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == pipeline_layout_desc_check(&desc), "vertex {0,4} + fragment {0,8} (no engine push, valid)");

	/* Fragment-only {0, 8} -> valid */
	desc.push_constant_range_count = 1;
	pr[0].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_FRAGMENT);
	pr[0].offset = 0;
	pr[0].size = 8;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == pipeline_layout_desc_check(&desc), "fragment-only {0,8}, valid");

	printf("  ok no engine push split rule (API v10)\n");
}

static void test_bindings_and_types(int* failures)
{
	abyssal_engine_pipeline_layout_desc desc = { 0 };
	abyssal_engine_descriptor_set_layout_desc sl = { 0 };
	abyssal_engine_descriptor_binding b[2];

	desc.set_layouts = &sl;
	desc.set_layout_count = 1;
	sl.bindings = b;
	sl.binding_count = 1;

	/* Binding 16 (>= ABYSSAL_ENGINE_MAX_SET_BINDINGS) */
	b[0].binding = ABYSSAL_ENGINE_MAX_SET_BINDINGS;
	b[0].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER;
	b[0].count = 1;
	b[0].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	CHECK(PIPELINE_LAYOUT_CHECK_BAD_BINDING == pipeline_layout_desc_check(&desc), "binding 16 (bad binding)");

	/* Duplicate binding (binding 3 twice, non adjacent) */
	sl.binding_count = 2;
	b[0].binding = 3;
	b[0].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER;
	b[0].count = 1;
	b[0].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);

	b[1].binding = 3;
	b[1].type = ABYSSAL_DESCRIPTOR_STORAGE_BUFFER;
	b[1].count = 1;
	b[1].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_FRAGMENT);
	CHECK(PIPELINE_LAYOUT_CHECK_DUPLICATE_BINDING == pipeline_layout_desc_check(&desc), "duplicate binding 3");

	/* Bad type (ABYSSAL_DESCRIPTOR_TYPE_COUNT cast) */
	sl.binding_count = 1;
	b[0].binding = 0;
	b[0].type = (abyssal_engine_descriptor_type)ABYSSAL_DESCRIPTOR_TYPE_COUNT;
	b[0].count = 1;
	b[0].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	CHECK(PIPELINE_LAYOUT_CHECK_BAD_TYPE == pipeline_layout_desc_check(&desc), "bad descriptor type");

	/* Bad count (count 0) */
	b[0].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER;
	b[0].count = 0;
	CHECK(PIPELINE_LAYOUT_CHECK_BAD_COUNT == pipeline_layout_desc_check(&desc), "descriptor count 0");

	printf("  ok bindings and types (bad binding, duplicate, bad type, count 0)\n");
}

static void test_checking_order(int* failures)
{
	abyssal_engine_pipeline_layout_desc desc = { 0 };
	abyssal_engine_push_constant_range pr = { 0 };
	abyssal_engine_descriptor_set_layout_desc sl = { 0 };
	abyssal_engine_descriptor_binding b = { 0 };

	/* Layout with both a bad range and a bad binding returns the range error (ranges checked first) */
	pr.stage_flags = 0; /* bad range */
	pr.offset = 0;
	pr.size = 8;
	desc.push_constant_ranges = &pr;
	desc.push_constant_range_count = 1;

	b.binding = ABYSSAL_ENGINE_MAX_SET_BINDINGS; /* bad binding */
	b.type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER;
	b.count = 1;
	b.stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	sl.bindings = &b;
	sl.binding_count = 1;
	desc.set_layouts = &sl;
	desc.set_layout_count = 1;

	CHECK(PIPELINE_LAYOUT_CHECK_BAD_STAGES == pipeline_layout_desc_check(&desc), "checking order: range error returned before set error");

	printf("  ok checking order\n");
}

static void test_pipeline_layout_limits(int* failures)
{
	abyssal_engine_pipeline_layout_desc desc = { 0 };
	abyssal_engine_descriptor_set_layout_desc sl[2];
	abyssal_engine_descriptor_binding bindings_a[2];
	abyssal_engine_descriptor_binding bindings_b[1];
	pipeline_layout_limits limits;
	uint32_t type = 0;

	/* Setup generous limits */
	for(type = 0; type < ABYSSAL_DESCRIPTOR_TYPE_COUNT; type++)
	{
		limits.max_per_stage_descriptors[type] = 1000;
		limits.max_per_layout_descriptors[type] = 1000;
	}
	limits.max_per_stage_resources = 1000;

	/* Set up layout with two sets */
	desc.set_layouts = sl;
	desc.set_layout_count = 2;

	sl[0].bindings = bindings_a;
	sl[0].binding_count = 2;
	bindings_a[0].binding = 0;
	bindings_a[0].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER;
	bindings_a[0].count = 3;
	bindings_a[0].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_FRAGMENT);

	bindings_a[1].binding = 1;
	bindings_a[1].type = ABYSSAL_DESCRIPTOR_SAMPLER;
	bindings_a[1].count = 10;
	bindings_a[1].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_FRAGMENT);

	sl[1].bindings = bindings_b;
	sl[1].binding_count = 1;
	bindings_b[0].binding = 0;
	bindings_b[0].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER;
	bindings_b[0].count = 2;
	bindings_b[0].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);

	/* 1. OK case */
	CHECK(PIPELINE_LAYOUT_CHECK_OK == pipeline_layout_check_limits(&desc, &limits), "limits OK case");

	/* 2. Per-layout limit exceeded for one type (two sets summing above limit) */
	limits.max_per_layout_descriptors[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER] = 4; /* total uniform count is 3 + 2 = 5 */
	CHECK(PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT == pipeline_layout_check_limits(&desc, &limits), "per-layout limit exceeded");

	/* Restore layout limit */
	limits.max_per_layout_descriptors[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER] = 1000;

	/* 3. Per-stage limit exceeded */
	limits.max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER] = 2; /* fragment has 3 uniform buffers */
	CHECK(PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT == pipeline_layout_check_limits(&desc, &limits), "per-stage descriptor limit exceeded");
	limits.max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER] = 1000;

	/* 4. Max per-stage resources exceeded where samplers must NOT count */
	/* Fragment has 3 uniform buffers + 10 samplers + 1 colour attachment = 14 resources (excluding samplers: 3 + 1 = 4).
	   With max_per_stage_resources = 4, 3 uniform + 1 colour attachment = 4 -> OK. */
	limits.max_per_stage_resources = 4;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == pipeline_layout_check_limits(&desc, &limits), "resources limit 4 with 3 uniforms + 10 samplers + 1 colour attachment -> OK (samplers excluded)");

	/* If 4 uniform buffers on fragment -> 4 uniform + 1 colour = 5 > 4 -> DEVICE_LIMIT */
	bindings_a[0].count = 4;
	CHECK(PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT == pipeline_layout_check_limits(&desc, &limits), "resources limit exceeded when 4 uniform buffers on fragment");
	bindings_a[0].count = 3; /* reset */

	/* 5. On vertex the colour attachment does not count (4 uniform on vertex with resources limit 4 -> OK) */
	bindings_b[0].count = 4; /* vertex has 4 uniform buffers, resources limit 4 -> OK (no colour attachment on vertex) */
	limits.max_per_stage_resources = 4;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == pipeline_layout_check_limits(&desc, &limits), "vertex 4 uniforms with resources limit 4 -> OK (no colour attachment)");
	bindings_b[0].count = 2; /* reset */

	/* 6. Huge counts (0xFFFFFFFF in two bindings) do not overflow: with every limit at
	      0xFFFFFFFF a 32-bit sum (wrapping to 0xFFFFFFFE / 0) would pass; 64-bit sums do not */
	bindings_a[0].count = 0xFFFFFFFF;
	bindings_b[0].count = 0xFFFFFFFF;
	for(type = 0; type < ABYSSAL_DESCRIPTOR_TYPE_COUNT; type++)
	{
		limits.max_per_stage_descriptors[type] = 0xFFFFFFFFu;
		limits.max_per_layout_descriptors[type] = 0xFFFFFFFFu;
	}
	limits.max_per_stage_resources = 0xFFFFFFFFu;
	CHECK(PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT == pipeline_layout_check_limits(&desc, &limits), "huge counts 0xFFFFFFFF do not overflow, returns DEVICE_LIMIT");

	printf("  ok pipeline_layout_check_limits\n");
}

/** Every per-stage and per-layout limit at 1000, resources at 1000: nothing refused. */
static void limits_generous(pipeline_layout_limits* limits)
{
	uint32_t type = 0;
	for(type = 0; type < ABYSSAL_DESCRIPTOR_TYPE_COUNT; type++)
	{
		limits->max_per_stage_descriptors[type] = 1000;
		limits->max_per_layout_descriptors[type] = 1000;
	}
	limits->max_per_stage_resources = 1000;
}

/** Fill one binding. */
static void bind(abyssal_engine_descriptor_binding* b, uint32_t number, abyssal_engine_descriptor_type type,
                 uint32_t count, uint32_t stage_flags)
{
	b->binding = number;
	b->type = type;
	b->count = count;
	b->stage_flags = stage_flags;
}

/** One set holding the given bindings, checked against the limits. */
static pipeline_layout_check check_one_set(abyssal_engine_descriptor_binding* bindings, uint32_t count,
                                           const pipeline_layout_limits* limits)
{
	abyssal_engine_descriptor_set_layout_desc sl = { 0 };
	abyssal_engine_pipeline_layout_desc desc = { 0 };
	sl.bindings = bindings;
	sl.binding_count = count;
	desc.set_layouts = &sl;
	desc.set_layout_count = 1;
	return pipeline_layout_check_limits(&desc, limits);
}

/** Vulkan 1.1 groups: uniform (static + dynamic), samplers, sampled images (combined in both), resources. */
static void test_descriptor_groups(int* failures)
{
	abyssal_engine_descriptor_binding b[3];
	pipeline_layout_limits limits;
	uint32_t type = 0;
	const uint32_t vert = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	const uint32_t frag = stage_bit(ABYSSAL_SHADER_STAGE_FRAGMENT);
	abyssal_engine_descriptor_set_layout_desc sl[2];
	abyssal_engine_pipeline_layout_desc desc = { 0 };

	/* 1. Per-stage uniform group: 3 static + 2 dynamic on FRAGMENT = 5 */
	bind(&b[0], 0, ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER, 3, frag);
	bind(&b[1], 1, ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC, 2, frag);
	limits_generous(&limits);
	limits.max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER] = 5;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == check_one_set(b, 2, &limits), "per-stage UB+UBD = 5 with limit 5 accepted");
	limits.max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER] = 4;
	CHECK(PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT == check_one_set(b, 2, &limits), "per-stage UB+UBD = 5 with limit 4 refused");

	/* 1b. Dynamic alone counts in the per-stage uniform group (limit 5 OK, 4 refused) */
	bind(&b[0], 0, ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC, 5, vert);
	limits.max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER] = 5;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == check_one_set(b, 1, &limits), "per-stage UBD 5 with UB limit 5 accepted");
	limits.max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER] = 4;
	CHECK(PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT == check_one_set(b, 1, &limits), "per-stage UBD 5 with UB limit 4 refused");

	/* 2. Per-layout uniform groups over two sets: static 1 (set 0) + dynamic 3 (set 1) */
	limits_generous(&limits);
	bind(&b[0], 0, ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER, 1, vert);
	bind(&b[1], 0, ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC, 3, vert);
	sl[0].bindings = &b[0];
	sl[0].binding_count = 1;
	sl[1].bindings = &b[1];
	sl[1].binding_count = 1;
	desc.set_layouts = sl;
	desc.set_layout_count = 2;
	limits.max_per_layout_descriptors[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER] = 4;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == pipeline_layout_check_limits(&desc, &limits), "per-layout UB+UBD = 4 across sets with limit 4 accepted");
	limits.max_per_layout_descriptors[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER] = 3;
	CHECK(PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT == pipeline_layout_check_limits(&desc, &limits), "per-layout UB+UBD = 4 with limit 3 refused (dynamic in the group)");
	/* Dynamic alone against its own per-layout limit: 3 accepted, 2 refused */
	limits.max_per_layout_descriptors[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER] = 1000;
	limits.max_per_layout_descriptors[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC] = 3;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == pipeline_layout_check_limits(&desc, &limits), "per-layout UBD 3 with dynamic limit 3 accepted");
	limits.max_per_layout_descriptors[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC] = 2;
	CHECK(PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT == pipeline_layout_check_limits(&desc, &limits), "per-layout UBD 3 with dynamic limit 2 refused");
	desc.set_layouts = NULL;
	desc.set_layout_count = 0;

	/* 3. Samplers: SAMPLER 4 + COMBINED 3 on FRAGMENT = 7 (combined counted in the sampler group) */
	bind(&b[0], 0, ABYSSAL_DESCRIPTOR_SAMPLER, 4, frag);
	bind(&b[1], 1, ABYSSAL_DESCRIPTOR_COMBINED_IMAGE_SAMPLER, 3, frag);
	limits_generous(&limits);
	limits.max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_SAMPLER] = 7;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == check_one_set(b, 2, &limits), "per-stage SAMPLER+COMBINED = 7 with limit 7 accepted");
	limits.max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_SAMPLER] = 6;
	CHECK(PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT == check_one_set(b, 2, &limits), "per-stage SAMPLER+COMBINED = 7 with limit 6 refused");
	limits_generous(&limits);
	limits.max_per_layout_descriptors[ABYSSAL_DESCRIPTOR_SAMPLER] = 7;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == check_one_set(b, 2, &limits), "per-layout SAMPLER+COMBINED = 7 with limit 7 accepted");
	limits.max_per_layout_descriptors[ABYSSAL_DESCRIPTOR_SAMPLER] = 6;
	CHECK(PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT == check_one_set(b, 2, &limits), "per-layout SAMPLER+COMBINED = 7 with limit 6 refused");
	/* Combined alone against the sampler limit: 3 accepted, 2 refused */
	bind(&b[0], 0, ABYSSAL_DESCRIPTOR_COMBINED_IMAGE_SAMPLER, 3, frag);
	limits_generous(&limits);
	limits.max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_SAMPLER] = 3;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == check_one_set(b, 1, &limits), "combined 3 with sampler limit 3 accepted");
	limits.max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_SAMPLER] = 2;
	CHECK(PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT == check_one_set(b, 1, &limits), "combined 3 with sampler limit 2 refused");
	/* Plain samplers are not in the sampled image group */
	bind(&b[0], 0, ABYSSAL_DESCRIPTOR_SAMPLER, 4, frag);
	limits_generous(&limits);
	limits.max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_SAMPLED_IMAGE] = 0;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == check_one_set(b, 1, &limits), "plain sampler 4 not counted against sampled image limit 0");

	/* 4. Sampled images: SAMPLED 2 + COMBINED 3 on FRAGMENT = 5 (combined counted in the sampled group) */
	bind(&b[0], 0, ABYSSAL_DESCRIPTOR_SAMPLED_IMAGE, 2, frag);
	bind(&b[1], 1, ABYSSAL_DESCRIPTOR_COMBINED_IMAGE_SAMPLER, 3, frag);
	limits_generous(&limits);
	limits.max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_SAMPLED_IMAGE] = 5;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == check_one_set(b, 2, &limits), "per-stage SAMPLED+COMBINED = 5 with limit 5 accepted");
	limits.max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_SAMPLED_IMAGE] = 4;
	CHECK(PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT == check_one_set(b, 2, &limits), "per-stage SAMPLED+COMBINED = 5 with limit 4 refused");
	limits_generous(&limits);
	limits.max_per_layout_descriptors[ABYSSAL_DESCRIPTOR_SAMPLED_IMAGE] = 5;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == check_one_set(b, 2, &limits), "per-layout SAMPLED+COMBINED = 5 with limit 5 accepted");
	limits.max_per_layout_descriptors[ABYSSAL_DESCRIPTOR_SAMPLED_IMAGE] = 4;
	CHECK(PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT == check_one_set(b, 2, &limits), "per-layout SAMPLED+COMBINED = 5 with limit 4 refused");
	/* Combined alone against the sampled image limit: 3 accepted, 2 refused */
	bind(&b[0], 0, ABYSSAL_DESCRIPTOR_COMBINED_IMAGE_SAMPLER, 3, frag);
	limits_generous(&limits);
	limits.max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_SAMPLED_IMAGE] = 3;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == check_one_set(b, 1, &limits), "combined 3 with sampled image limit 3 accepted");
	limits.max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_SAMPLED_IMAGE] = 2;
	CHECK(PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT == check_one_set(b, 1, &limits), "combined 3 with sampled image limit 2 refused");

	/* 5. Combined counted ONCE in per-stage resources: COMBINED 4 on VERTEX (no colour attachment) */
	bind(&b[0], 0, ABYSSAL_DESCRIPTOR_COMBINED_IMAGE_SAMPLER, 4, vert);
	limits_generous(&limits);
	limits.max_per_stage_resources = 4;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == check_one_set(b, 1, &limits), "combined 4 on vertex, resources 4 accepted (counted once)");
	limits.max_per_stage_resources = 3;
	CHECK(PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT == check_one_set(b, 1, &limits), "combined 4 on vertex, resources 3 refused");
	/* And with the fragment colour attachment: COMBINED 4 + 1 = 5 */
	bind(&b[0], 0, ABYSSAL_DESCRIPTOR_COMBINED_IMAGE_SAMPLER, 4, frag);
	limits.max_per_stage_resources = 5;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == check_one_set(b, 1, &limits), "combined 4 on fragment + colour, resources 5 accepted");
	limits.max_per_stage_resources = 4;
	CHECK(PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT == check_one_set(b, 1, &limits), "combined 4 on fragment + colour, resources 4 refused");

	/* 6. Dynamic UBO counts in per-stage resources; plain samplers do not: SAMPLER 10 + UBD 3 on VERTEX */
	bind(&b[0], 0, ABYSSAL_DESCRIPTOR_SAMPLER, 10, vert);
	bind(&b[1], 1, ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC, 3, vert);
	limits_generous(&limits);
	limits.max_per_stage_resources = 3;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == check_one_set(b, 2, &limits), "SAMPLER 10 + UBD 3 on vertex, resources 3 accepted");
	limits.max_per_stage_resources = 2;
	CHECK(PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT == check_one_set(b, 2, &limits), "SAMPLER 10 + UBD 3 on vertex, resources 2 refused");

	/* 7. A binding visible to two stages counts in both stages.
	      Binding 0: UB 3 on VERTEX|FRAGMENT; binding 1: UB 1 on FRAGMENT -> vertex 3, fragment 4 */
	bind(&b[0], 0, ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER, 3, vert | frag);
	bind(&b[1], 1, ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER, 1, frag);
	limits_generous(&limits);
	limits.max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER] = 4;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == check_one_set(b, 2, &limits), "shared UB: fragment 4 with stage limit 4 accepted");
	limits.max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER] = 3;
	CHECK(PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT == check_one_set(b, 2, &limits), "shared UB: fragment 4 with stage limit 3 refused");

	/* 8. Storage buffers and storage images unchanged (own limits, not in the uniform group) */
	bind(&b[0], 0, ABYSSAL_DESCRIPTOR_STORAGE_BUFFER, 4, frag);
	bind(&b[1], 1, ABYSSAL_DESCRIPTOR_STORAGE_IMAGE, 2, frag);
	limits_generous(&limits);
	limits.max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_STORAGE_BUFFER] = 4;
	limits.max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER] = 0;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == check_one_set(b, 2, &limits), "storage buffer 4 accepted with uniform limit 0");
	limits.max_per_stage_descriptors[ABYSSAL_DESCRIPTOR_STORAGE_BUFFER] = 3;
	CHECK(PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT == check_one_set(b, 2, &limits), "storage buffer 4 with limit 3 refused");
	limits_generous(&limits);
	limits.max_per_layout_descriptors[ABYSSAL_DESCRIPTOR_STORAGE_IMAGE] = 2;
	CHECK(PIPELINE_LAYOUT_CHECK_OK == check_one_set(b, 2, &limits), "storage image 2 with layout limit 2 accepted");
	limits.max_per_layout_descriptors[ABYSSAL_DESCRIPTOR_STORAGE_IMAGE] = 1;
	CHECK(PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT == check_one_set(b, 2, &limits), "storage image 2 with layout limit 1 refused");

	/* 9. 64-bit group sums: 0xFFFFFFFF uniform + 1 dynamic is 2^32, not 0 */
	bind(&b[0], 0, ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER, 0xFFFFFFFFu, vert);
	bind(&b[1], 1, ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC, 1, vert);
	for(type = 0; type < ABYSSAL_DESCRIPTOR_TYPE_COUNT; type++)
	{
		limits.max_per_stage_descriptors[type] = 0xFFFFFFFFu;
		limits.max_per_layout_descriptors[type] = 0xFFFFFFFFu;
	}
	limits.max_per_stage_resources = 0xFFFFFFFFu;
	CHECK(PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT == check_one_set(b, 2, &limits), "UB 0xFFFFFFFF + UBD 1 does not wrap, refused");
	/* Every group fits, but the resource total is 2^32: refused, not wrapped to 0 */
	bind(&b[0], 0, ABYSSAL_DESCRIPTOR_STORAGE_BUFFER, 0xFFFFFFFFu, vert);
	bind(&b[1], 1, ABYSSAL_DESCRIPTOR_STORAGE_IMAGE, 1, vert);
	CHECK(PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT == check_one_set(b, 2, &limits), "resources 0xFFFFFFFF + 1 do not wrap, refused");

	printf("  ok descriptor groups (uniform, samplers, sampled images, resources)\n");
}

static void test_status_mapping(int* failures)
{
	CHECK(RETURN_SUCCESS == pipeline_layout_check_status(PIPELINE_LAYOUT_CHECK_OK), "OK -> RETURN_SUCCESS");
	CHECK(GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION == pipeline_layout_check_status(PIPELINE_LAYOUT_CHECK_UNSUPPORTED_STAGE),
	      "UNSUPPORTED_STAGE -> GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION");
	CHECK(GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION == pipeline_layout_check_status(PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT),
	      "DEVICE_LIMIT -> GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION");
	CHECK(GRAPHICS_PIPELINE_LAYOUT_EXCEPTION == pipeline_layout_check_status(PIPELINE_LAYOUT_CHECK_NULL_ARRAY),
	      "NULL_ARRAY -> GRAPHICS_PIPELINE_LAYOUT_EXCEPTION");
	CHECK(GRAPHICS_PIPELINE_LAYOUT_EXCEPTION == pipeline_layout_check_status(PIPELINE_LAYOUT_CHECK_BAD_RANGE),
	      "BAD_RANGE -> GRAPHICS_PIPELINE_LAYOUT_EXCEPTION");
	CHECK(GRAPHICS_PIPELINE_LAYOUT_EXCEPTION == pipeline_layout_check_status(PIPELINE_LAYOUT_CHECK_TOO_MANY_SETS),
	      "TOO_MANY_SETS -> GRAPHICS_PIPELINE_LAYOUT_EXCEPTION");

	printf("  ok status mapping\n");
}

int main(void)
{
	int failure_count = 0;
	int* failures = &failure_count;

	printf("Abyssal Engine pipeline layout description tests\n");
	test_valid_layouts(failures);
	test_null_arrays(failures);
	test_too_many(failures);
	test_bad_stages(failures);
	test_unsupported_stages(failures);
	test_bad_ranges(failures);
	test_shared_stage(failures);
	test_no_engine_push_split_rule(failures);
	test_bindings_and_types(failures);
	test_checking_order(failures);
	test_pipeline_layout_limits(failures);
	test_descriptor_groups(failures);
	test_status_mapping(failures);

	if(0 != failure_count)
	{
		fprintf(stderr, "%d failure(s)\n", failure_count);
		return 1;
	}
	printf("All pipeline layout description tests passed\n");
	return 0;
}
