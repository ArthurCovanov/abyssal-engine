/**
 * @file    command_encoder.c
 * @brief   Command encoder: validation of each command, then immediate
 *          translation by the renderer.
 *
 * @details No allocation, no command list, no Vulkan type: the renderer
 *          (rendering/renderer.h) records the commands that pass the checks.
 *          See command_encoder.h for the error rules.
 *
 * @par Français
 *          Encodeur : validation de chaque commande puis traduction
 *          immédiate par le renderer ; ni allocation, ni liste, ni type Vulkan.
 *
 * @note    Abyssal Engine
 */

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#include "rendering/cmd/command_encoder.h"

/** Stage bits the engine can build (graphics pipeline): VERTEX and FRAGMENT. */
#define COMMAND_SUPPORTED_STAGES (ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX) | ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_FRAGMENT))

void command_encoder_init(struct abyssal_engine_cmd* cmd, abyssal_engine* engine, renderer* r, const pipeline_store* pipelines)
{
	cmd->engine = engine;
	cmd->renderer = r;
	cmd->pipelines = pipelines;
	cmd->frame = NULL;
	cmd->pipeline = NULL;
	cmd->pipeline_desc = NULL;
	cmd->error = RETURN_SUCCESS;
	cmd->open = 0;
}

void command_encoder_open(struct abyssal_engine_cmd* cmd, command_frame_counters* frame)
{
	cmd->frame = frame;
	cmd->pipeline = NULL;
	cmd->pipeline_desc = NULL;
	cmd->error = RETURN_SUCCESS;
	cmd->open = 1;
	cmd->pipeline_destroyed = 0;
}

void command_encoder_forget_pipeline(struct abyssal_engine_cmd* cmd, const renderer_pipeline* pipeline)
{
	if(NULL == pipeline || cmd->pipeline != pipeline)
		return;
	cmd->pipeline = NULL;
	cmd->pipeline_desc = NULL;
	cmd->pipeline_destroyed = 1;
}

/** Status of a command that needs a bound pipeline when none is. */
static abyssal_engine_status unbound_status(const struct abyssal_engine_cmd* cmd)
{
	return cmd->pipeline_destroyed ? GRAPHICS_PIPELINE_HANDLE_EXCEPTION : GRAPHICS_COMMAND_EXCEPTION;
}

abyssal_engine_status command_encoder_close(struct abyssal_engine_cmd* cmd)
{
	cmd->open = 0;
	cmd->pipeline = NULL;
	cmd->pipeline_desc = NULL;
	return cmd->error;
}

void command_encoder_fail(struct abyssal_engine_cmd* cmd, abyssal_engine_status status)
{
	if(RETURN_SUCCESS != cmd->error)
		return;
	cmd->error = status;
	// The command was counted already: its index is commands - 1 / déjà comptée
	if(NULL != cmd->frame && RETURN_SUCCESS == cmd->frame->error)
	{
		cmd->frame->error = status;
		cmd->frame->error_index = (0u < cmd->frame->commands) ? cmd->frame->commands - 1u : 0u;
	}
}

int command_encoder_count(struct abyssal_engine_cmd* cmd)
{
	if(!cmd->open || NULL == cmd->frame)
		return 0;
	cmd->frame->commands++;
	return RETURN_SUCCESS == cmd->error;
}

int command_push_constants_valid(const abyssal_engine_pipeline_layout_desc* layout, uint32_t stage_flags,
                                 uint32_t offset, uint32_t size)
{
	uint32_t byte = 0;
	uint32_t i = 0;
	if(0u == stage_flags || 0u != (stage_flags & ~COMMAND_SUPPORTED_STAGES))
		return 0;
	if(0u != (offset % 4u) || 0u != (size % 4u) || 0u == size
		|| offset > ABYSSAL_ENGINE_MAX_PUSH_CONSTANT_BYTES || size > ABYSSAL_ENGINE_MAX_PUSH_CONSTANT_BYTES - offset)
		return 0;
	if(0u != layout->push_constant_range_count && NULL == layout->push_constant_ranges)
		return 0;
	// Every word, for every named stage, inside a range of that stage
	// Chaque mot, pour chaque étage nommé, dans une plage de cet étage
	for(byte = offset; byte < offset + size; byte += 4u)
	{
		uint32_t covered = 0;
		for(i = 0; i < layout->push_constant_range_count; i++)
		{
			const abyssal_engine_push_constant_range* range = &(layout->push_constant_ranges[i]);
			if(range->offset <= byte && byte + 4u <= range->offset + range->size)
				covered |= range->stage_flags;
		}
		if((covered & stage_flags) != stage_flags)
			return 0;
	}
	// Every range sharing a byte names only stages of stage_flags
	// Chaque plage qui partage un octet n'a que des étages de stage_flags
	for(i = 0; i < layout->push_constant_range_count; i++)
	{
		const abyssal_engine_push_constant_range* range = &(layout->push_constant_ranges[i]);
		const int overlaps = range->offset < offset + size && offset < range->offset + range->size;
		if(overlaps && 0u != (range->stage_flags & ~stage_flags))
			return 0;
	}
	return 1;
}

void command_encoder_bind_pipeline(struct abyssal_engine_cmd* cmd, abyssal_engine_graphics_pipeline pipeline)
{
	uint32_t slot = 0;
	if(!pipeline_store_find(cmd->pipelines, pipeline, &slot))
	{
		command_encoder_fail(cmd, GRAPHICS_PIPELINE_HANDLE_EXCEPTION);
		return;
	}
	const renderer_pipeline* backend = (const renderer_pipeline*)pipeline_store_backend(cmd->pipelines, slot);
	if(!renderer_pipeline_is_built(backend))
	{
		command_encoder_fail(cmd, GRAPHICS_PIPELINE_UNBUILT_EXCEPTION);
		return;
	}
	cmd->pipeline = backend;
	cmd->pipeline_desc = &(pipeline_store_entry(cmd->pipelines, slot)->desc);
	cmd->pipeline_destroyed = 0;
	renderer_cmd_bind_pipeline(cmd->renderer, backend);
}

void command_encoder_push_constants(struct abyssal_engine_cmd* cmd, uint32_t stage_flags, uint32_t offset, uint32_t size, const void* data)
{
	if(NULL == cmd->pipeline)
	{
		command_encoder_fail(cmd, unbound_status(cmd));
		return;
	}
	if(NULL == data || !command_push_constants_valid(&(cmd->pipeline_desc->layout), stage_flags, offset, size))
	{
		command_encoder_fail(cmd, GRAPHICS_COMMAND_EXCEPTION);
		return;
	}
	renderer_cmd_push_constants(cmd->renderer, cmd->pipeline, stage_flags, offset, size, data);
}

void command_encoder_set_viewport(struct abyssal_engine_cmd* cmd, float x, float y, float width, float height)
{
	if(!isfinite(x) || !isfinite(y) || !isfinite(width) || !isfinite(height) || !(width > 0.0f) || !(height > 0.0f))
	{
		command_encoder_fail(cmd, GRAPHICS_COMMAND_EXCEPTION);
		return;
	}
	renderer_cmd_set_viewport(cmd->renderer, x, y, width, height);
}

void command_encoder_set_scissor(struct abyssal_engine_cmd* cmd, int32_t x, int32_t y, uint32_t width, uint32_t height)
{
	if(x < 0 || y < 0 || (uint64_t)x + (uint64_t)width > (uint64_t)INT32_MAX || (uint64_t)y + (uint64_t)height > (uint64_t)INT32_MAX)
	{
		command_encoder_fail(cmd, GRAPHICS_COMMAND_EXCEPTION);
		return;
	}
	renderer_cmd_set_scissor(cmd->renderer, x, y, width, height);
}

void command_encoder_draw(struct abyssal_engine_cmd* cmd, uint32_t vertex_count, uint32_t instance_count,
                          uint32_t first_vertex, uint32_t first_instance)
{
	// No vertex buffer can be bound yet: a pipeline reading attributes would read unbound memory
	// Aucun vertex buffer ne peut être lié : un pipeline à attributs lirait de la mémoire non liée
	if(NULL == cmd->pipeline)
	{
		command_encoder_fail(cmd, unbound_status(cmd));
		return;
	}
	if(0u != cmd->pipeline_desc->vertex_input.attribute_count)
	{
		command_encoder_fail(cmd, GRAPHICS_COMMAND_EXCEPTION);
		return;
	}
	if(0u == vertex_count || 0u == instance_count)
		return; // valid, nothing to record / valide, rien à enregistrer
	renderer_cmd_draw(cmd->renderer, vertex_count, instance_count, first_vertex, first_instance);
}
