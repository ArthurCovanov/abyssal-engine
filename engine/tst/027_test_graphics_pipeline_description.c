/**
 * @file    027_test_graphics_pipeline_description.c
 * @brief   Unit tests of the pure graphics pipeline description validator,
 *          deep copy, and pipeline table (rendering/description/graphics_pipeline_description.h,
 *          rendering/pipeline/pipeline_table.h).
 *
 * @details Linked without Vulkan or allocation: tests color attachment count,
 *          attachments validation, description validation (components and order),
 *          deep copy (arena, copy size, overflow, pointer isolation, empty arrays),
 *          and pipeline table (add, capacity, storage, handle, find, remove, reuse).
 *
 * @par Français
 *          Tests unitaires de la validation, de la copie profonde et de la table
 *          de pipelines graphiques (pures, sans Vulkan ni allocation).
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdalign.h>

#include "rendering/description/graphics_pipeline_description.h"
#include "rendering/description/shader_description.h"
#include "rendering/description/pipeline_layout_description.h"
#include "rendering/description/vertex_input_description.h"
#include "rendering/description/pipeline_state_description.h"
#include "rendering/pipeline/pipeline_table.h"
#include "memory/arena.h"
#include "shader_test_module.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/* Minimal SPIR-V: header + OpEntryPoint Vertex "main" + OpEntryPoint Fragment "main" */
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

static void test_color_attachment_count(int* failures)
{
	abyssal_engine_pipeline_attachments_desc att = { 0 };
	att.color_attachment_count = 0;
	CHECK(1u == graphics_pipeline_color_attachment_count(&att), "attachment count 0 -> 1");
	att.color_attachment_count = 1;
	CHECK(1u == graphics_pipeline_color_attachment_count(&att), "attachment count 1 -> 1");
	att.color_attachment_count = 2;
	CHECK(2u == graphics_pipeline_color_attachment_count(&att), "attachment count 2 -> 2");
	printf("  ok color attachment count\n");
}

static void test_attachments_validate(int* failures)
{
	abyssal_engine_pipeline_attachments_desc att = { 0 };
	abyssal_engine_color_format fmt = ABYSSAL_COLOR_FORMAT_SWAPCHAIN;

	att.color_attachment_count = 0;
	att.color_formats = NULL;
	CHECK(RETURN_SUCCESS == graphics_pipeline_attachments_validate(&att), "attachments count 0 -> OK");

	att.color_attachment_count = 1;
	att.color_formats = NULL;
	CHECK(GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION == graphics_pipeline_attachments_validate(&att), "attachments count 1 with NULL formats -> EXCEPTION");

	att.color_formats = &fmt;
	att.color_attachment_count = ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS + 1;
	CHECK(GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION == graphics_pipeline_attachments_validate(&att), "attachments count > max -> EXCEPTION");

	att.color_attachment_count = 1;
	fmt = (abyssal_engine_color_format)ABYSSAL_COLOR_FORMAT_COUNT;
	CHECK(GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION == graphics_pipeline_attachments_validate(&att), "attachments format == COUNT -> EXCEPTION");

	fmt = ABYSSAL_COLOR_FORMAT_SWAPCHAIN;
	CHECK(RETURN_SUCCESS == graphics_pipeline_attachments_validate(&att), "attachments valid -> OK");

	printf("  ok attachments validate\n");
}

static void test_desc_validate(int* failures)
{
	abyssal_engine_shader_desc shaders[2] = {
		desc_of(ABYSSAL_SHADER_STAGE_VERTEX),
		desc_of(ABYSSAL_SHADER_STAGE_FRAGMENT)
	};

	abyssal_engine_graphics_pipeline_desc desc = { 0 };
	desc.shaders = shaders;
	desc.shader_count = 2;

	CHECK(RETURN_SUCCESS == graphics_pipeline_desc_validate(&desc), "valid minimal graphics pipeline desc -> OK");

	/* Test individual check failures */
	/* 1. Shaders invalid */
	desc.shader_count = 1;
	desc.shaders = NULL;
	CHECK(RETURN_SUCCESS != graphics_pipeline_desc_validate(&desc), "invalid shaders -> error");
	desc.shaders = shaders;
	desc.shader_count = 2;

	/* 2. Layout invalid */
	desc.layout.push_constant_range_count = 999;
	CHECK(RETURN_SUCCESS != graphics_pipeline_desc_validate(&desc), "invalid layout -> error");
	desc.layout.push_constant_range_count = 0;

	/* 3. Vertex input invalid */
	desc.vertex_input.binding_count = 999;
	CHECK(RETURN_SUCCESS != graphics_pipeline_desc_validate(&desc), "invalid vertex input -> error");
	desc.vertex_input.binding_count = 0;

	/* 4. Attachments invalid */
	desc.attachments.color_attachment_count = 999;
	CHECK(RETURN_SUCCESS != graphics_pipeline_desc_validate(&desc), "invalid attachments -> error");
	desc.attachments.color_attachment_count = 0;

	/* 5. States invalid (e.g. topology == COUNT) */
	desc.state.topology = (abyssal_engine_primitive_topology)ABYSSAL_PRIMITIVE_TOPOLOGY_COUNT;
	CHECK(RETURN_SUCCESS != graphics_pipeline_desc_validate(&desc), "invalid state -> error");
	desc.state.topology = ABYSSAL_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

	/* Test checking order between adjacent pairs */
	/* Shaders < Layout */
	desc.shader_count = 1;
	desc.shaders = NULL;
	desc.layout.push_constant_range_count = 999;
	CHECK(shader_check_status(shader_set_check(desc.shaders, desc.shader_count)) == graphics_pipeline_desc_validate(&desc), "order: shaders < layout -> shaders wins");
	desc.shaders = shaders;
	desc.shader_count = 2;
	desc.layout.push_constant_range_count = 0;

	/* Layout < Vertex Input */
	desc.layout.push_constant_range_count = 999;
	desc.vertex_input.binding_count = 999;
	CHECK(pipeline_layout_check_status(pipeline_layout_desc_check(&(desc.layout))) == graphics_pipeline_desc_validate(&desc), "order: layout < vertex input -> layout wins");
	desc.layout.push_constant_range_count = 0;
	desc.vertex_input.binding_count = 0;

	/* Vertex Input < Attachments */
	desc.vertex_input.binding_count = 999;
	desc.attachments.color_attachment_count = 999;
	CHECK(vertex_input_check_status(vertex_input_desc_check(&(desc.vertex_input))) == graphics_pipeline_desc_validate(&desc), "order: vertex input < attachments -> vertex input wins");
	desc.vertex_input.binding_count = 0;
	desc.attachments.color_attachment_count = 0;

	/* Attachments < States */
	desc.attachments.color_attachment_count = 999;
	desc.state.topology = (abyssal_engine_primitive_topology)ABYSSAL_PRIMITIVE_TOPOLOGY_COUNT;
	CHECK(graphics_pipeline_attachments_validate(&(desc.attachments)) == graphics_pipeline_desc_validate(&desc), "order: attachments < states -> attachments wins");
	desc.attachments.color_attachment_count = 0;
	desc.state.topology = ABYSSAL_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

	printf("  ok desc validate and order\n");
}

static void test_desc_copy(int* failures)
{
	abyssal_engine_shader_desc shaders[2] = {
		desc_of(ABYSSAL_SHADER_STAGE_VERTEX),
		desc_of(ABYSSAL_SHADER_STAGE_FRAGMENT)
	};

	abyssal_engine_push_constant_range pcr = { ABYSSAL_SHADER_STAGE_VERTEX, 0, 16 };
	abyssal_engine_descriptor_binding binding = { 0, ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER, 1, ABYSSAL_SHADER_STAGE_VERTEX };
	abyssal_engine_descriptor_set_layout_desc set_layout = { &binding, 1 };
	abyssal_engine_pipeline_layout_desc layout = { &pcr, 1, &set_layout, 1 };

	abyssal_engine_vertex_binding_desc vb = { 0, 16, ABYSSAL_VERTEX_INPUT_RATE_VERTEX };
	abyssal_engine_vertex_attribute_desc attr = { 0, 0, ABYSSAL_VERTEX_FORMAT_FLOAT32X4, 0 };
	abyssal_engine_vertex_input_desc vi = { &vb, 1, &attr, 1 };

	abyssal_engine_color_blend_attachment_state blend = { 0, ABYSSAL_BLEND_FACTOR_ZERO, ABYSSAL_BLEND_FACTOR_ZERO, ABYSSAL_BLEND_OP_ADD, ABYSSAL_BLEND_FACTOR_ZERO, ABYSSAL_BLEND_FACTOR_ZERO, ABYSSAL_BLEND_OP_ADD, ABYSSAL_COLOR_WRITE_ALL };
	abyssal_engine_pipeline_state_desc state = { ABYSSAL_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, { ABYSSAL_POLYGON_MODE_FILL, ABYSSAL_CULL_MODE_BACK, ABYSSAL_FRONT_FACE_CLOCKWISE, 0 }, { 0, 0, ABYSSAL_COMPARE_OP_LESS }, &blend, 1, { 1 } };

	abyssal_engine_color_format fmt = ABYSSAL_COLOR_FORMAT_SWAPCHAIN;
	abyssal_engine_pipeline_attachments_desc att = { &fmt, 1 };

	abyssal_engine_graphics_pipeline_desc desc = { shaders, 2, layout, vi, state, att };

	size_t copy_size = graphics_pipeline_desc_copy_size(&desc);
	CHECK(copy_size > 0, "copy_size > 0");

	/* Measure pass via NULL arena base matches copy size */
	engine_arena measure_arena;
	engine_arena_init(&measure_arena, NULL, 0);
	(void)graphics_pipeline_desc_copy(&measure_arena, &desc);
	CHECK(engine_arena_used(&measure_arena, 1) == copy_size, "measure size equals used size");

	/* Allocate aligned buffer of exact copy size */
	alignas(max_align_t) unsigned char buf[1024];
	CHECK(copy_size <= sizeof(buf), "buf big enough for copy");

	engine_arena arena;
	engine_arena_init(&arena, buf, copy_size);
	abyssal_engine_graphics_pipeline_desc copy = graphics_pipeline_desc_copy(&arena, &desc);
	CHECK(0 == arena.overflow, "copy into exact size buffer -> no overflow");

	/* Verify pointers point inside buffer and differ from source */
	CHECK((const unsigned char*)copy.shaders >= buf && (const unsigned char*)copy.shaders < buf + copy_size, "shaders pointer inside buf");
	CHECK(copy.shaders != desc.shaders, "shaders pointer differs from source");
	CHECK((const unsigned char*)copy.shaders[0].code >= buf && (const unsigned char*)copy.shaders[0].code < buf + copy_size, "shader code pointer inside buf");
	CHECK(copy.shaders[0].code != shaders[0].code, "shader code pointer differs from source");
	CHECK((const unsigned char*)copy.shaders[0].entry_point >= buf && (const unsigned char*)copy.shaders[0].entry_point < buf + copy_size, "entry point pointer inside buf");
	CHECK(copy.shaders[0].entry_point != shaders[0].entry_point, "entry point pointer differs from source");

	/* Overwrite source buffers -> copy is unchanged */
	uint32_t orig_val = copy.shaders[0].code[0];
	uint32_t mutable_spv[15];
	memcpy(mutable_spv, k_spv, sizeof(k_spv));
	shaders[0].code = mutable_spv;
	mutable_spv[0] = 0xDEADBEEFu;
	CHECK(copy.shaders[0].code[0] == orig_val, "copy unaffected by modifying source shader code");

	/* Test buffer too small (copy_size - 1) -> overflow */
	if(copy_size > 0)
	{
		engine_arena small_arena;
		engine_arena_init(&small_arena, buf, copy_size - 1);
		(void)graphics_pipeline_desc_copy(&small_arena, &desc);
		CHECK(1 == small_arena.overflow, "buffer of copy_size-1 sets arena overflow");
	}

	/* Test empty arrays -> NULL pointers in copy */
	abyssal_engine_graphics_pipeline_desc empty_desc = { 0 };
	engine_arena empty_arena;
	engine_arena_init(&empty_arena, buf, sizeof(buf));
	abyssal_engine_graphics_pipeline_desc empty_copy = graphics_pipeline_desc_copy(&empty_arena, &empty_desc);
	CHECK(NULL == empty_copy.shaders, "empty shaders -> NULL");
	CHECK(NULL == empty_copy.layout.push_constant_ranges, "empty push ranges -> NULL");
	CHECK(NULL == empty_copy.layout.set_layouts, "empty set layouts -> NULL");
	CHECK(NULL == empty_copy.vertex_input.bindings, "empty vertex bindings -> NULL");
	CHECK(NULL == empty_copy.vertex_input.attributes, "empty vertex attributes -> NULL");
	CHECK(NULL == empty_copy.state.color_blend_attachments, "empty blend attachments -> NULL");
	CHECK(NULL == empty_copy.attachments.color_formats, "empty color formats -> NULL");

	printf("  ok desc copy and size\n");
}

static void test_pipeline_table(int* failures)
{
	abyssal_engine_shader_desc shaders[2] = {
		desc_of(ABYSSAL_SHADER_STAGE_VERTEX),
		desc_of(ABYSSAL_SHADER_STAGE_FRAGMENT)
	};
	abyssal_engine_graphics_pipeline_desc desc = { shaders, 2, { 0 }, { 0 }, { 0 }, { 0 } };

	alignas(max_align_t) unsigned char storage1[512];
	alignas(max_align_t) unsigned char storage2[512];
	alignas(max_align_t) unsigned char small_storage[4];

	pipeline_slot slots[3] = {
		{ { 0 }, NULL, 0, 0, 0 },
		{ { 0 }, storage1, sizeof(storage1), 0, 0 },
		{ { 0 }, storage2, sizeof(storage2), 0, 0 }
	};

	pipeline_table table = { slots, 3 };
	uint32_t slot_idx = 0;

	/* 1. Add valid desc to slot 1 */
	CHECK(RETURN_SUCCESS == pipeline_table_add(&table, &desc, &slot_idx), "pipeline_table_add slot 1 -> SUCCESS");
	CHECK(1u == slot_idx, "added to slot 1");
	CHECK(1 == slots[1].live, "slot 1 is live");

	/* 2. Add valid desc to slot 2 */
	CHECK(RETURN_SUCCESS == pipeline_table_add(&table, &desc, &slot_idx), "pipeline_table_add slot 2 -> SUCCESS");
	CHECK(2u == slot_idx, "added to slot 2");
	CHECK(1 == slots[2].live, "slot 2 is live");

	/* 3. Table full -> CAPACITY_EXCEPTION */
	CHECK(GRAPHICS_PIPELINE_CAPACITY_EXCEPTION == pipeline_table_add(&table, &desc, &slot_idx), "pipeline_table_add when full -> CAPACITY_EXCEPTION");

	/* 4. Remove slot 1 */
	abyssal_engine_graphics_pipeline h1 = pipeline_table_handle(&table, 1);
	CHECK(h1.id != 0, "handle 1 != 0");

	uint32_t found_slot = 0;
	CHECK(1 == pipeline_table_find(&table, h1, &found_slot) && found_slot == 1, "pipeline_table_find live h1 -> found slot 1");

	pipeline_table_remove(&table, 1);
	CHECK(0 == slots[1].live, "slot 1 not live after remove");
	CHECK(0 == pipeline_table_find(&table, h1, &found_slot), "stale handle h1 after remove -> not found");

	/* 5. Storage too small -> CAPACITY_EXCEPTION and slot left not live */
	slots[1].storage = small_storage;
	slots[1].storage_size = sizeof(small_storage);
	CHECK(GRAPHICS_PIPELINE_CAPACITY_EXCEPTION == pipeline_table_add(&table, &desc, &slot_idx), "pipeline_table_add with too-small storage -> CAPACITY_EXCEPTION");
	CHECK(0 == slots[1].live, "slot left not live on capacity exception");
	slots[1].storage = storage1;
	slots[1].storage_size = sizeof(storage1);

	/* 6. Reuse slot 1 */
	CHECK(RETURN_SUCCESS == pipeline_table_add(&table, &desc, &slot_idx), "pipeline_table_add reuse slot 1 -> SUCCESS");
	CHECK(1u == slot_idx, "reused slot 1");
	abyssal_engine_graphics_pipeline h1_new = pipeline_table_handle(&table, 1);
	CHECK(h1_new.id != h1.id, "new handle has different id / generation");
	CHECK(1 == pipeline_table_find(&table, h1_new, &found_slot) && found_slot == 1, "new handle found");

	/* 7. Additional find rejections */
	abyssal_engine_graphics_pipeline zero_handle = { 0 };
	abyssal_engine_graphics_pipeline frame_handle = pipeline_table_handle(&table, 0);
	abyssal_engine_graphics_pipeline oob_handle = { (uint32_t)table.count };

	CHECK(0 == pipeline_table_find(&table, zero_handle, &found_slot), "find handle id 0 -> rejected");
	CHECK(0 == pipeline_table_find(&table, frame_handle, &found_slot), "find frame slot 0 handle -> rejected");
	CHECK(0 == pipeline_table_find(&table, oob_handle, &found_slot), "find out of range handle -> rejected");

	printf("  ok pipeline table operations\n");
}

int main(void)
{
	int failure_count = 0;
	int* failures = &failure_count;

	printf("Abyssal Engine graphics pipeline description and pipeline table tests\n");
	test_color_attachment_count(failures);
	test_attachments_validate(failures);
	test_desc_validate(failures);
	test_desc_copy(failures);
	test_pipeline_table(failures);

	if(0 != failure_count)
	{
		fprintf(stderr, "%d failure(s)\n", failure_count);
		return 1;
	}
	printf("All graphics pipeline description tests passed\n");
	return 0;
}
