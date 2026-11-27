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
	// Drawn pipeline: every description rule in order; no shaders only for a headless host
	// Pipeline dessiné : toutes les règles dans l'ordre ; sans shaders seulement en headless
	abyssal_engine_status pipeline_status = graphics_pipeline_desc_validate(&(config->graphics_pipeline));
	if(RETURN_SUCCESS != pipeline_status)
		return pipeline_status;
	if(0 == config->graphics_pipeline.shader_count && NULL != host->vk_create_surface)
		return GRAPHICS_SHADER_EXCEPTION;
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
	abyssal_engine_status status = engine_core_init(engine, host, config);
	if(RETURN_SUCCESS != status)
		return status;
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

size_t abyssal_engine_graphics_pipeline_size(const abyssal_engine_graphics_pipeline_desc* desc)
{
	if(NULL == desc || RETURN_SUCCESS != graphics_pipeline_desc_validate(desc) || 0 == desc->shader_count)
		return 0;
	return graphics_pipeline_desc_copy_size(desc);
}

abyssal_engine_status abyssal_engine_create_graphics_pipeline(abyssal_engine* engine,
                                                              const abyssal_engine_graphics_pipeline_desc* desc,
                                                              abyssal_engine_graphics_pipeline* out)
{
	if(NULL != out)
		out->id = 0;
	if(NULL == desc || NULL == out)
		return NULL_POINTER_EXCEPTION;
	if(!is_live(engine))
		return (NULL == engine) ? NULL_POINTER_EXCEPTION : ENGINE_STATE_EXCEPTION;
	return engine_core_create_pipeline(engine, desc, out);
}

abyssal_engine_status abyssal_engine_destroy_graphics_pipeline(abyssal_engine* engine,
                                                               abyssal_engine_graphics_pipeline pipeline)
{
	if(!is_live(engine))
		return (NULL == engine) ? NULL_POINTER_EXCEPTION : ENGINE_STATE_EXCEPTION;
	return engine_core_destroy_pipeline(engine, pipeline);
}
