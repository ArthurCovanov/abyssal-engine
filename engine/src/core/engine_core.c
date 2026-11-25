/**
 * @file    engine_core.c
 * @brief   Private engine: memory carving, event processing, fixed-timestep
 *          frame, surface lifecycle.
 *
 * @details abyssal_engine_create carves the host block (engine struct,
 *          renderer state, SimState, two RenderExtracts, pending events,
 *          strings) without allocating and without any Vulkan call. GPU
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

#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "core/engine_core.h"
#include "memory/arena.h"

/** Upper bound of config.max_pending_events (keeps the block size sane). */
#define ENGINE_MAX_PENDING_EVENTS_LIMIT 65536u

/* ------------------------------------------------------------------ */
/* Helpers                                                             */
/* ------------------------------------------------------------------ */

static int shader_blob_empty(const abyssal_engine_shader_blob* blob)
{
	return NULL == blob->code && 0 == blob->size_bytes;
}

static int shader_blob_valid(const abyssal_engine_shader_blob* blob)
{
	return NULL != blob->code
		&& ABYSSAL_SPIRV_MIN_SIZE <= blob->size_bytes
		&& 0 == (blob->size_bytes % sizeof(uint32_t))
		&& ABYSSAL_SPIRV_MAGIC == blob->code[0];
}

int engine_shaders_valid(const abyssal_engine_shaders* shaders, int* present)
{
	*present = 0;
	if(shader_blob_empty(&(shaders->vertex)) && shader_blob_empty(&(shaders->fragment)))
		return 1;
	*present = 1;
	return shader_blob_valid(&(shaders->vertex)) && shader_blob_valid(&(shaders->fragment));
}

/** Reserve blob->size_bytes (uint32_t aligned) and copy the words (when carving). Empty blob -> NULL. */
static uint32_t* arena_shader(engine_arena* arena, const abyssal_engine_shader_blob* blob)
{
	if(NULL == blob->code || 0 == blob->size_bytes)
		return NULL;
	uint32_t* out = (uint32_t*)engine_arena_push(arena, blob->size_bytes, _Alignof(uint32_t));
	if(NULL != out)
		memcpy(out, blob->code, blob->size_bytes);
	return out;
}

static uint32_t pending_capacity_of(const abyssal_engine_config* config)
{
	return (0 != config->max_pending_events) ? config->max_pending_events : ENGINE_DEFAULT_MAX_PENDING_EVENTS;
}

/** Reserve strlen(s)+1 bytes and copy s there (when carving). NULL s -> NULL. */
static char* arena_string(engine_arena* arena, const char* s)
{
	if(NULL == s)
		return NULL;
	size_t n = strlen(s) + 1;
	char* out = (char*)engine_arena_push(arena, n, 1);
	if(NULL != out)
		memcpy(out, s, n);
	return out;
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

size_t engine_memory_alignment(void)
{
	return _Alignof(max_align_t);
}

abyssal_engine* engine_memory_carve(const abyssal_engine_config* config, void* base, size_t size, size_t* required)
{
	const size_t alignment = engine_memory_alignment();
	engine_arena arena;
	int shaders_present = 0;
	*required = 0;
	if(NULL == config || ABYSSAL_ENGINE_API_VERSION != config->api_version
		|| pending_capacity_of(config) > ENGINE_MAX_PENDING_EVENTS_LIMIT
		|| !engine_shaders_valid(&(config->shaders), &shaders_present))
		return NULL;

	// The SAME sequence measures (base NULL) and carves: sizes cannot diverge
	// La MÊME séquence mesure (base NULL) et découpe : les tailles ne peuvent diverger
	engine_arena_init(&arena, base, size);
	abyssal_engine* engine = (abyssal_engine*)engine_arena_push(&arena, sizeof(struct abyssal_engine), alignment);
	renderer* r = (renderer*)engine_arena_push(&arena, renderer_state_size(), alignment);
	engine_sim_state* sim = (engine_sim_state*)engine_arena_push(&arena, sizeof(engine_sim_state), alignment);
	abyssal_engine_render_extract* extract_a = (abyssal_engine_render_extract*)engine_arena_push(&arena, sizeof(abyssal_engine_render_extract), alignment);
	abyssal_engine_render_extract* extract_b = (abyssal_engine_render_extract*)engine_arena_push(&arena, sizeof(abyssal_engine_render_extract), alignment);
	abyssal_engine_event* pending = (abyssal_engine_event*)engine_arena_push(&arena, (size_t)pending_capacity_of(config) * sizeof(abyssal_engine_event), alignment);
	char* version = arena_string(&arena, config->settings.version);
	char* gpu = arena_string(&arena, config->settings.gpu);
	// Shader words copied once: the pipeline is rebuilt from them on every surface/swapchain recreation
	// Mots SPIR-V copiés une fois : le pipeline est reconstruit à partir d'eux à chaque recréation
	uint32_t* vertex_code = arena_shader(&arena, &(config->shaders.vertex));
	uint32_t* fragment_code = arena_shader(&arena, &(config->shaders.fragment));

	*required = engine_arena_used(&arena, alignment);
	if(NULL == base || arena.overflow)
		return NULL;

	engine->config = *config;
	engine->config.settings.version = version;
	engine->config.settings.gpu = gpu;
	engine->config.shaders.vertex.code = vertex_code;
	engine->config.shaders.fragment.code = fragment_code;
	engine->renderer = r;
	engine->sim = sim;
	engine->previous = extract_a;
	engine->current = extract_b;
	engine_event_queue_init(&(engine->pending), pending, pending_capacity_of(config));
	return engine;
}

/* ------------------------------------------------------------------ */
/* Lifecycle                                                           */
/* ------------------------------------------------------------------ */

void engine_core_init(abyssal_engine* engine, const abyssal_engine_host* host, const abyssal_engine_config* config)
{
	(void)config; // copied by engine_memory_carve (strings in the block)
	engine->magic = ENGINE_MAGIC;
	engine->state = ENGINE_STATE_READY;
	engine->host = *host;
	engine->last_error = CREATE_RETURN_INFO(RETURN_SUCCESS);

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
	desc.shaders = &(engine->config.shaders);
	desc.gpu_selection.hasId = engine->config.settings.has_gpu_id;
	desc.gpu_selection.vendorID = engine->config.settings.gpu_vendor_id;
	desc.gpu_selection.deviceID = engine->config.settings.gpu_device_id;
	desc.gpu_selection.instance = (uint32_t)engine->config.settings.gpu_instance;
	desc.gpu_selection.name = engine->config.settings.gpu;
	renderer_setup(engine->renderer, &desc);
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

	stats->has_surface = (uint8_t)renderer_has_surface(engine->renderer);
	stats->quit_requested = (uint8_t)(engine->quit_requested || engine->sim->exit_requested);
	return status;
}

void engine_core_destroy(abyssal_engine* engine)
{
	renderer_shutdown(engine->renderer);
	engine->state = ENGINE_STATE_DESTROYED;
	engine->magic = 0;
}
