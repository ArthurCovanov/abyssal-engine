/**
 * @file    017_test_resource_registry.c
 * @brief   Unit tests of the asset registry (resources/asset_registry.c).
 *
 * @details Plain C, no window, no GPU. Covers path normalisation, id
 *          derivation, declare / find by path and by id, collision and
 *          capacity rejection, the undeclared policy (DEV auto-declare with
 *          one warning, PROD refusal), the line-based manifest (good file,
 *          every malformed-line kind, atomic syntax pass, read through the
 *          file system), the DEV scan and the allocator balance.
 *
 * @par Français
 *          Tests unitaires du registre d'assets : normalisation, ids,
 *          déclaration / recherche, collisions, politique non-déclarée
 *          DEV/PROD, manifeste (valide et lignes malformées), scan DEV,
 *          équilibre de l'allocateur.
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <string.h>

#include "resources/registry/asset_registry.h"
#include "resource_test_helpers.h"

/** Registry + counters of one test (no globals). */
typedef struct registry_fixture
{
	test_alloc alloc;
	test_log log;
	asset_registry* registry;
} registry_fixture;

static int fixture_open(registry_fixture* fixture, asset_registry_mode mode, uint32_t capacity)
{
	asset_registry_config config;
	test_alloc_init(&fixture->alloc);
	test_log_init(&fixture->log);
	asset_registry_config_init(&config);
	config.mode = mode;
	config.capacity = capacity;
	config.allocator = test_alloc_allocator(&fixture->alloc);
	config.log = test_log_sink;
	config.log_user = &fixture->log;
	fixture->registry = NULL;
	return RETURN_SUCCESS == asset_registry_create(&config, &fixture->registry);
}

static void fixture_close(registry_fixture* fixture, int* failures)
{
	asset_registry_destroy(fixture->registry);
	fixture->registry = NULL;
	CHECK(0 == fixture->alloc.live, "registry allocator balance is zero");
	CHECK(0 == fixture->alloc.bad_frees, "registry no double free");
}

static void test_normalize(int* failures)
{
	char out[RES_PATH_MAX];
	char tiny[8];
	char longest[RES_PATH_MAX + 8];
	CHECK(RETURN_SUCCESS == asset_path_normalize("a\\b//./c.txt", out, sizeof(out)), "normalize mixed separators");
	CHECK(0 == strcmp(out, "a/b/c.txt"), "normalize result a/b/c.txt");
	CHECK(RETURN_SUCCESS == asset_path_normalize("./x/", out, sizeof(out)) && 0 == strcmp(out, "x"), "normalize ./x/");
	CHECK(INVALID_PARAMETER_EXCEPTION == asset_path_normalize("../x", out, sizeof(out)), "normalize refuses ..");
	CHECK(INVALID_PARAMETER_EXCEPTION == asset_path_normalize("a/../x", out, sizeof(out)), "normalize refuses inner ..");
	CHECK(INVALID_PARAMETER_EXCEPTION == asset_path_normalize("/abs", out, sizeof(out)), "normalize refuses /abs");
	CHECK(INVALID_PARAMETER_EXCEPTION == asset_path_normalize("C:/x", out, sizeof(out)), "normalize refuses drive");
	CHECK(INVALID_PARAMETER_EXCEPTION == asset_path_normalize("", out, sizeof(out)), "normalize refuses empty");
	CHECK(INVALID_PARAMETER_EXCEPTION == asset_path_normalize("./", out, sizeof(out)), "normalize refuses ./");
	CHECK(INVALID_PARAMETER_EXCEPTION == asset_path_normalize("abcdefgh", tiny, sizeof(tiny)), "normalize refuses too long");
	CHECK(RETURN_SUCCESS == asset_path_normalize("abcdefg", tiny, sizeof(tiny)), "normalize accepts cap-1");
	memset(longest, 'a', sizeof(longest) - 1u);
	longest[sizeof(longest) - 1u] = '\0';
	CHECK(INVALID_PARAMETER_EXCEPTION == asset_path_normalize(longest, out, sizeof(out)), "normalize refuses > RES_PATH_MAX");
	CHECK(NULL_POINTER_EXCEPTION == asset_path_normalize(NULL, out, sizeof(out)), "normalize NULL path");
}

static void test_ids_and_types(int* failures)
{
	CHECK(asset_id_from_path("a/b.txt") == asset_id_from_path("a/b.txt"), "id deterministic");
	CHECK(asset_id_from_path("a/b.txt") != asset_id_from_path("a/c.txt"), "id differs per path");
	CHECK(0u != asset_id_from_path("x"), "id never 0");
	CHECK(RES_TEXT == asset_type_from_name("text"), "type name text");
	CHECK(RES_SHADER == asset_type_from_name("shader"), "type name shader");
	CHECK(RES_FONT == asset_type_from_name("font"), "type name font");
	CHECK(0x100u == asset_type_from_name("0x100"), "type number hex");
	CHECK(2u == asset_type_from_name("2") && RES_FONT == asset_type_from_name("8"), "type number of a built-in type");
	CHECK(RES_NONE == asset_type_from_name("42") && RES_NONE == asset_type_from_name("9")
		&& RES_NONE == asset_type_from_name("0xFF"), "type number in the reserved range refused");
	CHECK(RES_USER_BASE + 1u == asset_type_from_name("257"), "type number decimal (user range)");
	CHECK(RES_NONE == asset_type_from_name("textures"), "type unknown name");
	CHECK(RES_NONE == asset_type_from_name(""), "type empty");
}

static void test_declare_find(int* failures)
{
	registry_fixture fixture;
	const asset_info* info;
	asset_id deps[2] = {11u, 12u};
	asset_id reversed[2] = {12u, 11u};
	asset_id too_many[RES_MAX_DEPS + 1u];
	CHECK(fixture_open(&fixture, ASSET_MODE_PROD, 4), "registry create");
	CHECK(RETURN_SUCCESS == asset_registry_declare(fixture.registry, 0, RES_TEXT, "dir\\hello.txt", NULL, 0), "declare derived id");
	CHECK(RETURN_SUCCESS == asset_registry_declare(fixture.registry, 77u, RES_DATA, "blob.bin", deps, 2), "declare explicit id + deps");
	info = asset_registry_find_path(fixture.registry, "dir/hello.txt");
	CHECK(NULL != info && RES_TEXT == info->type && info->id == asset_id_from_path("dir/hello.txt"), "find by path");
	CHECK(info == asset_registry_find_path(fixture.registry, "./dir//hello.txt"), "find by unnormalised path");
	info = asset_registry_find_id(fixture.registry, 77u);
	CHECK(NULL != info && 0 == strcmp(info->path, "blob.bin") && 2u == info->dep_count && 12u == info->deps[1], "find by id");
	CHECK(NULL == asset_registry_find_id(fixture.registry, 78u), "unknown id");
	CHECK(NULL == asset_registry_find_path(fixture.registry, "nope.txt"), "unknown path");
	CHECK(RETURN_SUCCESS == asset_registry_declare(fixture.registry, 77u, RES_DATA, "blob.bin", deps, 2), "identical redeclare accepted");
	CHECK(INVALID_PARAMETER_EXCEPTION == asset_registry_declare(fixture.registry, 77u, RES_DATA, "blob.bin", NULL, 0), "redeclare without the deps rejected");
	CHECK(INVALID_PARAMETER_EXCEPTION == asset_registry_declare(fixture.registry, 77u, RES_DATA, "blob.bin", reversed, 2), "redeclare with other deps rejected");
	CHECK(INVALID_PARAMETER_EXCEPTION == asset_registry_declare(fixture.registry, 77u, RES_TEXT, "blob.bin", NULL, 0), "same path other type rejected");
	CHECK(INVALID_PARAMETER_EXCEPTION == asset_registry_declare(fixture.registry, 77u, RES_DATA, "other.bin", NULL, 0), "id collision rejected");
	CHECK(NULL != strstr(fixture.log.last_error, "collides"), "id collision logged");
	CHECK(INVALID_PARAMETER_EXCEPTION == asset_registry_declare(fixture.registry, 0, RES_NONE, "n.bin", NULL, 0), "type NONE rejected");
	memset(too_many, 0, sizeof(too_many));
	CHECK(INVALID_PARAMETER_EXCEPTION == asset_registry_declare(fixture.registry, 0, RES_DATA, "m.bin", too_many, RES_MAX_DEPS + 1u), "too many deps rejected");
	CHECK(INVALID_PARAMETER_EXCEPTION == asset_registry_declare(fixture.registry, 0, RES_DATA, "../m.bin", NULL, 0), "bad path rejected");
	CHECK(RETURN_SUCCESS == asset_registry_declare(fixture.registry, 0, RES_DATA, "3.bin", NULL, 0), "declare 3rd");
	CHECK(RETURN_SUCCESS == asset_registry_declare(fixture.registry, 0, RES_DATA, "4.bin", NULL, 0), "declare 4th");
	CHECK(RESOURCE_TABLE_FULL_EXCEPTION == asset_registry_declare(fixture.registry, 0, RES_DATA, "5.bin", NULL, 0), "capacity full");
	CHECK(4u == asset_registry_count(fixture.registry), "count 4");
	CHECK(NULL_POINTER_EXCEPTION == asset_registry_declare(NULL, 0, RES_DATA, "x.bin", NULL, 0), "declare NULL registry");
	fixture_close(&fixture, failures);
}

static void test_undeclared_policy(int* failures)
{
	registry_fixture fixture;
	const asset_info* info = NULL;
	uint32_t warnings;
	CHECK(fixture_open(&fixture, ASSET_MODE_DEV, 16), "registry create dev");
	CHECK(RETURN_SUCCESS == asset_registry_resolve(fixture.registry, RES_TEXT, "new/file.txt", &info), "dev resolve undeclared");
	CHECK(NULL != info && (info->flags & ASSET_FLAG_AUTO_DECLARED) && RES_TEXT == info->type, "dev auto-declared flag");
	CHECK(1u == fixture.log.counts[RES_LOG_WARNING] && NULL != strstr(fixture.log.last_warning, "new/file.txt"), "dev one warning with path");
	warnings = fixture.log.counts[RES_LOG_WARNING];
	CHECK(RETURN_SUCCESS == asset_registry_resolve(fixture.registry, RES_TEXT, "new/file.txt", &info), "dev resolve again");
	CHECK(warnings == fixture.log.counts[RES_LOG_WARNING], "dev warning logged once");
	CHECK(RETURN_SUCCESS == asset_registry_resolve(fixture.registry, RES_NONE, "new/file.txt", &info), "resolve RES_NONE takes declared type");
	CHECK(RESOURCE_TYPE_EXCEPTION == asset_registry_resolve(fixture.registry, RES_DATA, "new/file.txt", &info), "type mismatch");
	CHECK(RESOURCE_UNDECLARED_EXCEPTION == asset_registry_resolve(fixture.registry, RES_NONE, "other.txt", &info), "dev untyped undeclared refused");
	CHECK(ASSET_MODE_DEV == asset_registry_get_mode(fixture.registry), "mode dev");
	fixture_close(&fixture, failures);

	CHECK(fixture_open(&fixture, ASSET_MODE_DEV, 1), "registry create dev capacity 1");
	CHECK(RETURN_SUCCESS == asset_registry_resolve(fixture.registry, RES_TEXT, "one.txt", &info), "dev auto-declare fills the registry");
	warnings = fixture.log.counts[RES_LOG_WARNING];
	info = NULL;
	CHECK(RESOURCE_TABLE_FULL_EXCEPTION == asset_registry_resolve(fixture.registry, RES_TEXT, "two.txt", &info) && NULL == info,
		"dev auto-declare at capacity: RESOURCE_TABLE_FULL_EXCEPTION");
	CHECK(warnings == fixture.log.counts[RES_LOG_WARNING] && NULL != strstr(fixture.log.last_error, "registry full"),
		"no auto-declare warning, full registry logged");
	CHECK(1u == asset_registry_count(fixture.registry), "count unchanged");
	fixture_close(&fixture, failures);

	CHECK(fixture_open(&fixture, ASSET_MODE_PROD, 16), "registry create prod");
	CHECK(RESOURCE_UNDECLARED_EXCEPTION == asset_registry_resolve(fixture.registry, RES_TEXT, "new/file.txt", &info), "prod undeclared refused");
	CHECK(0u == asset_registry_count(fixture.registry), "prod nothing declared");
	CHECK(RETURN_SUCCESS == asset_registry_declare(fixture.registry, 0, RES_TEXT, "new/file.txt", NULL, 0), "prod declare");
	CHECK(RETURN_SUCCESS == asset_registry_resolve(fixture.registry, RES_TEXT, "new/file.txt", &info), "prod declared resolves");
	fixture_close(&fixture, failures);
}

static void test_manifest_good(int* failures)
{
	static const char manifest[] =
		"# generated\r\n"
		"\r\n"
		"abyssal-manifest 1\r\n"
		"# id\ttype\tpath\tdeps\r\n"
		"0x10\ttext\tui/title.txt\r\n"
		"17\tdata\tlevels/one.bin\t0x10\r\n"
		"18\tmodel\tmodels/ship.mdl\t16,17\n"
		"0\t256\tuser/thing.usr\t\n"
		"19\tfont\tfonts/ui.ttf\n"
		"   \n";
	registry_fixture fixture;
	const asset_info* info;
	uint32_t line = 99;
	CHECK(fixture_open(&fixture, ASSET_MODE_PROD, 16), "registry create");
	CHECK(RETURN_SUCCESS == asset_registry_parse_manifest(fixture.registry, manifest, sizeof(manifest) - 1u, &line), "manifest parses");
	CHECK(0u == line, "manifest no error line");
	CHECK(5u == asset_registry_count(fixture.registry), "manifest 5 assets");
	CHECK(NULL != asset_registry_find_id(fixture.registry, 19u) && RES_FONT == asset_registry_find_id(fixture.registry, 19u)->type, "manifest font type");
	info = asset_registry_find_id(fixture.registry, 0x10u);
	CHECK(NULL != info && RES_TEXT == info->type && 0 == strcmp(info->path, "ui/title.txt"), "manifest hex id entry");
	info = asset_registry_find_id(fixture.registry, 18u);
	CHECK(NULL != info && RES_MODEL == info->type && 2u == info->dep_count && 16u == info->deps[0] && 17u == info->deps[1], "manifest deps list");
	info = asset_registry_find_path(fixture.registry, "user/thing.usr");
	CHECK(NULL != info && 256u == info->type && info->id == asset_id_from_path("user/thing.usr") && 0u == info->dep_count, "manifest id 0 derived, numeric type, empty deps");
	fixture_close(&fixture, failures);
}

/** One malformed manifest: expected code and error line, nothing declared. */
static void check_bad_manifest(const char* text, AbyssalReturnCode expected, uint32_t expected_line, const char* what,
	int* failures)
{
	registry_fixture fixture;
	uint32_t line = 0;
	char message[160];
	AbyssalReturnCode code;
	if(!fixture_open(&fixture, ASSET_MODE_PROD, 16))
	{
		CHECK(0, "registry create");
		return;
	}
	code = asset_registry_parse_manifest(fixture.registry, text, strlen(text), &line);
	snprintf(message, sizeof(message), "bad manifest (%s): code %d line %u", what, (int)code, (unsigned)line);
	CHECK(expected == code && expected_line == line, message);
	snprintf(message, sizeof(message), "bad manifest (%s): nothing declared", what);
	CHECK(0u == asset_registry_count(fixture.registry), message);
	fixture_close(&fixture, failures);
}

static void test_manifest_malformed(int* failures)
{
	check_bad_manifest("", EMPTY_DATAS_EXCEPTION, 0, "empty", failures);
	check_bad_manifest("# only a comment\n", EMPTY_DATAS_EXCEPTION, 1, "no header", failures);
	check_bad_manifest("abyssal-manifest 2\n1\ttext\ta.txt\n", INVALID_PARAMETER_EXCEPTION, 1, "wrong header", failures);
	check_bad_manifest("abyssal-manifest 1\n1\ttext\ta.txt\nzz\ttext\tb.txt\n", INVALID_PARAMETER_EXCEPTION, 3, "bad id", failures);
	check_bad_manifest("abyssal-manifest 1\n1\tpicture\ta.txt\n", INVALID_PARAMETER_EXCEPTION, 2, "bad type", failures);
	check_bad_manifest("abyssal-manifest 1\n1\ttext\n", INVALID_PARAMETER_EXCEPTION, 2, "two fields", failures);
	check_bad_manifest("abyssal-manifest 1\n1\ttext\ta.txt\t2\textra\n", INVALID_PARAMETER_EXCEPTION, 2, "five fields", failures);
	check_bad_manifest("abyssal-manifest 1\n1\ttext\t../a.txt\n", INVALID_PARAMETER_EXCEPTION, 2, "bad path", failures);
	check_bad_manifest("abyssal-manifest 1\n1\ttext\ta.txt\t2,0\n", INVALID_PARAMETER_EXCEPTION, 2, "dep id 0", failures);
	check_bad_manifest("abyssal-manifest 1\n1\ttext\ta.txt\t2,,3\n", INVALID_PARAMETER_EXCEPTION, 2, "empty dep", failures);
	check_bad_manifest("abyssal-manifest 1\n1\ttext\ta.txt\t1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17\n",
		INVALID_PARAMETER_EXCEPTION, 2, "17 deps", failures);
	check_bad_manifest("abyssal-manifest 1\n0x1FFFFFFFF\ttext\ta.txt\n", INVALID_PARAMETER_EXCEPTION, 2, "id overflow", failures);
	check_bad_manifest("abyssal-manifest 1\n1\t9\ta.txt\n", INVALID_PARAMETER_EXCEPTION, 2, "reserved numeric type", failures);
	check_bad_manifest("abyssal-manifest 1\n1\t 2\ta.txt\n", INVALID_PARAMETER_EXCEPTION, 2, "leading space in a field", failures);
	check_bad_manifest("abyssal-manifest 1\n1\ttext\ta.txt \n", INVALID_PARAMETER_EXCEPTION, 2, "trailing space in the path", failures);
	check_bad_manifest("abyssal-manifest 1\n 1\ttext\ta.txt\n", INVALID_PARAMETER_EXCEPTION, 2, "line starting with a space", failures);
	check_bad_manifest("abyssal-manifest 1\n1\ttext\ta.txt\t2 ,3\n", INVALID_PARAMETER_EXCEPTION, 2, "space in the deps", failures);
}

/** Manifests that strlen cannot describe: embedded NUL, line longer than the parser buffer. */
static void test_manifest_raw_lines(int* failures)
{
	static const char with_nul[] = "abyssal-manifest 1\n1\ttext\ta.txt\n2\ttext\tb\0c.txt\n";
	char longest[2048];
	registry_fixture fixture;
	uint32_t line = 0;
	size_t used;
	CHECK(fixture_open(&fixture, ASSET_MODE_PROD, 16), "registry create");
	CHECK(INVALID_PARAMETER_EXCEPTION == asset_registry_parse_manifest(fixture.registry, with_nul, sizeof(with_nul) - 1u, &line)
		&& 3u == line, "embedded NUL refused on its line");
	CHECK(0u == asset_registry_count(fixture.registry) && NULL != strstr(fixture.log.last_error, "NUL"), "nothing declared, NUL logged");
	used = (size_t)snprintf(longest, sizeof(longest), "abyssal-manifest 1\n1\ttext\t");
	memset(longest + used, 'a', 900u);
	used += 900u;
	memcpy(longest + used, ".txt\n", 5u);
	used += 5u;
	CHECK(INVALID_PARAMETER_EXCEPTION == asset_registry_parse_manifest(fixture.registry, longest, used, &line) && 2u == line,
		"line longer than the manifest line limit refused");
	CHECK(NULL != strstr(fixture.log.last_error, "too long"), "too long logged");
	fixture_close(&fixture, failures);
}

static void test_manifest_collision_and_fs(int* failures)
{
	static const char collide[] = "abyssal-manifest 1\n5\ttext\ta.txt\n5\ttext\tb.txt\n";
	registry_fixture fixture;
	mem_fs files;
	file_system fs;
	uint32_t line = 0;
	CHECK(fixture_open(&fixture, ASSET_MODE_PROD, 16), "registry create");
	CHECK(INVALID_PARAMETER_EXCEPTION == asset_registry_parse_manifest(fixture.registry, collide, sizeof(collide) - 1u, &line), "manifest id collision");
	CHECK(3u == line && 1u == asset_registry_count(fixture.registry), "collision line 3, first line kept");
	fixture_close(&fixture, failures);

	mem_fs_init(&files);
	mem_fs_add_text(&files, "data/manifest.txt", "abyssal-manifest 1\n1\ttext\ta.txt\n2\tdata\tb.bin\t1\n");
	fs = mem_fs_vtable(&files);
	CHECK(fixture_open(&fixture, ASSET_MODE_PROD, 16), "registry create");
	CHECK(RETURN_SUCCESS == asset_registry_load_manifest(fixture.registry, &fs, "data/manifest.txt", &line), "load manifest through fs");
	CHECK(2u == asset_registry_count(fixture.registry), "loaded manifest 2 assets");
	CHECK(FILE_NOT_FOUND_EXCEPTION == asset_registry_load_manifest(fixture.registry, &fs, "missing.txt", &line), "missing manifest");
	CHECK(NULL != strstr(fixture.log.last_error, "missing.txt"), "missing manifest logged with path");
	CHECK(0u == files.outstanding, "manifest buffers freed");
	fixture_close(&fixture, failures);
}

static void test_scan_dev(int* failures)
{
	registry_fixture fixture;
	mem_fs files;
	file_system fs;
	mem_fs_init(&files);
	mem_fs_add_text(&files, "res/a.txt", "a");
	mem_fs_add_text(&files, "res/sub/b.bin", "b");
	mem_fs_add_text(&files, "res/c.png", "c");
	mem_fs_add_text(&files, "other/d.txt", "d");
	mem_fs_add_text(&files, "res/fonts/ui.ttf", "f");
	mem_fs_add_text(&files, "res/fonts/title.otf", "g");
	mem_fs_add_text(&files, "res/fonts/BIG.TTF", "h");
	mem_fs_add_text(&files, "res/cfg/a.json", "{}");
	mem_fs_add_text(&files, "res/cfg/b.ini", "[x]");
	mem_fs_add_text(&files, "res/audio/s.ogg", "o");
	mem_fs_add_text(&files, "res/shaders/t.spv", "s");
	mem_fs_add_text(&files, "res/misc.xyz", "m");
	mem_fs_add_text(&files, "res/README", "r");
	fs = mem_fs_vtable(&files);
	CHECK(fixture_open(&fixture, ASSET_MODE_DEV, 16), "registry create");
	CHECK(RETURN_SUCCESS == asset_registry_declare(fixture.registry, 0, RES_TEXT, "res/a.txt", NULL, 0), "pre-declared kept");
	CHECK(RETURN_SUCCESS == asset_registry_scan_dev(fixture.registry, &fs, "res", NULL), "scan dev");
	CHECK(12u == asset_registry_count(fixture.registry), "scan declared every file under root");
	CHECK(NULL != asset_registry_find_path(fixture.registry, "res/fonts/BIG.TTF")
		&& RES_FONT == asset_registry_find_path(fixture.registry, "res/fonts/BIG.TTF")->type, "scan extension match is case-insensitive");
	CHECK(NULL != asset_registry_find_path(fixture.registry, "res/fonts/ui.ttf")
		&& RES_FONT == asset_registry_find_path(fixture.registry, "res/fonts/ui.ttf")->type
		&& RES_FONT == asset_registry_find_path(fixture.registry, "res/fonts/title.otf")->type, "scan .ttf/.otf -> font");
	CHECK(NULL != asset_registry_find_path(fixture.registry, "res/sub/b.bin")
		&& RES_DATA == asset_registry_find_path(fixture.registry, "res/sub/b.bin")->type, "scan .bin -> data");
	CHECK(NULL != asset_registry_find_path(fixture.registry, "res/c.png")
		&& RES_IMAGE == asset_registry_find_path(fixture.registry, "res/c.png")->type, "scan .png -> image");
	CHECK(RES_TEXT == asset_registry_find_path(fixture.registry, "res/cfg/a.json")->type
		&& RES_TEXT == asset_registry_find_path(fixture.registry, "res/cfg/b.ini")->type, "scan .json/.ini -> text");
	CHECK(RES_AUDIO == asset_registry_find_path(fixture.registry, "res/audio/s.ogg")->type, "scan .ogg -> audio");
	CHECK(RES_SHADER == asset_registry_find_path(fixture.registry, "res/shaders/t.spv")->type, "scan .spv -> shader");
	CHECK(RES_DATA == asset_registry_find_path(fixture.registry, "res/misc.xyz")->type
		&& RES_DATA == asset_registry_find_path(fixture.registry, "res/README")->type, "scan unknown / no extension -> data");
	CHECK(NULL == asset_registry_find_path(fixture.registry, "other/d.txt"), "scan stays under root");
	fs.list = NULL;
	CHECK(INVALID_PARAMETER_EXCEPTION == asset_registry_scan_dev(fixture.registry, &fs, "res", NULL), "scan without list");
	fixture_close(&fixture, failures);
}

static void test_scan_dev_skips(int* failures)
{
	registry_fixture fixture;
	mem_fs files;
	file_system fs;
	char long_path[RES_PATH_MAX + 32];
	uint32_t skipped = 99;
	size_t used;
	used = (size_t)snprintf(long_path, sizeof(long_path), "res/");
	memset(long_path + used, 'l', sizeof(long_path) - used - 5u);
	memcpy(long_path + sizeof(long_path) - 5u, ".txt", 5u);
	mem_fs_init(&files);
	mem_fs_add_text(&files, "res/a.txt", "a");
	mem_fs_add_text(&files, "res/c.txt", "c");      /* its derived id is taken below: collision */
	mem_fs_add_text(&files, long_path, "l");        /* longer than RES_PATH_MAX: invalid */
	mem_fs_add_text(&files, "res/z.bin", "z");
	fs = mem_fs_vtable(&files);
	CHECK(fixture_open(&fixture, ASSET_MODE_DEV, 16), "registry create");
	CHECK(RETURN_SUCCESS == asset_registry_declare(fixture.registry, asset_id_from_path("res/c.txt"), RES_DATA, "other/taken.bin", NULL, 0),
		"pre-declare an asset holding res/c.txt's id");
	CHECK(RETURN_SUCCESS == asset_registry_scan_dev(fixture.registry, &fs, "res", &skipped), "scan goes on past bad files");
	CHECK(2u == skipped && 3u == asset_registry_count(fixture.registry), "2 files skipped, the 2 valid ones declared");
	CHECK(NULL != asset_registry_find_path(fixture.registry, "res/z.bin") && NULL == asset_registry_find_path(fixture.registry, "res/c.txt"),
		"file after the bad ones declared, colliding one not");
	CHECK(2u == fixture.log.counts[RES_LOG_WARNING] && NULL != strstr(fixture.log.last_warning, "skipped"), "one WARNING per skipped file");
	fixture_close(&fixture, failures);

	/* a full registry is a hard error: the scan stops */
	CHECK(fixture_open(&fixture, ASSET_MODE_DEV, 1), "registry create capacity 1");
	CHECK(RESOURCE_TABLE_FULL_EXCEPTION == asset_registry_scan_dev(fixture.registry, &fs, "res", &skipped)
		&& 0u == skipped && 1u == asset_registry_count(fixture.registry), "registry full stops the scan");
	fixture_close(&fixture, failures);
}

static void test_create_errors(int* failures)
{
	asset_registry_config config;
	asset_registry* registry = NULL;
	test_alloc alloc;
	CHECK(NULL_POINTER_EXCEPTION == asset_registry_create(NULL, &registry), "create NULL config");
	asset_registry_config_init(&config);
	CHECK(NULL_POINTER_EXCEPTION == asset_registry_create(&config, NULL), "create NULL out");
	config.capacity = 0xFFFFFFFFu;
	CHECK(INVALID_PARAMETER_EXCEPTION == asset_registry_create(&config, &registry) && NULL == registry, "create huge capacity");
	asset_registry_config_init(&config);
	test_alloc_init(&alloc);
	alloc.fail_after = 0;
	config.allocator = test_alloc_allocator(&alloc);
	CHECK(MEMORY_ALLOCATION_EXCEPTION == asset_registry_create(&config, &registry), "create allocation failure");
	asset_registry_destroy(NULL);
	CHECK(0u == asset_registry_count(NULL) && NULL == asset_registry_find_id(NULL, 1u)
		&& NULL == asset_registry_find_path(NULL, "a"), "NULL registry queries");
}

/** Growth on demand: entries never move, a failed growth changes nothing, the maximum is exact. */
static void test_growth(int* failures)
{
	registry_fixture fixture;
	const asset_info* first;
	const asset_info* info;
	char path[64];
	uint32_t i, n, j, failed_declares = 0, mismatches = 0, declared, injected = 0;
	AbyssalReturnCode code;
	int failed;

	/* a. capacity 0: no 1024-entry table at create, 1000 declarations, pointers stay valid */
	CHECK(fixture_open(&fixture, ASSET_MODE_PROD, 0), "growth registry create (capacity 0)");
	CHECK(fixture.alloc.allocs <= 3u, "create allocates at most 3 blocks (no preallocated table)");
	CHECK(RETURN_SUCCESS == asset_registry_declare(fixture.registry, 0, RES_DATA, "g/0.bin", NULL, 0), "growth declare g/0.bin");
	first = asset_registry_find_path(fixture.registry, "g/0.bin");
	CHECK(NULL != first, "growth first entry found");
	for(i = 1; i < 1000u; i++)
	{
		snprintf(path, sizeof(path), "g/%u.bin", (unsigned)i);
		if(RETURN_SUCCESS != asset_registry_declare(fixture.registry, 0, RES_DATA, path, NULL, 0))
		{
			failed_declares++;
		}
	}
	CHECK(0u == failed_declares, "1000 declarations succeed on a growing registry");
	CHECK(1000u == asset_registry_count(fixture.registry), "growth count 1000");
	CHECK(first == asset_registry_find_path(fixture.registry, "g/0.bin") && 0 == strcmp(first->path, "g/0.bin"),
		"entry 0 kept its address and path after 999 more declarations");
	for(i = 0; i < 1000u; i++)
	{
		const asset_info* by_id;
		snprintf(path, sizeof(path), "g/%u.bin", (unsigned)i);
		info = asset_registry_find_path(fixture.registry, path);
		by_id = asset_registry_find_id(fixture.registry, asset_id_from_path(path));
		if(NULL == info || 0 != strcmp(info->path, path) || NULL == by_id || 0 != strcmp(by_id->path, path))
		{
			mismatches++;
		}
	}
	CHECK(0u == mismatches, "every grown asset found by path and by id with the right path");
	fixture_close(&fixture, failures);

	/* b. failure injection while growing, n allocations succeed first */
	for(n = 0; n <= 40u; n++)
	{
		if(!fixture_open(&fixture, ASSET_MODE_PROD, 0))
		{
			CHECK(0, "growth injection registry create");
			continue;
		}
		declared = 0;
		failed = 0;
		for(j = 0; j < 70u; j++)
		{
			snprintf(path, sizeof(path), "h/%u.bin", (unsigned)j);
			if(RETURN_SUCCESS == asset_registry_declare(fixture.registry, 0, RES_DATA, path, NULL, 0))
			{
				declared++;
			}
		}
		CHECK(70u == declared, "70 assets declared before injection");
		fixture.alloc.fail_after = (long)n;
		for(j = 0; j < 200u && !failed; j++)
		{
			uint32_t before = asset_registry_count(fixture.registry);
			snprintf(path, sizeof(path), "h/%u.bin", (unsigned)declared);
			code = asset_registry_declare(fixture.registry, 0, RES_DATA, path, NULL, 0);
			if(RETURN_SUCCESS == code)
			{
				declared++;
			}
			else
			{
				failed = 1;
				injected++;
				CHECK(MEMORY_ALLOCATION_EXCEPTION == code, "injected growth failure is MEMORY_ALLOCATION_EXCEPTION");
				CHECK(before == asset_registry_count(fixture.registry) && declared == before,
					"failed declare leaves the count unchanged");
				CHECK(NULL == asset_registry_find_path(fixture.registry, path), "failed declare adds no asset");
			}
		}
		CHECK(declared == asset_registry_count(fixture.registry), "count matches the successful declarations");
		mismatches = 0;
		for(j = 0; j < declared; j++)
		{
			snprintf(path, sizeof(path), "h/%u.bin", (unsigned)j);
			info = asset_registry_find_path(fixture.registry, path);
			if(NULL == info || 0 != strcmp(info->path, path))
			{
				mismatches++;
			}
		}
		CHECK(0u == mismatches, "previously declared assets still found after the failure");
		fixture.alloc.fail_after = -1;
		snprintf(path, sizeof(path), "h/%u.bin", (unsigned)declared);
		CHECK(RETURN_SUCCESS == asset_registry_declare(fixture.registry, 0, RES_DATA, path, NULL, 0),
			"registry usable after the failure: one more declare succeeds");
		CHECK(declared + 1u == asset_registry_count(fixture.registry), "count grows by one after recovery");
		fixture_close(&fixture, failures);
		CHECK(fixture.alloc.allocs == fixture.alloc.frees, "growth injection: every allocation freed");
	}
	CHECK(injected > 0u, "failure injection hit at least one growth allocation");

	/* c. maximum: capacity 40 is not a multiple of the chunk size */
	CHECK(fixture_open(&fixture, ASSET_MODE_PROD, 40), "maximum registry create (capacity 40)");
	for(i = 0; i < 40u; i++)
	{
		snprintf(path, sizeof(path), "m/%u.bin", (unsigned)i);
		if(RETURN_SUCCESS != asset_registry_declare(fixture.registry, 0, RES_DATA, path, NULL, 0))
		{
			failed_declares++;
		}
	}
	CHECK(0u == failed_declares && 40u == asset_registry_count(fixture.registry), "40 declarations succeed at capacity 40");
	CHECK(RESOURCE_TABLE_FULL_EXCEPTION == asset_registry_declare(fixture.registry, 0, RES_DATA, "m/40.bin", NULL, 0),
		"41st declaration refused with RESOURCE_TABLE_FULL_EXCEPTION");
	CHECK(40u == asset_registry_count(fixture.registry) && NULL == asset_registry_find_path(fixture.registry, "m/40.bin"),
		"refused declaration leaves count 40");
	fixture_close(&fixture, failures);
}

int main(void)
{
	int failures = 0;
	printf("Abyssal Engine resource registry tests\n");
	test_normalize(&failures);
	printf("  ok path normalisation\n");
	test_ids_and_types(&failures);
	printf("  ok ids and type names\n");
	test_declare_find(&failures);
	printf("  ok declare / find by path and id / collisions / capacity\n");
	test_undeclared_policy(&failures);
	printf("  ok undeclared policy DEV vs PROD\n");
	test_manifest_good(&failures);
	printf("  ok manifest parse\n");
	test_manifest_malformed(&failures);
	printf("  ok malformed manifest lines\n");
	test_manifest_raw_lines(&failures);
	printf("  ok manifest embedded NUL and over-long line\n");
	test_manifest_collision_and_fs(&failures);
	printf("  ok manifest collision and file system read\n");
	test_scan_dev(&failures);
	printf("  ok DEV scan\n");
	test_scan_dev_skips(&failures);
	printf("  ok DEV scan skips undeclarable files, stops when full\n");
	test_create_errors(&failures);
	printf("  ok create errors\n");
	test_growth(&failures);
	printf("  ok growth on demand, failure injection, maximum\n");
	if(0 != failures)
	{
		printf("%d resource registry test check(s) FAILED\n", failures);
		return 1;
	}
	printf("All resource registry tests passed\n");
	return 0;
}
