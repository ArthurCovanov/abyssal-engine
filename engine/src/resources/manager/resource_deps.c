/**
 * @file    resource_deps.c
 * @brief   INTERNAL: resource dependencies (edges, cycles, release at unload).
 *
 * @details After a parent's decode, every dependency (ids declared in the
 *          registry / manifest, then paths reported by the loader through
 *          resource_loader_add_dependency) is requested with RES_SYNC at
 *          depth + 1, so the parent is published only after its children
 *          are LOADED or FAILED. Each edge holds one reference recorded in
 *          the parent's deps[] (parent_refs on the child). An edge to an
 *          entry still being processed (on the processing stack) closes a
 *          cycle, and depth > RES_MAX_DEPTH is refused: both give
 *          RESOURCE_DEPENDENCY_CYCLE_EXCEPTION, the edge is not added and
 *          the parent FAILS. A child that failed for its own reason only
 *          degrades the parent (or fails it when
 *          dependency_failure_fails_parent is set). References are released
 *          when the parent is actually unloaded (decision D4). The cascade is
 *          a bounded recursion: resource_cache_entry_destroy ->
 *          resource_deps_release -> resource_cache_ref_dropped, which sends a
 *          LOADED child to the LRU (no recursion) but destroys a FAILED or
 *          never processed child at once (and that child may hold edges of
 *          its own); the depth is bounded by the dependency depth, i.e.
 *          <= RES_MAX_DEPTH + 1 nested destroys.
 *
 * @par Français
 *          Dépendances : demandées après le décodage du parent (RES_SYNC,
 *          profondeur + 1), une référence par arête, cycle ou profondeur
 *          excessive refusés (le parent échoue), dépendance en échec =
 *          parent dégradé (ou en échec en mode strict), libération au
 *          déchargement réel (D4).
 *
 * @note    Abyssal Engine
 */

#include "resources/manager/resource_manager_internal.h"

#include <stdio.h>

/** Drop the references an entry holds on its dependencies (decision D4: at actual unload). */
void resource_deps_release(resource_manager* manager, resource_entry* entry)
{
	uint32_t i;
	for(i = 0; i < entry->dep_count; i++)
	{
		resource_entry* child = resource_manager_entry(manager, entry->deps[i]);
		if(NULL == child || 0u == child->refcount)
		{
			resource_manager_log(manager, RES_LOG_ERROR, "resource '%s': dependency handle %u invalid at unload",
				entry->path, (unsigned)entry->deps[i].index);
			continue;
		}
		child->refcount--;
		if(child->parent_refs > 0u)
		{
			child->parent_refs--;
		}
		if(0u == child->refcount)
		{
			resource_cache_ref_dropped(manager, entry->deps[i].index);
		}
	}
	entry->dep_count = 0;
}

/**
 * Request one dependency of parent and record the reference.
 * Returns the request status: RETURN_SUCCESS when the edge was added (the
 * child may still have FAILED: *child_error then holds its stored error), or
 * the refusal (RESOURCE_DEPENDENCY_CYCLE_EXCEPTION for an edge closing a
 * cycle / exceeding the depth, RESOURCE_TABLE_FULL_EXCEPTION, ...). Keeping
 * the two apart stops a child that failed because of its OWN cycle edge from
 * being taken for a cycle closed by this parent.
 */
static AbyssalReturnCode deps_add_edge(resource_manager* manager, uint32_t parent_index, resource_type type,
	const char* path, uint32_t depth, AbyssalReturnCode* child_error)
{
	resource_entry* parent = resource_manager_slot(manager, parent_index);
	resource_entry* child;
	resource_handle handle;
	AbyssalReturnCode code;
	uint32_t i;
	*child_error = RETURN_SUCCESS;
	if(parent->dep_count >= RES_MAX_DEPS)
	{
		return RESOURCE_TABLE_FULL_EXCEPTION;
	}
	code = resource_manager_request_entry(manager, type, path, RES_SYNC | RES_FLAG_DEPENDENCY, depth + 1u, &handle);
	if(RETURN_SUCCESS != code)
	{
		return code;
	}
	child = resource_manager_slot(manager, handle.index);
	for(i = 0; i < parent->dep_count; i++)
	{
		if(resource_handle_equal(parent->deps[i], handle))
		{
			/* duplicate edge: give back the reference the request just took. The existing edge
			 * still holds one, so the count stays >= 1 and resource_cache_ref_dropped is not needed. */
			child->refcount--;
			*child_error = (RES_FAILED == child->state) ? child->error.code : RETURN_SUCCESS;
			return RETURN_SUCCESS;
		}
	}
	child->parent_refs++;
	parent->deps[parent->dep_count++] = handle;
	*child_error = (RES_FAILED == child->state) ? child->error.code : RETURN_SUCCESS;
	return RETURN_SUCCESS;
}

void resource_deps_resolve(resource_manager* manager, uint32_t index, const resource_dep_list* reported, uint32_t depth,
	AbyssalReturnCode* cycle_code, AbyssalReturnCode* dep_code, char* failed_path, size_t failed_cap)
{
	const resource_entry* entry = resource_manager_slot(manager, index);
	const asset_info* info;
	AbyssalReturnCode code;
	AbyssalReturnCode child_error = RETURN_SUCCESS;
	uint32_t i;
	*cycle_code = RETURN_SUCCESS;
	*dep_code = RETURN_SUCCESS;
	failed_path[0] = '\0';
	info = asset_registry_find_id(manager->registry, entry->id);
	for(i = 0; NULL != info && i < info->dep_count && RETURN_SUCCESS == *cycle_code; i++)
	{
		const asset_info* dep = asset_registry_find_id(manager->registry, info->deps[i]);
		if(NULL == dep)
		{
			if(RETURN_SUCCESS == *dep_code)
			{
				*dep_code = RESOURCE_UNDECLARED_EXCEPTION;
				snprintf(failed_path, failed_cap, "id 0x%08x", (unsigned)info->deps[i]);
			}
			continue;
		}
		/* dep->path stays valid: the registry table is append-only and never moves */
		code = deps_add_edge(manager, index, dep->type, dep->path, depth, &child_error);
		if(RESOURCE_DEPENDENCY_CYCLE_EXCEPTION == code)
		{
			*cycle_code = code;
			snprintf(failed_path, failed_cap, "%s", dep->path);
			continue;
		}
		if(RETURN_SUCCESS == code)
		{
			code = child_error;
		}
		if(RETURN_SUCCESS != code && RETURN_SUCCESS == *dep_code)
		{
			*dep_code = code;
			snprintf(failed_path, failed_cap, "%s", dep->path);
		}
	}
	for(i = 0; i < reported->count && RETURN_SUCCESS == *cycle_code; i++)
	{
		code = deps_add_edge(manager, index, reported->types[i], reported->paths[i], depth, &child_error);
		if(RESOURCE_DEPENDENCY_CYCLE_EXCEPTION == code)
		{
			*cycle_code = code;
			snprintf(failed_path, failed_cap, "%s", reported->paths[i]);
			continue;
		}
		if(RETURN_SUCCESS == code)
		{
			code = child_error;
		}
		if(RETURN_SUCCESS != code && RETURN_SUCCESS == *dep_code)
		{
			*dep_code = code;
			snprintf(failed_path, failed_cap, "%s", reported->paths[i]);
		}
	}
}

AbyssalReturnCode resource_loader_add_dependency(resource_loader_ctx* ctx, resource_type type, const char* path)
{
	AbyssalReturnCode code;
	if(NULL == ctx || NULL == path)
	{
		return NULL_POINTER_EXCEPTION;
	}
	if(NULL == ctx->deps)
	{
		return RESOURCE_NOT_READY_EXCEPTION;
	}
	if(ctx->deps->count >= RES_MAX_DEPS)
	{
		return RESOURCE_TABLE_FULL_EXCEPTION;
	}
	code = asset_path_normalize(path, ctx->deps->paths[ctx->deps->count], RES_PATH_MAX);
	if(RETURN_SUCCESS != code)
	{
		return code;
	}
	ctx->deps->types[ctx->deps->count] = type;
	ctx->deps->count++;
	return RETURN_SUCCESS;
}
