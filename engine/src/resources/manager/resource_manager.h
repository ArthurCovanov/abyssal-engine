/**
 * @file    resource_manager.h
 * @brief   INTERNAL: resource manager (handles, refcount, cache, dependencies).
 *
 * @details Standalone object owned by the host, updated beside
 *          abyssal_engine_frame with the same clock (resource_manager_update).
 *          Synchronous mode only (Phase 2, decision D2): the pipeline
 *          read -> decode -> dependencies -> finalize -> publish runs inline
 *          inside resource_manager_update (bounded number of requests per
 *          call) or inside the request itself with RES_SYNC. Single thread:
 *          every function must be called from the thread that owns the
 *          manager. No engine.h change, not installed, not app-visible.
 *
 *          Memory: the slot table grows on demand by chunks (slots never
 *          move) and the path index is rebuilt at double size before it is
 *          half full; nothing is preallocated for a capacity (max_resources
 *          is a maximum). Payloads through the injectable allocator. Handles are
 *          {index, generation}; {0,0} is never valid and a handle kept after
 *          its slot was recycled is rejected (RESOURCE_INVALID_HANDLE_EXCEPTION).
 *          Handles do not record their manager: giving a handle to another
 *          manager is a caller error, rejected only when that manager's slot
 *          is free or has another generation.
 *
 *          Cache clock: the manager has no clock of its own. It keeps the
 *          now_ns of the last resource_manager_update and stamps a release
 *          (reference count reaching 0) with that value, not with the real
 *          release time; before the first update the value is 0. A host that
 *          calls update(now_ns) once per frame therefore ages a released
 *          entry from the start of the frame of the release (error <= one
 *          frame: the entry may leave the cache up to one frame early).
 *
 *          Lifetime of resource_get: the pointer is valid while the caller
 *          holds a reference; never keep it across resource_release.
 *
 * @par Français
 *          Gestionnaire de ressources autonome possédé par l'hôte, mis à
 *          jour à côté de abyssal_engine_frame avec la même horloge. Mode
 *          synchrone uniquement (phase 2) : le pipeline lecture -> décodage
 *          -> dépendances -> finalisation -> publication s'exécute dans
 *          update (nombre borné par appel) ou dans la requête avec RES_SYNC.
 *          Mono-thread. Handles {index, génération} ; {0,0} jamais valide.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_RESOURCE_MANAGER_H_
#define _INC_RESOURCE_MANAGER_H_

#include "resources/registry/asset_registry.h"
#include "resources/fs/file_system.h"
#include "resources/loader/resource_loader.h"
#include "resources/resource_types.h"

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * @brief   Resource handle. {0,0} is invalid; compare with resource_handle_equal.
 *
 * @par Français
 *          Handle de ressource. {0,0} est invalide.
 */
typedef struct resource_handle
{
	uint32_t index;      /**< Slot index. / Index du slot. */
	uint32_t generation; /**< Slot generation (>= 1 when valid). / Génération du slot (>= 1 si valide). */
} resource_handle;

/**
 * @brief   Creation parameters (start from resource_manager_config_init).
 *
 * @par Français
 *          Paramètres de création (partir de resource_manager_config_init).
 */
typedef struct resource_manager_config
{
	file_system fs;                    /**< Required read_all + free_data. / read_all + free_data requis. */
	resource_allocator allocator;      /**< alloc NULL = malloc/free. */
	resource_log_fn log;               /**< NULL = silent. / NULL = muet. */
	void* log_user;                    /**< User pointer of log. */
	uint32_t max_resources;            /**< Maximum slot count, slots created on demand (0 = RES_MAX_CAPACITY). / Nombre max de slots. */
	uint32_t max_assets;               /**< Maximum registry entries, created on demand (0 = the registry maximum). / Entrées max du registre. */
	asset_registry_mode mode;          /**< DEV (auto-declare) or PROD. */
	uint64_t cache_ttl_ns;             /**< Unreferenced LOADED entries live this long, counted from the last update() before the release. / Durée de vie en cache, depuis le dernier update() avant la libération. */
	size_t cache_max_cpu_bytes;        /**< Cache threshold on CPU bytes (eviction, never a refusal); 0 = unlimited. / Seuil du cache ; 0 = illimité. */
	size_t cache_max_gpu_bytes;        /**< Cache threshold on GPU bytes (eviction, never a refusal); 0 = unlimited. / Seuil du cache ; 0 = illimité. */
	uint32_t max_loads_per_update;     /**< Requests processed per update (0 = 8). / Requêtes traitées par update. */
	uint32_t max_unloads_per_update;   /**< Unloads per update (0 = 16). / Déchargements par update. */
	int dependency_failure_fails_parent; /**< 0: degraded parent (default), 1: parent FAILED. */
} resource_manager_config;

/**
 * @brief   Counters returned by resource_manager_stats.
 *
 * @par Français
 *          Compteurs rendus par resource_manager_stats.
 */
typedef struct resource_stats
{
	uint32_t loaded;            /**< Entries LOADED (in use or cached). */
	uint32_t loading;           /**< Entries LOADING. */
	uint32_t failed;            /**< Entries FAILED. */
	uint32_t unused;            /**< LOADED with 0 references (cache / LRU). */
	uint32_t permanent;         /**< Permanent entries. */
	uint32_t degraded;          /**< LOADED with at least one failed dependency. */
	uint32_t placeholders;      /**< Placeholders built by loaders. */
	uint64_t references;        /**< Sum of reference counts (dependency references included). */
	size_t cpu_bytes;           /**< CPU bytes of LOADED entries. */
	size_t gpu_bytes;           /**< GPU bytes of LOADED entries. */
	size_t unused_cpu_bytes;    /**< Part of cpu_bytes in the cache. */
	size_t unused_gpu_bytes;    /**< Part of gpu_bytes in the cache. */
	size_t peak_cpu_bytes;      /**< Highest cpu_bytes seen. */
	size_t peak_gpu_bytes;      /**< Highest gpu_bytes seen. */
	size_t placeholder_cpu_bytes; /**< Placeholders (not in cpu_bytes, never evicted). */
	size_t placeholder_gpu_bytes;
	uint64_t loads_completed;   /**< Total LOADED transitions. */
	uint64_t loads_failed;      /**< Total FAILED transitions. */
	uint64_t unloads;           /**< Total payload unloads. */
} resource_stats;

/** Opaque manager. / Gestionnaire opaque. */
typedef struct resource_manager resource_manager;

/** The invalid handle {0,0}. / Le handle invalide {0,0}. */
resource_handle resource_handle_invalid(void);

/** 1 if a and b are the same handle. / 1 si a et b sont le même handle. */
int resource_handle_equal(resource_handle a, resource_handle b);

/** 1 if h is not {.., 0} (says nothing about staleness). / 1 si la génération est non nulle. */
int resource_handle_is_set(resource_handle h);

/** Defaults: slots and assets on demand (no maximum below the hard limits), DEV, ttl 0, no cache threshold, malloc. / Valeurs par défaut. */
void resource_manager_config_init(resource_manager_config* config);

/**
 * @brief   Create a manager: the manager, a small path index and the asset
 *          registry; slots are created on demand by chunks.
 *
 * @par Français
 *          Crée un gestionnaire : petit index et registre ; slots créés par blocs à la demande.
 *
 * @return  RETURN_SUCCESS, NULL_POINTER_EXCEPTION (config/out/fs callbacks),
 *          INVALID_PARAMETER_EXCEPTION, MEMORY_ALLOCATION_EXCEPTION.
 */
AbyssalReturnCode resource_manager_init(const resource_manager_config* config, resource_manager** out);

/**
 * @brief   Destroy every payload (once), placeholder and table, log one
 *          WARNING per leaked entry (non-permanent entry still holding
 *          references other than its parents' dependency references; the
 *          message gives that reference count), then free the manager.
 *          NULL accepted.
 *
 * @par Français
 *          Détruit chaque charge utile (une fois), les placeholders et les
 *          tables ; un WARNING par entrée non rendue (avec son nombre de
 *          références externes). NULL accepté.
 */
void resource_manager_shutdown(resource_manager* manager);

/**
 * @brief   Register a loader (copied). Builds its placeholder when
 *          make_placeholder is set.
 *
 * @par Français
 *          Enregistre un loader (copié) et construit son placeholder.
 *
 * @return  RETURN_SUCCESS, NULL_POINTER_EXCEPTION, INVALID_PARAMETER_EXCEPTION
 *          (type RES_NONE, missing decode/destroy, duplicate type),
 *          RESOURCE_TABLE_FULL_EXCEPTION, or the make_placeholder error.
 */
AbyssalReturnCode resource_manager_register_loader(resource_manager* manager, const resource_loader* loader);

/** Registry of the manager (declare assets, load a manifest). / Registre du gestionnaire. */
asset_registry* resource_manager_registry(resource_manager* manager);

/**
 * @brief   Request a resource by logical path; +1 reference. The same path
 *          always yields the same handle while the entry lives (no duplicate
 *          load). Without RES_SYNC the state may be LOADING until the next
 *          resource_manager_update. A FAILED entry is returned as is (no
 *          automatic retry).
 *
 * @par Français
 *          Demande une ressource par chemin logique ; +1 référence. Même
 *          chemin -> même handle (pas de double chargement). Sans RES_SYNC,
 *          l'état peut rester LOADING jusqu'au prochain update.
 *
 * @param[in] manager  Resource manager owning the entries.
 * @param[in] type   Expected type (RES_NONE = declared type).
 * @param[in] path   Logical path.
 * @param[in] flags  RES_SYNC | RES_PERMANENT | RES_NO_FALLBACK. RES_PERMANENT
 *                   (sticky once set on an entry) keeps the entry and its
 *                   slot until shutdown whatever its reference count: never
 *                   in the cache, so neither the ttl, the budget nor
 *                   resource_unload_unused release it. This includes a
 *                   permanent FAILED entry, which keeps its error (and is
 *                   not retried) until shutdown; shutdown does not report
 *                   permanent entries as leaks.
 * @return  Handle, or the invalid handle (see resource_manager_last_error):
 *          RESOURCE_UNDECLARED_EXCEPTION, RESOURCE_TYPE_EXCEPTION,
 *          RESOURCE_TABLE_FULL_EXCEPTION, INVALID_PARAMETER_EXCEPTION, ...
 */
resource_handle resource_request(resource_manager* manager, resource_type type, const char* path, uint32_t flags);

/** Request a declared asset by id; +1 reference. / Demande un asset déclaré par id. */
resource_handle resource_request_id(resource_manager* manager, asset_id id, uint32_t flags);

/**
 * @brief   +1 reference.
 *
 * @return  RETURN_SUCCESS, NULL_POINTER_EXCEPTION, RESOURCE_INVALID_HANDLE_EXCEPTION.
 */
AbyssalReturnCode resource_retain(resource_manager* manager, resource_handle handle);

/**
 * @brief   -1 reference. At 0 a LOADED entry enters the cache (freed later
 *          by update / unload_unused), a FAILED or not yet processed entry
 *          is freed. Never decrements below 0. The cache entry is stamped
 *          with the now_ns of the last resource_manager_update (0 if none
 *          yet), not with the time of this call (see the cache clock above).
 *
 * @par Français
 *          -1 référence. À 0, une entrée LOADED entre dans le cache (datée du
 *          now_ns du dernier update, 0 si aucun) ; une entrée FAILED ou non
 *          traitée est libérée. Jamais sous 0.
 *
 * @return  RETURN_SUCCESS, NULL_POINTER_EXCEPTION, RESOURCE_INVALID_HANDLE_EXCEPTION,
 *          RESOURCE_REFCOUNT_EXCEPTION (count already 0: double release).
 */
AbyssalReturnCode resource_release(resource_manager* manager, resource_handle handle);

/** State of a handle (RES_UNLOADED for an invalid / stale handle). / État d'un handle. */
resource_state resource_state_of(const resource_manager* manager, resource_handle handle);

/** 1 if LOADED. / 1 si LOADED. */
int resource_is_ready(const resource_manager* manager, resource_handle handle);

/**
 * @brief   Payload of a LOADED entry; the type placeholder for a FAILED
 *          entry (unless RES_NO_FALLBACK, or no placeholder); else NULL.
 *
 * @par Français
 *          Charge utile si LOADED ; placeholder du type si FAILED ; sinon NULL.
 */
const void* resource_get(const resource_manager* manager, resource_handle handle);

/** resource_get checked against RES_TEXT (NULL on mismatch). / resource_get vérifié RES_TEXT. */
const resource_text* resource_get_text(const resource_manager* manager, resource_handle handle);

/** resource_get checked against RES_DATA (NULL on mismatch). / resource_get vérifié RES_DATA. */
const resource_data* resource_get_data(const resource_manager* manager, resource_handle handle);

/** resource_get checked against RES_FONT (NULL on mismatch); on FAILED the placeholder has is_placeholder = 1. / resource_get vérifié RES_FONT. */
const resource_font* resource_get_font(const resource_manager* manager, resource_handle handle);

/** resource_get checked against RES_IMAGE (NULL on mismatch); valid while a reference is held. / resource_get vérifié RES_IMAGE. */
const resource_image* resource_get_image(const resource_manager* manager, resource_handle handle);

/** resource_get checked against RES_AUDIO (NULL on mismatch); valid while a reference is held. / resource_get vérifié RES_AUDIO. */
const resource_audio_pcm* resource_get_audio(const resource_manager* manager, resource_handle handle);

/** resource_get checked against RES_SHADER (NULL on mismatch); valid while a reference is held. / resource_get vérifié RES_SHADER. */
const resource_shader* resource_get_shader(const resource_manager* manager, resource_handle handle);

/** Type of a handle (RES_NONE if invalid). / Type d'un handle. */
resource_type resource_type_of(const resource_manager* manager, resource_handle handle);

/** Current reference count (0 if invalid). / Nombre de références courant. */
uint32_t resource_refcount(const resource_manager* manager, resource_handle handle);

/** 1 if LOADED with a failed dependency. / 1 si LOADED avec une dépendance en échec. */
int resource_is_degraded(const resource_manager* manager, resource_handle handle);

/**
 * @brief   Error kept by a FAILED entry (info->code RETURN_SUCCESS otherwise).
 *
 * @par Français
 *          Erreur conservée par une entrée FAILED.
 *
 * @param[out] info    Optional.
 * @param manager       Resource manager owning the entry.
 * @param handle        Handle of the FAILED entry whose error is kept.
 * @param[out] detail  Optional text "path: reason".
 * @param detail_cap    Size of the detail buffer.
 * @return  RETURN_SUCCESS, NULL_POINTER_EXCEPTION, RESOURCE_INVALID_HANDLE_EXCEPTION.
 */
AbyssalReturnCode resource_error(const resource_manager* manager, resource_handle handle, AbyssalReturnInfo* info,
	char* detail, size_t detail_cap);

/**
 * @brief   Error of the last failed API call (invalid handle returned, error
 *          status). Same out parameters as resource_error.
 *
 * @par Français
 *          Erreur du dernier appel en échec.
 */
AbyssalReturnCode resource_manager_last_error(const resource_manager* manager, AbyssalReturnInfo* info,
	char* detail, size_t detail_cap);

/**
 * @brief   Per-frame work: record now_ns as the cache clock, process up to
 *          max_loads_per_update pending requests (with their dependency
 *          trees), then unload cached entries whose ttl expired
 *          (now - release stamp >= ttl) and, while a byte budget is
 *          exceeded, the oldest cached entries. Budget eviction only runs
 *          when it can succeed: if the referenced (in-use) bytes alone
 *          exceed a budget, the cache is kept (flushing it would not reach
 *          the budget and would only turn later requests into reloads); it
 *          is then emptied by the ttl or resource_unload_unused. At most
 *          max_unloads_per_update unloads. Exception to that bound: an
 *          unload drops its dependency references, and a dependency that
 *          was FAILED or never processed (no payload) is freed at once
 *          without being counted; a LOADED dependency enters the cache and
 *          is counted when it is evicted later.
 *
 * @par Français
 *          Travail par frame : mémorise now_ns (horloge du cache), traite
 *          jusqu'à max_loads_per_update requêtes, puis décharge les entrées
 *          expirées et, si un budget est dépassé, les plus anciennes du cache
 *          (borné ; les dépendances FAILED libérées en cascade, sans charge
 *          utile, ne sont pas comptées). Si les octets en usage dépassent
 *          seuls le budget, le cache est conservé (seul le ttl le vide).
 */
void resource_manager_update(resource_manager* manager, uint64_t now_ns);

/**
 * @brief   Unload every cached (unreferenced, non-permanent, LOADED) entry
 *          now, ignoring the ttl, including dependencies released on the way.
 *
 * @par Français
 *          Décharge immédiatement toutes les entrées du cache.
 *
 * @return  Number of entries unloaded. / Nombre d'entrées déchargées.
 */
size_t resource_unload_unused(resource_manager* manager);

/**
 * @brief   Oldest cached entry (unreferenced, LOADED, non-permanent: the next
 *          one the cache would evict), or the invalid handle when the cache
 *          is empty. No allocation.
 *
 * @par Français
 *          Entrée la plus ancienne du cache (la prochaine évincée), ou le
 *          handle invalide si le cache est vide.
 */
resource_handle resource_cache_oldest(const resource_manager* manager);

/**
 * @brief   Unload one cached entry now (as the cache eviction does: payload
 *          destroyed, dependency references dropped, slot freed; the handle
 *          becomes stale).
 *
 * @par Français
 *          Décharge immédiatement une entrée du cache.
 *
 * @return  RETURN_SUCCESS, NULL_POINTER_EXCEPTION, RESOURCE_INVALID_HANDLE_EXCEPTION,
 *          INVALID_PARAMETER_EXCEPTION (the entry is not in the cache: referenced,
 *          permanent, loading or failed).
 */
AbyssalReturnCode resource_unload(resource_manager* manager, resource_handle handle);

/** Bytes reported by the loaders for the cached entries (the unused_* totals of resource_stats, without a scan). / Octets des entrées du cache. */
void resource_cache_bytes(const resource_manager* manager, size_t* cpu_bytes, size_t* gpu_bytes);

/** Memory reported by the loader for a LOADED entry (0 / 0 otherwise or for an invalid handle). / Mémoire déclarée par le loader. */
void resource_memory_of(const resource_manager* manager, resource_handle handle, size_t* cpu_bytes, size_t* gpu_bytes);

/** Fill stats (zeroed for a NULL manager). / Remplit stats. */
void resource_manager_stats(const resource_manager* manager, resource_stats* stats);

#ifdef __cplusplus
}
#endif

#endif /* _INC_RESOURCE_MANAGER_H_ */
