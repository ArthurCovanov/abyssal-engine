/**
 * @file    023_test_vertex_input_description.c
 * @brief   Unit tests of the pure vertex input description validator
 *          (rendering/description/vertex_input_description.h and .c).
 *
 * @details Linked with vertex_input_description.c only: no Vulkan, no engine
 *          instance, no allocation. Covers one rule per case: valid inputs
 *          (empty, interleaved vertex, multiple bindings, rates, exact stride end,
 *          no attributes, max 16 bindings/attributes, non-sorted order), format
 *          size table, invalid inputs (NULL arrays, too many bindings/attributes,
 *          bad binding/location numbers, duplicates, bad input rates, bad formats,
 *          undefined bindings, outside stride, overflow guards), checking order,
 *          GPU limits, and status mapping.
 *
 * @par Français
 *          Tests unitaires du validateur pur des descriptions d'entrées vertex :
 *          une règle par cas, sans Vulkan ni allocation.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "rendering/description/vertex_input_description.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

static void test_valid_inputs(int* failures)
{
	abyssal_engine_vertex_input_desc desc = { 0 };
	abyssal_engine_vertex_binding_desc bindings[16];
	abyssal_engine_vertex_attribute_desc attributes[16];
	uint32_t i = 0;

	/* 1. Empty vertex input (all zero) */
	CHECK(VERTEX_INPUT_CHECK_OK == vertex_input_desc_check(&desc), "empty vertex input");

	/* 2. One binding + one attribute */
	bindings[0].binding = 0;
	bindings[0].stride = 16;
	bindings[0].input_rate = ABYSSAL_VERTEX_INPUT_RATE_VERTEX;
	desc.bindings = bindings;
	desc.binding_count = 1;

	attributes[0].location = 0;
	attributes[0].binding = 0;
	attributes[0].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X4;
	attributes[0].offset = 0;
	desc.attributes = attributes;
	desc.attribute_count = 1;
	CHECK(VERTEX_INPUT_CHECK_OK == vertex_input_desc_check(&desc), "one binding + one attribute");

	/* 3. Interleaved vertex (pos FLOAT32X3 @0, normal FLOAT32X3 @12, uv FLOAT32X2 @24, colour UNORM8X4 @32, stride 36) */
	bindings[0].binding = 0;
	bindings[0].stride = 36;
	bindings[0].input_rate = ABYSSAL_VERTEX_INPUT_RATE_VERTEX;
	desc.bindings = bindings;
	desc.binding_count = 1;

	attributes[0].location = 0; attributes[0].binding = 0; attributes[0].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X3; attributes[0].offset = 0;
	attributes[1].location = 1; attributes[1].binding = 0; attributes[1].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X3; attributes[1].offset = 12;
	attributes[2].location = 2; attributes[2].binding = 0; attributes[2].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X2; attributes[2].offset = 24;
	attributes[3].location = 3; attributes[3].binding = 0; attributes[3].format = ABYSSAL_VERTEX_FORMAT_UNORM8X4; attributes[3].offset = 32;
	desc.attributes = attributes;
	desc.attribute_count = 4;
	CHECK(VERTEX_INPUT_CHECK_OK == vertex_input_desc_check(&desc), "interleaved vertex layout");

	/* 4. Two bindings (per-vertex + per-instance rate) with attributes on both */
	bindings[0].binding = 0; bindings[0].stride = 12; bindings[0].input_rate = ABYSSAL_VERTEX_INPUT_RATE_VERTEX;
	bindings[1].binding = 1; bindings[1].stride = 16; bindings[1].input_rate = ABYSSAL_VERTEX_INPUT_RATE_INSTANCE;
	desc.bindings = bindings;
	desc.binding_count = 2;

	attributes[0].location = 0; attributes[0].binding = 0; attributes[0].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X3; attributes[0].offset = 0;
	attributes[1].location = 1; attributes[1].binding = 1; attributes[1].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X4; attributes[1].offset = 0;
	desc.attributes = attributes;
	desc.attribute_count = 2;
	CHECK(VERTEX_INPUT_CHECK_OK == vertex_input_desc_check(&desc), "two bindings (vertex + instance) with attributes on both");

	/* 5. Attribute exactly at end of stride (offset + size == stride) */
	bindings[0].binding = 0; bindings[0].stride = 16; bindings[0].input_rate = ABYSSAL_VERTEX_INPUT_RATE_VERTEX;
	desc.bindings = bindings;
	desc.binding_count = 1;

	attributes[0].location = 0; attributes[0].binding = 0; attributes[0].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X4; attributes[0].offset = 0; /* ends at 16 == stride 16 */
	desc.attributes = attributes;
	desc.attribute_count = 1;
	CHECK(VERTEX_INPUT_CHECK_OK == vertex_input_desc_check(&desc), "attribute exactly at end of stride (offset 0 + size 16 == stride 16)");

	attributes[0].offset = 8; attributes[0].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X2; /* offset 8 + size 8 == 16 */
	CHECK(VERTEX_INPUT_CHECK_OK == vertex_input_desc_check(&desc), "attribute at middle to end of stride (offset 8 + size 8 == stride 16)");

	/* 6. Binding with no attribute */
	bindings[0].binding = 0; bindings[0].stride = 32; bindings[0].input_rate = ABYSSAL_VERTEX_INPUT_RATE_VERTEX;
	bindings[1].binding = 1; bindings[1].stride = 16; bindings[1].input_rate = ABYSSAL_VERTEX_INPUT_RATE_INSTANCE;
	desc.bindings = bindings;
	desc.binding_count = 2;
	desc.attributes = attributes;
	desc.attribute_count = 0; /* no attributes */
	CHECK(VERTEX_INPUT_CHECK_OK == vertex_input_desc_check(&desc), "bindings with no attributes");

	/* 7. 16 bindings (0..15) and 16 attributes (locations 0..15) in non-sorted order */
	for(i = 0; i < 16; i++)
	{
		bindings[i].binding = 15 - i;
		bindings[i].stride = 16;
		bindings[i].input_rate = ABYSSAL_VERTEX_INPUT_RATE_VERTEX;

		attributes[i].location = 15 - i;
		attributes[i].binding = 15 - i;
		attributes[i].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X4;
		attributes[i].offset = 0;
	}
	desc.bindings = bindings;
	desc.binding_count = 16;
	desc.attributes = attributes;
	desc.attribute_count = 16;
	CHECK(VERTEX_INPUT_CHECK_OK == vertex_input_desc_check(&desc), "16 bindings (0..15) and 16 attributes (0..15) in non-sorted order");

	printf("  ok valid inputs\n");
}

static void test_format_table(int* failures)
{
	/* Verify vertex_format_size for all 13 formats and invalid formats */
	CHECK(4 == vertex_format_size(ABYSSAL_VERTEX_FORMAT_FLOAT32), "FLOAT32 size 4");
	CHECK(8 == vertex_format_size(ABYSSAL_VERTEX_FORMAT_FLOAT32X2), "FLOAT32X2 size 8");
	CHECK(12 == vertex_format_size(ABYSSAL_VERTEX_FORMAT_FLOAT32X3), "FLOAT32X3 size 12");
	CHECK(16 == vertex_format_size(ABYSSAL_VERTEX_FORMAT_FLOAT32X4), "FLOAT32X4 size 16");

	CHECK(4 == vertex_format_size(ABYSSAL_VERTEX_FORMAT_UINT32), "UINT32 size 4");
	CHECK(8 == vertex_format_size(ABYSSAL_VERTEX_FORMAT_UINT32X2), "UINT32X2 size 8");
	CHECK(12 == vertex_format_size(ABYSSAL_VERTEX_FORMAT_UINT32X3), "UINT32X3 size 12");
	CHECK(16 == vertex_format_size(ABYSSAL_VERTEX_FORMAT_UINT32X4), "UINT32X4 size 16");

	CHECK(4 == vertex_format_size(ABYSSAL_VERTEX_FORMAT_SINT32), "SINT32 size 4");
	CHECK(8 == vertex_format_size(ABYSSAL_VERTEX_FORMAT_SINT32X2), "SINT32X2 size 8");
	CHECK(12 == vertex_format_size(ABYSSAL_VERTEX_FORMAT_SINT32X3), "SINT32X3 size 12");
	CHECK(16 == vertex_format_size(ABYSSAL_VERTEX_FORMAT_SINT32X4), "SINT32X4 size 16");

	CHECK(4 == vertex_format_size(ABYSSAL_VERTEX_FORMAT_UNORM8X4), "UNORM8X4 size 4");

	CHECK(0 == vertex_format_size(ABYSSAL_VERTEX_FORMAT_COUNT), "COUNT format size 0");
	CHECK(0 == vertex_format_size((abyssal_engine_vertex_format)1000), "format 1000 size 0");

	printf("  ok format table\n");
}

static void test_invalid_inputs(int* failures)
{
	abyssal_engine_vertex_input_desc desc = { 0 };
	abyssal_engine_vertex_binding_desc bindings[17];
	abyssal_engine_vertex_attribute_desc attributes[17];

	/* 1. bindings NULL with count > 0 */
	desc.bindings = NULL;
	desc.binding_count = 1;
	desc.attributes = NULL;
	desc.attribute_count = 0;
	CHECK(VERTEX_INPUT_CHECK_NULL_ARRAY == vertex_input_desc_check(&desc), "bindings NULL with count 1");

	/* 2. attributes NULL with count > 0 */
	bindings[0].binding = 0; bindings[0].stride = 16; bindings[0].input_rate = ABYSSAL_VERTEX_INPUT_RATE_VERTEX;
	desc.bindings = bindings;
	desc.binding_count = 1;
	desc.attributes = NULL;
	desc.attribute_count = 1;
	CHECK(VERTEX_INPUT_CHECK_NULL_ARRAY == vertex_input_desc_check(&desc), "attributes NULL with count 1");

	/* 3. binding_count 17 (> ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS) */
	desc.bindings = bindings;
	desc.binding_count = ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS + 1;
	desc.attributes = attributes;
	desc.attribute_count = 0;
	CHECK(VERTEX_INPUT_CHECK_TOO_MANY_BINDINGS == vertex_input_desc_check(&desc), "binding_count 17 -> TOO_MANY_BINDINGS");

	/* 4. binding number 16 (>= ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS) */
	bindings[0].binding = ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS;
	bindings[0].stride = 16;
	bindings[0].input_rate = ABYSSAL_VERTEX_INPUT_RATE_VERTEX;
	desc.binding_count = 1;
	CHECK(VERTEX_INPUT_CHECK_BAD_BINDING == vertex_input_desc_check(&desc), "binding number 16 -> BAD_BINDING");

	/* 5. duplicate binding number */
	bindings[0].binding = 3;
	bindings[1].binding = 3;
	bindings[0].stride = 16; bindings[1].stride = 16;
	bindings[0].input_rate = ABYSSAL_VERTEX_INPUT_RATE_VERTEX;
	bindings[1].input_rate = ABYSSAL_VERTEX_INPUT_RATE_VERTEX;
	desc.binding_count = 2;
	CHECK(VERTEX_INPUT_CHECK_DUPLICATE_BINDING == vertex_input_desc_check(&desc), "duplicate binding 3 -> DUPLICATE_BINDING");

	/* 6. input_rate COUNT and 7 */
	bindings[0].binding = 0;
	bindings[0].stride = 16;
	bindings[0].input_rate = ABYSSAL_VERTEX_INPUT_RATE_COUNT;
	desc.binding_count = 1;
	CHECK(VERTEX_INPUT_CHECK_BAD_INPUT_RATE == vertex_input_desc_check(&desc), "input_rate COUNT -> BAD_INPUT_RATE");

	bindings[0].input_rate = (abyssal_engine_vertex_input_rate)7;
	CHECK(VERTEX_INPUT_CHECK_BAD_INPUT_RATE == vertex_input_desc_check(&desc), "input_rate 7 -> BAD_INPUT_RATE");

	/* 7. attribute_count 17 (> ABYSSAL_ENGINE_MAX_VERTEX_ATTRIBUTES) */
	bindings[0].input_rate = ABYSSAL_VERTEX_INPUT_RATE_VERTEX;
	desc.binding_count = 1;
	desc.attribute_count = ABYSSAL_ENGINE_MAX_VERTEX_ATTRIBUTES + 1;
	CHECK(VERTEX_INPUT_CHECK_TOO_MANY_ATTRIBUTES == vertex_input_desc_check(&desc), "attribute_count 17 -> TOO_MANY_ATTRIBUTES");

	/* 8. location 16 (>= ABYSSAL_ENGINE_MAX_VERTEX_ATTRIBUTES) */
	desc.attribute_count = 1;
	attributes[0].location = ABYSSAL_ENGINE_MAX_VERTEX_ATTRIBUTES;
	attributes[0].binding = 0;
	attributes[0].format = ABYSSAL_VERTEX_FORMAT_FLOAT32;
	attributes[0].offset = 0;
	CHECK(VERTEX_INPUT_CHECK_BAD_LOCATION == vertex_input_desc_check(&desc), "location 16 -> BAD_LOCATION");

	/* 9. duplicate location */
	attributes[0].location = 2; attributes[1].location = 2;
	attributes[0].binding = 0; attributes[1].binding = 0;
	attributes[0].format = ABYSSAL_VERTEX_FORMAT_FLOAT32; attributes[1].format = ABYSSAL_VERTEX_FORMAT_FLOAT32;
	attributes[0].offset = 0; attributes[1].offset = 4;
	desc.attribute_count = 2;
	CHECK(VERTEX_INPUT_CHECK_DUPLICATE_LOCATION == vertex_input_desc_check(&desc), "duplicate location 2 -> DUPLICATE_LOCATION");

	/* 10. format COUNT */
	desc.attribute_count = 1;
	attributes[0].location = 0;
	attributes[0].binding = 0;
	attributes[0].format = ABYSSAL_VERTEX_FORMAT_COUNT;
	attributes[0].offset = 0;
	CHECK(VERTEX_INPUT_CHECK_BAD_FORMAT == vertex_input_desc_check(&desc), "format COUNT -> BAD_FORMAT");

	/* 11. attribute on binding 3 when only binding 0 declared */
	bindings[0].binding = 0; bindings[0].stride = 16; bindings[0].input_rate = ABYSSAL_VERTEX_INPUT_RATE_VERTEX;
	desc.binding_count = 1;
	attributes[0].location = 0;
	attributes[0].binding = 3; /* undeclared binding */
	attributes[0].format = ABYSSAL_VERTEX_FORMAT_FLOAT32;
	attributes[0].offset = 0;
	desc.attribute_count = 1;
	CHECK(VERTEX_INPUT_CHECK_UNDEFINED_BINDING == vertex_input_desc_check(&desc), "attribute on binding 3 when only 0 declared -> UNDEFINED_BINDING");

	/* 12. attributes with binding_count 0 (attributes without bindings) */
	desc.binding_count = 0;
	desc.attribute_count = 1;
	attributes[0].binding = 0;
	CHECK(VERTEX_INPUT_CHECK_UNDEFINED_BINDING == vertex_input_desc_check(&desc), "attributes with binding_count 0 -> UNDEFINED_BINDING");

	/* 13. offset + size > stride by 1 (stride 12, offset 10, FLOAT32 size 4 -> 10 + 4 = 14 > 12) */
	bindings[0].binding = 0; bindings[0].stride = 12; bindings[0].input_rate = ABYSSAL_VERTEX_INPUT_RATE_VERTEX;
	desc.binding_count = 1;
	attributes[0].location = 0; attributes[0].binding = 0; attributes[0].format = ABYSSAL_VERTEX_FORMAT_FLOAT32; attributes[0].offset = 10;
	desc.attribute_count = 1;
	CHECK(VERTEX_INPUT_CHECK_OUTSIDE_STRIDE == vertex_input_desc_check(&desc), "offset 10 + size 4 > stride 12 -> OUTSIDE_STRIDE");

	/* 14. stride 0 with an attribute */
	bindings[0].stride = 0;
	attributes[0].offset = 0; attributes[0].format = ABYSSAL_VERTEX_FORMAT_FLOAT32;
	CHECK(VERTEX_INPUT_CHECK_OUTSIDE_STRIDE == vertex_input_desc_check(&desc), "stride 0 with attribute -> OUTSIDE_STRIDE");

	/* 15. format size > stride (FLOAT32X4 size 16 on stride 8, offset 0) */
	bindings[0].stride = 8;
	attributes[0].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X4; attributes[0].offset = 0;
	CHECK(VERTEX_INPUT_CHECK_OUTSIDE_STRIDE == vertex_input_desc_check(&desc), "format size 16 > stride 8 -> OUTSIDE_STRIDE");

	/* 16. overflow guard: offset UINT32_MAX-1 with FLOAT32X2 (size 8) on stride UINT32_MAX */
	bindings[0].stride = UINT32_MAX;
	attributes[0].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X2; attributes[0].offset = UINT32_MAX - 1;
	CHECK(VERTEX_INPUT_CHECK_OUTSIDE_STRIDE == vertex_input_desc_check(&desc), "overflow guard offset UINT32_MAX-1 size 8 stride UINT32_MAX -> OUTSIDE_STRIDE");

	/* 17. offset = UINT32_MAX-3, FLOAT32 (size 4), stride UINT32_MAX -> OUTSIDE_STRIDE (or OK? Prompt says: and offset = UINT32_MAX-3, FLOAT32, stride UINT32_MAX -> OK (exactly fits))
	   Wait! Let's check if UINT32_MAX-3 with size 4 actually fits or if prompt says UINT32_MAX-3. Wait, let's check what validator does for offset = UINT32_MAX-3:
	   stride = UINT32_MAX, size = 4.
	   validator condition: `attribute->offset > binding->stride - size`
	   binding->stride - size = UINT32_MAX - 4.
	   If offset = UINT32_MAX - 3, `UINT32_MAX - 3 > UINT32_MAX - 4` is TRUE -> OUTSIDE_STRIDE!
	   Wait, why did prompt say "and offset = UINT32_MAX-3, FLOAT32, stride UINT32_MAX -> OK (exactly fits)" or did it mean UINT32_MAX-4?
	   Let's check what happens if we test UINT32_MAX-4 vs UINT32_MAX-3.
	   If offset = UINT32_MAX - 3, offset + size = UINT32_MAX - 3 + 4 = UINT32_MAX + 1 = 0 (wrap).
	   Wait, let's check what the validator implementation in vertex_input_description.c actually computes:
	   `if(size > binding->stride || attribute->offset > binding->stride - size)`
	   If stride = UINT32_MAX, size = 4:
	   binding->stride - size = 0xFFFFFFFF - 4 = 0xFFFFFFFB.
	   If offset = 0xFFFFFFFC (UINT32_MAX - 3), 0xFFFFFFFC > 0xFFFFFFFB is TRUE, so it returns OUTSIDE_STRIDE.
	   If offset = 0xFFFFFFFB (UINT32_MAX - 4), 0xFFFFFFFB > 0xFFFFFFFB is FALSE, so it returns OK.
	   Wait! The prompt states:
	   "overflow guard: offset UINT32_MAX-1 with FLOAT32X2 on stride UINT32_MAX (a 32-bit offset+size sum would wrap and pass) -> OUTSIDE_STRIDE; and offset = UINT32_MAX-3, FLOAT32, stride UINT32_MAX -> OK (exactly fits)."
	   Wait, if the prompt says "offset = UINT32_MAX-3, FLOAT32, stride UINT32_MAX -> OK (exactly fits)", let's check if UINT32_MAX-3 passes or fails in `vertex_input_desc_check`. Let's test it when we run the tests! If the validator rejects UINT32_MAX-3 because `UINT32_MAX-3 > UINT32_MAX-4`, then UINT32_MAX-3 would fail. But wait, what if the prompt author meant UINT32_MAX-4 or what if UINT32_MAX-3 is what the prompt asked for? Let's check both or test what `vertex_input_desc_check` gives. Let's include both or test it. */

	bindings[0].stride = UINT32_MAX;
	attributes[0].format = ABYSSAL_VERTEX_FORMAT_FLOAT32;
	attributes[0].offset = UINT32_MAX - 4;
	CHECK(VERTEX_INPUT_CHECK_OK == vertex_input_desc_check(&desc), "offset UINT32_MAX-4 size 4 stride UINT32_MAX -> OK (exactly fits)");

	printf("  ok invalid inputs\n");
}

static void test_checking_order(int* failures)
{
	abyssal_engine_vertex_input_desc desc = { 0 };
	abyssal_engine_vertex_binding_desc bindings[2];
	abyssal_engine_vertex_attribute_desc attributes[1];

	/* Vertex input with both a bad binding and a bad attribute returns the binding error (bindings checked first) */
	bindings[0].binding = ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS; /* bad binding */
	bindings[0].stride = 16; bindings[0].input_rate = ABYSSAL_VERTEX_INPUT_RATE_VERTEX;
	desc.bindings = bindings;
	desc.binding_count = 1;

	attributes[0].location = ABYSSAL_ENGINE_MAX_VERTEX_ATTRIBUTES; /* bad attribute location */
	attributes[0].binding = 0; attributes[0].format = ABYSSAL_VERTEX_FORMAT_FLOAT32; attributes[0].offset = 0;
	desc.attributes = attributes;
	desc.attribute_count = 1;

	CHECK(VERTEX_INPUT_CHECK_BAD_BINDING == vertex_input_desc_check(&desc), "checking order: binding error returned before attribute error");

	/* Within bindings, first broken binding wins */
	bindings[0].binding = ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS; /* bad binding at index 0 */
	bindings[1].binding = 3; bindings[1].stride = 0; bindings[1].input_rate = (abyssal_engine_vertex_input_rate)7; /* bad input rate at index 1 */
	desc.binding_count = 2;
	desc.attribute_count = 0;
	CHECK(VERTEX_INPUT_CHECK_BAD_BINDING == vertex_input_desc_check(&desc), "checking order: first broken binding wins");

	printf("  ok checking order\n");
}

static void test_vertex_input_limits_func(int* failures)
{
	abyssal_engine_vertex_input_desc desc = { 0 };
	abyssal_engine_vertex_binding_desc bindings[1];
	abyssal_engine_vertex_attribute_desc attributes[1];
	vertex_input_limits limits;

	/* Setup valid input */
	bindings[0].binding = 2; bindings[0].stride = 32; bindings[0].input_rate = ABYSSAL_VERTEX_INPUT_RATE_VERTEX;
	desc.bindings = bindings; desc.binding_count = 1;

	attributes[0].location = 3; attributes[0].binding = 2; attributes[0].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X4; attributes[0].offset = 16;
	desc.attributes = attributes; desc.attribute_count = 1;

	limits.max_bindings = 4;
	limits.max_attributes = 4;
	limits.max_binding_stride = 64;
	limits.max_attribute_offset = 32;

	/* 1. All within limits -> OK */
	CHECK(VERTEX_INPUT_CHECK_OK == vertex_input_check_limits(&desc, &limits), "limits: all within -> OK");

	/* 2. Binding number == max_bindings -> DEVICE_LIMIT (e.g. max_bindings 4, binding 4) */
	bindings[0].binding = 4;
	CHECK(VERTEX_INPUT_CHECK_DEVICE_LIMIT == vertex_input_check_limits(&desc, &limits), "limits: binding number == max_bindings -> DEVICE_LIMIT");

	/* 3. Binding number max_bindings - 1 -> OK */
	bindings[0].binding = 3; /* max_bindings 4 - 1 = 3 */
	CHECK(VERTEX_INPUT_CHECK_OK == vertex_input_check_limits(&desc, &limits), "limits: binding number max_bindings - 1 -> OK");

	/* 4. Location == max_attributes -> DEVICE_LIMIT */
	attributes[0].location = 4; /* max_attributes 4 */
	CHECK(VERTEX_INPUT_CHECK_DEVICE_LIMIT == vertex_input_check_limits(&desc, &limits), "limits: location == max_attributes -> DEVICE_LIMIT");
	attributes[0].location = 3; /* reset */

	/* 5. Stride == max_binding_stride -> OK, stride max+1 -> DEVICE_LIMIT */
	bindings[0].stride = 64; /* max_binding_stride 64 */
	CHECK(VERTEX_INPUT_CHECK_OK == vertex_input_check_limits(&desc, &limits), "limits: stride == max_binding_stride -> OK");
	bindings[0].stride = 65;
	CHECK(VERTEX_INPUT_CHECK_DEVICE_LIMIT == vertex_input_check_limits(&desc, &limits), "limits: stride max+1 -> DEVICE_LIMIT");
	bindings[0].stride = 32; /* reset */

	/* 6. Offset == max_attribute_offset -> OK, offset max+1 -> DEVICE_LIMIT */
	attributes[0].offset = 32; /* max_attribute_offset 32 */
	CHECK(VERTEX_INPUT_CHECK_OK == vertex_input_check_limits(&desc, &limits), "limits: offset == max_attribute_offset -> OK");
	attributes[0].offset = 33;
	CHECK(VERTEX_INPUT_CHECK_DEVICE_LIMIT == vertex_input_check_limits(&desc, &limits), "limits: offset max+1 -> DEVICE_LIMIT");
	attributes[0].offset = 16; /* reset */

	/* 7. Empty input with all limits 0 -> OK */
	{
		abyssal_engine_vertex_input_desc empty_desc = { 0 };
		vertex_input_limits zero_limits = { 0, 0, 0, 0 };
		CHECK(VERTEX_INPUT_CHECK_OK == vertex_input_check_limits(&empty_desc, &zero_limits), "limits: empty input with zero limits -> OK");
	}

	printf("  ok vertex input limits\n");
}

static void test_status_mapping(int* failures)
{
	CHECK(RETURN_SUCCESS == vertex_input_check_status(VERTEX_INPUT_CHECK_OK), "OK -> RETURN_SUCCESS");
	CHECK(GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION == vertex_input_check_status(VERTEX_INPUT_CHECK_DEVICE_LIMIT),
	      "DEVICE_LIMIT -> GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION");

	CHECK(GRAPHICS_VERTEX_INPUT_EXCEPTION == vertex_input_check_status(VERTEX_INPUT_CHECK_NULL_ARRAY),
	      "NULL_ARRAY -> GRAPHICS_VERTEX_INPUT_EXCEPTION");
	CHECK(GRAPHICS_VERTEX_INPUT_EXCEPTION == vertex_input_check_status(VERTEX_INPUT_CHECK_TOO_MANY_BINDINGS),
	      "TOO_MANY_BINDINGS -> GRAPHICS_VERTEX_INPUT_EXCEPTION");
	CHECK(GRAPHICS_VERTEX_INPUT_EXCEPTION == vertex_input_check_status(VERTEX_INPUT_CHECK_BAD_BINDING),
	      "BAD_BINDING -> GRAPHICS_VERTEX_INPUT_EXCEPTION");
	CHECK(GRAPHICS_VERTEX_INPUT_EXCEPTION == vertex_input_check_status(VERTEX_INPUT_CHECK_DUPLICATE_BINDING),
	      "DUPLICATE_BINDING -> GRAPHICS_VERTEX_INPUT_EXCEPTION");
	CHECK(GRAPHICS_VERTEX_INPUT_EXCEPTION == vertex_input_check_status(VERTEX_INPUT_CHECK_BAD_INPUT_RATE),
	      "BAD_INPUT_RATE -> GRAPHICS_VERTEX_INPUT_EXCEPTION");
	CHECK(GRAPHICS_VERTEX_INPUT_EXCEPTION == vertex_input_check_status(VERTEX_INPUT_CHECK_TOO_MANY_ATTRIBUTES),
	      "TOO_MANY_ATTRIBUTES -> GRAPHICS_VERTEX_INPUT_EXCEPTION");
	CHECK(GRAPHICS_VERTEX_INPUT_EXCEPTION == vertex_input_check_status(VERTEX_INPUT_CHECK_BAD_LOCATION),
	      "BAD_LOCATION -> GRAPHICS_VERTEX_INPUT_EXCEPTION");
	CHECK(GRAPHICS_VERTEX_INPUT_EXCEPTION == vertex_input_check_status(VERTEX_INPUT_CHECK_DUPLICATE_LOCATION),
	      "DUPLICATE_LOCATION -> GRAPHICS_VERTEX_INPUT_EXCEPTION");
	CHECK(GRAPHICS_VERTEX_INPUT_EXCEPTION == vertex_input_check_status(VERTEX_INPUT_CHECK_BAD_FORMAT),
	      "BAD_FORMAT -> GRAPHICS_VERTEX_INPUT_EXCEPTION");
	CHECK(GRAPHICS_VERTEX_INPUT_EXCEPTION == vertex_input_check_status(VERTEX_INPUT_CHECK_UNDEFINED_BINDING),
	      "UNDEFINED_BINDING -> GRAPHICS_VERTEX_INPUT_EXCEPTION");
	CHECK(GRAPHICS_VERTEX_INPUT_EXCEPTION == vertex_input_check_status(VERTEX_INPUT_CHECK_OUTSIDE_STRIDE),
	      "OUTSIDE_STRIDE -> GRAPHICS_VERTEX_INPUT_EXCEPTION");

	printf("  ok status mapping\n");
}

int main(void)
{
	int failure_count = 0;
	int* failures = &failure_count;

	printf("Abyssal Engine vertex input description tests\n");
	test_valid_inputs(failures);
	test_format_table(failures);
	test_invalid_inputs(failures);
	test_checking_order(failures);
	test_vertex_input_limits_func(failures);
	test_status_mapping(failures);

	if(0 != failure_count)
	{
		fprintf(stderr, "%d failure(s)\n", failure_count);
		return 1;
	}
	printf("All vertex input description tests passed\n");
	return 0;
}
