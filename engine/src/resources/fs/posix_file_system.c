/**
 * @file    posix_file_system.c
 * @brief   INTERNAL: reference file_system over stdio + <dirent.h>.
 *
 * @details read_all: fopen "rb", size with fseek/ftell, one malloc, fread.
 *          list: recursive opendir/readdir walk, stat to tell directories
 *          from files, depth bounded by POSIX_FS_MAX_DEPTH, "." and ".."
 *          skipped, entries whose path does not fit RES_PATH_MAX skipped.
 *          The walk keeps its two path buffers in one struct on the
 *          caller's stack (no allocation, no global); each recursion level
 *          only adds its DIR handle and a few locals.
 *
 * @par Français
 *          read_all : fopen, taille par fseek/ftell, un malloc, fread. list :
 *          parcours récursif opendir/readdir, stat pour distinguer dossiers
 *          et fichiers, profondeur bornée, chemins trop longs ignorés. Aucun
 *          global.
 *
 * @note    Abyssal Engine
 */

#include "resources/fs/posix_file_system.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/** State of one list walk. / État d'un parcours list. */
typedef struct posix_fs_walk
{
	file_system_visit_fn visit;
	void* visit_user;
	char full[POSIX_FS_PATH_MAX];  /**< root + '/' + logical. */
	char logical[RES_PATH_MAX];    /**< Path relative to the root, '/' separated. */
	size_t root_length;            /**< Length of the root prefix in full (with its '/'). */
	int stopped;                   /**< The visitor asked to stop. */
} posix_fs_walk;

/**
 * 1 when path is a safe logical path: relative, '/' separated, no '..'
 * segment, no '\\' and no ':' (drive letter, Windows stream). The registry
 * already normalises paths; this is defence in depth so the file system can
 * never leave its root, whoever calls it.
 */
static int posix_fs_path_safe(const char* path)
{
	const char* segment = path;
	if('/' == path[0] || NULL != strchr(path, '\\') || NULL != strchr(path, ':'))
	{
		return 0;
	}
	while('\0' != *segment)
	{
		const char* end = strchr(segment, '/');
		size_t length = (NULL == end) ? strlen(segment) : (size_t)(end - segment);
		if(2u == length && '.' == segment[0] && '.' == segment[1])
		{
			return 0;
		}
		segment += length;
		if('/' == *segment)
		{
			segment++;
		}
	}
	return 1;
}

/** full = root [+ '/'] + path. 0 when path is unsafe or does not fit. */
static int posix_fs_join(const posix_file_system* fs, const char* path, char* full, size_t capacity)
{
	size_t root_length = strlen(fs->root);
	size_t path_length = strlen(path);
	size_t sep = (0u != root_length && 0u != path_length) ? 1u : 0u;
	if(!posix_fs_path_safe(path) || root_length + sep + path_length + 2u > capacity)
	{
		return 0;
	}
	memcpy(full, fs->root, root_length);
	if(sep)
	{
		full[root_length] = '/';
	}
	memcpy(full + root_length + sep, path, path_length + 1u);
	if(0u == root_length && 0u == path_length)
	{
		full[0] = '.';
		full[1] = '\0';
	}
	return 1;
}

static AbyssalReturnCode posix_fs_read_all(void* user, const char* path, void** data, size_t* size)
{
	posix_file_system* fs = (posix_file_system*)user;
	char full[POSIX_FS_PATH_MAX];
	FILE* file;
	long length;
	unsigned char* buffer;
	if(NULL == fs || NULL == path || NULL == data || NULL == size)
	{
		return NULL_POINTER_EXCEPTION;
	}
	*data = NULL;
	*size = 0;
	if(!posix_fs_join(fs, path, full, sizeof(full)))
	{
		return INVALID_PARAMETER_EXCEPTION;
	}
	file = fopen(full, "rb");
	if(NULL == file)
	{
		return FILE_NOT_FOUND_EXCEPTION;
	}
	/* seek / tell / short read errors are also reported as FILE_NOT_FOUND_EXCEPTION: no I/O error code
	 * exists in return_codes (none appended this round) */
	if(0 != fseek(file, 0, SEEK_END) || 0 > (length = ftell(file)) || 0 != fseek(file, 0, SEEK_SET))
	{
		fclose(file);
		return FILE_NOT_FOUND_EXCEPTION;
	}
	/* one extra byte so an empty file still gets a non-NULL buffer */
	buffer = (unsigned char*)malloc((size_t)length + 1u);
	if(NULL == buffer)
	{
		fclose(file);
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	if((size_t)length != fread(buffer, 1, (size_t)length, file))
	{
		free(buffer);
		fclose(file);
		return FILE_NOT_FOUND_EXCEPTION;
	}
	fclose(file);
	fs->outstanding++;
	*data = buffer;
	*size = (size_t)length;
	return RETURN_SUCCESS;
}

static void posix_fs_free_data(void* user, void* data)
{
	posix_file_system* fs = (posix_file_system*)user;
	if(NULL == data)
	{
		return;
	}
	if(NULL != fs && fs->outstanding > 0u)
	{
		fs->outstanding--;
	}
	free(data);
}

/** Append "/" + name (or name at the top) to logical and full; 0 when it does not fit. */
static int posix_fs_push(posix_fs_walk* walk, const char* name, size_t* logical_mark, size_t* full_mark)
{
	size_t logical_length = strlen(walk->logical);
	size_t full_length = strlen(walk->full);
	size_t name_length = strlen(name);
	size_t sep = (0u != logical_length) ? 1u : 0u;
	if(logical_length + sep + name_length + 1u > sizeof(walk->logical)
		|| full_length + 1u + name_length + 1u > sizeof(walk->full))
	{
		return 0;
	}
	*logical_mark = logical_length;
	*full_mark = full_length;
	if(sep)
	{
		walk->logical[logical_length] = '/';
	}
	memcpy(walk->logical + logical_length + sep, name, name_length + 1u);
	walk->full[full_length] = '/';
	memcpy(walk->full + full_length + 1u, name, name_length + 1u);
	return 1;
}

static void posix_fs_pop(posix_fs_walk* walk, size_t logical_mark, size_t full_mark)
{
	walk->logical[logical_mark] = '\0';
	walk->full[full_mark] = '\0';
}

/** Walk walk->full (a directory) recursively. */
static void posix_fs_walk_dir(posix_fs_walk* walk, uint32_t depth)
{
	DIR* dir;
	struct dirent* item;
	if(depth > POSIX_FS_MAX_DEPTH)
	{
		return;
	}
	dir = opendir(walk->full);
	if(NULL == dir)
	{
		return;
	}
	while(!walk->stopped && NULL != (item = readdir(dir)))
	{
		struct stat info;
		size_t logical_mark;
		size_t full_mark;
		if(0 == strcmp(item->d_name, ".") || 0 == strcmp(item->d_name, ".."))
		{
			continue;
		}
		if(!posix_fs_push(walk, item->d_name, &logical_mark, &full_mark))
		{
			continue;
		}
		if(0 == stat(walk->full, &info))
		{
			if(S_ISDIR(info.st_mode))
			{
				posix_fs_walk_dir(walk, depth + 1u);
			}
			else if(S_ISREG(info.st_mode) && 0 != walk->visit(walk->visit_user, walk->logical))
			{
				walk->stopped = 1;
			}
		}
		posix_fs_pop(walk, logical_mark, full_mark);
	}
	closedir(dir);
}

static AbyssalReturnCode posix_fs_list(void* user, const char* dir, file_system_visit_fn visit, void* visit_user)
{
	posix_file_system* fs = (posix_file_system*)user;
	posix_fs_walk walk;
	struct stat info;
	size_t dir_length;
	if(NULL == fs || NULL == dir || NULL == visit)
	{
		return NULL_POINTER_EXCEPTION;
	}
	dir_length = strlen(dir);
	if(dir_length >= sizeof(walk.logical))
	{
		return INVALID_PARAMETER_EXCEPTION;
	}
	memset(&walk, 0, sizeof(walk));
	walk.visit = visit;
	walk.visit_user = visit_user;
	memcpy(walk.logical, dir, dir_length + 1u);
	if(!posix_fs_join(fs, dir, walk.full, sizeof(walk.full)))
	{
		return INVALID_PARAMETER_EXCEPTION;
	}
	if(0 != stat(walk.full, &info) || !S_ISDIR(info.st_mode))
	{
		return FILE_NOT_FOUND_EXCEPTION;
	}
	posix_fs_walk_dir(&walk, 0u);
	return RETURN_SUCCESS;
}

AbyssalReturnCode posix_file_system_init(posix_file_system* fs, const char* root)
{
	size_t length;
	if(NULL == fs)
	{
		return NULL_POINTER_EXCEPTION;
	}
	memset(fs, 0, sizeof(*fs));
	if(NULL == root || 0 == strcmp(root, "."))
	{
		return RETURN_SUCCESS;
	}
	length = strlen(root);
	if(length >= sizeof(fs->root))
	{
		return INVALID_PARAMETER_EXCEPTION;
	}
	memcpy(fs->root, root, length + 1u);
	while(length > 1u && ('/' == fs->root[length - 1u] || '\\' == fs->root[length - 1u]))
	{
		length--;
		fs->root[length] = '\0';
	}
	return RETURN_SUCCESS;
}

file_system posix_file_system_vtable(posix_file_system* fs)
{
	file_system vtable;
	vtable.user = fs;
	vtable.read_all = posix_fs_read_all;
	vtable.free_data = posix_fs_free_data;
	vtable.list = posix_fs_list;
	return vtable;
}
