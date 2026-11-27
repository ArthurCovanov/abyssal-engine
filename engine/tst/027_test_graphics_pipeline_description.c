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

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/* Minimal SPIR-V: header + OpEntryPoint Vertex "main" + OpEntryPoint Fragment "main" */
static const uint32_t k_spv[15] = {
	0x07230203u, 0x00010000u, 0, 8, 0,
	0x0005000Fu, 0, 1, 0x6e69616du, 0,
	0x0005000Fu, 4, 2, 0x6e69616du, 0
};

/** 1 when [p, p + size) lies inside [base, base + base_size). */
static int inside(const void* p, size_t size, const unsigned char* base, size_t base_size)
{
	const unsigned char* q = (const unsigned char*)p;
	return NULL != q && q >= base && q + size <= base + base_size;
}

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

	/* Valid formats beyond the maximum: only the count can reject them / formats valides au-delà du maximum */
	abyssal_engine_color_format many[ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS + 2];
	memset(many, 0, sizeof(many));
	att.color_formats = many;
	att.color_attachment_count = ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS;
	CHECK(RETURN_SUCCESS == graphics_pipeline_attachments_validate(&att), "attachments count == max -> OK");
	att.color_attachment_count = ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS + 1;
	CHECK(GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION == graphics_pipeline_attachments_validate(&att), "attachments count max + 1 (valid formats) -> EXCEPTION");
	att.color_attachment_count = ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS + 2;
	CHECK(GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION == graphics_pipeline_attachments_validate(&att), "attachments count max + 2 (valid formats) -> EXCEPTION");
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

	/* Each part reports its own status / chaque partie rend son propre code */
	desc.shader_count = 1;
	desc.shaders = NULL;
	CHECK(GRAPHICS_SHADER_EXCEPTION == graphics_pipeline_desc_validate(&desc), "shaders NULL with count -> GRAPHICS_SHADER_EXCEPTION");
	desc.shaders = shaders;
	shaders[0].stage = ABYSSAL_SHADER_STAGE_GEOMETRY;
	CHECK(GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION == graphics_pipeline_desc_validate(&desc), "geometry stage -> GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION");
	shaders[0].stage = ABYSSAL_SHADER_STAGE_VERTEX;
	desc.shaders = shaders;
	CHECK(GRAPHICS_SHADER_EXCEPTION == graphics_pipeline_desc_validate(&desc), "vertex shader alone -> GRAPHICS_SHADER_EXCEPTION");
	desc.shader_count = 2;

	desc.layout.push_constant_range_count = 999;
	CHECK(GRAPHICS_PIPELINE_LAYOUT_EXCEPTION == graphics_pipeline_desc_validate(&desc), "invalid layout -> GRAPHICS_PIPELINE_LAYOUT_EXCEPTION");
	desc.layout.push_constant_range_count = 0;

	desc.vertex_input.binding_count = 999;
	CHECK(GRAPHICS_VERTEX_INPUT_EXCEPTION == graphics_pipeline_desc_validate(&desc), "invalid vertex input -> GRAPHICS_VERTEX_INPUT_EXCEPTION");
	desc.vertex_input.binding_count = 0;

	desc.attachments.color_attachment_count = 999;
	CHECK(GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION == graphics_pipeline_desc_validate(&desc), "invalid attachments -> GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION");
	desc.attachments.color_attachment_count = 0;

	desc.state.topology = (abyssal_engine_primitive_topology)ABYSSAL_PRIMITIVE_TOPOLOGY_COUNT;
	CHECK(GRAPHICS_PIPELINE_STATE_EXCEPTION == graphics_pipeline_desc_validate(&desc), "invalid state -> GRAPHICS_PIPELINE_STATE_EXCEPTION");
	desc.state.topology = ABYSSAL_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	desc.state.depth.test_enable = 1;
	CHECK(GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION == graphics_pipeline_desc_validate(&desc), "depth test -> GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION");
	desc.state.depth.test_enable = 0;

	/* The blend array is checked against the colour attachment count of the pipeline */
	abyssal_engine_color_blend_attachment_state blends[2];
	memset(blends, 0, sizeof(blends));
	desc.state.color_blend_attachments = blends;
	desc.state.color_blend_attachment_count = 1;
	CHECK(RETURN_SUCCESS == graphics_pipeline_desc_validate(&desc), "one blend state for the default single attachment -> OK");
	desc.state.color_blend_attachment_count = 2;
	CHECK(GRAPHICS_PIPELINE_STATE_EXCEPTION == graphics_pipeline_desc_validate(&desc), "two blend states for one attachment -> STATE_EXCEPTION");
	desc.state.color_blend_attachments = NULL;
	desc.state.color_blend_attachment_count = 0;

	/* No shaders is accepted here (headless config); the callers decide */
	desc.shaders = NULL;
	desc.shader_count = 0;
	CHECK(RETURN_SUCCESS == graphics_pipeline_desc_validate(&desc), "no shaders at all -> OK at this level");
	desc.shaders = shaders;
	desc.shader_count = 2;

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

	abyssal_engine_push_constant_range pcr = { ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0, 16 };
	abyssal_engine_descriptor_binding binding = { 0, ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER, 1, ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX) };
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
	CHECK(RETURN_SUCCESS == graphics_pipeline_desc_validate(&desc), "copy fixture is a valid description");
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

	/* Every pointer of the copy points inside the buffer, contents equal / tout pointe dans le tampon */
	CHECK(inside(copy.shaders, 2 * sizeof(abyssal_engine_shader_desc), buf, copy_size) && 2 == copy.shader_count
	      && ABYSSAL_SHADER_STAGE_VERTEX == copy.shaders[0].stage && ABYSSAL_SHADER_STAGE_FRAGMENT == copy.shaders[1].stage,
	      "shader array copied");
	for(uint32_t i = 0; i < 2; i++)
	{
		CHECK(inside(copy.shaders[i].code, sizeof(k_spv), buf, copy_size) && copy.shaders[i].size_bytes == sizeof(k_spv)
		      && 0 == memcmp(copy.shaders[i].code, k_spv, sizeof(k_spv)), "SPIR-V words copied");
		CHECK(inside(copy.shaders[i].entry_point, sizeof("main"), buf, copy_size) && 0 == strcmp("main", copy.shaders[i].entry_point),
		      "entry point copied");
	}
	CHECK(copy.shaders[0].code != copy.shaders[1].code, "one word copy per shader");
	CHECK(inside(copy.layout.push_constant_ranges, sizeof(pcr), buf, copy_size) && 1 == copy.layout.push_constant_range_count
	      && 0 == memcmp(copy.layout.push_constant_ranges, &pcr, sizeof(pcr)), "push constant ranges copied");
	CHECK(inside(copy.layout.set_layouts, sizeof(set_layout), buf, copy_size) && 1 == copy.layout.set_layout_count
	      && 1 == copy.layout.set_layouts[0].binding_count, "set layouts copied");
	CHECK(inside(copy.layout.set_layouts[0].bindings, sizeof(binding), buf, copy_size)
	      && 0 == memcmp(copy.layout.set_layouts[0].bindings, &binding, sizeof(binding)), "set layout bindings copied");
	CHECK(inside(copy.vertex_input.bindings, sizeof(vb), buf, copy_size) && 1 == copy.vertex_input.binding_count
	      && 0 == memcmp(copy.vertex_input.bindings, &vb, sizeof(vb)), "vertex bindings copied");
	CHECK(inside(copy.vertex_input.attributes, sizeof(attr), buf, copy_size) && 1 == copy.vertex_input.attribute_count
	      && 0 == memcmp(copy.vertex_input.attributes, &attr, sizeof(attr)), "vertex attributes copied");
	CHECK(inside(copy.state.color_blend_attachments, sizeof(blend), buf, copy_size) && 1 == copy.state.color_blend_attachment_count
	      && 0 == memcmp(copy.state.color_blend_attachments, &blend, sizeof(blend)), "blend states copied");
	CHECK(ABYSSAL_COMPARE_OP_LESS == copy.state.depth.compare_op && 1 == copy.state.multisample.sample_count, "scalar states copied");
	CHECK(inside(copy.attachments.color_formats, sizeof(fmt), buf, copy_size) && 1 == copy.attachments.color_attachment_count
	      && ABYSSAL_COLOR_FORMAT_SWAPCHAIN == copy.attachments.color_formats[0], "colour formats copied");

	/* Test buffer too small (copy_size - 1) -> overflow */
	if(copy_size > 0)
	{
		engine_arena small_arena;
		engine_arena_init(&small_arena, buf, copy_size - 1);
		(void)graphics_pipeline_desc_copy(&small_arena, &desc);
		CHECK(1 == small_arena.overflow, "buffer of copy_size-1 sets arena overflow");
	}

	/* Destroy the sources: the copy is unchanged / sources écrasées : copie intacte */
	memset(shaders, 0, sizeof(shaders));
	memset(&pcr, 0xFF, sizeof(pcr));
	memset(&binding, 0xFF, sizeof(binding));
	memset(&set_layout, 0, sizeof(set_layout));
	memset(&vb, 0xFF, sizeof(vb));
	memset(&attr, 0xFF, sizeof(attr));
	memset(&blend, 0xFF, sizeof(blend));
	fmt = ABYSSAL_COLOR_FORMAT_COUNT;
	CHECK(ABYSSAL_SHADER_STAGE_FRAGMENT == copy.shaders[1].stage && 0 == strcmp("main", copy.shaders[0].entry_point)
	      && 0 == memcmp(copy.shaders[1].code, k_spv, sizeof(k_spv)), "shaders independent of the source");
	CHECK(16u == copy.layout.push_constant_ranges[0].size && 1 == copy.layout.set_layouts[0].binding_count
	      && 1u == copy.layout.set_layouts[0].bindings[0].count, "layout independent of the source");
	CHECK(16u == copy.vertex_input.bindings[0].stride && ABYSSAL_VERTEX_FORMAT_FLOAT32X4 == copy.vertex_input.attributes[0].format,
	      "vertex input independent of the source");
	CHECK(ABYSSAL_COLOR_WRITE_ALL == copy.state.color_blend_attachments[0].color_write_mask
	      && ABYSSAL_COLOR_FORMAT_SWAPCHAIN == copy.attachments.color_formats[0], "blend and formats independent of the source");

	/* Size grows with each array, also with a second set / la taille croît avec chaque tableau */
	abyssal_engine_graphics_pipeline_desc smaller = copy;
	smaller.vertex_input.attribute_count = 0;
	smaller.vertex_input.attributes = NULL;
	CHECK(graphics_pipeline_desc_copy_size(&smaller) < copy_size, "size shrinks without the attribute array");
	smaller = copy;
	smaller.layout.set_layouts = NULL;
	smaller.layout.set_layout_count = 0;
	CHECK(graphics_pipeline_desc_copy_size(&smaller) + sizeof(set_layout) + sizeof(binding) <= copy_size, "size covers sets and their bindings");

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

	/* Slot 0 is live like the drawn pipeline of an engine: never reachable through a handle */
	pipeline_slot slots[3] = {
		{ { 0 }, NULL, 0, 0, 1 },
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

	CHECK(2 == slots[1].desc.shader_count && NULL != slots[1].desc.shaders, "slot 1 holds the copy");
	pipeline_table_remove(&table, 1);
	CHECK(0 == slots[1].live, "slot 1 not live after remove");
	CHECK(0 == slots[1].desc.shader_count && NULL == slots[1].desc.shaders, "removed slot description cleared");
	CHECK(0 == pipeline_table_find(&table, h1, &found_slot), "stale handle h1 after remove -> not found");
	CHECK(0 == pipeline_table_find(&table, pipeline_table_handle(&table, 1), &found_slot),
	      "current-generation handle of a free slot -> not found");

	/* 5. Storage one byte short -> CAPACITY_EXCEPTION and slot left not live; exact size fits */
	const size_t need = graphics_pipeline_desc_copy_size(&desc);
	CHECK(need > sizeof(small_storage) && need <= sizeof(storage1), "fixture copy size between the storages");
	slots[1].storage_size = need - 1u;
	CHECK(GRAPHICS_PIPELINE_CAPACITY_EXCEPTION == pipeline_table_add(&table, &desc, &slot_idx), "storage one byte short -> CAPACITY_EXCEPTION");
	CHECK(0 == slots[1].live, "slot left not live when one byte short");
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
	CHECK(0 == pipeline_table_find(&table, h1, &found_slot), "stale handle of a reused slot -> not found");
	slots[1].storage_size = need;
	pipeline_table_remove(&table, 1);
	CHECK(RETURN_SUCCESS == pipeline_table_add(&table, &desc, &slot_idx) && 1u == slot_idx, "storage of exactly the copy size fits");

	/* 7. Additional find rejections */
	abyssal_engine_graphics_pipeline zero_handle = { 0 };
	abyssal_engine_graphics_pipeline frame_handle = pipeline_table_handle(&table, 0);
	abyssal_engine_graphics_pipeline oob_handle = { (uint32_t)table.count };

	CHECK(0 == pipeline_table_find(&table, zero_handle, &found_slot), "find handle id 0 -> rejected");
	CHECK(0 == pipeline_table_find(&table, frame_handle, &found_slot), "find frame slot 0 handle -> rejected");
	CHECK(0 == pipeline_table_find(&table, oob_handle, &found_slot), "find out of range handle -> rejected");

	/* 8. Headless engine: slot 0 free (no drawn pipeline) is never used for a run-time pipeline */
	pipeline_slot headless_slots[2] = {
		{ { 0 }, NULL, 0, 0, 0 },
		{ { 0 }, storage2, sizeof(storage2), 0, 0 }
	};
	pipeline_table headless = { headless_slots, 2 };
	CHECK(RETURN_SUCCESS == pipeline_table_add(&headless, &desc, &slot_idx) && 1u == slot_idx && 0 == headless_slots[0].live,
	      "headless table: first run-time pipeline in slot 1, slot 0 untouched");
	CHECK(GRAPHICS_PIPELINE_CAPACITY_EXCEPTION == pipeline_table_add(&headless, &desc, &slot_idx), "headless table full with one run-time slot");

	printf("  ok pipeline table operations\n");
}

/* Generation exhaustion: a slot released 65 535 times is retired, so no handle value
 * repeats (a wrapped 16-bit generation would accept a stale handle again). A failed
 * create (rollback) frees the slot without spending a generation. */
static void test_pipeline_table_generation(int* failures)
{
	abyssal_engine_shader_desc shaders[2] = {
		desc_of(ABYSSAL_SHADER_STAGE_VERTEX),
		desc_of(ABYSSAL_SHADER_STAGE_FRAGMENT)
	};
	abyssal_engine_graphics_pipeline_desc desc = { shaders, 2, { 0 }, { 0 }, { 0 }, { 0 } };
	alignas(max_align_t) unsigned char storage1[512];
	alignas(max_align_t) unsigned char storage2[512];
	pipeline_slot slots[3] = {
		{ { 0 }, NULL, 0, 0, 1 },
		{ { 0 }, storage1, sizeof(storage1), 0, 0 },
		{ { 0 }, storage2, sizeof(storage2), 0, 0 }
	};
	pipeline_table table = { slots, 2 }; /* one run-time slot first */
	uint32_t slot_idx = 0;
	uint32_t found = 0;
	uint32_t i = 0;
	int all_ok = 1;

	/* Rollback: slot freed, generation kept */
	CHECK(RETURN_SUCCESS == pipeline_table_add(&table, &desc, &slot_idx) && 1u == slot_idx, "add before rollback");
	pipeline_table_rollback(&table, 1);
	CHECK(0 == slots[1].live && 0u == slots[1].generation && NULL == slots[1].desc.shaders,
	      "rollback: slot free, description cleared, generation unchanged");

	CHECK(RETURN_SUCCESS == pipeline_table_add(&table, &desc, &slot_idx) && 1u == slot_idx, "first add after rollback");
	const abyssal_engine_graphics_pipeline first = pipeline_table_handle(&table, 1);
	CHECK(0x00000001u == first.id, "first handle = generation 0, slot 1");
	pipeline_table_remove(&table, 1);
	/* 65 534 more add/remove cycles: generation 1 .. 65 534 -> 65 535 (0xFFFF) */
	for(i = 1; i < 0xFFFFu; i++)
	{
		if(RETURN_SUCCESS != pipeline_table_add(&table, &desc, &slot_idx) || 1u != slot_idx)
			all_ok = 0;
		pipeline_table_remove(&table, 1);
	}
	CHECK(all_ok, "slot 1 reused until its generation reaches 0xFFFF");
	CHECK(0xFFFFu == slots[1].generation && 0 == slots[1].retired, "generation 0xFFFF reached, slot not retired yet");

	CHECK(RETURN_SUCCESS == pipeline_table_add(&table, &desc, &slot_idx) && 1u == slot_idx, "last generation still usable");
	const abyssal_engine_graphics_pipeline last = pipeline_table_handle(&table, 1);
	CHECK(0xFFFF0001u == last.id, "last handle = generation 0xFFFF, slot 1");
	CHECK(1 == pipeline_table_find(&table, last, &found) && 1u == found, "last handle found");
	CHECK(0 == pipeline_table_find(&table, first, &found), "first handle stale while the slot is live");
	pipeline_table_remove(&table, 1);
	CHECK(1 == slots[1].retired && 0 == slots[1].live && 0xFFFFu == slots[1].generation,
	      "remove at generation 0xFFFF retires the slot (no wrap to 0)");
	CHECK(GRAPHICS_PIPELINE_CAPACITY_EXCEPTION == pipeline_table_add(&table, &desc, &slot_idx),
	      "a retired slot is never reused: only slot retired -> CAPACITY_EXCEPTION");
	CHECK(0 == pipeline_table_find(&table, first, &found), "first handle (generation 0) still refused");
	CHECK(0 == pipeline_table_find(&table, last, &found), "last handle refused after remove");

	/* Another free slot: used instead of the retired one */
	table.count = 3;
	CHECK(RETURN_SUCCESS == pipeline_table_add(&table, &desc, &slot_idx) && 2u == slot_idx,
	      "retired slot skipped: next free slot used");
	CHECK(0 == pipeline_table_find(&table, first, &found) && 0 == slots[1].live, "retired slot stays free");

	printf("  ok pipeline table generation exhaustion\n");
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
	test_pipeline_table_generation(failures);

	if(0 != failure_count)
	{
		fprintf(stderr, "%d failure(s)\n", failure_count);
		return 1;
	}
	printf("All graphics pipeline description tests passed\n");
	return 0;
}
