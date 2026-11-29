/**
 * @file    resource_manager.c
 * @brief   INTERNAL: resource manager core (synchronous mode, Phase 2).
 *
 * @details One allocation holds the manager and its dependency lists; the
 *          slot table grows on demand by chunks of RES_CHUNK_SLOTS entries
 *          (directory doubled when full) up to max_resources, and the path
 *          index (open addressing, linear probing, backward-shift deletion;
 *          values are slot index + 1) is rebuilt at double size before it is
 *          half full. Nothing is preallocated for a capacity. Slots never
 *          move, so a handle {index, generation} stays checkable for the
 *          manager's whole life. Free slots form a singly linked list; pending
 *          requests (queue) and unreferenced LOADED entries (LRU, oldest
 *          release first) share one intrusive doubly linked link pair, an
 *          entry being in at most one of the two lists (lists, unload and
 *          eviction live in resource_cache.c, dependency edges in
 *          resource_deps.c, shared state in resource_manager_internal.h).
 *          Pipeline (manager_process): read (file_system) -> decode
 *          (loader) -> dependencies (requested and processed inline,
 *          depth <= RES_MAX_DEPTH, an edge to an entry still being processed
 *          is a cycle) -> finalize (optional) -> publish (payload set and
 *          state LOADED in the same place). No thread, no lock (decision D2):
 *          the queue structure is kept so workers can be added later.
 *
 * @par Français
 *          Cœur du gestionnaire de ressources (mode synchrone). Une
 *          allocation : gestionnaire, table de slots fixe, index des chemins.
 *          Les slots ne bougent jamais. File des requêtes et LRU partagent un
 *          chaînage intrusif. Pipeline : lecture -> décodage -> dépendances
 *          (traitées en ligne, profondeur bornée, cycle détecté) ->
 *          finalisation -> publication. Ni thread ni verrou.
 *
 * @note    Abyssal Engine
 */

#include "resources/manager/resource_manager_internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The loader context sits on the stack of every callback site, including the
 * bounded recursion of dependency processing and cascaded destroys: keep it
 * small (the dependency paths live in manager->dep_lists). */
_Static_assert(sizeof(resource_loader_ctx) <= 64u, "resource_loader_ctx must stay small (stack use per depth level)");

/* ------------------------------------------------------------------ */
/* Small helpers                                                       */
/* ------------------------------------------------------------------ */

static void* manager_default_alloc(void* user, size_t size)
{
	(void)user;
	return malloc(size);
}

static void manager_default_release(void* user, void* pointer)
{
	(void)user;
	free(pointer);
}

static size_t manager_align(size_t value)
{
	return (value + (RES_BLOCK_ALIGN - 1u)) & ~(size_t)(RES_BLOCK_ALIGN - 1u);
}

static uint32_t manager_hash_path(const char* path)
{
	uint32_t hash = 2166136261u;
	while('\0' != *path)
	{
		hash ^= (uint8_t)*path;
		hash *= 16777619u;
		path++;
	}
	return hash;
}

static void manager_vlog(const resource_manager* manager, resource_log_level level, const char* format, va_list args)
{
	char message[512];
	if(NULL == manager->log)
	{
		return;
	}
	vsnprintf(message, sizeof(message), format, args);
	manager->log(manager->log_user, level, message);
}

void resource_manager_log(const resource_manager* manager, resource_log_level level, const char* format, ...)
{
	va_list args;
	va_start(args, format);
	manager_vlog(manager, level, format, args);
	va_end(args);
}

/** Record the error of a failed API call (last_error) and log it. */
void resource_manager_set_error(resource_manager* manager, AbyssalReturnCode code, resource_log_level level,
	const char* format, ...)
{
	va_list args;
	manager->last_error = CREATE_RETURN_INFO(code);
	va_start(args, format);
	vsnprintf(manager->last_error_detail, sizeof(manager->last_error_detail), format, args);
	va_end(args);
	resource_manager_log(manager, level, "resource: %s (%s)", manager->last_error_detail, abyssalReturnCodeToString(code));
}

static void manager_copy_error(const AbyssalReturnInfo* source, const char* source_detail, AbyssalReturnInfo* info,
	char* detail, size_t detail_cap)
{
	if(NULL != info)
	{
		*info = *source;
	}
	if(NULL != detail && detail_cap > 0u)
	{
		snprintf(detail, detail_cap, "%s", source_detail);
	}
}

static resource_handle manager_handle(const resource_manager* manager, uint32_t index)
{
	resource_handle handle;
	handle.index = index;
	handle.generation = resource_manager_slot(manager, index)->generation;
	return handle;
}

/** Entry of a valid handle, NULL otherwise (NULL manager, {0,0}, range, free slot, stale generation). */
resource_entry* resource_manager_entry(const resource_manager* manager, resource_handle handle)
{
	resource_entry* entry;
	if(NULL == manager || 0u == handle.generation || handle.index >= manager->slot_count)
	{
		return NULL;
	}
	entry = resource_manager_slot(manager, handle.index);
	if(!entry->in_use || entry->generation != handle.generation)
	{
		return NULL;
	}
	return entry;
}

void resource_manager_ctx_init(resource_loader_ctx* ctx, resource_manager* manager, const char* path)
{
	ctx->manager = manager;
	ctx->path = path;
	ctx->deps = NULL;
	ctx->cpu_bytes = 0;
	ctx->gpu_bytes = 0;
}

/* ------------------------------------------------------------------ */
/* Path index                                                          */
/* ------------------------------------------------------------------ */

static uint32_t index_find(const resource_manager* manager, const char* path)
{
	uint32_t slot = manager_hash_path(path) & manager->index_mask;
	while(0u != manager->path_index[slot])
	{
		uint32_t index = manager->path_index[slot] - 1u;
		if(0 == strcmp(resource_manager_slot(manager, index)->path, path))
		{
			return index;
		}
		slot = (slot + 1u) & manager->index_mask;
	}
	return RES_INDEX_NONE;
}

static void index_insert(resource_manager* manager, uint32_t index)
{
	uint32_t slot = resource_manager_slot(manager, index)->path_hash & manager->index_mask;
	while(0u != manager->path_index[slot])
	{
		slot = (slot + 1u) & manager->index_mask;
	}
	manager->path_index[slot] = index + 1u;
}

/** Backward-shift deletion: keeps every probe chain intact without tombstones. */
static void index_remove(resource_manager* manager, uint32_t index)
{
	uint32_t mask = manager->index_mask;
	uint32_t slot = resource_manager_slot(manager, index)->path_hash & mask;
	uint32_t next;
	while(manager->path_index[slot] != index + 1u)
	{
		if(0u == manager->path_index[slot])
		{
			return;
		}
		slot = (slot + 1u) & mask;
	}
	manager->path_index[slot] = 0;
	next = (slot + 1u) & mask;
	while(0u != manager->path_index[next])
	{
		uint32_t value = manager->path_index[next];
		uint32_t home = resource_manager_slot(manager, value - 1u)->path_hash & mask;
		if(((next - home) & mask) >= ((next - slot) & mask))
		{
			manager->path_index[slot] = value;
			manager->path_index[next] = 0;
			slot = next;
		}
		next = (next + 1u) & mask;
	}
}

/* ------------------------------------------------------------------ */
/* Slots                                                               */
/* ------------------------------------------------------------------ */

static void manager_slot_clear(resource_entry* entry, uint32_t generation)
{
	memset(entry, 0, sizeof(*entry));
	entry->generation = generation;
	entry->link_prev = RES_INDEX_NONE;
	entry->link_next = RES_INDEX_NONE;
	entry->free_next = RES_INDEX_NONE;
	entry->state = RES_UNLOADED;
}

/** Rebuild the path index at index_size slots (power of two): every live entry is re-inserted. */
static AbyssalReturnCode manager_index_resize(resource_manager* manager, uint32_t index_size)
{
	uint32_t* grown = (uint32_t*)manager->allocator.alloc(manager->allocator.user, sizeof(uint32_t) * (size_t)index_size);
	uint32_t* old = manager->path_index;
	uint32_t i;
	if(NULL == grown)
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	memset(grown, 0, sizeof(uint32_t) * (size_t)index_size);
	manager->path_index = grown;
	manager->index_mask = index_size - 1u;
	for(i = 0; i < manager->slot_count; i++)
	{
		if(resource_manager_slot(manager, i)->in_use)
		{
			index_insert(manager, i);
		}
	}
	manager->allocator.release(manager->allocator.user, old);
	return RETURN_SUCCESS;
}

/**
 * Add one chunk of free slots (fewer when max_slots is reached): index first
 * (kept at most half full), then the directory, then the chunk. A failure
 * leaves the table as it was (a larger index or directory is harmless).
 */
static AbyssalReturnCode manager_grow(resource_manager* manager)
{
	uint32_t add, index_size, i;
	resource_entry* chunk;
	AbyssalReturnCode code;
	if(manager->slot_count >= manager->max_slots)
	{
		return RESOURCE_TABLE_FULL_EXCEPTION;
	}
	add = manager->max_slots - manager->slot_count;
	if(add > RES_CHUNK_SLOTS)
	{
		add = RES_CHUNK_SLOTS;
	}
	index_size = manager->index_mask + 1u;
	while(index_size < 2u * (manager->slot_count + add))
	{
		index_size <<= 1;
	}
	if(index_size != manager->index_mask + 1u)
	{
		code = manager_index_resize(manager, index_size);
		if(RETURN_SUCCESS != code)
		{
			return code;
		}
	}
	if(manager->chunk_count == manager->chunk_capacity)
	{
		uint32_t capacity = (0u == manager->chunk_capacity) ? 4u : manager->chunk_capacity * 2u;
		resource_entry** directory = (resource_entry**)manager->allocator.alloc(manager->allocator.user,
			sizeof(resource_entry*) * (size_t)capacity);
		if(NULL == directory)
		{
			return MEMORY_ALLOCATION_EXCEPTION;
		}
		if(0u < manager->chunk_count)
		{
			memcpy(directory, manager->chunks, sizeof(resource_entry*) * (size_t)manager->chunk_count);
		}
		manager->allocator.release(manager->allocator.user, manager->chunks);
		manager->chunks = directory;
		manager->chunk_capacity = capacity;
	}
	chunk = (resource_entry*)manager->allocator.alloc(manager->allocator.user, sizeof(resource_entry) * (size_t)add);
	if(NULL == chunk)
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	manager->chunks[manager->chunk_count++] = chunk;
	// The free list is empty here: the new slots become it, in index order / la liste libre est vide ici
	for(i = 0; i < add; i++)
	{
		manager_slot_clear(&chunk[i], 1u);
		chunk[i].free_next = (i + 1u < add) ? manager->slot_count + i + 1u : RES_INDEX_NONE;
	}
	manager->free_head = manager->slot_count;
	manager->slot_count += add;
	return RETURN_SUCCESS;
}

/** A free slot (the table grows when none is left), or RES_INDEX_NONE with *code set. */
static uint32_t manager_slot_alloc(resource_manager* manager, AbyssalReturnCode* code)
{
	uint32_t index = manager->free_head;
	resource_entry* entry;
	*code = RETURN_SUCCESS;
	if(RES_INDEX_NONE == index)
	{
		*code = manager_grow(manager);
		if(RETURN_SUCCESS != *code)
		{
			return RES_INDEX_NONE;
		}
		index = manager->free_head;
	}
	entry = resource_manager_slot(manager, index);
	manager->free_head = entry->free_next;
	manager_slot_clear(entry, entry->generation);
	entry->in_use = 1;
	return index;
}

void resource_manager_slot_free(resource_manager* manager, uint32_t index)
{
	resource_entry* entry = resource_manager_slot(manager, index);
	uint32_t generation = entry->generation + 1u;
	index_remove(manager, index);
	manager_slot_clear(entry, (0u == generation) ? 1u : generation);
	entry->free_next = manager->free_head;
	manager->free_head = index;
}

static uint32_t manager_find_loader(const resource_manager* manager, resource_type type)
{
	uint32_t i;
	for(i = 0; i < manager->loader_count; i++)
	{
		if(manager->loaders[i].loader.type == type)
		{
			return i;
		}
	}
	return RES_INDEX_NONE;
}

/* ------------------------------------------------------------------ */
/* Pipeline                                                            */
/* ------------------------------------------------------------------ */


static void manager_entry_fail(resource_manager* manager, resource_entry* entry, AbyssalReturnCode code,
	const char* format, ...)
{
	char reason[RES_ERROR_REASON_MAX];
	va_list args;
	va_start(args, format);
	vsnprintf(reason, sizeof(reason), format, args);
	va_end(args);
	entry->state = RES_FAILED;
	entry->stage = RES_STAGE_IDLE;
	entry->error = CREATE_RETURN_INFO(code);
	snprintf(entry->error_detail, sizeof(entry->error_detail), "%s: %s", entry->path, reason);
	manager->loads_failed++;
	resource_manager_log(manager, RES_LOG_ERROR, "resource '%s' FAILED: %s (%s)", entry->path, reason,
		abyssalReturnCodeToString(code));
}

static void manager_discard_cpu(resource_manager* manager, resource_loader_slot* slot, const char* path, void* cpu)
{
	resource_loader_ctx ctx;
	if(NULL == cpu)
	{
		return;
	}
	resource_manager_ctx_init(&ctx, manager, path);
	if(NULL != slot->loader.finalize && NULL != slot->loader.destroy_cpu)
	{
		slot->loader.destroy_cpu(slot->loader.user, &ctx, cpu);
	}
	else
	{
		slot->loader.destroy(slot->loader.user, &ctx, cpu);
	}
}

/** Run the whole pipeline of one queued entry (dependencies included). */
static void manager_process(resource_manager* manager, uint32_t index, uint32_t depth)
{
	resource_entry* entry = resource_manager_slot(manager, index);
	resource_loader_slot* slot;
	resource_loader_ctx ctx;
	resource_dep_list* reported;
	void* bytes = NULL;
	void* cpu = NULL;
	void* payload = NULL;
	size_t size = 0;
	AbyssalReturnCode code;
	AbyssalReturnCode dep_code = RETURN_SUCCESS;
	AbyssalReturnCode cycle_code = RETURN_SUCCESS;
	char failed_path[RES_PATH_MAX];

	if(RES_STAGE_QUEUED != entry->stage)
	{
		return;
	}
	resource_list_remove(manager, &manager->queue, index);
	entry->stage = RES_STAGE_RUNNING;
	if(0u == entry->refcount && !entry->permanent)
	{
		resource_cache_entry_destroy(manager, index);
		return;
	}
	slot = &manager->loaders[entry->loader];
	failed_path[0] = '\0';

	/* 1. read */
	code = manager->fs.read_all(manager->fs.user, entry->path, &bytes, &size);
	if(RETURN_SUCCESS != code)
	{
		manager_entry_fail(manager, entry, code, "read failed");
		return;
	}

	/* 2. decode (dependencies collected in the list of this depth, not on the stack) */
	reported = &manager->dep_lists[depth];
	reported->count = 0;
	resource_manager_ctx_init(&ctx, manager, entry->path);
	ctx.deps = reported;
	code = slot->loader.decode(slot->loader.user, &ctx, bytes, size, &cpu);
	manager->fs.free_data(manager->fs.user, bytes);
	ctx.deps = NULL;
	if(RETURN_SUCCESS != code || NULL == cpu)
	{
		/* a loader may leave *cpu_out set on error: the manager owns it and discards it */
		manager_discard_cpu(manager, slot, entry->path, cpu);
		manager_entry_fail(manager, entry, (RETURN_SUCCESS != code) ? code : RESOURCE_DECODE_EXCEPTION,
			"decode failed (loader %s)", (NULL != slot->loader.name) ? slot->loader.name : "?");
		return;
	}

	/* 3. dependencies: declared in the registry, then reported by decode (resource_deps.c) */
	resource_deps_resolve(manager, index, reported, depth, &cycle_code, &dep_code, failed_path, sizeof(failed_path));
	if(RETURN_SUCCESS != cycle_code)
	{
		manager_discard_cpu(manager, slot, entry->path, cpu);
		manager_entry_fail(manager, entry, cycle_code, "dependency '%s' closes a cycle or exceeds depth %u",
			failed_path, (unsigned)RES_MAX_DEPTH);
		return;
	}
	if(RETURN_SUCCESS != dep_code)
	{
		if(manager->dependency_failure_fails_parent)
		{
			manager_discard_cpu(manager, slot, entry->path, cpu);
			manager_entry_fail(manager, entry, dep_code, "dependency '%s' failed", failed_path);
			return;
		}
		entry->degraded = 1;
		resource_manager_log(manager, RES_LOG_WARNING, "resource '%s' degraded: dependency '%s' failed (%s)", entry->path,
			failed_path, abyssalReturnCodeToString(dep_code));
	}

	/* 4. finalize */
	payload = cpu;
	if(NULL != slot->loader.finalize)
	{
		payload = NULL;
		code = slot->loader.finalize(slot->loader.user, &ctx, cpu, &payload);
		if(RETURN_SUCCESS != code || NULL == payload)
		{
			/* failure: a distinct payload left by the loader is destroyed, the cpu object is
			 * always discarded with destroy_cpu (also when the loader set payload == cpu) */
			if(NULL != payload && payload != cpu)
			{
				resource_loader_ctx destroy_ctx;
				resource_manager_ctx_init(&destroy_ctx, manager, entry->path);
				slot->loader.destroy(slot->loader.user, &destroy_ctx, payload);
			}
			manager_discard_cpu(manager, slot, entry->path, cpu);
			manager_entry_fail(manager, entry, (RETURN_SUCCESS != code) ? code : RESOURCE_DECODE_EXCEPTION,
				"finalize failed (loader %s)", (NULL != slot->loader.name) ? slot->loader.name : "?");
			return;
		}
		if(payload != cpu)
		{
			manager_discard_cpu(manager, slot, entry->path, cpu);
		}
	}

	/* 5. publish */
	entry->payload = payload;
	entry->cpu_bytes = ctx.cpu_bytes;
	entry->gpu_bytes = ctx.gpu_bytes;
	entry->state = RES_LOADED;
	entry->stage = RES_STAGE_IDLE;
	manager->cpu_bytes += ctx.cpu_bytes;
	manager->gpu_bytes += ctx.gpu_bytes;
	if(manager->cpu_bytes > manager->peak_cpu_bytes)
	{
		manager->peak_cpu_bytes = manager->cpu_bytes;
	}
	if(manager->gpu_bytes > manager->peak_gpu_bytes)
	{
		manager->peak_gpu_bytes = manager->gpu_bytes;
	}
	manager->loads_completed++;
	resource_manager_log(manager, RES_LOG_DEBUG, "resource '%s' LOADED (%zu cpu bytes, %zu gpu bytes)", entry->path,
		ctx.cpu_bytes, ctx.gpu_bytes);
	if(0u == entry->refcount)
	{
		resource_cache_ref_dropped(manager, index);
	}
}

AbyssalReturnCode resource_manager_request_entry(resource_manager* manager, resource_type type, const char* path,
	uint32_t flags, uint32_t depth, resource_handle* out)
{
	const asset_info* info = NULL;
	resource_entry* entry;
	uint32_t loader, index;
	AbyssalReturnCode code;
	*out = resource_handle_invalid();
	if(depth > RES_MAX_DEPTH)
	{
		resource_manager_set_error(manager, RESOURCE_DEPENDENCY_CYCLE_EXCEPTION, RES_LOG_ERROR,
			"'%s': dependency depth limit %u exceeded", path, (unsigned)RES_MAX_DEPTH);
		return RESOURCE_DEPENDENCY_CYCLE_EXCEPTION;
	}
	code = asset_registry_resolve(manager->registry, type, path, &info);
	if(RETURN_SUCCESS != code)
	{
		resource_manager_set_error(manager, code, RES_LOG_ERROR, "request '%s' (type %u) refused", path, (unsigned)type);
		return code;
	}
	loader = manager_find_loader(manager, info->type);
	if(RES_INDEX_NONE == loader)
	{
		resource_manager_set_error(manager, RESOURCE_TYPE_EXCEPTION, RES_LOG_ERROR, "request '%s': no loader for type %u",
			info->path, (unsigned)info->type);
		return RESOURCE_TYPE_EXCEPTION;
	}
	index = index_find(manager, info->path);
	if(RES_INDEX_NONE != index)
	{
		entry = resource_manager_slot(manager, index);
		if((flags & RES_FLAG_DEPENDENCY) && RES_STAGE_RUNNING == entry->stage)
		{
			resource_manager_set_error(manager, RESOURCE_DEPENDENCY_CYCLE_EXCEPTION, RES_LOG_ERROR,
				"'%s': dependency cycle", info->path);
			return RESOURCE_DEPENDENCY_CYCLE_EXCEPTION;
		}
		if(UINT32_MAX == entry->refcount)
		{
			resource_manager_set_error(manager, RESOURCE_REFCOUNT_EXCEPTION, RES_LOG_ERROR, "'%s': reference count overflow",
				info->path);
			return RESOURCE_REFCOUNT_EXCEPTION;
		}
		entry->refcount++;
		resource_cache_lru_remove(manager, index);
		if(flags & RES_PERMANENT)
		{
			entry->permanent = 1;
		}
		if(flags & RES_NO_FALLBACK)
		{
			entry->no_fallback = 1;
		}
		*out = manager_handle(manager, index);
		if((flags & RES_SYNC) && RES_STAGE_QUEUED == entry->stage)
		{
			manager_process(manager, index, depth);
		}
		return RETURN_SUCCESS;
	}
	index = manager_slot_alloc(manager, &code);
	if(RES_INDEX_NONE == index)
	{
		if(RESOURCE_TABLE_FULL_EXCEPTION == code)
		{
			resource_manager_set_error(manager, code, RES_LOG_ERROR, "request '%s': %u slots in use", info->path,
				(unsigned)manager->slot_count);
		}
		else
		{
			resource_manager_set_error(manager, code, RES_LOG_ERROR, "request '%s': slot table growth failed", info->path);
		}
		return code;
	}
	entry = resource_manager_slot(manager, index);
	entry->type = info->type;
	entry->id = info->id;
	entry->loader = loader;
	entry->state = RES_LOADING;
	entry->stage = RES_STAGE_QUEUED;
	entry->refcount = 1;
	entry->permanent = (flags & RES_PERMANENT) ? 1u : 0u;
	entry->no_fallback = (flags & RES_NO_FALLBACK) ? 1u : 0u;
	memcpy(entry->path, info->path, strlen(info->path) + 1u);
	entry->path_hash = manager_hash_path(entry->path);
	index_insert(manager, index);
	resource_list_push_back(manager, &manager->queue, index);
	*out = manager_handle(manager, index);
	if(flags & RES_SYNC)
	{
		manager_process(manager, index, depth);
	}
	return RETURN_SUCCESS;
}

/* ------------------------------------------------------------------ */
/* Loader context API                                                  */
/* ------------------------------------------------------------------ */

void resource_loader_set_memory(resource_loader_ctx* ctx, size_t cpu_bytes, size_t gpu_bytes)
{
	if(NULL == ctx)
	{
		return;
	}
	ctx->cpu_bytes = cpu_bytes;
	ctx->gpu_bytes = gpu_bytes;
}

const char* resource_loader_path(const resource_loader_ctx* ctx)
{
	return (NULL == ctx || NULL == ctx->path) ? "" : ctx->path;
}

void* resource_loader_alloc(resource_loader_ctx* ctx, size_t size)
{
	if(NULL == ctx || NULL == ctx->manager || 0u == size)
	{
		return NULL;
	}
	return ctx->manager->allocator.alloc(ctx->manager->allocator.user, size);
}

void resource_loader_free(resource_loader_ctx* ctx, void* pointer)
{
	if(NULL == ctx || NULL == ctx->manager || NULL == pointer)
	{
		return;
	}
	ctx->manager->allocator.release(ctx->manager->allocator.user, pointer);
}

/* ------------------------------------------------------------------ */
/* Handles                                                             */
/* ------------------------------------------------------------------ */

resource_handle resource_handle_invalid(void)
{
	resource_handle handle = {0u, 0u};
	return handle;
}

int resource_handle_equal(resource_handle a, resource_handle b)
{
	return (a.index == b.index && a.generation == b.generation) ? 1 : 0;
}

int resource_handle_is_set(resource_handle h)
{
	return (0u != h.generation) ? 1 : 0;
}

/* ------------------------------------------------------------------ */
/* Lifetime                                                            */
/* ------------------------------------------------------------------ */

void resource_manager_config_init(resource_manager_config* config)
{
	if(NULL == config)
	{
		return;
	}
	memset(config, 0, sizeof(*config));
	config->max_resources = 0; // grow on demand up to RES_MAX_CAPACITY / croissance à la demande
	config->max_assets = 0;
	config->mode = ASSET_MODE_DEV;
	config->max_loads_per_update = RES_DEFAULT_LOADS_PER_UPDATE;
	config->max_unloads_per_update = RES_DEFAULT_UNLOADS_PER_UPDATE;
}

AbyssalReturnCode resource_manager_init(const resource_manager_config* config, resource_manager** out)
{
	resource_manager* manager;
	resource_allocator allocator;
	asset_registry_config registry_config;
	uint32_t max_slots;
	size_t head_size, dep_bytes, total;
	unsigned char* block;
	AbyssalReturnCode code;
	if(NULL == config || NULL == out)
	{
		return NULL_POINTER_EXCEPTION;
	}
	*out = NULL;
	if(NULL == config->fs.read_all || NULL == config->fs.free_data)
	{
		return NULL_POINTER_EXCEPTION;
	}
	max_slots = (0u == config->max_resources) ? RES_MAX_CAPACITY : config->max_resources;
	if(max_slots > RES_MAX_CAPACITY)
	{
		return INVALID_PARAMETER_EXCEPTION;
	}
	allocator = config->allocator;
	if(NULL == allocator.alloc || NULL == allocator.release)
	{
		allocator.alloc = manager_default_alloc;
		allocator.release = manager_default_release;
		allocator.user = NULL;
	}
	head_size = manager_align(sizeof(resource_manager));
	dep_bytes = manager_align(sizeof(resource_dep_list) * RES_DEP_LIST_COUNT);
	total = head_size + dep_bytes;
	block = (unsigned char*)allocator.alloc(allocator.user, total);
	if(NULL == block)
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	memset(block, 0, total);
	manager = (resource_manager*)block;
	manager->allocator = allocator;
	manager->log = config->log;
	manager->log_user = config->log_user;
	manager->fs = config->fs;
	manager->max_slots = max_slots;
	manager->dep_lists = (resource_dep_list*)(block + head_size);
	manager->path_index = (uint32_t*)allocator.alloc(allocator.user, sizeof(uint32_t) * RES_INDEX_INITIAL);
	if(NULL == manager->path_index)
	{
		allocator.release(allocator.user, block);
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	memset(manager->path_index, 0, sizeof(uint32_t) * RES_INDEX_INITIAL);
	manager->index_mask = RES_INDEX_INITIAL - 1u;
	manager->free_head = RES_INDEX_NONE; // first slots created by the first request / créés à la première requête
	manager->queue.head = manager->queue.tail = RES_INDEX_NONE;
	manager->lru.head = manager->lru.tail = RES_INDEX_NONE;
	manager->cache_ttl_ns = config->cache_ttl_ns;
	manager->cache_max_cpu_bytes = config->cache_max_cpu_bytes;
	manager->cache_max_gpu_bytes = config->cache_max_gpu_bytes;
	manager->max_loads_per_update = (0u == config->max_loads_per_update)
		? RES_DEFAULT_LOADS_PER_UPDATE : config->max_loads_per_update;
	manager->max_unloads_per_update = (0u == config->max_unloads_per_update)
		? RES_DEFAULT_UNLOADS_PER_UPDATE : config->max_unloads_per_update;
	manager->dependency_failure_fails_parent = config->dependency_failure_fails_parent;
	manager->last_error = CREATE_RETURN_INFO(RETURN_SUCCESS);
	resource_placeholders_init(&manager->placeholders);

	asset_registry_config_init(&registry_config);
	registry_config.capacity = config->max_assets;
	registry_config.mode = config->mode;
	registry_config.allocator = allocator;
	registry_config.log = config->log;
	registry_config.log_user = config->log_user;
	code = asset_registry_create(&registry_config, &manager->registry);
	if(RETURN_SUCCESS != code)
	{
		allocator.release(allocator.user, manager->path_index);
		allocator.release(allocator.user, block);
		return code;
	}
	*out = manager;
	return RETURN_SUCCESS;
}

void resource_manager_shutdown(resource_manager* manager)
{
	resource_allocator allocator;
	resource_placeholder placeholder;
	uint32_t i, destroyed = 0, leaked = 0;
	if(NULL == manager)
	{
		return;
	}
	for(i = 0; i < manager->slot_count; i++)
	{
		const resource_entry* entry = resource_manager_slot(manager, i);
		uint32_t external;
		if(!entry->in_use)
		{
			continue;
		}
		external = entry->refcount - ((entry->parent_refs <= entry->refcount) ? entry->parent_refs : entry->refcount);
		if(external > 0u && !entry->permanent)
		{
			leaked++;
			resource_manager_log(manager, RES_LOG_WARNING, "resource '%s' still referenced at shutdown (%u reference(s))",
				entry->path, (unsigned)external);
		}
	}
	for(i = 0; i < manager->slot_count; i++)
	{
		resource_entry* entry = resource_manager_slot(manager, i);
		if(!entry->in_use)
		{
			continue;
		}
		if(RES_LOADED == entry->state && NULL != entry->payload)
		{
			resource_loader_slot* slot = &manager->loaders[entry->loader];
			resource_loader_ctx ctx;
			resource_manager_ctx_init(&ctx, manager, entry->path);
			slot->loader.destroy(slot->loader.user, &ctx, entry->payload);
			entry->payload = NULL;
			destroyed++;
		}
		entry->in_use = 0;
	}
	while(resource_placeholders_pop(&manager->placeholders, &placeholder))
	{
		uint32_t loader = manager_find_loader(manager, placeholder.type);
		resource_loader_ctx ctx;
		resource_manager_ctx_init(&ctx, manager, "");
		if(RES_INDEX_NONE != loader)
		{
			manager->loaders[loader].loader.destroy(manager->loaders[loader].loader.user, &ctx, placeholder.payload);
		}
	}
	resource_manager_log(manager, RES_LOG_INFO, "resource manager shutdown: %u payload(s) destroyed, %u leaked resource(s)",
		(unsigned)destroyed, (unsigned)leaked);
	asset_registry_destroy(manager->registry);
	allocator = manager->allocator;
	for(i = 0; i < manager->chunk_count; i++)
	{
		allocator.release(allocator.user, manager->chunks[i]);
	}
	allocator.release(allocator.user, manager->chunks);
	allocator.release(allocator.user, manager->path_index);
	allocator.release(allocator.user, manager);
}

AbyssalReturnCode resource_manager_register_loader(resource_manager* manager, const resource_loader* loader)
{
	resource_loader_slot* slot;
	if(NULL == manager || NULL == loader)
	{
		return NULL_POINTER_EXCEPTION;
	}
	if(RES_NONE == loader->type || NULL == loader->decode || NULL == loader->destroy
		|| (NULL != loader->finalize && NULL == loader->destroy_cpu)
		|| loader->user_size > RES_LOADER_USER_COPY_MAX || (0u != loader->user_size && NULL == loader->user))
	{
		resource_manager_set_error(manager, INVALID_PARAMETER_EXCEPTION, RES_LOG_ERROR, "loader for type %u incomplete",
			(unsigned)loader->type);
		return INVALID_PARAMETER_EXCEPTION;
	}
	if(RES_INDEX_NONE != manager_find_loader(manager, loader->type))
	{
		resource_manager_set_error(manager, INVALID_PARAMETER_EXCEPTION, RES_LOG_ERROR, "loader for type %u already registered",
			(unsigned)loader->type);
		return INVALID_PARAMETER_EXCEPTION;
	}
	if(manager->loader_count >= RES_MAX_LOADERS)
	{
		resource_manager_set_error(manager, RESOURCE_TABLE_FULL_EXCEPTION, RES_LOG_ERROR, "loader table full (%u)",
			(unsigned)RES_MAX_LOADERS);
		return RESOURCE_TABLE_FULL_EXCEPTION;
	}
	slot = &manager->loaders[manager->loader_count];
	memset(slot, 0, sizeof(*slot));
	slot->loader = *loader;
	if(0u != loader->user_size)
	{
		/* the callbacks get the manager-owned copy: the caller's block may be short-lived */
		memcpy(slot->user_copy.bytes, loader->user, loader->user_size);
		slot->loader.user = slot->user_copy.bytes;
	}
	loader = &slot->loader;
	if(NULL != loader->make_placeholder)
	{
		resource_loader_ctx ctx;
		void* placeholder = NULL;
		AbyssalReturnCode code;
		resource_manager_ctx_init(&ctx, manager, "");
		code = loader->make_placeholder(loader->user, &ctx, &placeholder);
		if(RETURN_SUCCESS != code)
		{
			if(NULL != placeholder)
			{
				loader->destroy(loader->user, &ctx, placeholder);
			}
			resource_manager_set_error(manager, code, RES_LOG_ERROR, "placeholder of type %u failed", (unsigned)loader->type);
			return code;
		}
		if(NULL != placeholder)
		{
			code = resource_placeholders_add(&manager->placeholders, loader->type, placeholder, ctx.cpu_bytes,
				ctx.gpu_bytes);
			if(RETURN_SUCCESS != code)
			{
				loader->destroy(loader->user, &ctx, placeholder);
				resource_manager_set_error(manager, code, RES_LOG_ERROR, "placeholder of type %u not stored", (unsigned)loader->type);
				return code;
			}
		}
	}
	manager->loader_count++;
	return RETURN_SUCCESS;
}

asset_registry* resource_manager_registry(resource_manager* manager)
{
	return (NULL == manager) ? NULL : manager->registry;
}

/* ------------------------------------------------------------------ */
/* Requests and references                                             */
/* ------------------------------------------------------------------ */

resource_handle resource_request(resource_manager* manager, resource_type type, const char* path, uint32_t flags)
{
	resource_handle handle = resource_handle_invalid();
	if(NULL == manager)
	{
		return handle;
	}
	if(NULL == path)
	{
		resource_manager_set_error(manager, NULL_POINTER_EXCEPTION, RES_LOG_ERROR, "request with a NULL path");
		return handle;
	}
	resource_manager_request_entry(manager, type, path, flags & (RES_SYNC | RES_PERMANENT | RES_NO_FALLBACK), 0, &handle);
	return handle;
}

resource_handle resource_request_id(resource_manager* manager, asset_id id, uint32_t flags)
{
	const asset_info* info;
	char path[RES_PATH_MAX];
	if(NULL == manager)
	{
		return resource_handle_invalid();
	}
	info = asset_registry_find_id(manager->registry, id);
	if(NULL == info)
	{
		resource_manager_set_error(manager, RESOURCE_UNDECLARED_EXCEPTION, RES_LOG_ERROR, "request of unknown id 0x%08x",
			(unsigned)id);
		return resource_handle_invalid();
	}
	snprintf(path, sizeof(path), "%s", info->path);
	return resource_request(manager, info->type, path, flags);
}

AbyssalReturnCode resource_retain(resource_manager* manager, resource_handle handle)
{
	resource_entry* entry;
	if(NULL == manager)
	{
		return NULL_POINTER_EXCEPTION;
	}
	entry = resource_manager_entry(manager, handle);
	if(NULL == entry)
	{
		resource_manager_set_error(manager, RESOURCE_INVALID_HANDLE_EXCEPTION, RES_LOG_WARNING,
			"retain of invalid handle {%u, %u}", (unsigned)handle.index, (unsigned)handle.generation);
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	}
	if(UINT32_MAX == entry->refcount)
	{
		resource_manager_set_error(manager, RESOURCE_REFCOUNT_EXCEPTION, RES_LOG_ERROR, "'%s': reference count overflow",
			entry->path);
		return RESOURCE_REFCOUNT_EXCEPTION;
	}
	entry->refcount++;
	resource_cache_lru_remove(manager, handle.index);
	return RETURN_SUCCESS;
}

AbyssalReturnCode resource_release(resource_manager* manager, resource_handle handle)
{
	resource_entry* entry;
	if(NULL == manager)
	{
		return NULL_POINTER_EXCEPTION;
	}
	entry = resource_manager_entry(manager, handle);
	if(NULL == entry)
	{
		resource_manager_set_error(manager, RESOURCE_INVALID_HANDLE_EXCEPTION, RES_LOG_WARNING,
			"release of invalid handle {%u, %u}", (unsigned)handle.index, (unsigned)handle.generation);
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	}
	if(0u == entry->refcount)
	{
		resource_manager_set_error(manager, RESOURCE_REFCOUNT_EXCEPTION, RES_LOG_WARNING,
			"'%s': release with no reference left (double release)", entry->path);
		return RESOURCE_REFCOUNT_EXCEPTION;
	}
	entry->refcount--;
	if(0u == entry->refcount)
	{
		resource_cache_ref_dropped(manager, handle.index);
	}
	return RETURN_SUCCESS;
}

/* ------------------------------------------------------------------ */
/* Queries                                                             */
/* ------------------------------------------------------------------ */

resource_state resource_state_of(const resource_manager* manager, resource_handle handle)
{
	const resource_entry* entry = resource_manager_entry(manager, handle);
	return (NULL == entry) ? RES_UNLOADED : entry->state;
}

int resource_is_ready(const resource_manager* manager, resource_handle handle)
{
	return (RES_LOADED == resource_state_of(manager, handle)) ? 1 : 0;
}

const void* resource_get(const resource_manager* manager, resource_handle handle)
{
	const resource_entry* entry = resource_manager_entry(manager, handle);
	if(NULL == entry)
	{
		return NULL;
	}
	if(RES_LOADED == entry->state)
	{
		return entry->payload;
	}
	if(RES_FAILED == entry->state && !entry->no_fallback)
	{
		return resource_placeholders_find(&manager->placeholders, entry->type);
	}
	return NULL;
}

const resource_text* resource_get_text(const resource_manager* manager, resource_handle handle)
{
	if(RES_TEXT != resource_type_of(manager, handle))
	{
		return NULL;
	}
	return (const resource_text*)resource_get(manager, handle);
}

const resource_data* resource_get_data(const resource_manager* manager, resource_handle handle)
{
	if(RES_DATA != resource_type_of(manager, handle))
	{
		return NULL;
	}
	return (const resource_data*)resource_get(manager, handle);
}

const resource_font* resource_get_font(const resource_manager* manager, resource_handle handle)
{
	if(RES_FONT != resource_type_of(manager, handle))
	{
		return NULL;
	}
	return (const resource_font*)resource_get(manager, handle);
}

const resource_image* resource_get_image(const resource_manager* manager, resource_handle handle)
{
	if(RES_IMAGE != resource_type_of(manager, handle))
	{
		return NULL;
	}
	return (const resource_image*)resource_get(manager, handle);
}

const resource_audio_pcm* resource_get_audio(const resource_manager* manager, resource_handle handle)
{
	if(RES_AUDIO != resource_type_of(manager, handle))
	{
		return NULL;
	}
	return (const resource_audio_pcm*)resource_get(manager, handle);
}

const resource_shader* resource_get_shader(const resource_manager* manager, resource_handle handle)
{
	if(RES_SHADER != resource_type_of(manager, handle))
	{
		return NULL;
	}
	return (const resource_shader*)resource_get(manager, handle);
}

resource_type resource_type_of(const resource_manager* manager, resource_handle handle)
{
	const resource_entry* entry = resource_manager_entry(manager, handle);
	return (NULL == entry) ? RES_NONE : entry->type;
}

uint32_t resource_refcount(const resource_manager* manager, resource_handle handle)
{
	const resource_entry* entry = resource_manager_entry(manager, handle);
	return (NULL == entry) ? 0u : entry->refcount;
}

int resource_is_degraded(const resource_manager* manager, resource_handle handle)
{
	const resource_entry* entry = resource_manager_entry(manager, handle);
	return (NULL != entry && RES_LOADED == entry->state && entry->degraded) ? 1 : 0;
}

AbyssalReturnCode resource_error(const resource_manager* manager, resource_handle handle, AbyssalReturnInfo* info,
	char* detail, size_t detail_cap)
{
	const resource_entry* entry;
	if(NULL == manager)
	{
		return NULL_POINTER_EXCEPTION;
	}
	entry = resource_manager_entry(manager, handle);
	if(NULL == entry)
	{
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	}
	if(RES_FAILED == entry->state)
	{
		manager_copy_error(&entry->error, entry->error_detail, info, detail, detail_cap);
	}
	else
	{
		AbyssalReturnInfo none = CREATE_RETURN_INFO(RETURN_SUCCESS);
		manager_copy_error(&none, "", info, detail, detail_cap);
	}
	return RETURN_SUCCESS;
}

AbyssalReturnCode resource_manager_last_error(const resource_manager* manager, AbyssalReturnInfo* info,
	char* detail, size_t detail_cap)
{
	if(NULL == manager)
	{
		return NULL_POINTER_EXCEPTION;
	}
	manager_copy_error(&manager->last_error, manager->last_error_detail, info, detail, detail_cap);
	return RETURN_SUCCESS;
}

/* ------------------------------------------------------------------ */
/* Update / cache                                                      */
/* ------------------------------------------------------------------ */

void resource_manager_update(resource_manager* manager, uint64_t now_ns)
{
	uint32_t loads = 0;
	if(NULL == manager)
	{
		return;
	}
	manager->now_ns = now_ns;
	while(loads < manager->max_loads_per_update && RES_INDEX_NONE != manager->queue.head)
	{
		manager_process(manager, manager->queue.head, 0);
		loads++;
	}
	resource_cache_evict(manager, now_ns);
}

void resource_manager_stats(const resource_manager* manager, resource_stats* stats)
{
	uint32_t i;
	if(NULL == stats)
	{
		return;
	}
	memset(stats, 0, sizeof(*stats));
	if(NULL == manager)
	{
		return;
	}
	for(i = 0; i < manager->slot_count; i++)
	{
		const resource_entry* entry = resource_manager_slot(manager, i);
		if(!entry->in_use)
		{
			continue;
		}
		stats->references += entry->refcount;
		stats->permanent += entry->permanent ? 1u : 0u;
		switch(entry->state)
		{
			case RES_LOADED:
				stats->loaded++;
				stats->degraded += entry->degraded ? 1u : 0u;
				if(entry->in_lru)
				{
					stats->unused++;
					stats->unused_cpu_bytes += entry->cpu_bytes;
					stats->unused_gpu_bytes += entry->gpu_bytes;
				}
				break;
			case RES_LOADING:
				stats->loading++;
				break;
			case RES_FAILED:
				stats->failed++;
				break;
			default:
				break;
		}
	}
	resource_placeholders_totals(&manager->placeholders, &stats->placeholders, &stats->placeholder_cpu_bytes,
		&stats->placeholder_gpu_bytes);
	stats->cpu_bytes = manager->cpu_bytes;
	stats->gpu_bytes = manager->gpu_bytes;
	stats->peak_cpu_bytes = manager->peak_cpu_bytes;
	stats->peak_gpu_bytes = manager->peak_gpu_bytes;
	stats->loads_completed = manager->loads_completed;
	stats->loads_failed = manager->loads_failed;
	stats->unloads = manager->unloads;
}
