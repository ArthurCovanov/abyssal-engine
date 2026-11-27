/**
 * @file    engine_core.c
 * @brief   Private engine: central state, event processing, fixed-timestep
 *          frame, surface lifecycle, run-time pipelines.
 *
 * @details abyssal_engine_create makes ONE allocation from the host
 *          allocator for the central state (engine struct, renderer state,
 *          backend part of the drawn pipeline, SimState, two RenderExtracts,
 *          pending events, strings, copy of config.graphics_pipeline), carved
 *          without any Vulkan call. Run-time pipelines take a slot of a
 *          resource pool and an exact-size copy, on the creation path. GPU
 *          objects are created when the platform reports
 *          ABYSSAL_EV_SURFACE_CREATED and released on SURFACE_DESTROYED or
 *          in destroy.
 *
 *          Frame = process events -> update timing -> 0..max_steps fixed
 *          steps (pointer swap of the extracts) -> render once with alpha ->
 *          host.present. Zero allocation on that path.
 *
 * @par Français
 *          Moteur privé : découpage du bloc, événements, frame à pas fixe,
 *          cycle de vie de la surface. Aucune allocation dans la frame.
 *
 * @note    Abyssal Engine
 */

#include <inttypes.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "core/engine_core.h"
#include "memory/arena.h"

/** Upper bound of config.max_pending_events (keeps the central state size sane). */
#define ENGINE_MAX_PENDING_EVENTS_LIMIT 65536u

/* ------------------------------------------------------------------ */
/* Helpers                                                             */
/* ------------------------------------------------------------------ */

static uint32_t pending_capacity_of(const abyssal_engine_config* config)
{
	return (0 != config->max_pending_events) ? config->max_pending_events : ENGINE_DEFAULT_MAX_PENDING_EVENTS;
}

void engine_log(const abyssal_engine* engine, abyssal_engine_log_level level, const char* format, ...)
{
	char message[512];
	va_list args;
	va_start(args, format);
	vsnprintf(message, sizeof(message), format, args);
	va_end(args);
	if(NULL != engine && NULL != engine->host.log)
	{
		engine->host.log(engine->host.user, level, message);
		return;
	}
	FILE* out = (ABYSSAL_LOG_WARNING <= level) ? stderr : stdout;
	fprintf(out, "%s\n", message);
	fflush(out);
}

abyssal_engine_status engine_fail(abyssal_engine* engine, AbyssalReturnInfo info)
{
	engine->last_error = info;
	engine_log(engine, ABYSSAL_LOG_ERROR, "Error(%i) in %s:%i : %s", info.code, info.file, info.line, info.message);
	return info.code;
}

/* ------------------------------------------------------------------ */
/* Memory                                                              */
/* ------------------------------------------------------------------ */

abyssal_engine* engine_memory_carve(const abyssal_engine_config* config, void* base, size_t size, size_t* required)
{
	const size_t alignment = ENGINE_MEMORY_DEFAULT_ALIGNMENT;
	engine_arena arena;
	*required = 0;
	if(NULL == config || ABYSSAL_ENGINE_API_VERSION != config->api_version
		|| pending_capacity_of(config) > ENGINE_MAX_PENDING_EVENTS_LIMIT
		|| RETURN_SUCCESS != graphics_pipeline_desc_validate(&(config->graphics_pipeline)))
		return NULL;

	// The SAME sequence measures (base NULL) and carves: sizes cannot diverge
	// La MÊME séquence mesure (base NULL) et découpe : les tailles ne peuvent diverger
	engine_arena_init(&arena, base, size);
	abyssal_engine* engine = (abyssal_engine*)engine_arena_push(&arena, sizeof(struct abyssal_engine), alignment);
	renderer* r = (renderer*)engine_arena_push(&arena, renderer_state_size(), alignment);
	renderer_pipeline* frame_pipeline = (renderer_pipeline*)engine_arena_push(&arena, renderer_pipeline_size(), alignment);
	engine_sim_state* sim = (engine_sim_state*)engine_arena_push(&arena, sizeof(engine_sim_state), alignment);
	abyssal_engine_render_extract* extract_a = (abyssal_engine_render_extract*)engine_arena_push(&arena, sizeof(abyssal_engine_render_extract), alignment);
	abyssal_engine_render_extract* extract_b = (abyssal_engine_render_extract*)engine_arena_push(&arena, sizeof(abyssal_engine_render_extract), alignment);
	abyssal_engine_event* pending = (abyssal_engine_event*)engine_arena_push(&arena, (size_t)pending_capacity_of(config) * sizeof(abyssal_engine_event), alignment);
	char* version = engine_arena_string(&arena, config->settings.version);
	char* gpu = engine_arena_string(&arena, config->settings.gpu);
	// The drawn pipeline copied once at its exact size: it is rebuilt from the copy on every device/format change
	// Le pipeline dessiné copié une fois à sa taille exacte : reconstruit à partir de la copie
	abyssal_engine_graphics_pipeline_desc frame_desc = graphics_pipeline_desc_copy(&arena, &(config->graphics_pipeline));

	*required = engine_arena_used(&arena, alignment);
	if(NULL == base || arena.overflow)
		return NULL;

	engine->config = *config;
	engine->config.settings.version = version;
	engine->config.settings.gpu = gpu;
	engine->config.graphics_pipeline = frame_desc;
	engine->renderer = r;
	engine->frame_pipeline = frame_pipeline;
	engine->sim = sim;
	engine->previous = extract_a;
	engine->current = extract_b;
	engine_event_queue_init(&(engine->pending), pending, pending_capacity_of(config));
	return engine;
}

/* ------------------------------------------------------------------ */
/* Lifecycle                                                           */
/* ------------------------------------------------------------------ */

/** Release the central state through its own allocator (the struct holding the allocator goes with it). */
static void release_state(abyssal_engine* engine)
{
	engine_memory memory = engine->memory;
	const size_t size = engine->state_size;
	engine->magic = 0;
	engine_memory_free(&memory, MEMORY_CATEGORY_HOST, engine, size, ENGINE_MEMORY_DEFAULT_ALIGNMENT);
}

/** Fill a carved engine: tunables, timing, SimState, first extract, renderer setup, drawn pipeline registration. */
static abyssal_engine_status engine_core_init(abyssal_engine* engine, const abyssal_engine_host* host)
{
	engine->magic = ENGINE_MAGIC;
	engine->state = ENGINE_STATE_READY;
	engine->host = *host;
	engine->last_error = CREATE_RETURN_INFO(RETURN_SUCCESS);
	engine_tuning_defaults(&(engine->tuning));
	// The pool allocates nothing until the first created pipeline / rien n'est alloué avant le premier pipeline
	pipeline_store_init(&(engine->pipelines), &(engine->memory), renderer_pipeline_size(), engine->tuning.pool_chunk_slots);

	// Resolve the tunables once / résolution unique des réglages
	if(0 == engine->config.sim_step_ns)
		engine->config.sim_step_ns = ENGINE_DEFAULT_STEP_NS;
	if(0 == engine->config.max_steps_per_frame)
		engine->config.max_steps_per_frame = ENGINE_DEFAULT_MAX_STEPS;
	if(0 == engine->config.max_pending_events)
		engine->config.max_pending_events = ENGINE_DEFAULT_MAX_PENDING_EVENTS;

	engine_timing_init(&(engine->timing), engine->config.sim_step_ns, engine->config.max_steps_per_frame);
	sim_state_init(engine->sim, engine->config.sim_step_ns);
	engine_build_render_extract(engine->sim, engine->current);
	*(engine->previous) = *(engine->current);

	renderer_desc desc;
	memset(&desc, 0, sizeof(desc));
	desc.host = &(engine->host);
	desc.debug = engine->config.settings.debug;
	desc.gpu_selection.hasId = engine->config.settings.has_gpu_id;
	desc.gpu_selection.vendorID = engine->config.settings.gpu_vendor_id;
	desc.gpu_selection.deviceID = engine->config.settings.gpu_device_id;
	desc.gpu_selection.instance = (uint32_t)engine->config.settings.gpu_instance;
	desc.gpu_selection.name = engine->config.settings.gpu;
	renderer_setup(engine->renderer, &desc);
	// No render pass before the first surface: this only registers the drawn pipeline
	// (no build, so no failure today; checked anyway in case init ever builds)
	// Pas de render pass avant la première surface : enregistrement seulement
	if(0 != engine->config.graphics_pipeline.shader_count)
	{
		AbyssalReturnInfo info = renderer_add_pipeline(engine->renderer, engine->frame_pipeline, &(engine->config.graphics_pipeline),
		                                               RENDERER_PIPELINE_FRAME, 0);
		if(RETURN_SUCCESS != info.code)
			return engine_fail(engine, info);
	}
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_core_create(const abyssal_engine_host* host, const abyssal_engine_config* config, abyssal_engine** out)
{
	engine_memory memory;
	size_t required = 0;
	abyssal_engine_status status = engine_memory_init(&memory, &(config->allocator));
	if(RETURN_SUCCESS != status)
		return status;
	(void)engine_memory_carve(config, NULL, 0, &required);
	if(0 == required)
		return INVALID_PARAMETER_EXCEPTION;
	void* state = engine_memory_alloc(&memory, MEMORY_CATEGORY_HOST, required, ENGINE_MEMORY_DEFAULT_ALIGNMENT);
	if(NULL == state)
		return MEMORY_ALLOCATION_EXCEPTION;
	abyssal_engine* engine = engine_memory_carve(config, state, required, &required);
	// The accounting already counts the central state / la comptabilité compte déjà l'état central
	engine->memory = memory;
	engine->state_size = required;
	status = engine_core_init(engine, host);
	if(RETURN_SUCCESS != status)
	{
		renderer_shutdown(engine->renderer);
		release_state(engine);
		return status;
	}
	*out = engine;
	return RETURN_SUCCESS;
}

/** SURFACE_CREATED: instance on the first surface, then surface + GPU resources. */
static abyssal_engine_status on_surface_created(abyssal_engine* engine, uint32_t width, uint32_t height)
{
	AbyssalReturnInfo info;
	if(NULL == engine->host.vk_create_surface)
	{
		// Headless host: there is nothing to render to
		// Hôte headless : rien sur quoi dessiner
		return engine_fail(engine, CREATE_RETURN_INFO(INVALID_PARAMETER_EXCEPTION));
	}
	if(!renderer_is_initialized(engine->renderer))
	{
		info = renderer_init(engine->renderer);
		if(RETURN_SUCCESS != info.code)
			return engine_fail(engine, info);
	}
	info = renderer_create_resources(engine->renderer, width, height);
	if(RETURN_SUCCESS != info.code)
		return engine_fail(engine, info);
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_process_events(abyssal_engine* engine,
                                            const abyssal_engine_event* events,
                                            uint32_t event_count,
                                            abyssal_engine_frame_stats* stats)
{
	abyssal_engine_status first_error = RETURN_SUCCESS;
	abyssal_engine_status status;
	uint32_t i = 0;

	for(i = 0; i < event_count; i++)
	{
		const abyssal_engine_event* event = &(events[i]);
		status = RETURN_SUCCESS;
		switch(event->type)
		{
		case ABYSSAL_EV_SURFACE_CREATED:
			engine->drawable_width = event->data.surface.width_px;
			engine->drawable_height = event->data.surface.height_px;
			stats->surface_changed = 1;
			status = on_surface_created(engine, engine->drawable_width, engine->drawable_height);
			break;
		case ABYSSAL_EV_SURFACE_RESIZED:
			engine->drawable_width = event->data.surface.width_px;
			engine->drawable_height = event->data.surface.height_px;
			stats->surface_changed = 1;
			// The renderer ignores it without device/surface and rebuilds a failed swapchain
			// Ignoré sans device/surface ; reconstruit une swapchain en échec
			if(renderer_is_initialized(engine->renderer))
			{
				AbyssalReturnInfo info = renderer_resize(engine->renderer, engine->drawable_width, engine->drawable_height);
				if(RETURN_SUCCESS != info.code)
					status = engine_fail(engine, info);
			}
			break;
		case ABYSSAL_EV_SURFACE_DESTROYED:
			stats->surface_changed = 1;
			renderer_destroy_resources(engine->renderer);
			break;
		case ABYSSAL_EV_QUIT:
			engine->quit_requested = 1;
			break;
		default:
			if(engine_event_is_input(event))
			{
				// Kept for the next simulation step / gardé pour le prochain pas
				if(!engine_event_queue_push(&(engine->pending), event))
					stats->events_dropped++;
			}
			// ABYSSAL_EV_NONE and unknown types are ignored / ignorés
			break;
		}
		if(RETURN_SUCCESS == first_error && RETURN_SUCCESS != status)
			first_error = status;
	}
	return first_error;
}

void engine_core_step(abyssal_engine* engine)
{
	// Pointer swap, no copy: the old current becomes previous
	// Échange de pointeurs, pas de copie : l'ancien courant devient précédent
	abyssal_engine_render_extract* swap = engine->previous;
	engine->previous = engine->current;
	engine->current = swap;

	sim_step(engine->sim, engine->pending.items, engine->pending.count);
	engine_event_queue_clear(&(engine->pending));
	engine_build_render_extract(engine->sim, engine->current);
}

abyssal_engine_status engine_core_render(abyssal_engine* engine,
                                         const abyssal_engine_render_extract* previous,
                                         const abyssal_engine_render_extract* current,
                                         float alpha, abyssal_engine_frame_stats* stats)
{
	renderer_frame_result result = { 0, 0 };
	if(!renderer_has_surface(engine->renderer) || 0 == engine->drawable_width || 0 == engine->drawable_height)
		return RETURN_SUCCESS; // headless / no surface / minimized: no-op
	if(NULL == current)
		current = engine->current;
	if(NULL == previous)
		previous = current;
	if(alpha < 0.0f)
		alpha = 0.0f;
	if(alpha > 1.0f)
		alpha = 1.0f;
	AbyssalReturnInfo info = renderer_render(engine->renderer, previous, current, alpha, &result);
	if(NULL != stats && result.swapchain_recreated)
		stats->surface_changed = 1;
	if(RETURN_SUCCESS != info.code)
		return engine_fail(engine, info);
	if(NULL != stats)
		stats->rendered = result.rendered;
	if(result.rendered && NULL != engine->host.present)
		engine->host.present(engine->host.user);
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_core_frame(abyssal_engine* engine, uint64_t now_ns,
                                        const abyssal_engine_event* events, uint32_t event_count,
                                        abyssal_engine_frame_stats* stats)
{
	engine_timing_result timing;
	uint32_t i = 0;

	stats->frame_index = engine->frame_index++;
	stats->events_received = event_count;

	// 1. events (surface lifecycle, quit, input -> pending)
	abyssal_engine_status status = engine_process_events(engine, events, event_count, stats);

	// 2. fixed timestep
	engine_update_timing(&(engine->timing), now_ns, &timing);
	stats->frame_dt_ns = timing.frame_dt_ns;
	stats->steps = timing.steps;
	stats->steps_dropped = timing.steps_dropped;
	stats->alpha = timing.alpha;

	// 3. N steps; pending input goes to the first one, kept when N == 0
	//    N pas ; les entrées vont au premier, gardées si N == 0
	for(i = 0; i < timing.steps; i++)
		engine_core_step(engine);

	// 4. render once, interpolated previous -> current, then present
	abyssal_engine_status render_status = engine_core_render(engine, engine->previous, engine->current, timing.alpha, stats);
	if(RETURN_SUCCESS == status)
		status = render_status;

	// 5. run-time pipelines whose build failed during this frame (swapchain built or
	//    rebuilt): each is reported once, the frame and the swapchain are not affected
	//    Pipelines dont la construction a échoué pendant cette frame : signalés une fois
	uint64_t failed_handle = 0;
	AbyssalReturnInfo failure = renderer_take_pipeline_failure(engine->renderer, &failed_handle);
	while(RETURN_SUCCESS != failure.code)
	{
		engine_log(engine, ABYSSAL_LOG_ERROR, "graphics pipeline 0x%016" PRIx64 ": build failed, it stays unbuilt until destroyed",
		           failed_handle);
		abyssal_engine_status failed = engine_fail(engine, failure);
		if(RETURN_SUCCESS == status)
			status = failed;
		failure = renderer_take_pipeline_failure(engine->renderer, &failed_handle);
	}

	stats->has_surface = (uint8_t)renderer_has_surface(engine->renderer);
	stats->quit_requested = (uint8_t)(engine->quit_requested || engine->sim->exit_requested);
	return status;
}

void engine_core_destroy(abyssal_engine* engine)
{
	// Pipelines the application did not destroy: reported (leak), then destroyed
	// Pipelines non détruits par l'application : signalés (fuite), puis détruits
	const uint32_t slot_count = resource_pool_slot_count(&(engine->pipelines.pool));
	uint32_t i = 0;
	for(i = 0; i < slot_count; i++)
	{
		if(!resource_pool_is_live(&(engine->pipelines.pool), i))
			continue;
		engine_log(engine, ABYSSAL_LOG_WARNING, "graphics pipeline 0x%016" PRIx64 " still alive at destroy: destroyed (leak)",
		           pipeline_store_handle(&(engine->pipelines), i).id);
		renderer_remove_pipeline(engine->renderer, (renderer_pipeline*)pipeline_store_backend(&(engine->pipelines), i));
		pipeline_store_remove(&(engine->pipelines), i);
	}
	renderer_shutdown(engine->renderer);
	pipeline_store_destroy(&(engine->pipelines));
	engine->state = ENGINE_STATE_DESTROYED;

	// Everything but the central state must be released by now / seul l'état central reste compté
	uint32_t category = 0;
	for(category = 0; category < MEMORY_CATEGORY_COUNT; category++)
	{
		const memory_category_account* account = &(engine->memory.accounting.category[category]);
		const uint64_t expected = (MEMORY_CATEGORY_HOST == category) ? (uint64_t)engine->state_size : 0u;
		if(account->current != expected || 0u != account->pending)
			engine_log(engine, ABYSSAL_LOG_WARNING, "engine memory: category %u still holds %" PRIu64 " bytes (%" PRIu64 " pending) at destroy",
			           (unsigned int)category, account->current - expected, account->pending);
	}
	release_state(engine);
}

/* ------------------------------------------------------------------ */
/* Graphics pipelines created at run time                              */
/* ------------------------------------------------------------------ */

abyssal_engine_status engine_core_create_pipeline(abyssal_engine* engine, const abyssal_engine_graphics_pipeline_desc* desc,
                                                  abyssal_engine_graphics_pipeline* out)
{
	uint32_t slot = 0;
	abyssal_engine_status status = graphics_pipeline_desc_validate(desc);
	if(RETURN_SUCCESS != status)
		return status;
	// A pipeline needs its VERTEX + FRAGMENT shaders / un pipeline exige ses shaders
	if(0 == desc->shader_count)
		return GRAPHICS_SHADER_EXCEPTION;
	if(RETURN_SUCCESS != (status = pipeline_store_add(&(engine->pipelines), desc, &slot)))
		return engine_fail(engine, CREATE_RETURN_INFO(status));
	const abyssal_engine_graphics_pipeline handle = pipeline_store_handle(&(engine->pipelines), slot);
	AbyssalReturnInfo info = renderer_add_pipeline(engine->renderer, (renderer_pipeline*)pipeline_store_backend(&(engine->pipelines), slot),
	                                               &(pipeline_store_entry(&(engine->pipelines), slot)->desc),
	                                               RENDERER_PIPELINE_RUNTIME, handle.id);
	if(RETURN_SUCCESS != info.code)
	{
		// No handle was returned: copy released, slot freed without spending a generation
		// Aucune poignée rendue : copie libérée, emplacement libéré sans consommer de génération
		pipeline_store_rollback(&(engine->pipelines), slot);
		return engine_fail(engine, info);
	}
	*out = handle;
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_core_destroy_pipeline(abyssal_engine* engine, abyssal_engine_graphics_pipeline pipeline)
{
	uint32_t slot = 0;
	if(!pipeline_store_find(&(engine->pipelines), pipeline, &slot))
		return GRAPHICS_PIPELINE_HANDLE_EXCEPTION;
	// GPU objects first (they use the copied description), then the copy and the slot
	// Objets GPU d'abord (ils utilisent la description copiée), puis la copie et l'emplacement
	renderer_remove_pipeline(engine->renderer, (renderer_pipeline*)pipeline_store_backend(&(engine->pipelines), slot));
	pipeline_store_remove(&(engine->pipelines), slot);
	return RETURN_SUCCESS;
}
