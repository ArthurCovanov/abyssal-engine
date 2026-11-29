/**
 * @file    resource_manager_internal.h
 * @brief   INTERNAL to resources/manager/: shared state of resource_manager.c,
 *          resource_cache.c and resource_deps.c.
 *
 * @details Slot (entry) layout, intrusive lists, loader context and manager
 *          struct, plus the helpers the three files share. Never included
 *          outside resources/manager/ (loaders only see resource_loader.h).
 *          resource_manager.c: lifetime, slots, path index, pipeline,
 *          requests, queries, stats. resource_cache.c: queue/LRU lists,
 *          reference drop, unload, ttl / budget eviction, unload_unused.
 *          resource_deps.c: dependency edges, cycle / depth handling,
 *          release at unload (D4), loader-side dependency declaration.
 *
 * @par Français
 *          Interne à resources/manager/ : état partagé par
 *          resource_manager.c (cycle de vie, slots, pipeline, requêtes),
 *          resource_cache.c (listes, déchargement, éviction) et
 *          resource_deps.c (dépendances, cycles, libération au
 *          déchargement). Jamais inclus hors de resources/manager/.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_RESOURCE_MANAGER_INTERNAL_H_
#define _INC_RESOURCE_MANAGER_INTERNAL_H_

#include <stdarg.h>

#include "resources/manager/resource_manager.h"
#include "resources/placeholder/resource_placeholders.h"

/** "No slot" marker of the intrusive lists. / Marqueur "aucun slot" des listes intrusives. */
#define RES_INDEX_NONE 0xFFFFFFFFu
/** Slots per chunk of the slot table: the table grows by whole chunks on demand and a slot never
 *  moves once created (entry pointers stay valid). / Slots par bloc : la table grandit par blocs. */
#define RES_CHUNK_SLOTS 32u
/** Initial size of the path index (power of two); doubled before it is half full. / Taille initiale de l'index. */
#define RES_INDEX_INITIAL 64u
/** Hard slot limit. / Limite dure de slots. */
#define RES_MAX_CAPACITY (1u << 20)
/** Defaults of the per-update work bounds. / Bornes par défaut du travail par update. */
#define RES_DEFAULT_LOADS_PER_UPDATE 8u
#define RES_DEFAULT_UNLOADS_PER_UPDATE 16u
/** Internal request flag: the request comes from a parent's dependency list. */
#define RES_FLAG_DEPENDENCY (1u << 16)
/** Alignment of the sub-blocks carved in the single allocation. */
#define RES_BLOCK_ALIGN 16u

/** Pipeline stage of an entry (internal). / Étape de pipeline (interne). */
enum
{
	RES_STAGE_IDLE = 0, /**< Not in the pipeline. */
	RES_STAGE_QUEUED,   /**< In the request queue. */
	RES_STAGE_RUNNING   /**< Being processed (on the processing stack). */
};

typedef struct resource_entry
{
	uint32_t generation;       /**< >= 1; bumped when the slot is freed. */
	uint8_t in_use;
	uint8_t permanent;         /**< Never enters the LRU. */
	uint8_t no_fallback;       /**< get() on FAILED returns NULL. */
	uint8_t degraded;          /**< LOADED with a failed dependency. */
	uint8_t stage;             /**< RES_STAGE_*. */
	uint8_t in_lru;
	resource_type type;
	resource_state state;
	uint32_t refcount;         /**< All references (external + parents). */
	uint32_t parent_refs;      /**< Part of refcount held by parents. */
	asset_id id;
	uint32_t loader;           /**< Index in manager->loaders. */
	uint32_t path_hash;
	void* payload;             /**< Set only when LOADED. */
	size_t cpu_bytes;
	size_t gpu_bytes;
	uint32_t dep_count;
	resource_handle deps[RES_MAX_DEPS]; /**< References this entry holds. */
	uint64_t last_release_ns;  /**< Cache clock (valid in the LRU). */
	uint32_t link_prev;        /**< Queue or LRU link. */
	uint32_t link_next;
	uint32_t free_next;        /**< Free list link when !in_use. */
	AbyssalReturnInfo error;   /**< First failure. */
	char error_detail[RES_ERROR_DETAIL_MAX];
	char path[RES_PATH_MAX];
} resource_entry;

typedef struct resource_list
{
	uint32_t head;
	uint32_t tail;
	uint32_t count;
} resource_list;

typedef struct resource_loader_slot
{
	resource_loader loader;
	/** Copy of *loader.user when loader.user_size > 0 (loader.user then points here; slots never move). */
	union
	{
		max_align_t align;
		unsigned char bytes[RES_LOADER_USER_COPY_MAX];
	} user_copy;
} resource_loader_slot;

/**
 * Dependencies reported by one decode (~4 KB). Not on the stack: the manager
 * owns RES_MAX_DEPTH + 1 of them, one per processing depth, allocated once at
 * init. A decode at depth d fills list d; its children are processed at d + 1,
 * so a list is never reused while still being read.
 */
typedef struct resource_dep_list
{
	uint32_t count;
	resource_type types[RES_MAX_DEPS];
	char paths[RES_MAX_DEPS][RES_PATH_MAX];
} resource_dep_list;

/** Number of dependency lists (processing depths 0..RES_MAX_DEPTH). */
#define RES_DEP_LIST_COUNT (RES_MAX_DEPTH + 1u)

/** Loader context: small, lives on the stack of every callback site. */
struct resource_loader_ctx
{
	resource_manager* manager;
	const char* path;
	resource_dep_list* deps;   /**< Non-NULL only during decode (accepts dependencies). */
	size_t cpu_bytes;
	size_t gpu_bytes;
};

struct resource_manager
{
	resource_allocator allocator;
	resource_log_fn log;
	void* log_user;
	file_system fs;
	asset_registry* registry;
	uint32_t max_slots;        /**< Hard maximum of slots (config max_resources, 0 = RES_MAX_CAPACITY). */
	uint32_t slot_count;       /**< Slots created so far (grown by RES_CHUNK_SLOTS, capped at max_slots). */
	resource_entry** chunks;   /**< Chunk directory: chunk c holds slots c * RES_CHUNK_SLOTS ... */
	uint32_t chunk_count;      /**< Chunks allocated. */
	uint32_t chunk_capacity;   /**< Entries of the directory. */
	uint32_t index_mask;       /**< Path index size - 1 (power of two, >= 2 x slot_count). */
	uint32_t* path_index;      /**< Values = slot index + 1, 0 = empty (separate allocation). */
	resource_dep_list* dep_lists; /**< RES_DEP_LIST_COUNT lists, one per processing depth. */
	uint32_t free_head;
	resource_list queue;
	resource_list lru;
	resource_loader_slot loaders[RES_MAX_LOADERS];
	uint32_t loader_count;
	resource_placeholder_table placeholders;
	uint64_t now_ns;
	uint64_t cache_ttl_ns;
	size_t cache_max_cpu_bytes;
	size_t cache_max_gpu_bytes;
	size_t cpu_bytes;
	size_t gpu_bytes;
	size_t unused_cpu_bytes;   /**< Part of cpu_bytes held by LRU entries (kept by the LRU helpers). */
	size_t unused_gpu_bytes;   /**< Part of gpu_bytes held by LRU entries. */
	size_t peak_cpu_bytes;
	size_t peak_gpu_bytes;
	uint32_t max_loads_per_update;
	uint32_t max_unloads_per_update;
	int dependency_failure_fails_parent;
	uint64_t loads_completed;
	uint64_t loads_failed;
	uint64_t unloads;
	AbyssalReturnInfo last_error;
	char last_error_detail[RES_ERROR_DETAIL_MAX];
};

/* ------------------------------------------------------------------ */
/* resource_manager.c                                                  */
/* ------------------------------------------------------------------ */

/** Entry of slot index (< slot_count). Slots live in chunks and never move. / Entrée du slot index. */
static inline resource_entry* resource_manager_slot(const resource_manager* manager, uint32_t index)
{
	return &(manager->chunks[index / RES_CHUNK_SLOTS][index % RES_CHUNK_SLOTS]);
}

/** Log through the injected sink (printf format). / Journalise via le puits injecté. */
void resource_manager_log(const resource_manager* manager, resource_log_level level, const char* format, ...);

/** Record the error of a failed API call (last_error) and log it. / Mémorise l'erreur du dernier appel. */
void resource_manager_set_error(resource_manager* manager, AbyssalReturnCode code, resource_log_level level,
	const char* format, ...);

/** Entry of a valid handle, NULL otherwise. / Entrée d'un handle valide, sinon NULL. */
resource_entry* resource_manager_entry(const resource_manager* manager, resource_handle handle);

/** Reset a loader context for path. / Réinitialise un contexte de loader. */
void resource_manager_ctx_init(resource_loader_ctx* ctx, resource_manager* manager, const char* path);

/** Remove from the path index, bump the generation, push on the free list. / Libère un slot. */
void resource_manager_slot_free(resource_manager* manager, uint32_t index);

/**
 * Request by path at depth (RES_FLAG_DEPENDENCY marks a dependency edge;
 * an edge to an entry being processed returns RESOURCE_DEPENDENCY_CYCLE_EXCEPTION).
 * Requête interne par chemin à la profondeur depth.
 */
AbyssalReturnCode resource_manager_request_entry(resource_manager* manager, resource_type type, const char* path,
	uint32_t flags, uint32_t depth, resource_handle* out);

/* ------------------------------------------------------------------ */
/* resource_cache.c                                                    */
/* ------------------------------------------------------------------ */

/** Append index to list. / Ajoute index en fin de liste. */
void resource_list_push_back(resource_manager* manager, resource_list* list, uint32_t index);

/** Unlink index from list. / Retire index de la liste. */
void resource_list_remove(resource_manager* manager, resource_list* list, uint32_t index);

/** Take index out of the LRU if it is there (keeps the unused byte totals). / Retire index de la LRU s'il y est. */
void resource_cache_lru_remove(resource_manager* manager, uint32_t index);

/** Destroy the payload (if any), drop dependencies and free the slot. / Détruit et libère une entrée. */
void resource_cache_entry_destroy(resource_manager* manager, uint32_t index);

/** refcount reached 0: LOADED -> cache, FAILED / not processed -> freed, permanent -> kept. */
void resource_cache_ref_dropped(resource_manager* manager, uint32_t index);

/** Unload expired / over-budget cached entries (bounded). / Décharge les entrées expirées ou hors budget. */
void resource_cache_evict(resource_manager* manager, uint64_t now_ns);

/* ------------------------------------------------------------------ */
/* resource_deps.c                                                     */
/* ------------------------------------------------------------------ */

/** Drop the references an entry holds on its dependencies (D4: at actual unload). */
void resource_deps_release(resource_manager* manager, resource_entry* entry);

/**
 * Request every dependency of entry index (registry-declared ids, then the
 * ones reported by decode in the list `reported`) and record the references. *cycle_code is
 * set when one of THIS entry's edges closes a cycle or exceeds the depth;
 * *dep_code holds the first failed dependency's error; failed_path names it.
 * Résout les dépendances de l'entrée index.
 */
void resource_deps_resolve(resource_manager* manager, uint32_t index, const resource_dep_list* reported, uint32_t depth,
	AbyssalReturnCode* cycle_code, AbyssalReturnCode* dep_code, char* failed_path, size_t failed_cap);

#endif /* _INC_RESOURCE_MANAGER_INTERNAL_H_ */
