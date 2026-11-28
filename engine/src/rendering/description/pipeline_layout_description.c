/**
 * @file    pipeline_layout_description.c
 * @brief   Validation of the application pipeline layout description (pure).
 *
 * @details No allocation, no IO, no Vulkan: safe in the create path and
 *          checked by tst/check_frame_alloc.sh.
 *
 * @par Français
 *          Validation pure de la description du pipeline layout (sans allocation).
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>

#include "rendering/description/pipeline_layout_description.h"
#include "rendering/description/shader_description.h"

/** Stage mask check: not empty, only declared stages, only supported ones. */
static pipeline_layout_check stage_mask_check(uint32_t stage_flags)
{
	uint32_t stage = 0;
	if(0 == stage_flags || 0 != (stage_flags >> (uint32_t)ABYSSAL_SHADER_STAGE_COUNT))
		return PIPELINE_LAYOUT_CHECK_BAD_STAGES;
	for(stage = 0; stage < (uint32_t)ABYSSAL_SHADER_STAGE_COUNT; stage++)
	{
		if(0 != (stage_flags & ABYSSAL_SHADER_STAGE_BIT(stage)) && !shader_stage_supported((abyssal_engine_shader_stage)stage))
			return PIPELINE_LAYOUT_CHECK_UNSUPPORTED_STAGE;
	}
	return PIPELINE_LAYOUT_CHECK_OK;
}

static pipeline_layout_check push_range_check(const abyssal_engine_push_constant_range* range)
{
	pipeline_layout_check check = stage_mask_check(range->stage_flags);
	if(PIPELINE_LAYOUT_CHECK_OK != check)
		return check;
	// end = offset + size compared without overflow / fin comparée sans débordement
	if(0 != (range->offset % 4u) || 0 != (range->size % 4u) || 0 == range->size
		|| range->offset > ABYSSAL_ENGINE_MAX_PUSH_CONSTANT_BYTES
		|| range->size > ABYSSAL_ENGINE_MAX_PUSH_CONSTANT_BYTES - range->offset)
		return PIPELINE_LAYOUT_CHECK_BAD_RANGE;
	return PIPELINE_LAYOUT_CHECK_OK;
}

static pipeline_layout_check push_ranges_check(const abyssal_engine_pipeline_layout_desc* desc)
{
	uint32_t seen = 0; // stages already in a range / étages déjà dans une plage
	uint32_t i = 0;
	if(0 == desc->push_constant_range_count)
		return PIPELINE_LAYOUT_CHECK_OK;
	if(NULL == desc->push_constant_ranges)
		return PIPELINE_LAYOUT_CHECK_NULL_ARRAY;
	if(desc->push_constant_range_count > ABYSSAL_ENGINE_MAX_PUSH_CONSTANT_RANGES)
		return PIPELINE_LAYOUT_CHECK_TOO_MANY_RANGES;
	for(i = 0; i < desc->push_constant_range_count; i++)
	{
		const abyssal_engine_push_constant_range* range = &(desc->push_constant_ranges[i]);
		pipeline_layout_check check = push_range_check(range);
		if(PIPELINE_LAYOUT_CHECK_OK != check)
			return check;
		if(0 != (seen & range->stage_flags))
			return PIPELINE_LAYOUT_CHECK_SHARED_STAGE;
		seen |= range->stage_flags;
	}
	return PIPELINE_LAYOUT_CHECK_OK;
}

static pipeline_layout_check binding_check(const abyssal_engine_descriptor_binding* binding)
{
	if(binding->binding >= ABYSSAL_ENGINE_MAX_SET_BINDINGS)
		return PIPELINE_LAYOUT_CHECK_BAD_BINDING;
	if((uint32_t)binding->type >= (uint32_t)ABYSSAL_DESCRIPTOR_TYPE_COUNT)
		return PIPELINE_LAYOUT_CHECK_BAD_TYPE;
	if(0 == binding->count)
		return PIPELINE_LAYOUT_CHECK_BAD_COUNT;
	return stage_mask_check(binding->stage_flags);
}

static pipeline_layout_check set_layout_check(const abyssal_engine_descriptor_set_layout_desc* set)
{
	uint32_t seen = 0; // one bit per binding number / un bit par numéro de binding
	uint32_t i = 0;
	if(0 == set->binding_count)
		return PIPELINE_LAYOUT_CHECK_OK;
	if(NULL == set->bindings)
		return PIPELINE_LAYOUT_CHECK_NULL_ARRAY;
	if(set->binding_count > ABYSSAL_ENGINE_MAX_SET_BINDINGS)
		return PIPELINE_LAYOUT_CHECK_TOO_MANY_BINDINGS;
	for(i = 0; i < set->binding_count; i++)
	{
		pipeline_layout_check check = binding_check(&(set->bindings[i]));
		if(PIPELINE_LAYOUT_CHECK_OK != check)
			return check;
		uint32_t bit = 1u << set->bindings[i].binding;
		if(0 != (seen & bit))
			return PIPELINE_LAYOUT_CHECK_DUPLICATE_BINDING;
		seen |= bit;
	}
	return PIPELINE_LAYOUT_CHECK_OK;
}

pipeline_layout_check pipeline_layout_desc_check(const abyssal_engine_pipeline_layout_desc* desc)
{
	uint32_t i = 0;
	pipeline_layout_check check = push_ranges_check(desc);
	if(PIPELINE_LAYOUT_CHECK_OK != check)
		return check;
	if(0 == desc->set_layout_count)
		return PIPELINE_LAYOUT_CHECK_OK;
	if(NULL == desc->set_layouts)
		return PIPELINE_LAYOUT_CHECK_NULL_ARRAY;
	if(desc->set_layout_count > ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS)
		return PIPELINE_LAYOUT_CHECK_TOO_MANY_SETS;
	for(i = 0; i < desc->set_layout_count; i++)
	{
		check = set_layout_check(&(desc->set_layouts[i]));
		if(PIPELINE_LAYOUT_CHECK_OK != check)
			return check;
	}
	return PIPELINE_LAYOUT_CHECK_OK;
}

/**
 * Vulkan 1.1 limit groups of one scope (a whole layout, or one stage), checked together.
 * Groupes de limites Vulkan 1.1 d'une portée (layout entier ou un étage), contrôlés ensemble.
 * - UNIFORM_BUFFER + UNIFORM_BUFFER_DYNAMIC against max[UNIFORM_BUFFER];
 *   UNIFORM_BUFFER_DYNAMIC alone against max[UNIFORM_BUFFER_DYNAMIC] (per stage the mirror
 *   entry equals the UNIFORM_BUFFER limit, so it adds nothing beyond the group above).
 * - SAMPLER + COMBINED_IMAGE_SAMPLER against max[SAMPLER].
 * - SAMPLED_IMAGE + COMBINED_IMAGE_SAMPLER against max[SAMPLED_IMAGE].
 * - STORAGE_BUFFER and STORAGE_IMAGE each against their own limit.
 * Returns 1 if within the limits, 0 otherwise. Sums are 64-bit.
 */
static int descriptor_groups_within(const uint64_t counts[ABYSSAL_DESCRIPTOR_TYPE_COUNT],
                                    const uint32_t max[ABYSSAL_DESCRIPTOR_TYPE_COUNT])
{
	if(counts[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER] + counts[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC]
		> max[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER])
		return 0;
	if(counts[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC] > max[ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC])
		return 0;
	if(counts[ABYSSAL_DESCRIPTOR_SAMPLER] + counts[ABYSSAL_DESCRIPTOR_COMBINED_IMAGE_SAMPLER]
		> max[ABYSSAL_DESCRIPTOR_SAMPLER])
		return 0;
	if(counts[ABYSSAL_DESCRIPTOR_SAMPLED_IMAGE] + counts[ABYSSAL_DESCRIPTOR_COMBINED_IMAGE_SAMPLER]
		> max[ABYSSAL_DESCRIPTOR_SAMPLED_IMAGE])
		return 0;
	if(counts[ABYSSAL_DESCRIPTOR_STORAGE_BUFFER] > max[ABYSSAL_DESCRIPTOR_STORAGE_BUFFER])
		return 0;
	if(counts[ABYSSAL_DESCRIPTOR_STORAGE_IMAGE] > max[ABYSSAL_DESCRIPTOR_STORAGE_IMAGE])
		return 0;
	return 1;
}

pipeline_layout_check pipeline_layout_check_limits(const abyssal_engine_pipeline_layout_desc* desc,
                                                   const pipeline_layout_limits* limits)
{
	// 64-bit sums: counts are uint32_t and may add up past 2^32
	// Sommes 64 bits : les nombres sont des uint32_t et peuvent dépasser 2^32
	uint64_t per_stage[ABYSSAL_SHADER_STAGE_COUNT][ABYSSAL_DESCRIPTOR_TYPE_COUNT] = { { 0 } };
	uint64_t per_layout[ABYSSAL_DESCRIPTOR_TYPE_COUNT] = { 0 };
	uint32_t set = 0, i = 0, stage = 0, type = 0;

	for(set = 0; set < desc->set_layout_count; set++)
	{
		for(i = 0; i < desc->set_layouts[set].binding_count; i++)
		{
			const abyssal_engine_descriptor_binding* binding = &(desc->set_layouts[set].bindings[i]);
			per_layout[binding->type] += binding->count;
			for(stage = 0; stage < (uint32_t)ABYSSAL_SHADER_STAGE_COUNT; stage++)
			{
				if(0 != (binding->stage_flags & ABYSSAL_SHADER_STAGE_BIT(stage)))
					per_stage[stage][binding->type] += binding->count;
			}
		}
	}
	if(!descriptor_groups_within(per_layout, limits->max_per_layout_descriptors))
		return PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT;
	for(stage = 0; stage < (uint32_t)ABYSSAL_SHADER_STAGE_COUNT; stage++)
	{
		// The single colour attachment of the render pass counts for the fragment stage
		// L'unique attachement couleur de la render pass compte pour l'étage fragment
		uint64_t resources = ((uint32_t)ABYSSAL_SHADER_STAGE_FRAGMENT == stage) ? 1u : 0u;
		if(!descriptor_groups_within(per_stage[stage], limits->max_per_stage_descriptors))
			return PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT;
		// Every descriptor of the stage counts once, except plain samplers
		// Chaque descripteur de l'étage compte une fois, sauf les samplers seuls
		for(type = 0; type < (uint32_t)ABYSSAL_DESCRIPTOR_TYPE_COUNT; type++)
		{
			if((uint32_t)ABYSSAL_DESCRIPTOR_SAMPLER != type)
				resources += per_stage[stage][type];
		}
		if(resources > limits->max_per_stage_resources)
			return PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT;
	}
	return PIPELINE_LAYOUT_CHECK_OK;
}

abyssal_engine_status pipeline_layout_check_status(pipeline_layout_check check)
{
	if(PIPELINE_LAYOUT_CHECK_OK == check)
		return RETURN_SUCCESS;
	if(PIPELINE_LAYOUT_CHECK_UNSUPPORTED_STAGE == check)
		return GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION;
	if(PIPELINE_LAYOUT_CHECK_DEVICE_LIMIT == check)
		return GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION;
	return GRAPHICS_PIPELINE_LAYOUT_EXCEPTION;
}
