/**
 * @file    vertex_input_description.c
 * @brief   Validation of the application vertex input description (pure).
 *
 * @details No allocation, no IO, no Vulkan: safe in the create path and
 *          checked by tst/check_frame_alloc.sh.
 *
 * @par Français
 *          Validation pure de la description des entrées vertex (sans allocation).
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>

#include "rendering/description/vertex_input_description.h"

_Static_assert(ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS <= 32u && ABYSSAL_ENGINE_MAX_VERTEX_ATTRIBUTES <= 32u,
               "binding numbers and locations are tracked in 32-bit masks");

/** Byte size of each abyssal_engine_vertex_format (index = format). */
static const uint32_t k_vertex_format_sizes[ABYSSAL_VERTEX_FORMAT_COUNT] = {
	4u, 8u, 12u, 16u,  /* FLOAT32, X2, X3, X4 */
	4u, 8u, 12u, 16u,  /* UINT32, X2, X3, X4 */
	4u, 8u, 12u, 16u,  /* SINT32, X2, X3, X4 */
	4u                 /* UNORM8X4 */
};

uint32_t vertex_format_size(abyssal_engine_vertex_format format)
{
	if((uint32_t)format >= (uint32_t)ABYSSAL_VERTEX_FORMAT_COUNT)
		return 0u;
	return k_vertex_format_sizes[format];
}

static vertex_input_check bindings_check(const abyssal_engine_vertex_input_desc* desc)
{
	uint32_t seen = 0; // one bit per binding number / un bit par numéro de binding
	uint32_t i = 0;
	if(0 == desc->binding_count)
		return VERTEX_INPUT_CHECK_OK;
	if(NULL == desc->bindings)
		return VERTEX_INPUT_CHECK_NULL_ARRAY;
	if(desc->binding_count > ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS)
		return VERTEX_INPUT_CHECK_TOO_MANY_BINDINGS;
	for(i = 0; i < desc->binding_count; i++)
	{
		const abyssal_engine_vertex_binding_desc* binding = &(desc->bindings[i]);
		if(binding->binding >= ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS)
			return VERTEX_INPUT_CHECK_BAD_BINDING;
		if(0 != (seen & (1u << binding->binding)))
			return VERTEX_INPUT_CHECK_DUPLICATE_BINDING;
		seen |= 1u << binding->binding;
		if((uint32_t)binding->input_rate >= (uint32_t)ABYSSAL_VERTEX_INPUT_RATE_COUNT)
			return VERTEX_INPUT_CHECK_BAD_INPUT_RATE;
	}
	return VERTEX_INPUT_CHECK_OK;
}

/** Binding of the (valid) bindings array with this number, NULL when undeclared. */
static const abyssal_engine_vertex_binding_desc* binding_find(const abyssal_engine_vertex_input_desc* desc, uint32_t number)
{
	uint32_t i = 0;
	for(i = 0; i < desc->binding_count; i++)
	{
		if(desc->bindings[i].binding == number)
			return &(desc->bindings[i]);
	}
	return NULL;
}

static vertex_input_check attributes_check(const abyssal_engine_vertex_input_desc* desc)
{
	uint32_t seen = 0; // one bit per location / un bit par location
	uint32_t i = 0;
	if(0 == desc->attribute_count)
		return VERTEX_INPUT_CHECK_OK;
	if(NULL == desc->attributes)
		return VERTEX_INPUT_CHECK_NULL_ARRAY;
	if(desc->attribute_count > ABYSSAL_ENGINE_MAX_VERTEX_ATTRIBUTES)
		return VERTEX_INPUT_CHECK_TOO_MANY_ATTRIBUTES;
	for(i = 0; i < desc->attribute_count; i++)
	{
		const abyssal_engine_vertex_attribute_desc* attribute = &(desc->attributes[i]);
		if(attribute->location >= ABYSSAL_ENGINE_MAX_VERTEX_ATTRIBUTES)
			return VERTEX_INPUT_CHECK_BAD_LOCATION;
		if(0 != (seen & (1u << attribute->location)))
			return VERTEX_INPUT_CHECK_DUPLICATE_LOCATION;
		seen |= 1u << attribute->location;
		uint32_t size = vertex_format_size(attribute->format);
		if(0 == size)
			return VERTEX_INPUT_CHECK_BAD_FORMAT;
		const abyssal_engine_vertex_binding_desc* binding = binding_find(desc, attribute->binding);
		if(NULL == binding)
			return VERTEX_INPUT_CHECK_UNDEFINED_BINDING;
		// offset + size <= stride compared without overflow / comparé sans débordement
		if(size > binding->stride || attribute->offset > binding->stride - size)
			return VERTEX_INPUT_CHECK_OUTSIDE_STRIDE;
	}
	return VERTEX_INPUT_CHECK_OK;
}

vertex_input_check vertex_input_desc_check(const abyssal_engine_vertex_input_desc* desc)
{
	vertex_input_check check = bindings_check(desc);
	if(VERTEX_INPUT_CHECK_OK != check)
		return check;
	return attributes_check(desc);
}

vertex_input_check vertex_input_check_limits(const abyssal_engine_vertex_input_desc* desc,
                                             const vertex_input_limits* limits)
{
	uint32_t i = 0;
	for(i = 0; i < desc->binding_count; i++)
	{
		if(desc->bindings[i].binding >= limits->max_bindings
			|| desc->bindings[i].stride > limits->max_binding_stride)
			return VERTEX_INPUT_CHECK_DEVICE_LIMIT;
	}
	for(i = 0; i < desc->attribute_count; i++)
	{
		if(desc->attributes[i].location >= limits->max_attributes
			|| desc->attributes[i].offset > limits->max_attribute_offset)
			return VERTEX_INPUT_CHECK_DEVICE_LIMIT;
	}
	return VERTEX_INPUT_CHECK_OK;
}

abyssal_engine_status vertex_input_check_status(vertex_input_check check)
{
	if(VERTEX_INPUT_CHECK_OK == check)
		return RETURN_SUCCESS;
	if(VERTEX_INPUT_CHECK_DEVICE_LIMIT == check)
		return GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION;
	return GRAPHICS_VERTEX_INPUT_EXCEPTION;
}
