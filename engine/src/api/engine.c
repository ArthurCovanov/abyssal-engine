/**
 * @file    engine.c
 * @brief   Public entry points of libabyssal_engine (api/engine.h).
 *
 * @details Thin layer: argument, liveness and thread checks, then forwards to
 *          the private core (core/engine_core.c), the frame orchestrator
 *          (core/frame/engine_frame.c) and the command encoder
 *          (rendering/cmd/command_encoder.c), which allocate only through
 *          the host allocator (memory/allocator.h). No platform call.
 *          abyssal_engine_frame (engine-driven mode) is written here with
 *          the PUBLIC frame primitives only: the two modes share one
 *          implementation.
 *
 * @par Français
 *          Points d'entrée publics : contrôles d'arguments, d'état et de
 *          thread, puis délégation au cœur privé. abyssal_engine_frame est
 *          écrit ici uniquement avec les primitives publiques.
 *
 * @note    Abyssal Engine
 */

#include <stdint.h>
#include <string.h>

#include "api/engine.h"
#include "audio/audio_spatial.h"
#include "core/engine_abi.h"
#include "core/engine_audio.h"
#include "core/engine_bindings.h"
#include "core/engine_buffers.h"
#include "core/engine_core.h"
#include "core/engine_textures.h"
#include "core/engine_transient.h"
#include "rendering/binding/transient_ring.h"
#include "core/frame/engine_frame.h"

#ifndef ABYSSAL_ENGINE_VERSION
#define ABYSSAL_ENGINE_VERSION "1.0.0"
#endif

_Static_assert(sizeof(abyssal_engine_event) == 32, "abyssal_engine_event must stay 32 bytes");

/** A live engine handle (created, not destroyed). */
static int is_live(const abyssal_engine* engine)
{
	return NULL != engine && ENGINE_MAGIC == engine->magic && ENGINE_STATE_DESTROYED != engine->state;
}

/** Status refusing a call on engine: NULL, destroyed or another thread; RETURN_SUCCESS to proceed. */
static abyssal_engine_status entry_check(const abyssal_engine* engine)
{
	if(NULL == engine)
		return NULL_POINTER_EXCEPTION;
	if(!is_live(engine))
		return ENGINE_STATE_EXCEPTION;
	return engine_check_thread(engine);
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

abyssal_engine_status abyssal_engine_create(const abyssal_engine_host* host,
                                            const abyssal_engine_config* config,
                                            abyssal_engine** out)
{
	if(NULL != out)
		*out = NULL;
	if(NULL == host || NULL == config || NULL == out)
		return NULL_POINTER_EXCEPTION;
	// The layout of the rest of config depends on its version / la disposition dépend de la version
	if(ABYSSAL_ENGINE_API_VERSION != config->api_version)
		return INVALID_PARAMETER_EXCEPTION;
	if(0 != host->vk_instance_extension_count && NULL == host->vk_instance_extensions)
		return INVALID_PARAMETER_EXCEPTION;
	// Transient ring (API v13): known policy, segments within the 32-bit dynamic offsets
	// Anneau transitoire : politique connue, segments compatibles avec les décalages dynamiques 32 bits
	if((uint32_t)config->transient_growth >= (uint32_t)ABYSSAL_TRANSIENT_GROWTH_COUNT || config->transient_ring_bytes > TRANSIENT_RING_MAX_SEGMENT
	   || config->transient_ring_max_bytes > TRANSIENT_RING_MAX_SEGMENT)
		return INVALID_PARAMETER_EXCEPTION;
	// Asset source (API v15): read and release go together / read et release vont ensemble
	if(NULL != config->assets.source.read && NULL == config->assets.source.release)
		return INVALID_PARAMETER_EXCEPTION;
	return engine_core_create(host, config, out);
}

void abyssal_engine_destroy(abyssal_engine* engine)
{
	if(!is_live(engine))
		return;
	// Debug thread check: refusing (leaking) is safer than tearing down under the engine thread
	// Vérification debug : refuser (fuite) vaut mieux que démonter sous le thread engine
	if(RETURN_SUCCESS != engine_check_thread(engine))
	{
		engine->last_error = CREATE_RETURN_INFO(ENGINE_THREAD_EXCEPTION);
		engine_log(engine, ABYSSAL_LOG_ERROR, "abyssal_engine_destroy called from another thread: refused");
		return;
	}
	engine_core_destroy(engine);
}

AbyssalReturnInfo abyssal_engine_last_error(const abyssal_engine* engine)
{
	if(NULL == engine || ENGINE_MAGIC != engine->magic)
		return CREATE_RETURN_INFO(NULL == engine ? NULL_POINTER_EXCEPTION : ENGINE_STATE_EXCEPTION);
	return engine->last_error;
}

abyssal_engine_status abyssal_engine_get_device_lost(const abyssal_engine* engine, uint8_t* lost)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(NULL == lost)
		return NULL_POINTER_EXCEPTION;
	*lost = (uint8_t)(0 != renderer_is_lost(engine->renderer));
	return RETURN_SUCCESS;
}

abyssal_engine_status abyssal_engine_list_gpus(abyssal_engine_gpu* gpus, uint32_t gpu_size, size_t capacity, size_t* count)
{
	if(NULL == count || (NULL == gpus && 0 < capacity))
		return NULL_POINTER_EXCEPTION;
	// Element size negotiated before Vulkan is touched (API v16) / taille d'élément négociée avant Vulkan
	uint32_t gpu_bytes = 0;
	if(0 < capacity)
	{
		gpu_bytes = ENGINE_ABI_OUT_SIZE(abyssal_engine_gpu, gpu_size);
		if(0u == gpu_bytes)
			return INVALID_PARAMETER_EXCEPTION;
	}
	AbyssalReturnInfo info = renderer_list_gpus(gpus, gpu_size, gpu_bytes, capacity, count);
	return info.code;
}

/* ------------------------------------------------------------------ */
/* Graphics pipelines                                                  */
/* ------------------------------------------------------------------ */

abyssal_engine_status abyssal_engine_create_graphics_pipeline(abyssal_engine* engine,
                                                              const abyssal_engine_graphics_pipeline_desc* desc,
                                                              abyssal_engine_graphics_pipeline* out)
{
	if(NULL != out)
		out->id = 0;
	if(NULL == desc || NULL == out)
		return NULL_POINTER_EXCEPTION;
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	// The command buffer being recorded must not see the pool change / pas pendant une frame acquise
	if(!engine_frame_allows_resources(engine))
		return ENGINE_STATE_EXCEPTION;
	// Refusal sequence: rollback, reclaimers, one retry (core/engine_memory_control.h)
	// Séquence de refus : annulation, reclaimers, un nouvel essai
	const uint64_t mark = engine_memory_mark(engine);
	status = engine_core_create_pipeline(engine, desc, out);
	if(engine_memory_try_reclaim(engine, status, mark))
		status = engine_core_create_pipeline(engine, desc, out);
	return engine_memory_finish(engine, status, mark);
}

abyssal_engine_status abyssal_engine_destroy_graphics_pipeline(abyssal_engine* engine,
                                                               abyssal_engine_graphics_pipeline pipeline)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	// Deferred destruction (retire queue): allowed in every frame state, even inside a pass;
	// later commands naming the handle are refused by the encoder
	// Destruction différée : permise dans tout état de frame, même dans une passe
	return engine_core_destroy_pipeline(engine, pipeline);
}

abyssal_engine_status abyssal_engine_graphics_pipeline_status(const abyssal_engine* engine,
                                                              abyssal_engine_graphics_pipeline pipeline)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_core_pipeline_status(engine, pipeline);
}

/* ------------------------------------------------------------------ */
/* Buffers                                                             */
/* ------------------------------------------------------------------ */

abyssal_engine_status abyssal_engine_create_buffer(abyssal_engine* engine, const abyssal_engine_buffer_desc* desc,
                                                   abyssal_engine_buffer* out)
{
	if(NULL != out)
		out->id = 0;
	if(NULL == desc || NULL == out)
		return NULL_POINTER_EXCEPTION;
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	// Same rule as pipelines: never while a frame is acquired / jamais pendant une frame acquise
	if(!engine_frame_allows_resources(engine))
		return ENGINE_STATE_EXCEPTION;
	const uint64_t mark = engine_memory_mark(engine);
	status = engine_core_create_buffer(engine, desc, out);
	if(engine_memory_try_reclaim(engine, status, mark))
		status = engine_core_create_buffer(engine, desc, out);
	return engine_memory_finish(engine, status, mark);
}

abyssal_engine_status abyssal_engine_destroy_buffer(abyssal_engine* engine, abyssal_engine_buffer buffer)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	// The buffers of a mesh asset belong to it (API v15) / les buffers d'un asset lui appartiennent
	if(engine_assets_own_buffer(engine, buffer))
		return ENGINE_STATE_EXCEPTION;
	// Deferred destruction: allowed in every frame state / destruction différée : tout état
	return engine_core_destroy_buffer(engine, buffer);
}

abyssal_engine_status abyssal_engine_update_buffer(abyssal_engine* engine, abyssal_engine_buffer buffer,
                                                   uint64_t offset, const void* data, uint64_t size)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(NULL == data)
		return NULL_POINTER_EXCEPTION;
	// Only a STATIC staging copy can be refused; nothing is queued on failure, so the retry is clean
	// Seule une copie de staging STATIC peut être refusée ; rien n'est mis en file en cas d'échec
	const uint64_t mark = engine_memory_mark(engine);
	status = engine_core_update_buffer(engine, buffer, offset, data, size);
	if(engine_memory_try_reclaim(engine, status, mark))
		status = engine_core_update_buffer(engine, buffer, offset, data, size);
	return engine_memory_finish(engine, status, mark);
}

/* ------------------------------------------------------------------ */
/* Memory policy (API v12)                                             */
/* ------------------------------------------------------------------ */

abyssal_engine_status abyssal_engine_get_memory_stats(const abyssal_engine* engine, abyssal_engine_memory_stats* stats,
                                                      uint32_t stats_size)
{
	abyssal_engine_memory_stats filled;
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(NULL == stats)
		return NULL_POINTER_EXCEPTION;
	// Caller's size checked before any write (API v16) / taille de l'appelant vérifiée avant toute écriture
	const uint32_t bytes = ENGINE_ABI_MEMORY_STATS_SIZE(stats_size);
	if(0u == bytes)
		return INVALID_PARAMETER_EXCEPTION;
	engine_memory_fill_stats(engine, &filled);
	engine_abi_copy_out(stats, &filled, bytes);
	return RETURN_SUCCESS;
}

abyssal_engine_status abyssal_engine_reset_memory_peaks(abyssal_engine* engine)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	// Mission 0011: the live spill is sampled first, so every peak is seeded with its combined current at the cut
	engine_audio_sample_spill(engine);
	memory_reset_peaks(&(engine->memory.accounting));
	engine_audio_reset_spill_peak(engine);
	return RETURN_SUCCESS;
}

abyssal_engine_status abyssal_engine_set_memory_budget(abyssal_engine* engine, abyssal_engine_memory_category category,
                                                       uint64_t bytes)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if((uint32_t)category >= (uint32_t)ABYSSAL_MEMORY_CATEGORY_COUNT)
		return INVALID_PARAMETER_EXCEPTION;
	engine_memory_set_budget(engine, (uint32_t)category, bytes);
	return RETURN_SUCCESS;
}

abyssal_engine_status abyssal_engine_set_memory_total_budget(abyssal_engine* engine, uint64_t bytes)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	engine_memory_set_budget(engine, (uint32_t)ABYSSAL_MEMORY_CATEGORY_COUNT, bytes);
	return RETURN_SUCCESS;
}

abyssal_engine_status abyssal_engine_last_memory_failure(const abyssal_engine* engine, abyssal_engine_memory_failure* failure,
                                                         uint32_t failure_size)
{
	abyssal_engine_memory_failure filled;
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(NULL == failure)
		return NULL_POINTER_EXCEPTION;
	const uint32_t bytes = ENGINE_ABI_OUT_SIZE(abyssal_engine_memory_failure, failure_size);
	if(0u == bytes)
		return INVALID_PARAMETER_EXCEPTION;
	engine_memory_fill_failure(engine, &filled);
	engine_abi_copy_out(failure, &filled, bytes);
	return RETURN_SUCCESS;
}

abyssal_engine_status abyssal_engine_add_memory_reclaimer(abyssal_engine* engine, abyssal_engine_memory_reclaimer reclaimer,
                                                          void* user)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(NULL == reclaimer)
		return NULL_POINTER_EXCEPTION;
	if(ENGINE_FRAME_RECORDING == engine->frame.phase)
		return ENGINE_STATE_EXCEPTION;
	// Its record is HOST memory: refusable like any request, never rescued by the reclaimers
	// Son enregistrement est de la mémoire HOST : refusable, jamais sauvé par les reclaimers
	const uint64_t mark = engine_memory_mark(engine);
	return engine_memory_finish(engine, engine_memory_add_reclaimer(engine, reclaimer, user), mark);
}

abyssal_engine_status abyssal_engine_remove_memory_reclaimer(abyssal_engine* engine,
                                                             abyssal_engine_memory_reclaimer reclaimer, void* user)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(NULL == reclaimer)
		return NULL_POINTER_EXCEPTION;
	return engine_memory_remove_reclaimer(engine, reclaimer, user);
}

abyssal_engine_status abyssal_engine_buffer_status(const abyssal_engine* engine, abyssal_engine_buffer buffer)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_core_buffer_status(engine, buffer);
}

/* ------------------------------------------------------------------ */
/* Frame primitives                                                    */
/* ------------------------------------------------------------------ */

abyssal_engine_status abyssal_engine_handle_events(abyssal_engine* engine,
                                                   const abyssal_engine_event* events,
                                                   uint32_t event_count)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(0 != event_count && NULL == events)
		return NULL_POINTER_EXCEPTION;
	return engine_frame_handle_events(engine, events, event_count);
}

abyssal_engine_status abyssal_engine_frame_begin(abyssal_engine* engine,
                                                 uint64_t now_ns,
                                                 const abyssal_engine_event* events,
                                                 uint32_t event_count,
                                                 abyssal_engine_frame_info* info,
                                                 uint32_t info_size)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(0 != event_count && NULL == events)
		return NULL_POINTER_EXCEPTION;
	// Refused here, before engine_frame_begin changes anything (NULL info = no output, size ignored)
	// Refusée ici, avant toute modification par engine_frame_begin (info NULL = pas de sortie)
	uint32_t info_bytes = 0;
	if(NULL != info)
	{
		info_bytes = ENGINE_ABI_OUT_SIZE(abyssal_engine_frame_info, info_size);
		if(0u == info_bytes)
			return INVALID_PARAMETER_EXCEPTION;
	}
	return engine_frame_begin(engine, now_ns, events, event_count, info, info_bytes);
}

abyssal_engine_status abyssal_engine_frame_acquire(abyssal_engine* engine,
                                                   abyssal_engine_acquired_frame** frame,
                                                   abyssal_engine_frame_skip* skip)
{
	if(NULL != frame)
		*frame = NULL;
	if(NULL != skip)
		*skip = ABYSSAL_FRAME_SKIP_ERROR;
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(NULL == frame || NULL == skip)
		return NULL_POINTER_EXCEPTION;
	return engine_frame_acquire(engine, frame, skip);
}

void abyssal_engine_frame_extent(const abyssal_engine_acquired_frame* frame, uint32_t* width_px, uint32_t* height_px)
{
	const int usable = NULL != frame && frame->live;
	if(NULL != width_px)
		*width_px = usable ? frame->width_px : 0u;
	if(NULL != height_px)
		*height_px = usable ? frame->height_px : 0u;
}

abyssal_engine_status abyssal_engine_pass_begin(abyssal_engine_acquired_frame* frame,
                                                const abyssal_engine_pass_desc* pass,
                                                abyssal_engine_cmd** cmd)
{
	if(NULL != cmd)
		*cmd = NULL;
	if(NULL == frame)
		return NULL_POINTER_EXCEPTION;
	abyssal_engine_status status = entry_check(frame->engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(NULL == cmd)
		return NULL_POINTER_EXCEPTION;
	return engine_frame_pass_begin(frame, pass, cmd);
}

abyssal_engine_status abyssal_engine_pass_end(abyssal_engine_cmd* cmd)
{
	if(NULL == cmd)
		return NULL_POINTER_EXCEPTION;
	abyssal_engine_status status = entry_check(cmd->engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_frame_pass_end(cmd);
}

abyssal_engine_status abyssal_engine_frame_end(abyssal_engine* engine, abyssal_engine_frame_stats* stats, uint32_t stats_size)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	// Refused before the frame is closed: it stays open / refusée avant la fermeture : la frame reste ouverte
	uint32_t stats_bytes = 0;
	if(NULL != stats)
	{
		stats_bytes = ENGINE_ABI_OUT_SIZE(abyssal_engine_frame_stats, stats_size);
		if(0u == stats_bytes)
			return INVALID_PARAMETER_EXCEPTION;
	}
	return engine_frame_end(engine, stats, stats_bytes);
}

/* ------------------------------------------------------------------ */
/* Command encoder                                                     */
/* ------------------------------------------------------------------ */

/** Count the command and tell whether it may run; misuse is routed to the frame. */
static int command_begin(abyssal_engine_cmd* cmd)
{
	if(NULL == cmd || !is_live(cmd->engine))
		return 0;
	if(!cmd->open)
	{
		// Command after pass_end (stale encoder): no effect, reported by frame_end
		// Commande après pass_end : sans effet, signalée par frame_end
		engine_frame_misuse(cmd->engine, ENGINE_STATE_EXCEPTION);
		return 0;
	}
	if(!command_encoder_count(cmd))
		return 0;
	abyssal_engine_status thread = engine_check_thread(cmd->engine);
	if(RETURN_SUCCESS != thread)
	{
		command_encoder_fail(cmd, thread);
		return 0;
	}
	return 1;
}

void abyssal_engine_cmd_bind_pipeline(abyssal_engine_cmd* cmd, abyssal_engine_graphics_pipeline pipeline)
{
	if(command_begin(cmd))
		command_encoder_bind_pipeline(cmd, pipeline);
}

void abyssal_engine_cmd_push_constants(abyssal_engine_cmd* cmd, uint32_t stage_flags,
                                       uint32_t offset, uint32_t size, const void* data)
{
	if(command_begin(cmd))
		command_encoder_push_constants(cmd, stage_flags, offset, size, data);
}

void abyssal_engine_cmd_set_viewport(abyssal_engine_cmd* cmd, float x, float y, float width, float height)
{
	if(command_begin(cmd))
		command_encoder_set_viewport(cmd, x, y, width, height);
}

void abyssal_engine_cmd_set_scissor(abyssal_engine_cmd* cmd, int32_t x, int32_t y, uint32_t width, uint32_t height)
{
	if(command_begin(cmd))
		command_encoder_set_scissor(cmd, x, y, width, height);
}

void abyssal_engine_cmd_draw(abyssal_engine_cmd* cmd, uint32_t vertex_count, uint32_t instance_count,
                             uint32_t first_vertex, uint32_t first_instance)
{
	if(command_begin(cmd))
		command_encoder_draw(cmd, vertex_count, instance_count, first_vertex, first_instance);
}

void abyssal_engine_cmd_bind_vertex_buffers(abyssal_engine_cmd* cmd, uint32_t first_binding, uint32_t count,
                                            const abyssal_engine_buffer* buffers, const uint64_t* offsets)
{
	if(command_begin(cmd))
		command_encoder_bind_vertex_buffers(cmd, first_binding, count, buffers, offsets);
}

void abyssal_engine_cmd_bind_index_buffer(abyssal_engine_cmd* cmd, abyssal_engine_buffer buffer, uint64_t offset,
                                          abyssal_engine_index_type type)
{
	if(command_begin(cmd))
		command_encoder_bind_index_buffer(cmd, buffer, offset, type);
}

void abyssal_engine_cmd_draw_indexed(abyssal_engine_cmd* cmd, uint32_t index_count, uint32_t instance_count,
                                     uint32_t first_index, int32_t vertex_offset, uint32_t first_instance)
{
	if(command_begin(cmd))
		command_encoder_draw_indexed(cmd, index_count, instance_count, first_index, vertex_offset, first_instance);
}

/* ------------------------------------------------------------------ */
/* Engine-driven mode: built on the public primitives ONLY             */
/* ------------------------------------------------------------------ */

abyssal_engine_status abyssal_engine_frame(abyssal_engine* engine,
                                           uint64_t now_ns,
                                           const abyssal_engine_event* events,
                                           uint32_t event_count,
                                           abyssal_engine_frame_stats* stats,
                                           uint32_t stats_size)
{
	abyssal_engine_frame_info info;
	abyssal_engine_acquired_frame* frame = NULL;
	abyssal_engine_frame_skip skip = ABYSSAL_FRAME_SKIP_ERROR;
	uint32_t step = 0;

	// The stats size is checked before a frame is opened (frame_end would refuse it with the frame open)
	// La taille des stats est vérifiée avant d'ouvrir une frame (frame_end la refuserait frame ouverte)
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(0 != event_count && NULL == events)
		return NULL_POINTER_EXCEPTION;
	if(NULL != stats && 0u == ENGINE_ABI_OUT_SIZE(abyssal_engine_frame_stats, stats_size))
		return INVALID_PARAMETER_EXCEPTION;
	status = abyssal_engine_frame_begin(engine, now_ns, events, event_count, &info, (uint32_t)sizeof(info));
	if(RETURN_SUCCESS != status)
		return status; // frame not opened / frame non ouverte
	// The callbacks are the copy of config.app: same calls as an application-driven loop
	// Les callbacks sont la copie de config.app : mêmes appels qu'une boucle pilotée par l'application
	const abyssal_engine_app* app = &(engine->app);
	for(step = 0; step < info.steps && NULL != app->update; step++)
	{
		abyssal_engine_step_info step_info;
		memset(&step_info, 0, sizeof(step_info));
		step_info.index = info.first_step_index + step;
		step_info.step_ns = info.step_ns;
		if(0u == step)
		{
			step_info.inputs = info.inputs;
			step_info.input_count = info.input_count;
		}
		app->update(app->user, engine, &step_info);
	}
	// An acquire error is kept by the frame: frame_end returns it / l'erreur est rendue par frame_end
	(void)abyssal_engine_frame_acquire(engine, &frame, &skip);
	if(ABYSSAL_FRAME_RENDERED == skip && NULL != app->render)
		app->render(app->user, engine, frame, info.alpha);
	return abyssal_engine_frame_end(engine, stats, stats_size);
}

abyssal_engine_status abyssal_engine_step(abyssal_engine* engine,
                                          const abyssal_engine_event* events,
                                          uint32_t event_count)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(0 != event_count && NULL == events)
		return NULL_POINTER_EXCEPTION;
	return engine_frame_step(engine, events, event_count);
}

void abyssal_engine_request_quit(abyssal_engine* engine)
{
	if(RETURN_SUCCESS != entry_check(engine))
		return;
	engine->quit_requested = 1;
}

/* ------------------------------------------------------------------ */
/* Textures, samplers, binding sets, transient ring (API v13)          */
/* ------------------------------------------------------------------ */

/** Creation entry of a resource: NULL checks done by the caller; live engine, thread, frame state. */
static abyssal_engine_status creation_check(abyssal_engine* engine)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	// Never while a frame is acquired (the command buffer being recorded) / jamais pendant une frame acquise
	return engine_frame_allows_resources(engine) ? RETURN_SUCCESS : ENGINE_STATE_EXCEPTION;
}

abyssal_engine_status abyssal_engine_create_texture(abyssal_engine* engine, const abyssal_engine_texture_desc* desc,
                                                    abyssal_engine_texture* out)
{
	if(NULL != out)
		out->id = 0;
	if(NULL == desc || NULL == out)
		return NULL_POINTER_EXCEPTION;
	abyssal_engine_status status = creation_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	const uint64_t mark = engine_memory_mark(engine);
	status = engine_core_create_texture(engine, desc, out);
	if(engine_memory_try_reclaim(engine, status, mark))
		status = engine_core_create_texture(engine, desc, out);
	return engine_memory_finish(engine, status, mark);
}

abyssal_engine_status abyssal_engine_destroy_texture(abyssal_engine* engine, abyssal_engine_texture texture)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	// The texture of an asset belongs to it (API v15) / la texture d'un asset lui appartient
	if(engine_assets_own_texture(engine, texture))
		return ENGINE_STATE_EXCEPTION;
	return engine_core_destroy_texture(engine, texture); // deferred: any frame state / différée : tout état
}

abyssal_engine_status abyssal_engine_update_texture(abyssal_engine* engine, abyssal_engine_texture texture,
                                                    const abyssal_engine_texture_region* region, const void* data)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(NULL == data)
		return NULL_POINTER_EXCEPTION;
	const uint64_t mark = engine_memory_mark(engine);
	status = engine_core_update_texture(engine, texture, region, data);
	if(engine_memory_try_reclaim(engine, status, mark))
		status = engine_core_update_texture(engine, texture, region, data);
	return engine_memory_finish(engine, status, mark);
}

abyssal_engine_status abyssal_engine_texture_status(const abyssal_engine* engine, abyssal_engine_texture texture)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_core_texture_status(engine, texture);
}

abyssal_engine_status abyssal_engine_create_sampler(abyssal_engine* engine, const abyssal_engine_sampler_desc* desc,
                                                    abyssal_engine_sampler* out)
{
	if(NULL != out)
		out->id = 0;
	if(NULL == desc || NULL == out)
		return NULL_POINTER_EXCEPTION;
	abyssal_engine_status status = creation_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	const uint64_t mark = engine_memory_mark(engine);
	status = engine_core_create_sampler(engine, desc, out);
	if(engine_memory_try_reclaim(engine, status, mark))
		status = engine_core_create_sampler(engine, desc, out);
	return engine_memory_finish(engine, status, mark);
}

abyssal_engine_status abyssal_engine_destroy_sampler(abyssal_engine* engine, abyssal_engine_sampler sampler)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_core_destroy_sampler(engine, sampler);
}

abyssal_engine_status abyssal_engine_sampler_status(const abyssal_engine* engine, abyssal_engine_sampler sampler)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_core_sampler_status(engine, sampler);
}

abyssal_engine_status abyssal_engine_create_binding_set(abyssal_engine* engine, const abyssal_engine_binding_set_desc* desc,
                                                        abyssal_engine_binding_set* out)
{
	if(NULL != out)
		out->id = 0;
	if(NULL == desc || NULL == out)
		return NULL_POINTER_EXCEPTION;
	abyssal_engine_status status = creation_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	const uint64_t mark = engine_memory_mark(engine);
	status = engine_core_create_binding_set(engine, desc, out);
	if(engine_memory_try_reclaim(engine, status, mark))
		status = engine_core_create_binding_set(engine, desc, out);
	return engine_memory_finish(engine, status, mark);
}

abyssal_engine_status abyssal_engine_update_binding_set(abyssal_engine* engine, abyssal_engine_binding_set set,
                                                        const abyssal_engine_binding_set_entry* entries, uint32_t entry_count)
{
	abyssal_engine_status status = creation_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	const uint64_t mark = engine_memory_mark(engine);
	status = engine_core_update_binding_set(engine, set, entries, entry_count);
	if(engine_memory_try_reclaim(engine, status, mark))
		status = engine_core_update_binding_set(engine, set, entries, entry_count);
	return engine_memory_finish(engine, status, mark);
}

abyssal_engine_status abyssal_engine_destroy_binding_set(abyssal_engine* engine, abyssal_engine_binding_set set)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_core_destroy_binding_set(engine, set);
}

abyssal_engine_status abyssal_engine_binding_set_status(const abyssal_engine* engine, abyssal_engine_binding_set set)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_core_binding_set_status(engine, set);
}

abyssal_engine_status abyssal_engine_reserve_transient(abyssal_engine* engine, uint64_t bytes_per_segment)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	// IDLE only: the ring segments of frames in flight must not move / IDLE seulement
	if(ENGINE_FRAME_IDLE != engine->frame.phase)
		return ENGINE_STATE_EXCEPTION;
	const uint64_t mark = engine_memory_mark(engine);
	status = engine_core_reserve_transient(engine, bytes_per_segment);
	if(engine_memory_try_reclaim(engine, status, mark))
		status = engine_core_reserve_transient(engine, bytes_per_segment);
	return engine_memory_finish(engine, status, mark);
}

void abyssal_engine_cmd_bind_binding_set(abyssal_engine_cmd* cmd, uint32_t set_index, abyssal_engine_binding_set set,
                                         uint32_t dynamic_offset_count, const uint32_t* dynamic_offsets)
{
	if(command_begin(cmd))
		command_encoder_bind_binding_set(cmd, set_index, set, dynamic_offset_count, dynamic_offsets);
}

void abyssal_engine_cmd_transient_alloc(abyssal_engine_cmd* cmd, uint32_t size, void** data, uint32_t* dynamic_offset)
{
	if(NULL != data)
		*data = NULL;
	if(NULL != dynamic_offset)
		*dynamic_offset = 0;
	if(!command_begin(cmd))
		return;
	if(NULL == data || NULL == dynamic_offset)
	{
		command_encoder_fail(cmd, GRAPHICS_COMMAND_EXCEPTION);
		return;
	}
	command_encoder_transient_alloc(cmd, size, data, dynamic_offset, NULL);
}

void abyssal_engine_cmd_transient_uniform(abyssal_engine_cmd* cmd, uint32_t size, const void* data, uint32_t* dynamic_offset)
{
	void* target = NULL;
	if(NULL != dynamic_offset)
		*dynamic_offset = 0;
	if(!command_begin(cmd))
		return;
	if(NULL == data || NULL == dynamic_offset)
	{
		command_encoder_fail(cmd, GRAPHICS_COMMAND_EXCEPTION);
		return;
	}
	command_encoder_transient_alloc(cmd, size, &target, dynamic_offset, data);
}

/* ------------------------------------------------------------------ */
/* Assets (API v15)                                                    */
/* ------------------------------------------------------------------ */

abyssal_engine_status abyssal_engine_load_asset(abyssal_engine* engine, abyssal_engine_asset_type type, const char* path,
                                                abyssal_engine_asset* out)
{
	if(NULL != out)
		out->id = 0;
	if(NULL == path || NULL == out)
		return NULL_POINTER_EXCEPTION;
	abyssal_engine_status status = creation_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(NULL == engine->assets)
		return ENGINE_STATE_EXCEPTION;
	// One refusal sequence around the whole load (read, decode, create) / une séquence de refus autour du chargement
	const uint64_t mark = engine_memory_mark(engine);
	status = engine_assets_load(engine, type, path, out);
	if(engine_memory_try_reclaim(engine, status, mark))
		status = engine_assets_load(engine, type, path, out);
	status = engine_memory_finish(engine, status, mark);
	if(RETURN_SUCCESS != status)
		engine_assets_count_failure(engine);
	return status;
}

abyssal_engine_status abyssal_engine_retain_asset(abyssal_engine* engine, abyssal_engine_asset asset)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_assets_retain(engine, asset);
}

abyssal_engine_status abyssal_engine_release_asset(abyssal_engine* engine, abyssal_engine_asset asset)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_assets_release(engine, asset);
}

abyssal_engine_status abyssal_engine_asset_texture(const abyssal_engine* engine, abyssal_engine_asset asset,
                                                   abyssal_engine_texture* out)
{
	if(NULL != out)
		out->id = 0;
	if(NULL == out)
		return NULL_POINTER_EXCEPTION;
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_assets_texture(engine, asset, out);
}

abyssal_engine_status abyssal_engine_asset_mesh(const abyssal_engine* engine, abyssal_engine_asset asset,
                                                abyssal_engine_mesh_asset* out, uint32_t out_size)
{
	abyssal_engine_mesh_asset filled;
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(NULL == out)
		return NULL_POINTER_EXCEPTION;
	// A refused call writes nothing; a handle / type error zeroes the accepted prefix (filled is zeroed)
	// Un appel refusé n'écrit rien ; une erreur de poignée / type met le préfixe accepté à zéro
	const uint32_t bytes = ENGINE_ABI_OUT_SIZE(abyssal_engine_mesh_asset, out_size);
	if(0u == bytes)
		return INVALID_PARAMETER_EXCEPTION;
	status = engine_assets_mesh(engine, asset, &filled);
	engine_abi_copy_out(out, &filled, bytes);
	return status;
}

abyssal_engine_status abyssal_engine_asset_audio(const abyssal_engine* engine, abyssal_engine_asset asset,
                                                 abyssal_engine_audio_asset* out, uint32_t out_size)
{
	abyssal_engine_audio_asset filled;
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(NULL == out)
		return NULL_POINTER_EXCEPTION;
	const uint32_t bytes = ENGINE_ABI_OUT_SIZE(abyssal_engine_audio_asset, out_size);
	if(0u == bytes)
		return INVALID_PARAMETER_EXCEPTION;
	status = engine_assets_audio(engine, asset, &filled);
	engine_abi_copy_out(out, &filled, bytes);
	return status;
}

abyssal_engine_status abyssal_engine_asset_bytes(const abyssal_engine* engine, abyssal_engine_asset asset,
                                                 const void** data, uint64_t* size)
{
	if(NULL != data)
		*data = NULL;
	if(NULL != size)
		*size = 0;
	if(NULL == data || NULL == size)
		return NULL_POINTER_EXCEPTION;
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_assets_bytes(engine, asset, data, size);
}

abyssal_engine_status abyssal_engine_get_asset_stats(const abyssal_engine* engine, abyssal_engine_asset_stats* stats,
                                                     uint32_t stats_size)
{
	abyssal_engine_asset_stats filled;
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(NULL == stats)
		return NULL_POINTER_EXCEPTION;
	const uint32_t bytes = ENGINE_ABI_OUT_SIZE(abyssal_engine_asset_stats, stats_size);
	if(0u == bytes)
		return INVALID_PARAMETER_EXCEPTION;
	engine_assets_stats(engine, &filled);
	engine_abi_copy_out(stats, &filled, bytes);
	return RETURN_SUCCESS;
}

abyssal_engine_status abyssal_engine_unload_unused_assets(abyssal_engine* engine, uint32_t* count)
{
	if(NULL != count)
		*count = 0;
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(NULL == engine->assets)
		return ENGINE_STATE_EXCEPTION;
	const uint32_t evicted = engine_assets_unload_unused(engine);
	if(NULL != count)
		*count = evicted;
	return RETURN_SUCCESS;
}

abyssal_engine_status abyssal_engine_set_asset_cache_limit(abyssal_engine* engine, uint64_t bytes)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(NULL == engine->assets)
		return ENGINE_STATE_EXCEPTION;
	engine_assets_set_cache_limit(engine, bytes);
	return RETURN_SUCCESS;
}


/* ------------------------------------------------------------------ */
/* Audio (API v16, additive: Mission 0009)                              */
/* ------------------------------------------------------------------ */

void abyssal_engine_play_desc_init(abyssal_engine_play_desc* desc)
{
	if(NULL == desc)
		return;
	memset(desc, 0, sizeof(*desc));
	desc->volume = 1.0f;
	desc->pan = 0.0f;
	desc->pitch = 1.0f;
}

/** Engine checks of an audio call on an open mixer. */
static abyssal_engine_status audio_check(abyssal_engine* engine)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_audio_is_open(engine) ? RETURN_SUCCESS : ENGINE_STATE_EXCEPTION;
}

abyssal_engine_status abyssal_engine_audio_open(abyssal_engine* engine, const abyssal_engine_audio_desc* desc,
                                                abyssal_engine_audio_stream** stream)
{
	if(NULL != stream)
		*stream = NULL;
	abyssal_engine_status status = creation_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	// One refusal sequence around the allocation (budget, reclaimers) / une séquence de refus autour de l'allocation
	const uint64_t mark = engine_memory_mark(engine);
	status = engine_audio_open(engine, desc, stream);
	if(engine_memory_try_reclaim(engine, status, mark))
		status = engine_audio_open(engine, desc, stream);
	return engine_memory_finish(engine, status, mark);
}

abyssal_engine_status abyssal_engine_audio_open_device(abyssal_engine* engine, const abyssal_engine_audio_desc* desc, uint32_t backend)
{
	abyssal_engine_status status = creation_check(engine);
	if(status != RETURN_SUCCESS) return status;
	const uint64_t mark = engine_memory_mark(engine);
	status = engine_audio_open_device(engine, desc, backend);
	if(engine_memory_try_reclaim(engine,status,mark)) status = engine_audio_open_device(engine,desc,backend);
	return engine_memory_finish(engine,status,mark);
}

abyssal_engine_status abyssal_engine_audio_get_device_info(abyssal_engine* engine, abyssal_engine_audio_device_info* info, uint32_t size)
{
	abyssal_engine_status status = entry_check(engine);
	if(status != RETURN_SUCCESS) return status;
	if(!info) return NULL_POINTER_EXCEPTION;
	const uint32_t bytes = ENGINE_ABI_OUT_SIZE(abyssal_engine_audio_device_info,size);
	if(!bytes) return INVALID_PARAMETER_EXCEPTION;
	abyssal_engine_audio_device_info filled;
	engine_audio_device_info(engine,&filled);
	engine_abi_copy_out(info,&filled,bytes);
	return RETURN_SUCCESS;
}

abyssal_engine_status abyssal_engine_audio_device_suspend(abyssal_engine* engine)
{
	abyssal_engine_status status = creation_check(engine);
	return status != RETURN_SUCCESS ? status : engine_audio_device_running(engine, 0u);
}

abyssal_engine_status abyssal_engine_audio_device_resume(abyssal_engine* engine)
{
	abyssal_engine_status status = creation_check(engine);
	return status != RETURN_SUCCESS ? status : engine_audio_device_running(engine, 1u);
}

abyssal_engine_status abyssal_engine_audio_close(abyssal_engine* engine)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	// Not open is refused, except while a spatial generation is pinned: the close then retries its drain
	if(!engine_audio_is_open(engine) && NULL == engine->audio_pinned)
		return ENGINE_STATE_EXCEPTION;
	return engine_audio_close(engine);
}

abyssal_engine_status abyssal_engine_audio_play(abyssal_engine* engine, abyssal_engine_asset asset,
                                                const abyssal_engine_play_desc* desc, abyssal_engine_voice* voice)
{
	if(NULL != voice)
		voice->id = 0;
	abyssal_engine_status status = audio_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_audio_play(engine, asset, desc, voice);
}

abyssal_engine_status abyssal_engine_audio_stop(abyssal_engine* engine, abyssal_engine_voice voice)
{
	abyssal_engine_status status = audio_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_audio_stop(engine, voice);
}

abyssal_engine_status abyssal_engine_audio_stop_all(abyssal_engine* engine)
{
	abyssal_engine_status status = audio_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	engine_audio_stop_all(engine);
	return RETURN_SUCCESS;
}

abyssal_engine_status abyssal_engine_audio_pause(abyssal_engine* engine, abyssal_engine_voice voice)
{
	abyssal_engine_status status = audio_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_audio_set_paused(engine, voice, 1u);
}

abyssal_engine_status abyssal_engine_audio_resume(abyssal_engine* engine, abyssal_engine_voice voice)
{
	abyssal_engine_status status = audio_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_audio_set_paused(engine, voice, 0u);
}

abyssal_engine_status abyssal_engine_audio_set_volume(abyssal_engine* engine, abyssal_engine_voice voice, float volume)
{
	abyssal_engine_status status = audio_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_audio_set_volume(engine, voice, volume);
}

abyssal_engine_status abyssal_engine_audio_set_pan(abyssal_engine* engine, abyssal_engine_voice voice, float pan)
{
	abyssal_engine_status status = audio_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_audio_set_pan(engine, voice, pan);
}

abyssal_engine_status abyssal_engine_audio_set_pitch(abyssal_engine* engine, abyssal_engine_voice voice, float pitch)
{
	abyssal_engine_status status = audio_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_audio_set_pitch(engine, voice, pitch);
}

abyssal_engine_status abyssal_engine_audio_set_master_volume(abyssal_engine* engine, float volume)
{
	abyssal_engine_status status = audio_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_audio_set_master_volume(engine, volume);
}

abyssal_engine_status abyssal_engine_audio_voice_state(abyssal_engine* engine, abyssal_engine_voice voice,
                                                       abyssal_engine_voice_state* state)
{
	if(NULL != state)
		*state = ABYSSAL_VOICE_STOPPED;
	abyssal_engine_status status = audio_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(NULL == state)
		return NULL_POINTER_EXCEPTION;
	return engine_audio_voice_state(engine, voice, state);
}

abyssal_engine_status abyssal_engine_audio_get_stats(abyssal_engine* engine, abyssal_engine_audio_stats* stats,
                                                     uint32_t stats_size)
{
	abyssal_engine_audio_stats filled;
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(NULL == stats)
		return NULL_POINTER_EXCEPTION;
	const uint32_t bytes = ENGINE_ABI_OUT_SIZE(abyssal_engine_audio_stats, stats_size);
	if(0u == bytes)
		return INVALID_PARAMETER_EXCEPTION;
	engine_audio_stats(engine, &filled);
	engine_abi_copy_out(stats, &filled, bytes);
	return RETURN_SUCCESS;
}

abyssal_engine_status abyssal_engine_audio_get_preset(abyssal_engine* engine, uint32_t level,
                                                        abyssal_engine_audio_settings* out)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(NULL == out)
		return NULL_POINTER_EXCEPTION;
	return engine_audio_get_preset(engine, level, out);
}

abyssal_engine_status abyssal_engine_audio_set_settings(abyssal_engine* engine,
                                                        const abyssal_engine_audio_settings* requested)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(NULL == requested)
		return NULL_POINTER_EXCEPTION;
	return engine_audio_set_settings(engine, requested);
}

abyssal_engine_status abyssal_engine_audio_set_quality(abyssal_engine* engine, uint32_t level)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_audio_set_quality(engine, level);
}

abyssal_engine_status abyssal_engine_audio_get_settings(abyssal_engine* engine,
                                                        abyssal_engine_audio_settings* requested,
                                                        abyssal_engine_audio_settings* effective)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(NULL == requested && NULL == effective)
		return NULL_POINTER_EXCEPTION;
	return engine_audio_get_settings(engine, requested, effective);
}

abyssal_engine_status abyssal_engine_audio_get_quality(abyssal_engine* engine, uint32_t* level)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(NULL == level)
		return NULL_POINTER_EXCEPTION;
	*level = engine_audio_get_quality(engine);
	return RETURN_SUCCESS;
}

abyssal_engine_status abyssal_engine_audio_get_capabilities(abyssal_engine* engine,
                                                            abyssal_engine_audio_capabilities* caps, uint32_t size)
{
	abyssal_engine_status status = entry_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	if(NULL == caps)
		return NULL_POINTER_EXCEPTION;
	const uint32_t bytes = ENGINE_ABI_OUT_SIZE(abyssal_engine_audio_capabilities, size);
	if(0u == bytes)
		return INVALID_PARAMETER_EXCEPTION;
	abyssal_engine_audio_capabilities filled;
	engine_audio_get_capabilities(engine, &filled);
	engine_abi_copy_out(caps, &filled, bytes);
	return RETURN_SUCCESS;
}

void abyssal_engine_audio_pose_init(abyssal_engine_audio_pose* pose)
{
	audio_spatial_pose_init(pose);
}

abyssal_engine_status abyssal_engine_audio_set_listener(abyssal_engine* engine, const abyssal_engine_audio_pose* pose)
{
	abyssal_engine_status status = audio_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_audio_set_listener(engine, pose);
}

abyssal_engine_status abyssal_engine_audio_set_voice_pose(abyssal_engine* engine, abyssal_engine_voice voice,
                                                         const abyssal_engine_audio_pose* pose)
{
	abyssal_engine_status status = audio_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_audio_set_voice_pose(engine, voice, pose);
}

abyssal_engine_status abyssal_engine_play_spatial(abyssal_engine* engine, abyssal_engine_asset asset,
                                                 const abyssal_engine_play_desc* desc,
                                                 const abyssal_engine_audio_pose* pose, abyssal_engine_voice* voice)
{
	if(NULL != voice)
		voice->id = 0;
	abyssal_engine_status status = audio_check(engine);
	if(RETURN_SUCCESS != status)
		return status;
	return engine_audio_play_spatial(engine, asset, desc, pose, voice);
}
