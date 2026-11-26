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
