/**
 * @file    engine_textures.c
 * @brief   Textures and samplers through the central resource lifecycle,
 *          texture uploads (see engine_textures.h).
 *
 * @par Français
 *          Textures et samplers via le cycle de vie central, envois.
 *
 * @note    Abyssal Engine
 */

#include <inttypes.h>
#include <string.h>

#include "core/engine_bindings.h"
#include "core/engine_buffers.h"
#include "core/engine_textures.h"
#include "core/frame/engine_frame.h"
#include "rendering/description/sampler_description.h"
#include "rendering/description/texture_description.h"

static memory_accounting* accounting_of(abyssal_engine* engine)
{
	return &(engine->memory.accounting);
}

static const char* name_of(const char* debug_name)
{
	return (NULL != debug_name) ? debug_name : "unnamed";
}

/* ------------------------------------------------------------------ */
/* Uploads                                                             */
/* ------------------------------------------------------------------ */

/** Release an upload record: staging buffer + STAGING bytes (when it has one), CPU copy, record. Never allocates. */
static void release_upload(abyssal_engine* engine, texture_upload* upload)
{
	if(0u != upload->logical_bytes)
		engine_release_gpu_buffer(engine, texture_store_upload_backend(&(engine->textures), upload), MEMORY_CATEGORY_STAGING,
		                          &(upload->logical_bytes));
	texture_store_free_upload(&(engine->textures), upload);
}

/** Release a detached chain of uploads never recorded. */
static void release_upload_chain(abyssal_engine* engine, texture_upload* chain)
{
	while(NULL != chain)
	{
		texture_upload* next = chain->next;
		release_upload(engine, chain);
		chain = next;
	}
}

/** Give upload (a COPY record) a staging buffer holding the size bytes of data (STAGING, creation path). */
static abyssal_engine_status stage_bytes(abyssal_engine* engine, texture_upload* upload, const void* data, uint64_t size)
{
	renderer_buffer* staging = texture_store_upload_backend(&(engine->textures), upload);
	renderer_buffer_desc desc;
	desc.size = size;
	desc.usage = 0;
	desc.kind = RENDERER_BUFFER_STAGING;
	abyssal_engine_status status = engine_create_gpu_buffer(engine, staging, &desc, MEMORY_CATEGORY_STAGING, &(upload->logical_bytes));
	if(RETURN_SUCCESS != status)
		return status;
	memcpy(renderer_buffer_mapped(staging, 0u), data, (size_t)size);
	return RETURN_SUCCESS;
}

/** Queue a staged copy of data into region of a READY texture (regenerate: mip chain after it). Nothing queued on failure. */
static abyssal_engine_status queue_copy(abyssal_engine* engine, texture_entry* entry, const abyssal_engine_texture_region* region,
                                        const void* data, uint32_t regenerate)
{
	texture_upload* upload = texture_store_new_upload(&(engine->textures), entry, TEXTURE_UPLOAD_COPY, 0u);
	if(NULL == upload)
		return engine_fail(engine, CREATE_RETURN_INFO(MEMORY_ALLOCATION_EXCEPTION));
	upload->region = *region;
	upload->regenerate_mips = (uint8_t)(regenerate ? 1u : 0u);
	const abyssal_engine_status status = stage_bytes(engine, upload, data, texture_region_bytes(entry->desc.format, region->width,
	                                                                                           region->height));
	if(RETURN_SUCCESS != status)
	{
		texture_store_free_upload(&(engine->textures), upload);
		return status;
	}
	texture_store_push_upload(&(engine->textures), upload);
	return RETURN_SUCCESS;
}

/** Queue the transition of a READY texture without data to the shader-read layout. */
static abyssal_engine_status queue_initialize(abyssal_engine* engine, texture_entry* entry)
{
	texture_upload* upload = texture_store_new_upload(&(engine->textures), entry, TEXTURE_UPLOAD_INITIALIZE, 0u);
	if(NULL == upload)
		return engine_fail(engine, CREATE_RETURN_INFO(MEMORY_ALLOCATION_EXCEPTION));
	texture_store_push_upload(&(engine->textures), upload);
	return RETURN_SUCCESS;
}

/** Keep a copy of data for region of a texture without device (applied with its creation). */
static abyssal_engine_status queue_cpu_copy(abyssal_engine* engine, texture_entry* entry, const abyssal_engine_texture_region* region,
                                            const void* data, uint32_t regenerate)
{
	const uint64_t size = texture_region_bytes(entry->desc.format, region->width, region->height);
	texture_upload* upload = texture_store_new_upload(&(engine->textures), entry, TEXTURE_UPLOAD_COPY, (size_t)size);
	if(NULL == upload)
		return engine_fail(engine, CREATE_RETURN_INFO(MEMORY_ALLOCATION_EXCEPTION));
	upload->region = *region;
	upload->regenerate_mips = (uint8_t)(regenerate ? 1u : 0u);
	memcpy(upload->cpu_data, data, (size_t)size);
	texture_store_push_upload(&(engine->textures), upload);
	return RETURN_SUCCESS;
}

/* ------------------------------------------------------------------ */
/* GPU part of a texture                                               */
/* ------------------------------------------------------------------ */

/** Public description equivalent of a stored one (device checks). */
static void public_desc_of(const texture_entry* entry, abyssal_engine_texture_desc* out)
{
	memset(out, 0, sizeof(*out));
	out->format = entry->desc.format;
	out->width = entry->desc.width;
	out->height = entry->desc.height;
	out->mip_levels = entry->desc.mip_levels;
	out->usage = entry->desc.usage;
	out->generate_mips = entry->desc.generate_mips;
	// Device checks see the resolved size of a swapchain-sized target / taille résolue d'une cible à la taille swapchain
	out->size_mode = ABYSSAL_TEXTURE_SIZE_FIXED;
}

/** Release the GPU bytes of a texture: image + memory when READY, else the estimate reserved without device. */
static void release_gpu_part(abyssal_engine* engine, uint32_t slot)
{
	texture_entry* entry = texture_store_entry(&(engine->textures), slot);
	if(DEVICE_OBJECT_READY == entry->state)
		renderer_release_texture(engine->renderer, texture_store_backend(&(engine->textures), slot));
	memory_release(accounting_of(engine), MEMORY_CATEGORY_GPU, entry->logical_bytes);
	entry->logical_bytes = 0;
}

/**
 * Create the image of texture slot `slot` (device present): device checks, prepare, GPU reservation, memory
 * + view, commit. On failure nothing GPU-side is kept and the entry keeps its estimate (if any).
 */
static abyssal_engine_status create_image(abyssal_engine* engine, uint32_t slot)
{
	texture_entry* entry = texture_store_entry(&(engine->textures), slot);
	renderer_texture* backend = texture_store_backend(&(engine->textures), slot);
	abyssal_engine_texture_desc check;
	uint64_t logical = 0;
	public_desc_of(entry, &check);
	abyssal_engine_status status = texture_desc_check_device(&check, &(engine->caps.texture));
	if(RETURN_SUCCESS != status)
		return status;
	AbyssalReturnInfo info = renderer_texture_prepare(engine->renderer, backend, &(entry->desc), &logical);
	if(RETURN_SUCCESS != info.code)
	{
		memory_note_failure(accounting_of(engine), MEMORY_CATEGORY_GPU, MEMORY_FAILURE_GPU_DRIVER, texture_estimate_bytes(&check));
		return engine_fail(engine, info);
	}
	// The driver size is checked and counted BEFORE the memory exists (S5) / taille du driver avant la mémoire
	if(!memory_reserve(accounting_of(engine), MEMORY_CATEGORY_GPU, logical))
	{
		renderer_release_texture(engine->renderer, backend);
		return engine_fail(engine, CREATE_RETURN_INFO(MEMORY_BUDGET_EXCEEDED_EXCEPTION));
	}
	info = renderer_texture_bind_memory(engine->renderer, backend);
	if(RETURN_SUCCESS != info.code)
	{
		renderer_release_texture(engine->renderer, backend);
		memory_cancel(accounting_of(engine), MEMORY_CATEGORY_GPU, logical);
		memory_note_failure(accounting_of(engine), MEMORY_CATEGORY_GPU, MEMORY_FAILURE_GPU_DRIVER, logical);
		return engine_fail(engine, info);
	}
	memory_commit(accounting_of(engine), MEMORY_CATEGORY_GPU, logical, logical);
	// The estimate reserved without device is replaced by the driver size / l'estimation est remplacée
	memory_release(accounting_of(engine), MEMORY_CATEGORY_GPU, entry->logical_bytes);
	entry->logical_bytes = logical;
	texture_store_set_state(&(engine->textures), entry, DEVICE_OBJECT_READY);
	return RETURN_SUCCESS;
}

/** A texture whose image was just created: its CPU copies become staged uploads (FIFO order kept), or
 *  a layout initialization is queued when it has none. On failure its uploads stay as they were. */
static abyssal_engine_status stage_pending_copies(abyssal_engine* engine, texture_entry* entry)
{
	texture_upload* upload = NULL;
	int has_upload = 0;
	for(upload = engine->textures.uploads_head; NULL != upload; upload = upload->next)
	{
		if(upload->target != entry)
			continue;
		has_upload = 1;
		if(NULL == upload->cpu_data)
			continue;
		const abyssal_engine_status status = stage_bytes(engine, upload, upload->cpu_data, (uint64_t)upload->cpu_size);
		if(RETURN_SUCCESS != status)
			return status;
		texture_store_free_upload_cpu(&(engine->textures), upload);
	}
	return has_upload ? RETURN_SUCCESS : queue_initialize(engine, entry);
}

/** Final release of a destroyed texture: GPU part (or estimate), CPU part, slot. Never allocates. */
static void release_destroyed_texture(abyssal_engine* engine, uint32_t slot)
{
	release_gpu_part(engine, slot);
	texture_store_reclaim(&(engine->textures), slot);
}

/* ------------------------------------------------------------------ */
/* GPU part of a sampler                                               */
/* ------------------------------------------------------------------ */

static abyssal_engine_status create_sampler_object(abyssal_engine* engine, uint32_t slot)
{
	sampler_entry* entry = sampler_store_entry(&(engine->samplers), slot);
	abyssal_engine_status status = sampler_desc_check_device(&(entry->desc), &(engine->caps.sampler));
	if(RETURN_SUCCESS != status)
		return status;
	AbyssalReturnInfo info = renderer_sampler_create(engine->renderer, sampler_store_backend(&(engine->samplers), slot), &(entry->desc),
	                                                 sampler_effective_anisotropy(&(entry->desc), &(engine->caps.sampler)));
	if(RETURN_SUCCESS != info.code)
		return engine_fail(engine, info);
	sampler_store_set_state(&(engine->samplers), entry, DEVICE_OBJECT_READY);
	return RETURN_SUCCESS;
}

static void release_destroyed_sampler(abyssal_engine* engine, uint32_t slot)
{
	sampler_entry* entry = sampler_store_entry(&(engine->samplers), slot);
	if(DEVICE_OBJECT_READY == entry->state)
		renderer_release_sampler(engine->renderer, sampler_store_backend(&(engine->samplers), slot));
	sampler_store_reclaim(&(engine->samplers), slot);
}

/* ------------------------------------------------------------------ */
/* Retire handlers                                                     */
/* ------------------------------------------------------------------ */

static void retire_texture(void* context, retire_link* link)
{
	release_destroyed_texture((abyssal_engine*)context, texture_store_entry_of_link(link)->slot);
}

static void retire_texture_upload(void* context, retire_link* link)
{
	release_upload((abyssal_engine*)context, texture_store_upload_of_link(link));
}

static void retire_sampler(void* context, retire_link* link)
{
	release_destroyed_sampler((abyssal_engine*)context, sampler_store_entry_of_link(link)->slot);
}

void engine_textures_init(abyssal_engine* engine)
{
	// No allocation until the first texture / sampler / aucune allocation avant la première texture
	texture_store_init(&(engine->textures), &(engine->memory), renderer_texture_size(), renderer_buffer_size(),
	                   engine->tuning.pool_chunk_slots);
	sampler_store_init(&(engine->samplers), &(engine->memory), renderer_sampler_size(), engine->tuning.pool_chunk_slots);
	retire_queue_set_handler(&(engine->retire), RETIRE_KIND_TEXTURE, retire_texture);
	retire_queue_set_handler(&(engine->retire), RETIRE_KIND_TEXTURE_UPLOAD, retire_texture_upload);
	retire_queue_set_handler(&(engine->retire), RETIRE_KIND_SAMPLER, retire_sampler);
}

/* ------------------------------------------------------------------ */
/* Public operations: textures                                         */
/* ------------------------------------------------------------------ */

abyssal_engine_status engine_core_create_texture(abyssal_engine* engine, const abyssal_engine_texture_desc* desc,
                                                 abyssal_engine_texture* out)
{
	renderer_texture_desc resolved;
	abyssal_engine_texture_region whole;
	uint32_t slot = 0;
	// 1. validate (nothing allocated) / valider
	abyssal_engine_status status = texture_desc_validate(desc);
	if(RETURN_SUCCESS != status)
		return status;
	memset(&resolved, 0, sizeof(resolved));
	resolved.format = desc->format;
	resolved.width = desc->width;
	resolved.height = desc->height;
	resolved.mip_levels = texture_mip_count(desc);
	resolved.usage = desc->usage;
	resolved.generate_mips = (uint8_t)desc->generate_mips;
	memset(&whole, 0, sizeof(whole));
	whole.width = desc->width;
	whole.height = desc->height;
	const int swapchain_sized = ABYSSAL_TEXTURE_SIZE_SWAPCHAIN == desc->size_mode;
	// A swapchain-sized target takes the current swapchain extent (0 x 0 = none yet: image created with it)
	// Une cible à la taille de la swapchain prend son étendue courante (0 x 0 = pas encore : créée avec elle)
	if(swapchain_sized)
		(void)renderer_swapchain_extent(engine->renderer, &(resolved.width), &(resolved.height));
	// 2. slot + name copy (HOST) / emplacement + copie du nom
	if(RETURN_SUCCESS != (status = texture_store_add(&(engine->textures), &resolved, desc->debug_name, &slot)))
		return engine_fail(engine, CREATE_RETURN_INFO(status));
	texture_entry* entry = texture_store_entry(&(engine->textures), slot);
	entry->swapchain_sized = (uint8_t)swapchain_sized;
	if(swapchain_sized && (0u == resolved.width || !renderer_has_device(engine->renderer)))
	{
		// No image and nothing counted until a swapchain exists / ni image ni octet compté avant une swapchain
		engine->textures.sized_check = 1;
	}
	else if(renderer_has_device(engine->renderer))
	{
		// 3. image + memory now, then the initial data staged (or the layout initialization)
		// image + mémoire maintenant, puis les données initiales (ou l'initialisation du layout)
		status = create_image(engine, slot);
		if(RETURN_SUCCESS == status)
		{
			status = (NULL != desc->initial_data) ? queue_copy(engine, entry, &whole, desc->initial_data, desc->generate_mips)
			                                      : queue_initialize(engine, entry);
			if(RETURN_SUCCESS != status)
				release_gpu_part(engine, slot);
		}
	}
	else
	{
		// 3'. no device: the uncompressed size is reserved now (refusable), data kept in a CPU copy
		// sans device : taille non compressée réservée maintenant (refusable), données en copie CPU
		const uint64_t estimate = texture_estimate_bytes(desc);
		if(!memory_reserve(accounting_of(engine), MEMORY_CATEGORY_GPU, estimate))
			status = engine_fail(engine, CREATE_RETURN_INFO(MEMORY_BUDGET_EXCEEDED_EXCEPTION));
		else
		{
			memory_commit(accounting_of(engine), MEMORY_CATEGORY_GPU, estimate, estimate);
			entry->logical_bytes = estimate;
			if(NULL != desc->initial_data && RETURN_SUCCESS != (status = queue_cpu_copy(engine, entry, &whole, desc->initial_data,
			                                                                             desc->generate_mips)))
				release_gpu_part(engine, slot);
		}
	}
	if(RETURN_SUCCESS != status)
	{
		// No handle was returned: slot freed without spending a generation / aucune poignée rendue
		texture_store_rollback(&(engine->textures), slot);
		return status;
	}
	*out = texture_store_handle(&(engine->textures), slot);
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_core_destroy_texture(abyssal_engine* engine, abyssal_engine_texture texture)
{
	uint32_t slot = 0;
	if(!texture_store_find(&(engine->textures), texture, &slot))
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	texture_entry* entry = texture_store_entry(&(engine->textures), slot);
	// Handle stale at once; binding sets naming it stop being bindable; uploads never recorded dropped
	// Poignée invalide tout de suite ; les binding sets qui la nomment ne sont plus liables
	engine->destroy_epoch++;
	release_upload_chain(engine, texture_store_take_uploads_of(&(engine->textures), entry));
	texture_store_defer(&(engine->textures), slot);
	// Only an image can be in use by frames in flight (A.4) / seule une image peut être en vol
	if(DEVICE_OBJECT_READY != entry->state || engine->retire_immediately)
		release_destroyed_texture(engine, slot);
	else
		retire_queue_push_counted(&(engine->retire), &(entry->retire), RETIRE_KIND_TEXTURE, frame_serial_destroy_serial(&(engine->serials)),
		                          MEMORY_CATEGORY_GPU, entry->logical_bytes);
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_core_update_texture(abyssal_engine* engine, abyssal_engine_texture texture,
                                                 const abyssal_engine_texture_region* region, const void* data)
{
	abyssal_engine_texture_region resolved;
	uint32_t slot = 0;
	if(!texture_store_find(&(engine->textures), texture, &slot))
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	texture_entry* entry = texture_store_entry(&(engine->textures), slot);
	// Render targets are written by passes only (API v14) / cibles écrites par les passes seulement
	if(0u != (entry->desc.usage & ABYSSAL_TEXTURE_USAGE_RENDER_TARGET))
		return GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION;
	if(RETURN_SUCCESS != texture_region_resolve(entry->desc.width, entry->desc.height, entry->desc.mip_levels, region, &resolved))
		return GRAPHICS_TEXTURE_EXCEPTION;
	// Staged before the frame records / préparé avant l'enregistrement de la frame
	if(!engine_frame_allows_resources(engine))
		return ENGINE_STATE_EXCEPTION;
	const uint32_t regenerate = (0u != entry->desc.generate_mips && 0u == resolved.mip_level) ? 1u : 0u;
	switch(entry->state)
	{
	case DEVICE_OBJECT_PENDING:
		return queue_cpu_copy(engine, entry, &resolved, data, regenerate);
	case DEVICE_OBJECT_FAILED:
		return GRAPHICS_RESOURCE_UNREADY_EXCEPTION;
	default:
		return queue_copy(engine, entry, &resolved, data, regenerate);
	}
}

abyssal_engine_status engine_core_texture_status(const abyssal_engine* engine, abyssal_engine_texture texture)
{
	uint32_t slot = 0;
	if(!texture_store_find(&(engine->textures), texture, &slot))
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	const texture_entry* entry = texture_store_entry(&(engine->textures), slot);
	return (DEVICE_OBJECT_FAILED == entry->state) ? entry->failure : RETURN_SUCCESS;
}

/* ------------------------------------------------------------------ */
/* Public operations: samplers                                         */
/* ------------------------------------------------------------------ */

abyssal_engine_status engine_core_create_sampler(abyssal_engine* engine, const abyssal_engine_sampler_desc* desc,
                                                 abyssal_engine_sampler* out)
{
	uint32_t slot = 0;
	abyssal_engine_status status = sampler_desc_validate(desc);
	if(RETURN_SUCCESS != status)
		return status;
	if(RETURN_SUCCESS != (status = sampler_store_add(&(engine->samplers), desc, &slot)))
		return engine_fail(engine, CREATE_RETURN_INFO(status));
	if(renderer_has_device(engine->renderer) && RETURN_SUCCESS != (status = create_sampler_object(engine, slot)))
	{
		sampler_store_rollback(&(engine->samplers), slot);
		return status;
	}
	*out = sampler_store_handle(&(engine->samplers), slot);
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_core_destroy_sampler(abyssal_engine* engine, abyssal_engine_sampler sampler)
{
	uint32_t slot = 0;
	if(!sampler_store_find(&(engine->samplers), sampler, &slot))
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	sampler_entry* entry = sampler_store_entry(&(engine->samplers), slot);
	engine->destroy_epoch++;
	sampler_store_defer(&(engine->samplers), slot);
	if(DEVICE_OBJECT_READY != entry->state || engine->retire_immediately)
		release_destroyed_sampler(engine, slot);
	else
		retire_queue_push(&(engine->retire), &(entry->retire), RETIRE_KIND_SAMPLER, frame_serial_destroy_serial(&(engine->serials)));
	return RETURN_SUCCESS;
}

abyssal_engine_status engine_core_sampler_status(const abyssal_engine* engine, abyssal_engine_sampler sampler)
{
	uint32_t slot = 0;
	if(!sampler_store_find(&(engine->samplers), sampler, &slot))
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	const sampler_entry* entry = sampler_store_entry(&(engine->samplers), slot);
	return (DEVICE_OBJECT_FAILED == entry->state) ? entry->failure : RETURN_SUCCESS;
}

/* ------------------------------------------------------------------ */
/* Device arrival, frame path, teardown                                */
/* ------------------------------------------------------------------ */

/** A creation on the device that failed: final (no call to retry), reported once. */
static void note_device_failure(abyssal_engine* engine, abyssal_engine_status status)
{
	if(MEMORY_BUDGET_EXCEEDED_EXCEPTION == status)
		memory_count_refusal(accounting_of(engine));
}

void engine_textures_materialize_pending(abyssal_engine* engine)
{
	texture_store* textures = &(engine->textures);
	sampler_store* samplers = &(engine->samplers);
	uint32_t slot = 0;
	if(!renderer_has_device(engine->renderer))
		return;
	if(!engine->caps_ready)
		engine->caps_ready = (uint8_t)renderer_get_device_caps(engine->renderer, &(engine->caps));
	const uint32_t texture_slots = resource_pool_slot_count(&(textures->pool));
	for(slot = 0; slot < texture_slots && 0u < textures->pending_device; slot++)
	{
		if(!resource_pool_is_live(&(textures->pool), slot))
			continue;
		texture_entry* entry = texture_store_entry(textures, slot);
		// Swapchain-sized targets are built for the swapchain (engine_textures_follow_swapchain)
		// Les cibles à la taille de la swapchain sont construites pour elle
		if(DEVICE_OBJECT_PENDING != entry->state || entry->swapchain_sized)
			continue;
		abyssal_engine_status status = create_image(engine, slot);
		if(RETURN_SUCCESS == status && RETURN_SUCCESS != (status = stage_pending_copies(engine, entry)))
		{
			// Back to an image-less entry so the failure path below releases everything once
			// Retour à une entrée sans image : le chemin d'échec libère tout une seule fois
			renderer_release_texture(engine->renderer, texture_store_backend(textures, slot));
			texture_store_set_state(textures, entry, DEVICE_OBJECT_PENDING);
		}
		if(RETURN_SUCCESS != status)
		{
			note_device_failure(engine, status);
			release_upload_chain(engine, texture_store_take_uploads_of(textures, entry));
			memory_release(accounting_of(engine), MEMORY_CATEGORY_GPU, entry->logical_bytes);
			entry->logical_bytes = 0;
			texture_store_set_state(textures, entry, DEVICE_OBJECT_FAILED);
			entry->failure = status;
			engine_log(engine, ABYSSAL_LOG_ERROR, "texture 0x%016" PRIx64 " (%s): creation on the device failed (%s), unusable until destroyed",
			           texture_store_handle(textures, slot).id, name_of(entry->debug_name), abyssalReturnCodeToString(status));
		}
	}
	const uint32_t sampler_slots = resource_pool_slot_count(&(samplers->pool));
	for(slot = 0; slot < sampler_slots && 0u < samplers->pending_device; slot++)
	{
		if(!resource_pool_is_live(&(samplers->pool), slot))
			continue;
		sampler_entry* entry = sampler_store_entry(samplers, slot);
		if(DEVICE_OBJECT_PENDING != entry->state)
			continue;
		const abyssal_engine_status status = create_sampler_object(engine, slot);
		if(RETURN_SUCCESS != status)
		{
			note_device_failure(engine, status);
			sampler_store_set_state(samplers, entry, DEVICE_OBJECT_FAILED);
			entry->failure = status;
			engine_log(engine, ABYSSAL_LOG_ERROR, "sampler 0x%016" PRIx64 " (%s): creation on the device failed (%s), unusable until destroyed",
			           sampler_store_handle(samplers, slot).id, name_of(entry->debug_name), abyssalReturnCodeToString(status));
		}
	}
}

/** (Re)build the image of swapchain-sized target `slot` for width x height (device idle). 1 when it changed. */
static int resize_render_target(abyssal_engine* engine, uint32_t slot, uint32_t width, uint32_t height, int extent_changed)
{
	texture_store* textures = &(engine->textures);
	texture_entry* entry = texture_store_entry(textures, slot);
	if(DEVICE_OBJECT_READY == entry->state && entry->desc.width == width && entry->desc.height == height)
		return 0;
	// A refused / failed size is retried at the next recreation only / réessayé à la prochaine recréation seulement
	if(DEVICE_OBJECT_FAILED == entry->state && !extent_changed)
		return 0;
	if(DEVICE_OBJECT_READY == entry->state)
	{
		// The swapchain recreation waited for the device: the old image is released now (DESIGN-0003 A.4)
		// La recréation de la swapchain a attendu le device : l'ancienne image est libérée maintenant
		release_gpu_part(engine, slot);
	}
	release_upload_chain(engine, texture_store_take_uploads_of(textures, entry));
	texture_store_set_state(textures, entry, DEVICE_OBJECT_PENDING);
	entry->desc.width = width;
	entry->desc.height = height;
	// Normal reservation, never forced: application targets are budgeted (DESIGN-0003 A.1)
	// Réservation normale, jamais forcée : les cibles de l'application sont budgétées
	abyssal_engine_status status = create_image(engine, slot);
	if(RETURN_SUCCESS == status && RETURN_SUCCESS != (status = queue_initialize(engine, entry)))
		release_gpu_part(engine, slot);
	if(RETURN_SUCCESS != status)
	{
		note_device_failure(engine, status);
		texture_store_set_state(textures, entry, DEVICE_OBJECT_FAILED);
		entry->failure = status;
		engine_log(engine, ABYSSAL_LOG_WARNING, "texture 0x%016" PRIx64 " (%s): swapchain-sized render target not resized to %ux%u (%s): "
		           "no image until the next swapchain recreation", texture_store_handle(textures, slot).id, name_of(entry->debug_name),
		           (unsigned int)width, (unsigned int)height, abyssalReturnCodeToString(status));
		return 1;
	}
	entry->failure = RETURN_SUCCESS;
	return 1;
}

void engine_textures_follow_swapchain(abyssal_engine* engine)
{
	texture_store* textures = &(engine->textures);
	uint32_t width = 0;
	uint32_t height = 0;
	uint32_t slot = 0;
	int changed = 0;
	if(!renderer_has_device(engine->renderer) || !renderer_swapchain_extent(engine->renderer, &width, &height))
		return; // no swapchain: the targets keep their image / pas de swapchain : les cibles gardent leur image
	const int extent_changed = width != textures->sized_width || height != textures->sized_height;
	if(!extent_changed && !textures->sized_check)
		return; // steady state: two comparisons / régime établi : deux comparaisons
	if(!engine->caps_ready)
		engine->caps_ready = (uint8_t)renderer_get_device_caps(engine->renderer, &(engine->caps));
	textures->sized_width = width;
	textures->sized_height = height;
	textures->sized_check = 0;
	const uint32_t slots = resource_pool_slot_count(&(textures->pool));
	for(slot = 0; slot < slots; slot++)
	{
		if(resource_pool_is_live(&(textures->pool), slot) && texture_store_entry(textures, slot)->swapchain_sized)
			changed |= resize_render_target(engine, slot, width, height, extent_changed);
	}
	if(changed)
	{
		// Binding sets naming them see the new views; cached liveness re-checked / nouvelles vues, vivacité revérifiée
		engine->destroy_epoch++;
		engine_bindings_rewrite_render_targets(engine);
	}
}

uint32_t engine_textures_pending_uploads(const abyssal_engine* engine)
{
	return engine->textures.upload_count;
}

void engine_textures_record_uploads(abyssal_engine* engine)
{
	texture_store* store = &(engine->textures);
	if(0u == store->upload_count || !renderer_has_device(engine->renderer))
		return;
	texture_upload* upload = texture_store_take_uploads(store);
	while(NULL != upload)
	{
		texture_upload* next = upload->next;
		renderer_texture* backend = texture_store_backend(store, upload->target->slot);
		upload->next = NULL;
		if(TEXTURE_UPLOAD_COPY == upload->kind)
			renderer_cmd_texture_upload(engine->renderer, texture_store_upload_backend(store, upload), backend, &(upload->region),
			                            upload->regenerate_mips);
		else
			renderer_cmd_texture_initialize(engine->renderer, backend);
		// Released once the submit of this frame is finished (an initialization holds nothing)
		// Libéré après la soumission de la frame (une initialisation ne détient rien)
		retire_queue_push_counted(&(engine->retire), &(upload->retire), RETIRE_KIND_TEXTURE_UPLOAD, engine->frame.serial,
		                          MEMORY_CATEGORY_STAGING, upload->logical_bytes);
		upload = next;
	}
}

void engine_textures_teardown(abyssal_engine* engine)
{
	texture_store* textures = &(engine->textures);
	sampler_store* samplers = &(engine->samplers);
	uint32_t slot = 0;
	release_upload_chain(engine, texture_store_take_uploads(textures));
	const uint32_t texture_slots = resource_pool_slot_count(&(textures->pool));
	for(slot = 0; slot < texture_slots; slot++)
	{
		if(!resource_pool_is_live(&(textures->pool), slot))
			continue;
		texture_entry* entry = texture_store_entry(textures, slot);
		engine_log(engine, ABYSSAL_LOG_WARNING, "texture 0x%016" PRIx64 " (%s) still alive at destroy: destroyed (leak)",
		           texture_store_handle(textures, slot).id, name_of(entry->debug_name));
		release_gpu_part(engine, slot); // the device is idle / le device est inactif
		texture_store_remove(textures, slot);
	}
	texture_store_destroy(textures);
	const uint32_t sampler_slots = resource_pool_slot_count(&(samplers->pool));
	for(slot = 0; slot < sampler_slots; slot++)
	{
		if(!resource_pool_is_live(&(samplers->pool), slot))
			continue;
		sampler_entry* entry = sampler_store_entry(samplers, slot);
		engine_log(engine, ABYSSAL_LOG_WARNING, "sampler 0x%016" PRIx64 " (%s) still alive at destroy: destroyed (leak)",
		           sampler_store_handle(samplers, slot).id, name_of(entry->debug_name));
		if(DEVICE_OBJECT_READY == entry->state)
			renderer_release_sampler(engine->renderer, sampler_store_backend(samplers, slot));
		sampler_store_remove(samplers, slot);
	}
	sampler_store_destroy(samplers);
}
