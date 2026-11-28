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

#include "core/engine_buffers.h"
#include "core/engine_textures.h"
#include "core/engine_transient.h"
#include "core/frame/engine_frame.h"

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

/** S2 pass descriptions: NULL, or one CLEAR/KEEP colour target on the swapchain image, no depth. */
static abyssal_engine_status pass_desc_check(const abyssal_engine_pass_desc* pass, const float** clear)
{
	*clear = k_default_clear;
	if(NULL == pass)
		return RETURN_SUCCESS;
	if(NULL == pass->colors || 1u != pass->color_count || NULL != pass->depth)
		return GRAPHICS_PASS_EXCEPTION;
	if(0u != pass->colors[0].texture.id || ABYSSAL_LOAD_CLEAR != pass->colors[0].load || ABYSSAL_STORE_KEEP != pass->colors[0].store)
		return GRAPHICS_PASS_EXCEPTION;
	*clear = pass->colors[0].clear;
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
                                         uint32_t event_count, abyssal_engine_frame_info* info)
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

	// 5. the DYNAMIC copy of this slot catches up with the copy written last (no allocation)
	// la copie DYNAMIC de ce créneau rattrape la dernière écrite (aucune allocation)
	engine_buffers_sync_dynamic(engine);

	// 6. the ring segment of this slot is free; a growth asked by an earlier refusal happens here, the only
	// documented allocation of the frame path (A.3) / segment libre ; croissance différée, seule exception
	engine_transient_frame_begin(engine, &(frame->info));

	if(NULL != info)
		*info = frame->info;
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
	const float* clear = NULL;
	// A stale frame (ended), a skipped frame or a pass already open / frame périmée, ignorée ou passe ouverte
	if(!acquired->live || &(frame->acquired) != acquired || ENGINE_FRAME_ACQUIRED != frame->phase)
		return frame_refuse(engine, ENGINE_STATE_EXCEPTION);
	abyssal_engine_status status = pass_desc_check(pass, &clear);
	if(RETURN_SUCCESS != status)
		return frame_refuse(engine, status);
	renderer_pass_begin(engine->renderer, clear);
	frame->phase = ENGINE_FRAME_RECORDING;
	frame->passes++;
	command_encoder_open(&(engine->encoder), &(frame->commands));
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
	// The acquired image must reach the present layout: default pass when none was recorded
	// L'image acquise doit atteindre le layout de présentation : passe par défaut si aucune
	if(0u == frame->passes)
	{
		renderer_pass_begin(engine->renderer, k_default_clear);
		renderer_pass_end(engine->renderer);
		frame->passes++;
	}
	AbyssalReturnInfo info = renderer_frame_end(engine->renderer, &result);
	if(result.submitted)
		frame_serial_submitted(&(engine->serials), result.slot);
	// A recreation after present waited for the device / une recréation a attendu le device
	(void)engine_retire_after_idle(engine);
	if(result.swapchain_recreated)
		frame->surface_changed = 1;
	frame->rendered = result.rendered;
	if(RETURN_SUCCESS != info.code)
		frame_record(engine, engine_fail(engine, info));
	if(result.rendered && NULL != engine->host.present)
		engine->host.present(engine->host.user);
}

abyssal_engine_status engine_frame_end(abyssal_engine* engine, abyssal_engine_frame_stats* stats)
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

	if(NULL != stats)
	{
		memset(stats, 0, sizeof(*stats));
		stats->frame_index = frame->info.frame_index;
		stats->frame_dt_ns = frame->info.frame_dt_ns;
		stats->steps = frame->info.steps;
		stats->steps_dropped = frame->info.steps_dropped;
		stats->alpha = frame->info.alpha;
		stats->events_received = frame->info.events_received;
		stats->events_dropped = frame->info.events_dropped;
		stats->skip_reason = frame->skip_reason;
		stats->passes = frame->passes;
		stats->commands = frame->commands.commands;
		stats->command_error = frame->commands.error;
		stats->command_error_index = frame->commands.error_index;
		stats->pipeline_failure = pipeline_failure;
		stats->failed_pipeline.id = failed_pipeline;
		stats->rendered = frame->rendered;
		stats->has_surface = (uint8_t)renderer_has_surface(engine->renderer);
		stats->surface_changed = frame->surface_changed;
		stats->quit_requested = engine->quit_requested;
		stats->over_budget_mask = engine->memory.accounting.over_mask;
		engine_transient_frame_stats(engine, stats);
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
