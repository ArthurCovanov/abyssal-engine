/**
 * @file    engine_frame.c
 * @brief   Frame orchestrator: frame primitives state machine, fixed-timestep
 *          scheduler, skipped frames, default pass (see engine_frame.h).
 *
 * @par Français
 *          Orchestrateur de frame : machine d'état des primitives,
 *          ordonnanceur à pas fixe, frames ignorées, passe par défaut.
 *
 * @note    Abyssal Engine
 */

#include <inttypes.h>
#include <stddef.h>
#include <string.h>

#include "core/engine_abi.h"
#include "core/engine_buffers.h"
#include "core/engine_memory_control.h"
#include "core/engine_textures.h"
#include "core/engine_transient.h"
#include "core/frame/engine_frame.h"
#include "rendering/description/pass_description.h"

/** Clear value of the default pass (NULL pass description): opaque black. */
static const float k_default_clear[4] = { 0.0f, 0.0f, 0.0f, 1.0f };

/** Keep status as the first error of the open frame (and the last error). */
static void frame_record(abyssal_engine* engine, abyssal_engine_status status)
{
	if(RETURN_SUCCESS == status)
		return;
	engine->last_error = CREATE_RETURN_INFO(status);
	if(RETURN_SUCCESS == engine->frame.error)
		engine->frame.error = status;
}

/** Refuse a call: recorded in the open frame (frame_end returns it), returned. */
static abyssal_engine_status frame_refuse(abyssal_engine* engine, abyssal_engine_status status)
{
	if(ENGINE_FRAME_IDLE != engine->frame.phase)
		frame_record(engine, status);
	else
		engine->last_error = CREATE_RETURN_INFO(status);
	return status;
}

void engine_frame_misuse(abyssal_engine* engine, abyssal_engine_status status)
{
	(void)frame_refuse(engine, status);
}

int engine_frame_allows_resources(const abyssal_engine* engine)
{
	return ENGINE_FRAME_IDLE == engine->frame.phase || ENGINE_FRAME_UPDATING == engine->frame.phase;
}

/** Resolve one named target (texture handle, or { 0 } = the acquired swapchain image) for the pure checks. */
static void resolve_target(const abyssal_engine* engine, abyssal_engine_texture handle, pass_target_info* info, const texture_entry** entry)
{
	const engine_frame* frame = &(engine->frame);
	uint32_t slot = 0;
	memset(info, 0, sizeof(*info));
	*entry = NULL;
	info->id = handle.id;
	if(0u == handle.id)
	{
		info->swapchain = 1;
		info->found = 1;
		info->ready = 1;
		info->format = ABYSSAL_FORMAT_SWAPCHAIN;
		info->width = frame->acquired.width_px;
		info->height = frame->acquired.height_px;
		return;
	}
	if(!texture_store_find(&(engine->textures), handle, &slot))
		return;
	*entry = texture_store_entry(&(engine->textures), slot);
	info->found = 1;
	info->ready = (uint8_t)(DEVICE_OBJECT_READY == (*entry)->state);
	info->unready_status = (DEVICE_OBJECT_FAILED == (*entry)->state) ? (*entry)->failure : RETURN_SUCCESS;
	info->format = (*entry)->desc.format;
	info->usage = (*entry)->desc.usage;
	info->width = (*entry)->desc.width;
	info->height = (*entry)->desc.height;
}

/** One renderer target from a description target (backend NULL = the swapchain image). */
static void renderer_target(renderer_pass_target* out, renderer_texture* backend, abyssal_engine_load_op load,
                            abyssal_engine_store_op store)
{
	memset(out, 0, sizeof(*out));
	out->texture = backend;
	out->load = load;
	out->store = store;
}

/**
 * Begin a pass on the targets of pass (API v14): pure checks, handle resolution, renderer pass on render
 * targets and / or the swapchain image (or the swapchain pass for the default shape); *encoder_pass gets
 * the signature and the render target textures. Nothing recorded on error.
 */
static abyssal_engine_status begin_targets(abyssal_engine* engine, const abyssal_engine_pass_desc* pass, command_pass* encoder_pass,
                                           int* uses_swapchain)
{
	pass_target_info infos[PASS_MAX_TARGETS];
	const texture_entry* entries[PASS_MAX_TARGETS];
	renderer_pass_targets targets;
	uint32_t i = 0;
	memset(encoder_pass, 0, sizeof(*encoder_pass));
	*uses_swapchain = 0;
	if(NULL != pass)
	{
		const abyssal_engine_status status = pass_desc_check(pass);
		if(RETURN_SUCCESS != status)
			return status;
	}
	if(pass_desc_is_default(pass))
	{
		// The swapchain pass (infrastructure SWAPCHAIN_PASS, DESIGN-0003 A.1) / passe de la swapchain
		renderer_pass_begin(engine->renderer, (NULL != pass) ? pass->colors[0].clear : k_default_clear);
		encoder_pass->signature = pass_signature_default();
		*uses_swapchain = 1;
		return RETURN_SUCCESS;
	}
	const uint32_t count = pass_target_count(pass);
	for(i = 0; i < count; i++)
		resolve_target(engine, (i < pass->color_count) ? pass->colors[i].texture : pass->depth->texture, &(infos[i]), &(entries[i]));
	memset(&targets, 0, sizeof(targets));
	abyssal_engine_status status = pass_targets_check(pass, infos, engine->caps.max_color_attachments, &(targets.width), &(targets.height));
	if(RETURN_SUCCESS != status)
		return status;
	targets.color_count = pass->color_count;
	for(i = 0; i < count; i++)
	{
		renderer_texture* backend = (NULL != entries[i]) ? texture_store_backend(&(engine->textures), entries[i]->slot) : NULL;
		if(NULL != entries[i])
			encoder_pass->targets[encoder_pass->target_count++] = entries[i];
		else
			*uses_swapchain = 1;
		if(i < pass->color_count)
		{
			renderer_target(&(targets.colors[i]), backend, pass->colors[i].load, pass->colors[i].store);
			memcpy(targets.colors[i].clear, pass->colors[i].clear, sizeof(targets.colors[i].clear));
		}
		else
		{
			renderer_target(&(targets.depth), backend, pass->depth->load, pass->depth->store);
			targets.depth.clear_depth = pass->depth->clear_depth;
			targets.depth.clear_stencil = pass->depth->clear_stencil;
			targets.has_depth = 1;
		}
	}
	encoder_pass->signature = pass_signature_of_targets(pass, infos);
	// First use of a combination: backend objects created (HOST, refusable) / première utilisation : objets créés
	(void)engine_memory_mark(engine);
	const AbyssalReturnInfo info = renderer_pass_begin_targets(engine->renderer, &targets);
	if(RETURN_SUCCESS != info.code)
		return engine_fail(engine, info);
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_frame_handle_events(abyssal_engine* engine, const abyssal_engine_event* events, uint32_t event_count)
{
	if(ENGINE_FRAME_IDLE != engine->frame.phase)
		return frame_refuse(engine, ENGINE_STATE_EXCEPTION);
	// Reported by the next frame / signalés par la prochaine frame
	return engine_process_events(engine, events, event_count, &(engine->surface_changed_pending), &(engine->events_dropped_pending));
}

abyssal_engine_status engine_frame_begin(abyssal_engine* engine, uint64_t now_ns, const abyssal_engine_event* events,
                                         uint32_t event_count, abyssal_engine_frame_info* info, uint32_t info_bytes)
{
	engine_frame* frame = &(engine->frame);
	engine_timing_result timing;
	if(ENGINE_FRAME_IDLE != frame->phase)
		return frame_refuse(engine, ENGINE_STATE_EXCEPTION);

	// New frame: everything of the previous one forgotten / tout de la frame précédente oublié
	memset(frame, 0, sizeof(*frame));
	frame->phase = ENGINE_FRAME_UPDATING;
	// Every frame consumes a GPU serial, rendered or not / chaque frame consomme un numéro de série
	frame->serial = frame_serial_begin(&(engine->serials));
	frame->acquired.engine = engine;
	frame->skip_reason = (uint32_t)ABYSSAL_FRAME_SKIP_NOT_ACQUIRED;
	frame->surface_changed = engine->surface_changed_pending;
	uint32_t dropped = engine->events_dropped_pending;
	engine->surface_changed_pending = 0;
	engine->events_dropped_pending = 0;

	// 1. events: surface lifecycle, quit, input -> pending (errors kept for frame_end)
	frame_record(engine, engine_process_events(engine, events, event_count, &(frame->surface_changed), &dropped));

	// 2. fixed timestep: the scheduler is the deterministic part the engine guarantees
	engine_update_timing(&(engine->timing), now_ns, &timing);
	frame->info.frame_index = engine->frame_count++;
	frame->info.frame_dt_ns = timing.frame_dt_ns;
	frame->info.step_ns = engine->config.sim_step_ns;
	frame->info.first_step_index = engine->step_count;
	frame->info.steps = timing.steps;
	frame->info.steps_dropped = timing.steps_dropped;
	frame->info.alpha = timing.alpha;
	engine->step_count += timing.steps;
	// Inputs go to the first step; kept for the next frame when there is none
	// Les entrées vont au premier pas ; gardées pour la frame suivante s'il n'y en a pas
	if(0u < timing.steps && 0u < engine->pending.count)
	{
		frame->info.inputs = engine->pending.items;
		frame->info.input_count = engine->pending.count;
	}
	frame->info.events_received = event_count;
	frame->info.events_dropped = dropped;
	frame->info.surface_changed = frame->surface_changed;
	frame->info.quit_requested = engine->quit_requested;
	frame->acquired.frame_index = frame->info.frame_index;

	// 3. the GPU finished the previous use of this frame slot / le GPU a fini ce créneau
	uint32_t signalled = 0;
	AbyssalReturnInfo wait = renderer_frame_wait(engine->renderer, &signalled);
	if(RETURN_SUCCESS != wait.code)
		frame_record(engine, engine_fail(engine, wait));

	// 4. deferred destructions whose serial is complete, bounded per frame (A.4)
	// destructions différées dont le numéro est terminé, bornées par frame
	frame_serial_fences(&(engine->serials), signalled);
	(void)engine_retire_collect(engine, engine->tuning.retire_per_frame);
	// Voices acknowledged by the audio renderer give their asset reference back (no allocation)
	// Les voix acquittées par le rendu audio rendent leur référence d'asset (aucune allocation)
	engine_audio_collect(engine);
	// Mission 0011: spill sample (sticky overflow latch, AUDIO mirror), then the effective audio settings follow the
	// availability now (no allocation) / échantillon du débordement, puis réglages audio effectifs recalculés
	engine_audio_sample_spill(engine);
	engine_audio_recompute(engine);

	// 5. the DYNAMIC copy of this slot catches up with the copy written last (no allocation)
	// la copie DYNAMIC de ce créneau rattrape la dernière écrite (aucune allocation)
	engine_buffers_sync_dynamic(engine);

	// 6. the ring segment of this slot is free; a growth asked by an earlier refusal happens here, the only
	// documented allocation of the frame path (A.3) / segment libre ; croissance différée, seule exception
	engine_transient_frame_begin(engine, &(frame->info));

	// The negotiated prefix only (API v16) / le préfixe négocié seulement
	if(NULL != info)
		engine_abi_copy_out(info, &(frame->info), info_bytes);
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_frame_acquire(abyssal_engine* engine, abyssal_engine_acquired_frame** out,
                                           abyssal_engine_frame_skip* skip)
{
	engine_frame* frame = &(engine->frame);
	renderer_acquire_result result;
	if(ENGINE_FRAME_UPDATING != frame->phase)
		return frame_refuse(engine, ENGINE_STATE_EXCEPTION);
	frame->phase = ENGINE_FRAME_ACQUIRED;
	if(NULL == engine->host.vk_create_surface)
	{
		frame->skip_reason = (uint32_t)ABYSSAL_FRAME_SKIP_HEADLESS;
		*skip = ABYSSAL_FRAME_SKIP_HEADLESS;
		return RETURN_SUCCESS;
	}
	AbyssalReturnInfo info = renderer_frame_acquire(engine->renderer, &result);
	(void)engine_retire_after_idle(engine);
	// Swapchain-sized render targets follow a recreation (device idle) / suivent une recréation
	engine_textures_follow_swapchain(engine);
	if(result.swapchain_recreated)
		frame->surface_changed = 1;
	switch(result.status)
	{
	case RENDERER_ACQUIRED:
		// Pending uploads at the head of the frame, before any pass / envois en tête de frame
		engine_buffers_record_uploads(engine);
		engine_textures_record_uploads(engine);
		frame->skip_reason = (uint32_t)ABYSSAL_FRAME_RENDERED;
		frame->acquired.width_px = result.width_px;
		frame->acquired.height_px = result.height_px;
		frame->acquired.live = 1;
		*out = &(frame->acquired);
		break;
	case RENDERER_SKIP_NO_SURFACE:
		frame->skip_reason = (uint32_t)ABYSSAL_FRAME_SKIP_NO_SURFACE;
		break;
	case RENDERER_SKIP_MINIMIZED:
		frame->skip_reason = (uint32_t)ABYSSAL_FRAME_SKIP_MINIMIZED;
		break;
	case RENDERER_SKIP_RECREATED:
		frame->skip_reason = (uint32_t)ABYSSAL_FRAME_SKIP_SWAPCHAIN_RECREATED;
		break;
	default:
		frame->skip_reason = (uint32_t)ABYSSAL_FRAME_SKIP_ERROR;
		break;
	}
	*skip = (abyssal_engine_frame_skip)frame->skip_reason;
	if(RETURN_SUCCESS != info.code)
	{
		frame->skip_reason = (uint32_t)ABYSSAL_FRAME_SKIP_ERROR;
		*skip = ABYSSAL_FRAME_SKIP_ERROR;
		frame_record(engine, engine_fail(engine, info));
		return info.code;
	}
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_frame_pass_begin(abyssal_engine_acquired_frame* acquired, const abyssal_engine_pass_desc* pass,
                                              abyssal_engine_cmd** cmd)
{
	abyssal_engine* engine = acquired->engine;
	engine_frame* frame = &(engine->frame);
	command_pass encoder_pass;
	int uses_swapchain = 0;
	// A stale frame (ended), a skipped frame or a pass already open / frame périmée, ignorée ou passe ouverte
	if(!acquired->live || &(frame->acquired) != acquired || ENGINE_FRAME_ACQUIRED != frame->phase)
		return frame_refuse(engine, ENGINE_STATE_EXCEPTION);
	abyssal_engine_status status = begin_targets(engine, pass, &encoder_pass, &uses_swapchain);
	if(RETURN_SUCCESS != status)
		return frame_refuse(engine, status);
	frame->phase = ENGINE_FRAME_RECORDING;
	frame->passes++;
	if(uses_swapchain)
		frame->swapchain_passes++;
	command_encoder_open(&(engine->encoder), &(frame->commands), &encoder_pass);
	*cmd = &(engine->encoder);
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_frame_pass_end(abyssal_engine_cmd* cmd)
{
	abyssal_engine* engine = cmd->engine;
	if(!cmd->open || ENGINE_FRAME_RECORDING != engine->frame.phase)
		return frame_refuse(engine, ENGINE_STATE_EXCEPTION);
	renderer_pass_end(engine->renderer);
	engine->frame.phase = ENGINE_FRAME_ACQUIRED;
	abyssal_engine_status status = command_encoder_close(cmd);
	frame_record(engine, status);
	return status;
}

/** Close the open pass (if any) and submit + present the acquired image (if any). */
static void frame_finish_gpu(abyssal_engine* engine, abyssal_engine_status* pass_left_open)
{
	engine_frame* frame = &(engine->frame);
	renderer_frame_result result;
	memset(&result, 0, sizeof(result));
	if(ENGINE_FRAME_RECORDING == frame->phase)
	{
		renderer_pass_end(engine->renderer);
		frame_record(engine, command_encoder_close(&(engine->encoder)));
		*pass_left_open = ENGINE_STATE_EXCEPTION;
		frame->phase = ENGINE_FRAME_ACQUIRED;
	}
	if(!frame->acquired.live)
	{
		// No image: pending uploads are submitted alone (a submit for the serials)
		// Pas d'image : les envois en attente sont soumis seuls
		AbyssalReturnInfo uploads = engine_buffers_submit_uploads(engine);
		if(RETURN_SUCCESS != uploads.code)
			frame_record(engine, engine_fail(engine, uploads));
		return;
	}
	frame->acquired.live = 0;
	// The acquired image must reach the present layout: default pass when no pass wrote it
	// L'image acquise doit atteindre le layout de présentation : passe par défaut si aucune ne l'a écrite
	if(0u == frame->swapchain_passes)
	{
		renderer_pass_begin(engine->renderer, k_default_clear);
		renderer_pass_end(engine->renderer);
		frame->passes++;
		frame->swapchain_passes++;
	}
	AbyssalReturnInfo info = renderer_frame_end(engine->renderer, &result);
	if(result.submitted)
		frame_serial_submitted(&(engine->serials), result.slot);
	// A recreation after present waited for the device / une recréation a attendu le device
	(void)engine_retire_after_idle(engine);
	engine_textures_follow_swapchain(engine);
	if(result.swapchain_recreated)
		frame->surface_changed = 1;
	frame->rendered = result.rendered;
	if(RETURN_SUCCESS != info.code)
		frame_record(engine, engine_fail(engine, info));
	if(result.rendered && NULL != engine->host.present)
		engine->host.present(engine->host.user);
}

abyssal_engine_status engine_frame_end(abyssal_engine* engine, abyssal_engine_frame_stats* stats, uint32_t stats_bytes)
{
	engine_frame* frame = &(engine->frame);
	abyssal_engine_status pass_left_open = RETURN_SUCCESS;
	if(ENGINE_FRAME_IDLE == frame->phase)
		return frame_refuse(engine, ENGINE_STATE_EXCEPTION);

	frame_finish_gpu(engine, &pass_left_open);
	frame_record(engine, pass_left_open);

	// Pipelines whose later build failed during this frame: reported once, never a frame error
	// Pipelines dont une construction ultérieure a échoué : signalés une fois, jamais une erreur de frame
	abyssal_engine_status pipeline_failure = RETURN_SUCCESS;
	uint64_t failed_pipeline = 0;
	uint64_t tag = 0;
	AbyssalReturnInfo failure = renderer_take_pipeline_failure(engine->renderer, &tag);
	while(RETURN_SUCCESS != failure.code)
	{
		engine_log(engine, ABYSSAL_LOG_ERROR, "graphics pipeline 0x%016" PRIx64 ": build failed, it stays unbuilt until destroyed", tag);
		(void)engine_fail(engine, failure);
		if(RETURN_SUCCESS == pipeline_failure)
		{
			pipeline_failure = failure.code;
			failed_pipeline = tag;
		}
		failure = renderer_take_pipeline_failure(engine->renderer, &tag);
	}

	// The inputs of the frame were given to its first step / entrées données au premier pas
	if(0u < frame->info.steps)
		engine_event_queue_clear(&(engine->pending));

	// Mission 0011: the frame_stats mask comes from a spill sample taken at frame_end (spec §8.15 sampling)
	engine_audio_sample_spill(engine);
	if(NULL != stats)
	{
		// Filled whole, then the negotiated prefix copied (API v16) / remplie entière, puis le préfixe négocié copié
		abyssal_engine_frame_stats filled;
		memset(&filled, 0, sizeof(filled));
		filled.frame_index = frame->info.frame_index;
		filled.frame_dt_ns = frame->info.frame_dt_ns;
		filled.steps = frame->info.steps;
		filled.steps_dropped = frame->info.steps_dropped;
		filled.alpha = frame->info.alpha;
		filled.events_received = frame->info.events_received;
		filled.events_dropped = frame->info.events_dropped;
		filled.skip_reason = frame->skip_reason;
		filled.passes = frame->passes;
		filled.commands = frame->commands.commands;
		filled.command_error = frame->commands.error;
		filled.command_error_index = frame->commands.error_index;
		filled.pipeline_failure = pipeline_failure;
		filled.failed_pipeline.id = failed_pipeline;
		filled.rendered = frame->rendered;
		filled.has_surface = (uint8_t)renderer_has_surface(engine->renderer);
		filled.surface_changed = frame->surface_changed;
		filled.quit_requested = engine->quit_requested;
		filled.over_budget_mask = engine->memory.accounting.over_mask;
		engine_transient_frame_stats(engine, &filled);
		engine_abi_copy_out(stats, &filled, stats_bytes);
	}
	// Swapchain recreations and retirements of this frame may start / end an overrun episode (no allocation)
	// Recréations de swapchain et retraits de la frame : début / fin d'épisode (sans allocation)
	engine_memory_report_overruns(engine);
	frame->phase = ENGINE_FRAME_IDLE;
	frame_serial_end(&(engine->serials));
	return frame->error;
}

abyssal_engine_status engine_frame_step(abyssal_engine* engine, const abyssal_engine_event* events, uint32_t event_count)
{
	abyssal_engine_step_info step;
	if(ENGINE_FRAME_IDLE != engine->frame.phase)
		return frame_refuse(engine, ENGINE_STATE_EXCEPTION);
	abyssal_engine_status status = engine_process_events(engine, events, event_count, &(engine->surface_changed_pending),
	                                                     &(engine->events_dropped_pending));
	memset(&step, 0, sizeof(step));
	step.index = engine->step_count++;
	step.step_ns = engine->config.sim_step_ns;
	if(0u < engine->pending.count)
	{
		step.inputs = engine->pending.items;
		step.input_count = engine->pending.count;
	}
	if(NULL != engine->app.update)
		engine->app.update(engine->app.user, engine, &step);
	engine_event_queue_clear(&(engine->pending));
	return status;
}

void engine_frame_abandon(abyssal_engine* engine)
{
	abyssal_engine_status ignored = RETURN_SUCCESS;
	if(ENGINE_FRAME_IDLE == engine->frame.phase)
		return;
	frame_finish_gpu(engine, &ignored);
	if(0u < engine->frame.info.steps)
		engine_event_queue_clear(&(engine->pending));
	engine->frame.phase = ENGINE_FRAME_IDLE;
	frame_serial_end(&(engine->serials));
}
