/**
 * @file    binding_set_description.c
 * @brief   Pure rules of binding sets (see binding_set_description.h).
 *
 * @details Implements normalized set layout keys, hashing, uniqueness checks,
 *          binding entries validation, buffer range checks, dynamic offset
 *          validation, and pipeline layout set compatibility.
 *
 * @par Français
 *          Règles pures des binding sets.
 *
 * @note    Abyssal Engine
 */

#include "rendering/description/binding_set_description.h"
#include "rendering/description/pipeline_layout_description.h"
#include "core/exceptions/gpu_resource_exceptions.h"
#include "core/exceptions/graphics_description_exceptions.h"
#include "core/return_codes.h"

#include <string.h>

static void fnv1a_update_u32(uint64_t* h, uint32_t val)
{
	for (int i = 0; i < 4; i++) {
		uint8_t b = (uint8_t)(val & 0xFF);
		*h ^= (uint64_t)b;
		*h *= 0x100000001b3ULL;
		val >>= 8;
	}
}

abyssal_engine_status set_layout_key_build(const abyssal_engine_descriptor_set_layout_desc* layout, set_layout_key* out)
{
	if (!out) {
		return NULL_POINTER_EXCEPTION;
	}
	memset(out, 0, sizeof(*out));
	if (!layout) {
		return NULL_POINTER_EXCEPTION;
	}

	abyssal_engine_pipeline_layout_desc pl_desc;
	memset(&pl_desc, 0, sizeof(pl_desc));
	pl_desc.push_constant_ranges = NULL;
	pl_desc.push_constant_range_count = 0;
	pl_desc.set_layouts = layout;
	pl_desc.set_layout_count = 1;

	pipeline_layout_check check = pipeline_layout_desc_check(&pl_desc);
	if (check != PIPELINE_LAYOUT_CHECK_OK) {
		if (check == PIPELINE_LAYOUT_CHECK_UNSUPPORTED_STAGE) {
			return GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION;
		}
		return GRAPHICS_BINDING_SET_EXCEPTION;
	}

	uint32_t b_count = layout->binding_count;
	out->binding_count = b_count;
	if (b_count > 0) {
		if (!layout->bindings) {
			memset(out, 0, sizeof(*out));
			return GRAPHICS_BINDING_SET_EXCEPTION;
		}
		if (b_count > ABYSSAL_ENGINE_MAX_SET_BINDINGS) {
			memset(out, 0, sizeof(*out));
			return GRAPHICS_BINDING_SET_EXCEPTION;
		}
		for (uint32_t i = 0; i < b_count; i++) {
			out->bindings[i] = layout->bindings[i];
		}
		/* Insertion sort by binding number ascending */
		for (uint32_t i = 1; i < b_count; i++) {
			abyssal_engine_descriptor_binding key_b = out->bindings[i];
			int32_t j = (int32_t)i - 1;
			while (j >= 0 && out->bindings[j].binding > key_b.binding) {
				out->bindings[j + 1] = out->bindings[j];
				j--;
			}
			out->bindings[j + 1] = key_b;
		}
	}

	uint64_t desc_count_sum = 0;
	uint64_t dyn_count_sum = 0;
	uint64_t type_counts_sum[ABYSSAL_DESCRIPTOR_TYPE_COUNT] = {0};

	for (uint32_t i = 0; i < b_count; i++) {
		uint32_t c = out->bindings[i].count;
		desc_count_sum += c;
		abyssal_engine_descriptor_type dt = out->bindings[i].type;
		if (dt < ABYSSAL_DESCRIPTOR_TYPE_COUNT) {
			type_counts_sum[dt] += c;
		}
		if (dt == ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC) {
			dyn_count_sum += c;
		}
	}

	if (desc_count_sum > UINT32_MAX || dyn_count_sum > UINT32_MAX) {
		memset(out, 0, sizeof(*out));
		return GRAPHICS_BINDING_SET_EXCEPTION;
	}
	for (int t = 0; t < ABYSSAL_DESCRIPTOR_TYPE_COUNT; t++) {
		if (type_counts_sum[t] > UINT32_MAX) {
			memset(out, 0, sizeof(*out));
			return GRAPHICS_BINDING_SET_EXCEPTION;
		}
		out->type_counts[t] = (uint32_t)type_counts_sum[t];
	}
	out->descriptor_count = (uint32_t)desc_count_sum;
	out->dynamic_count = (uint32_t)dyn_count_sum;

	uint64_t h = 0xcbf29ce484222325ULL;
	fnv1a_update_u32(&h, b_count);
	for (uint32_t i = 0; i < b_count; i++) {
		fnv1a_update_u32(&h, out->bindings[i].binding);
		fnv1a_update_u32(&h, (uint32_t)out->bindings[i].type);
		fnv1a_update_u32(&h, out->bindings[i].count);
		fnv1a_update_u32(&h, out->bindings[i].stage_flags);
	}
	out->hash = h;

	return RETURN_SUCCESS;
}

int set_layout_key_equal(const set_layout_key* a, const set_layout_key* b)
{
	if (!a || !b) return 0;
	if (a->hash != b->hash) return 0;
	if (a->binding_count != b->binding_count) return 0;
	if (a->descriptor_count != b->descriptor_count) return 0;
	if (a->dynamic_count != b->dynamic_count) return 0;
	for (int i = 0; i < ABYSSAL_DESCRIPTOR_TYPE_COUNT; i++) {
		if (a->type_counts[i] != b->type_counts[i]) return 0;
	}
	for (uint32_t i = 0; i < a->binding_count; i++) {
		if (a->bindings[i].binding != b->bindings[i].binding) return 0;
		if (a->bindings[i].type != b->bindings[i].type) return 0;
		if (a->bindings[i].count != b->bindings[i].count) return 0;
		if (a->bindings[i].stage_flags != b->bindings[i].stage_flags) return 0;
	}
	return 1;
}

uint32_t set_layout_key_find(const set_layout_key* key, uint32_t binding)
{
	if (!key) return BINDING_NOT_FOUND;
	int32_t low = 0;
	int32_t high = (int32_t)key->binding_count - 1;
	while (low <= high) {
		int32_t mid = low + (high - low) / 2;
		if (key->bindings[mid].binding == binding) {
			return (uint32_t)mid;
		} else if (key->bindings[mid].binding < binding) {
			low = mid + 1;
		} else {
			high = mid - 1;
		}
	}
	return BINDING_NOT_FOUND;
}

uint32_t set_layout_key_descriptor_index(const set_layout_key* key, uint32_t binding, uint32_t array_element)
{
	if (!key) return BINDING_NOT_FOUND;
	uint32_t idx = set_layout_key_find(key, binding);
	if (idx == BINDING_NOT_FOUND) return BINDING_NOT_FOUND;
	if (array_element >= key->bindings[idx].count) return BINDING_NOT_FOUND;

	uint32_t offset = 0;
	for (uint32_t i = 0; i < idx; i++) {
		offset += key->bindings[i].count;
	}
	return offset + array_element;
}

uint32_t set_layout_key_dynamic_index(const set_layout_key* key, uint32_t binding, uint32_t array_element)
{
	if (!key) return BINDING_NOT_FOUND;
	uint32_t idx = set_layout_key_find(key, binding);
	if (idx == BINDING_NOT_FOUND) return BINDING_NOT_FOUND;
	if (key->bindings[idx].type != ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC) return BINDING_NOT_FOUND;
	if (array_element >= key->bindings[idx].count) return BINDING_NOT_FOUND;

	uint32_t dyn_offset = 0;
	for (uint32_t i = 0; i < idx; i++) {
		if (key->bindings[i].type == ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC) {
			dyn_offset += key->bindings[i].count;
		}
	}
	return dyn_offset + array_element;
}

abyssal_engine_status binding_entries_check(const set_layout_key* key, const abyssal_engine_binding_set_entry* entries,
                                            uint32_t count)
{
	if (!key) return GRAPHICS_BINDING_SET_EXCEPTION;
	if (count > 0 && !entries) return GRAPHICS_BINDING_SET_EXCEPTION;
	if (count != key->descriptor_count) return GRAPHICS_BINDING_SET_EXCEPTION;

	for (uint32_t i = 0; i < key->binding_count; i++) {
		if (key->bindings[i].type == ABYSSAL_DESCRIPTOR_STORAGE_IMAGE) {
			return GRAPHICS_BINDING_SET_EXCEPTION;
		}
	}

	for (uint32_t i = 0; i < count; i++) {
		const abyssal_engine_binding_set_entry* e = &entries[i];

		for (uint32_t j = 0; j < i; j++) {
			if (entries[j].binding == e->binding && entries[j].array_element == e->array_element) {
				return GRAPHICS_BINDING_SET_EXCEPTION;
			}
		}

		uint32_t b_idx = set_layout_key_find(key, e->binding);
		if (b_idx == BINDING_NOT_FOUND) return GRAPHICS_BINDING_SET_EXCEPTION;

		const abyssal_engine_descriptor_binding* b = &key->bindings[b_idx];
		if (e->array_element >= b->count) return GRAPHICS_BINDING_SET_EXCEPTION;

		abyssal_engine_descriptor_type type = b->type;
		switch (type) {
			case ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER:
			case ABYSSAL_DESCRIPTOR_STORAGE_BUFFER:
				if (e->buffer.id == 0 || e->range == 0 || e->texture.id != 0 || e->sampler.id != 0) {
					return GRAPHICS_BINDING_SET_EXCEPTION;
				}
				break;
			case ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC:
				if (e->range == 0 || e->texture.id != 0 || e->sampler.id != 0) {
					return GRAPHICS_BINDING_SET_EXCEPTION;
				}
				if (e->buffer.id == 0 && e->offset != 0) {
					return GRAPHICS_BINDING_SET_EXCEPTION;
				}
				break;
			case ABYSSAL_DESCRIPTOR_SAMPLED_IMAGE:
				if (e->texture.id == 0 || e->buffer.id != 0 || e->sampler.id != 0 || e->offset != 0 || e->range != 0) {
					return GRAPHICS_BINDING_SET_EXCEPTION;
				}
				break;
			case ABYSSAL_DESCRIPTOR_SAMPLER:
				if (e->sampler.id == 0 || e->buffer.id != 0 || e->texture.id != 0 || e->offset != 0 || e->range != 0) {
					return GRAPHICS_BINDING_SET_EXCEPTION;
				}
				break;
			case ABYSSAL_DESCRIPTOR_COMBINED_IMAGE_SAMPLER:
				if (e->texture.id == 0 || e->sampler.id == 0 || e->buffer.id != 0 || e->offset != 0 || e->range != 0) {
					return GRAPHICS_BINDING_SET_EXCEPTION;
				}
				break;
			default:
				return GRAPHICS_BINDING_SET_EXCEPTION;
		}
	}
	return RETURN_SUCCESS;
}

abyssal_engine_status binding_buffer_range_check(abyssal_engine_descriptor_type type, uint64_t buffer_size, uint64_t offset,
                                                 uint64_t range, const binding_device_limits* limits)
{
	if (!limits) return GRAPHICS_BINDING_SET_EXCEPTION;

	uint64_t alignment = 0;
	uint64_t max_range = 0;

	if (type == ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER || type == ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC) {
		alignment = limits->min_uniform_offset_alignment;
		max_range = limits->max_uniform_range;
	} else if (type == ABYSSAL_DESCRIPTOR_STORAGE_BUFFER) {
		alignment = limits->min_storage_offset_alignment;
		max_range = limits->max_storage_range;
	} else {
		return GRAPHICS_BINDING_SET_EXCEPTION;
	}

	if (alignment == 0 || (offset % alignment) != 0) {
		return GRAPHICS_BINDING_SET_EXCEPTION;
	}
	if (range == 0 || range > max_range) {
		return GRAPHICS_BINDING_SET_EXCEPTION;
	}
	if (UINT64_MAX - range < offset) {
		return GRAPHICS_BINDING_SET_EXCEPTION;
	}
	if (offset + range > buffer_size) {
		return GRAPHICS_BINDING_SET_EXCEPTION;
	}
	return RETURN_SUCCESS;
}

abyssal_engine_status binding_dynamic_offset_check(uint64_t alignment, uint64_t buffer_size, uint64_t entry_offset, uint64_t range,
                                                   uint32_t dynamic_offset)
{
	if (alignment == 0 || ((uint64_t)dynamic_offset % alignment) != 0) {
		return GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION;
	}
	uint64_t dyn64 = (uint64_t)dynamic_offset;
	if (UINT64_MAX - entry_offset < dyn64) {
		return GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION;
	}
	uint64_t sum1 = entry_offset + dyn64;
	if (UINT64_MAX - range < sum1) {
		return GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION;
	}
	if (sum1 + range > buffer_size) {
		return GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION;
	}
	return RETURN_SUCCESS;
}

int binding_layouts_compatible(const abyssal_engine_pipeline_layout_desc* a, const void* const* a_sets,
                               const abyssal_engine_pipeline_layout_desc* b, const void* const* b_sets, uint32_t set)
{
	if (!a || !b) return 0;
	if (set >= a->set_layout_count || set >= b->set_layout_count) return 0;

	if (a->push_constant_range_count != b->push_constant_range_count) return 0;
	uint32_t pr_count = a->push_constant_range_count;
	if (pr_count > 0) {
		if (!a->push_constant_ranges || !b->push_constant_ranges) {
			return 0;
		}
		for (uint32_t i = 0; i < pr_count; i++) {
			const abyssal_engine_push_constant_range* ra = &a->push_constant_ranges[i];
			const abyssal_engine_push_constant_range* rb = &b->push_constant_ranges[i];
			if (ra->stage_flags != rb->stage_flags || ra->offset != rb->offset || ra->size != rb->size) {
				return 0;
			}
		}
	}

	if (!a_sets || !b_sets) {
		return 0;
	}
	for (uint32_t i = 0; i <= set; i++) {
		if (a_sets[i] != b_sets[i]) {
			return 0;
		}
	}

	return 1;
}
