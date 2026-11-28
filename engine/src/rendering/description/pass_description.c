/**
 * @file    pass_description.c
 * @brief   Pure checks of pass descriptions and target signatures (see
 *          pass_description.h).
 *
 * @par Français
 *          Contrôles purs des descriptions de passes et signatures de cibles.
 *
 * @note    Abyssal Engine
 */

#include <math.h>
#include <stddef.h>

#include "rendering/description/pass_description.h"
#include "rendering/description/texture_description.h"

/* 5 bits per format in a signature / 5 bits par format dans une signature */
_Static_assert((int)ABYSSAL_FORMAT_COUNT <= 32, "formats must fit 5 bits in a pass signature");
_Static_assert(ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS <= 8u, "colour formats must fit the 40 high bits of a signature");

static int load_valid(abyssal_engine_load_op op)
{
	return (uint32_t)op < (uint32_t)ABYSSAL_LOAD_COUNT;
}

static int store_valid(abyssal_engine_store_op op)
{
	return (uint32_t)op < (uint32_t)ABYSSAL_STORE_COUNT;
}

abyssal_engine_status pass_desc_check(const abyssal_engine_pass_desc* pass)
{
	uint32_t i = 0;
	uint32_t swapchain_targets = 0;
	if(NULL == pass)
		return NULL_POINTER_EXCEPTION;
	if(pass->color_count > ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS || (0u < pass->color_count && NULL == pass->colors))
		return GRAPHICS_PASS_EXCEPTION;
	if(0u == pass->color_count && NULL == pass->depth)
		return GRAPHICS_PASS_EXCEPTION;
	for(i = 0; i < pass->color_count; i++)
	{
		if(!load_valid(pass->colors[i].load) || !store_valid(pass->colors[i].store))
			return GRAPHICS_PASS_EXCEPTION;
	}
	if(NULL != pass->depth)
	{
		if(!load_valid(pass->depth->load) || !store_valid(pass->depth->store))
			return GRAPHICS_PASS_EXCEPTION;
		// Vulkan clear depth range without VK_EXT_depth_range_unrestricted / plage de Vulkan
		if(ABYSSAL_LOAD_CLEAR == pass->depth->load
		   && (!isfinite(pass->depth->clear_depth) || pass->depth->clear_depth < 0.0f || pass->depth->clear_depth > 1.0f))
			return GRAPHICS_PASS_EXCEPTION;
	}
	for(i = 0; i < pass->color_count; i++)
	{
		if(0u != pass->colors[i].texture.id)
			continue;
		// The presented image is stored, and is one attachment / l'image présentée est stockée, une seule fois
		if(++swapchain_targets > 1u || ABYSSAL_STORE_KEEP != pass->colors[i].store)
			return GRAPHICS_PASS_EXCEPTION;
	}
	if(NULL != pass->depth && 0u == pass->depth->texture.id)
		return GRAPHICS_PASS_EXCEPTION;
	return RETURN_SUCCESS;
}

int pass_desc_is_default(const abyssal_engine_pass_desc* pass)
{
	if(NULL == pass)
		return 1;
	return 1u == pass->color_count && NULL == pass->depth && 0u == pass->colors[0].texture.id
	       && ABYSSAL_LOAD_CLEAR == pass->colors[0].load && ABYSSAL_STORE_KEEP == pass->colors[0].store;
}

uint32_t pass_target_count(const abyssal_engine_pass_desc* pass)
{
	return pass->color_count + ((NULL != pass->depth) ? 1u : 0u);
}

/** Resolution rules of one target (found, ready, usage, format class). */
static abyssal_engine_status target_check(const pass_target_info* target, int depth)
{
	if(target->swapchain)
		return depth ? GRAPHICS_PASS_EXCEPTION : RETURN_SUCCESS; // shape check keeps it out of the depth / exclu par la forme
	if(!target->found)
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	if(!target->ready)
		return (RETURN_SUCCESS != target->unready_status) ? target->unready_status : GRAPHICS_RESOURCE_UNREADY_EXCEPTION;
	if(0u == (target->usage & ABYSSAL_TEXTURE_USAGE_RENDER_TARGET))
		return GRAPHICS_PASS_EXCEPTION;
	if((depth ? 1 : 0) != (texture_format_is_depth(target->format) ? 1 : 0))
		return GRAPHICS_PASS_EXCEPTION;
	return RETURN_SUCCESS;
}

abyssal_engine_status pass_targets_check(const abyssal_engine_pass_desc* pass, const pass_target_info* targets,
                                         uint32_t max_color_attachments, uint32_t* width, uint32_t* height)
{
	const uint32_t count = pass_target_count(pass);
	uint32_t i = 0;
	uint32_t j = 0;
	for(i = 0; i < count; i++)
	{
		const abyssal_engine_status status = target_check(&(targets[i]), i == pass->color_count);
		if(RETURN_SUCCESS != status)
			return status;
		for(j = 0; j < i; j++)
		{
			if(!targets[i].swapchain && targets[j].id == targets[i].id)
				return GRAPHICS_PASS_EXCEPTION; // one image, one attachment / une image, un attachment
		}
	}
	for(i = 1; i < count; i++)
	{
		if(targets[i].width != targets[0].width || targets[i].height != targets[0].height)
			return GRAPHICS_PASS_EXCEPTION;
	}
	if(pass->color_count > max_color_attachments)
		return GRAPHICS_PASS_EXCEPTION;
	if(NULL != width)
		*width = targets[0].width;
	if(NULL != height)
		*height = targets[0].height;
	return RETURN_SUCCESS;
}

uint64_t pass_signature_make(const abyssal_engine_format* color_formats, uint32_t color_count, abyssal_engine_format depth_format,
                             uint32_t sample_count)
{
	uint32_t i = 0;
	const uint32_t count = (color_count > ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS) ? ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS : color_count;
	uint64_t signature = (uint64_t)count | ((uint64_t)((uint32_t)depth_format & 0x1Fu) << 4) | ((uint64_t)(sample_count & 0x7Fu) << 9);
	for(i = 0; i < count; i++)
		signature |= (uint64_t)((uint32_t)color_formats[i] & 0x1Fu) << (16u + 5u * i);
	return signature;
}

uint64_t pass_signature_of_pipeline(const abyssal_engine_pipeline_attachments_desc* attachments)
{
	static const abyssal_engine_format swapchain = ABYSSAL_FORMAT_SWAPCHAIN;
	if(0u == attachments->color_attachment_count)
	{
		// Default swapchain attachment, or a depth-only pipeline / attachment par défaut, ou profondeur seule
		const uint32_t count = (ABYSSAL_FORMAT_NONE == attachments->depth_format) ? 1u : 0u;
		return pass_signature_make(&swapchain, count, attachments->depth_format, 1u);
	}
	return pass_signature_make(attachments->color_formats, attachments->color_attachment_count, attachments->depth_format, 1u);
}

uint64_t pass_signature_of_targets(const abyssal_engine_pass_desc* pass, const pass_target_info* targets)
{
	abyssal_engine_format formats[ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS];
	uint32_t i = 0;
	for(i = 0; i < pass->color_count && i < ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS; i++)
		formats[i] = targets[i].swapchain ? ABYSSAL_FORMAT_SWAPCHAIN : targets[i].format;
	return pass_signature_make(formats, pass->color_count, (NULL != pass->depth) ? targets[pass->color_count].format : ABYSSAL_FORMAT_NONE,
	                           1u);
}

uint64_t pass_signature_default(void)
{
	static const abyssal_engine_format swapchain = ABYSSAL_FORMAT_SWAPCHAIN;
	return pass_signature_make(&swapchain, 1u, ABYSSAL_FORMAT_NONE, 1u);
}
