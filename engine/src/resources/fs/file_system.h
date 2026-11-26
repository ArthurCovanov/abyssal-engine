/**
 * @file    file_system.h
 * @brief   INTERNAL: file access interface used by the resource manager.
 *
 * @details The engine performs no file IO itself: the host (platform layer)
 *          or a test provides this vtable. Paths given to the callbacks are
 *          already normalised by the asset registry ('/' separators, no
 *          '..', no leading './'). Interface only, no .c file.
 *          Implementations planned: PC (wrapper of the desktop platform
 *          file reader), Android (android_assets_read), in-memory (tests),
 *          pack files later.
 *
 * @par Français
 *          Interface d'accès aux fichiers du gestionnaire de ressources. Le
 *          moteur ne fait aucune E/S lui-même : l'hôte ou un test fournit
 *          cette vtable. Les chemins reçus sont déjà normalisés. Interface
 *          seule, sans .c.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_FILE_SYSTEM_H_
#define _INC_FILE_SYSTEM_H_

#include "resources/resource_types.h"

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * @brief   Visitor of file_system.list: called once per file path. Non-zero stops the walk.
 *
 * @par Français
 *          Visiteur de file_system.list : appelé pour chaque fichier. Non nul arrête le parcours.
 */
typedef int (*file_system_visit_fn)(void* visit_user, const char* path);

/**
 * @brief   File system vtable (copied by value by its users).
 *
 * @par Français
 *          Vtable de système de fichiers (copiée par valeur par ses utilisateurs).
 */
typedef struct file_system
{
	void* user; /**< Passed back to every callback. / Rendu à chaque callback. */

	/** Optional: 1 if path exists, 0 otherwise. / Optionnel : 1 si le chemin existe. */
	int (*exists)(void* user, const char* path);

	/**
	 * Required: read the whole file. On success *data / *size are set and
	 * *data must later be given to free_data. A missing file returns
	 * FILE_NOT_FOUND_EXCEPTION.
	 * Requis : lit tout le fichier ; *data se libère avec free_data ; un
	 * fichier absent rend FILE_NOT_FOUND_EXCEPTION.
	 */
	AbyssalReturnCode (*read_all)(void* user, const char* path, void** data, size_t* size);

	/** Required: free a buffer returned by read_all (accepts NULL). / Requis : libère un tampon de read_all. */
	void (*free_data)(void* user, void* data);

	/**
	 * Optional (NULL = unsupported): call visit for every file below dir
	 * ("" = root), recursively.
	 * Optionnel : appelle visit pour chaque fichier sous dir, récursivement.
	 */
	AbyssalReturnCode (*list)(void* user, const char* dir, file_system_visit_fn visit, void* visit_user);
} file_system;

#ifdef __cplusplus
}
#endif

#endif /* _INC_FILE_SYSTEM_H_ */
