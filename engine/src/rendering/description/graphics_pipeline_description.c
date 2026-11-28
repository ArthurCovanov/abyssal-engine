/**
 * @file    graphics_pipeline_description.c
 * @brief   Validation and copy of a complete graphics pipeline description (pure).
 *
 * @details No allocation, no IO, no Vulkan: safe in the create path and
 *          checked by tst/check_frame_alloc.sh.
 *
 * @par Français
 *          Validation et copie pures d'une description de pipeline graphique.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>

#include "rendering/description/graphics_pipeline_description.h"
#include "rendering/description/pipeline_layout_description.h"
#include "rendering/description/pipeline_state_description.h"
#include "rendering/description/shader_description.h"
#include "rendering/description/texture_description.h"
#include "rendering/description/vertex_input_description.h"

uint32_t graphics_pipeline_color_attachment_count(const abyssal_engine_pipeline_attachments_desc* attachments)
{
	// 0 = the default swapchain attachment, or none for a depth-only pipeline / 0 = défaut, ou aucun (profondeur seule)
	if(0u == attachments->color_attachment_count)
		return (ABYSSAL_FORMAT_NONE == attachments->depth_format) ? 1u : 0u;
	return attachments->color_attachment_count;
}

abyssal_engine_format graphics_pipeline_color_format(const abyssal_engine_pipeline_attachments_desc* attachments, uint32_t index)
{
	return (0u == attachments->color_attachment_count) ? ABYSSAL_FORMAT_SWAPCHAIN : attachments->color_formats[index];
}

abyssal_engine_status graphics_pipeline_attachments_validate(const abyssal_engine_pipeline_attachments_desc* attachments)
{
	uint32_t i = 0;
	const uint32_t depth = (uint32_t)attachments->depth_format;
	if(ABYSSAL_FORMAT_NONE != attachments->depth_format
	   && (depth >= (uint32_t)ABYSSAL_FORMAT_COUNT || !texture_format_is_depth(attachments->depth_format)))
		return GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION;
	if(0u == attachments->color_attachment_count)
		return RETURN_SUCCESS;
	if(NULL == attachments->color_formats || attachments->color_attachment_count > ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS)
		return GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION;
	for(i = 0; i < attachments->color_attachment_count; i++)
	{
		const abyssal_engine_format format = attachments->color_formats[i];
		if((uint32_t)format >= (uint32_t)ABYSSAL_FORMAT_COUNT || texture_format_is_depth(format))
			return GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION;
	}
	return RETURN_SUCCESS;
}

abyssal_engine_status graphics_pipeline_desc_validate(const abyssal_engine_graphics_pipeline_desc* desc)
{
	abyssal_engine_status status = shader_check_status(shader_set_check(desc->shaders, desc->shader_count));
	if(RETURN_SUCCESS != status)
		return status;
	// GPU limits of the layout and the vertex input are checked when the pipeline is built
	// Les limites GPU du layout et des entrées vertex sont contrôlées à la construction
	if(RETURN_SUCCESS != (status = pipeline_layout_check_status(pipeline_layout_desc_check(&(desc->layout)))))
		return status;
	if(RETURN_SUCCESS != (status = vertex_input_check_status(vertex_input_desc_check(&(desc->vertex_input)))))
		return status;
	if(RETURN_SUCCESS != (status = graphics_pipeline_attachments_validate(&(desc->attachments))))
		return status;
	return pipeline_state_check_status(pipeline_state_desc_check(&(desc->state),
		graphics_pipeline_color_attachment_count(&(desc->attachments)), ABYSSAL_FORMAT_NONE != desc->attachments.depth_format));
}

/** Copy of the shader set: description array, SPIR-V words, entry point names. count 0 -> NULL. */
static const abyssal_engine_shader_desc* copy_shaders(engine_arena* arena, const abyssal_engine_shader_desc* shaders, uint32_t count)
{
	uint32_t i = 0;
	if(0 == count)
		return NULL;
	abyssal_engine_shader_desc* out = (abyssal_engine_shader_desc*)engine_arena_push(arena,
		(size_t)count * sizeof(abyssal_engine_shader_desc), _Alignof(abyssal_engine_shader_desc));
	for(i = 0; i < count; i++)
	{
		const uint32_t* code = (const uint32_t*)engine_arena_copy(arena, shaders[i].code, shaders[i].size_bytes, _Alignof(uint32_t));
		const char* entry_point = engine_arena_string(arena, shaders[i].entry_point);
		if(NULL != out)
		{
			out[i] = shaders[i];
			out[i].code = code;
			out[i].entry_point = entry_point;
		}
	}
	return out;
}

/** Copy of a layout: push constant ranges, set layouts and the bindings of each set. */
static abyssal_engine_pipeline_layout_desc copy_layout(engine_arena* arena, const abyssal_engine_pipeline_layout_desc* layout)
{
	uint32_t i = 0;
	abyssal_engine_pipeline_layout_desc out = *layout;
	out.push_constant_ranges = (const abyssal_engine_push_constant_range*)engine_arena_copy(arena, layout->push_constant_ranges,
		(size_t)layout->push_constant_range_count * sizeof(abyssal_engine_push_constant_range), _Alignof(abyssal_engine_push_constant_range));
	abyssal_engine_descriptor_set_layout_desc* sets = (abyssal_engine_descriptor_set_layout_desc*)engine_arena_copy(arena, layout->set_layouts,
		(size_t)layout->set_layout_count * sizeof(abyssal_engine_descriptor_set_layout_desc), _Alignof(abyssal_engine_descriptor_set_layout_desc));
	for(i = 0; i < layout->set_layout_count; i++)
	{
		const abyssal_engine_descriptor_binding* bindings = (const abyssal_engine_descriptor_binding*)engine_arena_copy(arena,
			layout->set_layouts[i].bindings, (size_t)layout->set_layouts[i].binding_count * sizeof(abyssal_engine_descriptor_binding),
			_Alignof(abyssal_engine_descriptor_binding));
		if(NULL != sets)
			sets[i].bindings = bindings;
	}
	out.set_layouts = sets;
	return out;
}

abyssal_engine_graphics_pipeline_desc graphics_pipeline_desc_copy(engine_arena* arena, const abyssal_engine_graphics_pipeline_desc* desc)
{
	abyssal_engine_graphics_pipeline_desc out = *desc;
	out.shaders = copy_shaders(arena, desc->shaders, desc->shader_count);
	out.layout = copy_layout(arena, &(desc->layout));
	out.vertex_input.bindings = (const abyssal_engine_vertex_binding_desc*)engine_arena_copy(arena, desc->vertex_input.bindings,
		(size_t)desc->vertex_input.binding_count * sizeof(abyssal_engine_vertex_binding_desc), _Alignof(abyssal_engine_vertex_binding_desc));
	out.vertex_input.attributes = (const abyssal_engine_vertex_attribute_desc*)engine_arena_copy(arena, desc->vertex_input.attributes,
		(size_t)desc->vertex_input.attribute_count * sizeof(abyssal_engine_vertex_attribute_desc), _Alignof(abyssal_engine_vertex_attribute_desc));
	out.state.color_blend_attachments = (const abyssal_engine_color_blend_attachment_state*)engine_arena_copy(arena, desc->state.color_blend_attachments,
		(size_t)desc->state.color_blend_attachment_count * sizeof(abyssal_engine_color_blend_attachment_state),
		_Alignof(abyssal_engine_color_blend_attachment_state));
	out.attachments.color_formats = (const abyssal_engine_format*)engine_arena_copy(arena, desc->attachments.color_formats,
		(size_t)desc->attachments.color_attachment_count * sizeof(abyssal_engine_format), _Alignof(abyssal_engine_format));
	return out;
}

size_t graphics_pipeline_desc_copy_size(const abyssal_engine_graphics_pipeline_desc* desc)
{
	engine_arena arena;
	engine_arena_init(&arena, NULL, 0);
	(void)graphics_pipeline_desc_copy(&arena, desc);
	return engine_arena_used(&arena, 1);
}
