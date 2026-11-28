/**
 * @file    025_test_pipeline_state_description.c
 * @brief   Unit tests of the pure pipeline state description validator
 *          (rendering/description/pipeline_state_description.h and .c).
 *
 * @details Linked with pipeline_state_description.c only: no Vulkan, no engine
 *          instance, no allocation. Covers all-zero default, valid enum values
 *          and states, one rejection per check rule (including boundaries, out-of-range
 *          enums via casts, unsupported rules), color write mask 0 and ALL, check order
 *          rules (first broken wins, including unsupported vs invalid), and status mapping.
 *
 * @par Français
 *          Tests unitaires du validateur pur des descriptions d'état du pipeline :
 *          une règle par cas, sans Vulkan ni allocation.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "rendering/description/pipeline_state_description.h"

/** Colour attachments of the pipelines under test: the swapchain image only. */
#define COLOR_ATTACHMENTS 1u

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

static void test_valid_inputs(int* failures)
{
	abyssal_engine_pipeline_state_desc desc = { 0 };
	abyssal_engine_color_blend_attachment_state attachment = { 0 };
	uint32_t i = 0;

	/* 1. All-zero desc -> OK */
	CHECK(PIPELINE_STATE_CHECK_OK == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "all-zero pipeline state -> OK");

	/* 2. Every valid enum value of topology */
	for(i = 0; i < (uint32_t)ABYSSAL_PRIMITIVE_TOPOLOGY_COUNT; i++)
	{
		desc.topology = (abyssal_engine_primitive_topology)i;
		CHECK(PIPELINE_STATE_CHECK_OK == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "valid topology");
	}
	desc.topology = ABYSSAL_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; /* reset */

	/* 3. Every valid enum value of cull_mode */
	for(i = 0; i < (uint32_t)ABYSSAL_CULL_MODE_COUNT; i++)
	{
		desc.rasterization.cull_mode = (abyssal_engine_cull_mode)i;
		CHECK(PIPELINE_STATE_CHECK_OK == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "valid cull_mode");
	}
	desc.rasterization.cull_mode = ABYSSAL_CULL_MODE_BACK; /* reset */

	/* 4. Every valid enum value of front_face */
	for(i = 0; i < (uint32_t)ABYSSAL_FRONT_FACE_COUNT; i++)
	{
		desc.rasterization.front_face = (abyssal_engine_front_face)i;
		CHECK(PIPELINE_STATE_CHECK_OK == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "valid front_face");
	}
	desc.rasterization.front_face = ABYSSAL_FRONT_FACE_CLOCKWISE; /* reset */

	/* 5. Every valid enum value of compare_op (with test_enable 0) */
	for(i = 0; i < (uint32_t)ABYSSAL_COMPARE_OP_COUNT; i++)
	{
		desc.depth.test_enable = 0;
		desc.depth.write_enable = 0;
		desc.depth.compare_op = (abyssal_engine_compare_op)i;
		CHECK(PIPELINE_STATE_CHECK_OK == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "valid compare_op with test_enable 0");
	}
	desc.depth.compare_op = ABYSSAL_COMPARE_OP_LESS; /* reset */

	/* 6. Rasterizer discard 0 and 1 */
	desc.rasterization.rasterizer_discard = 0;
	CHECK(PIPELINE_STATE_CHECK_OK == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "rasterizer_discard 0 -> OK");
	desc.rasterization.rasterizer_discard = 1;
	CHECK(PIPELINE_STATE_CHECK_UNSUPPORTED_RASTERIZER_DISCARD == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "rasterizer_discard 1 -> UNSUPPORTED (no fragment-less pipeline)");
	desc.rasterization.rasterizer_discard = 1;
	desc.depth.write_enable = 1;
	CHECK(PIPELINE_STATE_CHECK_UNSUPPORTED_RASTERIZER_DISCARD == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "order: rasterizer discard before depth write without test");
	desc.depth.write_enable = 0;
	desc.rasterization.rasterizer_discard = 0; /* reset */

	/* 7. Blend factors and ops in an explicit blend attachment */
	attachment.blend_enable = 1;
	attachment.color_write_mask = ABYSSAL_COLOR_WRITE_ALL;
	desc.color_blend_attachments = &attachment;
	desc.color_blend_attachment_count = COLOR_ATTACHMENTS;

	for(i = 0; i < (uint32_t)ABYSSAL_BLEND_FACTOR_COUNT; i++)
	{
		attachment.src_color_factor = (abyssal_engine_blend_factor)i;
		attachment.dst_color_factor = (abyssal_engine_blend_factor)i;
		attachment.src_alpha_factor = (abyssal_engine_blend_factor)i;
		attachment.dst_alpha_factor = (abyssal_engine_blend_factor)i;
		CHECK(PIPELINE_STATE_CHECK_OK == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "valid blend factors");
	}
	attachment.src_color_factor = ABYSSAL_BLEND_FACTOR_ZERO;
	attachment.dst_color_factor = ABYSSAL_BLEND_FACTOR_ZERO;
	attachment.src_alpha_factor = ABYSSAL_BLEND_FACTOR_ZERO;
	attachment.dst_alpha_factor = ABYSSAL_BLEND_FACTOR_ZERO;

	for(i = 0; i < (uint32_t)ABYSSAL_BLEND_OP_COUNT; i++)
	{
		attachment.color_op = (abyssal_engine_blend_op)i;
		attachment.alpha_op = (abyssal_engine_blend_op)i;
		CHECK(PIPELINE_STATE_CHECK_OK == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "valid blend ops");
	}
	attachment.color_op = ABYSSAL_BLEND_OP_ADD;
	attachment.alpha_op = ABYSSAL_BLEND_OP_ADD;

	/* 8. Color write mask 0 and ABYSSAL_COLOR_WRITE_ALL accepted */
	attachment.blend_enable = 0;
	attachment.color_write_mask = 0;
	CHECK(PIPELINE_STATE_CHECK_OK == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "color_write_mask 0 -> OK");
	attachment.color_write_mask = ABYSSAL_COLOR_WRITE_ALL;
	CHECK(PIPELINE_STATE_CHECK_OK == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "color_write_mask ALL -> OK");

	/* Individual color write flags */
	attachment.color_write_mask = ABYSSAL_COLOR_WRITE_R | ABYSSAL_COLOR_WRITE_G | ABYSSAL_COLOR_WRITE_B | ABYSSAL_COLOR_WRITE_A;
	CHECK(PIPELINE_STATE_CHECK_OK == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "color_write_mask RGBA bits -> OK");

	/* 9. Blend attachment count 0 (default state) */
	desc.color_blend_attachments = NULL;
	desc.color_blend_attachment_count = 0;
	CHECK(PIPELINE_STATE_CHECK_OK == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "blend attachment count 0 -> OK");

	/* 10. Multisample sample_count 0 and 1 */
	desc.multisample.sample_count = 0;
	CHECK(PIPELINE_STATE_CHECK_OK == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "sample_count 0 -> OK");
	desc.multisample.sample_count = 1;
	CHECK(PIPELINE_STATE_CHECK_OK == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "sample_count 1 -> OK");

	printf("  ok valid inputs\n");
}

static void test_invalid_inputs(int* failures)
{
	abyssal_engine_pipeline_state_desc desc = { 0 };
	abyssal_engine_color_blend_attachment_state attachment = { 0 };

	/* 1. BAD_TOPOLOGY */
	desc.topology = (abyssal_engine_primitive_topology)ABYSSAL_PRIMITIVE_TOPOLOGY_COUNT;
	CHECK(PIPELINE_STATE_CHECK_BAD_TOPOLOGY == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "topology == COUNT -> BAD_TOPOLOGY");
	desc.topology = ABYSSAL_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

	/* 2. BAD_POLYGON_MODE */
	desc.rasterization.polygon_mode = (abyssal_engine_polygon_mode)ABYSSAL_POLYGON_MODE_COUNT;
	CHECK(PIPELINE_STATE_CHECK_BAD_POLYGON_MODE == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "polygon_mode == COUNT -> BAD_POLYGON_MODE");
	desc.rasterization.polygon_mode = ABYSSAL_POLYGON_MODE_FILL;

	/* 3. UNSUPPORTED_POLYGON_MODE (LINE / POINT) */
	desc.rasterization.polygon_mode = ABYSSAL_POLYGON_MODE_LINE;
	CHECK(PIPELINE_STATE_CHECK_UNSUPPORTED_POLYGON_MODE == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "polygon_mode LINE -> UNSUPPORTED_POLYGON_MODE");
	desc.rasterization.polygon_mode = ABYSSAL_POLYGON_MODE_POINT;
	CHECK(PIPELINE_STATE_CHECK_UNSUPPORTED_POLYGON_MODE == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "polygon_mode POINT -> UNSUPPORTED_POLYGON_MODE");
	desc.rasterization.polygon_mode = ABYSSAL_POLYGON_MODE_FILL;

	/* 4. BAD_CULL_MODE */
	desc.rasterization.cull_mode = (abyssal_engine_cull_mode)ABYSSAL_CULL_MODE_COUNT;
	CHECK(PIPELINE_STATE_CHECK_BAD_CULL_MODE == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "cull_mode == COUNT -> BAD_CULL_MODE");
	desc.rasterization.cull_mode = ABYSSAL_CULL_MODE_BACK;

	/* 5. BAD_FRONT_FACE */
	desc.rasterization.front_face = (abyssal_engine_front_face)ABYSSAL_FRONT_FACE_COUNT;
	CHECK(PIPELINE_STATE_CHECK_BAD_FRONT_FACE == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "front_face == COUNT -> BAD_FRONT_FACE");
	desc.rasterization.front_face = ABYSSAL_FRONT_FACE_CLOCKWISE;

	/* 6. BAD_RASTERIZER_DISCARD */
	desc.rasterization.rasterizer_discard = 2;
	CHECK(PIPELINE_STATE_CHECK_BAD_RASTERIZER_DISCARD == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "rasterizer_discard 2 -> BAD_RASTERIZER_DISCARD");
	desc.rasterization.rasterizer_discard = 0;

	/* 7. BAD_DEPTH_FLAG */
	desc.depth.test_enable = 2;
	desc.depth.write_enable = 0;
	CHECK(PIPELINE_STATE_CHECK_BAD_DEPTH_FLAG == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "depth test_enable 2 -> BAD_DEPTH_FLAG");
	desc.depth.test_enable = 0;
	desc.depth.write_enable = 2;
	CHECK(PIPELINE_STATE_CHECK_BAD_DEPTH_FLAG == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "depth write_enable 2 -> BAD_DEPTH_FLAG");
	desc.depth.write_enable = 0;

	/* 8. DEPTH_WRITE_WITHOUT_TEST */
	desc.depth.test_enable = 0;
	desc.depth.write_enable = 1;
	CHECK(PIPELINE_STATE_CHECK_DEPTH_WRITE_WITHOUT_TEST == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "depth write_enable 1 with test_enable 0 -> DEPTH_WRITE_WITHOUT_TEST");
	desc.depth.write_enable = 0;

	/* 9. BAD_COMPARE_OP */
	desc.depth.compare_op = (abyssal_engine_compare_op)ABYSSAL_COMPARE_OP_COUNT;
	CHECK(PIPELINE_STATE_CHECK_BAD_COMPARE_OP == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "compare_op == COUNT -> BAD_COMPARE_OP");
	desc.depth.compare_op = ABYSSAL_COMPARE_OP_LESS;

	/* 10. DEPTH_TEST_WITHOUT_ATTACHMENT (API v14: a depth test needs a depth attachment) */
	desc.depth.test_enable = 1;
	desc.depth.write_enable = 0;
	CHECK(PIPELINE_STATE_CHECK_DEPTH_TEST_WITHOUT_ATTACHMENT == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "depth test_enable 1 without attachment -> DEPTH_TEST_WITHOUT_ATTACHMENT");
	CHECK(PIPELINE_STATE_CHECK_OK == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 1), "depth test_enable 1 with a depth attachment -> OK");
	desc.depth.write_enable = 1; /* also with write_enable 1 */
	CHECK(PIPELINE_STATE_CHECK_DEPTH_TEST_WITHOUT_ATTACHMENT == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "depth test_enable 1, write 1 without attachment -> DEPTH_TEST_WITHOUT_ATTACHMENT");
	CHECK(PIPELINE_STATE_CHECK_OK == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 1), "depth test_enable 1, write 1 with a depth attachment -> OK");
	desc.depth.test_enable = 0;
	desc.depth.write_enable = 0;

	/* 11. NULL_ARRAY */
	desc.color_blend_attachments = NULL;
	desc.color_blend_attachment_count = 1;
	CHECK(PIPELINE_STATE_CHECK_NULL_ARRAY == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "blend attachments NULL with count 1 -> NULL_ARRAY");

	/* 12. BAD_BLEND_COUNT */
	desc.color_blend_attachments = &attachment;
	desc.color_blend_attachment_count = 2;
	CHECK(PIPELINE_STATE_CHECK_BAD_BLEND_COUNT == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "blend attachment count 2 -> BAD_BLEND_COUNT");
	// The explicit array must match the colour attachment count of the pipeline, not a constant
	desc.color_blend_attachment_count = 1;
	CHECK(PIPELINE_STATE_CHECK_BAD_BLEND_COUNT == pipeline_state_desc_check(&desc, 2u, 0), "blend count 1 for 2 colour attachments -> BAD_BLEND_COUNT");
	desc.color_blend_attachment_count = 0;
	CHECK(PIPELINE_STATE_CHECK_OK == pipeline_state_desc_check(&desc, 2u, 0), "blend count 0 for 2 colour attachments -> OK (defaults)");
	desc.color_blend_attachment_count = COLOR_ATTACHMENTS;

	/* 13. BAD_BLEND_ENABLE */
	attachment.blend_enable = 2;
	CHECK(PIPELINE_STATE_CHECK_BAD_BLEND_ENABLE == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "blend_enable 2 -> BAD_BLEND_ENABLE");
	attachment.blend_enable = 0;

	/* 14. BAD_BLEND_FACTOR (each of the 4 factor fields separately) */
	attachment.src_color_factor = (abyssal_engine_blend_factor)ABYSSAL_BLEND_FACTOR_COUNT;
	CHECK(PIPELINE_STATE_CHECK_BAD_BLEND_FACTOR == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "src_color_factor COUNT -> BAD_BLEND_FACTOR");
	attachment.src_color_factor = ABYSSAL_BLEND_FACTOR_ZERO;

	attachment.dst_color_factor = (abyssal_engine_blend_factor)ABYSSAL_BLEND_FACTOR_COUNT;
	CHECK(PIPELINE_STATE_CHECK_BAD_BLEND_FACTOR == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "dst_color_factor COUNT -> BAD_BLEND_FACTOR");
	attachment.dst_color_factor = ABYSSAL_BLEND_FACTOR_ZERO;

	attachment.src_alpha_factor = (abyssal_engine_blend_factor)ABYSSAL_BLEND_FACTOR_COUNT;
	CHECK(PIPELINE_STATE_CHECK_BAD_BLEND_FACTOR == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "src_alpha_factor COUNT -> BAD_BLEND_FACTOR");
	attachment.src_alpha_factor = ABYSSAL_BLEND_FACTOR_ZERO;

	attachment.dst_alpha_factor = (abyssal_engine_blend_factor)ABYSSAL_BLEND_FACTOR_COUNT;
	CHECK(PIPELINE_STATE_CHECK_BAD_BLEND_FACTOR == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "dst_alpha_factor COUNT -> BAD_BLEND_FACTOR");
	attachment.dst_alpha_factor = ABYSSAL_BLEND_FACTOR_ZERO;

	/* 15. BAD_BLEND_OP (each of the 2 op fields separately) */
	attachment.color_op = (abyssal_engine_blend_op)ABYSSAL_BLEND_OP_COUNT;
	CHECK(PIPELINE_STATE_CHECK_BAD_BLEND_OP == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "color_op COUNT -> BAD_BLEND_OP");
	attachment.color_op = ABYSSAL_BLEND_OP_ADD;

	attachment.alpha_op = (abyssal_engine_blend_op)ABYSSAL_BLEND_OP_COUNT;
	CHECK(PIPELINE_STATE_CHECK_BAD_BLEND_OP == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "alpha_op COUNT -> BAD_BLEND_OP");
	attachment.alpha_op = ABYSSAL_BLEND_OP_ADD;

	/* 16. BAD_WRITE_MASK */
	attachment.color_write_mask = 0x10; /* bits above ABYSSAL_COLOR_WRITE_ALL (0xF) */
	CHECK(PIPELINE_STATE_CHECK_BAD_WRITE_MASK == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "color_write_mask 0x10 -> BAD_WRITE_MASK");
	attachment.color_write_mask = ABYSSAL_COLOR_WRITE_ALL;

	/* Reset blend */
	desc.color_blend_attachments = NULL;
	desc.color_blend_attachment_count = 0;

	/* 17. BAD_SAMPLE_COUNT (3, 128, 0x80000000) */
	desc.multisample.sample_count = 3;
	CHECK(PIPELINE_STATE_CHECK_BAD_SAMPLE_COUNT == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "sample_count 3 -> BAD_SAMPLE_COUNT");
	desc.multisample.sample_count = 128;
	CHECK(PIPELINE_STATE_CHECK_BAD_SAMPLE_COUNT == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "sample_count 128 -> BAD_SAMPLE_COUNT");
	desc.multisample.sample_count = 0x80000000u;
	CHECK(PIPELINE_STATE_CHECK_BAD_SAMPLE_COUNT == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "sample_count 0x80000000 -> BAD_SAMPLE_COUNT");

	/* 18. UNSUPPORTED_SAMPLE_COUNT (2, 4, 8, 16, 32, 64) */
	desc.multisample.sample_count = 2;
	CHECK(PIPELINE_STATE_CHECK_UNSUPPORTED_SAMPLE_COUNT == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "sample_count 2 -> UNSUPPORTED_SAMPLE_COUNT");
	desc.multisample.sample_count = 4;
	CHECK(PIPELINE_STATE_CHECK_UNSUPPORTED_SAMPLE_COUNT == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "sample_count 4 -> UNSUPPORTED_SAMPLE_COUNT");
	desc.multisample.sample_count = 8;
	CHECK(PIPELINE_STATE_CHECK_UNSUPPORTED_SAMPLE_COUNT == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "sample_count 8 -> UNSUPPORTED_SAMPLE_COUNT");
	desc.multisample.sample_count = 16;
	CHECK(PIPELINE_STATE_CHECK_UNSUPPORTED_SAMPLE_COUNT == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "sample_count 16 -> UNSUPPORTED_SAMPLE_COUNT");
	desc.multisample.sample_count = 32;
	CHECK(PIPELINE_STATE_CHECK_UNSUPPORTED_SAMPLE_COUNT == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "sample_count 32 -> UNSUPPORTED_SAMPLE_COUNT");
	desc.multisample.sample_count = 64;
	CHECK(PIPELINE_STATE_CHECK_UNSUPPORTED_SAMPLE_COUNT == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "sample_count 64 -> UNSUPPORTED_SAMPLE_COUNT");
	desc.multisample.sample_count = 0;

	printf("  ok invalid inputs\n");
}

static void test_checking_order(int* failures)
{
	abyssal_engine_pipeline_state_desc desc = { 0 };
	abyssal_engine_color_blend_attachment_state attachment = { 0 };

	/* Documented order: topology < rasterization < depth < blend < multisample */

	/* Pair 1: Bad topology vs bad polygon mode -> topology wins (BAD_TOPOLOGY) */
	desc.topology = (abyssal_engine_primitive_topology)ABYSSAL_PRIMITIVE_TOPOLOGY_COUNT;
	desc.rasterization.polygon_mode = (abyssal_engine_polygon_mode)ABYSSAL_POLYGON_MODE_COUNT;
	CHECK(PIPELINE_STATE_CHECK_BAD_TOPOLOGY == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "order: topology < polygon_mode -> BAD_TOPOLOGY");
	desc.topology = ABYSSAL_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	desc.rasterization.polygon_mode = ABYSSAL_POLYGON_MODE_FILL;

	/* Pair 2: Unsupported polygon mode (LINE) vs bad depth flag (2) -> unsupported polygon mode wins */
	desc.rasterization.polygon_mode = ABYSSAL_POLYGON_MODE_LINE;
	desc.depth.test_enable = 2;
	CHECK(PIPELINE_STATE_CHECK_UNSUPPORTED_POLYGON_MODE == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "order: polygon LINE < depth flag -> UNSUPPORTED_POLYGON_MODE");
	desc.rasterization.polygon_mode = ABYSSAL_POLYGON_MODE_FILL;
	desc.depth.test_enable = 0;

	/* Pair 3: Bad cull mode vs depth write without test -> cull mode wins */
	desc.rasterization.cull_mode = (abyssal_engine_cull_mode)ABYSSAL_CULL_MODE_COUNT;
	desc.depth.write_enable = 1;
	CHECK(PIPELINE_STATE_CHECK_BAD_CULL_MODE == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "order: cull_mode < depth write without test -> BAD_CULL_MODE");
	desc.rasterization.cull_mode = ABYSSAL_CULL_MODE_BACK;
	desc.depth.write_enable = 0;

	/* Pair 4: depth test without attachment (test_enable=1) vs null blend array with count 1 -> depth test wins */
	desc.depth.test_enable = 1;
	desc.color_blend_attachments = NULL;
	desc.color_blend_attachment_count = 1;
	CHECK(PIPELINE_STATE_CHECK_DEPTH_TEST_WITHOUT_ATTACHMENT == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "order: depth test < blend null array -> DEPTH_TEST_WITHOUT_ATTACHMENT");
	desc.depth.test_enable = 0;
	desc.color_blend_attachment_count = 0;

	/* Pair 5: Bad blend count (2) vs bad sample count (3) -> blend count wins */
	attachment.blend_enable = 0;
	desc.color_blend_attachments = &attachment;
	desc.color_blend_attachment_count = 2;
	desc.multisample.sample_count = 3;
	CHECK(PIPELINE_STATE_CHECK_BAD_BLEND_COUNT == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "order: blend count < sample count -> BAD_BLEND_COUNT");
	desc.color_blend_attachments = NULL;
	desc.color_blend_attachment_count = 0;
	desc.multisample.sample_count = 0;

	/* Pair 6: Unsupported sample count (2) vs bad topology (COUNT) -> topology wins (because topology is checked first) */
	desc.topology = (abyssal_engine_primitive_topology)ABYSSAL_PRIMITIVE_TOPOLOGY_COUNT;
	desc.multisample.sample_count = 2;
	CHECK(PIPELINE_STATE_CHECK_BAD_TOPOLOGY == pipeline_state_desc_check(&desc, COLOR_ATTACHMENTS, 0), "order: sample count vs topology -> BAD_TOPOLOGY (topology checked first)");
	desc.topology = ABYSSAL_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	desc.multisample.sample_count = 0;

	printf("  ok checking order\n");
}

static void test_status_mapping(int* failures)
{
	CHECK(RETURN_SUCCESS == pipeline_state_check_status(PIPELINE_STATE_CHECK_OK), "OK -> RETURN_SUCCESS");

	CHECK(GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION == pipeline_state_check_status(PIPELINE_STATE_CHECK_UNSUPPORTED_POLYGON_MODE),
	      "UNSUPPORTED_POLYGON_MODE -> UNSUPPORTED_EXCEPTION");
	CHECK(GRAPHICS_PIPELINE_STATE_EXCEPTION == pipeline_state_check_status(PIPELINE_STATE_CHECK_DEPTH_TEST_WITHOUT_ATTACHMENT),
	      "DEPTH_TEST_WITHOUT_ATTACHMENT -> STATE_EXCEPTION");
	CHECK(GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION == pipeline_state_check_status(PIPELINE_STATE_CHECK_UNSUPPORTED_RASTERIZER_DISCARD),
	      "UNSUPPORTED_RASTERIZER_DISCARD -> UNSUPPORTED_EXCEPTION");
	CHECK(GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION == pipeline_state_check_status(PIPELINE_STATE_CHECK_UNSUPPORTED_SAMPLE_COUNT),
	      "UNSUPPORTED_SAMPLE_COUNT -> UNSUPPORTED_EXCEPTION");

	CHECK(GRAPHICS_PIPELINE_STATE_EXCEPTION == pipeline_state_check_status(PIPELINE_STATE_CHECK_BAD_TOPOLOGY), "BAD_TOPOLOGY -> EXCEPTION");
	CHECK(GRAPHICS_PIPELINE_STATE_EXCEPTION == pipeline_state_check_status(PIPELINE_STATE_CHECK_BAD_POLYGON_MODE), "BAD_POLYGON_MODE -> EXCEPTION");
	CHECK(GRAPHICS_PIPELINE_STATE_EXCEPTION == pipeline_state_check_status(PIPELINE_STATE_CHECK_BAD_CULL_MODE), "BAD_CULL_MODE -> EXCEPTION");
	CHECK(GRAPHICS_PIPELINE_STATE_EXCEPTION == pipeline_state_check_status(PIPELINE_STATE_CHECK_BAD_FRONT_FACE), "BAD_FRONT_FACE -> EXCEPTION");
	CHECK(GRAPHICS_PIPELINE_STATE_EXCEPTION == pipeline_state_check_status(PIPELINE_STATE_CHECK_BAD_RASTERIZER_DISCARD), "BAD_RASTERIZER_DISCARD -> EXCEPTION");
	CHECK(GRAPHICS_PIPELINE_STATE_EXCEPTION == pipeline_state_check_status(PIPELINE_STATE_CHECK_BAD_DEPTH_FLAG), "BAD_DEPTH_FLAG -> EXCEPTION");
	CHECK(GRAPHICS_PIPELINE_STATE_EXCEPTION == pipeline_state_check_status(PIPELINE_STATE_CHECK_DEPTH_WRITE_WITHOUT_TEST), "DEPTH_WRITE_WITHOUT_TEST -> EXCEPTION");
	CHECK(GRAPHICS_PIPELINE_STATE_EXCEPTION == pipeline_state_check_status(PIPELINE_STATE_CHECK_BAD_COMPARE_OP), "BAD_COMPARE_OP -> EXCEPTION");
	CHECK(GRAPHICS_PIPELINE_STATE_EXCEPTION == pipeline_state_check_status(PIPELINE_STATE_CHECK_NULL_ARRAY), "NULL_ARRAY -> EXCEPTION");
	CHECK(GRAPHICS_PIPELINE_STATE_EXCEPTION == pipeline_state_check_status(PIPELINE_STATE_CHECK_BAD_BLEND_COUNT), "BAD_BLEND_COUNT -> EXCEPTION");
	CHECK(GRAPHICS_PIPELINE_STATE_EXCEPTION == pipeline_state_check_status(PIPELINE_STATE_CHECK_BAD_BLEND_ENABLE), "BAD_BLEND_ENABLE -> EXCEPTION");
	CHECK(GRAPHICS_PIPELINE_STATE_EXCEPTION == pipeline_state_check_status(PIPELINE_STATE_CHECK_BAD_BLEND_FACTOR), "BAD_BLEND_FACTOR -> EXCEPTION");
	CHECK(GRAPHICS_PIPELINE_STATE_EXCEPTION == pipeline_state_check_status(PIPELINE_STATE_CHECK_BAD_BLEND_OP), "BAD_BLEND_OP -> EXCEPTION");
	CHECK(GRAPHICS_PIPELINE_STATE_EXCEPTION == pipeline_state_check_status(PIPELINE_STATE_CHECK_BAD_WRITE_MASK), "BAD_WRITE_MASK -> EXCEPTION");
	CHECK(GRAPHICS_PIPELINE_STATE_EXCEPTION == pipeline_state_check_status(PIPELINE_STATE_CHECK_BAD_SAMPLE_COUNT), "BAD_SAMPLE_COUNT -> EXCEPTION");

	printf("  ok status mapping\n");
}

int main(void)
{
	int failure_count = 0;
	int* failures = &failure_count;

	printf("Abyssal Engine pipeline state description tests\n");
	test_valid_inputs(failures);
	test_invalid_inputs(failures);
	test_checking_order(failures);
	test_status_mapping(failures);

	if(0 != failure_count)
	{
		fprintf(stderr, "%d failure(s)\n", failure_count);
		return 1;
	}
	printf("All pipeline state description tests passed\n");
	return 0;
}
