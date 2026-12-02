/**
 * @file    027_test_graphics_pipeline_description.c
 * @brief   Unit tests of the pure graphics pipeline description validator,
 *          deep copy, and pipeline store (rendering/description/graphics_pipeline_description.h,
 *          rendering/pipeline/pipeline_store.h).
 *
 * @details Linked without Vulkan: tests color attachment count, attachments
 *          validation, description validation (components and order), deep
 *          copy (arena, copy size, overflow, pointer isolation, empty arrays),
 *          and the pipeline store on a counting host allocator (exact-size
 *          copy, backend part, handles, rollback, remove, copy allocation
 *          failure, destroy with live pipelines, balance 0). The pool itself
 *          is tested by 029.
 *
 * @par Français
 *          Tests unitaires de la validation, de la copie profonde et du
 *          stockage des pipelines graphiques (sans Vulkan).
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdalign.h>

#include "rendering/description/graphics_pipeline_description.h"
#include "rendering/description/shader_description.h"
#include "rendering/description/pipeline_layout_description.h"
#include "rendering/description/vertex_input_description.h"
#include "rendering/description/pipeline_state_description.h"
#include "rendering/pipeline/pipeline_store.h"
#include "memory/allocator.h"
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
	abyssal_engine_format fmt = ABYSSAL_FORMAT_SWAPCHAIN;

	att.color_attachment_count = 0;
	att.color_formats = NULL;
	CHECK(RETURN_SUCCESS == graphics_pipeline_attachments_validate(&att), "attachments count 0 -> OK");

	att.color_attachment_count = 1;
	att.color_formats = NULL;
	CHECK(GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION == graphics_pipeline_attachments_validate(&att), "attachments count 1 with NULL formats -> EXCEPTION");

	/* Valid formats beyond the maximum: only the count can reject them / formats valides au-delà du maximum */
	abyssal_engine_format many[ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS + 2];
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
	fmt = (abyssal_engine_format)ABYSSAL_FORMAT_COUNT;
	CHECK(GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION == graphics_pipeline_attachments_validate(&att), "attachments format == COUNT -> EXCEPTION");

	fmt = ABYSSAL_FORMAT_SWAPCHAIN;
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
	CHECK(GRAPHICS_PIPELINE_STATE_EXCEPTION == graphics_pipeline_desc_validate(&desc), "depth test without depth attachment -> GRAPHICS_PIPELINE_STATE_EXCEPTION");
	desc.attachments.depth_format = ABYSSAL_FORMAT_D32_FLOAT;
	CHECK(RETURN_SUCCESS == graphics_pipeline_desc_validate(&desc), "depth test with a depth attachment (depth-only pipeline) -> OK");
	desc.attachments.depth_format = ABYSSAL_FORMAT_NONE;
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

	abyssal_engine_format fmt = ABYSSAL_FORMAT_SWAPCHAIN;
	abyssal_engine_pipeline_attachments_desc att = { .color_formats = &fmt, .color_attachment_count = 1, .depth_format = ABYSSAL_FORMAT_NONE };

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
	      && ABYSSAL_FORMAT_SWAPCHAIN == copy.attachments.color_formats[0], "colour formats copied");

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
	fmt = ABYSSAL_FORMAT_COUNT;
	CHECK(ABYSSAL_SHADER_STAGE_FRAGMENT == copy.shaders[1].stage && 0 == strcmp("main", copy.shaders[0].entry_point)
	      && 0 == memcmp(copy.shaders[1].code, k_spv, sizeof(k_spv)), "shaders independent of the source");
	CHECK(16u == copy.layout.push_constant_ranges[0].size && 1 == copy.layout.set_layouts[0].binding_count
	      && 1u == copy.layout.set_layouts[0].bindings[0].count, "layout independent of the source");
	CHECK(16u == copy.vertex_input.bindings[0].stride && ABYSSAL_VERTEX_FORMAT_FLOAT32X4 == copy.vertex_input.attributes[0].format,
	      "vertex input independent of the source");
	CHECK(ABYSSAL_COLOR_WRITE_ALL == copy.state.color_blend_attachments[0].color_write_mask
	      && ABYSSAL_FORMAT_SWAPCHAIN == copy.attachments.color_formats[0], "blend and formats independent of the source");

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

/** Counting allocator of the store tests (state through the user pointer). */
typedef struct store_allocator
{
	unsigned calls;        /**< allocate calls, failed ones included. */
	unsigned fail_at;      /**< The fail_at-th call returns NULL (0 = never). */
	unsigned live_blocks;
	size_t live_bytes;
	size_t last_size;      /**< Size of the last successful allocation. */
} store_allocator;

static void* store_allocate(void* user, size_t size, size_t alignment)
{
	store_allocator* allocator = (store_allocator*)user;
	allocator->calls++;
	if(allocator->calls == allocator->fail_at || alignment > _Alignof(max_align_t))
		return NULL;
	void* pointer = malloc(size);
	if(NULL != pointer)
	{
		allocator->live_blocks++;
		allocator->live_bytes += size;
		allocator->last_size = size;
	}
	return pointer;
}

static void store_release(void* user, void* pointer, size_t size, size_t alignment)
{
	store_allocator* allocator = (store_allocator*)user;
	(void)alignment;
	allocator->live_blocks--;
	allocator->live_bytes -= size;
	free(pointer);
}

/** Bytes of the pool blocks of a store (chunks + directory), for the balance checks. */
static size_t pool_bytes(const pipeline_store* store)
{
	const resource_pool* pool = &(store->pool);
	return (size_t)pool->chunk_count * pool->chunk_slots * pool->slot_size + (size_t)pool->chunk_capacity * sizeof(unsigned char*);
}

static void test_pipeline_store(int* failures)
{
	abyssal_engine_shader_desc shaders[2] = {
		desc_of(ABYSSAL_SHADER_STAGE_VERTEX),
		desc_of(ABYSSAL_SHADER_STAGE_FRAGMENT)
	};
	abyssal_engine_graphics_pipeline_desc desc = { shaders, 2, { 0 }, { 0 }, { 0 }, { 0 } };
	const abyssal_engine_vertex_binding_desc binding = { 3, 24, ABYSSAL_VERTEX_INPUT_RATE_INSTANCE };
	desc.vertex_input.bindings = &binding;
	desc.vertex_input.binding_count = 1;
	const size_t copy_size = graphics_pipeline_desc_copy_size(&desc);
	enum { BACKEND_BYTES = 72 };

	store_allocator allocator;
	memset(&allocator, 0, sizeof(allocator));
	abyssal_engine_allocator hook = { &allocator, store_allocate, store_release };
	engine_memory memory;
	CHECK(RETURN_SUCCESS == engine_memory_init(&memory, &hook), "memory with the counting allocator");
	pipeline_store store;
	pipeline_store_init(&store, &memory, BACKEND_BYTES, 2u);
	CHECK(0u == allocator.calls, "init allocates nothing");
	CHECK(store.renderer_offset >= sizeof(pipeline_entry) && 0 == store.renderer_offset % _Alignof(max_align_t)
	      && store.pool.payload_size == store.renderer_offset + BACKEND_BYTES, "backend part after the entry, aligned");

	/* Add: pool block + exact-size deep copy */
	uint32_t a = 0xFFFFu;
	CHECK(RETURN_SUCCESS == pipeline_store_add(&store, &desc, &a) && 0u == a, "first add -> slot 0");
	CHECK(3u == allocator.calls && copy_size == allocator.last_size, "chunk + directory + one copy of the exact size");
	pipeline_entry* entry = pipeline_store_entry(&store, a);
	CHECK(copy_size == entry->copy_size && NULL != entry->copy, "entry keeps its copy and its size");
	CHECK(inside(entry->desc.shaders, 2 * sizeof(abyssal_engine_shader_desc), (const unsigned char*)entry->copy, copy_size)
	      && inside(entry->desc.shaders[1].code, sizeof(k_spv), (const unsigned char*)entry->copy, copy_size)
	      && inside(entry->desc.vertex_input.bindings, sizeof(binding), (const unsigned char*)entry->copy, copy_size)
	      && entry->desc.shaders != shaders && entry->desc.vertex_input.bindings != &binding,
	      "every array of the copy lives in its own allocation, not in the source");
	CHECK(2u == entry->desc.shader_count && ABYSSAL_SHADER_STAGE_FRAGMENT == entry->desc.shaders[1].stage
	      && 0 == strcmp("main", entry->desc.shaders[1].entry_point) && 0 == memcmp(k_spv, entry->desc.shaders[1].code, sizeof(k_spv))
	      && 3u == entry->desc.vertex_input.bindings[0].binding && 24u == entry->desc.vertex_input.bindings[0].stride,
	      "copied contents equal the source");
	unsigned char* backend = (unsigned char*)pipeline_store_backend(&store, a);
	CHECK(backend == (unsigned char*)entry + store.renderer_offset, "backend part at renderer_offset of the slot");
	int zero = 1;
	size_t i = 0;
	for(i = 0; i < BACKEND_BYTES; i++)
		zero = zero && (0u == backend[i]);
	CHECK(zero, "backend part zeroed");

	/* Handles */
	const abyssal_engine_graphics_pipeline ha = pipeline_store_handle(&store, a);
	uint32_t found = 0xFFFFu;
	CHECK(((1ull << 32) | a) == ha.id, "handle = generation 1 << 32 | slot");
	CHECK(1 == pipeline_store_find(&store, ha, &found) && a == found, "live handle found");
	const abyssal_engine_graphics_pipeline zero_handle = { 0 };
	CHECK(0 == pipeline_store_find(&store, zero_handle, &found), "handle 0 refused");

	/* Rollback: copy released, slot freed, generation kept */
	uint32_t b = 0;
	CHECK(RETURN_SUCCESS == pipeline_store_add(&store, &desc, &b) && 1u == b, "second add -> slot 1");
	const abyssal_engine_graphics_pipeline hb = pipeline_store_handle(&store, b);
	pipeline_store_rollback(&store, b);
	CHECK(0 == pipeline_store_find(&store, hb, &found) && 1u == store.pool.live_count, "rolled back slot free");
	CHECK(pool_bytes(&store) + copy_size == allocator.live_bytes && 3u == allocator.live_blocks, "rollback released the copy");

	/* Remove: copy released, handle stale */
	pipeline_store_remove(&store, a);
	CHECK(0 == pipeline_store_find(&store, ha, &found) && 0u == store.pool.live_count, "removed handle stale");
	CHECK(pool_bytes(&store) == allocator.live_bytes && 2u == allocator.live_blocks, "remove released the copy");
	CHECK(NULL == pipeline_store_entry(&store, a)->copy && 0u == pipeline_store_entry(&store, a)->copy_size, "entry cleared");

	/* Copy allocation failure: nothing kept, slot back in the pool, generation unchanged */
	const uint32_t live_before = store.pool.live_count;
	const size_t bytes_before = allocator.live_bytes;
	allocator.fail_at = allocator.calls + 1u;
	uint32_t c = 0xABCDu;
	CHECK(MEMORY_ALLOCATION_EXCEPTION == pipeline_store_add(&store, &desc, &c) && 0xABCDu == c, "copy allocation failure -> status, index untouched");
	CHECK(live_before == store.pool.live_count && bytes_before == allocator.live_bytes, "nothing kept after the failure");
	CHECK(RETURN_SUCCESS == pipeline_store_add(&store, &desc, &c), "add works again after the failure");

	/* Destroy with live pipelines: copies, blocks and directory released */
	uint32_t d = 0;
	uint32_t added = 0;
	for(added = 0; added < 5u; added++)
		(void)pipeline_store_add(&store, &desc, &d);
	CHECK(6u == store.pool.live_count && 3u == store.pool.chunk_count, "6 live pipelines fill 3 blocks of 2 slots (freed slots reused)");
	pipeline_store_destroy(&store);
	CHECK(0u == allocator.live_blocks && 0u == allocator.live_bytes, "destroy releases every copy and the pool");
	CHECK(0u == memory.accounting.category[MEMORY_CATEGORY_HOST].current && 0u == memory.accounting.category[MEMORY_CATEGORY_HOST].pending,
	      "HOST accounting back to 0");
	CHECK(1u == memory.accounting.category[MEMORY_CATEGORY_HOST].failures, "the injected failure was counted once");

	printf("  ok pipeline store\n");
}

int main(void)
{
	int failure_count = 0;
	int* failures = &failure_count;

	printf("Abyssal Engine graphics pipeline description and pipeline store tests\n");
	test_color_attachment_count(failures);
	test_attachments_validate(failures);
	test_desc_validate(failures);
	test_desc_copy(failures);
	test_pipeline_store(failures);

	if(0 != failure_count)
	{
		fprintf(stderr, "%d failure(s)\n", failure_count);
		return 1;
	}
	printf("All graphics pipeline description tests passed\n");
	return 0;
}
