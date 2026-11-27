/**
 * @file    engine.c
 * @brief   Public entry points of libabyssal_engine (api/engine.h).
 *
 * @details Thin layer: argument and state checks, then forwards to the
 *          private core (core/engine_core.c) and renderer. No allocation,
 *          no platform call.
 *
 * @par Français
 *          Points d'entrée publics : contrôles d'arguments et d'état, puis
 *          délégation au cœur privé. Aucune allocation ni appel plateforme.
 *
 * @note    Abyssal Engine
 */

#include <stdint.h>
#include <string.h>

#include "api/engine.h"
#include "core/engine_core.h"

#ifndef ABYSSAL_ENGINE_VERSION
#define ABYSSAL_ENGINE_VERSION "1.0.0"
#endif

_Static_assert(sizeof(abyssal_engine_event) == 32, "abyssal_engine_event must stay 32 bytes");

/** A live engine handle (created, not destroyed). */
static int is_live(const abyssal_engine* engine)
{
	return NULL != engine && ENGINE_MAGIC == engine->magic && ENGINE_STATE_DESTROYED != engine->state;
}

const char* abyssal_engine_status_string(abyssal_engine_status status)
{
	return abyssalReturnCodeToString(status);
}

const char* abyssal_engine_version(void)
{
	return ABYSSAL_ENGINE_VERSION;
}

void abyssal_engine_config_init(abyssal_engine_config* config)
{
	if(NULL == config)
		return;
	memset(config, 0, sizeof(*config));
	config->api_version = ABYSSAL_ENGINE_API_VERSION;
}

abyssal_engine_memory_req abyssal_engine_query_memory(const abyssal_engine_config* config)
{
	abyssal_engine_memory_req req = { 0, 0 };
	size_t required = 0;
	(void)engine_memory_carve(config, NULL, 0, &required);
	if(0 != required)
	{
		req.size = required;
		req.alignment = engine_memory_alignment();
	}
	return req;
}

abyssal_engine_status abyssal_engine_create(const abyssal_engine_host* host,
                                            const abyssal_engine_config* config,
                                            const abyssal_engine_memory* memory,
                                            abyssal_engine** out)
{
	size_t required = 0;
	if(NULL != out)
		*out = NULL;
	if(NULL == host || NULL == config || NULL == memory || NULL == out)
		return NULL_POINTER_EXCEPTION;
	// The layout of the rest of config depends on its version / la disposition dépend de la version
	if(ABYSSAL_ENGINE_API_VERSION != config->api_version)
		return INVALID_PARAMETER_EXCEPTION;
	// Shader set: a valid graphics set, or none at all for a headless host
	// Jeu de shaders : un jeu graphique valide, ou aucun pour un hôte headless
	abyssal_engine_status shader_status = shader_check_status(shader_set_check(config->shaders, config->shader_count));
	if(RETURN_SUCCESS != shader_status)
		return shader_status;
	if(0 == config->shader_count && NULL != host->vk_create_surface)
		return GRAPHICS_SHADER_EXCEPTION;
	// Pipeline layout: structural rules (GPU limits are checked with the device)
	// Pipeline layout : règles structurelles (limites du GPU contrôlées avec le device)
	abyssal_engine_status layout_status = pipeline_layout_check_status(pipeline_layout_desc_check(&(config->pipeline_layout)));
	if(RETURN_SUCCESS != layout_status)
		return layout_status;
	// Vertex input: structural rules (GPU limits are checked with the device)
	// Vertex input : règles structurelles (limites du GPU contrôlées avec le device)
	abyssal_engine_status vertex_input_status = vertex_input_check_status(vertex_input_desc_check(&(config->vertex_input)));
	if(RETURN_SUCCESS != vertex_input_status)
		return vertex_input_status;
	// Pipeline states: declared-but-unsupported states have their own status
	// États du pipeline : les états déclarés mais non supportés ont leur propre code
	abyssal_engine_status state_status = pipeline_state_check_status(pipeline_state_desc_check(&(config->pipeline_state)));
	if(RETURN_SUCCESS != state_status)
		return state_status;
	(void)engine_memory_carve(config, NULL, 0, &required);
	if(0 == required)
		return INVALID_PARAMETER_EXCEPTION;
	if(0 != host->vk_instance_extension_count && NULL == host->vk_instance_extensions)
		return INVALID_PARAMETER_EXCEPTION;
	if(NULL == memory->base || memory->size < required
		|| 0 != ((uintptr_t)memory->base % engine_memory_alignment()))
		return ENGINE_MEMORY_EXCEPTION;

	abyssal_engine* engine = engine_memory_carve(config, memory->base, memory->size, &required);
	if(NULL == engine)
		return ENGINE_MEMORY_EXCEPTION;
	engine_core_init(engine, host, config);
	*out = engine;
	return RETURN_SUCCESS;
}

abyssal_engine_status abyssal_engine_frame(abyssal_engine* engine,
                                           uint64_t now_ns,
                                           const abyssal_engine_event* events,
                                           uint32_t event_count,
                                           abyssal_engine_frame_stats* stats)
{
	abyssal_engine_frame_stats local;
	if(!is_live(engine))
		return (NULL == engine) ? NULL_POINTER_EXCEPTION : ENGINE_STATE_EXCEPTION;
	if(0 != event_count && NULL == events)
		return NULL_POINTER_EXCEPTION;
	if(NULL == stats)
		stats = &local;
	memset(stats, 0, sizeof(*stats));
	return engine_core_frame(engine, now_ns, events, event_count, stats);
}

void abyssal_engine_destroy(abyssal_engine* engine)
{
	if(!is_live(engine))
		return;
	engine_core_destroy(engine);
}

AbyssalReturnInfo abyssal_engine_last_error(const abyssal_engine* engine)
{
	if(NULL == engine || ENGINE_MAGIC != engine->magic)
		return CREATE_RETURN_INFO(NULL == engine ? NULL_POINTER_EXCEPTION : ENGINE_STATE_EXCEPTION);
	return engine->last_error;
}

size_t abyssal_engine_render_extract_size(const abyssal_engine* engine)
{
	(void)engine; // fixed size in this binary / taille fixe pour ce binaire
	return sizeof(abyssal_engine_render_extract);
}

abyssal_engine_status abyssal_engine_step(abyssal_engine* engine,
                                          const abyssal_engine_event* events,
                                          uint32_t event_count,
                                          abyssal_engine_render_extract* extract_out)
{
	abyssal_engine_frame_stats stats;
	if(!is_live(engine))
		return (NULL == engine) ? NULL_POINTER_EXCEPTION : ENGINE_STATE_EXCEPTION;
	if(0 != event_count && NULL == events)
		return NULL_POINTER_EXCEPTION;
	memset(&stats, 0, sizeof(stats));
	abyssal_engine_status status = engine_process_events(engine, events, event_count, &stats);
	engine_core_step(engine);
	if(NULL != extract_out)
		*extract_out = *(engine->current);
	return status;
}

abyssal_engine_status abyssal_engine_render(abyssal_engine* engine,
                                            const abyssal_engine_render_extract* previous,
                                            const abyssal_engine_render_extract* current,
                                            float alpha)
{
	if(!is_live(engine))
		return (NULL == engine) ? NULL_POINTER_EXCEPTION : ENGINE_STATE_EXCEPTION;
	return engine_core_render(engine, previous, current, alpha, NULL);
}

uint64_t abyssal_engine_state_hash(const abyssal_engine* engine)
{
	if(!is_live(engine))
		return 0;
	return sim_state_hash(engine->sim);
}

abyssal_engine_status abyssal_engine_list_gpus(abyssal_engine_gpu* gpus, size_t capacity, size_t* count)
{
	if(NULL == count || (NULL == gpus && 0 < capacity))
		return NULL_POINTER_EXCEPTION;
	AbyssalReturnInfo info = renderer_list_gpus(gpus, capacity, count);
	return info.code;
}
