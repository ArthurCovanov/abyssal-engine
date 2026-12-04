/**
 * @file    engine_memory_control.c
 * @brief   Controlled memory mode of an engine instance (see
 *          engine_memory_control.h).
 *
 * @par Français
 *          Mode mémoire contrôlé : refus, reclaimers, dépassements,
 *          statistiques, budgets, bilan.
 *
 * @note    Abyssal Engine
 */

#include <inttypes.h>
#include <string.h>

#include "core/engine_core.h"
#include "core/engine_memory_control.h"

_Static_assert((int)ABYSSAL_MEMORY_CATEGORY_COUNT == (int)MEMORY_CATEGORY_COUNT, "public and internal categories match");
_Static_assert((int)ABYSSAL_MEMORY_GPU == (int)MEMORY_CATEGORY_GPU && (int)ABYSSAL_MEMORY_STAGING == (int)MEMORY_CATEGORY_STAGING
               && (int)ABYSSAL_MEMORY_AUDIO == (int)MEMORY_CATEGORY_AUDIO, "category values match");
_Static_assert((int)ABYSSAL_MEMORY_TOTAL_BIT == (int)MEMORY_TOTAL_BIT, "total bit matches");
_Static_assert((int)ABYSSAL_MEMORY_INFRA_SWAPCHAIN_PASS == (int)ENGINE_INFRA_SWAPCHAIN_PASS
               && (int)ABYSSAL_MEMORY_INFRA_SWAPCHAIN == (int)ENGINE_INFRA_SWAPCHAIN
               && (int)ABYSSAL_MEMORY_INFRA_CORE_STATE == (int)ENGINE_INFRA_CORE_STATE, "infrastructure kinds match");
_Static_assert((int)ABYSSAL_MEMORY_FAILURE_GPU_DRIVER == (int)MEMORY_FAILURE_GPU_DRIVER
               && (int)ABYSSAL_MEMORY_FAILURE_TOTAL_BUDGET == (int)MEMORY_FAILURE_TOTAL_BUDGET, "failure reasons match");

static const char* const k_category_names[MEMORY_CATEGORY_COUNT] = { "HOST", "GPU", "STAGING", "AUDIO" };
static const char* const k_infra_names[ENGINE_INFRA_COUNT] = { "none (budget lowered)", "CORE_STATE", "FRAME_CONTEXT",
                                                               "SWAPCHAIN", "SWAPCHAIN_PASS" };

static memory_accounting* accounting_of(abyssal_engine* engine)
{
	return &(engine->memory.accounting);
}

static const memory_accounting* accounting_const(const abyssal_engine* engine)
{
	return &(engine->memory.accounting);
}

/* ------------------------------------------------------------------ */
/* Configuration                                                       */
/* ------------------------------------------------------------------ */

abyssal_engine_status engine_memory_check_config(const abyssal_engine_memory_config* config)
{
	if(ABYSSAL_MEMORY_POLICY_FREE != config->policy && ABYSSAL_MEMORY_POLICY_CONTROLLED != config->policy)
		return INVALID_PARAMETER_EXCEPTION;
	return RETURN_SUCCESS;
}

void engine_memory_apply_config(engine_memory* memory, const abyssal_engine_memory_config* config)
{
	memory_set_policy(&(memory->accounting), (uint8_t)(ABYSSAL_MEMORY_POLICY_CONTROLLED == config->policy), config->budget,
	                  config->total_budget);
}

/* ------------------------------------------------------------------ */
/* Refusal sequence                                                    */
/* ------------------------------------------------------------------ */

uint64_t engine_memory_mark(abyssal_engine* engine)
{
	engine->memory_mark = memory_failure_sequence(accounting_of(engine));
	return engine->memory_mark;
}

int engine_memory_refused_since(const abyssal_engine* engine, uint64_t mark)
{
	const memory_failure* failure = &(accounting_const(engine)->last_failure);
	return failure->sequence != mark && (MEMORY_FAILURE_BUDGET == failure->reason || MEMORY_FAILURE_TOTAL_BUDGET == failure->reason);
}

void engine_memory_fill_failure(const abyssal_engine* engine, abyssal_engine_memory_failure* out)
{
	const memory_failure* failure = &(accounting_const(engine)->last_failure);
	memset(out, 0, sizeof(*out));
	out->reason = (abyssal_engine_memory_failure_reason)failure->reason;
	out->category = (abyssal_engine_memory_category)failure->category;
	out->requested = failure->requested;
	out->used = failure->used;
	out->budget = failure->budget;
	out->infra_over_budget = failure->infra_over_budget;
	out->sequence = failure->sequence;
}

/** Call every registered reclaimer once with need, then drop the ones removed meanwhile. */
static void call_reclaimers(abyssal_engine* engine, const abyssal_engine_memory_failure* need)
{
	uint32_t i = 0;
	uint32_t kept = 0;
	engine->reclaiming = 1;
	// Cached assets go first, before the application's reclaimers (S8) / les assets en cache d'abord
	engine_assets_reclaim(engine, need);
	// Count read each time: a reclaimer may add one (called in this pass too) / un ajout est aussi appelé
	for(i = 0; i < engine->reclaimer_count; i++)
	{
		const engine_reclaimer entry = engine->reclaimers[i];
		if(NULL != entry.reclaimer)
			entry.reclaimer(entry.user, engine, need);
	}
	for(i = 0; i < engine->reclaimer_count; i++)
	{
		if(NULL != engine->reclaimers[i].reclaimer)
			engine->reclaimers[kept++] = engine->reclaimers[i];
	}
	engine->reclaimer_count = kept;
	engine->reclaiming = 0;
}

int engine_memory_try_reclaim(abyssal_engine* engine, abyssal_engine_status status, uint64_t mark)
{
	abyssal_engine_memory_failure need;
	if(RETURN_SUCCESS == status || engine->reclaiming || !accounting_of(engine)->enforce || !engine_memory_refused_since(engine, mark))
		return 0;
	engine_memory_fill_failure(engine, &need);
	call_reclaimers(engine, &need);
	// Destroyed resources (by a reclaimer or before) still hold their memory until the GPU is done
	// with them: wait for it. Creations run only outside an acquired frame, so no command of the
	// current frame is recorded yet and every queued entry is free once the device is idle.
	// Les ressources détruites gardent leur mémoire jusqu'à la fin du GPU : attente puis vidage.
	if(0u < engine->retire.count)
	{
		renderer_wait_idle(engine->renderer);
		(void)engine_retire_after_idle(engine);
		(void)retire_queue_flush(&(engine->retire));
	}
	return 1;
}

abyssal_engine_status engine_memory_finish(abyssal_engine* engine, abyssal_engine_status status, uint64_t mark)
{
	if(RETURN_SUCCESS != status && engine_memory_refused_since(engine, mark))
	{
		const memory_failure* failure = &(accounting_of(engine)->last_failure);
		status = MEMORY_BUDGET_EXCEEDED_EXCEPTION;
		memory_count_refusal(accounting_of(engine));
		engine->last_error = CREATE_RETURN_INFO(MEMORY_BUDGET_EXCEEDED_EXCEPTION);
		engine_log(engine, ABYSSAL_LOG_WARNING,
		           "memory budget: %s request of %" PRIu64 " bytes refused (%s used %" PRIu64 " of %" PRIu64 " bytes%s)",
		           k_category_names[failure->category], failure->requested,
		           (MEMORY_FAILURE_TOTAL_BUDGET == failure->reason) ? "total" : k_category_names[failure->category],
		           failure->used, failure->budget, failure->infra_over_budget ? ", exceeded by infrastructure alone" : "");
	}
	engine_memory_report_overruns(engine);
	return status;
}

void engine_memory_report_overruns(abyssal_engine* engine)
{
	memory_accounting* accounting = accounting_of(engine);
	uint32_t started = 0;
	uint32_t ended = 0;
	uint32_t c = 0;
	memory_take_transitions(accounting, &started, &ended);
	if(0u == (started | ended))
		return;
	const uint32_t kind = (uint32_t)accounting->last_overrun_kind;
	// A sampled Steam Audio spill is not infrastructure: its own cause, never "none (budget lowered)"
	const char* cause = accounting->last_overrun_spill ? "spill" : (kind < (uint32_t)ENGINE_INFRA_COUNT) ? k_infra_names[kind] : "?";
	for(c = 0; c <= (uint32_t)MEMORY_CATEGORY_COUNT; c++)
	{
		const uint32_t bit = 1u << c;
		const int total = (uint32_t)MEMORY_CATEGORY_COUNT == c;
		const char* name = total ? "total" : k_category_names[c];
		const uint64_t current = total ? memory_total_current(accounting) : accounting->category[c].current;
		const uint64_t budget = total ? accounting->total_budget : accounting->category[c].budget;
		const uint64_t infra = total ? memory_total_infra(accounting) : accounting->category[c].infra_current;
		if(0u != (started & bit))
			engine_log(engine, ABYSSAL_LOG_WARNING,
			           "memory budget: %s over budget (%" PRIu64 " of %" PRIu64 " bytes, infrastructure %" PRIu64 ", cause: %s): "
			           "new %s requests are refused until it is back under",
			           name, current, budget, infra, cause, name);
		if(0u != (ended & bit))
			engine_log(engine, ABYSSAL_LOG_INFO, "memory budget: %s back under budget (%" PRIu64 " of %" PRIu64 " bytes)", name,
			           current, budget);
	}
}

/* ------------------------------------------------------------------ */
/* Statistics and budgets                                              */
/* ------------------------------------------------------------------ */

void engine_memory_fill_stats(const abyssal_engine* engine, abyssal_engine_memory_stats* stats)
{
	const memory_accounting* accounting = accounting_const(engine);
	renderer_gpu_memory_counters gpu;
	uint32_t c = 0;
	memset(stats, 0, sizeof(*stats));
	stats->policy = accounting->enforce ? ABYSSAL_MEMORY_POLICY_CONTROLLED : ABYSSAL_MEMORY_POLICY_FREE;
	for(c = 0; c < (uint32_t)MEMORY_CATEGORY_COUNT; c++)
	{
		const memory_category_account* account = &(accounting->category[c]);
		abyssal_engine_memory_category_stats* out = &(stats->category[c]);
		out->current = account->current;
		out->peak = account->peak;
		out->budget = account->budget;
		out->pending_release = engine->retire.pending_bytes[c];
		out->infra_current = account->infra_current;
		out->infra_peak = account->infra_peak;
		out->allocations = account->allocations;
		out->refusals = account->refusals;
		out->failures = account->failures;
		out->overrun_episodes = account->overrun_episodes;
	}
	stats->total_current = memory_total_current(accounting);
	stats->total_peak = accounting->total_peak;
	stats->total_budget = accounting->total_budget;
	stats->total_refusals = accounting->total_refusals;
	stats->total_overrun_episodes = accounting->total_overrun_episodes;
	stats->over_budget_mask = accounting->over_mask;
	stats->last_overrun_infra = (abyssal_engine_memory_infra)accounting->last_overrun_kind;

	// Mission 0011: the Steam Audio spill, sampled ONCE here (no mutation of the engine): AUDIO and total carry the live
	// spill exactly once (the mirrored part is replaced by the sample), the mask is recomputed from that same sample
	engine_audio_spill spill;
	engine_audio_spill_stats(engine, &spill);
	if(spill.current != spill.mirrored)
	{
		abyssal_engine_memory_category_stats* audio = &(stats->category[MEMORY_CATEGORY_AUDIO]);
		audio->current = audio->current - spill.mirrored + spill.current;
		stats->total_current = stats->total_current - spill.mirrored + spill.current;
		if(audio->current > audio->peak)
			audio->peak = audio->current;
		if(stats->total_current > stats->total_peak)
			stats->total_peak = stats->total_current;
		uint32_t mask = 0;
		if(accounting->enforce)
		{
			for(c = 0; c < (uint32_t)MEMORY_CATEGORY_COUNT; c++)
				if(memory_budget_limits(stats->category[c].budget) && stats->category[c].current > stats->category[c].budget)
					mask |= 1u << c;
			if(memory_budget_limits(stats->total_budget) && stats->total_current > stats->total_budget)
				mask |= MEMORY_TOTAL_BIT;
		}
		stats->over_budget_mask = mask;
	}
	stats->category[MEMORY_CATEGORY_AUDIO].allocations += spill.allocations;
	stats->category[MEMORY_CATEGORY_AUDIO].failures += spill.failures;
	stats->spatial_overflow_current_bytes = spill.current;
	stats->spatial_overflow_peak_bytes = spill.peak;
	stats->spatial_overflow_total_bytes = spill.total;
	stats->spatial_overflow_allocations = spill.allocations;
	stats->spatial_overflow_frees = spill.frees;

	// Physical device memory, apart from the logical sizes (Q9) / mémoire physique, à part
	renderer_get_gpu_memory_counters(engine->renderer, &gpu);
	const uint32_t physical_category[2] = { (uint32_t)MEMORY_CATEGORY_GPU, (uint32_t)MEMORY_CATEGORY_STAGING };
	for(c = 0; c < 2u; c++)
	{
		abyssal_engine_memory_physical_stats* out = &(stats->physical[physical_category[c]]);
		out->committed = gpu.committed[c];
		out->committed_peak = gpu.committed_peak[c];
		out->used = gpu.used[c];
		out->used_peak = gpu.used_peak[c];
		out->block_count = gpu.blocks[c];
		out->dedicated_count = gpu.dedicated[c];
	}
	stats->device_memory_allocations = gpu.device_allocations;
	stats->device_memory_allocation_limit = gpu.allocation_limit;
	stats->unified_memory = gpu.unified;
	stats->live[ABYSSAL_RESOURCE_GRAPHICS_PIPELINE] = engine->pipelines.pool.live_count;
	stats->live[ABYSSAL_RESOURCE_BUFFER] = engine->buffers.pool.live_count;
	stats->live[ABYSSAL_RESOURCE_TEXTURE] = engine->textures.pool.live_count;
	stats->live[ABYSSAL_RESOURCE_SAMPLER] = engine->samplers.pool.live_count;
	stats->live[ABYSSAL_RESOURCE_BINDING_SET] = engine->binding_sets.pool.live_count;
	stats->set_layouts = engine->set_layouts.live;
	stats->descriptor_pools = engine->descriptor_pools.count;
	stats->descriptor_sets = engine->descriptor_pools.sets;
	if(NULL != engine->transient.buffer)
	{
		stats->transient_segment_bytes = engine->transient.ring.segment_bytes;
		stats->transient_segments = engine->transient.ring.segment_count;
	}
	stats->transient_grow_count = engine->transient.ring.grow_count;
	// The current frame counts too / la frame en cours compte aussi
	stats->transient_high_water = (engine->transient.ring.used > engine->transient.high_water) ? engine->transient.ring.used
	                                                                                          : engine->transient.high_water;
	// Accounting anomalies (Mission 0005 item 6, public since API v16) / anomalies de comptabilité
	stats->over_release_count = accounting->over_release_count;
	stats->over_release_bytes = accounting->over_release_bytes;
	stats->retire_underflow_count = engine->retire.pending_underflow_count;
	stats->retire_underflow_bytes = engine->retire.pending_underflow_bytes;
}

void engine_memory_set_budget(abyssal_engine* engine, uint32_t category, uint64_t bytes)
{
	memory_accounting* accounting = accounting_of(engine);
	const int total = (uint32_t)MEMORY_CATEGORY_COUNT == category;
	uint64_t used = 0;
	if(total)
	{
		memory_set_total_budget(accounting, bytes);
		used = memory_total_used(accounting);
	}
	else
	{
		memory_set_budget(accounting, (memory_category)category, bytes);
		used = accounting->category[category].current + accounting->category[category].pending;
	}
	engine_memory_report_overruns(engine);
	// A ring growth refused by the old budget is retried at the next frame_begin (A.3) / nouvel essai de croissance
	engine_transient_budget_changed(engine);
	// Below the use: frees nothing, asks the reclaimers once (Q6) / sous l'usage : rien n'est libéré
	if(accounting->enforce && memory_budget_limits(bytes) && used > bytes && !engine->reclaiming
	   && (0u < engine->reclaimer_count || engine_assets_have_cache(engine)))
	{
		abyssal_engine_memory_failure need;
		memset(&need, 0, sizeof(need));
		need.reason = total ? ABYSSAL_MEMORY_FAILURE_TOTAL_BUDGET : ABYSSAL_MEMORY_FAILURE_BUDGET;
		need.category = total ? ABYSSAL_MEMORY_HOST : (abyssal_engine_memory_category)category;
		need.used = used;
		need.budget = bytes;
		need.infra_over_budget = (uint8_t)((total ? memory_total_infra(accounting) : accounting->category[category].infra_current) > bytes);
		need.sequence = accounting->last_failure.sequence;
		call_reclaimers(engine, &need);
		engine_memory_report_overruns(engine);
	}
}

/* ------------------------------------------------------------------ */
/* Reclaimers                                                          */
/* ------------------------------------------------------------------ */

/** Index of the live pair, or reclaimer_count. */
static uint32_t find_reclaimer(const abyssal_engine* engine, abyssal_engine_memory_reclaimer reclaimer, void* user)
{
	uint32_t i = 0;
	for(i = 0; i < engine->reclaimer_count; i++)
	{
		if(engine->reclaimers[i].reclaimer == reclaimer && engine->reclaimers[i].user == user)
			return i;
	}
	return engine->reclaimer_count;
}

abyssal_engine_status engine_memory_add_reclaimer(abyssal_engine* engine, abyssal_engine_memory_reclaimer reclaimer, void* user)
{
	const size_t alignment = ENGINE_MEMORY_DEFAULT_ALIGNMENT;
	if(find_reclaimer(engine, reclaimer, user) < engine->reclaimer_count)
		return INVALID_PARAMETER_EXCEPTION;
	if(engine->reclaimer_count == engine->reclaimer_capacity)
	{
		// Grows by doubling: the new array first, the old one released after the copy
		// Croissance par doublement : le nouveau tableau d'abord, l'ancien libéré après la copie
		const uint32_t capacity = (0u == engine->reclaimer_capacity) ? engine->tuning.reclaimers_initial : engine->reclaimer_capacity * 2u;
		engine_reclaimer* grown = (engine_reclaimer*)engine_memory_alloc(&(engine->memory), MEMORY_CATEGORY_HOST,
		                                                                 (size_t)capacity * sizeof(engine_reclaimer), alignment);
		if(NULL == grown)
			return MEMORY_ALLOCATION_EXCEPTION; // engine_memory_finish turns a refusal into MEMORY_BUDGET_EXCEEDED
		if(0u < engine->reclaimer_count)
			memcpy(grown, engine->reclaimers, (size_t)engine->reclaimer_count * sizeof(engine_reclaimer));
		engine_memory_free(&(engine->memory), MEMORY_CATEGORY_HOST, engine->reclaimers,
		                   (size_t)engine->reclaimer_capacity * sizeof(engine_reclaimer), alignment);
		engine->reclaimers = grown;
		engine->reclaimer_capacity = capacity;
	}
	engine->reclaimers[engine->reclaimer_count].reclaimer = reclaimer;
	engine->reclaimers[engine->reclaimer_count].user = user;
	engine->reclaimer_count++;
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_memory_remove_reclaimer(abyssal_engine* engine, abyssal_engine_memory_reclaimer reclaimer, void* user)
{
	uint32_t i = find_reclaimer(engine, reclaimer, user);
	if(i >= engine->reclaimer_count)
		return INVALID_PARAMETER_EXCEPTION;
	if(engine->reclaiming)
	{
		// Compacted after the pass: the loop keeps its indices / compacté après la passe
		engine->reclaimers[i].reclaimer = NULL;
		return RETURN_SUCCESS;
	}
	for(; i + 1u < engine->reclaimer_count; i++)
		engine->reclaimers[i] = engine->reclaimers[i + 1u];
	engine->reclaimer_count--;
	return RETURN_SUCCESS;
}

void engine_memory_release_reclaimers(abyssal_engine* engine)
{
	engine_memory_free(&(engine->memory), MEMORY_CATEGORY_HOST, engine->reclaimers,
	                   (size_t)engine->reclaimer_capacity * sizeof(engine_reclaimer), ENGINE_MEMORY_DEFAULT_ALIGNMENT);
	engine->reclaimers = NULL;
	engine->reclaimer_count = 0;
	engine->reclaimer_capacity = 0;
}

/* ------------------------------------------------------------------ */
/* Teardown                                                            */
/* ------------------------------------------------------------------ */

uint32_t engine_memory_check_teardown(abyssal_engine* engine)
{
	const memory_accounting* accounting = accounting_of(engine);
	uint32_t unbalanced = 0;
	uint32_t c = 0;
	for(c = 0; c < (uint32_t)MEMORY_CATEGORY_COUNT; c++)
	{
		const memory_category_account* account = &(accounting->category[c]);
		// Only the central state remains (HOST, CORE_STATE) / seul l'état central reste
		const uint64_t expected = (MEMORY_CATEGORY_HOST == c) ? (uint64_t)engine->state_size : 0u;
		if(account->current != expected || account->infra_current != expected || 0u != account->pending
		   || 0u != engine->retire.pending_bytes[c])
		{
			unbalanced++;
			engine_log(engine, ABYSSAL_LOG_WARNING,
			           "engine memory: category %s out of balance at destroy: %" PRIu64 " bytes held (%" PRIu64
			           " expected), %" PRIu64 " infrastructure, %" PRIu64 " pending, %" PRIu64 " pending release",
			           k_category_names[c], account->current, expected, account->infra_current, account->pending,
			           engine->retire.pending_bytes[c]);
		}
	}
	return unbalanced;
}
