/**
 * @file    019_test_resource_loaders.c
 * @brief   Unit tests of the built-in library-backed loaders (PNG, OGG, SPIR-V, font).
 *
 * @details Plain C, synchronous manager, in-memory file system and counting
 *          allocator (resource_test_helpers.h). PNG fixtures are written in
 *          the test with libpng's write API into a memory buffer (RGBA, RGB,
 *          gray 8 / 1 bit, gray+alpha, palette + tRNS, 16 bit, Adam7);
 *          truncated / corrupt / non-PNG data and dimensions over the limit
 *          (also an IHDR patched to 100000 x 1 with a recomputed CRC) must
 *          fail with RESOURCE_DECODE_EXCEPTION without leaking. OGG: the
 *          engine fixture res/audio/sounds (one .ogg, read with the reference
 *          posix file system, relative to argv[1], default ".") decodes to
 *          16-bit PCM; truncated / garbage streams and the byte limit fail.
 *          Shader: placeholder module, byte-swapped module, bad magic, size
 *          not multiple of 4, too short. Font: a TrueType file (env
 *          ABYSSAL_TEST_FONT, then known paths; the font cases are skipped
 *          with a message when none exists) opens with FreeType, garbage and
 *          empty files fail. End to end through resource_register_builtin_loaders:
 *          requests by path, refcount, typed getters (NULL on mismatch),
 *          FAILED -> placeholder of the right type, cache ttl expiry
 *          destroying the payloads, allocator balance zero, no double free.
 *          Only the manager allocator is counted: libpng, vorbisfile and
 *          FreeType allocate their own state with malloc and free it before
 *          decode returns.
 *
 * @par Français
 *          Tests des loaders intégrés (PNG, OGG, SPIR-V, police) via le
 *          gestionnaire synchrone : décodage correct, conversions PNG,
 *          données corrompues -> RESOURCE_DECODE_EXCEPTION sans fuite,
 *          limites, placeholders, accesseurs typés, expiration du cache,
 *          bilan d'allocation nul. Seul l'allocateur du gestionnaire est
 *          compté (libpng / vorbisfile / FreeType utilisent leur malloc).
 *
 * @note    Abyssal Engine
 */

#include <limits.h>
#include <png.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vorbis/vorbisfile.h>

#include "api/engine.h"
#include "resources/fs/posix_file_system.h"
#include "resources/loader/builtin/resource_builtin_loaders.h"
#include "resources/loader/shader/spirv_module.h"
#include "resources/manager/resource_manager.h"
#include "resource_test_helpers.h"

_Static_assert(RES_SPIRV_MAGIC == ABYSSAL_SPIRV_MAGIC, "shader loader magic mirrors engine.h");
_Static_assert(RES_SPIRV_MIN_SIZE == ABYSSAL_SPIRV_MIN_SIZE, "shader loader minimum size mirrors engine.h");

/** Engine fixture used by the OGG cases (relative to the engine directory). */
#define OGG_FIXTURE "res/audio/sounds/WEAPSwrd_Epee (ID 0129)_LS.ogg"
/** Largest in-memory fixture kept by one test. */
#define FIXTURE_MAX 8

/* ------------------------------------------------------------------ */
/* Memory PNG writer (test only)                                       */
/* ------------------------------------------------------------------ */

typedef struct png_blob
{
	unsigned char* bytes;
	size_t size;
	size_t capacity;
	int failed;
} png_blob;

typedef struct png_spec
{
	uint32_t width;
	uint32_t height;
	int color_type;
	int bit_depth;
	int interlace;
	const unsigned char* rows;   /**< height rows of png_get_rowbytes bytes, packed. */
	size_t row_bytes;
	const png_color* palette;
	int palette_count;
	const unsigned char* trns;   /**< Palette alpha values (palette only). */
	int trns_count;
} png_spec;

static void blob_write(png_structp png, png_bytep data, size_t length)
{
	png_blob* blob = (png_blob*)png_get_io_ptr(png);
	if(blob->size + length > blob->capacity)
	{
		size_t capacity = (blob->capacity + length) * 2u;
		unsigned char* grown = (unsigned char*)realloc(blob->bytes, capacity);
		if(NULL == grown)
		{
			blob->failed = 1;
			png_error(png, "test writer out of memory");
		}
		blob->bytes = grown;
		blob->capacity = capacity;
	}
	memcpy(blob->bytes + blob->size, data, length);
	blob->size += length;
}

static void blob_flush(png_structp png)
{
	(void)png;
}

/** The setjmp of the writer; *blob is caller memory. */
static int png_write_run(png_structp png, png_infop info, const png_spec* spec, png_blob* blob)
{
	uint32_t y;
	int pass;
	int passes;
	if(setjmp(png_jmpbuf(png)))
	{
		return 0;
	}
	png_set_write_fn(png, blob, blob_write, blob_flush);
	png_set_IHDR(png, info, spec->width, spec->height, spec->bit_depth, spec->color_type,
		spec->interlace ? PNG_INTERLACE_ADAM7 : PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
	if(NULL != spec->palette)
	{
		png_set_PLTE(png, info, spec->palette, spec->palette_count);
	}
	if(NULL != spec->trns)
	{
		png_set_tRNS(png, info, spec->trns, spec->trns_count, NULL);
	}
	png_write_info(png, info);
	if(spec->bit_depth > 8)
	{
		png_set_swap(png); /* rows are given little-endian 16-bit by the test; PNG stores big-endian */
	}
	passes = png_set_interlace_handling(png);
	for(pass = 0; pass < passes; pass++)
	{
		for(y = 0; y < spec->height; y++)
		{
			png_write_row(png, spec->rows + (size_t)y * spec->row_bytes);
		}
	}
	png_write_end(png, NULL);
	return 1;
}

/** Encode spec into blob (malloc'd, free with free). 1 on success. */
static int png_build(const png_spec* spec, png_blob* blob)
{
	png_structp png;
	png_infop info;
	int ok;
	memset(blob, 0, sizeof(*blob));
	png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
	if(NULL == png)
	{
		return 0;
	}
	info = png_create_info_struct(png);
	if(NULL == info)
	{
		png_destroy_write_struct(&png, NULL);
		return 0;
	}
	ok = png_write_run(png, info, spec, blob);
	png_destroy_write_struct(&png, &info);
	if(!ok || blob->failed)
	{
		free(blob->bytes);
		memset(blob, 0, sizeof(*blob));
		return 0;
	}
	return 1;
}

/** Plain CRC-32 (PNG chunk CRC), used to patch an IHDR. */
static uint32_t test_crc32(const unsigned char* data, size_t length)
{
	uint32_t crc = 0xFFFFFFFFu;
	size_t i;
	int bit;
	for(i = 0; i < length; i++)
	{
		crc ^= data[i];
		for(bit = 0; bit < 8; bit++)
		{
			crc = (crc & 1u) ? (crc >> 1) ^ 0xEDB88320u : crc >> 1;
		}
	}
	return crc ^ 0xFFFFFFFFu;
}

static void put_be32(unsigned char* out, uint32_t value)
{
	out[0] = (unsigned char)(value >> 24);
	out[1] = (unsigned char)(value >> 16);
	out[2] = (unsigned char)(value >> 8);
	out[3] = (unsigned char)value;
}

/* ------------------------------------------------------------------ */
/* Fixture                                                             */
/* ------------------------------------------------------------------ */

typedef struct loader_fixture
{
	mem_fs files;
	test_alloc alloc;
	test_log log;
	resource_loader_limits limits;
	resource_manager_config config;
	resource_manager* rm;
} loader_fixture;

/** Open a manager with every built-in loader; limits NULL = defaults (copied into the fixture). */
static int fixture_open_limits(loader_fixture* f, const resource_loader_limits* limits)
{
	memset(f, 0, sizeof(*f));
	mem_fs_init(&f->files);
	test_alloc_init(&f->alloc);
	test_log_init(&f->log);
	if(NULL != limits)
	{
		f->limits = *limits;
	}
	resource_manager_config_init(&f->config);
	f->config.fs = mem_fs_vtable(&f->files);
	f->config.allocator = test_alloc_allocator(&f->alloc);
	f->config.log = test_log_sink;
	f->config.log_user = &f->log;
	f->config.max_resources = 64;
	f->config.cache_ttl_ns = 1000;
	if(RETURN_SUCCESS != resource_manager_init(&f->config, &f->rm))
	{
		return 0;
	}
	if(RETURN_SUCCESS != resource_register_builtin_loaders(f->rm, &f->limits))
	{
		return 0;
	}
	/* Slots and registry entries are created on demand (S8): one throw-away request of a missing
	 * file creates the first chunks, so the allocation counts of the tests see only the loaders. */
	resource_release(f->rm, resource_request(f->rm, RES_DATA, "warm-up.bin", RES_SYNC));
	test_log_init(&f->log);
	return 1;
}

static int fixture_open(loader_fixture* f, uint32_t image_max, size_t audio_max)
{
	resource_loader_limits limits;
	memset(&limits, 0, sizeof(limits));
	limits.image_max_dimension = image_max;
	limits.audio_max_bytes = audio_max;
	return fixture_open_limits(f, &limits);
}

static void fixture_close(loader_fixture* f, int* failures)
{
	resource_manager_shutdown(f->rm);
	f->rm = NULL;
	CHECK(0u == f->alloc.live && 0u == f->alloc.live_bytes, "allocator balance zero after shutdown");
	CHECK(0u == f->alloc.bad_frees, "no double / foreign free");
	CHECK(0u == f->files.outstanding, "every file buffer given back");
}

/** Request path with RES_SYNC; returns the handle and the error code (RETURN_SUCCESS when LOADED). */
static AbyssalReturnCode request_sync(loader_fixture* f, resource_type type, const char* path, resource_handle* out)
{
	AbyssalReturnInfo info;
	*out = resource_request(f->rm, type, path, RES_SYNC);
	if(RES_LOADED == resource_state_of(f->rm, *out))
	{
		return RETURN_SUCCESS;
	}
	memset(&info, 0, sizeof(info));
	resource_error(f->rm, *out, &info, NULL, 0);
	return (AbyssalReturnCode)info.code;
}

/**
 * Read a whole file with the reference posix fs. root may be "" (current
 * directory); path may contain directories, they are moved into the root
 * because the fs only accepts relative logical paths without '..' or ':'.
 */
static int read_fixture(const char* root, const char* path, void** data, size_t* size)
{
	posix_file_system disk;
	file_system fs;
	char dir[POSIX_FS_PATH_MAX];
	const char* name = strrchr(path, '/');
	if(NULL == name)
	{
		snprintf(dir, sizeof(dir), "%s", root);
		name = path;
	}
	else if('\0' == root[0])
	{
		snprintf(dir, sizeof(dir), "%.*s", (int)(name - path), path);
		name++;
	}
	else
	{
		snprintf(dir, sizeof(dir), "%s/%.*s", root, (int)(name - path), path);
		name++;
	}
	if(RETURN_SUCCESS != posix_file_system_init(&disk, dir))
	{
		return 0;
	}
	fs = posix_file_system_vtable(&disk);
	return RETURN_SUCCESS == fs.read_all(fs.user, name, data, size);
}

/* ------------------------------------------------------------------ */
/* PNG                                                                 */
/* ------------------------------------------------------------------ */

static const unsigned char* pixel_at(const resource_image* image, uint32_t x, uint32_t y)
{
	return image->pixels + ((size_t)y * image->width + x) * 4u;
}

static int pixel_is(const resource_image* image, uint32_t x, uint32_t y, int r, int g, int b, int a)
{
	const unsigned char* p = pixel_at(image, x, y);
	return p[0] == r && p[1] == g && p[2] == b && p[3] == a;
}

static void test_png_formats(int* failures)
{
	static const unsigned char rgba[2 * 2 * 4] =
	{
		255, 0, 0, 255,    0, 255, 0, 128,
		0, 0, 255, 0,      10, 20, 30, 40
	};
	static const unsigned char rgb[3 * 2 * 3] =
	{
		1, 2, 3,  4, 5, 6,  7, 8, 9,
		10, 11, 12,  13, 14, 15,  16, 17, 18
	};
	static const unsigned char gray[4 * 1] = {0, 85, 170, 255};
	static const unsigned char gray1[1] = {0xA0}; /* 8 pixels: 1 0 1 0 0 0 0 0 */
	static const unsigned char gray_alpha[2 * 2] = {100, 50, 200, 255};
	static const png_color palette[3] = {{255, 0, 0}, {0, 255, 0}, {0, 0, 255}};
	static const unsigned char palette_trns[3] = {255, 0, 77};
	static const unsigned char indexed[3] = {0, 1, 2};
	/* 16-bit RGBA, 1 pixel, little-endian words (the writer swaps): 0x12FF 0x3400 0xAB01 0xFFFF */
	static const unsigned char rgba16[8] = {0xFF, 0x12, 0x00, 0x34, 0x01, 0xAB, 0xFF, 0xFF};
	loader_fixture f;
	png_spec spec;
	png_blob blobs[FIXTURE_MAX];
	resource_handle h;
	const resource_image* image;
	int i;
	memset(blobs, 0, sizeof(blobs));
	CHECK(fixture_open(&f, 0, 0), "start");

	memset(&spec, 0, sizeof(spec));
	spec.width = 2; spec.height = 2; spec.color_type = PNG_COLOR_TYPE_RGBA; spec.bit_depth = 8;
	spec.rows = rgba; spec.row_bytes = 8;
	CHECK(png_build(&spec, &blobs[0]), "build rgba png");
	mem_fs_add(&f.files, "img/rgba.png", blobs[0].bytes, blobs[0].size);

	memset(&spec, 0, sizeof(spec));
	spec.width = 3; spec.height = 2; spec.color_type = PNG_COLOR_TYPE_RGB; spec.bit_depth = 8;
	spec.rows = rgb; spec.row_bytes = 9;
	CHECK(png_build(&spec, &blobs[1]), "build rgb png");
	mem_fs_add(&f.files, "img/rgb.png", blobs[1].bytes, blobs[1].size);

	memset(&spec, 0, sizeof(spec));
	spec.width = 4; spec.height = 1; spec.color_type = PNG_COLOR_TYPE_GRAY; spec.bit_depth = 8;
	spec.rows = gray; spec.row_bytes = 4;
	CHECK(png_build(&spec, &blobs[2]), "build gray png");
	mem_fs_add(&f.files, "img/gray.png", blobs[2].bytes, blobs[2].size);

	memset(&spec, 0, sizeof(spec));
	spec.width = 8; spec.height = 1; spec.color_type = PNG_COLOR_TYPE_GRAY; spec.bit_depth = 1;
	spec.rows = gray1; spec.row_bytes = 1;
	CHECK(png_build(&spec, &blobs[3]), "build 1-bit gray png");
	mem_fs_add(&f.files, "img/gray1.png", blobs[3].bytes, blobs[3].size);

	memset(&spec, 0, sizeof(spec));
	spec.width = 2; spec.height = 1; spec.color_type = PNG_COLOR_TYPE_GRAY_ALPHA; spec.bit_depth = 8;
	spec.rows = gray_alpha; spec.row_bytes = 4;
	CHECK(png_build(&spec, &blobs[4]), "build gray+alpha png");
	mem_fs_add(&f.files, "img/ga.png", blobs[4].bytes, blobs[4].size);

	memset(&spec, 0, sizeof(spec));
	spec.width = 3; spec.height = 1; spec.color_type = PNG_COLOR_TYPE_PALETTE; spec.bit_depth = 8;
	spec.rows = indexed; spec.row_bytes = 3;
	spec.palette = palette; spec.palette_count = 3; spec.trns = palette_trns; spec.trns_count = 3;
	CHECK(png_build(&spec, &blobs[5]), "build palette + tRNS png");
	mem_fs_add(&f.files, "img/palette.png", blobs[5].bytes, blobs[5].size);

	memset(&spec, 0, sizeof(spec));
	spec.width = 1; spec.height = 1; spec.color_type = PNG_COLOR_TYPE_RGBA; spec.bit_depth = 16;
	spec.rows = rgba16; spec.row_bytes = 8;
	CHECK(png_build(&spec, &blobs[6]), "build 16-bit png");
	mem_fs_add(&f.files, "img/rgba16.png", blobs[6].bytes, blobs[6].size);

	CHECK(RETURN_SUCCESS == request_sync(&f, RES_IMAGE, "img/rgba.png", &h), "rgba decode");
	image = resource_get_image(f.rm, h);
	CHECK(NULL != image && 2u == image->width && 2u == image->height && 4u == image->channels && 16u == image->size
		&& 0 == image->is_placeholder, "rgba dimensions");
	CHECK(NULL != image && 0 == memcmp(image->pixels, rgba, sizeof(rgba)), "rgba pixels exact");

	CHECK(RETURN_SUCCESS == request_sync(&f, RES_IMAGE, "img/rgb.png", &h), "rgb decode");
	image = resource_get_image(f.rm, h);
	CHECK(NULL != image && 3u == image->width && 2u == image->height && pixel_is(image, 0, 0, 1, 2, 3, 255)
		&& pixel_is(image, 2, 1, 16, 17, 18, 255), "rgb -> rgba, opaque alpha added");

	CHECK(RETURN_SUCCESS == request_sync(&f, RES_IMAGE, "img/gray.png", &h), "gray decode");
	image = resource_get_image(f.rm, h);
	CHECK(NULL != image && pixel_is(image, 1, 0, 85, 85, 85, 255) && pixel_is(image, 3, 0, 255, 255, 255, 255),
		"gray -> rgb replicated, opaque");

	CHECK(RETURN_SUCCESS == request_sync(&f, RES_IMAGE, "img/gray1.png", &h), "1-bit gray decode");
	image = resource_get_image(f.rm, h);
	CHECK(NULL != image && 8u == image->width && pixel_is(image, 0, 0, 255, 255, 255, 255)
		&& pixel_is(image, 1, 0, 0, 0, 0, 255) && pixel_is(image, 2, 0, 255, 255, 255, 255), "1-bit gray expanded to 8");

	CHECK(RETURN_SUCCESS == request_sync(&f, RES_IMAGE, "img/ga.png", &h), "gray+alpha decode");
	image = resource_get_image(f.rm, h);
	CHECK(NULL != image && pixel_is(image, 0, 0, 100, 100, 100, 50) && pixel_is(image, 1, 0, 200, 200, 200, 255),
		"gray+alpha -> rgba");

	CHECK(RETURN_SUCCESS == request_sync(&f, RES_IMAGE, "img/palette.png", &h), "palette decode");
	image = resource_get_image(f.rm, h);
	CHECK(NULL != image && pixel_is(image, 0, 0, 255, 0, 0, 255) && pixel_is(image, 1, 0, 0, 255, 0, 0)
		&& pixel_is(image, 2, 0, 0, 0, 255, 77), "palette -> rgb, tRNS -> alpha");

	CHECK(RETURN_SUCCESS == request_sync(&f, RES_IMAGE, "img/rgba16.png", &h), "16-bit decode");
	image = resource_get_image(f.rm, h);
	CHECK(NULL != image && pixel_is(image, 0, 0, 0x12, 0x34, 0xAB, 0xFF), "16-bit stripped to the high byte");
	CHECK(NULL == resource_get_audio(f.rm, h) && NULL == resource_get_shader(f.rm, h) && NULL == resource_get_font(f.rm, h)
		&& NULL == resource_get_text(f.rm, h), "typed getters: NULL on type mismatch");

	fixture_close(&f, failures);
	for(i = 0; i < FIXTURE_MAX; i++)
	{
		free(blobs[i].bytes);
	}
}

static void test_png_interlaced(int* failures)
{
	unsigned char rows[9 * 9 * 4];
	loader_fixture f;
	png_spec spec;
	png_blob plain;
	png_blob adam7;
	resource_handle a;
	resource_handle b;
	const resource_image* ia;
	const resource_image* ib;
	size_t i;
	for(i = 0; i < sizeof(rows); i++)
	{
		rows[i] = (unsigned char)(i * 7u + 3u);
	}
	memset(&spec, 0, sizeof(spec));
	spec.width = 9; spec.height = 9; spec.color_type = PNG_COLOR_TYPE_RGBA; spec.bit_depth = 8;
	spec.rows = rows; spec.row_bytes = 36;
	CHECK(png_build(&spec, &plain), "build plain 9x9");
	spec.interlace = 1;
	CHECK(png_build(&spec, &adam7), "build adam7 9x9");
	CHECK(fixture_open(&f, 0, 0), "start");
	mem_fs_add(&f.files, "plain.png", plain.bytes, plain.size);
	mem_fs_add(&f.files, "adam7.png", adam7.bytes, adam7.size);
	CHECK(RETURN_SUCCESS == request_sync(&f, RES_IMAGE, "plain.png", &a)
		&& RETURN_SUCCESS == request_sync(&f, RES_IMAGE, "adam7.png", &b), "decode plain and interlaced");
	ia = resource_get_image(f.rm, a);
	ib = resource_get_image(f.rm, b);
	CHECK(NULL != ia && NULL != ib && ia->size == ib->size && 0 == memcmp(ia->pixels, rows, sizeof(rows))
		&& 0 == memcmp(ib->pixels, rows, sizeof(rows)), "Adam7 image equals the non-interlaced one");
	fixture_close(&f, failures);
	free(plain.bytes);
	free(adam7.bytes);
}

static void test_png_errors(int* failures)
{
	static const unsigned char not_png[16] = "not a png file!";
	unsigned char rows[17 * 4];
	unsigned char* huge;
	unsigned char* corrupt;
	unsigned char no_idat[45];
	loader_fixture f;
	png_spec spec;
	png_blob good;
	png_blob wide;
	resource_handle h;
	size_t live_before;
	size_t allocs_before;
	const resource_image* image;
	memset(rows, 0x5A, sizeof(rows));
	memset(&spec, 0, sizeof(spec));
	spec.width = 4; spec.height = 4; spec.color_type = PNG_COLOR_TYPE_RGBA; spec.bit_depth = 8;
	spec.rows = rows; spec.row_bytes = 16;
	CHECK(png_build(&spec, &good), "build 4x4");
	spec.width = 17; spec.height = 1; spec.row_bytes = 68;
	CHECK(png_build(&spec, &wide), "build 17x1");
	/* IHDR patched to 100000 x 1 with a valid CRC: only the dimension check can refuse it */
	huge = (unsigned char*)malloc(good.size);
	corrupt = (unsigned char*)malloc(good.size);
	CHECK(NULL != huge && NULL != corrupt, "fixture memory");
	if(NULL == huge || NULL == corrupt)
	{
		free(huge);
		free(corrupt);
		free(good.bytes);
		free(wide.bytes);
		return;
	}
	/* signature + IHDR + IEND, no IDAT */
	memcpy(no_idat, good.bytes, 33u);
	memcpy(no_idat + 33, good.bytes + good.size - 12u, 12u);
	memcpy(huge, good.bytes, good.size);
	put_be32(huge + 16, 100000u);
	put_be32(huge + 29, test_crc32(huge + 12, 17));
	/* data corrupted after the header: IDAT CRC / zlib error, raised after the output is allocated */
	memcpy(corrupt, good.bytes, good.size);
	corrupt[good.size - 20] ^= 0xFFu;
	corrupt[good.size - 21] ^= 0xFFu;

	CHECK(fixture_open(&f, 16, 0), "start with image_max_dimension 16");
	mem_fs_add(&f.files, "truncated.png", good.bytes, good.size - 16u); /* IDAT CRC + IEND cut: fails after the header */
	mem_fs_add(&f.files, "half.png", good.bytes, good.size / 2u);
	mem_fs_add(&f.files, "signature_only.png", good.bytes, 8u);
	mem_fs_add(&f.files, "corrupt.png", corrupt, good.size);
	mem_fs_add(&f.files, "not.png", not_png, sizeof(not_png));
	mem_fs_add(&f.files, "wide.png", wide.bytes, wide.size);
	mem_fs_add(&f.files, "huge.png", huge, good.size);
	mem_fs_add(&f.files, "ok.png", good.bytes, good.size);
	mem_fs_add(&f.files, "no_idat.png", no_idat, sizeof(no_idat));
	live_before = f.alloc.live;
	allocs_before = f.alloc.allocs;
	CHECK(RESOURCE_DECODE_EXCEPTION == request_sync(&f, RES_IMAGE, "truncated.png", &h), "truncated PNG -> decode error");
	CHECK(f.alloc.allocs == allocs_before + 1u && f.alloc.live == live_before,
		"truncated PNG: output allocated after the header, freed after the libpng longjmp");
	CHECK(RES_FAILED == resource_state_of(f.rm, h), "truncated PNG FAILED");
	image = resource_get_image(f.rm, h);
	CHECK(NULL != image && 1 == image->is_placeholder && 8u == image->width && 8u == image->height
		&& pixel_is(image, 0, 0, 255, 0, 255, 255) && pixel_is(image, 1, 0, 0, 0, 0, 255) && pixel_is(image, 1, 1, 255, 0, 255, 255),
		"FAILED image -> 8x8 magenta / black checkerboard placeholder");
	CHECK(RESOURCE_DECODE_EXCEPTION == request_sync(&f, RES_IMAGE, "half.png", &h), "half PNG -> decode error");
	CHECK(RESOURCE_DECODE_EXCEPTION == request_sync(&f, RES_IMAGE, "signature_only.png", &h), "signature only -> decode error");
	allocs_before = f.alloc.allocs;
	CHECK(RESOURCE_DECODE_EXCEPTION == request_sync(&f, RES_IMAGE, "corrupt.png", &h), "corrupt IDAT -> decode error");
	CHECK(f.alloc.allocs == allocs_before + 1u && f.alloc.live == live_before, "corrupt PNG: output freed after the longjmp");
	allocs_before = f.alloc.allocs;
	CHECK(RESOURCE_DECODE_EXCEPTION == request_sync(&f, RES_IMAGE, "not.png", &h), "not a PNG -> decode error");
	CHECK(RESOURCE_DECODE_EXCEPTION == request_sync(&f, RES_IMAGE, "wide.png", &h), "17 px wide over the limit 16 -> decode error");
	CHECK(RESOURCE_DECODE_EXCEPTION == request_sync(&f, RES_IMAGE, "huge.png", &h), "IHDR 100000 x 1 -> decode error");
	CHECK(RESOURCE_DECODE_EXCEPTION == request_sync(&f, RES_IMAGE, "no_idat.png", &h), "IHDR + IEND without IDAT -> decode error");
	CHECK(allocs_before == f.alloc.allocs, "header errors (not png, over limit, huge IHDR, no IDAT) fail before any allocation");
	CHECK(live_before == f.alloc.live, "failed decodes leave no manager allocation (output freed after longjmp)");
	CHECK(0u == f.files.outstanding, "file buffers of failed decodes freed");
	CHECK(RETURN_SUCCESS == request_sync(&f, RES_IMAGE, "ok.png", &h) && NULL != resource_get_image(f.rm, h)
		&& 0 == resource_get_image(f.rm, h)->is_placeholder, "valid PNG still loads after the failures");
	fixture_close(&f, failures);
	free(huge);
	free(corrupt);
	free(good.bytes);
	free(wide.bytes);
}

/** Copy of src (size bytes) with the IHDR set to width x height and its CRC recomputed (malloc'd). */
static unsigned char* png_patch_ihdr(const png_blob* src, uint32_t width, uint32_t height)
{
	unsigned char* out = (unsigned char*)malloc(src->size);
	if(NULL == out)
	{
		return NULL;
	}
	memcpy(out, src->bytes, src->size);
	put_be32(out + 16, width);
	put_be32(out + 20, height);
	put_be32(out + 29, test_crc32(out + 12, 17));
	return out;
}

static void test_png_byte_budget(int* failures)
{
	unsigned char rows[5 * 4 * 4];
	resource_loader_limits limits;
	loader_fixture f;
	png_spec spec;
	png_blob small;
	png_blob over;
	unsigned char* giant = NULL;
	resource_handle h;
	size_t allocs_before;
	size_t live_before;
	memset(rows, 0x33, sizeof(rows));
	memset(&spec, 0, sizeof(spec));
	spec.width = 4; spec.height = 4; spec.color_type = PNG_COLOR_TYPE_RGBA; spec.bit_depth = 8;
	spec.rows = rows; spec.row_bytes = 16;
	CHECK(png_build(&spec, &small), "build 4x4");
	spec.width = 5; spec.row_bytes = 20;
	CHECK(png_build(&spec, &over), "build 5x4");
	/* 16384 x 16384: within the default dimension limit, 1 GiB of RGBA8 > default 256 MiB budget */
	giant = png_patch_ihdr(&small, 16384u, 16384u);
	CHECK(NULL != giant, "fixture memory");

	CHECK(fixture_open_limits(&f, NULL), "start with default limits");
	if(NULL != giant)
	{
		mem_fs_add(&f.files, "giant.png", giant, small.size);
	}
	allocs_before = f.alloc.allocs;
	live_before = f.alloc.live;
	CHECK(RESOURCE_DECODE_EXCEPTION == request_sync(&f, RES_IMAGE, "giant.png", &h),
		"IHDR 16384 x 16384 (valid CRC) over the 256 MiB default budget -> decode error");
	CHECK(allocs_before == f.alloc.allocs && live_before == f.alloc.live, "over-budget header: zero allocation of ours");
	resource_release(f.rm, h);
	fixture_close(&f, failures);

	memset(&limits, 0, sizeof(limits));
	limits.image_max_bytes = 64u; /* exactly 4 x 4 x 4 */
	CHECK(fixture_open_limits(&f, &limits), "start with image_max_bytes 64");
	mem_fs_add(&f.files, "at_limit.png", small.bytes, small.size);
	mem_fs_add(&f.files, "over_limit.png", over.bytes, over.size);
	CHECK(RETURN_SUCCESS == request_sync(&f, RES_IMAGE, "at_limit.png", &h), "4 x 4 x 4 = 64 bytes exactly at the budget loads");
	resource_release(f.rm, h);
	allocs_before = f.alloc.allocs;
	CHECK(RESOURCE_DECODE_EXCEPTION == request_sync(&f, RES_IMAGE, "over_limit.png", &h), "5 x 4 x 4 = 80 bytes over the budget fails");
	CHECK(allocs_before == f.alloc.allocs, "over budget: no allocation");
	resource_release(f.rm, h);
	fixture_close(&f, failures);
	free(giant);
	free(small.bytes);
	free(over.bytes);
}

/* ------------------------------------------------------------------ */
/* OGG                                                                 */
/* ------------------------------------------------------------------ */

static void test_ogg(const char* root, int* failures, int* skipped)
{
	static const unsigned char garbage[64] = "OggS this is not a vorbis stream at all, just bytes........";
	void* ogg = NULL;
	size_t ogg_size = 0;
	loader_fixture f;
	resource_handle h;
	const resource_audio_pcm* pcm;
	size_t live_before;
	if(!read_fixture(root, OGG_FIXTURE, &ogg, &ogg_size))
	{
		printf("  SKIP ogg decode cases: fixture '%s/%s' not found\n", root, OGG_FIXTURE);
		(*skipped)++;
		return;
	}
	CHECK(fixture_open(&f, 0, 0), "start");
	mem_fs_add(&f.files, "snd/ok.ogg", ogg, ogg_size);
	mem_fs_add(&f.files, "snd/truncated.ogg", ogg, 64u);
	mem_fs_add(&f.files, "snd/garbage.ogg", garbage, sizeof(garbage));
	CHECK(RETURN_SUCCESS == request_sync(&f, RES_AUDIO, "snd/ok.ogg", &h), "ogg decode");
	pcm = resource_get_audio(f.rm, h);
	CHECK(NULL != pcm && (1u == pcm->channels || 2u == pcm->channels) && pcm->sample_rate >= 8000u
		&& pcm->sample_rate <= 192000u && pcm->frames > 0u && 0 == pcm->is_placeholder, "ogg channels, rate, frames");
	CHECK(NULL != pcm && pcm->size == pcm->frames * pcm->channels * sizeof(int16_t), "ogg size = frames * channels * 2");
	if(NULL != pcm)
	{
		uint64_t i;
		int nonzero = 0;
		for(i = 0; i < pcm->frames * pcm->channels && !nonzero; i++)
		{
			nonzero = (0 != pcm->samples[i]);
		}
		CHECK(nonzero, "ogg PCM is not silent");
		printf("    ogg fixture: %u ch, %u Hz, %llu frames\n", (unsigned)pcm->channels, (unsigned)pcm->sample_rate,
			(unsigned long long)pcm->frames);
	}
	CHECK(NULL == resource_get_image(f.rm, h), "audio is not an image");
	live_before = f.alloc.live;
	CHECK(RESOURCE_DECODE_EXCEPTION == request_sync(&f, RES_AUDIO, "snd/truncated.ogg", &h), "truncated ogg -> decode error");
	CHECK(RESOURCE_DECODE_EXCEPTION == request_sync(&f, RES_AUDIO, "snd/garbage.ogg", &h), "garbage ogg -> decode error");
	pcm = resource_get_audio(f.rm, h);
	CHECK(NULL != pcm && 1 == pcm->is_placeholder && 1u == pcm->channels && 44100u == pcm->sample_rate && 1u == pcm->frames
		&& 2u == pcm->size && 0 == pcm->samples[0], "FAILED audio -> one frame of silence, mono 44100 Hz");
	CHECK(live_before == f.alloc.live, "failed ogg decodes leave no manager allocation");
	fixture_close(&f, failures);

	CHECK(fixture_open(&f, 0, 1000u), "start with audio_max_bytes 1000");
	mem_fs_add(&f.files, "snd/ok.ogg", ogg, ogg_size);
	CHECK(RESOURCE_DECODE_EXCEPTION == request_sync(&f, RES_AUDIO, "snd/ok.ogg", &h), "decoded size over the limit -> decode error");
	fixture_close(&f, failures);
	free(ogg);
}

/* ------------------------------------------------------------------ */
/* OGG hardening: forged pages built from the real fixture             */
/* ------------------------------------------------------------------ */

/** Ogg page CRC (polynomial 0x04C11DB7, not reflected, init 0). */
static uint32_t ogg_crc(const unsigned char* data, size_t length)
{
	uint32_t crc = 0;
	size_t i;
	int bit;
	for(i = 0; i < length; i++)
	{
		crc ^= (uint32_t)data[i] << 24;
		for(bit = 0; bit < 8; bit++)
		{
			crc = (crc & 0x80000000u) ? (crc << 1) ^ 0x04C11DB7u : crc << 1;
		}
	}
	return crc;
}

/** Size of the Ogg page at data (left bytes available), 0 if it is not a whole page. */
static size_t ogg_page_size(const unsigned char* data, size_t left)
{
	size_t segments;
	size_t body = 0;
	size_t i;
	if(left < 27u || 0 != memcmp(data, "OggS", 4))
	{
		return 0;
	}
	segments = data[26];
	if(left < 27u + segments)
	{
		return 0;
	}
	for(i = 0; i < segments; i++)
	{
		body += data[27 + i];
	}
	return (27u + segments + body <= left) ? 27u + segments + body : 0u;
}

static void ogg_page_fix_crc(unsigned char* page, size_t size)
{
	uint32_t crc;
	memset(page + 22, 0, 4);
	crc = ogg_crc(page, size);
	page[22] = (unsigned char)crc;
	page[23] = (unsigned char)(crc >> 8);
	page[24] = (unsigned char)(crc >> 16);
	page[25] = (unsigned char)(crc >> 24);
}

/** Offset of the last page of a single-link stream (size bytes), or size if none. */
static size_t ogg_last_page(const unsigned char* data, size_t size)
{
	size_t offset = 0;
	size_t last = size;
	while(offset < size)
	{
		size_t page = ogg_page_size(data + offset, size - offset);
		if(0u == page)
		{
			break;
		}
		last = offset;
		offset += page;
	}
	return last;
}

/** Set the granule position of the last page (claimed length) and fix its CRC. */
static int ogg_forge_granule(unsigned char* data, size_t size, uint64_t granule)
{
	size_t last = ogg_last_page(data, size);
	int i;
	if(last >= size)
	{
		return 0;
	}
	for(i = 0; i < 8; i++)
	{
		data[last + 6u + (size_t)i] = (unsigned char)(granule >> (8 * i));
	}
	ogg_page_fix_crc(data + last, ogg_page_size(data + last, size - last));
	return 1;
}

/** XOR the serial number of every page with mask (new logical stream), CRCs fixed. */
static void ogg_change_serial(unsigned char* data, size_t size, unsigned char mask)
{
	size_t offset = 0;
	while(offset < size)
	{
		size_t page = ogg_page_size(data + offset, size - offset);
		if(0u == page)
		{
			break;
		}
		data[offset + 14u] ^= mask;
		ogg_page_fix_crc(data + offset, page);
		offset += page;
	}
}

/**
 * Patch the identification header of the first page (packet at offset 27 +
 * segments: 0x01 "vorbis", version, channels, rate LE) and fix the CRC.
 * channels / rate 0 = unchanged.
 */
static int ogg_patch_ident(unsigned char* data, size_t size, unsigned char channels, uint32_t rate)
{
	size_t page = ogg_page_size(data, size);
	size_t packet;
	if(0u == page)
	{
		return 0;
	}
	packet = 27u + data[26];
	if(packet + 16u > page || 0x01 != data[packet] || 0 != memcmp(data + packet + 1u, "vorbis", 6))
	{
		return 0;
	}
	if(0u != channels)
	{
		data[packet + 11u] = channels;
	}
	if(0u != rate)
	{
		data[packet + 12u] = (unsigned char)rate;
		data[packet + 13u] = (unsigned char)(rate >> 8);
		data[packet + 14u] = (unsigned char)(rate >> 16);
		data[packet + 15u] = (unsigned char)(rate >> 24);
	}
	ogg_page_fix_crc(data, page);
	return 1;
}

/** Memory cursor for a direct vorbisfile probe (proves what the forged header says). */
typedef struct ogg_probe
{
	const unsigned char* bytes;
	size_t size;
	size_t offset;
} ogg_probe;

static size_t ogg_probe_read(void* out, size_t size, size_t count, void* user)
{
	ogg_probe* probe = (ogg_probe*)user;
	size_t items = (0u == size) ? 0u : (probe->size - probe->offset) / size;
	if(items > count)
	{
		items = count;
	}
	memcpy(out, probe->bytes + probe->offset, items * size);
	probe->offset += items * size;
	return items;
}

static int ogg_probe_seek(void* user, ogg_int64_t offset, int whence)
{
	ogg_probe* probe = (ogg_probe*)user;
	ogg_int64_t base = (SEEK_SET == whence) ? 0 : (SEEK_CUR == whence) ? (ogg_int64_t)probe->offset : (ogg_int64_t)probe->size;
	if(base + offset < 0 || (uint64_t)(base + offset) > probe->size)
	{
		return -1;
	}
	probe->offset = (size_t)(base + offset);
	return 0;
}

static long ogg_probe_tell(void* user)
{
	return (long)((ogg_probe*)user)->offset;
}

/** Channel count vorbisfile reads from bytes, -1 if it cannot open them. */
static int ogg_probe_channels(const unsigned char* bytes, size_t size)
{
	ogg_probe probe;
	OggVorbis_File file;
	ov_callbacks callbacks;
	int channels = -1;
	probe.bytes = bytes;
	probe.size = size;
	probe.offset = 0;
	callbacks.read_func = ogg_probe_read;
	callbacks.seek_func = ogg_probe_seek;
	callbacks.close_func = NULL;
	callbacks.tell_func = ogg_probe_tell;
	if(0 == ov_open_callbacks(&probe, &file, NULL, 0, callbacks))
	{
		channels = (NULL != ov_info(&file, -1)) ? ov_info(&file, -1)->channels : -1;
		ov_clear(&file);
	}
	return channels;
}

/** Decode path with limits; fills *pcm_copy (malloc'd) and the largest allocation of ours. */
static AbyssalReturnCode ogg_decode_with(const void* bytes, size_t size, const resource_loader_limits* limits,
	int* failures, resource_audio_pcm* info, int16_t** samples, size_t* largest)
{
	loader_fixture f;
	resource_handle h;
	AbyssalReturnCode code;
	const resource_audio_pcm* pcm;
	*samples = NULL;
	memset(info, 0, sizeof(*info));
	CHECK(fixture_open_limits(&f, limits), "start");
	mem_fs_add(&f.files, "snd/x.ogg", bytes, size);
	f.alloc.largest = 0;
	code = request_sync(&f, RES_AUDIO, "snd/x.ogg", &h);
	*largest = f.alloc.largest;
	pcm = resource_get_audio(f.rm, h);
	if(RETURN_SUCCESS == code && NULL != pcm)
	{
		*info = *pcm;
		*samples = (int16_t*)malloc(pcm->size);
		if(NULL != *samples)
		{
			memcpy(*samples, pcm->samples, pcm->size);
		}
	}
	resource_release(f.rm, h);
	fixture_close(&f, failures);
	return code;
}

static void test_ogg_hardening(const char* root, int* failures, int* skipped)
{
	void* ogg = NULL;
	size_t size = 0;
	unsigned char* forged = NULL;
	unsigned char* chain = NULL;
	resource_loader_limits limits;
	resource_audio_pcm ref;
	resource_audio_pcm got;
	int16_t* ref_samples = NULL;
	int16_t* samples = NULL;
	size_t largest = 0;
	size_t cap;
	if(!read_fixture(root, OGG_FIXTURE, &ogg, &size))
	{
		printf("  SKIP ogg hardening cases: fixture '%s/%s' not found\n", root, OGG_FIXTURE);
		(*skipped)++;
		return;
	}
	cap = size * 64u;
	forged = (unsigned char*)malloc(size);
	chain = (unsigned char*)malloc(size * 2u);
	CHECK(NULL != forged && NULL != chain, "fixture memory");
	if(NULL == forged || NULL == chain)
	{
		free(forged);
		free(chain);
		free(ogg);
		return;
	}

	/* reference decode with the default limits */
	CHECK(RETURN_SUCCESS == ogg_decode_with(ogg, size, NULL, failures, &ref, &ref_samples, &largest) && NULL != ref_samples,
		"reference decode");
	CHECK(largest <= sizeof(resource_audio_pcm) + ref.size, "exact length hint: one reservation of the PCM size");

	/* forged granule: a 33 KB file claiming 50 000 000 frames (100 MB, under the 256 MiB limit) */
	memcpy(forged, ogg, size);
	CHECK(ogg_forge_granule(forged, size, 50000000u), "forge last-page granule");
	CHECK(RETURN_SUCCESS == ogg_decode_with(forged, size, NULL, failures, &got, &samples, &largest),
		"forged length hint still decodes");
	CHECK(largest <= sizeof(resource_audio_pcm) + cap, "forged hint: first reservation capped to 64 x input size");
	printf("    forged granule: largest allocation %llu bytes (cap %llu), %llu frames (real %llu)\n",
		(unsigned long long)largest, (unsigned long long)(sizeof(resource_audio_pcm) + cap),
		(unsigned long long)got.frames, (unsigned long long)ref.frames);
	/* without the real end granule vorbisfile no longer trims the last packet's padding: a few more frames */
	CHECK(got.frames >= ref.frames && got.frames < ref.frames + 4096u && NULL != samples
		&& 0 == memcmp(samples, ref_samples, ref.size), "forged hint: the real samples are decoded (end not trimmed)");
	free(samples);
	samples = NULL;

	/* claim above the byte limit: refused before any PCM reservation */
	memset(&limits, 0, sizeof(limits));
	memcpy(forged, ogg, size);
	CHECK(ogg_forge_granule(forged, size, (uint64_t)1u << 40), "forge granule 2^40");
	CHECK(RESOURCE_DECODE_EXCEPTION == ogg_decode_with(forged, size, NULL, failures, &got, &samples, &largest),
		"claimed 2^40 frames > 256 MiB limit -> decode error");
	CHECK(largest < 4096u, "claim over the limit: no PCM reservation");

	/* audio_max_bytes = SIZE_MAX: no wrap, the cap still bounds the reservation */
	limits.audio_max_bytes = (size_t)-1;
	CHECK(RETURN_SUCCESS == ogg_decode_with(forged, size, &limits, failures, &got, &samples, &largest),
		"SIZE_MAX limit with a 2^40-frame claim decodes");
	CHECK(largest <= sizeof(resource_audio_pcm) + cap && got.frames >= ref.frames, "SIZE_MAX limit does not bypass the cap");
	free(samples);
	samples = NULL;

	/* growth path: first reservation of 2 bytes, then doubling */
	memset(&limits, 0, sizeof(limits));
	limits.audio_reserve_bytes = 2u;
	CHECK(RETURN_SUCCESS == ogg_decode_with(ogg, size, &limits, failures, &got, &samples, &largest),
		"decode with a 2-byte first reservation");
	CHECK(got.frames == ref.frames && NULL != samples && 0 == memcmp(samples, ref_samples, ref.size),
		"growth path: same samples as the one-shot decode");
	CHECK(largest >= sizeof(resource_audio_pcm) + ref.size && largest < sizeof(resource_audio_pcm) + 2u * ref.size,
		"growth path: buffer grew by doubling to at least the PCM size");
	free(samples);
	samples = NULL;

	/* exactly at the limit / one frame under */
	memset(&limits, 0, sizeof(limits));
	limits.audio_max_bytes = ref.size;
	CHECK(RETURN_SUCCESS == ogg_decode_with(ogg, size, &limits, failures, &got, &samples, &largest),
		"audio_max_bytes == PCM size: decodes");
	free(samples);
	samples = NULL;
	limits.audio_max_bytes = ref.size - 2u;
	CHECK(RESOURCE_DECODE_EXCEPTION == ogg_decode_with(ogg, size, &limits, failures, &got, &samples, &largest),
		"audio_max_bytes one frame under: decode error");
	/*
	 * Not testable through vorbisfile: the growth path hitting audio_max_bytes.
	 * vorbisfile trims a stream at its claimed end granule, so the decoded
	 * size never exceeds the claim, and a claim above the limit is refused
	 * first. The check in ogg_pcm_reserve stays as defence in depth.
	 */

	/* 3 channels: vorbisfile accepts the patched header, the loader refuses it */
	memcpy(forged, ogg, size);
	CHECK(ogg_patch_ident(forged, size, 3u, 0u), "patch identification header to 3 channels");
	CHECK(3 == ogg_probe_channels(forged, size), "vorbisfile opens the patched stream with 3 channels");
	CHECK(RESOURCE_DECODE_EXCEPTION == ogg_decode_with(forged, size, NULL, failures, &got, &samples, &largest),
		"3 channels -> decode error");

	/* chained stream: the fixture twice, second link with another serial number */
	memcpy(chain, ogg, size);
	memcpy(chain + size, ogg, size);
	ogg_change_serial(chain + size, size, 0x5Au);
	CHECK(RETURN_SUCCESS == ogg_decode_with(chain, size * 2u, NULL, failures, &got, &samples, &largest),
		"two-link chained stream decodes");
	CHECK(got.frames == 2u * ref.frames && NULL != samples && 0 == memcmp(samples, ref_samples, ref.size)
		&& 0 == memcmp(samples + ref.frames * ref.channels, ref_samples, ref.size), "chained stream: both links in order");
	free(samples);
	samples = NULL;
	CHECK(ogg_patch_ident(chain + size, size, 0u, 22050u), "second link resampled to 22050 Hz");
	CHECK(RESOURCE_DECODE_EXCEPTION == ogg_decode_with(chain, size * 2u, NULL, failures, &got, &samples, &largest),
		"chained links with different rates -> decode error");
	free(samples);
	free(ref_samples);
	free(forged);
	free(chain);
	free(ogg);
}

/* ------------------------------------------------------------------ */
/* Shader                                                              */
/* ------------------------------------------------------------------ */

static void test_shader(int* failures)
{
	loader_fixture f;
	resource_handle missing;
	resource_handle h;
	const resource_shader* placeholder;
	const resource_shader* shader;
	unsigned char* module = NULL;
	unsigned char* swapped = NULL;
	unsigned char* bad = NULL;
	size_t size = 0;
	size_t i;
	CHECK(SPIRV_MODULE_INVALID == spirv_module_check(NULL, 20), "check NULL");
	CHECK(fixture_open(&f, 0, 0), "start");
	missing = resource_request(f.rm, RES_SHADER, "sh/missing.spv", RES_SYNC);
	placeholder = resource_get_shader(f.rm, missing);
	CHECK(RES_FAILED == resource_state_of(f.rm, missing) && NULL != placeholder && 1 == placeholder->is_placeholder,
		"missing shader -> placeholder module");
	CHECK(NULL != placeholder && SPIRV_MODULE_NATIVE == spirv_module_check(placeholder->words, placeholder->size_bytes)
		&& placeholder->size_bytes == placeholder->word_count * 4u && RES_SPIRV_MAGIC == placeholder->words[0]
		&& 0x07230203u == placeholder->words[0], "placeholder passes the SPIR-V check (magic, size)");
	if(NULL != placeholder)
	{
		size = placeholder->size_bytes;
		module = (unsigned char*)malloc(size);
		swapped = (unsigned char*)malloc(size);
		bad = (unsigned char*)malloc(size);
	}
	CHECK(NULL != module && NULL != swapped && NULL != bad, "fixture memory");
	if(NULL != module && NULL != swapped && NULL != bad)
	{
		memcpy(module, placeholder->words, size);
		for(i = 0; i < size; i += 4u)
		{
			swapped[i] = module[i + 3u];
			swapped[i + 1u] = module[i + 2u];
			swapped[i + 2u] = module[i + 1u];
			swapped[i + 3u] = module[i];
		}
		memcpy(bad, module, size);
		bad[0] ^= 0x01u;
		mem_fs_add(&f.files, "sh/ok.spv", module, size);
		mem_fs_add(&f.files, "sh/swapped.spv", swapped, size);
		mem_fs_add(&f.files, "sh/bad_magic.spv", bad, size);
		mem_fs_add(&f.files, "sh/odd_size.spv", module, 22u);
		mem_fs_add(&f.files, "sh/short.spv", module, 16u);
		CHECK(SPIRV_MODULE_SWAPPED == spirv_module_check(swapped, size), "byte-swapped module detected");
		CHECK(RETURN_SUCCESS == request_sync(&f, RES_SHADER, "sh/ok.spv", &h), "valid module loads");
		shader = resource_get_shader(f.rm, h);
		CHECK(NULL != shader && 0 == shader->is_placeholder && size == shader->size_bytes
			&& 0 == memcmp(shader->words, module, size) && 0u == ((uintptr_t)shader->words % sizeof(uint32_t)),
			"module words copied, aligned");
		CHECK(RETURN_SUCCESS == request_sync(&f, RES_SHADER, "sh/swapped.spv", &h), "byte-swapped module loads");
		shader = resource_get_shader(f.rm, h);
		CHECK(NULL != shader && 0 == memcmp(shader->words, module, size), "byte-swapped module returned in host order");
		CHECK(RESOURCE_DECODE_EXCEPTION == request_sync(&f, RES_SHADER, "sh/bad_magic.spv", &h), "bad magic -> decode error");
		CHECK(RESOURCE_DECODE_EXCEPTION == request_sync(&f, RES_SHADER, "sh/odd_size.spv", &h), "size not multiple of 4 -> decode error");
		CHECK(RESOURCE_DECODE_EXCEPTION == request_sync(&f, RES_SHADER, "sh/short.spv", &h), "16 bytes (< 20) -> decode error");
		CHECK(NULL != resource_get_shader(f.rm, h) && 1 == resource_get_shader(f.rm, h)->is_placeholder,
			"FAILED shader -> placeholder");
	}
	fixture_close(&f, failures);
	free(module);
	free(swapped);
	free(bad);
}

/* ------------------------------------------------------------------ */
/* Font                                                                */
/* ------------------------------------------------------------------ */

/** First readable font among ABYSSAL_TEST_FONT and known locations. */
static int find_font(const char* root, void** data, size_t* size, char* used, size_t used_size)
{
	static const char* const candidates[] =
	{
		"../../libs/vulkan_utils/res/fonts/BD_Cartoon_Shout.ttf",
		"C:/Windows/Fonts/arial.ttf",
		"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
	};
	const char* env = getenv("ABYSSAL_TEST_FONT");
	char path[POSIX_FS_PATH_MAX];
	size_t i;
	if(NULL != env && read_fixture("", env, data, size))
	{
		snprintf(used, used_size, "%s", env);
		return 1;
	}
	for(i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++)
	{
		const char* candidate = candidates[i];
		if('.' == candidate[0])
		{
			snprintf(path, sizeof(path), "%s/%s", root, candidate);
			candidate = path;
		}
		if(read_fixture("", candidate, data, size))
		{
			snprintf(used, used_size, "%s", candidate);
			return 1;
		}
	}
	return 0;
}

static void test_font(const char* root, int* failures, int* skipped)
{
	static const unsigned char garbage[32] = "\0\1\0\0garbage that is not a font";
	void* ttf = NULL;
	size_t ttf_size = 0;
	char used[POSIX_FS_PATH_MAX];
	loader_fixture f;
	resource_handle h;
	resource_handle again;
	const resource_font* font;
	uint32_t warnings_before;
	resource_loader_limits limits;
	size_t allocs_before;
	CHECK(fixture_open(&f, 0, 0), "start");
	mem_fs_add(&f.files, "fonts/garbage.ttf", garbage, sizeof(garbage));
	mem_fs_add(&f.files, "fonts/empty.ttf", garbage, 0u);
	CHECK(RESOURCE_DECODE_EXCEPTION == request_sync(&f, RES_FONT, "fonts/garbage.ttf", &h), "garbage font -> decode error");
	font = resource_get_font(f.rm, h);
	CHECK(NULL != font && 1 == font->is_placeholder && 0u == font->size && 0u == font->num_glyphs,
		"FAILED font -> zero-length placeholder flagged");
	resource_release(f.rm, h);
	CHECK(EMPTY_DATAS_EXCEPTION == request_sync(&f, RES_FONT, "fonts/empty.ttf", &h), "empty font -> EMPTY_DATAS_EXCEPTION");
	resource_release(f.rm, h);
	{
		resource_stats stats;
		resource_manager_stats(f.rm, &stats);
		CHECK(0u == stats.failed && 0u == stats.references, "FAILED font entries released (nothing left referenced)");
	}
	warnings_before = f.log.counts[RES_LOG_WARNING];
	if(!find_font(root, &ttf, &ttf_size, used, sizeof(used)))
	{
		printf("  SKIP valid font case: no TrueType file found (set ABYSSAL_TEST_FONT)\n");
		(*skipped)++;
		fixture_close(&f, failures);
		CHECK(warnings_before == f.log.counts[RES_LOG_WARNING], "skip path: shutdown reports no leaked entry");
		return;
	}
	mem_fs_add(&f.files, "fonts/ui.ttf", ttf, ttf_size);
	mem_fs_add(&f.files, "fonts/head.ttf", ttf, 1024u);
	mem_fs_add(&f.files, "fonts/half.ttf", ttf, ttf_size / 2u);
	CHECK(RESOURCE_DECODE_EXCEPTION == request_sync(&f, RES_FONT, "fonts/head.ttf", &again), "real TTF cut to 1 KB -> decode error");
	resource_release(f.rm, again);
	CHECK(RESOURCE_DECODE_EXCEPTION == request_sync(&f, RES_FONT, "fonts/half.ttf", &again), "real TTF cut in half -> decode error");
	resource_release(f.rm, again);
	h = resource_request(f.rm, RES_FONT, "fonts/ui.ttf", 0);
	again = resource_request(f.rm, RES_FONT, "fonts/ui.ttf", 0);
	resource_manager_update(f.rm, 0);
	font = resource_get_font(f.rm, h);
	CHECK(resource_handle_equal(h, again) && 2u == resource_refcount(f.rm, h) && RES_LOADED == resource_state_of(f.rm, h),
		"font loaded once, refcount 2");
	CHECK(NULL != font && 0 == font->is_placeholder && ttf_size == font->size && 0 == memcmp(font->bytes, ttf, ttf_size),
		"font payload keeps the file bytes");
	CHECK(NULL != font && font->num_faces >= 1u && font->num_glyphs > 0u && '\0' != font->family_name[0],
		"FreeType metadata filled");
	CHECK(NULL != font && (!font->is_scalable || font->units_per_em > 0u), "scalable face has units per EM");
	if(NULL != font)
	{
		printf("    font '%s': family '%s', style '%s', %u glyphs, %u units/EM, scalable %d\n", used, font->family_name,
			font->style_name, (unsigned)font->num_glyphs, (unsigned)font->units_per_em, font->is_scalable);
	}
	resource_release(f.rm, again);
	resource_release(f.rm, h);
	CHECK(1u == resource_unload_unused(f.rm), "font unloaded from the cache");
	fixture_close(&f, failures);

	/* font_max_bytes: exactly the file size loads, one byte less fails before FreeType */
	memset(&limits, 0, sizeof(limits));
	limits.font_max_bytes = ttf_size;
	CHECK(fixture_open_limits(&f, &limits), "start with font_max_bytes = file size");
	mem_fs_add(&f.files, "fonts/ui.ttf", ttf, ttf_size);
	CHECK(RETURN_SUCCESS == request_sync(&f, RES_FONT, "fonts/ui.ttf", &h), "font exactly at font_max_bytes loads");
	resource_release(f.rm, h);
	fixture_close(&f, failures);
	limits.font_max_bytes = ttf_size - 1u;
	CHECK(fixture_open_limits(&f, &limits), "start with font_max_bytes = file size - 1");
	mem_fs_add(&f.files, "fonts/ui.ttf", ttf, ttf_size);
	allocs_before = f.alloc.allocs;
	CHECK(RESOURCE_DECODE_EXCEPTION == request_sync(&f, RES_FONT, "fonts/ui.ttf", &h), "font over font_max_bytes -> decode error");
	CHECK(allocs_before == f.alloc.allocs, "font over the limit: no allocation of ours");
	resource_release(f.rm, h);
	fixture_close(&f, failures);
	free(ttf);
}

/** Register the builtin loaders with limits that live only in this frame, then scribble over them. */
static AbyssalReturnCode register_with_temporary_limits(resource_manager* rm)
{
	resource_loader_limits limits;
	AbyssalReturnCode code;
	memset(&limits, 0, sizeof(limits));
	limits.image_max_bytes = 64u;
	code = resource_register_builtin_loaders(rm, &limits);
	memset(&limits, 0xFF, sizeof(limits)); /* the manager must have copied the values */
	return code;
}

static void test_limits_copy(int* failures)
{
	static const unsigned char rows[5 * 4 * 4] = {0};
	resource_manager_config config;
	resource_manager* rm = NULL;
	test_alloc alloc;
	mem_fs files;
	png_spec spec;
	png_blob small;
	png_blob over;
	resource_loader loader;
	resource_handle h;
	int dummy = 0;
	memset(&spec, 0, sizeof(spec));
	spec.width = 4; spec.height = 4; spec.color_type = PNG_COLOR_TYPE_RGBA; spec.bit_depth = 8;
	spec.rows = rows; spec.row_bytes = 16;
	CHECK(png_build(&spec, &small), "build 4x4");
	spec.width = 5; spec.row_bytes = 20;
	CHECK(png_build(&spec, &over), "build 5x4");
	mem_fs_init(&files);
	mem_fs_add(&files, "a.png", small.bytes, small.size);
	mem_fs_add(&files, "b.png", over.bytes, over.size);
	test_alloc_init(&alloc);
	resource_manager_config_init(&config);
	config.fs = mem_fs_vtable(&files);
	config.allocator = test_alloc_allocator(&alloc);
	config.max_resources = 8;
	CHECK(RETURN_SUCCESS == resource_manager_init(&config, &rm), "init");
	if(NULL != rm)
	{
		CHECK(RETURN_SUCCESS == register_with_temporary_limits(rm), "register with a short-lived limits struct");
		h = resource_request(rm, RES_IMAGE, "a.png", RES_SYNC);
		CHECK(RES_LOADED == resource_state_of(rm, h), "64-byte image within the copied limit loads");
		resource_release(rm, h);
		h = resource_request(rm, RES_IMAGE, "b.png", RES_SYNC);
		CHECK(RES_FAILED == resource_state_of(rm, h), "80-byte image refused: the limit copied at registration still holds");
		resource_release(rm, h);
		resource_loader_data(&loader);
		loader.type = RES_USER_BASE;
		loader.user = &dummy;
		loader.user_size = RES_LOADER_USER_COPY_MAX + 1u;
		CHECK(INVALID_PARAMETER_EXCEPTION == resource_manager_register_loader(rm, &loader), "user_size above the copy limit refused");
		loader.user = NULL;
		loader.user_size = 4u;
		CHECK(INVALID_PARAMETER_EXCEPTION == resource_manager_register_loader(rm, &loader), "user_size with a NULL user refused");
		resource_manager_shutdown(rm);
	}
	CHECK(0u == alloc.live && 0u == alloc.bad_frees, "allocator balance zero");
	free(small.bytes);
	free(over.bytes);
}

/* ------------------------------------------------------------------ */
/* End to end through the builtin registration                         */
/* ------------------------------------------------------------------ */

static void test_end_to_end(const char* root, int* failures, int* skipped)
{
	static const unsigned char rgba[4] = {9, 8, 7, 6};
	void* ogg = NULL;
	size_t ogg_size = 0;
	int have_ogg = read_fixture(root, OGG_FIXTURE, &ogg, &ogg_size);
	loader_fixture f;
	png_spec spec;
	png_blob png;
	resource_stats stats;
	resource_handle image;
	resource_handle image2;
	resource_handle audio;
	resource_handle shader;
	resource_handle text;
	resource_handle bad;
	resource_loader loader;
	if(!have_ogg)
	{
		printf("  SKIP end-to-end audio part: fixture '%s/%s' not found\n", root, OGG_FIXTURE);
		(*skipped)++;
	}
	memset(&spec, 0, sizeof(spec));
	spec.width = 1; spec.height = 1; spec.color_type = PNG_COLOR_TYPE_RGBA; spec.bit_depth = 8;
	spec.rows = rgba; spec.row_bytes = 4;
	CHECK(png_build(&spec, &png), "build 1x1");
	CHECK(fixture_open(&f, 0, 0), "start");
	resource_manager_stats(f.rm, &stats);
	CHECK(6u == stats.placeholders, "builtin registration: 6 placeholders (text, data, font, image, audio, shader)");
	CHECK(INVALID_PARAMETER_EXCEPTION == resource_register_builtin_loaders(f.rm, NULL), "second registration refused (duplicate types)");
	CHECK(NULL_POINTER_EXCEPTION == resource_register_builtin_loaders(NULL, NULL), "NULL manager refused");
	resource_loader_shader(&loader);
	CHECK(INVALID_PARAMETER_EXCEPTION == resource_manager_register_loader(f.rm, &loader), "duplicate shader loader refused");

	mem_fs_add(&f.files, "e2e/pixel.png", png.bytes, png.size);
	mem_fs_add(&f.files, "e2e/bad.png", "garbage", 7u);
	mem_fs_add_text(&f.files, "e2e/readme.txt", "hello");
	if(have_ogg)
	{
		mem_fs_add(&f.files, "e2e/sound.ogg", ogg, ogg_size);
	}
	image = resource_request(f.rm, RES_IMAGE, "e2e/pixel.png", 0);
	image2 = resource_request(f.rm, RES_IMAGE, "e2e/pixel.png", 0);
	text = resource_request(f.rm, RES_TEXT, "e2e/readme.txt", 0);
	shader = resource_request(f.rm, RES_SHADER, "e2e/none.spv", 0);
	bad = resource_request(f.rm, RES_IMAGE, "e2e/bad.png", 0);
	audio = have_ogg ? resource_request(f.rm, RES_AUDIO, "e2e/sound.ogg", 0) : resource_handle_invalid();
	CHECK(RES_LOADING == resource_state_of(f.rm, image), "asynchronous-style request is LOADING before update");
	resource_manager_update(f.rm, 100);
	CHECK(resource_handle_equal(image, image2) && 2u == resource_refcount(f.rm, image), "same path -> same handle, refcount 2");
	CHECK(NULL != resource_get_image(f.rm, image) && pixel_is(resource_get_image(f.rm, image), 0, 0, 9, 8, 7, 6), "image payload");
	CHECK(NULL != resource_get_text(f.rm, text) && 0 == strcmp(resource_get_text(f.rm, text)->text, "hello"), "text payload");
	CHECK(RES_FAILED == resource_state_of(f.rm, shader) && NULL != resource_get_shader(f.rm, shader)
		&& 1 == resource_get_shader(f.rm, shader)->is_placeholder, "missing shader -> shader placeholder");
	CHECK(RES_FAILED == resource_state_of(f.rm, bad) && NULL != resource_get_image(f.rm, bad)
		&& 1 == resource_get_image(f.rm, bad)->is_placeholder && NULL == resource_get_audio(f.rm, bad),
		"bad image -> image placeholder, not another type");
	if(have_ogg)
	{
		CHECK(NULL != resource_get_audio(f.rm, audio) && resource_get_audio(f.rm, audio)->frames > 0u, "audio payload");
	}
	resource_manager_stats(f.rm, &stats);
	CHECK(stats.loaded == (have_ogg ? 3u : 2u) && 2u == stats.failed && stats.cpu_bytes > 0u, "stats: loaded / failed / bytes");
	resource_release(f.rm, image);
	CHECK(1u == resource_refcount(f.rm, image2) && RES_LOADED == resource_state_of(f.rm, image2), "release -> 1, still loaded");
	resource_release(f.rm, image2);
	resource_release(f.rm, text);
	if(have_ogg)
	{
		resource_release(f.rm, audio);
	}
	resource_release(f.rm, shader);
	resource_release(f.rm, bad);
	resource_manager_update(f.rm, 100 + 999);
	resource_manager_stats(f.rm, &stats);
	CHECK(stats.unused == (have_ogg ? 3u : 2u) && 0u == stats.failed, "released entries cached, FAILED ones freed");
	resource_manager_update(f.rm, 100 + 1000);
	resource_manager_stats(f.rm, &stats);
	CHECK(0u == stats.loaded && 0u == stats.cpu_bytes && stats.unloads == (have_ogg ? 3u : 2u),
		"ttl expiry destroyed every payload");
	CHECK(RES_UNLOADED == resource_state_of(f.rm, image), "stale handle after unload");
	CHECK(6u == stats.placeholders && f.alloc.live > 0u, "placeholders survive expiry");
	fixture_close(&f, failures);
	free(png.bytes);
	free(ogg);
}

int main(int argc, char** argv)
{
	int failures = 0;
	int skipped = 0;
	const char* root = (argc > 1) ? argv[1] : ".";
	printf("Abyssal Engine resource loader tests (PNG, OGG, SPIR-V, font; fixtures under '%s')\n", root);
	test_png_formats(&failures);
	printf("  ok png formats (rgba, rgb, gray 8/1 bit, gray+alpha, palette+tRNS, 16 bit)\n");
	test_png_interlaced(&failures);
	printf("  ok png Adam7\n");
	test_png_errors(&failures);
	printf("  ok png errors (truncated, corrupt, not png, over limit, huge IHDR) + placeholder\n");
	test_png_byte_budget(&failures);
	printf("  ok png byte budget (1 GiB header refused before allocating, exactly-at-limit)\n");
	test_ogg(root, &failures, &skipped);
	printf("  ok ogg vorbis decode, errors, limit, placeholder\n");
	test_ogg_hardening(root, &failures, &skipped);
	printf("  ok ogg hardening (forged length hint, SIZE_MAX limit, growth path, exact limit, 3 channels, chains)\n");
	test_shader(&failures);
	printf("  ok shader SPIR-V check, byte swap, placeholder\n");
	test_font(root, &failures, &skipped);
	printf("  ok font FreeType validation, metadata, placeholder, font_max_bytes\n");
	test_end_to_end(root, &failures, &skipped);
	printf("  ok end to end through resource_register_builtin_loaders\n");
	test_limits_copy(&failures);
	printf("  ok limits copied at registration (short-lived struct), user_size checks\n");
	if(0 != skipped)
	{
		const char* require = getenv("ABYSSAL_REQUIRE_FIXTURES");
		printf("SKIPPED %d check group(s): fixture missing (see SKIP lines above)\n", skipped);
		if(NULL != require && '\0' != require[0] && 0 != strcmp(require, "0"))
		{
			printf("  FAIL ABYSSAL_REQUIRE_FIXTURES is set: a skipped group counts as a failure\n");
			failures += skipped;
		}
	}
	if(0 != failures)
	{
		printf("FAILED: %d check(s)\n", failures);
		return 1;
	}
	printf("All resource loader tests passed\n");
	return 0;
}
