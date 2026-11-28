/**
 * @file    pipeline_state_description.c
 * @brief   Validation of the application pipeline states (pure).
 *
 * @details No allocation, no IO, no Vulkan: safe in the create path and
 *          checked by tst/check_frame_alloc.sh.
 *
 * @par Français
 *          Validation pure des états du pipeline (sans allocation).
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>

#include "rendering/description/pipeline_state_description.h"

/** 1 when flag is a boolean of the API (0 or 1). */
static int flag_valid(uint32_t flag)
{
	return flag <= 1u;
}

static pipeline_state_check rasterization_check(const abyssal_engine_rasterization_state* state)
{
	if((uint32_t)state->polygon_mode >= (uint32_t)ABYSSAL_POLYGON_MODE_COUNT)
		return PIPELINE_STATE_CHECK_BAD_POLYGON_MODE;
	if(ABYSSAL_POLYGON_MODE_FILL != state->polygon_mode)
		return PIPELINE_STATE_CHECK_UNSUPPORTED_POLYGON_MODE;
	if((uint32_t)state->cull_mode >= (uint32_t)ABYSSAL_CULL_MODE_COUNT)
		return PIPELINE_STATE_CHECK_BAD_CULL_MODE;
	if((uint32_t)state->front_face >= (uint32_t)ABYSSAL_FRONT_FACE_COUNT)
		return PIPELINE_STATE_CHECK_BAD_FRONT_FACE;
	if(!flag_valid(state->rasterizer_discard))
		return PIPELINE_STATE_CHECK_BAD_RASTERIZER_DISCARD;
	// Discarding pipelines have no fragment stage, but the shader set requires one
	// Un pipeline qui écarte les primitives n'a pas d'étage fragment, que le jeu de shaders exige
	if(1u == state->rasterizer_discard)
		return PIPELINE_STATE_CHECK_UNSUPPORTED_RASTERIZER_DISCARD;
	return PIPELINE_STATE_CHECK_OK;
}

static pipeline_state_check depth_check(const abyssal_engine_depth_state* state, int has_depth_attachment)
{
	if(!flag_valid(state->test_enable) || !flag_valid(state->write_enable))
		return PIPELINE_STATE_CHECK_BAD_DEPTH_FLAG;
	if(1u == state->write_enable && 0u == state->test_enable)
		return PIPELINE_STATE_CHECK_DEPTH_WRITE_WITHOUT_TEST;
	if((uint32_t)state->compare_op >= (uint32_t)ABYSSAL_COMPARE_OP_COUNT)
		return PIPELINE_STATE_CHECK_BAD_COMPARE_OP;
	// A depth test needs a depth attachment in the pipeline (API v14)
	// Un test de profondeur exige un attachment de profondeur dans le pipeline
	if(1u == state->test_enable && !has_depth_attachment)
		return PIPELINE_STATE_CHECK_DEPTH_TEST_WITHOUT_ATTACHMENT;
	return PIPELINE_STATE_CHECK_OK;
}

static int blend_factor_valid(abyssal_engine_blend_factor factor)
{
	return (uint32_t)factor < (uint32_t)ABYSSAL_BLEND_FACTOR_COUNT;
}

static int blend_op_valid(abyssal_engine_blend_op op)
{
	return (uint32_t)op < (uint32_t)ABYSSAL_BLEND_OP_COUNT;
}

static pipeline_state_check blend_attachment_check(const abyssal_engine_color_blend_attachment_state* state)
{
	if(!flag_valid(state->blend_enable))
		return PIPELINE_STATE_CHECK_BAD_BLEND_ENABLE;
	if(!blend_factor_valid(state->src_color_factor) || !blend_factor_valid(state->dst_color_factor)
		|| !blend_factor_valid(state->src_alpha_factor) || !blend_factor_valid(state->dst_alpha_factor))
		return PIPELINE_STATE_CHECK_BAD_BLEND_FACTOR;
	if(!blend_op_valid(state->color_op) || !blend_op_valid(state->alpha_op))
		return PIPELINE_STATE_CHECK_BAD_BLEND_OP;
	if(0u != (state->color_write_mask & ~ABYSSAL_COLOR_WRITE_ALL))
		return PIPELINE_STATE_CHECK_BAD_WRITE_MASK;
	return PIPELINE_STATE_CHECK_OK;
}

static pipeline_state_check color_blend_check(const abyssal_engine_pipeline_state_desc* desc, uint32_t color_attachment_count)
{
	uint32_t i = 0;
	if(0 == desc->color_blend_attachment_count)
		return PIPELINE_STATE_CHECK_OK;
	if(NULL == desc->color_blend_attachments)
		return PIPELINE_STATE_CHECK_NULL_ARRAY;
	if(color_attachment_count != desc->color_blend_attachment_count)
		return PIPELINE_STATE_CHECK_BAD_BLEND_COUNT;
	for(i = 0; i < desc->color_blend_attachment_count; i++)
	{
		pipeline_state_check check = blend_attachment_check(&(desc->color_blend_attachments[i]));
		if(PIPELINE_STATE_CHECK_OK != check)
			return check;
	}
	return PIPELINE_STATE_CHECK_OK;
}

static pipeline_state_check multisample_check(const abyssal_engine_multisample_state* state)
{
	const uint32_t count = state->sample_count;
	if(count <= 1u)
		return PIPELINE_STATE_CHECK_OK;
	// A power of two up to 64 is a Vulkan sample count / puissance de deux jusqu'à 64
	if(count > 64u || 0u != (count & (count - 1u)))
		return PIPELINE_STATE_CHECK_BAD_SAMPLE_COUNT;
	return PIPELINE_STATE_CHECK_UNSUPPORTED_SAMPLE_COUNT;
}

pipeline_state_check pipeline_state_desc_check(const abyssal_engine_pipeline_state_desc* desc, uint32_t color_attachment_count,
                                               int has_depth_attachment)
{
	pipeline_state_check check = PIPELINE_STATE_CHECK_OK;
	if((uint32_t)desc->topology >= (uint32_t)ABYSSAL_PRIMITIVE_TOPOLOGY_COUNT)
		return PIPELINE_STATE_CHECK_BAD_TOPOLOGY;
	if(PIPELINE_STATE_CHECK_OK != (check = rasterization_check(&(desc->rasterization))))
		return check;
	if(PIPELINE_STATE_CHECK_OK != (check = depth_check(&(desc->depth), has_depth_attachment)))
		return check;
	if(PIPELINE_STATE_CHECK_OK != (check = color_blend_check(desc, color_attachment_count)))
		return check;
	return multisample_check(&(desc->multisample));
}

abyssal_engine_status pipeline_state_check_status(pipeline_state_check check)
{
	switch(check)
	{
	case PIPELINE_STATE_CHECK_OK:
		return RETURN_SUCCESS;
	case PIPELINE_STATE_CHECK_UNSUPPORTED_POLYGON_MODE:
	case PIPELINE_STATE_CHECK_UNSUPPORTED_RASTERIZER_DISCARD:
	case PIPELINE_STATE_CHECK_UNSUPPORTED_SAMPLE_COUNT:
		return GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION;
	default:
		return GRAPHICS_PIPELINE_STATE_EXCEPTION;
	}
}
