/**
 * @file    044_test_binding_set_description.c
 * @brief   Unit tests of the pure binding set description module (binding_set_description.h and .c).
 *
 * @par Français
 *          Tests unitaires de binding_set_description.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "rendering/description/binding_set_description.h"
#include "core/exceptions/gpu_resource_exceptions.h"
#include "core/exceptions/graphics_description_exceptions.h"
#include "core/return_codes.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

static uint32_t stage_bit(abyssal_engine_shader_stage stage)
{
	return ABYSSAL_SHADER_STAGE_BIT(stage);
}

static void test_key_build_and_equality(int* failures)
{
	abyssal_engine_descriptor_binding bindings_a[2];
	abyssal_engine_descriptor_binding bindings_b[2];
	abyssal_engine_descriptor_set_layout_desc desc_a;
	abyssal_engine_descriptor_set_layout_desc desc_b;
	set_layout_key key_a;
	set_layout_key key_b;

	/* Layout A: binding 1, then binding 3 */
	bindings_a[0].binding = 1;
	bindings_a[0].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER;
	bindings_a[0].count = 1;
	bindings_a[0].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);

	bindings_a[1].binding = 3;
	bindings_a[1].type = ABYSSAL_DESCRIPTOR_SAMPLER;
	bindings_a[1].count = 1;
	bindings_a[1].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_FRAGMENT);

	desc_a.bindings = bindings_a;
	desc_a.binding_count = 2;

	/* Layout B: binding 3, then binding 1 (reversed order) */
	bindings_b[0] = bindings_a[1];
	bindings_b[1] = bindings_a[0];

	desc_b.bindings = bindings_b;
	desc_b.binding_count = 2;

	CHECK(RETURN_SUCCESS == set_layout_key_build(&desc_a, &key_a), "build key a");
	CHECK(RETURN_SUCCESS == set_layout_key_build(&desc_b, &key_b), "build key b");

	CHECK(set_layout_key_equal(&key_a, &key_b) == 1, "keys equal despite different binding order");
	CHECK(key_a.hash == key_b.hash, "hashes equal for reordered bindings");

	/* Differing in exactly one field: binding number */
	{
		abyssal_engine_descriptor_binding bindings_c[2];
		abyssal_engine_descriptor_set_layout_desc desc_c;
		set_layout_key key_c;
		bindings_c[0] = bindings_a[0];
		bindings_c[1] = bindings_a[1];
		bindings_c[1].binding = 4; /* differs in binding number */
		desc_c.bindings = bindings_c;
		desc_c.binding_count = 2;
		CHECK(RETURN_SUCCESS == set_layout_key_build(&desc_c, &key_c), "build key c");
		CHECK(set_layout_key_equal(&key_a, &key_c) == 0, "not equal when binding number differs");
	}

	/* Differing in type */
	{
		abyssal_engine_descriptor_binding bindings_c[2];
		abyssal_engine_descriptor_set_layout_desc desc_c;
		set_layout_key key_c;
		bindings_c[0] = bindings_a[0];
		bindings_c[1] = bindings_a[1];
		bindings_c[1].type = ABYSSAL_DESCRIPTOR_SAMPLED_IMAGE;
		desc_c.bindings = bindings_c;
		desc_c.binding_count = 2;
		CHECK(RETURN_SUCCESS == set_layout_key_build(&desc_c, &key_c), "build key c type");
		CHECK(set_layout_key_equal(&key_a, &key_c) == 0, "not equal when type differs");
	}

	/* Differing in count */
	{
		abyssal_engine_descriptor_binding bindings_c[2];
		abyssal_engine_descriptor_set_layout_desc desc_c;
		set_layout_key key_c;
		bindings_c[0] = bindings_a[0];
		bindings_c[1] = bindings_a[1];
		bindings_c[1].count = 2;
		desc_c.bindings = bindings_c;
		desc_c.binding_count = 2;
		CHECK(RETURN_SUCCESS == set_layout_key_build(&desc_c, &key_c), "build key c count");
		CHECK(set_layout_key_equal(&key_a, &key_c) == 0, "not equal when count differs");
	}

	/* Differing in stage_flags */
	{
		abyssal_engine_descriptor_binding bindings_c[2];
		abyssal_engine_descriptor_set_layout_desc desc_c;
		set_layout_key key_c;
		bindings_c[0] = bindings_a[0];
		bindings_c[1] = bindings_a[1];
		bindings_c[1].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
		desc_c.bindings = bindings_c;
		desc_c.binding_count = 2;
		CHECK(RETURN_SUCCESS == set_layout_key_build(&desc_c, &key_c), "build key c stage");
		CHECK(set_layout_key_equal(&key_a, &key_c) == 0, "not equal when stage_flags differs");
	}

	/* Extra binding */
	{
		abyssal_engine_descriptor_binding bindings_c[3];
		abyssal_engine_descriptor_set_layout_desc desc_c;
		set_layout_key key_c;
		bindings_c[0] = bindings_a[0];
		bindings_c[1] = bindings_a[1];
		bindings_c[2].binding = 5;
		bindings_c[2].type = ABYSSAL_DESCRIPTOR_STORAGE_BUFFER;
		bindings_c[2].count = 1;
		bindings_c[2].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
		desc_c.bindings = bindings_c;
		desc_c.binding_count = 3;
		CHECK(RETURN_SUCCESS == set_layout_key_build(&desc_c, &key_c), "build key c extra binding");
		CHECK(set_layout_key_equal(&key_a, &key_c) == 0, "not equal with extra binding");
	}

	printf("  ok key build and equality\n");
}

static void test_counters_and_types(int* failures)
{
	abyssal_engine_descriptor_binding bindings[7];
	abyssal_engine_descriptor_set_layout_desc desc;
	set_layout_key key;

	for (int i = 0; i < 7; i++) {
		bindings[i].binding = (uint32_t)i;
		bindings[i].type = (abyssal_engine_descriptor_type)i;
		bindings[i].count = (uint32_t)(i + 1);
		bindings[i].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	}

	desc.bindings = bindings;
	desc.binding_count = 7;

	CHECK(RETURN_SUCCESS == set_layout_key_build(&desc, &key), "build all 7 types layout");
	CHECK(key.descriptor_count == 1 + 2 + 3 + 4 + 5 + 6 + 7, "exact descriptor_count sum (28)");
	CHECK(key.dynamic_count == 6, "exact dynamic_count (type 5 count is 6)");
	CHECK(key.type_counts[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER] == 1, "type count UB");
	CHECK(key.type_counts[ABYSSAL_DESCRIPTOR_STORAGE_BUFFER] == 2, "type count SB");
	CHECK(key.type_counts[ABYSSAL_DESCRIPTOR_SAMPLED_IMAGE] == 3, "type count SI");
	CHECK(key.type_counts[ABYSSAL_DESCRIPTOR_SAMPLER] == 4, "type count Sampler");
	CHECK(key.type_counts[ABYSSAL_DESCRIPTOR_STORAGE_IMAGE] == 5, "type count StorageImage");
	CHECK(key.type_counts[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC] == 6, "type count UBD");
	CHECK(key.type_counts[ABYSSAL_DESCRIPTOR_COMBINED_IMAGE_SAMPLER] == 7, "type count CIS");

	printf("  ok counters and types\n");
}

static void test_empty_layout(int* failures)
{
	abyssal_engine_descriptor_set_layout_desc desc;
	set_layout_key key;
	desc.bindings = NULL;
	desc.binding_count = 0;

	CHECK(RETURN_SUCCESS == set_layout_key_build(&desc, &key), "empty layout build success");
	CHECK(key.binding_count == 0, "empty binding_count");
	CHECK(key.descriptor_count == 0, "empty descriptor_count");
	CHECK(key.dynamic_count == 0, "empty dynamic_count");

	printf("  ok empty layout\n");
}

static void test_invalid_layouts(int* failures)
{
	abyssal_engine_descriptor_binding bindings[2];
	abyssal_engine_descriptor_set_layout_desc desc;
	set_layout_key key;

	/* NULL bindings with count > 0 */
	desc.bindings = NULL;
	desc.binding_count = 1;
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == set_layout_key_build(&desc, &key), "NULL bindings with count > 0");

	/* Duplicate binding */
	bindings[0].binding = 2; bindings[0].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER; bindings[0].count = 1; bindings[0].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	bindings[1].binding = 2; bindings[1].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER; bindings[1].count = 1; bindings[1].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	desc.bindings = bindings;
	desc.binding_count = 2;
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == set_layout_key_build(&desc, &key), "duplicate binding");

	/* Binding >= 16 */
	bindings[0].binding = 16; bindings[0].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER; bindings[0].count = 1; bindings[0].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	desc.binding_count = 1;
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == set_layout_key_build(&desc, &key), "binding >= 16");

	/* Type >= COUNT */
	bindings[0].binding = 0; bindings[0].type = (abyssal_engine_descriptor_type)ABYSSAL_DESCRIPTOR_TYPE_COUNT; bindings[0].count = 1; bindings[0].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == set_layout_key_build(&desc, &key), "type >= COUNT");

	/* Count 0 */
	bindings[0].binding = 0; bindings[0].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER; bindings[0].count = 0; bindings[0].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == set_layout_key_build(&desc, &key), "count 0");

	/* Stage flags 0 */
	bindings[0].binding = 0; bindings[0].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER; bindings[0].count = 1; bindings[0].stage_flags = 0;
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == set_layout_key_build(&desc, &key), "stage_flags 0");

	/* Unsupported stage bit (COMPUTE) */
	bindings[0].binding = 0; bindings[0].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER; bindings[0].count = 1; bindings[0].stage_flags = ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_COMPUTE);
	CHECK(GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION == set_layout_key_build(&desc, &key), "unsupported compute stage bit");

	/* Counter overflow (> UINT32_MAX) */
	bindings[0].binding = 0; bindings[0].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER; bindings[0].count = 0x80000000; bindings[0].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	bindings[1].binding = 1; bindings[1].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER; bindings[1].count = 0x80000001; bindings[1].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	desc.bindings = bindings;
	desc.binding_count = 2;
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == set_layout_key_build(&desc, &key), "counter overflow (> UINT32_MAX)");

	/* NULL pointers */
	CHECK(NULL_POINTER_EXCEPTION == set_layout_key_build(NULL, &key), "NULL layout");
	CHECK(NULL_POINTER_EXCEPTION == set_layout_key_build(&desc, NULL), "NULL out");

	printf("  ok invalid layouts\n");
}

static void test_lookups_and_indices(int* failures)
{
	abyssal_engine_descriptor_binding bindings[3];
	abyssal_engine_descriptor_set_layout_desc desc;
	set_layout_key key;

	/* Layout: {binding 3 count 2 UBO_DYNAMIC, binding 1 count 1 SAMPLER, binding 7 count 3 UBO_DYNAMIC} */
	bindings[0].binding = 3; bindings[0].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC; bindings[0].count = 2; bindings[0].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	bindings[1].binding = 1; bindings[1].type = ABYSSAL_DESCRIPTOR_SAMPLER; bindings[1].count = 1; bindings[1].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_FRAGMENT);
	bindings[2].binding = 7; bindings[2].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC; bindings[2].count = 3; bindings[2].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);

	desc.bindings = bindings;
	desc.binding_count = 3;

	CHECK(RETURN_SUCCESS == set_layout_key_build(&desc, &key), "build lookup layout");
	/* Sorted order: binding 1 (count 1), binding 3 (count 2), binding 7 (count 3) */
	CHECK(key.binding_count == 3, "sorted count 3");
	CHECK(key.bindings[0].binding == 1, "sorted[0] = 1");
	CHECK(key.bindings[1].binding == 3, "sorted[1] = 3");
	CHECK(key.bindings[2].binding == 7, "sorted[2] = 7");

	/* find */
	CHECK(set_layout_key_find(&key, 1) == 0, "find binding 1 -> index 0");
	CHECK(set_layout_key_find(&key, 3) == 1, "find binding 3 -> index 1");
	CHECK(set_layout_key_find(&key, 7) == 2, "find binding 7 -> index 2");
	CHECK(set_layout_key_find(&key, 5) == BINDING_NOT_FOUND, "find absent binding 5 -> NOT_FOUND");

	/* descriptor_index */
	/* sorted: 1 (count 1) -> desc index 0; 3 (count 2) -> desc indices 1..2; 7 (count 3) -> desc indices 3..5 */
	CHECK(set_layout_key_descriptor_index(&key, 1, 0) == 0, "desc index (1,0) -> 0");
	CHECK(set_layout_key_descriptor_index(&key, 3, 0) == 1, "desc index (3,0) -> 1");
	CHECK(set_layout_key_descriptor_index(&key, 3, 1) == 2, "desc index (3,1) -> 2");
	CHECK(set_layout_key_descriptor_index(&key, 7, 0) == 3, "desc index (7,0) -> 3");
	CHECK(set_layout_key_descriptor_index(&key, 7, 1) == 4, "desc index (7,1) -> 4");
	CHECK(set_layout_key_descriptor_index(&key, 7, 2) == 5, "desc index (7,2) -> 5");
	CHECK(set_layout_key_descriptor_index(&key, 3, 2) == BINDING_NOT_FOUND, "element == count (3,2) -> NOT_FOUND");
	CHECK(set_layout_key_descriptor_index(&key, 5, 0) == BINDING_NOT_FOUND, "absent binding descriptor_index -> NOT_FOUND");

	/* dynamic_index */
	/* dynamic bindings: binding 3 (count 2), binding 7 (count 3). Binding 1 is SAMPLER (not dynamic).
	   dynamic indices: binding 3 -> 0, 1; binding 7 -> 2, 3, 4. */
	CHECK(set_layout_key_dynamic_index(&key, 3, 0) == 0, "dyn index (3,0) -> 0");
	CHECK(set_layout_key_dynamic_index(&key, 3, 1) == 1, "dyn index (3,1) -> 1");
	CHECK(set_layout_key_dynamic_index(&key, 7, 0) == 2, "dyn index (7,0) -> 2");
	CHECK(set_layout_key_dynamic_index(&key, 7, 1) == 3, "dyn index (7,1) -> 3");
	CHECK(set_layout_key_dynamic_index(&key, 7, 2) == 4, "dyn index (7,2) -> 4");
	CHECK(set_layout_key_dynamic_index(&key, 1, 0) == BINDING_NOT_FOUND, "dynamic_index of SAMPLER binding -> NOT_FOUND");
	CHECK(set_layout_key_dynamic_index(&key, 3, 2) == BINDING_NOT_FOUND, "dynamic element == count -> NOT_FOUND");

	printf("  ok lookups and indices\n");
}

static void test_binding_entries_check(int* failures)
{
	abyssal_engine_descriptor_binding bindings[6];
	abyssal_engine_descriptor_set_layout_desc desc;
	set_layout_key key;
	abyssal_engine_binding_set_entry entries[6];

	/* Layout with all supported types:
	   0: UB, count 1
	   1: SB, count 1
	   2: UBD, count 1 (normal buffer)
	   3: UBD, count 1 (ring buffer 0, offset 0)
	   4: SI, count 1
	   5: Sampler, count 1
	*/
	bindings[0].binding = 0; bindings[0].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER; bindings[0].count = 1; bindings[0].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	bindings[1].binding = 1; bindings[1].type = ABYSSAL_DESCRIPTOR_STORAGE_BUFFER; bindings[1].count = 1; bindings[1].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	bindings[2].binding = 2; bindings[2].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC; bindings[2].count = 1; bindings[2].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	bindings[3].binding = 3; bindings[3].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC; bindings[3].count = 1; bindings[3].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	bindings[4].binding = 4; bindings[4].type = ABYSSAL_DESCRIPTOR_SAMPLED_IMAGE; bindings[4].count = 1; bindings[4].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_FRAGMENT);
	bindings[5].binding = 5; bindings[5].type = ABYSSAL_DESCRIPTOR_SAMPLER; bindings[5].count = 1; bindings[5].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_FRAGMENT);

	desc.bindings = bindings;
	desc.binding_count = 6;
	CHECK(RETURN_SUCCESS == set_layout_key_build(&desc, &key), "build entries test key");

	/* Valid entries */
	memset(entries, 0, sizeof(entries));
	entries[0].binding = 0; entries[0].array_element = 0; entries[0].buffer.id = 10; entries[0].range = 64;
	entries[1].binding = 1; entries[1].array_element = 0; entries[1].buffer.id = 11; entries[1].range = 64;
	entries[2].binding = 2; entries[2].array_element = 0; entries[2].buffer.id = 12; entries[2].range = 64;
	entries[3].binding = 3; entries[3].array_element = 0; entries[3].buffer.id = 0;  entries[3].offset = 0; entries[3].range = 64; /* ring */
	entries[4].binding = 4; entries[4].array_element = 0; entries[4].texture.id = 20;
	entries[5].binding = 5; entries[5].array_element = 0; entries[5].sampler.id = 30;

	CHECK(RETURN_SUCCESS == binding_entries_check(&key, entries, 6), "valid entries all types");

	/* Ring entry offset 256 refused */
	entries[3].buffer.id = 0;
	entries[3].offset = 256;
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == binding_entries_check(&key, entries, 6), "ring entry offset != 0 refused");
	entries[3].offset = 0; entries[3].buffer.id = 0; /* restore */

	/* Per-type rule violations (forbidden non-zero field) */
	/* UB with texture != 0 */
	entries[0].texture.id = 99;
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == binding_entries_check(&key, entries, 6), "UB with texture != 0 refused");
	entries[0].texture.id = 0;

	/* UB with buffer id == 0 */
	entries[0].buffer.id = 0;
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == binding_entries_check(&key, entries, 6), "UB with buffer id == 0 refused");
	entries[0].buffer.id = 10;

	/* UB with range == 0 */
	entries[0].range = 0;
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == binding_entries_check(&key, entries, 6), "UB with range == 0 refused");
	entries[0].range = 64;

	/* SAMPLED_IMAGE with buffer != 0 */
	entries[4].buffer.id = 99;
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == binding_entries_check(&key, entries, 6), "SAMPLED_IMAGE with buffer != 0 refused");
	entries[4].buffer.id = 0;

	/* SAMPLED_IMAGE with range != 0 */
	entries[4].range = 16;
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == binding_entries_check(&key, entries, 6), "SAMPLED_IMAGE with range != 0 refused");
	entries[4].range = 0;

	/* SAMPLER with texture != 0 */
	entries[5].texture.id = 99;
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == binding_entries_check(&key, entries, 6), "SAMPLER with texture != 0 refused");
	entries[5].texture.id = 0;

	/* Duplicate (binding, element) */
	entries[1].binding = entries[0].binding;
	entries[1].array_element = entries[0].array_element;
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == binding_entries_check(&key, entries, 6), "duplicate entry refused");
	entries[1].binding = 1; entries[1].array_element = 0; /* restore */

	/* Missing descriptor (count - 1 entries) */
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == binding_entries_check(&key, entries, 5), "missing descriptor (count-1) refused");

	/* One extra (count + 1 entries) */
	CHECK(RETURN_SUCCESS == binding_entries_check(&key, entries, 6), "valid 6");
	// check extra via testing with larger count or array (we test count != descriptor_count)
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == binding_entries_check(&key, entries, 7), "extra descriptor (count+1) refused");

	/* Wrong element */
	entries[0].array_element = 99;
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == binding_entries_check(&key, entries, 6), "wrong element refused");
	entries[0].array_element = 0;

	/* Unknown binding */
	entries[0].binding = 99;
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == binding_entries_check(&key, entries, 6), "unknown binding refused");
	entries[0].binding = 0;

	/* STORAGE_IMAGE layout refused even with plausible entry */
	{
		abyssal_engine_descriptor_binding si_bindings[1];
		abyssal_engine_descriptor_set_layout_desc si_desc;
		set_layout_key si_key;
		abyssal_engine_binding_set_entry si_entries[1];

		si_bindings[0].binding = 0;
		si_bindings[0].type = ABYSSAL_DESCRIPTOR_STORAGE_IMAGE;
		si_bindings[0].count = 1;
		si_bindings[0].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
		si_desc.bindings = si_bindings;
		si_desc.binding_count = 1;
		CHECK(RETURN_SUCCESS == set_layout_key_build(&si_desc, &si_key), "build storage image key");

		si_entries[0].binding = 0;
		si_entries[0].array_element = 0;
		si_entries[0].texture.id = 100;
		CHECK(GRAPHICS_BINDING_SET_EXCEPTION == binding_entries_check(&si_key, si_entries, 1), "STORAGE_IMAGE layout refused in entries check");
	}

	/* Entries NULL with count 0 on empty layout accepted, and NULL with count > 0 refused */
	{
		abyssal_engine_descriptor_set_layout_desc empty_desc;
		set_layout_key empty_key;
		empty_desc.bindings = NULL;
		empty_desc.binding_count = 0;
		set_layout_key_build(&empty_desc, &empty_key);

		CHECK(RETURN_SUCCESS == binding_entries_check(&empty_key, NULL, 0), "empty entries NULL with count 0 accepted");
		CHECK(GRAPHICS_BINDING_SET_EXCEPTION == binding_entries_check(&empty_key, NULL, 1), "empty entries NULL with count > 0 refused");
		CHECK(GRAPHICS_BINDING_SET_EXCEPTION == binding_entries_check(NULL, entries, 6), "key NULL refused");
	}

	printf("  ok binding entries check\n");
}

static void test_binding_buffer_range_check(int* failures)
{
	binding_device_limits limits;
	limits.min_uniform_offset_alignment = 256;
	limits.min_storage_offset_alignment = 64;
	limits.max_uniform_range = 65536;
	limits.max_storage_range = 1048576;

	/* UNIFORM_BUFFER / UNIFORM_BUFFER_DYNAMIC */
	/* offset 0 (ok), alignment 256 ok, alignment-1 (255) refused */
	CHECK(RETURN_SUCCESS == binding_buffer_range_check(ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER, 4096, 0, 256, &limits), "ub offset 0 ok");
	CHECK(RETURN_SUCCESS == binding_buffer_range_check(ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER, 4096, 256, 256, &limits), "ub offset 256 ok");
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == binding_buffer_range_check(ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER, 4096, 255, 256, &limits), "ub offset alignment-1 refused");

	/* range 0 refused */
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == binding_buffer_range_check(ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER, 4096, 0, 0, &limits), "ub range 0 refused");

	/* range == max ok, max+1 refused */
	CHECK(RETURN_SUCCESS == binding_buffer_range_check(ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER, 200000, 0, limits.max_uniform_range, &limits), "ub range == max ok");
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == binding_buffer_range_check(ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER, 200000, 0, limits.max_uniform_range + 1, &limits), "ub range max+1 refused");

	/* offset + range == size ok, +1 refused */
	CHECK(RETURN_SUCCESS == binding_buffer_range_check(ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER, 512, 256, 256, &limits), "ub offset+range == size ok");
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == binding_buffer_range_check(ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER, 512, 256, 257, &limits), "ub offset+range == size+1 refused");

	/* overflow offset UINT64_MAX - alignment + 1 style refused */
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == binding_buffer_range_check(ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER, UINT64_MAX, UINT64_MAX - 255, 256, &limits), "ub overflow refused");

	/* STORAGE_BUFFER using storage limits */
	CHECK(RETURN_SUCCESS == binding_buffer_range_check(ABYSSAL_DESCRIPTOR_STORAGE_BUFFER, 4096, 64, 64, &limits), "sb offset 64 ok");
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == binding_buffer_range_check(ABYSSAL_DESCRIPTOR_STORAGE_BUFFER, 4096, 63, 64, &limits), "sb offset 63 refused");

	/* SAMPLER type refused */
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == binding_buffer_range_check(ABYSSAL_DESCRIPTOR_SAMPLER, 4096, 0, 256, &limits), "sampler buffer range refused");

	/* limits NULL */
	CHECK(GRAPHICS_BINDING_SET_EXCEPTION == binding_buffer_range_check(ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER, 4096, 0, 256, NULL), "limits NULL refused");

	printf("  ok binding buffer range check\n");
}

static void test_binding_dynamic_offset_check(int* failures)
{
	uint64_t alignment = 256;
	uint64_t buffer_size = 4096;
	uint64_t entry_offset = 0;
	uint64_t range = 256;

	/* alignment multiple ok / +1 refused */
	CHECK(RETURN_SUCCESS == binding_dynamic_offset_check(alignment, buffer_size, entry_offset, range, 256), "dyn offset 256 ok");
	CHECK(GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION == binding_dynamic_offset_check(alignment, buffer_size, entry_offset, range, 257), "dyn offset 257 refused");

	/* end == size ok / +1 refused */
	/* entry_offset=0, range=256, buffer_size=512 -> max dynamic_offset = 512 - 256 = 256 */
	CHECK(RETURN_SUCCESS == binding_dynamic_offset_check(alignment, 512, 0, 256, 256), "dyn end == size (256) ok");
	CHECK(GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION == binding_dynamic_offset_check(alignment, 512, 0, 256, 512), "dyn end > size refused");

	/* overflow with entry_offset near UINT64_MAX refused */
	CHECK(GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION == binding_dynamic_offset_check(alignment, UINT64_MAX, UINT64_MAX - 100, 256, 256), "dyn overflow refused");

	printf("  ok binding dynamic offset check\n");
}

static void test_binding_layouts_compatible(int* failures)
{
	abyssal_engine_push_constant_range pr1[1];
	abyssal_engine_push_constant_range pr2[1];
	abyssal_engine_pipeline_layout_desc la;
	abyssal_engine_pipeline_layout_desc lb;
	const void* sets_a[2];
	const void* sets_b[2];
	char dummy_set_obj1;
	char dummy_set_obj2;

	pr1[0].stage_flags = stage_bit(ABYSSAL_SHADER_STAGE_VERTEX);
	pr1[0].offset = 0;
	pr1[0].size = 16;

	pr2[0] = pr1[0];

	la.push_constant_ranges = pr1;
	la.push_constant_range_count = 1;
	la.set_layouts = NULL;
	la.set_layout_count = 2;

	lb.push_constant_ranges = pr2;
	lb.push_constant_range_count = 1;
	lb.set_layouts = NULL;
	lb.set_layout_count = 2;

	sets_a[0] = &dummy_set_obj1;
	sets_a[1] = &dummy_set_obj2;
	sets_b[0] = &dummy_set_obj1;
	sets_b[1] = &dummy_set_obj2;

	/* Same pointers for 0..set -> 1 */
	CHECK(1 == binding_layouts_compatible(&la, sets_a, &lb, sets_b, 1), "compatible set 1 same pointers");
	CHECK(1 == binding_layouts_compatible(&la, sets_a, &lb, sets_b, 0), "compatible set 0 same pointers");

	/* Set >= a or b count -> 0 */
	CHECK(0 == binding_layouts_compatible(&la, sets_a, &lb, sets_b, 2), "set >= count -> 0");

	/* Different push range counts -> 0 */
	lb.push_constant_range_count = 0;
	CHECK(0 == binding_layouts_compatible(&la, sets_a, &lb, sets_b, 1), "different push range counts -> 0");
	lb.push_constant_range_count = 1;

	/* One differing push range field -> 0 */
	pr2[0].size = 32;
	CHECK(0 == binding_layouts_compatible(&la, sets_a, &lb, sets_b, 1), "differing push range size -> 0");
	pr2[0].size = 16;

	/* Differing pointer at index set -> 0 */
	sets_b[1] = &dummy_set_obj1;
	CHECK(0 == binding_layouts_compatible(&la, sets_a, &lb, sets_b, 1), "differing pointer at set index -> 0");
	sets_b[1] = &dummy_set_obj2;

	/* Differing pointer at index < set -> 0 */
	sets_b[0] = &dummy_set_obj2;
	CHECK(0 == binding_layouts_compatible(&la, sets_a, &lb, sets_b, 1), "differing pointer at index < set -> 0");
	sets_b[0] = &dummy_set_obj1;

	/* Differing pointer ABOVE set -> still 1 */
	sets_b[1] = (void*)0x999;
	CHECK(1 == binding_layouts_compatible(&la, sets_a, &lb, sets_b, 0), "differing pointer above set (checked set 0) -> still 1");
	sets_b[1] = &dummy_set_obj2;

	/* NULL arrays handled */
	CHECK(0 == binding_layouts_compatible(NULL, sets_a, &lb, sets_b, 0), "NULL layout a -> 0");
	CHECK(0 == binding_layouts_compatible(&la, NULL, &lb, sets_b, 0), "NULL sets a -> 0");

	printf("  ok binding layouts compatible\n");
}

int main(void)
{
	int failures = 0;
	printf("Running binding set description unit tests (044)...\n");

	test_key_build_and_equality(&failures);
	test_counters_and_types(&failures);
	test_empty_layout(&failures);
	test_invalid_layouts(&failures);
	test_lookups_and_indices(&failures);
	test_binding_entries_check(&failures);
	test_binding_buffer_range_check(&failures);
	test_binding_dynamic_offset_check(&failures);
	test_binding_layouts_compatible(&failures);

	if (failures > 0) {
		printf("044_test_binding_set_description: FAILED (%d failures)\n", failures);
		return 1;
	}
	printf("044_test_binding_set_description: PASSED\n");
	return 0;
}
