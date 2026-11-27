/**
 * @file    engine_core.c
 * @brief   Private engine: memory carving, event processing, fixed-timestep
 *          frame, surface lifecycle.
 *
 * @details abyssal_engine_create carves the host block (engine struct,
 *          renderer state, SimState, two RenderExtracts, pending events,
 *          strings, shader set, pipeline layout, vertex input, pipeline states) without allocating and without any Vulkan call. GPU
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

/**
 * Reserve a copy of a validated shader set (descriptions, SPIR-V words, entry
 * point names) and fill it when carving. Every pointer of the copy points into
 * the block: the pipeline is rebuilt from it after the host freed its buffers.
 * count 0 -> NULL.
 */
static abyssal_engine_shader_desc* arena_shaders(engine_arena* arena, const abyssal_engine_shader_desc* shaders, uint32_t count)
{
	uint32_t i = 0;
	if(0 == count)
		return NULL;
	abyssal_engine_shader_desc* out = (abyssal_engine_shader_desc*)engine_arena_push(arena, (size_t)count * sizeof(abyssal_engine_shader_desc), _Alignof(abyssal_engine_shader_desc));
	for(i = 0; i < count; i++)
	{
		uint32_t* code = (uint32_t*)engine_arena_push(arena, shaders[i].size_bytes, _Alignof(uint32_t));
		char* entry_point = arena_string(arena, shaders[i].entry_point);
		if(NULL != code)
			memcpy(code, shaders[i].code, shaders[i].size_bytes);
		if(NULL != out)
		{
			out[i] = shaders[i];
			out[i].code = code;
			out[i].entry_point = entry_point;
		}
	}
	return out;
}

/** Reserve size bytes and copy data there (when carving). size 0 -> NULL. */
static void* arena_copy(engine_arena* arena, const void* data, size_t size, size_t alignment)
{
	if(0 == size)
		return NULL;
	void* out = engine_arena_push(arena, size, alignment);
	if(NULL != out)
		memcpy(out, data, size);
	return out;
}

/**
 * Reserve a copy of a validated pipeline layout (push constant ranges, set
 * layouts, bindings of each set) and fill it when carving. Every pointer of
 * the returned description points into the block: the Vulkan layout is built
 * from it after the host freed its arrays. Empty arrays -> NULL.
 */
static abyssal_engine_pipeline_layout_desc arena_pipeline_layout(engine_arena* arena, const abyssal_engine_pipeline_layout_desc* layout)
{
	uint32_t i = 0;
	abyssal_engine_pipeline_layout_desc out = *layout;
	out.push_constant_ranges = (const abyssal_engine_push_constant_range*)arena_copy(arena, layout->push_constant_ranges,
		(size_t)layout->push_constant_range_count * sizeof(abyssal_engine_push_constant_range), _Alignof(abyssal_engine_push_constant_range));
	abyssal_engine_descriptor_set_layout_desc* sets = (abyssal_engine_descriptor_set_layout_desc*)arena_copy(arena, layout->set_layouts,
		(size_t)layout->set_layout_count * sizeof(abyssal_engine_descriptor_set_layout_desc), _Alignof(abyssal_engine_descriptor_set_layout_desc));
	for(i = 0; i < layout->set_layout_count; i++)
	{
		const abyssal_engine_descriptor_binding* bindings = (const abyssal_engine_descriptor_binding*)arena_copy(arena, layout->set_layouts[i].bindings,
			(size_t)layout->set_layouts[i].binding_count * sizeof(abyssal_engine_descriptor_binding), _Alignof(abyssal_engine_descriptor_binding));
		if(NULL != sets)
			sets[i].bindings = bindings;
	}
	out.set_layouts = sets;
	return out;
}

/**
 * Reserve a copy of a validated vertex input (bindings, attributes) and fill
 * it when carving. Both pointers of the returned description point into the
 * block: the pipeline is rebuilt from it after the host freed its arrays.
 * Empty arrays -> NULL.
 */
static abyssal_engine_vertex_input_desc arena_vertex_input(engine_arena* arena, const abyssal_engine_vertex_input_desc* vertex_input)
{
	abyssal_engine_vertex_input_desc out = *vertex_input;
	out.bindings = (const abyssal_engine_vertex_binding_desc*)arena_copy(arena, vertex_input->bindings,
		(size_t)vertex_input->binding_count * sizeof(abyssal_engine_vertex_binding_desc), _Alignof(abyssal_engine_vertex_binding_desc));
	out.attributes = (const abyssal_engine_vertex_attribute_desc*)arena_copy(arena, vertex_input->attributes,
		(size_t)vertex_input->attribute_count * sizeof(abyssal_engine_vertex_attribute_desc), _Alignof(abyssal_engine_vertex_attribute_desc));
	return out;
}

/**
 * Reserve a copy of validated pipeline states (colour blend array) and fill
 * it when carving. The array pointer of the returned description points into
 * the block: the pipeline is rebuilt from it after the host freed its array.
 * Empty array -> NULL.
 */
static abyssal_engine_pipeline_state_desc arena_pipeline_state(engine_arena* arena, const abyssal_engine_pipeline_state_desc* state)
{
	abyssal_engine_pipeline_state_desc out = *state;
	out.color_blend_attachments = (const abyssal_engine_color_blend_attachment_state*)arena_copy(arena, state->color_blend_attachments,
		(size_t)state->color_blend_attachment_count * sizeof(abyssal_engine_color_blend_attachment_state), _Alignof(abyssal_engine_color_blend_attachment_state));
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
	*required = 0;
	if(NULL == config || ABYSSAL_ENGINE_API_VERSION != config->api_version
		|| pending_capacity_of(config) > ENGINE_MAX_PENDING_EVENTS_LIMIT
		|| SHADER_CHECK_OK != shader_set_check(config->shaders, config->shader_count)
		|| PIPELINE_LAYOUT_CHECK_OK != pipeline_layout_desc_check(&(config->pipeline_layout))
		|| VERTEX_INPUT_CHECK_OK != vertex_input_desc_check(&(config->vertex_input))
		|| PIPELINE_STATE_CHECK_OK != pipeline_state_desc_check(&(config->pipeline_state)))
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
	// Shader set copied once: the pipeline is rebuilt from it on every surface/swapchain recreation
	// Jeu de shaders copié une fois : le pipeline est reconstruit à partir de lui à chaque recréation
	abyssal_engine_shader_desc* shaders = arena_shaders(&arena, config->shaders, config->shader_count);
	// Pipeline layout copied once: its Vulkan objects are built from it with the device
	// Pipeline layout copié une fois : ses objets Vulkan sont construits avec le device
	abyssal_engine_pipeline_layout_desc pipeline_layout = arena_pipeline_layout(&arena, &(config->pipeline_layout));
	// Vertex input copied once: the pipeline is rebuilt from it like from the shader set
	// Entrées vertex copiées une fois : le pipeline est reconstruit à partir d'elles
	abyssal_engine_vertex_input_desc vertex_input = arena_vertex_input(&arena, &(config->vertex_input));
	// Pipeline states copied once, like the vertex input / États copiés une fois, comme les entrées vertex
	abyssal_engine_pipeline_state_desc pipeline_state = arena_pipeline_state(&arena, &(config->pipeline_state));

	*required = engine_arena_used(&arena, alignment);
	if(NULL == base || arena.overflow)
		return NULL;

	engine->config = *config;
	engine->config.settings.version = version;
	engine->config.settings.gpu = gpu;
	engine->config.shaders = shaders;
	engine->config.pipeline_layout = pipeline_layout;
	engine->config.vertex_input = vertex_input;
	engine->config.pipeline_state = pipeline_state;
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
	desc.shaders = engine->config.shaders;
	desc.shader_count = engine->config.shader_count;
	desc.pipeline_layout = &(engine->config.pipeline_layout);
	desc.engine_push_stages = pipeline_layout_engine_push_stages(&(engine->config.pipeline_layout));
	desc.vertex_input = &(engine->config.vertex_input);
	desc.pipeline_state = &(engine->config.pipeline_state);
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
