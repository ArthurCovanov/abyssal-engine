/**
 * @file    engine_transient.c
 * @brief   Transient uniform ring of an engine instance (see engine_transient.h).
 *
 * @par Français
 *          Anneau transitoire de l'instance.
 *
 * @note    Abyssal Engine
 */

#include <inttypes.h>
#include <string.h>

#include "core/engine_buffers.h"
#include "core/engine_core.h"
#include "core/engine_transient.h"

static memory_accounting* accounting_of(abyssal_engine* engine)
{
	return &(engine->memory.accounting);
}

static renderer_buffer* backend_of(const engine_transient* transient, transient_buffer* buffer)
{
	return (renderer_buffer*)((unsigned char*)buffer + transient->backend_offset);
}

/** Point the encoder view at buffer (NULL = no buffer). */
static void set_view(engine_transient* transient, transient_buffer* buffer)
{
	transient->buffer = buffer;
	if(NULL == buffer)
	{
		transient->view.buffer = NULL;
		transient->view.mapped = NULL;
		transient->view.total_bytes = 0;
		return;
	}
	renderer_buffer* backend = backend_of(transient, buffer);
	transient->view.buffer = backend;
	transient->view.mapped = (unsigned char*)renderer_buffer_mapped(backend, 0u);
	transient->view.total_bytes = transient_ring_total_bytes(&(transient->ring));
}

/** Release a ring buffer record (the GPU finished with it): buffer, STAGING bytes, record. Never allocates. */
static void release_buffer(abyssal_engine* engine, transient_buffer* buffer)
{
	engine_transient* transient = &(engine->transient);
	engine_release_gpu_buffer(engine, backend_of(transient, buffer), MEMORY_CATEGORY_STAGING, &(buffer->logical_bytes));
	engine_memory_free(&(engine->memory), MEMORY_CATEGORY_HOST, buffer, transient->record_size, ENGINE_MEMORY_DEFAULT_ALIGNMENT);
}

static void retire_ring(void* context, retire_link* link)
{
	release_buffer((abyssal_engine*)context, (transient_buffer*)((unsigned char*)link - offsetof(transient_buffer, retire)));
}

/** A new ring buffer of segment_bytes per segment (reserved, not forced). *out NULL on failure. */
static abyssal_engine_status create_buffer(abyssal_engine* engine, uint64_t segment_bytes, transient_buffer** out)
{
	engine_transient* transient = &(engine->transient);
	renderer_buffer_desc desc;
	*out = NULL;
	transient_buffer* buffer = (transient_buffer*)engine_memory_alloc(&(engine->memory), MEMORY_CATEGORY_HOST, transient->record_size,
	                                                                  ENGINE_MEMORY_DEFAULT_ALIGNMENT);
	if(NULL == buffer)
		return engine_fail(engine, CREATE_RETURN_INFO(MEMORY_ALLOCATION_EXCEPTION));
	memset(buffer, 0, transient->record_size);
	desc.size = segment_bytes * (uint64_t)transient->ring.segment_count; // <= 2^31 x frames: no overflow / pas de débordement
	desc.usage = 0;
	desc.kind = RENDERER_BUFFER_TRANSIENT;
	const abyssal_engine_status status = engine_create_gpu_buffer(engine, backend_of(transient, buffer), &desc, MEMORY_CATEGORY_STAGING,
	                                                              &(buffer->logical_bytes));
	if(RETURN_SUCCESS != status)
	{
		engine_memory_free(&(engine->memory), MEMORY_CATEGORY_HOST, buffer, transient->record_size, ENGINE_MEMORY_DEFAULT_ALIGNMENT);
		return status;
	}
	*out = buffer;
	return RETURN_SUCCESS;
}

/**
 * The only allocation of the frame path (A.3, documented exception, also used by reserve_transient):
 * a new buffer of new_segment_bytes per segment, the binding sets naming the ring rewritten, the old
 * buffer and sets retired by frame serial (never a GPU wait). On failure the old ring is kept untouched.
 */
static abyssal_engine_status engine_transient_grow(abyssal_engine* engine, uint64_t new_segment_bytes)
{
	engine_transient* transient = &(engine->transient);
	transient_buffer* fresh = NULL;
	void* prepared = NULL;
	abyssal_engine_status status = create_buffer(engine, new_segment_bytes, &fresh);
	if(RETURN_SUCCESS != status)
		return status;
	if(RETURN_SUCCESS != (status = engine_bindings_prepare_ring_users(engine, &prepared)))
	{
		release_buffer(engine, fresh);
		return status;
	}
	transient_buffer* old = transient->buffer;
	transient_ring_grown(&(transient->ring), new_segment_bytes);
	set_view(transient, fresh);
	engine_bindings_commit_ring_users(engine, prepared);
	// The other frame slot may still read the old buffer / l'autre créneau peut encore lire l'ancien buffer
	if(NULL != old)
		retire_queue_push_counted(&(engine->retire), &(old->retire), RETIRE_KIND_TRANSIENT_RING, frame_serial_destroy_serial(&(engine->serials)),
		                          MEMORY_CATEGORY_STAGING, old->logical_bytes);
	return RETURN_SUCCESS;
}

void engine_transient_init(abyssal_engine* engine)
{
	engine_transient* transient = &(engine->transient);
	const size_t alignment = ENGINE_MEMORY_DEFAULT_ALIGNMENT;
	const uint64_t initial = (0u != engine->config.transient_ring_bytes) ? engine->config.transient_ring_bytes
	                                                                    : engine->tuning.transient_ring_segment_bytes;
	memset(transient, 0, sizeof(*transient));
	transient_ring_init(&(transient->ring), initial, RENDERER_FRAMES_IN_FLIGHT, engine->config.transient_ring_max_bytes,
	                    engine->tuning.transient_growth_retry_frames, ABYSSAL_TRANSIENT_GROWTH_AUTO == engine->config.transient_growth);
	transient->view.ring = &(transient->ring);
	transient->backend_offset = (sizeof(transient_buffer) + (alignment - 1u)) & ~(alignment - 1u);
	transient->record_size = transient->backend_offset + renderer_buffer_size();
	transient->status = RETURN_SUCCESS;
	retire_queue_set_handler(&(engine->retire), RETIRE_KIND_TRANSIENT_RING, retire_ring);
}

abyssal_engine_status engine_transient_reserve_initial(abyssal_engine* engine)
{
	engine_transient* transient = &(engine->transient);
	const uint64_t bytes = transient_ring_total_bytes(&(transient->ring));
	// A normal reservation, refusable by create (A.1: no RING_MINIMUM exemption) / réservation normale, refusable
	if(!memory_reserve(accounting_of(engine), MEMORY_CATEGORY_STAGING, bytes))
		return engine_fail(engine, CREATE_RETURN_INFO(MEMORY_BUDGET_EXCEEDED_EXCEPTION));
	memory_commit(accounting_of(engine), MEMORY_CATEGORY_STAGING, bytes, bytes);
	transient->estimate_bytes = bytes;
	return RETURN_SUCCESS;
}

/** Report a ring that cannot grow (or be created): transient_status + one WARNING per episode. */
static void report_failure(abyssal_engine* engine, abyssal_engine_status status)
{
	engine_transient* transient = &(engine->transient);
	transient->status = status;
	if(transient->warned)
		return;
	transient->warned = 1u;
	engine_log(engine, ABYSSAL_LOG_WARNING, "transient uniform ring: cannot grow to the size the frames ask (%s), requests above %" PRIu64
	           " bytes per segment are refused", abyssalReturnCodeToString(status), transient->ring.segment_bytes);
}

void engine_transient_materialize(abyssal_engine* engine)
{
	engine_transient* transient = &(engine->transient);
	transient_buffer* buffer = NULL;
	if(NULL != transient->buffer || !renderer_has_device(engine->renderer))
		return;
	// The estimate is replaced by the driver size / l'estimation est remplacée par la taille du driver
	memory_release(accounting_of(engine), MEMORY_CATEGORY_STAGING, transient->estimate_bytes);
	transient->estimate_bytes = 0;
	if(engine->caps_ready)
		transient_ring_set_alignment(&(transient->ring), engine->caps.binding.min_uniform_offset_alignment);
	const abyssal_engine_status status = create_buffer(engine, transient->ring.segment_bytes, &buffer);
	if(RETURN_SUCCESS != status)
	{
		// Requests are refused; the first refusal makes the next frame_begin try again (as a growth)
		// Requêtes refusées ; le premier refus fait réessayer le frame_begin suivant (comme une croissance)
		if(MEMORY_BUDGET_EXCEEDED_EXCEPTION == status)
			memory_count_refusal(accounting_of(engine));
		transient_ring_clear_storage(&(transient->ring));
		engine_log(engine, ABYSSAL_LOG_ERROR, "transient uniform ring: buffer not created (%s): requests refused until a growth succeeds", abyssalReturnCodeToString(status));
		report_failure(engine, status);
		return;
	}
	set_view(transient, buffer);
}

void engine_transient_frame_begin(abyssal_engine* engine, abyssal_engine_frame_info* info)
{
	engine_transient* transient = &(engine->transient);
	transient_ring* ring = &(transient->ring);
	uint64_t target = 0;
	const int refused_before = 0u != ring->frame_refused;
	transient->grew = 0;
	if(ring->used > transient->high_water)
		transient->high_water = ring->used; // the previous frame / la frame précédente
	// The fence of this slot was waited: its segment is free (A.3) / la fence du créneau est passée
	transient_ring_begin_frame(ring, renderer_frame_slot(engine->renderer));
	if(!ring->growth_enabled)
	{
		// Fixed size: a refusal of the previous frame is reported, nothing grows / taille fixe
		transient->status = refused_before ? TRANSIENT_RING_EXHAUSTED_EXCEPTION : RETURN_SUCCESS;
	}
	else if(!ring->pending_growth)
		transient->status = RETURN_SUCCESS;
	else if(renderer_has_device(engine->renderer) && transient_ring_should_attempt(ring, info->frame_index))
	{
		abyssal_engine_status status = RETURN_SUCCESS;
		switch(transient_ring_plan_growth(ring, &target))
		{
		case TRANSIENT_RING_GROWTH_OK:
			status = engine_transient_grow(engine, target);
			break;
		case TRANSIENT_RING_GROWTH_CEILING:
			status = TRANSIENT_RING_EXHAUSTED_EXCEPTION;
			break;
		default:
			break;
		}
		if(RETURN_SUCCESS == status)
		{
			transient->status = RETURN_SUCCESS;
			transient->warned = 0;
			transient->grew = 1u;
		}
		else
		{
			if(MEMORY_BUDGET_EXCEEDED_EXCEPTION == status)
				memory_count_refusal(accounting_of(engine));
			transient_ring_growth_failed(ring, info->frame_index);
			report_failure(engine, status);
		}
	}
	info->transient_status = transient->status;
}

void engine_transient_frame_stats(const abyssal_engine* engine, abyssal_engine_frame_stats* stats)
{
	const engine_transient* transient = &(engine->transient);
	stats->transient_used = transient->ring.used;
	stats->transient_refused = transient->ring.frame_refused;
	stats->transient_grew = transient->grew;
}

abyssal_engine_status engine_core_reserve_transient(abyssal_engine* engine, uint64_t bytes_per_segment)
{
	engine_transient* transient = &(engine->transient);
	transient_ring* ring = &(transient->ring);
	const uint64_t wanted = transient_ring_round_segment(bytes_per_segment);
	if(bytes_per_segment > ring->max_segment_bytes || wanted > ring->max_segment_bytes)
		return TRANSIENT_RING_EXHAUSTED_EXCEPTION;
	if(NULL != transient->buffer && wanted <= ring->segment_bytes)
		return RETURN_SUCCESS; // already large enough / déjà assez grand
	if(!renderer_has_device(engine->renderer))
	{
		// Counted now, applied with the device / compté maintenant, appliqué avec le device
		const uint64_t bytes = wanted * (uint64_t)ring->segment_count;
		if(wanted <= ring->segment_bytes)
			return RETURN_SUCCESS;
		if(!memory_reserve(accounting_of(engine), MEMORY_CATEGORY_STAGING, bytes))
			return engine_fail(engine, CREATE_RETURN_INFO(MEMORY_BUDGET_EXCEEDED_EXCEPTION));
		memory_commit(accounting_of(engine), MEMORY_CATEGORY_STAGING, bytes, bytes);
		memory_release(accounting_of(engine), MEMORY_CATEGORY_STAGING, transient->estimate_bytes);
		transient->estimate_bytes = bytes;
		ring->segment_bytes = wanted;
		ring->grow_count++;
		return RETURN_SUCCESS;
	}
	const abyssal_engine_status status = engine_transient_grow(engine, wanted);
	if(RETURN_SUCCESS == status)
	{
		transient->status = RETURN_SUCCESS;
		transient->warned = 0;
	}
	return status;
}

void engine_transient_budget_changed(abyssal_engine* engine)
{
	transient_ring_request_retry(&(engine->transient.ring));
}

void engine_transient_teardown(abyssal_engine* engine)
{
	engine_transient* transient = &(engine->transient);
	if(NULL != transient->buffer)
		release_buffer(engine, transient->buffer); // the device is idle / le device est inactif
	set_view(transient, NULL);
	memory_release(accounting_of(engine), MEMORY_CATEGORY_STAGING, transient->estimate_bytes);
	transient->estimate_bytes = 0;
}
