/**
 * @file    shader_description.c
 * @brief   Validation of the application shader descriptions (pure).
 *
 * @details No allocation, no IO, no Vulkan: safe in the create path and
 *          checked by tst/check_frame_alloc.sh.
 *
 * @par Français
 *          Validation pure des descriptions de shaders (sans allocation).
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>

#include "rendering/description/shader_description.h"

/** 1 for the stages the engine can build today (graphics pipeline). */
static int shader_stage_supported(abyssal_engine_shader_stage stage)
{
	return ABYSSAL_SHADER_STAGE_VERTEX == stage || ABYSSAL_SHADER_STAGE_FRAGMENT == stage;
}

static int shader_code_valid(const abyssal_engine_shader_desc* desc)
{
	return NULL != desc->code
		&& ABYSSAL_SPIRV_MIN_SIZE <= desc->size_bytes
		&& 0 == (desc->size_bytes % sizeof(uint32_t))
		&& ABYSSAL_SPIRV_MAGIC == desc->code[0];
}

static int shader_entry_point_valid(const char* entry_point)
{
	size_t length = 0;
	if(NULL == entry_point)
		return 0;
	// Bounded scan: never reads past the limit of an unterminated name
	// Lecture bornée : jamais au-delà de la limite pour un nom non terminé
	while(length < ABYSSAL_SHADER_ENTRY_POINT_MAX && '\0' != entry_point[length])
		length++;
	return 0 < length && length < ABYSSAL_SHADER_ENTRY_POINT_MAX;
}

shader_check shader_desc_check(const abyssal_engine_shader_desc* desc)
{
	if((uint32_t)desc->stage >= (uint32_t)ABYSSAL_SHADER_STAGE_COUNT)
		return SHADER_CHECK_BAD_STAGE;
	if(!shader_stage_supported(desc->stage))
		return SHADER_CHECK_UNSUPPORTED_STAGE;
	if(!shader_code_valid(desc))
		return SHADER_CHECK_BAD_CODE;
	if(!shader_entry_point_valid(desc->entry_point))
		return SHADER_CHECK_BAD_ENTRY_POINT;
	return SHADER_CHECK_OK;
}

shader_check shader_set_check(const abyssal_engine_shader_desc* shaders, uint32_t count)
{
	uint32_t seen = 0; // one bit per stage / un bit par étage
	uint32_t i = 0;

	if(0 == count)
		return SHADER_CHECK_OK;
	if(NULL == shaders)
		return SHADER_CHECK_NULL_ARRAY;
	if(count > ABYSSAL_ENGINE_MAX_SHADERS)
		return SHADER_CHECK_TOO_MANY;
	for(i = 0; i < count; i++)
	{
		shader_check check = shader_desc_check(&(shaders[i]));
		if(SHADER_CHECK_OK != check)
			return check;
		uint32_t bit = 1u << (uint32_t)shaders[i].stage;
		if(0 != (seen & bit))
			return SHADER_CHECK_DUPLICATE_STAGE;
		seen |= bit;
	}
	// The only pipeline the engine builds is a graphics pipeline: VERTEX + FRAGMENT
	// Le seul pipeline construit est graphique : VERTEX + FRAGMENT
	if(0 == (seen & (1u << ABYSSAL_SHADER_STAGE_VERTEX)) || 0 == (seen & (1u << ABYSSAL_SHADER_STAGE_FRAGMENT)))
		return SHADER_CHECK_MISSING_STAGE;
	return SHADER_CHECK_OK;
}

abyssal_engine_status shader_check_status(shader_check check)
{
	if(SHADER_CHECK_OK == check)
		return RETURN_SUCCESS;
	if(SHADER_CHECK_UNSUPPORTED_STAGE == check)
		return GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION;
	return GRAPHICS_SHADER_EXCEPTION;
}
