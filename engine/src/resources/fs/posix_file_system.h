/**
 * @file    posix_file_system.h
 * @brief   INTERNAL: reference file_system over stdio + <dirent.h> (PC hosts, tests, tools).
 *
 * @details Reads files below a root directory with fopen/fread and lists
 *          them recursively with opendir/readdir/stat (available with the
 *          MSYS2 UCRT64 / MinGW-w64 C runtime, glibc and bionic). The manager
 *          core never calls it: it is one implementation of the file_system
 *          vtable that a host injects (resource_manager_config.fs). It is
 *          the engine-side adapter chosen instead of a platform one (see
 *          docs/design/resource-manager.md section 14): the platform cannot
 *          implement the internal file_system type without including
 *          engine-internal headers. It is NOT compiled into
 *          libabyssal_engine (the engine library does no file IO): the tests
 *          build it, and a PC host or tool adds this file to its own build.
 *          Android reads its APK assets with AAssetManager and needs its own
 *          implementation.
 *
 *          Logical paths are checked before use: a leading '/', a '..'
 *          segment, a '\\' or a ':' (drive letter) gives
 *          INVALID_PARAMETER_EXCEPTION (defence in depth, the registry
 *          normalises paths already); the root itself may be any directory.
 *          Errors: a missing file and also an I/O failure (seek, tell, short
 *          read) return FILE_NOT_FOUND_EXCEPTION, because return_codes has
 *          no I/O error code (not appended this round).
 *
 *          An empty file is read as size 0 with a non-NULL buffer (unlike
 *          the desktop platform's whole-file reader, which refuses empty files): the
 *          loader decides (an empty text is valid, an empty font is not).
 *
 *          Paths given to read_all / list are logical paths ('/' separated,
 *          normalised by the registry); the implementation prefixes the root
 *          ("" or "." = current directory). Buffers come from malloc (aligned
 *          for uint32_t, so SPIR-V words can be read in place); free_data
 *          frees them. No global state: everything lives in the caller-owned
 *          posix_file_system struct, which must outlive the vtable users.
 *
 * @par Français
 *          file_system de référence sur stdio + <dirent.h> (hôtes PC, tests,
 *          outils). Lit les fichiers sous une racine et les liste
 *          récursivement. Le cœur du gestionnaire ne l'appelle jamais : c'est
 *          une implémentation injectée par l'hôte. Android a besoin de la
 *          sienne (AAssetManager). Aucun état global.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_POSIX_FILE_SYSTEM_H_
#define _INC_POSIX_FILE_SYSTEM_H_

#include "resources/fs/file_system.h"

#ifdef __cplusplus
extern "C"
{
#endif

/** Longest root + '/' + logical path, NUL included. / Plus long chemin racine + chemin logique. */
#define POSIX_FS_PATH_MAX (2u * RES_PATH_MAX)
/** Deepest directory nesting walked by list. / Profondeur max parcourue par list. */
#define POSIX_FS_MAX_DEPTH 16u

/**
 * @brief   State of one posix file system (caller-owned).
 *
 * @par Français
 *          État d'un système de fichiers posix (possédé par l'appelant).
 */
typedef struct posix_file_system
{
	char root[RES_PATH_MAX]; /**< Root directory without trailing '/' ("" = current). / Racine sans '/' final. */
	uint32_t outstanding;    /**< Buffers returned by read_all and not yet freed. / Tampons non libérés. */
} posix_file_system;

/**
 * @brief   Initialise fs on root (NULL, "" or "." = current directory). A
 *          trailing '/' or '\\' is removed.
 *
 * @par Français
 *          Initialise fs sur root (NULL, "" ou "." = dossier courant).
 *
 * @return  RETURN_SUCCESS, NULL_POINTER_EXCEPTION (fs),
 *          INVALID_PARAMETER_EXCEPTION (root longer than RES_PATH_MAX - 1).
 */
AbyssalReturnCode posix_file_system_init(posix_file_system* fs, const char* root);

/**
 * @brief   Vtable bound to fs (read_all, free_data, list).
 *
 * @par Français
 *          Vtable liée à fs.
 */
file_system posix_file_system_vtable(posix_file_system* fs);

#ifdef __cplusplus
}
#endif

#endif /* _INC_POSIX_FILE_SYSTEM_H_ */
