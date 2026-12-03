/**
 * @file    resource_types.h
 * @brief   INTERNAL: shared vocabulary of the resource manager module.
 *
 * @details Asset ids, resource types, resource states, request flags, the
 *          injectable allocator and log sink, and the module limits. Shared
 *          by file_system.h, asset_registry.h, resource_loader.h and
 *          resource_manager.h so none of them depends on another one only
 *          for a typedef. Engine-internal (no abyssal_ prefix, not installed).
 *
 * @par Français
 *          Vocabulaire commun du module de gestion de ressources : ids
 *          d'assets, types, états, drapeaux de requête, allocateur et
 *          journal injectables, limites du module. Interne au moteur (pas de
 *          préfixe abyssal_, non installé).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_RESOURCE_TYPES_H_
#define _INC_RESOURCE_TYPES_H_

#include <stddef.h>
#include <stdint.h>

#include "core/return_codes.h"

#ifdef __cplusplus
extern "C"
{
#endif

/** Maximum logical path length, terminating NUL included. / Longueur max d'un chemin logique, NUL compris. */
#define RES_PATH_MAX 256u
/** Maximum dependencies per resource. / Nombre max de dépendances par ressource. */
#define RES_MAX_DEPS 16u
/** Maximum dependency nesting depth (cycle guard). / Profondeur max de dépendances (garde anti-cycle). */
#define RES_MAX_DEPTH 8u
/** Maximum registered loaders (one per type). / Nombre max de loaders (un par type). */
#define RES_MAX_LOADERS 16u
/** Size of the reason part of an error detail. / Taille de la partie raison d'un détail d'erreur. */
#define RES_ERROR_REASON_MAX 128u
/** Size of the error detail text "path: reason" kept per failed entry. / Taille du détail d'erreur conservé. */
#define RES_ERROR_DETAIL_MAX (RES_PATH_MAX + RES_ERROR_REASON_MAX + 2u)

/**
 * @brief   Stable asset id (FNV-1a 32 of the normalised path, or manifest id). 0 = none.
 *
 * @par Français
 *          Id stable d'asset (FNV-1a 32 du chemin normalisé, ou id du manifeste). 0 = aucun.
 */
typedef uint32_t asset_id;

/**
 * @brief   Resource type: one of the RES_* type constants or >= RES_USER_BASE.
 *
 * @par Français
 *          Type de ressource : une constante RES_* ou >= RES_USER_BASE.
 */
typedef uint32_t resource_type;

/** Built-in resource types (open set). / Types de ressources intégrés (ensemble ouvert). */
enum
{
	RES_NONE      = 0,     /**< No type. / Aucun type. */
	RES_DATA      = 1,     /**< Raw blob (resource_data). / Blob brut. */
	RES_TEXT      = 2,     /**< NUL-terminated text (resource_text). / Texte terminé par NUL. */
	RES_IMAGE     = 3,     /**< CPU pixels, RGBA8 (resource_image, PNG loader). / Pixels CPU RGBA8. */
	RES_TEXTURE   = 4,     /**< GPU texture (GPU phase, no loader yet). / Texture GPU (phase GPU). */
	RES_AUDIO     = 5,     /**< Decoded 16-bit PCM (resource_audio_pcm, OGG loader); mixed by audio/audio_mixer.c. / PCM 16 bits décodé. */
	RES_MODEL     = 6,     /**< Model (format undecided, no loader yet). / Modèle (format à décider). */
	RES_SHADER    = 7,     /**< Validated SPIR-V words (resource_shader). / Mots SPIR-V validés. */
	RES_FONT      = 8,     /**< TTF/OTF bytes + FreeType metadata (resource_font). / Octets TTF/OTF + métadonnées FreeType. */
	RES_USER_BASE = 0x100  /**< First application-defined type. / Premier type défini par l'application. */
};

/**
 * @brief   Published state of a resource (the only lifecycle state consumers see).
 *
 * @par Français
 *          État publié d'une ressource (le seul état visible des consommateurs).
 */
typedef enum
{
	RES_UNLOADED = 0, /**< Not loaded / invalid handle. / Non chargée / handle invalide. */
	RES_LOADING,      /**< Requested, pipeline not finished. / Demandée, pipeline en cours. */
	RES_LOADED,       /**< Payload available. / Charge utile disponible. */
	RES_FAILED        /**< Load failed; error kept. / Échec ; erreur conservée. */
} resource_state;

/** Request flags (bit mask). / Drapeaux de requête (masque). */
enum
{
	RES_SYNC        = 1u << 0, /**< Run the pipeline before returning. / Exécute le pipeline avant de rendre la main. */
	RES_PERMANENT   = 1u << 1, /**< Never evicted. / Jamais évincée. */
	RES_NO_FALLBACK = 1u << 2  /**< get() returns NULL on FAILED, not the placeholder. / get() rend NULL sur FAILED. */
};

/** Log levels (same order as abyssal_engine_log_level). / Niveaux de log (même ordre que abyssal_engine_log_level). */
typedef enum
{
	RES_LOG_DEBUG = 0,
	RES_LOG_INFO,
	RES_LOG_WARNING,
	RES_LOG_ERROR
} resource_log_level;

/**
 * @brief   Log sink; same shape as abyssal_engine_host.log. NULL = silent.
 *
 * @par Français
 *          Puits de log, même forme que abyssal_engine_host.log. NULL = muet.
 */
typedef void (*resource_log_fn)(void* user, resource_log_level level, const char* message);

/**
 * @brief   Injectable allocator. alloc == NULL selects malloc/free.
 *
 * @par Français
 *          Allocateur injectable. alloc == NULL sélectionne malloc/free.
 */
typedef struct resource_allocator
{
	void* user;                                  /**< Passed back to the callbacks. / Rendu aux callbacks. */
	void* (*alloc)(void* user, size_t size);     /**< Returns NULL on failure. / NULL en cas d'échec. */
	void  (*release)(void* user, void* pointer); /**< Must accept NULL. / Doit accepter NULL. */
} resource_allocator;

#ifdef __cplusplus
}
#endif

#endif /* _INC_RESOURCE_TYPES_H_ */
