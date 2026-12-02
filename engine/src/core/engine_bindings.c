/**
 * @file    engine_bindings.c
 * @brief   Binding sets, set layout cache wiring and extensible descriptor
 *          pools (see engine_bindings.h).
 *
 * @par Français
 *          Binding sets, cache des layouts de sets et pools de descripteurs
 *          extensibles.
 *
 * @note    Abyssal Engine
 */

#include <inttypes.h>
#include <string.h>

#include "core/engine_bindings.h"
#include "core/engine_core.h"
#include "rendering/description/binding_set_description.h"

/** Descriptor writes built per renderer call (stack batch). */
#define BINDING_WRITES_PER_CALL 16u

/** Limits every Vulkan device guarantees (spec minimum / maximum required values): used before the device exists. */
#define BINDING_SAFE_OFFSET_ALIGNMENT 256u        /**< Largest allowed min*BufferOffsetAlignment. */
#define BINDING_SAFE_UNIFORM_RANGE    16384u      /**< Smallest allowed maxUniformBufferRange. */
#define BINDING_SAFE_STORAGE_RANGE    (1u << 27)  /**< Smallest allowed maxStorageBufferRange. */

static const char* name_of(const char* debug_name)
{
	return (NULL != debug_name) ? debug_name : "unnamed";
}

/* ------------------------------------------------------------------ */
/* Set layout references                                               */
/* ------------------------------------------------------------------ */

/** One reference less; the last one destroys the Vulkan object and frees the cache slot (every user of it
 *  is already finished on the GPU: refs drop in retire handlers, rollbacks and teardown only). */
static void release_layout(abyssal_engine* engine, set_layout_entry* layout)
{
	if(NULL == layout || !set_layout_cache_release(&(engine->set_layouts), layout))
		return;
	renderer_release_set_layout(engine->renderer, set_layout_cache_backend(&(engine->set_layouts), layout));
	set_layout_cache_reclaim(&(engine->set_layouts), layout);
}

abyssal_engine_status engine_bindings_acquire_pipeline_layouts(abyssal_engine* engine, pipeline_entry* entry)
{
	set_layout_key key;
	uint32_t s = 0;
	memset(entry->set_layouts, 0, sizeof(entry->set_layouts));
	for(s = 0; s < entry->desc.layout.set_layout_count; s++)
	{
		abyssal_engine_status status = set_layout_key_build(&(entry->desc.layout.set_layouts[s]), &key);
		if(RETURN_SUCCESS == status)
			status = set_layout_cache_acquire(&(engine->set_layouts), &key, &(entry->set_layouts[s]));
		else
			status = GRAPHICS_PIPELINE_LAYOUT_EXCEPTION; // validated layouts always build / un layout validé se construit
		if(RETURN_SUCCESS != status)
		{
			entry->set_layouts[s] = NULL;
			engine_bindings_release_pipeline_layouts(engine, entry);
			return status;
		}
	}
	return RETURN_SUCCESS;
}

void engine_bindings_release_pipeline_layouts(abyssal_engine* engine, pipeline_entry* entry)
{
	uint32_t s = 0;
	for(s = 0; s < ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS; s++)
	{
		release_layout(engine, entry->set_layouts[s]);
		entry->set_layouts[s] = NULL;
	}
}

/* ------------------------------------------------------------------ */
/* Descriptor pools (extensible list)                                  */
/* ------------------------------------------------------------------ */

static renderer_descriptor_pool* pool_backend(const abyssal_engine* engine, descriptor_pool_record* record)
{
	/* record is mutable: backend lives in the same allocation and is written by the renderer. */
	return (renderer_descriptor_pool*)((unsigned char*)record + engine->descriptor_pools.backend_offset);
}

/** Destroy a pool without any set (its sets were freed after the GPU finished). Never allocates. */
static void destroy_pool(abyssal_engine* engine, descriptor_pool_record* record)
{
	engine_descriptor_pools* pools = &(engine->descriptor_pools);
	descriptor_pool_record** link = &(pools->head);
	while(NULL != *link && *link != record)
		link = &((*link)->next);
	if(NULL != *link)
		*link = record->next;
	if(descriptor_pool_is_empty(&(record->used)))
		pools->empty--;
	pools->count--;
	renderer_release_descriptor_pool(engine->renderer, pool_backend(engine, record));
	engine_memory_free(&(engine->memory), MEMORY_CATEGORY_HOST, record, pools->record_size, ENGINE_MEMORY_DEFAULT_ALIGNMENT);
}

static void pool_take(abyssal_engine* engine, descriptor_pool_record* record, const descriptor_pool_counts* need)
{
	if(descriptor_pool_is_empty(&(record->used)))
		engine->descriptor_pools.empty--;
	descriptor_pool_take(&(record->used), need);
	engine->descriptor_pools.sets++;
}

/** A set of need goes back to record; an emptied pool is destroyed beyond the empty pools kept. */
static void pool_give(abyssal_engine* engine, descriptor_pool_record* record, const descriptor_pool_counts* need)
{
	engine_descriptor_pools* pools = &(engine->descriptor_pools);
	descriptor_pool_give(&(record->used), need);
	pools->sets--;
	if(!descriptor_pool_is_empty(&(record->used)))
		return;
	pools->empty++;
	if(pools->empty > engine->tuning.descriptor_pools_empty_kept)
		destroy_pool(engine, record);
}

/** Need of one set of layout. */
static void need_of(const set_layout_entry* layout, descriptor_pool_counts* need)
{
	descriptor_pool_need(layout->key.type_counts, need);
}

/**
 * Allocate a descriptor set of layout into backend: first pool with room, else a new pool (EXTENSIBLE,
 * creation path). On failure nothing is kept. *out_pool receives the pool.
 */
static abyssal_engine_status allocate_set(abyssal_engine* engine, set_layout_entry* layout, renderer_binding_set* backend,
                                          descriptor_pool_record** out_pool)
{
	engine_descriptor_pools* pools = &(engine->descriptor_pools);
	renderer_set_layout* layout_backend = set_layout_cache_backend(&(engine->set_layouts), layout);
	descriptor_pool_counts need;
	descriptor_pool_counts capacity;
	descriptor_pool_record* record = NULL;
	int full = 0;
	need_of(layout, &need);
	for(record = pools->head; NULL != record; record = record->next)
	{
		if(!descriptor_pool_fits(&(record->capacity), &(record->used), &need))
			continue;
		AbyssalReturnInfo info = renderer_binding_set_allocate(engine->renderer, backend, pool_backend(engine, record), layout_backend, &full);
		if(RETURN_SUCCESS != info.code)
			return engine_fail(engine, info);
		if(!full)
		{
			pool_take(engine, record, &need);
			*out_pool = record;
			return RETURN_SUCCESS;
		}
	}
	// No pool has room: a new one, sized for the default sets or for this larger set
	// Aucun pool n'a de place : un nouveau, dimensionné pour les sets par défaut ou pour ce set plus grand
	descriptor_pool_size_for(&need, engine->tuning.descriptor_pool_sets, engine->tuning.descriptor_pool_descriptors_per_set, &capacity);
	record = (descriptor_pool_record*)engine_memory_alloc(&(engine->memory), MEMORY_CATEGORY_HOST, pools->record_size,
	                                                      ENGINE_MEMORY_DEFAULT_ALIGNMENT);
	if(NULL == record)
		return engine_fail(engine, CREATE_RETURN_INFO(MEMORY_ALLOCATION_EXCEPTION));
	memset(record, 0, pools->record_size);
	record->capacity = capacity;
	AbyssalReturnInfo info = renderer_descriptor_pool_create(engine->renderer, pool_backend(engine, record), &capacity);
	if(RETURN_SUCCESS != info.code)
	{
		engine_memory_free(&(engine->memory), MEMORY_CATEGORY_HOST, record, pools->record_size, ENGINE_MEMORY_DEFAULT_ALIGNMENT);
		return engine_fail(engine, info);
	}
	record->next = pools->head;
	pools->head = record;
	pools->count++;
	pools->empty++;
	info = renderer_binding_set_allocate(engine->renderer, backend, pool_backend(engine, record), layout_backend, &full);
	if(RETURN_SUCCESS != info.code || full)
	{
		destroy_pool(engine, record);
		return engine_fail(engine, (RETURN_SUCCESS != info.code) ? info : CREATE_RETURN_INFO(GPU_OUT_OF_MEMORY_EXCEPTION));
	}
	pool_take(engine, record, &need);
	*out_pool = record;
	return RETURN_SUCCESS;
}

/** Free a descriptor set (the GPU finished with it) back to its pool. Never allocates. */
static void free_set(abyssal_engine* engine, renderer_binding_set* backend, descriptor_pool_record* record, const set_layout_entry* layout)
{
	descriptor_pool_counts need;
	need_of(layout, &need);
	renderer_release_binding_set(engine->renderer, backend);
	pool_give(engine, record, &need);
}

/* ------------------------------------------------------------------ */
/* Entries: resources and descriptor writes                            */
/* ------------------------------------------------------------------ */

/** Buffer limits to check ranges with: the device's, or the values every device guarantees. */
static void range_limits(const abyssal_engine* engine, binding_device_limits* limits)
{
	if(engine->caps_ready)
	{
		*limits = engine->caps.binding;
		return;
	}
	limits->min_uniform_offset_alignment = BINDING_SAFE_OFFSET_ALIGNMENT;
	limits->min_storage_offset_alignment = BINDING_SAFE_OFFSET_ALIGNMENT;
	limits->max_uniform_range = BINDING_SAFE_UNIFORM_RANGE;
	limits->max_storage_range = BINDING_SAFE_STORAGE_RANGE;
}

/** Check one buffer entry of type against the live buffer it names. */
static abyssal_engine_status check_buffer_entry(const abyssal_engine* engine, abyssal_engine_descriptor_type type,
                                                const abyssal_engine_binding_set_entry* named, const binding_device_limits* limits)
{
	uint32_t index = 0;
	if(ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC == type && 0u == named->buffer.id)
	{
		// The transient ring: offset 0 (entries check), the range a shader reads per dynamic offset
		// L'anneau transitoire : décalage 0, la plage lue par décalage dynamique
		return (named->range <= limits->max_uniform_range) ? RETURN_SUCCESS : GRAPHICS_BINDING_SET_EXCEPTION;
	}
	if(!buffer_store_find(&(engine->buffers), named->buffer, &index))
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	const buffer_entry* buffer = buffer_store_entry(&(engine->buffers), index);
	if(BUFFER_STATE_FAILED == buffer->state)
		return GRAPHICS_BUFFER_UNREADY_EXCEPTION;
	const uint32_t usage = (ABYSSAL_DESCRIPTOR_STORAGE_BUFFER == type) ? ABYSSAL_BUFFER_USAGE_STORAGE : ABYSSAL_BUFFER_USAGE_UNIFORM;
	if(0u == (buffer->usage & usage))
		return GRAPHICS_BINDING_SET_EXCEPTION;
	// A DYNAMIC buffer has one copy per frame: only a dynamic descriptor can follow it / une copie par frame
	if(ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC != type && ABYSSAL_UPDATE_STATIC != buffer->update_rate)
		return GRAPHICS_BINDING_SET_EXCEPTION;
	return binding_buffer_range_check(type, buffer->size, named->offset, named->range, limits);
}

/** Check every entry (already structurally valid for key) against the resources it names. */
static abyssal_engine_status check_resources(const abyssal_engine* engine, const set_layout_key* key,
                                             const abyssal_engine_binding_set_entry* entries, uint32_t count)
{
	binding_device_limits limits;
	uint32_t i = 0;
	uint32_t index = 0;
	range_limits(engine, &limits);
	for(i = 0; i < count; i++)
	{
		const abyssal_engine_binding_set_entry* named = &(entries[i]);
		const abyssal_engine_descriptor_type type = key->bindings[set_layout_key_find(key, named->binding)].type;
		abyssal_engine_status status = RETURN_SUCCESS;
		switch(type)
		{
		case ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER:
		case ABYSSAL_DESCRIPTOR_STORAGE_BUFFER:
		case ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC:
			status = check_buffer_entry(engine, type, named, &limits);
			break;
		default:
			if(0u != named->texture.id)
			{
				if(!texture_store_find(&(engine->textures), named->texture, &index))
					return RESOURCE_INVALID_HANDLE_EXCEPTION;
				const texture_entry* texture = texture_store_entry(&(engine->textures), index);
				if(DEVICE_OBJECT_FAILED == texture->state)
					return GRAPHICS_RESOURCE_UNREADY_EXCEPTION;
				if(0u == (texture->desc.usage & ABYSSAL_TEXTURE_USAGE_SAMPLED))
					return GRAPHICS_BINDING_SET_EXCEPTION;
			}
			if(0u != named->sampler.id)
			{
				if(!sampler_store_find(&(engine->samplers), named->sampler, &index))
					return RESOURCE_INVALID_HANDLE_EXCEPTION;
				if(DEVICE_OBJECT_FAILED == sampler_store_entry(&(engine->samplers), index)->state)
					return GRAPHICS_RESOURCE_UNREADY_EXCEPTION;
			}
			break;
		}
		if(RETURN_SUCCESS != status)
			return status;
	}
	return RETURN_SUCCESS;
}

/** Every resource named by storage has its GPU part (device present). */
static abyssal_engine_status resources_ready(const abyssal_engine* engine, const binding_set_storage* storage)
{
	uint32_t i = 0;
	uint32_t index = 0;
	if(storage->uses_ring && NULL == engine->transient.view.buffer)
		return TRANSIENT_RING_EXHAUSTED_EXCEPTION; // no ring buffer to name / aucun anneau à nommer
	for(i = 0; i < storage->entry_count; i++)
	{
		const abyssal_engine_binding_set_entry* named = &(storage->entries[i]);
		if(0u != named->buffer.id)
		{
			if(!buffer_store_find(&(engine->buffers), named->buffer, &index))
				return RESOURCE_INVALID_HANDLE_EXCEPTION;
			if(BUFFER_STATE_READY != buffer_store_entry(&(engine->buffers), index)->state)
				return GRAPHICS_BUFFER_UNREADY_EXCEPTION;
		}
		if(0u != named->texture.id)
		{
			if(!texture_store_find(&(engine->textures), named->texture, &index))
				return RESOURCE_INVALID_HANDLE_EXCEPTION;
			if(DEVICE_OBJECT_READY != texture_store_entry(&(engine->textures), index)->state)
				return GRAPHICS_RESOURCE_UNREADY_EXCEPTION;
		}
		if(0u != named->sampler.id)
		{
			if(!sampler_store_find(&(engine->samplers), named->sampler, &index))
				return RESOURCE_INVALID_HANDLE_EXCEPTION;
			if(DEVICE_OBJECT_READY != sampler_store_entry(&(engine->samplers), index)->state)
				return GRAPHICS_RESOURCE_UNREADY_EXCEPTION;
		}
	}
	return RETURN_SUCCESS;
}

/** 1 when storage names a RENDER_TARGET texture (API v14: checked at every bind). */
static uint8_t storage_names_render_target(const abyssal_engine* engine, const binding_set_storage* storage)
{
	uint32_t i = 0;
	uint32_t index = 0;
	for(i = 0; i < storage->entry_count; i++)
	{
		const abyssal_engine_binding_set_entry* named = &(storage->entries[i]);
		if(0u != named->texture.id && texture_store_find(&(engine->textures), named->texture, &index)
		   && 0u != (texture_store_entry(&(engine->textures), index)->desc.usage & ABYSSAL_TEXTURE_USAGE_RENDER_TARGET))
			return 1u;
	}
	return 0u;
}

/** Write every descriptor of storage (resources ready) into backend, in stack batches. */
static void write_descriptors(abyssal_engine* engine, const set_layout_key* key, const binding_set_storage* storage,
                              renderer_binding_set* backend)
{
	renderer_descriptor_write writes[BINDING_WRITES_PER_CALL];
	uint32_t done = 0;
	uint32_t index = 0;
	while(done < storage->entry_count)
	{
		uint32_t n = 0;
		memset(writes, 0, sizeof(writes));
		for(n = 0; n < BINDING_WRITES_PER_CALL && done + n < storage->entry_count; n++)
		{
			const abyssal_engine_binding_set_entry* named = &(storage->entries[done + n]);
			renderer_descriptor_write* write = &(writes[n]);
			write->binding = named->binding;
			write->array_element = named->array_element;
			write->type = key->bindings[set_layout_key_find(key, named->binding)].type;
			write->offset = named->offset;
			write->range = named->range;
			if(0u != named->buffer.id && buffer_store_find(&(engine->buffers), named->buffer, &index))
				write->buffer = buffer_store_backend(&(engine->buffers), index); // DYNAMIC: copy 0 / copie 0
			else if(ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC == write->type)
				write->buffer = engine->transient.view.buffer; // the transient ring / l'anneau
			if(0u != named->texture.id && texture_store_find(&(engine->textures), named->texture, &index))
				write->texture = texture_store_backend(&(engine->textures), index);
			if(0u != named->sampler.id && sampler_store_find(&(engine->samplers), named->sampler, &index))
				write->sampler = sampler_store_backend(&(engine->samplers), index);
		}
		renderer_binding_set_write(engine->renderer, backend, writes, n);
		done += n;
	}
}

/**
 * Give binding set `slot` its descriptor set (device present): resources ready, set from the pools,
 * descriptors written, READY (ring users linked). On failure nothing is kept.
 */
static abyssal_engine_status materialize_set(abyssal_engine* engine, uint32_t slot)
{
	binding_set_entry* entry = binding_set_store_entry(&(engine->binding_sets), slot);
	renderer_binding_set* backend = binding_set_store_backend(&(engine->binding_sets), slot);
	abyssal_engine_status status = resources_ready(engine, &(entry->storage));
	if(RETURN_SUCCESS != status)
		return status;
	if(RETURN_SUCCESS != (status = allocate_set(engine, entry->layout, backend, &(entry->pool))))
		return status;
	write_descriptors(engine, &(entry->layout->key), &(entry->storage), backend);
	binding_set_store_set_state(&(engine->binding_sets), entry, DEVICE_OBJECT_READY);
	if(entry->storage.uses_ring)
		binding_set_store_link_ring(&(engine->binding_sets), entry);
	entry->validated_epoch = 0; // liveness re-checked at the next bind / revérifiée au prochain bind
	return RETURN_SUCCESS;
}

/** Final release of a binding set: descriptor set (when READY), entries, layout reference, slot. Never allocates. */
static void release_destroyed_set(abyssal_engine* engine, uint32_t slot)
{
	binding_set_entry* entry = binding_set_store_entry(&(engine->binding_sets), slot);
	set_layout_entry* layout = entry->layout;
	if(DEVICE_OBJECT_READY == entry->state && NULL != entry->pool)
		free_set(engine, binding_set_store_backend(&(engine->binding_sets), slot), entry->pool, layout);
	entry->pool = NULL;
	binding_set_store_free_storage(&(engine->binding_sets), &(entry->storage));
	binding_set_store_reclaim(&(engine->binding_sets), slot);
	release_layout(engine, layout);
}

/** Exchange two backend parts of binding sets byte by byte (no buffer: the part size is the backend's). */
static void swap_parts(renderer_binding_set* a, renderer_binding_set* b)
{
	unsigned char* x = (unsigned char*)a;
	unsigned char* y = (unsigned char*)b;
	const size_t size = renderer_binding_set_size();
	size_t i = 0;
	for(i = 0; i < size; i++)
	{
		const unsigned char t = x[i];
		x[i] = y[i];
		y[i] = t;
	}
}

/* ------------------------------------------------------------------ */
/* Retire handlers                                                     */
/* ------------------------------------------------------------------ */

static void retire_binding_set(void* context, retire_link* link)
{
	release_destroyed_set((abyssal_engine*)context, binding_set_store_entry_of_link(link)->slot);
}

static void release_retiree(abyssal_engine* engine, binding_set_retiree* retiree)
{
	renderer_release_binding_set(engine->renderer, binding_set_store_retiree_backend(&(engine->binding_sets), retiree));
	pool_give(engine, retiree->pool, &(retiree->need));
	binding_set_store_free_retiree(&(engine->binding_sets), retiree);
}

static void retire_binding_set_retiree(void* context, retire_link* link)
{
	release_retiree((abyssal_engine*)context, binding_set_store_retiree_of_link(link));
}

void engine_bindings_init(abyssal_engine* engine)
{
	engine_descriptor_pools* pools = &(engine->descriptor_pools);
	const size_t alignment = ENGINE_MEMORY_DEFAULT_ALIGNMENT;
	// No allocation until the first binding set / pipeline / aucune allocation avant le premier usage
	set_layout_cache_init(&(engine->set_layouts), &(engine->memory), renderer_set_layout_size(), engine->tuning.pool_chunk_slots);
	binding_set_store_init(&(engine->binding_sets), &(engine->memory), renderer_binding_set_size(), engine->tuning.pool_chunk_slots);
	memset(pools, 0, sizeof(*pools));
	pools->backend_offset = (sizeof(descriptor_pool_record) + (alignment - 1u)) & ~(alignment - 1u);
	pools->record_size = pools->backend_offset + renderer_descriptor_pool_size();
	// Starts at 1: a zeroed binding set (validated_epoch 0) is always re-checked / commence à 1
	engine->destroy_epoch = 1u;
	retire_queue_set_handler(&(engine->retire), RETIRE_KIND_BINDING_SET, retire_binding_set);
	retire_queue_set_handler(&(engine->retire), RETIRE_KIND_BINDING_SET_RETIREE, retire_binding_set_retiree);
}

/* ------------------------------------------------------------------ */
/* Public operations                                                   */
/* ------------------------------------------------------------------ */

/** The layout of desc (explicit, or set set_index of a live pipeline) as a cache reference. */
static abyssal_engine_status resolve_layout(abyssal_engine* engine, const abyssal_engine_binding_set_desc* desc, set_layout_key* key,
                                            set_layout_entry** shared)
{
	uint32_t slot = 0;
	*shared = NULL;
	if(NULL != desc->layout)
	{
		if(0u != desc->pipeline.id)
			return GRAPHICS_BINDING_SET_EXCEPTION; // one source only / une seule source
		const abyssal_engine_status status = set_layout_key_build(desc->layout, key);
		return (GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION == status || RETURN_SUCCESS == status) ? status
		                                                                                          : GRAPHICS_BINDING_SET_EXCEPTION;
	}
	if(!pipeline_store_find(&(engine->pipelines), desc->pipeline, &slot))
		return GRAPHICS_PIPELINE_HANDLE_EXCEPTION;
	const pipeline_entry* pipeline = pipeline_store_entry(&(engine->pipelines), slot);
	if(desc->set_index >= pipeline->desc.layout.set_layout_count)
		return GRAPHICS_BINDING_SET_EXCEPTION;
	*shared = pipeline->set_layouts[desc->set_index];
	*key = (*shared)->key;
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_core_create_binding_set(abyssal_engine* engine, const abyssal_engine_binding_set_desc* desc,
                                                     abyssal_engine_binding_set* out)
{
	set_layout_key key;
	set_layout_entry* layout = NULL;
	binding_set_storage storage;
	uint32_t slot = 0;
	// 1. validate: layout, entries, resources (nothing allocated) / valider
	if(desc->updatable > 1u)
		return GRAPHICS_BINDING_SET_EXCEPTION;
	abyssal_engine_status status = resolve_layout(engine, desc, &key, &layout);
	if(RETURN_SUCCESS != status)
		return status;
	if(RETURN_SUCCESS != (status = binding_entries_check(&key, desc->entries, desc->entry_count)))
		return status;
	if(RETURN_SUCCESS != (status = check_resources(engine, &key, desc->entries, desc->entry_count)))
		return status;
	// 2. layout reference (shared by content) / référence de layout (partagée par contenu)
	if(NULL != layout)
		set_layout_cache_add_ref(layout);
	else if(RETURN_SUCCESS != (status = set_layout_cache_acquire(&(engine->set_layouts), &key, &layout)))
		return engine_fail(engine, CREATE_RETURN_INFO(status));
	// 3. entries copy + slot (HOST) / copie des entrées + emplacement
	status = binding_set_store_build_storage(&(engine->binding_sets), &(layout->key), desc->entries, desc->entry_count, &storage);
	if(RETURN_SUCCESS == status
	   && RETURN_SUCCESS != (status = binding_set_store_add(&(engine->binding_sets), layout, &storage, desc->debug_name,
	                                                        (uint8_t)desc->updatable, &slot)))
		binding_set_store_free_storage(&(engine->binding_sets), &storage);
	if(RETURN_SUCCESS != status)
	{
		release_layout(engine, layout);
		return engine_fail(engine, CREATE_RETURN_INFO(status));
	}
	// The store took the entries (storage moved into the slot) / le store a pris les entrées
	binding_set_entry* created = binding_set_store_entry(&(engine->binding_sets), slot);
	created->names_render_target = storage_names_render_target(engine, &(created->storage));
	// 4. descriptor set now, or with the device / descriptor set maintenant, ou avec le device
	if(renderer_has_device(engine->renderer) && RETURN_SUCCESS != (status = materialize_set(engine, slot)))
	{
		binding_set_store_rollback(&(engine->binding_sets), slot); // entries released with the slot / entrées libérées avec l'emplacement
		release_layout(engine, layout);
		return status;
	}
	*out = binding_set_store_handle(&(engine->binding_sets), slot);
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_core_update_binding_set(abyssal_engine* engine, abyssal_engine_binding_set set,
                                                     const abyssal_engine_binding_set_entry* entries, uint32_t entry_count)
{
	binding_set_storage storage;
	uint32_t slot = 0;
	if(!binding_set_store_find(&(engine->binding_sets), set, &slot))
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	binding_set_entry* entry = binding_set_store_entry(&(engine->binding_sets), slot);
	if(!entry->updatable)
		return GRAPHICS_BINDING_SET_EXCEPTION;
	const set_layout_key* key = &(entry->layout->key);
	abyssal_engine_status status = binding_entries_check(key, entries, entry_count);
	if(RETURN_SUCCESS != status || RETURN_SUCCESS != (status = check_resources(engine, key, entries, entry_count)))
		return status;
	if(RETURN_SUCCESS != (status = binding_set_store_build_storage(&(engine->binding_sets), key, entries, entry_count, &storage)))
		return engine_fail(engine, CREATE_RETURN_INFO(status));
	if(DEVICE_OBJECT_READY != entry->state)
	{
		// PENDING: kept for the device; FAILED: a new attempt with the new entries (the old ones kept on failure)
		// PENDING : gardées pour le device ; FAILED : nouvel essai avec les nouvelles entrées
		binding_set_storage previous = entry->storage;
		entry->storage = storage;
		if(DEVICE_OBJECT_FAILED == entry->state && RETURN_SUCCESS != (status = materialize_set(engine, slot)))
		{
			entry->storage = previous;
			binding_set_store_free_storage(&(engine->binding_sets), &storage);
			return status;
		}
		binding_set_store_free_storage(&(engine->binding_sets), &previous);
		entry->validated_epoch = 0;
		entry->names_render_target = storage_names_render_target(engine, &(entry->storage));
		return RETURN_SUCCESS;
	}
	// READY: frames in flight keep the old descriptor set; a new one is written (creation path)
	// READY : les frames en vol gardent l'ancien descriptor set ; un nouveau est écrit
	binding_set_retiree* retiree = binding_set_store_new_retiree(&(engine->binding_sets));
	if(NULL == retiree)
	{
		binding_set_store_free_storage(&(engine->binding_sets), &storage);
		return engine_fail(engine, CREATE_RETURN_INFO(MEMORY_ALLOCATION_EXCEPTION));
	}
	renderer_binding_set* fresh = binding_set_store_retiree_backend(&(engine->binding_sets), retiree);
	descriptor_pool_record* fresh_pool = NULL;
	binding_set_storage previous = entry->storage;
	entry->storage = storage; // resources_ready / write_descriptors read the new entries
	status = resources_ready(engine, &storage);
	if(RETURN_SUCCESS == status)
		status = allocate_set(engine, entry->layout, fresh, &fresh_pool);
	if(RETURN_SUCCESS != status)
	{
		entry->storage = previous;
		binding_set_store_free_storage(&(engine->binding_sets), &storage);
		binding_set_store_free_retiree(&(engine->binding_sets), retiree);
		return status;
	}
	write_descriptors(engine, key, &storage, fresh);
	// Swap: the entry takes the new set, the retiree the old one / échange des descriptor sets
	swap_parts(binding_set_store_backend(&(engine->binding_sets), slot), fresh);
	retiree->pool = entry->pool;
	need_of(entry->layout, &(retiree->need));
	entry->pool = fresh_pool;
	retire_queue_push(&(engine->retire), &(retiree->retire), RETIRE_KIND_BINDING_SET_RETIREE, frame_serial_destroy_serial(&(engine->serials)));
	if(storage.uses_ring)
		binding_set_store_link_ring(&(engine->binding_sets), entry);
	else
		binding_set_store_unlink_ring(&(engine->binding_sets), entry);
	binding_set_store_free_storage(&(engine->binding_sets), &previous);
	entry->validated_epoch = 0;
	entry->names_render_target = storage_names_render_target(engine, &(entry->storage));
	return RETURN_SUCCESS;
}

void engine_bindings_rewrite_render_targets(abyssal_engine* engine)
{
	binding_set_store* store = &(engine->binding_sets);
	const uint32_t slots = resource_pool_slot_count(&(store->pool));
	uint32_t slot = 0;
	for(slot = 0; slot < slots; slot++)
	{
		if(!resource_pool_is_live(&(store->pool), slot))
			continue;
		binding_set_entry* entry = binding_set_store_entry(store, slot);
		if(!entry->names_render_target || DEVICE_OBJECT_READY != entry->state)
			continue;
		// A target without image keeps the old descriptors: the bind refuses the set until it has one
		// Une cible sans image garde les anciens descripteurs : le bind refuse le set jusque-là
		if(RETURN_SUCCESS != resources_ready(engine, &(entry->storage)))
			continue;
		// The device is idle (swapchain recreation): rewritten in place / device inactif : réécrit sur place
		write_descriptors(engine, &(entry->layout->key), &(entry->storage), binding_set_store_backend(store, slot));
		entry->validated_epoch = 0;
	}
}

abyssal_engine_status engine_core_destroy_binding_set(abyssal_engine* engine, abyssal_engine_binding_set set)
{
	uint32_t slot = 0;
	if(!binding_set_store_find(&(engine->binding_sets), set, &slot))
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	binding_set_entry* entry = binding_set_store_entry(&(engine->binding_sets), slot);
	// Handle stale at once; the open pass forgets it / poignée invalide tout de suite ; la passe l'oublie
	command_encoder_forget_binding_set(&(engine->encoder), entry);
	binding_set_store_unlink_ring(&(engine->binding_sets), entry);
	binding_set_store_defer(&(engine->binding_sets), slot);
	if(DEVICE_OBJECT_READY != entry->state || engine->retire_immediately)
		release_destroyed_set(engine, slot);
	else
		retire_queue_push_counted(&(engine->retire), &(entry->retire), RETIRE_KIND_BINDING_SET, frame_serial_destroy_serial(&(engine->serials)),
		                          MEMORY_CATEGORY_HOST, (uint64_t)entry->storage.size);
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_core_binding_set_status(const abyssal_engine* engine, abyssal_engine_binding_set set)
{
	uint32_t slot = 0;
	uint32_t i = 0;
	uint32_t index = 0;
	if(!binding_set_store_find(&(engine->binding_sets), set, &slot))
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	const binding_set_entry* entry = binding_set_store_entry(&(engine->binding_sets), slot);
	if(DEVICE_OBJECT_FAILED == entry->state)
		return entry->failure;
	for(i = 0; i < entry->storage.entry_count; i++)
	{
		const abyssal_engine_binding_set_entry* named = &(entry->storage.entries[i]);
		if((0u != named->buffer.id && !buffer_store_find(&(engine->buffers), named->buffer, &index))
		   || (0u != named->texture.id && !texture_store_find(&(engine->textures), named->texture, &index))
		   || (0u != named->sampler.id && !sampler_store_find(&(engine->samplers), named->sampler, &index)))
			return RESOURCE_INVALID_HANDLE_EXCEPTION;
	}
	return RETURN_SUCCESS;
}

/* ------------------------------------------------------------------ */
/* Device arrival, ring growth, teardown                               */
/* ------------------------------------------------------------------ */

void engine_bindings_materialize_pending(abyssal_engine* engine)
{
	binding_set_store* store = &(engine->binding_sets);
	const uint32_t count = resource_pool_slot_count(&(store->pool));
	uint32_t slot = 0;
	if(!renderer_has_device(engine->renderer))
		return;
	for(slot = 0; slot < count && 0u < store->pending_device; slot++)
	{
		if(!resource_pool_is_live(&(store->pool), slot))
			continue;
		binding_set_entry* entry = binding_set_store_entry(store, slot);
		if(DEVICE_OBJECT_PENDING != entry->state)
			continue;
		const abyssal_engine_status status = materialize_set(engine, slot);
		if(RETURN_SUCCESS == status)
			continue;
		if(MEMORY_BUDGET_EXCEEDED_EXCEPTION == status)
			memory_count_refusal(&(engine->memory.accounting));
		binding_set_store_set_state(store, entry, DEVICE_OBJECT_FAILED);
		entry->failure = status;
		engine_log(engine, ABYSSAL_LOG_ERROR, "binding set 0x%016" PRIx64 " (%s): creation on the device failed (%s), unusable until updated or destroyed",
		           binding_set_store_handle(store, slot).id, name_of(entry->debug_name), abyssalReturnCodeToString(status));
	}
}

abyssal_engine_status engine_bindings_prepare_ring_users(abyssal_engine* engine, void** prepared)
{
	binding_set_store* store = &(engine->binding_sets);
	binding_set_entry* entry = NULL;
	retire_link* head = NULL;
	retire_link** tail = &head;
	abyssal_engine_status status = RETURN_SUCCESS;
	*prepared = NULL;
	for(entry = store->ring_head; NULL != entry; entry = entry->ring_next)
	{
		binding_set_retiree* retiree = binding_set_store_new_retiree(store);
		if(NULL == retiree)
		{
			status = engine_fail(engine, CREATE_RETURN_INFO(MEMORY_ALLOCATION_EXCEPTION));
			break;
		}
		status = allocate_set(engine, entry->layout, binding_set_store_retiree_backend(store, retiree), &(retiree->pool));
		if(RETURN_SUCCESS != status)
		{
			binding_set_store_free_retiree(store, retiree);
			break;
		}
		need_of(entry->layout, &(retiree->need));
		// Chained through the retire link, not queued yet (ring list order) / chaînés par le maillon, pas encore en file
		*tail = &(retiree->retire);
		tail = &(retiree->retire.next);
	}
	if(RETURN_SUCCESS == status)
	{
		*prepared = head;
		return RETURN_SUCCESS;
	}
	// Undo: the new sets were never written nor used / annulation : sets neufs jamais écrits ni utilisés
	while(NULL != head)
	{
		retire_link* next = head->next;
		head->next = NULL;
		release_retiree(engine, binding_set_store_retiree_of_link(head));
		head = next;
	}
	return status;
}

void engine_bindings_commit_ring_users(abyssal_engine* engine, void* prepared)
{
	binding_set_store* store = &(engine->binding_sets);
	binding_set_entry* entry = NULL;
	retire_link* link = (retire_link*)prepared;
	const uint64_t serial = frame_serial_destroy_serial(&(engine->serials));
	for(entry = store->ring_head; NULL != entry && NULL != link; entry = entry->ring_next)
	{
		retire_link* next = link->next;
		binding_set_retiree* retiree = binding_set_store_retiree_of_link(link);
		renderer_binding_set* fresh = binding_set_store_retiree_backend(store, retiree);
		renderer_binding_set* current = binding_set_store_backend(store, entry->slot);
		descriptor_pool_record* fresh_pool = retiree->pool;
		link->next = NULL;
		// The view already names the new ring buffer / la vue nomme déjà le nouvel anneau
		write_descriptors(engine, &(entry->layout->key), &(entry->storage), fresh);
		swap_parts(current, fresh);
		retiree->pool = entry->pool;
		entry->pool = fresh_pool;
		// Frames in flight may still read the old set (and the old ring) / les frames en vol lisent encore l'ancien
		retire_queue_push(&(engine->retire), &(retiree->retire), RETIRE_KIND_BINDING_SET_RETIREE, serial);
		link = next;
	}
}

/** Teardown visitor: the Vulkan object of a layout still held (an internal bug, the device is idle). */
static void release_layout_object(void* context, set_layout_entry* layout)
{
	abyssal_engine* engine = (abyssal_engine*)context;
	renderer_release_set_layout(engine->renderer, set_layout_cache_backend(&(engine->set_layouts), layout));
}

void engine_bindings_teardown(abyssal_engine* engine)
{
	binding_set_store* store = &(engine->binding_sets);
	const uint32_t count = resource_pool_slot_count(&(store->pool));
	uint32_t slot = 0;
	for(slot = 0; slot < count; slot++)
	{
		if(!resource_pool_is_live(&(store->pool), slot))
			continue;
		binding_set_entry* entry = binding_set_store_entry(store, slot);
		set_layout_entry* layout = entry->layout;
		engine_log(engine, ABYSSAL_LOG_WARNING, "binding set 0x%016" PRIx64 " (%s) still alive at destroy: destroyed (leak)",
		           binding_set_store_handle(store, slot).id, name_of(entry->debug_name));
		binding_set_store_unlink_ring(store, entry);
		if(DEVICE_OBJECT_READY == entry->state && NULL != entry->pool)
			free_set(engine, binding_set_store_backend(store, slot), entry->pool, layout); // the device is idle / device inactif
		entry->pool = NULL;
		binding_set_store_free_storage(store, &(entry->storage));
		binding_set_store_remove(store, slot);
		release_layout(engine, layout);
	}
	binding_set_store_destroy(store);
	// Every set is back: the pools go, then the layouts nobody holds any more
	// Tous les sets sont rendus : les pools partent, puis les layouts que plus personne ne tient
	while(NULL != engine->descriptor_pools.head)
		destroy_pool(engine, engine->descriptor_pools.head);
	set_layout_cache_for_each(&(engine->set_layouts), release_layout_object, engine);
	set_layout_cache_destroy(&(engine->set_layouts));
}
