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

#include <string.h>

#include "rendering/cmd/command_encoder.h"
#include "rendering/description/binding_set_description.h"
#include "rendering/description/buffer_description.h"
#include "rendering/description/vertex_input_description.h"

/** Dynamic offsets one bind can carry (Vulkan 1.1 guarantees maxDescriptorSetUniformBuffersDynamic >= 8). */
#define COMMAND_MAX_DYNAMIC_OFFSETS 64u

/** Stage bits the engine can build (graphics pipeline): VERTEX and FRAGMENT. */
#define COMMAND_SUPPORTED_STAGES (ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX) | ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_FRAGMENT))

/** Forget every buffer binding (new pass). */
static void clear_buffer_bindings(struct abyssal_engine_cmd* cmd)
{
	cmd->vertex_bound = 0;
	cmd->vertex_destroyed = 0;
	cmd->index_entry = NULL;
	cmd->index_backend = NULL;
	cmd->index_offset = 0;
	cmd->index_type = ABYSSAL_INDEX_TYPE_UINT16;
	cmd->index_destroyed = 0;
	memset(cmd->sets, 0, sizeof(cmd->sets));
	cmd->sets_destroyed = 0;
}

void command_encoder_init(struct abyssal_engine_cmd* cmd, abyssal_engine* engine, renderer* r, const command_resources* resources)
{
	cmd->engine = engine;
	cmd->renderer = r;
	cmd->resources = *resources;
	cmd->pipelines = resources->pipelines;
	cmd->buffers = resources->buffers;
	cmd->pipeline_entry = NULL;
	clear_buffer_bindings(cmd);
	cmd->frame = NULL;
	cmd->pipeline = NULL;
	cmd->pipeline_desc = NULL;
	cmd->error = RETURN_SUCCESS;
	cmd->open = 0;
}

void command_encoder_open(struct abyssal_engine_cmd* cmd, command_frame_counters* frame, const command_pass* pass)
{
	cmd->pass = *pass;
	cmd->frame = frame;
	cmd->pipeline = NULL;
	cmd->pipeline_desc = NULL;
	cmd->error = RETURN_SUCCESS;
	cmd->open = 1;
	cmd->pipeline_destroyed = 0;
	clear_buffer_bindings(cmd);
}

void command_encoder_forget_buffer(struct abyssal_engine_cmd* cmd, const buffer_entry* entry)
{
	uint32_t binding = 0;
	if(!cmd->open || NULL == entry)
		return;
	for(binding = 0; binding < ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS; binding++)
	{
		if(0u != (cmd->vertex_bound & (1u << binding)) && cmd->vertex[binding].entry == entry)
		{
			cmd->vertex_bound &= ~(1u << binding);
			cmd->vertex_destroyed |= 1u << binding;
		}
	}
	if(cmd->index_entry == entry)
	{
		cmd->index_entry = NULL;
		cmd->index_backend = NULL;
		cmd->index_destroyed = 1;
	}
}

void command_encoder_forget_pipeline(struct abyssal_engine_cmd* cmd, const renderer_pipeline* pipeline)
{
	if(NULL == pipeline || cmd->pipeline != pipeline)
		return;
	cmd->pipeline = NULL;
	cmd->pipeline_desc = NULL;
	cmd->pipeline_entry = NULL;
	cmd->pipeline_destroyed = 1;
}

void command_encoder_forget_binding_set(struct abyssal_engine_cmd* cmd, const binding_set_entry* entry)
{
	uint32_t s = 0;
	if(!cmd->open || NULL == entry)
		return;
	for(s = 0; s < ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS; s++)
	{
		if(cmd->sets[s].entry == entry)
		{
			cmd->sets[s].entry = NULL;
			cmd->sets[s].pipeline = NULL;
			cmd->sets_destroyed |= 1u << s;
		}
	}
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
	cmd->pipeline_entry = NULL;
	clear_buffer_bindings(cmd);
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
	// Attachments of the pipeline = targets of the pass: two integers (DESIGN-0003 3.7)
	// Attachments du pipeline = cibles de la passe : deux entiers
	if(pipeline_store_entry(cmd->pipelines, slot)->signature != cmd->pass.signature)
	{
		command_encoder_fail(cmd, GRAPHICS_PASS_INCOMPATIBLE_EXCEPTION);
		return;
	}
	cmd->pipeline = backend;
	cmd->pipeline_entry = pipeline_store_entry(cmd->pipelines, slot);
	cmd->pipeline_desc = &(cmd->pipeline_entry->desc);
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

abyssal_engine_status command_vertex_ranges_check(const abyssal_engine_vertex_input_desc* input,
                                                  const command_vertex_binding* bindings, uint32_t bound_mask,
                                                  uint32_t destroyed_mask, uint64_t vertex_elements, uint64_t instance_elements)
{
	uint32_t b = 0;
	uint32_t a = 0;
	for(b = 0; b < input->binding_count; b++)
	{
		const abyssal_engine_vertex_binding_desc* binding = &(input->bindings[b]);
		const uint32_t bit = 1u << binding->binding;
		uint64_t extent = 0;
		int read = 0;
		// End of the last attribute read from this binding / fin du dernier attribut lu
		for(a = 0; a < input->attribute_count; a++)
		{
			const abyssal_engine_vertex_attribute_desc* attribute = &(input->attributes[a]);
			if(attribute->binding != binding->binding)
				continue;
			const uint64_t end = (uint64_t)attribute->offset + vertex_format_size(attribute->format);
			if(!read || end > extent)
				extent = end;
			read = 1;
		}
		if(!read)
			continue; // never read: may stay unbound / jamais lu : peut rester non lié
		if(0u == (bound_mask & bit))
			return (0u != (destroyed_mask & bit)) ? RESOURCE_INVALID_HANDLE_EXCEPTION : GRAPHICS_VERTEX_BINDING_EXCEPTION;
		const uint64_t elements = (ABYSSAL_VERTEX_INPUT_RATE_INSTANCE == binding->input_rate) ? instance_elements : vertex_elements;
		if(0u == elements)
			continue;
		const command_vertex_binding* bound = &(bindings[binding->binding]);
		const uint64_t available = bound->entry->size - bound->offset; // offset < size (bind rule)
		if(extent > available)
			return GRAPHICS_VERTEX_BINDING_EXCEPTION;
		if(0u != binding->stride && elements - 1u > (available - extent) / binding->stride)
			return GRAPHICS_VERTEX_BINDING_EXCEPTION;
	}
	return RETURN_SUCCESS;
}

/** Pipeline layouts of two pipelines compatible for set `set` (Vulkan rule, cached set layout identities). */
static int layouts_compatible(const pipeline_entry* a, const pipeline_entry* b, uint32_t set)
{
	return binding_layouts_compatible(&(a->desc.layout), (const void* const*)a->set_layouts, &(b->desc.layout),
	                                  (const void* const*)b->set_layouts, set);
}

/** Every non-empty set of the bound pipeline layout has a compatible binding set whose resources are alive
 *  (records the failure); 1 when the draw may proceed. */
static int binding_sets_ok(struct abyssal_engine_cmd* cmd)
{
	const pipeline_entry* pipeline = cmd->pipeline_entry;
	uint32_t s = 0;
	if(NULL == pipeline)
		return 1;
	for(s = 0; s < pipeline->desc.layout.set_layout_count; s++)
	{
		const set_layout_entry* layout = pipeline->set_layouts[s];
		if(NULL == layout || 0u == layout->key.descriptor_count)
			continue; // empty set: nothing to bind / set vide : rien à lier
		command_bound_set* bound = &(cmd->sets[s]);
		if(NULL == bound->entry)
		{
			command_encoder_fail(cmd, (0u != (cmd->sets_destroyed & (1u << s))) ? RESOURCE_INVALID_HANDLE_EXCEPTION
			                                                                     : GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION);
			return 0;
		}
		if(!layouts_compatible(bound->pipeline, pipeline, s))
		{
			command_encoder_fail(cmd, GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION);
			return 0;
		}
		// A buffer, texture or sampler it names was destroyed since it was bound / ressource détruite depuis
		if(!binding_set_store_refs_alive(bound->entry, *(cmd->resources.destroy_epoch), cmd->resources.buffers,
		                                 cmd->resources.textures, cmd->resources.samplers))
		{
			command_encoder_fail(cmd, RESOURCE_INVALID_HANDLE_EXCEPTION);
			return 0;
		}
	}
	return 1;
}

/** Check the vertex buffers for a draw and record the failure; 1 when the draw may proceed. */
static int vertex_ranges_ok(struct abyssal_engine_cmd* cmd, uint64_t vertex_elements, uint64_t instance_elements)
{
	const abyssal_engine_status status = command_vertex_ranges_check(&(cmd->pipeline_desc->vertex_input), cmd->vertex,
	                                                                 cmd->vertex_bound, cmd->vertex_destroyed,
	                                                                 vertex_elements, instance_elements);
	if(RETURN_SUCCESS == status)
		return 1;
	command_encoder_fail(cmd, status);
	return 0;
}

void command_encoder_draw(struct abyssal_engine_cmd* cmd, uint32_t vertex_count, uint32_t instance_count,
                          uint32_t first_vertex, uint32_t first_instance)
{
	if(NULL == cmd->pipeline)
	{
		command_encoder_fail(cmd, unbound_status(cmd));
		return;
	}
	if(0u == vertex_count || 0u == instance_count)
		return; // valid, nothing to record / valide, rien à enregistrer
	// Every vertex the draw reads must be inside the bound vertex buffers
	// Chaque vertex lu par le draw doit être dans les vertex buffers liés
	if(!vertex_ranges_ok(cmd, (uint64_t)first_vertex + vertex_count, (uint64_t)first_instance + instance_count))
		return;
	if(!binding_sets_ok(cmd))
		return;
	renderer_cmd_draw(cmd->renderer, vertex_count, instance_count, first_vertex, first_instance);
}

/** Resolve a buffer handle for a binding command: entry + backend, or the command error. */
static int resolve_bound_buffer(struct abyssal_engine_cmd* cmd, abyssal_engine_buffer buffer, uint32_t usage,
                                const buffer_entry** entry, const renderer_buffer** backend)
{
	uint32_t slot = 0;
	if(!buffer_store_find(cmd->buffers, buffer, &slot))
	{
		command_encoder_fail(cmd, RESOURCE_INVALID_HANDLE_EXCEPTION);
		return 0;
	}
	*entry = buffer_store_entry(cmd->buffers, slot);
	if(BUFFER_STATE_READY != (*entry)->state)
	{
		command_encoder_fail(cmd, GRAPHICS_BUFFER_UNREADY_EXCEPTION);
		return 0;
	}
	if(0u == ((*entry)->usage & usage))
	{
		command_encoder_fail(cmd, GRAPHICS_VERTEX_BINDING_EXCEPTION);
		return 0;
	}
	*backend = buffer_store_backend(cmd->buffers, slot);
	return 1;
}

void command_encoder_bind_vertex_buffers(struct abyssal_engine_cmd* cmd, uint32_t first_binding, uint32_t count,
                                         const abyssal_engine_buffer* buffers, const uint64_t* offsets)
{
	const buffer_entry* entries[ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS];
	const renderer_buffer* backends[ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS];
	uint32_t i = 0;
	if(NULL == buffers || NULL == offsets || 0u == count || first_binding >= ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS
		|| count > ABYSSAL_ENGINE_MAX_VERTEX_BINDINGS - first_binding)
	{
		command_encoder_fail(cmd, GRAPHICS_VERTEX_BINDING_EXCEPTION);
		return;
	}
	// Every binding checked before any change: all or nothing / tout ou rien
	for(i = 0; i < count; i++)
	{
		if(!resolve_bound_buffer(cmd, buffers[i], ABYSSAL_BUFFER_USAGE_VERTEX, &(entries[i]), &(backends[i])))
			return;
		if(offsets[i] >= entries[i]->size)
		{
			command_encoder_fail(cmd, GRAPHICS_VERTEX_BINDING_EXCEPTION);
			return;
		}
	}
	for(i = 0; i < count; i++)
	{
		const uint32_t binding = first_binding + i;
		cmd->vertex[binding].entry = entries[i];
		cmd->vertex[binding].backend = backends[i];
		cmd->vertex[binding].offset = offsets[i];
		cmd->vertex_bound |= 1u << binding;
		cmd->vertex_destroyed &= ~(1u << binding);
	}
	renderer_cmd_bind_vertex_buffers(cmd->renderer, first_binding, count, backends, offsets);
}

void command_encoder_bind_index_buffer(struct abyssal_engine_cmd* cmd, abyssal_engine_buffer buffer, uint64_t offset,
                                       abyssal_engine_index_type type)
{
	const buffer_entry* entry = NULL;
	const renderer_buffer* backend = NULL;
	const uint32_t index_size = buffer_index_size(type);
	if(0u == index_size)
	{
		command_encoder_fail(cmd, GRAPHICS_VERTEX_BINDING_EXCEPTION);
		return;
	}
	if(!resolve_bound_buffer(cmd, buffer, ABYSSAL_BUFFER_USAGE_INDEX, &entry, &backend))
		return;
	if(0u != offset % index_size || offset >= entry->size)
	{
		command_encoder_fail(cmd, GRAPHICS_VERTEX_BINDING_EXCEPTION);
		return;
	}
	cmd->index_entry = entry;
	cmd->index_backend = backend;
	cmd->index_offset = offset;
	cmd->index_type = type;
	cmd->index_destroyed = 0;
	renderer_cmd_bind_index_buffer(cmd->renderer, backend, offset, type);
}

void command_encoder_draw_indexed(struct abyssal_engine_cmd* cmd, uint32_t index_count, uint32_t instance_count,
                                  uint32_t first_index, int32_t vertex_offset, uint32_t first_instance)
{
	if(NULL == cmd->pipeline)
	{
		command_encoder_fail(cmd, unbound_status(cmd));
		return;
	}
	if(0u == index_count || 0u == instance_count)
		return; // valid, nothing to record / valide, rien à enregistrer
	if(NULL == cmd->index_entry)
	{
		command_encoder_fail(cmd, cmd->index_destroyed ? RESOURCE_INVALID_HANDLE_EXCEPTION : GRAPHICS_VERTEX_BINDING_EXCEPTION);
		return;
	}
	// Indices read: [first_index, first_index + index_count) after the bind offset (no overflow in 64 bits)
	// Indices lus après le décalage du bind (pas de débordement sur 64 bits)
	const uint64_t end = ((uint64_t)first_index + index_count) * buffer_index_size(cmd->index_type);
	if(end > cmd->index_entry->size - cmd->index_offset)
	{
		command_encoder_fail(cmd, GRAPHICS_VERTEX_BINDING_EXCEPTION);
		return;
	}
	// Index values are not read: per-vertex bindings need one element, per-instance ones every instance
	// Les valeurs d'index ne sont pas lues : un élément par binding par vertex, toutes les instances sinon
	if(!vertex_ranges_ok(cmd, 1u, (uint64_t)first_instance + instance_count))
		return;
	if(!binding_sets_ok(cmd))
		return;
	renderer_cmd_draw_indexed(cmd->renderer, index_count, instance_count, first_index, vertex_offset, first_instance);
}

/**
 * Final dynamic offsets of a bind: one per dynamic descriptor of entry (dynamic offset order), checked
 * against the bound range (ring: the whole ring buffer; DYNAMIC buffer: one copy) and moved to the copy
 * of the frame slot for a DYNAMIC buffer. Records the failure; 1 when valid.
 */
static int resolve_dynamic_offsets(struct abyssal_engine_cmd* cmd, const binding_set_entry* entry, const uint32_t* offsets,
                                   uint32_t* out)
{
	const command_resources* res = &(cmd->resources);
	const uint64_t alignment = (0u != res->caps->binding.min_uniform_offset_alignment) ? res->caps->binding.min_uniform_offset_alignment : 1u;
	const uint32_t slot = renderer_frame_slot(cmd->renderer);
	uint32_t i = 0;
	for(i = 0; i < entry->storage.dynamic_count; i++)
	{
		const abyssal_engine_binding_set_entry* named = &(entry->storage.entries[entry->storage.dynamic_entries[i]]);
		uint64_t size = 0;
		uint64_t copy_offset = 0;
		uint32_t index = 0;
		if(0u == named->buffer.id)
			size = (NULL != res->ring->buffer) ? res->ring->total_bytes : 0u; // the transient ring / l'anneau
		else if(buffer_store_find(res->buffers, named->buffer, &index))
		{
			const buffer_entry* buffer = buffer_store_entry(res->buffers, index);
			size = buffer->size;
			copy_offset = renderer_buffer_copy_offset(buffer_store_backend(res->buffers, index), slot);
		}
		else
		{
			command_encoder_fail(cmd, RESOURCE_INVALID_HANDLE_EXCEPTION);
			return 0;
		}
		const abyssal_engine_status status = binding_dynamic_offset_check(alignment, size, named->offset, named->range, offsets[i]);
		if(RETURN_SUCCESS != status || (uint64_t)offsets[i] + copy_offset > UINT32_MAX)
		{
			command_encoder_fail(cmd, GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION);
			return 0;
		}
		out[i] = (uint32_t)(offsets[i] + copy_offset);
	}
	return 1;
}

/** Render target textures named by a binding set (alive: checked before): each with its image, none a target
 *  of the open pass. RETURN_SUCCESS, GRAPHICS_RESOURCE_UNREADY_EXCEPTION or GRAPHICS_PASS_TARGET_SAMPLED_EXCEPTION. */
static abyssal_engine_status render_targets_check(const struct abyssal_engine_cmd* cmd, const binding_set_entry* entry)
{
	uint32_t i = 0;
	uint32_t t = 0;
	uint32_t index = 0;
	for(i = 0; i < entry->storage.entry_count; i++)
	{
		const abyssal_engine_binding_set_entry* named = &(entry->storage.entries[i]);
		if(0u == named->texture.id || !texture_store_find(cmd->resources.textures, named->texture, &index))
			continue;
		const texture_entry* texture = texture_store_entry(cmd->resources.textures, index);
		if(0u == (texture->desc.usage & ABYSSAL_TEXTURE_USAGE_RENDER_TARGET))
			continue;
		if(DEVICE_OBJECT_READY != texture->state)
			return GRAPHICS_RESOURCE_UNREADY_EXCEPTION; // e.g. swapchain-sized target refused at a resize
		for(t = 0; t < cmd->pass.target_count; t++)
		{
			if(cmd->pass.targets[t] == texture)
				return GRAPHICS_PASS_TARGET_SAMPLED_EXCEPTION;
		}
	}
	return RETURN_SUCCESS;
}

void command_encoder_bind_binding_set(struct abyssal_engine_cmd* cmd, uint32_t set_index, abyssal_engine_binding_set set,
                                      uint32_t dynamic_offset_count, const uint32_t* dynamic_offsets)
{
	uint32_t final_offsets[COMMAND_MAX_DYNAMIC_OFFSETS];
	uint32_t slot = 0;
	uint32_t s = 0;
	const command_resources* res = &(cmd->resources);
	if(NULL == cmd->pipeline)
	{
		command_encoder_fail(cmd, unbound_status(cmd));
		return;
	}
	const pipeline_entry* pipeline = cmd->pipeline_entry;
	if(set_index >= pipeline->desc.layout.set_layout_count)
	{
		command_encoder_fail(cmd, GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION);
		return;
	}
	if(!binding_set_store_find(res->binding_sets, set, &slot))
	{
		command_encoder_fail(cmd, RESOURCE_INVALID_HANDLE_EXCEPTION);
		return;
	}
	binding_set_entry* entry = binding_set_store_entry(res->binding_sets, slot);
	if(DEVICE_OBJECT_READY != entry->state)
	{
		command_encoder_fail(cmd, GRAPHICS_RESOURCE_UNREADY_EXCEPTION);
		return;
	}
	if(!binding_set_store_refs_alive(entry, *(res->destroy_epoch), res->buffers, res->textures, res->samplers))
	{
		command_encoder_fail(cmd, RESOURCE_INVALID_HANDLE_EXCEPTION);
		return;
	}
	// Render targets it samples: with their image, and not a target of this pass (API v14)
	// Cibles de rendu échantillonnées : avec leur image, et pas une cible de cette passe
	if(entry->names_render_target)
	{
		const abyssal_engine_status status = render_targets_check(cmd, entry);
		if(RETURN_SUCCESS != status)
		{
			command_encoder_fail(cmd, status);
			return;
		}
	}
	// Same cached layout object = same content (the cache shares by content) / même objet = même contenu
	if(entry->layout != pipeline->set_layouts[set_index])
	{
		command_encoder_fail(cmd, GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION);
		return;
	}
	if(dynamic_offset_count != entry->storage.dynamic_count || (0u < dynamic_offset_count && NULL == dynamic_offsets)
		|| dynamic_offset_count > sizeof(final_offsets) / sizeof(final_offsets[0]))
	{
		command_encoder_fail(cmd, GRAPHICS_BINDING_SET_INCOMPATIBLE_EXCEPTION);
		return;
	}
	if(!resolve_dynamic_offsets(cmd, entry, dynamic_offsets, final_offsets))
		return;
	// Vulkan disturbance rules: lower sets bound with a layout not compatible for them, higher sets bound
	// with a layout not compatible for this set, are no longer bound
	// Règles de perturbation Vulkan : sets inférieurs non compatibles pour eux, supérieurs non compatibles pour ce set
	for(s = 0; s < ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS; s++)
	{
		command_bound_set* other = &(cmd->sets[s]);
		if(s == set_index || NULL == other->entry)
			continue;
		if(!layouts_compatible(other->pipeline, pipeline, (s < set_index) ? s : set_index))
		{
			other->entry = NULL;
			other->pipeline = NULL;
		}
	}
	cmd->sets[set_index].entry = entry;
	cmd->sets[set_index].pipeline = pipeline;
	cmd->sets_destroyed &= ~(1u << set_index);
	renderer_cmd_bind_binding_set(cmd->renderer, cmd->pipeline, set_index, binding_set_store_backend(res->binding_sets, slot),
	                              dynamic_offset_count, final_offsets);
}

void command_encoder_transient_alloc(struct abyssal_engine_cmd* cmd, uint32_t size, void** data, uint32_t* dynamic_offset,
                                     const void* copy)
{
	command_ring* ring = cmd->resources.ring;
	uint64_t offset = 0;
	*data = NULL;
	*dynamic_offset = 0;
	if(0u == size)
	{
		command_encoder_fail(cmd, GRAPHICS_COMMAND_EXCEPTION);
		return;
	}
	// Refused WHOLE when it does not fit (the ring grows at the next frame_begin) / refusée ENTIÈRE
	if(!transient_ring_alloc(ring->ring, size, &offset) || NULL == ring->mapped)
	{
		command_encoder_fail(cmd, TRANSIENT_RING_EXHAUSTED_EXCEPTION);
		return;
	}
	*data = ring->mapped + offset;
	*dynamic_offset = (uint32_t)offset; // segments <= 2^31 x frames in flight: fits 32 bits / tient sur 32 bits
	if(NULL != copy)
		memcpy(*data, copy, size);
}
