/**
 * @file    resource_test_helpers.h
 * @brief   Test-only helpers of the resource manager tests (017, 018).
 *
 * @details In-memory file system, counting allocator (header magic detects
 *          double / foreign frees), log capture and the CHECK macro. Every
 *          counter lives in a struct reached through the callbacks' user
 *          pointer: no global, no static mutable state (project rule).
 *          Header-only: static inline functions, included by one test file each.
 *
 * @par Français
 *          Aides de test : système de fichiers en mémoire, allocateur
 *          compteur (détection de double libération), capture du log et
 *          macro CHECK. Compteurs passés par pointeur utilisateur : aucun
 *          global.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_RESOURCE_TEST_HELPERS_H_
#define _INC_RESOURCE_TEST_HELPERS_H_

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "resources/fs/file_system.h"
#include "resources/resource_types.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/* ------------------------------------------------------------------ */
/* Counting allocator                                                  */
/* ------------------------------------------------------------------ */

#define TEST_ALLOC_MAGIC_LIVE 0xA110C8EDu
#define TEST_ALLOC_MAGIC_DEAD 0xDEADF4EEu
/** Header kept before each block (16 bytes keeps the payload aligned). */
typedef struct test_alloc_header
{
	uint32_t magic;
	uint32_t pad;
	uint64_t size;
} test_alloc_header;

typedef struct test_alloc
{
	size_t allocs;      /**< Successful allocations. */
	size_t frees;       /**< Valid frees. */
	size_t live;        /**< allocs - frees. */
	size_t live_bytes;
	size_t bad_frees;   /**< Double or foreign frees. */
	long fail_after;    /**< -1: never fail; n: the (n+1)-th allocation fails. */
} test_alloc;

static inline void* test_alloc_alloc(void* user, size_t size)
{
	test_alloc* counters = (test_alloc*)user;
	test_alloc_header* header;
	if(counters->fail_after >= 0)
	{
		if(0 == counters->fail_after)
		{
			return NULL;
		}
		counters->fail_after--;
	}
	header = (test_alloc_header*)malloc(sizeof(test_alloc_header) + size);
	if(NULL == header)
	{
		return NULL;
	}
	header->magic = TEST_ALLOC_MAGIC_LIVE;
	header->size = size;
	counters->allocs++;
	counters->live++;
	counters->live_bytes += size;
	return header + 1;
}

static inline void test_alloc_release(void* user, void* pointer)
{
	test_alloc* counters = (test_alloc*)user;
	test_alloc_header* header;
	if(NULL == pointer)
	{
		return;
	}
	header = ((test_alloc_header*)pointer) - 1;
	if(TEST_ALLOC_MAGIC_LIVE != header->magic)
	{
		counters->bad_frees++;
		return;
	}
	header->magic = TEST_ALLOC_MAGIC_DEAD;
	counters->frees++;
	counters->live--;
	counters->live_bytes -= (size_t)header->size;
	free(header);
}

static inline void test_alloc_init(test_alloc* counters)
{
	memset(counters, 0, sizeof(*counters));
	counters->fail_after = -1;
}

static inline resource_allocator test_alloc_allocator(test_alloc* counters)
{
	resource_allocator allocator;
	allocator.user = counters;
	allocator.alloc = test_alloc_alloc;
	allocator.release = test_alloc_release;
	return allocator;
}

/* ------------------------------------------------------------------ */
/* In-memory file system                                               */
/* ------------------------------------------------------------------ */

#define MEM_FS_MAX_FILES 64

typedef struct mem_file
{
	const char* path;
	const void* data;
	size_t size;
} mem_file;

typedef struct mem_fs
{
	mem_file files[MEM_FS_MAX_FILES];
	uint32_t count;
	uint32_t reads;        /**< read_all calls. */
	uint32_t misses;       /**< read_all of a missing path. */
	uint32_t outstanding;  /**< Buffers not given back to free_data. */
} mem_fs;

static inline void mem_fs_init(mem_fs* fs)
{
	memset(fs, 0, sizeof(*fs));
}

/** Add a binary file of size bytes (data must outlive the fs). */
static inline void mem_fs_add(mem_fs* fs, const char* path, const void* data, size_t size)
{
	if(fs->count < MEM_FS_MAX_FILES)
	{
		fs->files[fs->count].path = path;
		fs->files[fs->count].data = data;
		fs->files[fs->count].size = size;
		fs->count++;
	}
}

/** Add a NUL-terminated text file (the NUL is not part of the file). */
static inline void mem_fs_add_text(mem_fs* fs, const char* path, const char* text)
{
	if(fs->count < MEM_FS_MAX_FILES)
	{
		fs->files[fs->count].path = path;
		fs->files[fs->count].data = text;
		fs->files[fs->count].size = strlen(text);
		fs->count++;
	}
}

static inline int mem_fs_exists(void* user, const char* path)
{
	mem_fs* fs = (mem_fs*)user;
	uint32_t i;
	for(i = 0; i < fs->count; i++)
	{
		if(0 == strcmp(fs->files[i].path, path))
		{
			return 1;
		}
	}
	return 0;
}

static inline AbyssalReturnCode mem_fs_read_all(void* user, const char* path, void** data, size_t* size)
{
	mem_fs* fs = (mem_fs*)user;
	uint32_t i;
	fs->reads++;
	for(i = 0; i < fs->count; i++)
	{
		if(0 == strcmp(fs->files[i].path, path))
		{
			void* copy = malloc(fs->files[i].size + 1u);
			if(NULL == copy)
			{
				return MEMORY_ALLOCATION_EXCEPTION;
			}
			memcpy(copy, fs->files[i].data, fs->files[i].size);
			*data = copy;
			*size = fs->files[i].size;
			fs->outstanding++;
			return RETURN_SUCCESS;
		}
	}
	fs->misses++;
	return FILE_NOT_FOUND_EXCEPTION;
}

static inline void mem_fs_free_data(void* user, void* data)
{
	mem_fs* fs = (mem_fs*)user;
	if(NULL != data)
	{
		fs->outstanding--;
		free(data);
	}
}

static inline AbyssalReturnCode mem_fs_list(void* user, const char* dir, file_system_visit_fn visit, void* visit_user)
{
	mem_fs* fs = (mem_fs*)user;
	size_t dir_length = strlen(dir);
	uint32_t i;
	for(i = 0; i < fs->count; i++)
	{
		if(0 == dir_length || (0 == strncmp(fs->files[i].path, dir, dir_length) && '/' == fs->files[i].path[dir_length]))
		{
			if(0 != visit(visit_user, fs->files[i].path))
			{
				break;
			}
		}
	}
	return RETURN_SUCCESS;
}

static inline file_system mem_fs_vtable(mem_fs* fs)
{
	file_system vtable;
	vtable.user = fs;
	vtable.exists = mem_fs_exists;
	vtable.read_all = mem_fs_read_all;
	vtable.free_data = mem_fs_free_data;
	vtable.list = mem_fs_list;
	return vtable;
}

/* ------------------------------------------------------------------ */
/* Log capture                                                         */
/* ------------------------------------------------------------------ */

typedef struct test_log
{
	uint32_t counts[4];     /**< Per resource_log_level. */
	char last[512];         /**< Last message of any level. */
	char last_error[512];   /**< Last ERROR message. */
	char last_warning[512]; /**< Last WARNING message. */
	int echo;               /**< 1: also print to stderr. */
} test_log;

static inline void test_log_sink(void* user, resource_log_level level, const char* message)
{
	test_log* log = (test_log*)user;
	if((unsigned)level < 4u)
	{
		log->counts[level]++;
	}
	snprintf(log->last, sizeof(log->last), "%s", message);
	if(RES_LOG_ERROR == level)
	{
		snprintf(log->last_error, sizeof(log->last_error), "%s", message);
	}
	if(RES_LOG_WARNING == level)
	{
		snprintf(log->last_warning, sizeof(log->last_warning), "%s", message);
	}
	if(log->echo)
	{
		fprintf(stderr, "    [log %d] %s\n", (int)level, message);
	}
}

static inline void test_log_init(test_log* log)
{
	memset(log, 0, sizeof(*log));
}

#endif /* _INC_RESOURCE_TEST_HELPERS_H_ */
