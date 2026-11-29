/**
 * @file    engine_assets.h
 * @brief   INTERNAL: asset layer of an engine instance (API v15, DESIGN-0003
 *          step S8): the resource manager of resources/manager plugged above
 *          the resource lifecycle (create_texture / create_buffer).
 *
 * @details One resource_manager per instance, created at abyssal_engine_create
 *          when config.assets.source.read is set. Its allocator is the engine
 *          host allocator (every byte counted: HOST, AUDIO for PCM), its file
 *          system is the host file source, its log is the engine log. Loads
 *          are synchronous (RES_SYNC); the manager's per-frame update, ttl and
 *          dependency processing are not used by the engine (no asset type
 *          declares dependencies). Paths are declared in the registry (PROD
 *          mode) before each first request, so a path keeps one type.
 *          Loaders registered on the manager: TEXTURE (RES_TEXTURE: PNG via
 *          asset_codecs or engine raw texture -> finalize = create_texture),
 *          MESH (RES_MODEL: engine raw mesh -> finalize = create_buffer x 1-2),
 *          SHADER (built-in SPIR-V loader), AUDIO (built-in Ogg Vorbis codec,
 *          payload counted in AUDIO), DATA (built-in raw loader). No
 *          placeholder is built (a failed load is returned, never cached).
 *          The cache: unreferenced LOADED entries (manager LRU), trimmed to
 *          cache_max_bytes on every release and limit change, evicted for a
 *          refused creation by engine_assets_reclaim (called by the refusal
 *          sequence before the application's reclaimers). Thread: the engine
 *          thread only (checked by the public layer).
 *
 * @par Français
 *          Couche assets d'une instance : le gestionnaire de ressources
 *          branché au-dessus du cycle de vie (create_texture / create_buffer),
 *          allocateur et journal de l'engine, source de fichiers de l'hôte,
 *          chargements synchrones, cache borné et évincé en cas de refus.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ENGINE_ASSETS_H_
#define _INC_ENGINE_ASSETS_H_

#include <stdint.h>

#include "api/engine.h"

/** State of the asset layer (HOST allocation of the instance). */
typedef struct engine_assets engine_assets;

/** Create the asset layer of engine from engine->config.assets (source.read set). MEMORY_ALLOCATION_EXCEPTION
 *  (or the refusal, turned into MEMORY_BUDGET_EXCEEDED_EXCEPTION by the caller), nothing kept on error. */
abyssal_engine_status engine_assets_create(abyssal_engine* engine);

/** Teardown (abyssal_engine_destroy, before the resource leak sweep): one WARNING per asset still referenced,
 *  every payload destroyed (resources destroyed deferred), manager and state released. NULL layer: no-op. */
void engine_assets_destroy(abyssal_engine* engine);

/** One load attempt (the public layer wraps it in the refusal sequence). Validates type and path. */
abyssal_engine_status engine_assets_load(abyssal_engine* engine, abyssal_engine_asset_type type, const char* path,
                                         abyssal_engine_asset* out);

/** Count a final load failure (stats.failures). */
void engine_assets_count_failure(abyssal_engine* engine);

/** +1 / -1 reference (see api/engine.h). Release trims the cache. Never allocate. */
abyssal_engine_status engine_assets_retain(abyssal_engine* engine, abyssal_engine_asset asset);
abyssal_engine_status engine_assets_release(abyssal_engine* engine, abyssal_engine_asset asset);

/** Typed accessors (see api/engine.h). Never allocate. */
abyssal_engine_status engine_assets_texture(const abyssal_engine* engine, abyssal_engine_asset asset, abyssal_engine_texture* out);
abyssal_engine_status engine_assets_mesh(const abyssal_engine* engine, abyssal_engine_asset asset, abyssal_engine_mesh_asset* out);
abyssal_engine_status engine_assets_audio(const abyssal_engine* engine, abyssal_engine_asset asset, abyssal_engine_audio_asset* out);
abyssal_engine_status engine_assets_bytes(const abyssal_engine* engine, abyssal_engine_asset asset, const void** data, uint64_t* size);

/** Counters (zeroed without an asset layer). Never allocates. */
void engine_assets_stats(const abyssal_engine* engine, abyssal_engine_asset_stats* stats);

/** Evict every cached asset; returns how many. */
uint32_t engine_assets_unload_unused(abyssal_engine* engine);

/** New cache limit (0 = keep nothing, ABYSSAL_MEMORY_UNLIMITED = no limit), trimmed now. */
void engine_assets_set_cache_limit(abyssal_engine* engine, uint64_t bytes);

/** Refusal sequence hook (core/engine_memory_control.c): evict cached assets, oldest first, until the refused
 *  category (or the total) got back what need lacks, or the cache is empty. STAGING refusals evict nothing (a
 *  loaded asset holds no staging memory). No-op without an asset layer. Never allocates. */
void engine_assets_reclaim(abyssal_engine* engine, const abyssal_engine_memory_failure* need);

/** 1 when the asset layer holds cached assets (something a reclaim could evict). */
int engine_assets_have_cache(const abyssal_engine* engine);

/** 1 when texture / buffer is a live resource owned by an asset (public destroy_* refuses it). */
int engine_assets_own_texture(const abyssal_engine* engine, abyssal_engine_texture texture);
int engine_assets_own_buffer(const abyssal_engine* engine, abyssal_engine_buffer buffer);

#endif /* _INC_ENGINE_ASSETS_H_ */
