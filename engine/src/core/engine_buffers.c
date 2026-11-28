/**
 * @file    engine_buffers.c
 * @brief   Buffers through the central resource lifecycle, uploads, DYNAMIC
 *          copies (see engine_buffers.h).
 *
 * @par Français
 *          Buffers via le cycle de vie central, envois, copies DYNAMIC.
 *
 * @note    Abyssal Engine
 */

#include <inttypes.h>
#include <string.h>

#include "core/engine_buffers.h"
#include "core/engine_textures.h"
#include "core/frame/engine_frame.h"
#include "rendering/description/buffer_description.h"

/* ------------------------------------------------------------------ */
/* GPU part of a buffer and staging uploads                            */
/* ------------------------------------------------------------------ */

static memory_accounting* accounting_of(abyssal_engine* engine)
{
	return &(engine->memory.accounting);
}

/**
 * Create a renderer buffer and its memory with the two-phase accounting:
 * prepare (driver size known) -> reserve -> bind memory -> commit; every
 * failure undoes what was done (nothing kept, failure counted).
 */
abyssal_engine_status engine_create_gpu_buffer(abyssal_engine* engine, renderer_buffer* backend, const renderer_buffer_desc* desc,
                                               memory_category category, uint64_t* logical)
{
	AbyssalReturnInfo info = renderer_buffer_prepare(engine->renderer, backend, desc, logical);
	if(RETURN_SUCCESS != info.code)
	{
		memory_note_failure(accounting_of(engine), category, MEMORY_FAILURE_GPU_DRIVER, desc->size);
		*logical = 0;
		return engine_fail(engine, info);
	}
	// Logical size (driver requirement) checked and counted BEFORE any GPU memory exists (S5)
	// Taille logique vérifiée et comptée AVANT toute mémoire GPU (S5)
	if(!memory_reserve(accounting_of(engine), category, *logical))
	{
		renderer_release_buffer(engine->renderer, backend);
		*logical = 0;
		return engine_fail(engine, CREATE_RETURN_INFO(MEMORY_BUDGET_EXCEEDED_EXCEPTION));
	}
	info = renderer_buffer_bind_memory(engine->renderer, backend);
	if(RETURN_SUCCESS != info.code)
	{
		renderer_release_buffer(engine->renderer, backend);
		memory_cancel(accounting_of(engine), category, *logical);
		memory_note_failure(accounting_of(engine), category, MEMORY_FAILURE_GPU_DRIVER, *logical);
		*logical = 0;
		return engine_fail(engine, info);
	}
	memory_commit(accounting_of(engine), category, *logical, *logical);
	return RETURN_SUCCESS;
}

/** Release the GPU part of a buffer (or staging) and its accounting. Never allocates. */
void engine_release_gpu_buffer(abyssal_engine* engine, renderer_buffer* backend, memory_category category, uint64_t* logical)
{
	renderer_release_buffer(engine->renderer, backend);
	memory_release(accounting_of(engine), category, *logical);
	*logical = 0;
}

/** Release an upload record: staging buffer, STAGING bytes, host record. */
static void release_upload(abyssal_engine* engine, buffer_upload* upload)
{
	engine_release_gpu_buffer(engine, buffer_store_upload_backend(&(engine->buffers), upload), MEMORY_CATEGORY_STAGING,
	                   &(upload->logical_bytes));
	buffer_store_free_upload(&(engine->buffers), upload);
}

/** Release a detached chain of uploads never recorded (the GPU never saw them). */
static void release_upload_chain(abyssal_engine* engine, buffer_upload* chain)
{
	while(NULL != chain)
	{
		buffer_upload* next = chain->next;
		release_upload(engine, chain);
		chain = next;
	}
}

/** Stage size bytes of data for entry at offset: copied at the head of the next recorded frame. */
static abyssal_engine_status queue_upload(abyssal_engine* engine, buffer_entry* entry, uint64_t offset, const void* data, uint64_t size)
{
	buffer_upload* upload = buffer_store_new_upload(&(engine->buffers));
	if(NULL == upload)
		return engine_fail(engine, CREATE_RETURN_INFO(MEMORY_ALLOCATION_EXCEPTION));
	renderer_buffer* staging = buffer_store_upload_backend(&(engine->buffers), upload);
	renderer_buffer_desc desc;
	desc.size = size;
	desc.usage = 0;
	desc.kind = RENDERER_BUFFER_STAGING;
	abyssal_engine_status status = engine_create_gpu_buffer(engine, staging, &desc, MEMORY_CATEGORY_STAGING, &(upload->logical_bytes));
	if(RETURN_SUCCESS != status)
	{
		buffer_store_free_upload(&(engine->buffers), upload);
		return status;
	}
	memcpy(renderer_buffer_mapped(staging, 0u), data, (size_t)size);
	upload->target = entry;
	upload->offset = offset;
	upload->size = size;
	buffer_store_push_upload(&(engine->buffers), upload);
	return RETURN_SUCCESS;
}

/**
 * Create the GPU part of buffer slot `slot` (device present) and give it its
 * first contents (data may be NULL). On failure nothing GPU-side is kept and
 * the entry is unchanged (still PENDING_DEVICE).
 */
static abyssal_engine_status materialize(abyssal_engine* engine, uint32_t slot, const void* data)
{
	buffer_entry* entry = buffer_store_entry(&(engine->buffers), slot);
	renderer_buffer* backend = buffer_store_backend(&(engine->buffers), slot);
	renderer_buffer_desc desc;
	uint32_t copy = 0;
	// The estimate reserved without device is replaced by the driver size / l'estimation est remplacée
	if(0u != entry->logical_bytes)
	{
		memory_release(accounting_of(engine), MEMORY_CATEGORY_GPU, entry->logical_bytes);
		entry->logical_bytes = 0;
	}
	desc.size = entry->size;
	desc.usage = entry->usage;
	desc.kind = (ABYSSAL_UPDATE_DYNAMIC == entry->update_rate) ? RENDERER_BUFFER_DYNAMIC : RENDERER_BUFFER_STATIC;
	abyssal_engine_status status = engine_create_gpu_buffer(engine, backend, &desc, MEMORY_CATEGORY_GPU, &(entry->logical_bytes));
	if(RETURN_SUCCESS != status)
		return status;
	if(RENDERER_BUFFER_DYNAMIC == desc.kind)
	{
		// Every frame copy starts equal (zero without data) / toutes les copies identiques
		for(copy = 0; copy < RENDERER_FRAMES_IN_FLIGHT; copy++)
		{
			unsigned char* target = (unsigned char*)renderer_buffer_mapped(backend, copy);
			if(NULL != data)
				memcpy(target, data, (size_t)entry->size);
			else
				memset(target, 0, (size_t)entry->size);
		}
	}
	else if(NULL != data)
	{
		void* mapped = renderer_buffer_mapped(backend, 0u);
		// Integrated GPU: written directly (never used by the GPU yet); otherwise staging copy
		// GPU intégré : écrit directement (jamais utilisé par le GPU) ; sinon copie par staging
		if(NULL != mapped)
			memcpy(mapped, data, (size_t)entry->size);
		else if(RETURN_SUCCESS != (status = queue_upload(engine, entry, 0u, data, entry->size)))
		{
			engine_release_gpu_buffer(engine, backend, MEMORY_CATEGORY_GPU, &(entry->logical_bytes));
			return status;
		}
	}
	buffer_store_set_state(&(engine->buffers), entry, BUFFER_STATE_READY);
	return RETURN_SUCCESS;
}

/** Release the GPU bytes of a buffer: its GPU buffer when READY, else the estimate reserved without device. */
static void release_gpu_part(abyssal_engine* engine, uint32_t slot)
{
	buffer_entry* entry = buffer_store_entry(&(engine->buffers), slot);
	if(BUFFER_STATE_READY == entry->state)
		engine_release_gpu_buffer(engine, buffer_store_backend(&(engine->buffers), slot), MEMORY_CATEGORY_GPU, &(entry->logical_bytes));
	else if(0u != entry->logical_bytes)
	{
		memory_release(accounting_of(engine), MEMORY_CATEGORY_GPU, entry->logical_bytes);
		entry->logical_bytes = 0;
	}
}

/** Final release of a destroyed buffer: GPU part (when it has one), CPU part, slot. Never allocates. */
static void release_destroyed_buffer(abyssal_engine* engine, uint32_t slot)
{
	release_gpu_part(engine, slot);
	buffer_store_reclaim(&(engine->buffers), slot);
}

/* ------------------------------------------------------------------ */
/* Retire handlers                                                     */
/* ------------------------------------------------------------------ */

static void retire_buffer(void* context, retire_link* link)
{
	release_destroyed_buffer((abyssal_engine*)context, buffer_store_entry_of_link(link)->slot);
}

static void retire_upload(void* context, retire_link* link)
{
	release_upload((abyssal_engine*)context, buffer_store_upload_of_link(link));
}

void engine_buffers_init(abyssal_engine* engine)
{
	// No allocation until the first buffer / aucune allocation avant le premier buffer
	buffer_store_init(&(engine->buffers), &(engine->memory), renderer_buffer_size(), engine->tuning.pool_chunk_slots);
	retire_queue_set_handler(&(engine->retire), RETIRE_KIND_BUFFER, retire_buffer);
	retire_queue_set_handler(&(engine->retire), RETIRE_KIND_UPLOAD, retire_upload);
}

/* ------------------------------------------------------------------ */
/* Public operations                                                   */
/* ------------------------------------------------------------------ */

/**
 * No device yet: reserve the GPU bytes now (size x copies: the driver size is
 * unknown until the device exists) so the budget refuses at creation, then
 * keep the data in a CPU copy (STAGING). On failure nothing is kept.
 */
static abyssal_engine_status reserve_without_device(abyssal_engine* engine, buffer_entry* entry, const void* data)
{
	const uint64_t copies = (ABYSSAL_UPDATE_DYNAMIC == entry->update_rate) ? (uint64_t)RENDERER_FRAMES_IN_FLIGHT : 1u;
	if(entry->size > UINT64_MAX / copies)
		return GRAPHICS_BUFFER_EXCEPTION;
	const uint64_t estimate = entry->size * copies;
	if(!memory_reserve(accounting_of(engine), MEMORY_CATEGORY_GPU, estimate))
		return engine_fail(engine, CREATE_RETURN_INFO(MEMORY_BUDGET_EXCEEDED_EXCEPTION));
	memory_commit(accounting_of(engine), MEMORY_CATEGORY_GPU, estimate, estimate);
	entry->logical_bytes = estimate;
	abyssal_engine_status status = buffer_store_alloc_shadow(&(engine->buffers), entry, data);
	if(RETURN_SUCCESS != status)
	{
		memory_release(accounting_of(engine), MEMORY_CATEGORY_GPU, estimate);
		entry->logical_bytes = 0;
		return engine_fail(engine, CREATE_RETURN_INFO(status));
	}
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_core_create_buffer(abyssal_engine* engine, const abyssal_engine_buffer_desc* desc,
                                                abyssal_engine_buffer* out)
{
	uint32_t slot = 0;
	// 1. validate (nothing allocated) / valider
	abyssal_engine_status status = buffer_desc_validate(desc);
	if(RETURN_SUCCESS != status)
		return status;
	// 2. slot + name copy (HOST) / emplacement + copie du nom
	if(RETURN_SUCCESS != (status = buffer_store_add(&(engine->buffers), desc, &slot)))
		return engine_fail(engine, CREATE_RETURN_INFO(status));
	buffer_entry* entry = buffer_store_entry(&(engine->buffers), slot);
	// 3. GPU part now, or CPU copy until the device exists / partie GPU, ou copie CPU sans device
	if(renderer_has_device(engine->renderer))
		status = materialize(engine, slot, desc->initial_data);
	else
		status = reserve_without_device(engine, entry, desc->initial_data);
	if(RETURN_SUCCESS != status)
	{
		// No handle was returned: slot freed without spending a generation / aucune poignée rendue
		buffer_store_rollback(&(engine->buffers), slot);
		return status;
	}
	*out = buffer_store_handle(&(engine->buffers), slot);
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_core_destroy_buffer(abyssal_engine* engine, abyssal_engine_buffer buffer)
{
	uint32_t slot = 0;
	if(!buffer_store_find(&(engine->buffers), buffer, &slot))
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	buffer_entry* entry = buffer_store_entry(&(engine->buffers), slot);
	// Handle stale at once; the open pass forgets it; staged copies never recorded are dropped
	// Poignée invalide tout de suite ; la passe l'oublie ; envois jamais enregistrés abandonnés
	command_encoder_forget_buffer(&(engine->encoder), entry);
	release_upload_chain(engine, buffer_store_take_uploads_of(&(engine->buffers), entry));
	buffer_store_unlink_dirty(&(engine->buffers), entry);
	buffer_store_defer(&(engine->buffers), slot);
	// Only a GPU part can be in use by frames in flight (A.4) / seule une partie GPU peut être en vol
	if(BUFFER_STATE_READY != entry->state || engine->retire_immediately)
		release_destroyed_buffer(engine, slot);
	else
		retire_queue_push_counted(&(engine->retire), &(entry->retire), RETIRE_KIND_BUFFER, frame_serial_destroy_serial(&(engine->serials)),
		                          MEMORY_CATEGORY_GPU, entry->logical_bytes);
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_core_update_buffer(abyssal_engine* engine, abyssal_engine_buffer buffer, uint64_t offset,
                                                const void* data, uint64_t size)
{
	uint32_t slot = 0;
	if(!buffer_store_find(&(engine->buffers), buffer, &slot))
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	buffer_entry* entry = buffer_store_entry(&(engine->buffers), slot);
	if(!buffer_range_valid(entry->size, offset, size))
		return GRAPHICS_BUFFER_EXCEPTION;
	const engine_frame_phase phase = engine->frame.phase;
	if(ABYSSAL_UPDATE_DYNAMIC == entry->update_rate)
	{
		// The copy of the current slot is free only between frame_begin (fence waited) and a pass
		// La copie du créneau courant n'est libre qu'entre frame_begin (fence attendue) et une passe
		if(ENGINE_FRAME_UPDATING != phase && ENGINE_FRAME_ACQUIRED != phase)
			return ENGINE_STATE_EXCEPTION;
	}
	else if(!engine_frame_allows_resources(engine))
		return ENGINE_STATE_EXCEPTION; // STATIC: staged before the frame records / avant l'enregistrement
	switch(entry->state)
	{
	case BUFFER_STATE_PENDING_DEVICE:
		memcpy(entry->shadow + offset, data, (size_t)size);
		return RETURN_SUCCESS;
	case BUFFER_STATE_FAILED:
		return GRAPHICS_BUFFER_UNREADY_EXCEPTION;
	default:
		break;
	}
	if(ABYSSAL_UPDATE_DYNAMIC == entry->update_rate)
	{
		// Frame path: direct write into the copy of this frame, no allocation
		// Chemin de frame : écriture directe dans la copie de la frame, sans allocation
		const uint32_t copy = renderer_frame_slot(engine->renderer);
		unsigned char* target = (unsigned char*)renderer_buffer_mapped(buffer_store_backend(&(engine->buffers), slot), copy);
		memcpy(target + offset, data, (size_t)size);
		buffer_store_mark_written(&(engine->buffers), entry, copy, offset, size);
		return RETURN_SUCCESS;
	}
	return queue_upload(engine, entry, offset, data, size);
}

abyssal_engine_status engine_core_buffer_status(const abyssal_engine* engine, abyssal_engine_buffer buffer)
{
	uint32_t slot = 0;
	if(!buffer_store_find(&(engine->buffers), buffer, &slot))
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	const buffer_entry* entry = buffer_store_entry(&(engine->buffers), slot);
	return (BUFFER_STATE_FAILED == entry->state) ? entry->failure : RETURN_SUCCESS;
}

/* ------------------------------------------------------------------ */
/* Device arrival, frame path, teardown                                */
/* ------------------------------------------------------------------ */

void engine_buffers_materialize_pending(abyssal_engine* engine)
{
	buffer_store* store = &(engine->buffers);
	const uint32_t count = resource_pool_slot_count(&(store->pool));
	uint32_t slot = 0;
	if(0u == store->pending_device || !renderer_has_device(engine->renderer))
		return;
	for(slot = 0; slot < count; slot++)
	{
		if(!resource_pool_is_live(&(store->pool), slot))
			continue;
		buffer_entry* entry = buffer_store_entry(store, slot);
		if(BUFFER_STATE_PENDING_DEVICE != entry->state)
			continue;
		const abyssal_engine_status status = materialize(engine, slot, entry->shadow);
		if(RETURN_SUCCESS != status)
		{
			// A refusal here is final: no creation call to retry / refus final : aucun appel à réessayer
			if(MEMORY_BUDGET_EXCEEDED_EXCEPTION == status)
				memory_count_refusal(accounting_of(engine));
			buffer_store_set_state(store, entry, BUFFER_STATE_FAILED);
			entry->failure = status;
			engine_log(engine, ABYSSAL_LOG_ERROR, "buffer 0x%016" PRIx64 " (%s): creation on the device failed (%s), unusable until destroyed",
			           buffer_store_handle(store, slot).id, (NULL != entry->debug_name) ? entry->debug_name : "unnamed",
			           abyssalReturnCodeToString(status));
		}
		buffer_store_free_shadow(store, entry);
	}
}

void engine_buffers_sync_dynamic(abyssal_engine* engine)
{
	buffer_store* store = &(engine->buffers);
	buffer_entry** link = &(store->dirty_head);
	uint32_t c = 0;
	if(NULL == store->dirty_head || !renderer_has_device(engine->renderer))
		return;
	const uint32_t copy = renderer_frame_slot(engine->renderer);
	while(NULL != *link)
	{
		buffer_entry* entry = *link;
		int stale = 0;
		if(entry->stale_begin[copy] != entry->stale_end[copy])
		{
			// The fence of this slot was waited: its copy is free to write / copie libre
			const renderer_buffer* backend = buffer_store_backend(store, entry->slot);
			unsigned char* target = (unsigned char*)renderer_buffer_mapped(backend, copy);
			const unsigned char* source = (const unsigned char*)renderer_buffer_mapped(backend, entry->last_copy);
			const uint64_t begin = entry->stale_begin[copy];
			memcpy(target + begin, source + begin, (size_t)(entry->stale_end[copy] - begin));
			entry->stale_begin[copy] = 0;
			entry->stale_end[copy] = 0;
		}
		for(c = 0; c < RENDERER_FRAMES_IN_FLIGHT; c++)
			stale |= entry->stale_begin[c] != entry->stale_end[c];
		if(stale)
		{
			link = &(entry->dirty_next);
			continue;
		}
		*link = entry->dirty_next; // every copy equal: leaves the list / toutes égales : sort de la liste
		entry->dirty = 0;
		entry->dirty_next = NULL;
	}
}

/** Record the copies of a detached chain and queue the records for retirement with the frame serial. */
static void record_chain(abyssal_engine* engine, buffer_upload* chain)
{
	buffer_store* store = &(engine->buffers);
	buffer_upload* upload = NULL;
	int first = 1;
	for(upload = chain; NULL != upload; upload = upload->next)
	{
		renderer_cmd_upload(engine->renderer, buffer_store_upload_backend(store, upload),
		                    buffer_store_backend(store, upload->target->slot), upload->offset, upload->size, first);
		first = 0;
	}
	renderer_cmd_upload_finish(engine->renderer);
	upload = chain;
	while(NULL != upload)
	{
		buffer_upload* next = upload->next;
		upload->next = NULL;
		// Released once the submit of this frame is finished / libéré après la soumission de la frame
		retire_queue_push_counted(&(engine->retire), &(upload->retire), RETIRE_KIND_UPLOAD, engine->frame.serial,
		                          MEMORY_CATEGORY_STAGING, upload->logical_bytes);
		upload = next;
	}
}

void engine_buffers_record_uploads(abyssal_engine* engine)
{
	if(0u == engine->buffers.upload_count)
		return;
	record_chain(engine, buffer_store_take_uploads(&(engine->buffers)));
}

AbyssalReturnInfo engine_buffers_submit_uploads(abyssal_engine* engine)
{
	renderer_frame_result result;
	memset(&result, 0, sizeof(result));
	if((0u == engine->buffers.upload_count && 0u == engine_textures_pending_uploads(engine)) || !renderer_has_device(engine->renderer))
		return CREATE_RETURN_INFO(RETURN_SUCCESS);
	AbyssalReturnInfo info = renderer_upload_begin(engine->renderer);
	if(RETURN_SUCCESS != info.code)
		return info; // kept pending for the next frame / gardés pour la frame suivante
	if(0u != engine->buffers.upload_count)
		record_chain(engine, buffer_store_take_uploads(&(engine->buffers)));
	engine_textures_record_uploads(engine); // texture uploads ride the same submit / même soumission
	info = renderer_upload_submit(engine->renderer, &result);
	// An upload submit is a submit: the slot fence will signal this frame's serial
	// Un envoi seul est une soumission : la fence du créneau signalera le numéro de cette frame
	if(result.submitted)
		frame_serial_submitted(&(engine->serials), result.slot);
	return info;
}

void engine_buffers_teardown(abyssal_engine* engine)
{
	buffer_store* store = &(engine->buffers);
	const uint32_t count = resource_pool_slot_count(&(store->pool));
	uint32_t slot = 0;
	release_upload_chain(engine, buffer_store_take_uploads(store));
	for(slot = 0; slot < count; slot++)
	{
		if(!resource_pool_is_live(&(store->pool), slot))
			continue;
		buffer_entry* entry = buffer_store_entry(store, slot);
		engine_log(engine, ABYSSAL_LOG_WARNING, "buffer 0x%016" PRIx64 " (%s) still alive at destroy: destroyed (leak)",
		           buffer_store_handle(store, slot).id, (NULL != entry->debug_name) ? entry->debug_name : "unnamed");
		// The device is idle / le device est inactif
		release_gpu_part(engine, slot);
		buffer_store_remove(store, slot);
	}
	buffer_store_destroy(store);
}
