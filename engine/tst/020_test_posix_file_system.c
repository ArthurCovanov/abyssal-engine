/**
 * @file    020_test_posix_file_system.c
 * @brief   Unit tests of the reference posix file system (stdio + dirent).
 *
 * @details Plain C, run from the engine directory (argv[1], default ".").
 *          Covers: init (NULL / "." root, trailing separators removed, root
 *          too long refused), read_all of a tracked file (exact bytes,
 *          non-NULL buffer, outstanding counter back to 0 after free_data),
 *          missing file -> FILE_NOT_FOUND_EXCEPTION, list of a directory
 *          (recursive, '/' separated logical paths, missing directory ->
 *          FILE_NOT_FOUND_EXCEPTION, visitor stop), and the DEV scan of the
 *          engine res/ tree through the registry extension mapping (.ogg ->
 *          audio, .png -> image, unknown -> data), then a TEXT resource loaded
 *          end to end by a manager reading through this file system.
 *
 * @par Français
 *          Tests du système de fichiers posix de référence : init, lecture
 *          d'un fichier, fichier absent, listage récursif, arrêt du visiteur,
 *          scan DEV de res/ avec le typage par extension, chargement d'une
 *          ressource TEXT via le gestionnaire.
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#define TEST_MKDIR(path) _mkdir(path)
#define TEST_RMDIR(path) _rmdir(path)
#else
#include <sys/stat.h>
#include <unistd.h>
#define TEST_MKDIR(path) mkdir(path, 0755)
#define TEST_RMDIR(path) rmdir(path)
#endif

#include "resources/fs/posix_file_system.h"
#include "resources/manager/resource_manager.h"
#include "resource_test_helpers.h"

/** Tracked text file used as the read fixture (relative to the engine directory). */
#define TEXT_FIXTURE "tst/resource_test_helpers.h"

typedef struct list_probe
{
	uint32_t count;
	uint32_t stop_after; /**< 0 = never stop. */
	int saw_helpers;
	int saw_backslash;
} list_probe;

static int list_visit(void* user, const char* path)
{
	list_probe* probe = (list_probe*)user;
	probe->count++;
	if(0 == strcmp(path, TEXT_FIXTURE))
	{
		probe->saw_helpers = 1;
	}
	if(NULL != strchr(path, '\\'))
	{
		probe->saw_backslash = 1;
	}
	return (0u != probe->stop_after && probe->count >= probe->stop_after) ? 1 : 0;
}

static void test_init(int* failures)
{
	posix_file_system disk;
	char long_root[RES_PATH_MAX + 8];
	CHECK(NULL_POINTER_EXCEPTION == posix_file_system_init(NULL, "."), "init NULL fs");
	CHECK(RETURN_SUCCESS == posix_file_system_init(&disk, NULL) && '\0' == disk.root[0], "NULL root = current directory");
	CHECK(RETURN_SUCCESS == posix_file_system_init(&disk, ".") && '\0' == disk.root[0], "\".\" root = current directory");
	CHECK(RETURN_SUCCESS == posix_file_system_init(&disk, "some/dir//") && 0 == strcmp(disk.root, "some/dir"),
		"trailing separators removed");
	memset(long_root, 'a', sizeof(long_root) - 1u);
	long_root[sizeof(long_root) - 1u] = '\0';
	CHECK(INVALID_PARAMETER_EXCEPTION == posix_file_system_init(&disk, long_root), "root too long refused");
}

static void test_read(const char* root, int* failures)
{
	posix_file_system disk;
	file_system fs;
	void* data = NULL;
	size_t size = 0;
	FILE* file;
	char path[POSIX_FS_PATH_MAX];
	char head[64];
	size_t head_size;
	CHECK(RETURN_SUCCESS == posix_file_system_init(&disk, root), "init");
	fs = posix_file_system_vtable(&disk);
	CHECK(RETURN_SUCCESS == fs.read_all(fs.user, TEXT_FIXTURE, &data, &size) && NULL != data && size > 64u,
		"read a tracked file");
	snprintf(path, sizeof(path), "%s/%s", root, TEXT_FIXTURE);
	file = fopen(path, "rb");
	head_size = (NULL != file) ? fread(head, 1, sizeof(head), file) : 0u;
	if(NULL != file)
	{
		fclose(file);
	}
	CHECK(NULL != data && sizeof(head) == head_size && 0 == memcmp(data, head, sizeof(head)), "bytes match a direct read");
	CHECK(1u == disk.outstanding, "one buffer outstanding");
	fs.free_data(fs.user, data);
	fs.free_data(fs.user, NULL);
	CHECK(0u == disk.outstanding, "buffer given back");
	data = (void*)&size;
	CHECK(FILE_NOT_FOUND_EXCEPTION == fs.read_all(fs.user, "tst/no_such_file.bin", &data, &size) && NULL == data && 0u == size,
		"missing file -> FILE_NOT_FOUND_EXCEPTION, outputs cleared");
	CHECK(NULL_POINTER_EXCEPTION == fs.read_all(fs.user, NULL, &data, &size), "NULL path refused");
}

static void test_unsafe_paths(const char* root, int* failures)
{
	static const char* const unsafe[] =
	{
		"../tst/resource_test_helpers.h",
		"tst/../tst/resource_test_helpers.h",
		"tst/..",
		"..",
		"/etc/hosts",
		"C:/Windows/win.ini",
		"tst\\resource_test_helpers.h",
		"tst/file:stream"
	};
	posix_file_system disk;
	file_system fs;
	list_probe probe;
	void* data = NULL;
	size_t size = 0;
	size_t i;
	CHECK(RETURN_SUCCESS == posix_file_system_init(&disk, root), "init");
	fs = posix_file_system_vtable(&disk);
	for(i = 0; i < sizeof(unsafe) / sizeof(unsafe[0]); i++)
	{
		CHECK(INVALID_PARAMETER_EXCEPTION == fs.read_all(fs.user, unsafe[i], &data, &size) && NULL == data,
			"unsafe logical path refused by read_all ('..', absolute, drive letter, backslash, ':')");
	}
	memset(&probe, 0, sizeof(probe));
	CHECK(INVALID_PARAMETER_EXCEPTION == fs.list(fs.user, "..", list_visit, &probe) && 0u == probe.count, "list of '..' refused");
	CHECK(INVALID_PARAMETER_EXCEPTION == fs.list(fs.user, "/", list_visit, &probe), "list of '/' refused");
	CHECK(RETURN_SUCCESS == fs.read_all(fs.user, "tst/./resource_test_helpers.h", &data, &size) && NULL != data,
		"'.' segment and '...'-like names stay allowed");
	fs.free_data(fs.user, data);
	CHECK(0u == disk.outstanding, "no buffer left");
}

/** Build tst/out/pfs_depth/d/d/... (levels deep), a file at each level from 1. 1 on success. */
static int depth_tree_build(char* path, size_t capacity, uint32_t levels)
{
	uint32_t level;
	FILE* file;
	TEST_MKDIR("tst/out");
	snprintf(path, capacity, "tst/out/pfs_depth");
	TEST_MKDIR(path);
	for(level = 1; level <= levels; level++)
	{
		char file_path[512];
		size_t length = strlen(path);
		if(length + 3u >= capacity)
		{
			return 0;
		}
		memcpy(path + length, "/d", 3u);
		TEST_MKDIR(path);
		snprintf(file_path, sizeof(file_path), "%s/f.txt", path);
		file = fopen(file_path, "wb");
		if(NULL == file)
		{
			return 0;
		}
		fputs("x", file);
		fclose(file);
	}
	return 1;
}

/** Remove the tree of depth_tree_build (deepest first). */
static void depth_tree_remove(char* path, uint32_t levels)
{
	uint32_t level;
	for(level = levels; level >= 1u; level--)
	{
		char file_path[512];
		snprintf(file_path, sizeof(file_path), "%s/f.txt", path);
		remove(file_path);
		TEST_RMDIR(path);
		path[strlen(path) - 2u] = '\0';
	}
	TEST_RMDIR(path);
}

typedef struct depth_probe
{
	uint32_t count;
	uint32_t deepest; /**< Most '/' separators seen in a reported path. */
} depth_probe;

static int depth_visit(void* user, const char* path)
{
	depth_probe* probe = (depth_probe*)user;
	uint32_t slashes = 0;
	const char* c;
	for(c = path; '\0' != *c; c++)
	{
		slashes += ('/' == *c) ? 1u : 0u;
	}
	probe->count++;
	if(slashes > probe->deepest)
	{
		probe->deepest = slashes;
	}
	return 0;
}

static void test_depth_limit(int* failures)
{
	const uint32_t levels = POSIX_FS_MAX_DEPTH + 3u;
	char path[512];
	posix_file_system disk;
	file_system fs;
	depth_probe probe;
	int built;
	CHECK(RETURN_SUCCESS == posix_file_system_init(&disk, "tst/out"), "init on tst/out");
	built = depth_tree_build(path, sizeof(path), levels);
	CHECK(built, "build a directory tree deeper than POSIX_FS_MAX_DEPTH");
	if(built)
	{
		fs = posix_file_system_vtable(&disk);
		memset(&probe, 0, sizeof(probe));
		CHECK(RETURN_SUCCESS == fs.list(fs.user, "pfs_depth", depth_visit, &probe), "list deep tree");
		/* "pfs_depth/d/f.txt" is level 1 (2 slashes); directories nested deeper than POSIX_FS_MAX_DEPTH are not entered */
		CHECK(POSIX_FS_MAX_DEPTH == probe.count && POSIX_FS_MAX_DEPTH + 1u == probe.deepest,
			"walk stops below POSIX_FS_MAX_DEPTH nested directories");
		printf("    depth tree: %u levels built, %u files listed (deepest path has %u separators)\n", (unsigned)levels,
			(unsigned)probe.count, (unsigned)probe.deepest);
		depth_tree_remove(path, levels);
	}
}

static void test_list(const char* root, int* failures)
{
	posix_file_system disk;
	file_system fs;
	list_probe probe;
	CHECK(RETURN_SUCCESS == posix_file_system_init(&disk, root), "init");
	fs = posix_file_system_vtable(&disk);
	memset(&probe, 0, sizeof(probe));
	CHECK(RETURN_SUCCESS == fs.list(fs.user, "tst", list_visit, &probe), "list tst");
	CHECK(probe.count >= 10u && probe.saw_helpers && !probe.saw_backslash, "list reports 'tst/...' logical paths");
	memset(&probe, 0, sizeof(probe));
	CHECK(RETURN_SUCCESS == fs.list(fs.user, "", list_visit, &probe) && probe.saw_helpers, "list of the root is recursive");
	memset(&probe, 0, sizeof(probe));
	probe.stop_after = 3;
	CHECK(RETURN_SUCCESS == fs.list(fs.user, "tst", list_visit, &probe) && 3u == probe.count, "visitor can stop the walk");
	memset(&probe, 0, sizeof(probe));
	CHECK(FILE_NOT_FOUND_EXCEPTION == fs.list(fs.user, "no_such_dir", list_visit, &probe) && 0u == probe.count,
		"missing directory -> FILE_NOT_FOUND_EXCEPTION");
	CHECK(FILE_NOT_FOUND_EXCEPTION == fs.list(fs.user, TEXT_FIXTURE, list_visit, &probe), "a file is not a directory");
}

static void test_scan_and_load(const char* root, int* failures)
{
	posix_file_system disk;
	resource_manager_config config;
	resource_manager* rm = NULL;
	test_alloc alloc;
	resource_loader loader;
	resource_handle h;
	const asset_info* info;
	uint32_t skipped = 99;
	CHECK(RETURN_SUCCESS == posix_file_system_init(&disk, root), "init");
	test_alloc_init(&alloc);
	resource_manager_config_init(&config);
	config.fs = posix_file_system_vtable(&disk);
	config.allocator = test_alloc_allocator(&alloc);
	config.max_resources = 16;
	CHECK(RETURN_SUCCESS == resource_manager_init(&config, &rm), "manager on the posix fs");
	if(NULL == rm)
	{
		return;
	}
	CHECK(RETURN_SUCCESS == asset_registry_scan_dev(resource_manager_registry(rm), &config.fs, "res", &skipped)
		&& 0u == skipped, "DEV scan of res/");
	info = asset_registry_find_path(resource_manager_registry(rm), "res/audio/sounds/WEAPSwrd_Epee (ID 0129)_LS.ogg");
	CHECK(NULL != info && RES_AUDIO == info->type, "scan: .ogg -> audio");
	info = asset_registry_find_path(resource_manager_registry(rm), "res/images/tst/003.001.png");
	CHECK(NULL != info && RES_IMAGE == info->type, "scan: .png -> image");
	info = asset_registry_find_path(resource_manager_registry(rm), "res/dev/geany/gedited.conf");
	CHECK(NULL != info && RES_DATA == info->type, "scan: unknown extension -> data");
	resource_loader_text(&loader);
	CHECK(RETURN_SUCCESS == resource_manager_register_loader(rm, &loader), "text loader");
	h = resource_request(rm, RES_TEXT, TEXT_FIXTURE, RES_SYNC);
	CHECK(RES_LOADED == resource_state_of(rm, h) && NULL != resource_get_text(rm, h)
		&& NULL != strstr(resource_get_text(rm, h)->text, "_INC_RESOURCE_TEST_HELPERS_H_"), "text loaded through the posix fs");
	resource_release(rm, h);
	resource_manager_shutdown(rm);
	CHECK(0u == alloc.live && 0u == alloc.bad_frees, "allocator balance zero");
	CHECK(0u == disk.outstanding, "every file buffer given back");
}

int main(int argc, char** argv)
{
	int failures = 0;
	const char* root = (argc > 1) ? argv[1] : ".";
	printf("Abyssal Engine posix file system tests (root '%s')\n", root);
	test_init(&failures);
	printf("  ok init\n");
	test_read(root, &failures);
	printf("  ok read_all / free_data\n");
	test_list(root, &failures);
	printf("  ok list\n");
	test_unsafe_paths(root, &failures);
	printf("  ok unsafe logical paths refused\n");
	test_depth_limit(&failures);
	printf("  ok directory depth limit\n");
	test_scan_and_load(root, &failures);
	printf("  ok DEV scan extension mapping + text load through the manager\n");
	if(0 != failures)
	{
		printf("FAILED: %d check(s)\n", failures);
		return 1;
	}
	printf("All posix file system tests passed\n");
	return 0;
}
