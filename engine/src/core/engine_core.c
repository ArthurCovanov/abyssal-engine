/**
 * @file    engine_core.c
 * @brief   Private engine: central state, event processing, fixed-timestep
 *          frame, surface lifecycle, run-time pipelines.
 *
 * @details abyssal_engine_create makes ONE allocation from the host
 *          allocator for the central state (engine struct with the frame
 *          state and the command encoder, renderer state, pending events,
 *          strings), carved without any Vulkan call, then calls app.init.
 *          Run-time pipelines take a slot of a resource pool and an
 *          exact-size copy, on the creation path. GPU objects are created
 *          when the platform reports ABYSSAL_EV_SURFACE_CREATED and released
 *          on SURFACE_DESTROYED or in destroy. The frame state machine is in
 *          core/frame/engine_frame.c.
 *
 * @par Français
 *          Moteur privé : découpage du bloc, événements, cycle de vie de la
 *          surface, pipelines créés à l'exécution, création et destruction.
 *
 * @note    Abyssal Engine
 */

#include <inttypes.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "core/engine_bindings.h"
#include "core/engine_buffers.h"
#include "core/engine_core.h"
#include "core/engine_textures.h"
#include "core/engine_transient.h"
#include "core/frame/engine_frame.h"
#include "memory/arena.h"
#include "rendering/description/pass_description.h"

/** Upper bound of config.max_pending_events (keeps the central state size sane). */
#define ENGINE_MAX_PENDING_EVENTS_LIMIT 65536u

/* ------------------------------------------------------------------ */
/* Helpers                                                             */
/* ------------------------------------------------------------------ */

/**
 * Nombre maximal d'événements d'entrée gardés en attente pour le prochain pas
 * de simulation.
 * / Maximum number of input events kept pending for the next simulation step.
 *
 * @param config  Configuration du moteur (champ max_pending_events).
 * @return  La capacité effective : la valeur de config si non nulle, sinon
 *          ENGINE_DEFAULT_MAX_PENDING_EVENTS.
 * / @param config  Engine config (field max_pending_events).
 * @return  The effective capacity: config value when non-zero, else
 *          ENGINE_DEFAULT_MAX_PENDING_EVENTS.
 */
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
	// A host allocation the CONTROLLED policy refused is a budget refusal, not an allocator failure;
	// engine_memory_finish logs it once when it is final (no ERROR line for a rescued attempt)
	// Une allocation refusée par la politique est un refus de budget, journalisé une fois quand il est final
	if((MEMORY_ALLOCATION_EXCEPTION == info.code || MEMORY_BUDGET_EXCEEDED_EXCEPTION == info.code)
	   && engine_memory_refused_since(engine, engine->memory_mark))
	{
		info.code = MEMORY_BUDGET_EXCEEDED_EXCEPTION;
		info.message = abyssalReturnCodeToString(MEMORY_BUDGET_EXCEEDED_EXCEPTION);
		engine->last_error = info;
		return info.code;
	}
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
		|| pending_capacity_of(config) > ENGINE_MAX_PENDING_EVENTS_LIMIT)
		return NULL;

	// The SAME sequence measures (base NULL) and carves: sizes cannot diverge
	// La MÊME séquence mesure (base NULL) et découpe : les tailles ne peuvent diverger
	engine_arena_init(&arena, base, size);
	abyssal_engine* engine = (abyssal_engine*)engine_arena_push(&arena, sizeof(struct abyssal_engine), alignment);
	renderer* r = (renderer*)engine_arena_push(&arena, renderer_state_size(), alignment);
	abyssal_engine_event* pending = (abyssal_engine_event*)engine_arena_push(&arena, (size_t)pending_capacity_of(config) * sizeof(abyssal_engine_event), alignment);
	char* version = engine_arena_string(&arena, config->settings.version);
	char* gpu = engine_arena_string(&arena, config->settings.gpu);

	*required = engine_arena_used(&arena, alignment);
	if(NULL == base || arena.overflow)
		return NULL;

	engine->config = *config;
	engine->config.settings.version = version;
	engine->config.settings.gpu = gpu;
	engine->config.app = NULL; // copied by value into engine->app / copié par valeur
	engine->renderer = r;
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
	engine_memory_free_infra(&memory, MEMORY_CATEGORY_HOST, engine, size, ENGINE_MEMORY_DEFAULT_ALIGNMENT);
}

_Static_assert(FRAME_SERIAL_SLOTS == RENDERER_FRAMES_IN_FLIGHT, "one serial per frame slot");

/** Backend part of pipeline slot index. */
static renderer_pipeline* pipeline_backend(const abyssal_engine* engine, uint32_t slot)
{
	return (renderer_pipeline*)pipeline_store_backend(&(engine->pipelines), slot);
}

/** Final release of a destroyed pipeline: Vulkan objects, copy, slot (never allocates). */
static void release_destroyed_pipeline(abyssal_engine* engine, uint32_t slot)
{
	renderer_release_pipeline(engine->renderer, pipeline_backend(engine, slot));
	// Its set layouts after the pipeline layout built from them / ses layouts de sets après le pipeline layout
	engine_bindings_release_pipeline_layouts(engine, pipeline_store_entry(&(engine->pipelines), slot));
	pipeline_store_reclaim(&(engine->pipelines), slot);
}

/** Retire queue handler of RETIRE_KIND_GRAPHICS_PIPELINE. */
static void retire_pipeline(void* context, retire_link* link)
{
	release_destroyed_pipeline((abyssal_engine*)context, pipeline_store_entry_of_link(link)->slot);
}

uint32_t engine_retire_collect(abyssal_engine* engine, uint32_t limit)
{
	return retire_queue_collect(&(engine->retire), engine->serials.completed, limit);
}

uint32_t engine_retire_after_idle(abyssal_engine* engine)
{
	const uint64_t idle = renderer_idle_count(engine->renderer);
	if(idle == engine->idle_seen)
		return 0;
	engine->idle_seen = idle;
	// The whole device was waited: every submit is complete / tout ce qui a été soumis est terminé
	frame_serial_device_idle(&(engine->serials));
	return engine_retire_collect(engine, RETIRE_QUEUE_UNBOUNDED);
}

/** Fill a carved engine: tunables, timing, app copy, thread, renderer setup, encoder. */
static abyssal_engine_status engine_core_init(abyssal_engine* engine, const abyssal_engine_host* host)
{
	engine->magic = ENGINE_MAGIC;
	engine->state = ENGINE_STATE_READY;
	engine->host = *host;
	engine->last_error = CREATE_RETURN_INFO(RETURN_SUCCESS);
	engine_tuning_defaults(&(engine->tuning));
	abyssal_engine_audio_settings off_preset;
	audio_quality_get_preset(ABYSSAL_AUDIO_QUALITY_OFF, &(engine->tuning), &off_preset);
	engine->requested_audio_settings = off_preset;
	engine->effective_audio_settings = off_preset;
	engine->audio_reasons = 0;
	memset(&(engine->steam), 0, sizeof(engine->steam));
	// The pool allocates nothing until the first created pipeline / rien n'est alloué avant le premier pipeline
	pipeline_store_init(&(engine->pipelines), &(engine->memory), renderer_pipeline_size(), engine->tuning.pool_chunk_slots);
	frame_serial_init(&(engine->serials));
	retire_queue_init(&(engine->retire), engine);
	retire_queue_set_handler(&(engine->retire), RETIRE_KIND_GRAPHICS_PIPELINE, retire_pipeline);
	engine_buffers_init(engine);
	engine_textures_init(engine);
	engine_bindings_init(engine);
	engine_transient_init(engine);

	// Resolve the tunables once / résolution unique des réglages
	if(0 == engine->config.sim_step_ns)
		engine->config.sim_step_ns = ENGINE_DEFAULT_STEP_NS;
	if(0 == engine->config.max_steps_per_frame)
		engine->config.max_steps_per_frame = ENGINE_DEFAULT_MAX_STEPS;
	if(0 == engine->config.max_pending_events)
		engine->config.max_pending_events = ENGINE_DEFAULT_MAX_PENDING_EVENTS;

	engine_timing_init(&(engine->timing), engine->config.sim_step_ns, engine->config.max_steps_per_frame);
	engine->frame.phase = ENGINE_FRAME_IDLE;
	command_resources resources;
	resources.pipelines = &(engine->pipelines);
	resources.buffers = &(engine->buffers);
	resources.textures = &(engine->textures);
	resources.samplers = &(engine->samplers);
	resources.binding_sets = &(engine->binding_sets);
	resources.destroy_epoch = &(engine->destroy_epoch);
	resources.caps = &(engine->caps);
	resources.ring = &(engine->transient.view);
	command_encoder_init(&(engine->encoder), engine, engine->renderer, &resources);
	// The calling thread is the engine thread (checked in debug only) / le thread appelant est le thread engine
	engine->check_thread = (uint8_t)(0 != engine->config.settings.debug && NULL != host->thread_id);
	if(engine->check_thread)
		engine->thread_id = host->thread_id(host->user);

	renderer_desc desc;
	memset(&desc, 0, sizeof(desc));
	desc.host = &(engine->host);
	desc.memory = &(engine->memory);
	desc.tuning = &(engine->tuning);
	desc.debug = engine->config.settings.debug;
	desc.gpu_selection.hasId = engine->config.settings.has_gpu_id;
	desc.gpu_selection.vendorID = engine->config.settings.gpu_vendor_id;
	desc.gpu_selection.deviceID = engine->config.settings.gpu_device_id;
	desc.gpu_selection.instance = (uint32_t)engine->config.settings.gpu_instance;
	desc.gpu_selection.name = engine->config.settings.gpu;
	renderer_setup(engine->renderer, &desc);
	return RETURN_SUCCESS;
}

/** Every pipeline still alive: reported as a leak, then destroyed. */
static void destroy_live_pipelines(abyssal_engine* engine)
{
	const uint32_t slot_count = resource_pool_slot_count(&(engine->pipelines.pool));
	uint32_t i = 0;
	for(i = 0; i < slot_count; i++)
	{
		if(!resource_pool_is_live(&(engine->pipelines.pool), i))
			continue;
		engine_log(engine, ABYSSAL_LOG_WARNING, "graphics pipeline 0x%016" PRIx64 " still alive at destroy: destroyed (leak)",
		           pipeline_store_handle(&(engine->pipelines), i).id);
		// The device is idle (engine_core_release) / le device est inactif
		renderer_unregister_pipeline(engine->renderer, pipeline_backend(engine, i));
		renderer_release_pipeline(engine->renderer, pipeline_backend(engine, i));
		engine_bindings_release_pipeline_layouts(engine, pipeline_store_entry(&(engine->pipelines), i));
		pipeline_store_remove(&(engine->pipelines), i);
	}
}

/** Teardown shared by destroy and a failed create (no app.shutdown here). */
static void engine_core_release(abyssal_engine* engine)
{
	// Audio before the assets: its voices hold asset references (the host stopped its renderer)
	// L'audio avant les assets : ses voix tiennent des références d'assets (le rendu hôte est arrêté)
	(void)engine_audio_close(engine); // a quarantined device is logged by engine_audio_close; retries a pinned drain
	if(NULL != engine->audio_pinned)
	{
		// Still undrained: the generation is abandoned, never freed under an admitted call (like a quarantined
		// device): arena, mixer block and library are kept (reported as live AUDIO memory below) and the process
		// slot stays busy, so a later spatial open in this process gets SPATIAL_CONTEXT_BUSY.
		// Toujours pas vidée : génération abandonnée (arène, bloc, bibliothèque conservés, emplacement occupé)
		engine_log(engine, ABYSSAL_LOG_WARNING,
		           "audio: the spatial generation did not drain at destroy; abandoned (arena, mixer block and library "
		           "kept, Steam Audio slot busy for the rest of the process)");
	}
	audio_steam_unload(&(engine->steam)); // kept while a spatial generation is pinned
	// Assets first: referenced ones are listed, their resources destroyed (deferred) like the application's
	// Les assets d'abord : ceux encore référencés sont listés, leurs ressources détruites (différé)
	engine_assets_destroy(engine);
	// A.4 teardown: full GPU wait, whole retire queue, then the leaks
	// Démontage A.4 : attente complète du GPU, toute la file de retrait, puis les fuites
	renderer_wait_idle(engine->renderer);
	engine->idle_seen = renderer_idle_count(engine->renderer);
	frame_serial_device_idle(&(engine->serials));
	(void)retire_queue_flush(&(engine->retire));
	destroy_live_pipelines(engine);
	// Binding sets (descriptor sets, pools, set layouts), then textures / samplers, the ring and the
	// buffers before the device: their memory goes back to the GPU allocator first
	// Binding sets, textures / samplers, l'anneau et les buffers avant le device
	engine_bindings_teardown(engine);
	engine_textures_teardown(engine);
	engine_transient_teardown(engine);
	engine_buffers_teardown(engine);
	renderer_shutdown(engine->renderer);
	pipeline_store_destroy(&(engine->pipelines));
	engine_memory_release_reclaimers(engine);
	engine->state = ENGINE_STATE_DESTROYED;

	// A.4 step 7: everything but the central state is released by now (WARNING per category otherwise)
	// Étape 7 de A.4 : seul l'état central reste compté
	(void)engine_memory_check_teardown(engine);
	engine_memory_report_overruns(engine);
	release_state(engine);
}

abyssal_engine_status engine_core_create(const abyssal_engine_host* host, const abyssal_engine_config* config, abyssal_engine** out)
{
	engine_memory memory;
	size_t required = 0;
	abyssal_engine_status status = engine_memory_init(&memory, &(config->allocator));
	if(RETURN_SUCCESS != status)
		return status;
	if(RETURN_SUCCESS != (status = engine_memory_check_config(&(config->memory))))
		return status;
	// The budgets apply from the first byte: the central state is infrastructure (forced, counted)
	// Les budgets s'appliquent dès le premier octet : l'état central est de l'infrastructure (forcé, compté)
	engine_memory_apply_config(&memory, &(config->memory));
	(void)engine_memory_carve(config, NULL, 0, &required);
	if(0 == required)
		return INVALID_PARAMETER_EXCEPTION;
	void* state = engine_memory_alloc_infra(&memory, MEMORY_CATEGORY_HOST, required, ENGINE_MEMORY_DEFAULT_ALIGNMENT,
	                                        ENGINE_INFRA_CORE_STATE);
	if(NULL == state)
		return MEMORY_ALLOCATION_EXCEPTION;
	abyssal_engine* engine = engine_memory_carve(config, state, required, &required);
	// The accounting already counts the central state / la comptabilité compte déjà l'état central
	engine->memory = memory;
	engine->state_size = required;
	engine->memory_mark = memory_failure_sequence(&(engine->memory.accounting));
	status = engine_core_init(engine, host);
	if(RETURN_SUCCESS != status)
	{
		renderer_shutdown(engine->renderer);
		release_state(engine);
		return status;
	}
	// The transient ring is reserved like any resource: refusable (A.3) / réservé comme toute ressource
	if(RETURN_SUCCESS != (status = engine_transient_reserve_initial(engine)))
	{
		engine_core_release(engine);
		return status;
	}
	// The asset layer sits above the resource lifecycle (S8) / la couche assets est au-dessus du cycle de vie
	if(NULL != config->assets.source.read && RETURN_SUCCESS != (status = engine_assets_create(engine)))
	{
		engine_core_release(engine);
		return status;
	}
	// The application creates its resources once the instance is complete
	// L'application crée ses ressources une fois l'instance complète
	if(NULL != config->app)
		engine->app = *(config->app);
	if(NULL != engine->app.init)
	{
		status = engine->app.init(engine->app.user, engine);
		if(RETURN_SUCCESS != status)
		{
			engine_log(engine, ABYSSAL_LOG_ERROR, "application init failed: %s", abyssalReturnCodeToString(status));
			engine_core_release(engine);
			return status;
		}
	}
	engine->app_initialized = 1;
	// A central state above a tight budget is reported once / un état central au-dessus du budget est signalé
	engine_memory_report_overruns(engine);
	*out = engine;
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_check_thread(const abyssal_engine* engine)
{
	if(!engine->check_thread)
		return RETURN_SUCCESS;
	return (engine->host.thread_id(engine->host.user) == engine->thread_id) ? RETURN_SUCCESS : ENGINE_THREAD_EXCEPTION;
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
                                            uint8_t* surface_changed,
                                            uint32_t* events_dropped)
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
			*surface_changed = 1;
			status = on_surface_created(engine, engine->drawable_width, engine->drawable_height);
			// Resources created before the device get their GPU part now (binding sets last: they name the
			// others and the ring) / partie GPU des ressources créées avant (binding sets en dernier)
			engine_buffers_materialize_pending(engine);
			engine_textures_materialize_pending(engine);
			engine_textures_follow_swapchain(engine); // swapchain-sized targets: before the binding sets naming them
			engine_transient_materialize(engine);
			engine_bindings_materialize_pending(engine);
			break;
		case ABYSSAL_EV_SURFACE_RESIZED:
			engine->drawable_width = event->data.surface.width_px;
			engine->drawable_height = event->data.surface.height_px;
			*surface_changed = 1;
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
			*surface_changed = 1;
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
					(*events_dropped)++;
			}
			// ABYSSAL_EV_NONE and unknown types are ignored / ignorés
			break;
		}
		if(RETURN_SUCCESS == first_error && RETURN_SUCCESS != status)
			first_error = status;
	}
	// Surface events may have waited for the device / les événements de surface ont pu attendre le device
	(void)engine_retire_after_idle(engine);
	// A resize recreated the swapchain: swapchain-sized targets follow / les cibles suivent la swapchain
	engine_textures_follow_swapchain(engine);
	// A swapchain (infrastructure) may have started an overrun episode / une swapchain a pu dépasser
	engine_memory_report_overruns(engine);
	return first_error;
}

void engine_core_destroy(abyssal_engine* engine)
{
	// The application destroys its resources first / l'application détruit ses ressources d'abord
	if(engine->app_initialized && NULL != engine->app.shutdown)
	{
		// Its destroy calls must see no open frame / ses destroy ne doivent voir aucune frame ouverte
		engine_frame_abandon(engine);
		engine->app.shutdown(engine->app.user, engine);
	}
	engine->app_initialized = 0;
	engine_frame_abandon(engine);
	engine_core_release(engine);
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
	pipeline_entry* entry = pipeline_store_entry(&(engine->pipelines), slot);
	// Targets it can draw into, compared with the pass at cmd_bind_pipeline (API v14) / cibles comparées au bind
	entry->signature = pass_signature_of_pipeline(&(entry->desc.attachments));
	// One shared set layout per distinct content (API v13) / un layout de set partagé par contenu distinct
	if(RETURN_SUCCESS != (status = engine_bindings_acquire_pipeline_layouts(engine, entry)))
	{
		pipeline_store_rollback(&(engine->pipelines), slot);
		return engine_fail(engine, CREATE_RETURN_INFO(status));
	}
	renderer_set_layout* set_layouts[ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS];
	uint32_t s = 0;
	for(s = 0; s < ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS; s++)
		set_layouts[s] = (NULL != entry->set_layouts[s]) ? set_layout_cache_backend(&(engine->set_layouts), entry->set_layouts[s]) : NULL;
	const abyssal_engine_graphics_pipeline handle = pipeline_store_handle(&(engine->pipelines), slot);
	AbyssalReturnInfo info = renderer_add_pipeline(engine->renderer, pipeline_backend(engine, slot), &(entry->desc), handle.id, set_layouts);
	if(RETURN_SUCCESS != info.code)
	{
		// No handle was returned: layouts, copy released, slot freed without spending a generation
		// Aucune poignée rendue : layouts, copie libérés, emplacement libéré sans consommer de génération
		engine_bindings_release_pipeline_layouts(engine, entry);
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
	// Handle stale at once; Vulkan objects, copy and slot wait until the GPU finished the
	// frames that may use them (A.4): no device wait, no allocation (intrusive link)
	// Poignée invalide tout de suite ; objets Vulkan, copie et emplacement attendent la fin GPU
	pipeline_entry* entry = pipeline_store_entry(&(engine->pipelines), slot);
	command_encoder_forget_pipeline(&(engine->encoder), pipeline_backend(engine, slot));
	renderer_unregister_pipeline(engine->renderer, pipeline_backend(engine, slot));
	pipeline_store_defer(&(engine->pipelines), slot);
	if(engine->retire_immediately)
		release_destroyed_pipeline(engine, slot);
	else
		retire_queue_push_counted(&(engine->retire), &(entry->retire), RETIRE_KIND_GRAPHICS_PIPELINE,
		                          frame_serial_destroy_serial(&(engine->serials)), MEMORY_CATEGORY_HOST, (uint64_t)entry->copy_size);
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_core_pipeline_status(const abyssal_engine* engine, abyssal_engine_graphics_pipeline pipeline)
{
	uint32_t slot = 0;
	if(!pipeline_store_find(&(engine->pipelines), pipeline, &slot))
		return GRAPHICS_PIPELINE_HANDLE_EXCEPTION;
	return renderer_pipeline_status((const renderer_pipeline*)pipeline_store_backend(&(engine->pipelines), slot));
}
