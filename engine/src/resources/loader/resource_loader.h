/**
 * @file    resource_loader.h
 * @brief   INTERNAL: per-type loader interface of the resource manager.
 *
 * @details A loader turns bytes into a payload in up to two steps:
 *          decode (pure CPU, bytes -> cpu object; may declare dependencies
 *          and report memory) and optional finalize (cpu object -> final
 *          payload, the step where GPU/audio objects will be created in
 *          Phase 3; it runs on the thread that calls resource_manager_update).
 *          Every callback receives a resource_loader_ctx that gives the
 *          manager's allocator, the logical path, memory reporting (decode /
 *          finalize / make_placeholder) and dependency reporting (decode only:
 *          elsewhere resource_loader_add_dependency returns
 *          RESOURCE_NOT_READY_EXCEPTION).
 *          Loader callbacks must not call the resource manager API.
 *
 *          Ownership: the bytes given to decode belong to the manager. A
 *          loader may leave *cpu_out set when decode returns an error: the
 *          manager then discards that object (below), so the loader must not
 *          free it itself. After finalize the manager destroys the cpu object
 *          with destroy_cpu, unless a successful finalize returned it as the
 *          payload; on a finalize error the cpu object is always given to
 *          destroy_cpu (also when the loader set *payload_out = cpu), and a
 *          distinct non-NULL *payload_out is given to destroy.
 *          With finalize == NULL the cpu object IS the payload: a discarded
 *          decode result (decode error, cycle, failed dependency in strict
 *          mode) is then given to destroy, and destroy_cpu is never called.
 *
 * @par Français
 *          Interface de loader par type. decode (CPU pur : octets -> objet
 *          CPU, peut déclarer des dépendances et la mémoire), puis finalize
 *          optionnel (objet CPU -> charge utile finale ; création GPU/audio en
 *          phase 3). Chaque callback reçoit un resource_loader_ctx
 *          (allocateur, chemin, dépendances, mémoire). Les callbacks
 *          n'appellent pas l'API du gestionnaire.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_RESOURCE_LOADER_H_
#define _INC_RESOURCE_LOADER_H_

#include "resources/resource_types.h"

#ifdef __cplusplus
extern "C"
{
#endif

/** Opaque loader context (owned by the manager). / Contexte de loader opaque (possédé par le gestionnaire). */
typedef struct resource_loader_ctx resource_loader_ctx;

/**
 * @brief   Loader vtable (copied by value at registration).
 *
 * @par Français
 *          Vtable de loader (copiée par valeur à l'enregistrement).
 */
typedef struct resource_loader
{
	resource_type type; /**< Handled type (unique per manager). / Type géré (unique par gestionnaire). */
	const char* name;   /**< Diagnostic name (static string). / Nom de diagnostic (chaîne statique). */
	void* user;         /**< Passed back to every callback. / Rendu à chaque callback. */

	/** Required. bytes -> *cpu_out (non-NULL on success). / Requis. octets -> *cpu_out. */
	AbyssalReturnCode (*decode)(void* user, resource_loader_ctx* ctx, const void* bytes, size_t size, void** cpu_out);

	/** Optional (NULL = cpu object is the payload). / Optionnel (NULL = l'objet CPU est la charge utile). */
	AbyssalReturnCode (*finalize)(void* user, resource_loader_ctx* ctx, void* cpu, void** payload_out);

	/** Required if finalize is set (unused otherwise): destroy a cpu object. / Requis si finalize : détruit un objet CPU. */
	void (*destroy_cpu)(void* user, resource_loader_ctx* ctx, void* cpu);

	/** Required: destroy a payload (unload, shutdown). / Requis : détruit une charge utile. */
	void (*destroy)(void* user, resource_loader_ctx* ctx, void* payload);

	/** Optional: build the type placeholder at registration. / Optionnel : construit le placeholder du type. */
	AbyssalReturnCode (*make_placeholder)(void* user, resource_loader_ctx* ctx, void** payload_out);
} resource_loader;

/**
 * @brief   Declare a dependency of the resource being decoded / finalized.
 *          The manager requests it after decode (+1 reference held by the
 *          parent until the parent is unloaded) and publishes the parent
 *          only after every dependency is LOADED or FAILED.
 *
 * @par Français
 *          Déclare une dépendance de la ressource en cours de décodage. Le
 *          gestionnaire la demande après decode (+1 référence gardée par le
 *          parent jusqu'à son déchargement).
 *
 * @return  RETURN_SUCCESS, NULL_POINTER_EXCEPTION, RESOURCE_TABLE_FULL_EXCEPTION
 *          (more than RES_MAX_DEPS), RESOURCE_NOT_READY_EXCEPTION (called
 *          outside decode), INVALID_PARAMETER_EXCEPTION (path too long).
 */
AbyssalReturnCode resource_loader_add_dependency(resource_loader_ctx* ctx, resource_type type, const char* path);

/** Report the memory estimate of the object being built (replaces the previous value). / Déclare l'estimation mémoire. */
void resource_loader_set_memory(resource_loader_ctx* ctx, size_t cpu_bytes, size_t gpu_bytes);

/** Logical path of the resource ("" for a placeholder). / Chemin logique ("" pour un placeholder). */
const char* resource_loader_path(const resource_loader_ctx* ctx);

/** Allocate through the manager's allocator. / Alloue via l'allocateur du gestionnaire. */
void* resource_loader_alloc(resource_loader_ctx* ctx, size_t size);

/** Free memory from resource_loader_alloc (NULL accepted). / Libère une mémoire de resource_loader_alloc. */
void resource_loader_free(resource_loader_ctx* ctx, void* pointer);

/**
 * @brief   Payload of RES_TEXT: length bytes then a NUL.
 *
 * @par Français
 *          Charge utile de RES_TEXT : length octets puis un NUL.
 */
typedef struct resource_text
{
	size_t length; /**< Bytes, NUL excluded. / Octets, NUL exclu. */
	char text[];   /**< NUL-terminated. / Terminé par NUL. */
} resource_text;

/**
 * @brief   Payload of RES_DATA: a raw copy of the file.
 *
 * @par Français
 *          Charge utile de RES_DATA : copie brute du fichier.
 */
typedef struct resource_data
{
	size_t size;           /**< Bytes. / Octets. */
	unsigned char bytes[]; /**< File content. / Contenu du fichier. */
} resource_data;

/**
 * @brief   Payload of RES_FONT: the raw TTF/OTF file, kept alive as long as
 *          the resource is loaded (FreeType's FT_New_Memory_Face reads from
 *          the caller's buffer and requires it to outlive the face). No
 *          FreeType call in Phase 2.
 *
 * @par Français
 *          Charge utile de RES_FONT : le fichier TTF/OTF brut, conservé tant
 *          que la ressource est chargée (FT_New_Memory_Face exige que le
 *          tampon survive à la face). Aucun appel FreeType en phase 2.
 */
typedef struct resource_font
{
	size_t size;           /**< Bytes (0 for the placeholder). / Octets (0 pour le placeholder). */
	int is_placeholder;    /**< 1 for the built-in placeholder. / 1 pour le placeholder intégré. */
	unsigned char bytes[]; /**< Font file content. / Contenu du fichier de police. */
} resource_font;

/**
 * @brief   Fill out with the built-in RES_TEXT loader (loaders/loader_text.c).
 *          Placeholder: "<missing text>".
 *
 * @par Français
 *          Remplit out avec le loader RES_TEXT intégré. Placeholder : "<missing text>".
 */
void resource_loader_text(resource_loader* out);

/**
 * @brief   Fill out with the built-in RES_DATA loader (loaders/loader_data.c).
 *          Placeholder: zero-length blob.
 *
 * @par Français
 *          Remplit out avec le loader RES_DATA intégré. Placeholder : blob vide.
 */
void resource_loader_data(resource_loader* out);

/**
 * @brief   Fill out with the built-in RES_FONT loader (loader/loader_font.c):
 *          keeps the file bytes as is. A zero-byte font file fails decode with
 *          EMPTY_DATAS_EXCEPTION (the entry is FAILED, get returns the
 *          placeholder). Placeholder: zero-length blob with is_placeholder = 1
 *          (no embedded font file).
 *
 * @par Français
 *          Remplit out avec le loader RES_FONT intégré (octets bruts). Un
 *          fichier de police vide échoue avec EMPTY_DATAS_EXCEPTION.
 *          Placeholder : blob vide marqué is_placeholder (pas de police embarquée).
 */
void resource_loader_font(resource_loader* out);

#ifdef __cplusplus
}
#endif

#endif /* _INC_RESOURCE_LOADER_H_ */
