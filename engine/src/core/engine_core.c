/**
 * @file    engine_core.c
 * @brief   Private engine: memory block layout, surface lifecycle, frame.
 *
 * @details abyssal_engine_create carves the host block (engine struct,
 *          renderer state, strings) without allocating and without any
 *          Vulkan call. GPU objects are created when the platform reports
 *          ABYSSAL_EV_SURFACE_CREATED and released on SURFACE_DESTROYED or in
 *          destroy. abyssal_engine_frame = process events -> render once.
 *
 * @par Français
 *          Moteur privé : découpage du bloc mémoire, cycle de vie de la
 *          surface, frame. Aucune allocation ni appel Vulkan à la création ;
 *          les objets GPU suivent les événements de surface.
 *
 * @note    Abyssal Engine
 */

#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "core/engine_core.h"

/** Default resources directory. / Répertoire de ressources par défaut. */
#define ENGINE_DEFAULT_RESOURCES_DIR "res"
#define ENGINE_SHADERS_LEAF          "/shaders"

/* ------------------------------------------------------------------ */
/* Helpers                                                             */
/* ------------------------------------------------------------------ */

static size_t align_up(size_t value, size_t alignment)
{
	return (value + alignment - 1) & ~(alignment - 1);
}

static size_t string_bytes(const char* s)
{
	return (NULL != s) ? strlen(s) + 1 : 0;
}

static const char* resources_dir_of(const abyssal_engine_config* config)
{
	return (NULL != config->resources_dir && '\0' != config->resources_dir[0]) ? config->resources_dir : ENGINE_DEFAULT_RESOURCES_DIR;
}

/** Copy s at *cursor (if not NULL), advance the cursor. */
static char* copy_string(char** cursor, const char* s)
{
	if(NULL == s)
		return NULL;
	size_t n = strlen(s) + 1;
	char* out = *cursor;
	memcpy(out, s, n);
	*cursor += n;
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
/* Memory layout                                                       */
/* ------------------------------------------------------------------ */

int engine_memory_layout_compute(const abyssal_engine_config* config, engine_memory_layout* layout)
{
	memset(layout, 0, sizeof(*layout));
	if(NULL == config || ABYSSAL_ENGINE_API_VERSION != config->api_version)
		return -1;

	const size_t alignment = _Alignof(max_align_t);
	size_t offset = 0;

	layout->alignment = alignment;
	layout->engine_offset = offset;
	offset = align_up(offset + sizeof(struct abyssal_engine), alignment);
	layout->renderer_offset = offset;
	offset = align_up(offset + renderer_state_size(), alignment);

	layout->strings_offset = offset;
	layout->strings_size = string_bytes(config->settings.version)
		+ string_bytes(config->settings.gpu)
		+ strlen(resources_dir_of(config)) + 1                         /* resources_dir */
		+ strlen(resources_dir_of(config)) + sizeof(ENGINE_SHADERS_LEAF); /* <resources_dir>/shaders */
	offset = align_up(offset + layout->strings_size, alignment);

	layout->total = offset;
	return 0;
}

/* ------------------------------------------------------------------ */
/* Lifecycle                                                           */
/* ------------------------------------------------------------------ */

abyssal_engine* engine_core_create(const abyssal_engine_host* host, const abyssal_engine_config* config,
                                   void* base, const engine_memory_layout* layout)
{
	unsigned char* block = (unsigned char*)base;
	memset(block, 0, layout->total);

	abyssal_engine* engine = (abyssal_engine*)(block + layout->engine_offset);
	engine->magic = ENGINE_MAGIC;
	engine->state = ENGINE_STATE_READY;
	engine->host = *host;
	engine->config = *config;
	engine->last_error = CREATE_RETURN_INFO(RETURN_SUCCESS);

	// Strings: the engine never keeps a pointer into host memory
	// Chaînes : le moteur ne garde aucun pointeur vers la mémoire de l'hôte
	char* cursor = (char*)(block + layout->strings_offset);
	engine->config.settings.version = copy_string(&cursor, config->settings.version);
	engine->config.settings.gpu = copy_string(&cursor, config->settings.gpu);
	engine->config.resources_dir = copy_string(&cursor, resources_dir_of(config));
	char* shaders_dir = cursor;
	cursor += sprintf(shaders_dir, "%s%s", engine->config.resources_dir, ENGINE_SHADERS_LEAF) + 1;

	renderer_desc desc;
	memset(&desc, 0, sizeof(desc));
	desc.host = &(engine->host);
	desc.debug = engine->config.settings.debug;
	desc.shaders_dir = shaders_dir;
	desc.gpu_selection.hasId = engine->config.settings.has_gpu_id;
	desc.gpu_selection.vendorID = engine->config.settings.gpu_vendor_id;
	desc.gpu_selection.deviceID = engine->config.settings.gpu_device_id;
	desc.gpu_selection.instance = (uint32_t)engine->config.settings.gpu_instance;
	desc.gpu_selection.name = engine->config.settings.gpu;

	engine->renderer = (renderer*)(block + layout->renderer_offset);
	renderer_setup(engine->renderer, &desc);
	return engine;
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
			if(renderer_has_surface(engine->renderer))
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
			// Input events: simulation arrives in B3 / entrées : simulation en B3
			break;
		}
		if(RETURN_SUCCESS == first_error && RETURN_SUCCESS != status)
			first_error = status;
	}
	return first_error;
}

abyssal_engine_status engine_core_render(abyssal_engine* engine,
                                         const abyssal_engine_render_extract* previous,
                                         const abyssal_engine_render_extract* current,
                                         float alpha, abyssal_engine_frame_stats* stats)
{
	renderer_frame_result result = { 0, 0 };
	if(!renderer_has_surface(engine->renderer) || 0 == engine->drawable_width || 0 == engine->drawable_height)
		return RETURN_SUCCESS; // headless / minimized: no-op
	AbyssalReturnInfo info = renderer_render(engine->renderer, previous, current, alpha, &result);
	if(RETURN_SUCCESS != info.code)
		return engine_fail(engine, info);
	if(NULL != stats)
	{
		stats->rendered = result.rendered;
		if(result.swapchain_recreated)
			stats->surface_changed = 1;
	}
	if(result.rendered && NULL != engine->host.present)
		engine->host.present(engine->host.user);
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_core_frame(abyssal_engine* engine, uint64_t now_ns,
                                        const abyssal_engine_event* events, uint32_t event_count,
                                        abyssal_engine_frame_stats* stats)
{
	(void)now_ns; // fixed timestep in B3
	stats->frame_index = engine->frame_index++;
	stats->events_received = event_count;

	abyssal_engine_status status = engine_process_events(engine, events, event_count, stats);
	abyssal_engine_status render_status = engine_core_render(engine, NULL, NULL, 0.0f, stats);
	if(RETURN_SUCCESS == status)
		status = render_status;

	stats->has_surface = (uint8_t)renderer_has_surface(engine->renderer);
	stats->quit_requested = engine->quit_requested;
	return status;
}

void engine_core_destroy(abyssal_engine* engine)
{
	renderer_shutdown(engine->renderer);
	engine->state = ENGINE_STATE_DESTROYED;
	engine->magic = 0;
}
