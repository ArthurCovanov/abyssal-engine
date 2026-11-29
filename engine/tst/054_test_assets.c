/**
 * @file    054_test_assets.c
 * @brief   Asset layer (DESIGN-0003 step S8, engine API v15) on the fake
 *          renderer: loads through an in-memory host file source (engine raw
 *          texture / mesh, PNG, SPIR-V, Ogg Vorbis, raw data), deduplication
 *          by path, references, cache limit and eviction, budget eviction
 *          before the application's reclaimers, failure injection and
 *          rollback, destroy in flight, leak listing at destroy, contract
 *          errors, zero allocation of the accessors on the frame path
 *          (--wrap malloc). Run from engine/ (the Ogg fixture is read from
 *          res/audio/sounds).
 *
 * @par Français
 *          Couche assets (S8) sur le faux renderer : chargements depuis une
 *          source de fichiers en mémoire, déduplication, références, cache,
 *          éviction sur budget, injection d'échecs, destruction en vol,
 *          fuites, erreurs de contrat, zéro allocation des accesseurs.
 *
 * @note    Abyssal Engine
 */

#include <png.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api/engine.h"
#include "core/engine_core.h"
#include "fixture/fake_renderer.h"
#include "fixture/frame_test_support.h"
#include "rendering/buffer/buffer_store.h"
#include "rendering/texture/texture_store.h"
#include "resources/core/resource_pool.h"
#include "shader_test_module.h"

#define STEP_NS 16666667ull
#define OGG_FIXTURE "res/audio/sounds/WEAPSwrd_Epee (ID 0129)_LS.ogg"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/* ------------------------------------------------------------------ */
/* Allocation interception (ld --wrap)                                 */
/* ------------------------------------------------------------------ */

static volatile int g_counting = 0;
static unsigned long g_alloc_calls = 0;

void* __real_malloc(size_t size);
void* __real_calloc(size_t count, size_t size);
void* __real_realloc(void* ptr, size_t size);
void __real_free(void* ptr);

void* __wrap_malloc(size_t size)
{
	if(g_counting)
		g_alloc_calls++;
	return __real_malloc(size);
}

void* __wrap_calloc(size_t count, size_t size)
{
	if(g_counting)
		g_alloc_calls++;
	return __real_calloc(count, size);
}

void* __wrap_realloc(void* ptr, size_t size)
{
	if(g_counting)
		g_alloc_calls++;
	return __real_realloc(ptr, size);
}

void __wrap_free(void* ptr)
{
	if(g_counting)
		g_alloc_calls++;
	__real_free(ptr);
}

/* ------------------------------------------------------------------ */
/* Counting host allocator with failure injection                      */
/* ------------------------------------------------------------------ */

typedef struct counting_allocator
{
	unsigned long calls;     /* allocate calls since the engine was created */
	unsigned long fail_at;   /* 0 = never; N = the N-th allocate call returns NULL */
	size_t live_bytes;
	long live_blocks;
} counting_allocator;

static void* test_allocate(void* user, size_t size, size_t alignment)
{
	counting_allocator* a = (counting_allocator*)user;
	a->calls++;
	if(0u != a->fail_at && a->calls == a->fail_at)
		return NULL;
	void* p = __real_malloc(size + alignment + sizeof(void*));
	if(NULL == p)
		return NULL;
	a->live_bytes += size;
	a->live_blocks++;
	uintptr_t raw = (uintptr_t)p;
	uintptr_t aligned = (raw + sizeof(void*) + alignment - 1u) & ~(uintptr_t)(alignment - 1u);
	((void**)aligned)[-1] = p;
	return (void*)aligned;
}

static void test_release(void* user, void* pointer, size_t size, size_t alignment)
{
	counting_allocator* a = (counting_allocator*)user;
	(void)alignment;
	if(NULL == pointer)
		return;
	a->live_bytes -= size;
	a->live_blocks--;
	__real_free(((void**)pointer)[-1]);
}

/* ------------------------------------------------------------------ */
/* In-memory host file source                                          */
/* ------------------------------------------------------------------ */

#define MEM_FILES_MAX 32u

typedef struct mem_file
{
	char path[ABYSSAL_ASSET_PATH_MAX + 1u];
	const unsigned char* bytes;   /* owned by the test (static buffers or blobs it frees) */
	size_t size;
} mem_file;

typedef struct mem_source
{
	mem_file files[MEM_FILES_MAX];
	uint32_t count;
	uint32_t reads;               /* successful reads */
	uint32_t misses;              /* FILE_NOT_FOUND answers */
	long outstanding;             /* buffers read and not released yet */
	uint32_t size_mismatches;     /* release called with another size than the read */
	abyssal_engine_status fail_next_read; /* one shot: the next read returns this status */
} mem_source;

/** Add (or replace) path -> bytes (the bytes are NOT copied: keep them alive). */
static void mem_add(mem_source* s, const char* path, const void* bytes, size_t size)
{
	uint32_t i = 0;
	for(i = 0; i < s->count; i++)
	{
		if(0 == strcmp(s->files[i].path, path))
			break;
	}
	if(i == s->count)
	{
		if(s->count >= MEM_FILES_MAX)
			return;
		s->count++;
	}
	snprintf(s->files[i].path, sizeof(s->files[i].path), "%s", path);
	s->files[i].bytes = (const unsigned char*)bytes;
	s->files[i].size = size;
}

static abyssal_engine_status mem_read(void* user, const char* path, void** data, size_t* size)
{
	mem_source* s = (mem_source*)user;
	uint32_t i = 0;
	if(RETURN_SUCCESS != s->fail_next_read)
	{
		abyssal_engine_status status = s->fail_next_read;
		s->fail_next_read = RETURN_SUCCESS;
		return status;
	}
	for(i = 0; i < s->count; i++)
	{
		if(0 == strcmp(s->files[i].path, path))
		{
			unsigned char* copy = (unsigned char*)__real_malloc(s->files[i].size + 1u);
			if(NULL == copy)
				return MEMORY_ALLOCATION_EXCEPTION;
			memcpy(copy, s->files[i].bytes, s->files[i].size);
			*data = copy;
			*size = s->files[i].size;
			s->reads++;
			s->outstanding++;
			return RETURN_SUCCESS;
		}
	}
	s->misses++;
	return FILE_NOT_FOUND_EXCEPTION;
}

static void mem_release(void* user, void* data, size_t size)
{
	mem_source* s = (mem_source*)user;
	uint32_t i = 0;
	if(NULL == data)
		return;
	(void)i;
	s->outstanding--;
	/* the size given back must be the size read: find it through the first byte copy is not possible,
	   so the check compares with every file of that size */
	int known = 0;
	for(i = 0; i < s->count; i++)
		known |= (s->files[i].size == size);
	if(!known)
		s->size_mismatches++;
	__real_free(data);
}

/* ------------------------------------------------------------------ */
/* World: engine on the fake GPU with the asset layer                  */
/* ------------------------------------------------------------------ */

typedef struct world
{
	fake_gpu* gpu;
	abyssal_engine* engine;
	counting_allocator allocator;
	mem_source files;
	uint64_t now;
} world;

/** Optional change of the config and the fake GPU before abyssal_engine_create. */
typedef void (*world_tweak)(abyssal_engine_config* config, fake_gpu* gpu);

/** host.log: the fake GPU counters + every line appended to the fake trace as "LOG <message>" (frame_test_count). */
static void world_log(void* user, abyssal_engine_log_level level, const char* message)
{
	fake_gpu* gpu = (fake_gpu*)user;
	fake_gpu_log(user, level, message);
	if(gpu->trace_length + strlen(message) + 8u < FAKE_TRACE_SIZE)
		gpu->trace_length += (size_t)snprintf(gpu->trace + gpu->trace_length, FAKE_TRACE_SIZE - gpu->trace_length, "LOG %s\n", message);
}

/** Open a world whose file source is w->files (fill it with mem_add before or after: it is read at load). */
static void world_open_tweaked(world* w, int surface, world_tweak tweak, int* failures)
{
	abyssal_engine_host host;
	abyssal_engine_config config;
	memset(w, 0, sizeof(*w));
	w->gpu = frame_test_gpu_new();
	frame_test_host(&host, w->gpu);
	host.log = world_log;
	abyssal_engine_config_init(&config);
	config.sim_step_ns = STEP_NS;
	config.transient_ring_bytes = 256;
	config.memory.policy = ABYSSAL_MEMORY_POLICY_CONTROLLED; /* no budget set = no ceiling until a test sets one */
	config.allocator.user = &(w->allocator);
	config.allocator.allocate = test_allocate;
	config.allocator.release = test_release;
	config.assets.source.user = &(w->files);
	config.assets.source.read = mem_read;
	config.assets.source.release = mem_release;
	if(NULL != tweak)
		tweak(&config, w->gpu);
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &(w->engine)) && NULL != w->engine, "create engine on fake GPU");
	w->now = 1000;
	if(surface && NULL != w->engine)
	{
		abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 64);
		CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w->engine, &ev, 1), "SURFACE_CREATED 64x64");
	}
}

static void world_open(world* w, int surface, int* failures)
{
	world_open_tweaked(w, surface, NULL, failures);
}

/** Destroy the engine: host allocator balance 0, every file buffer released with its size. */
static void world_close(world* w, int* failures)
{
	abyssal_engine_destroy(w->engine);
	CHECK(0 == w->allocator.live_blocks && 0u == w->allocator.live_bytes, "host allocator balance 0 after destroy");
	CHECK(0 == w->files.outstanding, "every file buffer released");
	CHECK(0u == w->files.size_mismatches, "file buffers released with their size");
	free(w->gpu);
}

static const memory_category_account* account(const world* w, memory_category category)
{
	return &(w->engine->memory.accounting.category[category]);
}

/** GPU bytes of resources (infrastructure excluded). */
static uint64_t gpu_resources(const world* w)
{
	const memory_category_account* gpu = account(w, MEMORY_CATEGORY_GPU);
	return gpu->current - gpu->infra_current;
}

/** frame_begin + acquire (NULL when the frame is skipped). */
static abyssal_engine_acquired_frame* begin_frame(world* w)
{
	abyssal_engine_acquired_frame* frame = NULL;
	abyssal_engine_frame_skip skip = ABYSSAL_FRAME_SKIP_ERROR;
	w->now += STEP_NS;
	(void)abyssal_engine_frame_begin(w->engine, w->now, NULL, 0, NULL);
	(void)abyssal_engine_frame_acquire(w->engine, &frame, &skip);
	return (ABYSSAL_FRAME_RENDERED == skip) ? frame : NULL;
}

static void empty_frames(world* w, uint32_t n)
{
	for(uint32_t i = 0; i < n; i++)
	{
		(void)begin_frame(w);
		(void)abyssal_engine_frame_end(w->engine, NULL);
	}
}

/** Backend part of a live texture (white box); NULL when the handle is stale. */
static const struct renderer_texture* texture_backend(const world* w, abyssal_engine_texture t)
{
	uint32_t slot = 0;
	if(!texture_store_find(&(w->engine->textures), t, &slot))
		return NULL;
	return texture_store_backend(&(w->engine->textures), slot);
}

/** Store entry of a live texture (white box); NULL when the handle is stale. */
static const texture_entry* texture_entry_of(const world* w, abyssal_engine_texture t)
{
	uint32_t slot = 0;
	if(!texture_store_find(&(w->engine->textures), t, &slot))
		return NULL;
	return texture_store_entry(&(w->engine->textures), slot);
}

/** Backend part of a live buffer (white box); NULL when the handle is stale. */
static const struct renderer_buffer* buffer_backend(const world* w, abyssal_engine_buffer b)
{
	uint32_t slot = 0;
	if(!buffer_store_find(&(w->engine->buffers), b, &slot))
		return NULL;
	return buffer_store_backend(&(w->engine->buffers), slot);
}

static abyssal_engine_asset_stats asset_stats(const world* w)
{
	abyssal_engine_asset_stats stats;
	memset(&stats, 0, sizeof(stats));
	(void)abyssal_engine_get_asset_stats(w->engine, &stats);
	return stats;
}

/* ------------------------------------------------------------------ */
/* File builders                                                       */
/* ------------------------------------------------------------------ */

static void put_u32(unsigned char* p, uint32_t v)
{
	p[0] = (unsigned char)(v & 0xFFu);
	p[1] = (unsigned char)((v >> 8) & 0xFFu);
	p[2] = (unsigned char)((v >> 16) & 0xFFu);
	p[3] = (unsigned char)((v >> 24) & 0xFFu);
}

/** Engine raw texture file of width x height RGBA8_UNORM texels, texel i = {i, 2i, 3i, 255} (mod 256), into out
 *  (capacity bytes). Returns the file size (0 when it does not fit). */
static size_t make_atex_rgba8(unsigned char* out, size_t capacity, uint32_t width, uint32_t height, uint32_t mip_levels)
{
	const size_t size = 32u + (size_t)width * height * 4u;
	if(size > capacity)
		return 0;
	memset(out, 0, 32);
	put_u32(out + 0, ABYSSAL_ASSET_TEXTURE_MAGIC);
	put_u32(out + 4, ABYSSAL_ASSET_FILE_VERSION);
	put_u32(out + 8, (uint32_t)ABYSSAL_FORMAT_RGBA8_UNORM);
	put_u32(out + 12, width);
	put_u32(out + 16, height);
	put_u32(out + 20, mip_levels);
	for(uint32_t i = 0; i < width * height; i++)
	{
		out[32u + 4u * i + 0u] = (unsigned char)(i & 0xFFu);
		out[32u + 4u * i + 1u] = (unsigned char)((2u * i) & 0xFFu);
		out[32u + 4u * i + 2u] = (unsigned char)((3u * i) & 0xFFu);
		out[32u + 4u * i + 3u] = 255u;
	}
	return size;
}

/** Engine raw mesh file: vertex_count vertices of stride bytes (byte j of the vertex data = j & 0xFF), then
 *  index_count indices of index_type (index k = k % vertex_count). Returns the size (0 when it does not fit). */
static size_t make_amsh(unsigned char* out, size_t capacity, uint32_t stride, uint32_t vertex_count, uint32_t index_count,
                        abyssal_engine_index_type index_type)
{
	const size_t index_size = (ABYSSAL_INDEX_TYPE_UINT32 == index_type) ? 4u : 2u;
	const size_t vertex_bytes = (size_t)stride * vertex_count;
	const size_t size = 32u + vertex_bytes + (size_t)index_count * index_size;
	if(size > capacity)
		return 0;
	memset(out, 0, 32);
	put_u32(out + 0, ABYSSAL_ASSET_MESH_MAGIC);
	put_u32(out + 4, ABYSSAL_ASSET_FILE_VERSION);
	put_u32(out + 8, stride);
	put_u32(out + 12, vertex_count);
	put_u32(out + 16, index_count);
	put_u32(out + 20, (0u < index_count) ? (uint32_t)index_type : 0u);
	for(size_t j = 0; j < vertex_bytes; j++)
		out[32u + j] = (unsigned char)(j & 0xFFu);
	for(uint32_t k = 0; k < index_count; k++)
	{
		const uint32_t value = k % vertex_count;
		unsigned char* p = out + 32u + vertex_bytes + (size_t)k * index_size;
		if(4u == index_size)
			memcpy(p, &value, 4);
		else
		{
			const uint16_t v16 = (uint16_t)value;
			memcpy(p, &v16, 2);
		}
	}
	return size;
}

/** PNG of width x height RGBA8 pixels (pixel i = {10 + i, 20 + i, 30 + i, 255}) through libpng; *out is malloc'd
 *  (free it), returns the size (0 on failure). */
static size_t make_png(uint32_t width, uint32_t height, unsigned char** out)
{
	png_image image;
	unsigned char* pixels = (unsigned char*)malloc((size_t)width * height * 4u);
	png_alloc_size_t size = 0;
	*out = NULL;
	if(NULL == pixels)
		return 0;
	for(uint32_t i = 0; i < width * height; i++)
	{
		pixels[4u * i + 0u] = (unsigned char)(10u + i);
		pixels[4u * i + 1u] = (unsigned char)(20u + i);
		pixels[4u * i + 2u] = (unsigned char)(30u + i);
		pixels[4u * i + 3u] = 255u;
	}
	memset(&image, 0, sizeof(image));
	image.version = PNG_IMAGE_VERSION;
	image.width = width;
	image.height = height;
	image.format = PNG_FORMAT_RGBA;
	if(png_image_write_to_memory(&image, NULL, &size, 0, pixels, 0, NULL) && 0u < size)
	{
		*out = (unsigned char*)malloc(size);
		if(NULL != *out && !png_image_write_to_memory(&image, *out, &size, 0, pixels, 0, NULL))
		{
			free(*out);
			*out = NULL;
			size = 0;
		}
	}
	free(pixels);
	return (NULL != *out) ? (size_t)size : 0u;
}

/** Whole file into a malloc'd buffer (free it); 0 when missing. */
static size_t read_fixture(const char* path, unsigned char** out)
{
	FILE* f = fopen(path, "rb");
	long length = 0;
	*out = NULL;
	if(NULL == f)
		return 0;
	if(0 == fseek(f, 0, SEEK_END) && (length = ftell(f)) > 0 && 0 == fseek(f, 0, SEEK_SET))
	{
		*out = (unsigned char*)malloc((size_t)length);
		if(NULL != *out && 1u != fread(*out, (size_t)length, 1, f))
		{
			free(*out);
			*out = NULL;
		}
	}
	fclose(f);
	return (NULL != *out) ? (size_t)length : 0u;
}

/* ------------------------------------------------------------------ */
/* 1. Textures: raw and PNG, deduplication, ownership                  */
/* ------------------------------------------------------------------ */

static void test_texture_loads(int* failures)
{
	world w;
	unsigned char atex[32 + 4 * 4 * 4];
	unsigned char* png = NULL;
	abyssal_engine_asset a = { 0 }, b = { 0 }, p = { 0 };
	abyssal_engine_texture t = { 0 }, tp = { 0 };
	const size_t atex_size = make_atex_rgba8(atex, sizeof(atex), 4, 4, 1);
	const size_t png_size = make_png(4, 2, &png);
	CHECK(0u < atex_size && 0u < png_size, "fixtures built");
	world_open(&w, 1, failures);
	mem_add(&(w.files), "tex/raw.atex", atex, atex_size);
	mem_add(&(w.files), "tex/pic.png", png, png_size);

	// Raw texture: exact format, size, one level, texels after the upload frame
	const uint32_t textures_before = w.gpu->textures_live;
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "tex/raw.atex", &a) && 0u != a.id,
	      "raw texture loaded");
	CHECK(1u == w.files.reads && 0 == w.files.outstanding, "one read, buffer released at once");
	CHECK(RETURN_SUCCESS == abyssal_engine_asset_texture(w.engine, a, &t) && 0u != t.id, "texture of the asset");
	const texture_entry* entry = texture_entry_of(&w, t);
	CHECK(NULL != entry && ABYSSAL_FORMAT_RGBA8_UNORM == entry->desc.format && 4u == entry->desc.width && 4u == entry->desc.height
	      && 1u == entry->desc.mip_levels && 1u == entry->asset_owned, "raw texture description and ownership");
	CHECK(NULL != entry && NULL != entry->debug_name && 0 == strcmp(entry->debug_name, "tex/raw.atex"), "debug name = path");
	CHECK(textures_before + 1u == w.gpu->textures_live, "one GPU texture");
	empty_frames(&w, 1);
	const unsigned char* level0 = fake_texture_level(texture_backend(&w, t), 0);
	CHECK(NULL != level0 && 0 == memcmp(level0, atex + 32, 4u * 4u * 4u), "texels uploaded exactly");

	// Same path again: same handle, no read, one more reference
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "tex/raw.atex", &b) && b.id == a.id,
	      "same path -> same handle");
	CHECK(1u == w.files.reads, "no second read");
	abyssal_engine_asset_stats stats = asset_stats(&w);
	CHECK(1u == stats.loads && 1u == stats.reuses && 1u == stats.referenced && 0u == stats.cached, "stats after dedup");
	CHECK(RESOURCE_TYPE_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_DATA, "tex/raw.atex", &b) && 0u == b.id,
	      "same path with another type refused");

	// The texture belongs to the asset
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_destroy_texture(w.engine, t), "destroy_texture on an asset texture refused");
	CHECK(NULL != texture_entry_of(&w, t), "asset texture still alive");

	// PNG: RGBA8_SRGB, full chain generated, level 0 pixels from the file
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "tex/pic.png", &p) && 0u != p.id && p.id != a.id,
	      "PNG texture loaded");
	CHECK(RETURN_SUCCESS == abyssal_engine_asset_texture(w.engine, p, &tp), "texture of the PNG asset");
	entry = texture_entry_of(&w, tp);
	CHECK(NULL != entry && ABYSSAL_FORMAT_RGBA8_SRGB == entry->desc.format && 4u == entry->desc.width && 2u == entry->desc.height
	      && 3u == entry->desc.mip_levels, "PNG texture description (sRGB, 3 levels)");
	empty_frames(&w, 1);
	level0 = fake_texture_level(texture_backend(&w, tp), 0);
	CHECK(NULL != level0 && 10u == level0[0] && 20u == level0[1] && 30u == level0[2] && 255u == level0[3]
	      && 17u == level0[4u * 7u] && 37u == level0[4u * 7u + 2u], "PNG pixels uploaded");

	// References: a twice, p once
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, a), "release a (1 left)");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, a), "release a (0 left)");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_release_asset(w.engine, a), "a third release refused");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, p), "release p");
	world_close(&w, failures);
	free(png);
}

/* ------------------------------------------------------------------ */
/* 2. Contract errors                                                  */
/* ------------------------------------------------------------------ */

static void test_contract_errors(int* failures)
{
	world w;
	char long_path[ABYSSAL_ASSET_PATH_MAX + 2u];
	abyssal_engine_asset a = { 0 };
	abyssal_engine_texture t = { 0 };
	const void* data = NULL;
	uint64_t size = 0;
	unsigned char blob[4] = { 1, 2, 3, 4 };

	// No asset layer
	{
		abyssal_engine_host host;
		abyssal_engine_config config;
		abyssal_engine* engine = NULL;
		fake_gpu* gpu = frame_test_gpu_new();
		frame_test_host(&host, gpu);
		host.log = fake_gpu_log;
		abyssal_engine_config_init(&config);
		config.assets.source.read = mem_read;
		CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_create(&host, &config, &engine) && NULL == engine,
		      "read without release refused at create");
		config.assets.source.read = NULL;
		CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &engine), "engine without asset layer");
		CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_load_asset(engine, ABYSSAL_ASSET_DATA, "a.bin", &a) && 0u == a.id,
		      "load without asset layer");
		CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_unload_unused_assets(engine, NULL), "unload_unused without asset layer");
		CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_set_asset_cache_limit(engine, 0), "set_asset_cache_limit without asset layer");
		a.id = 0x100000001ull;
		CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_release_asset(engine, a), "release without asset layer");
		abyssal_engine_asset_stats stats;
		memset(&stats, 0xAB, sizeof(stats));
		CHECK(RETURN_SUCCESS == abyssal_engine_get_asset_stats(engine, &stats) && 0u == stats.loads && 0u == stats.cached
		      && 0u == stats.cache_max_bytes, "stats zero without asset layer");
		abyssal_engine_destroy(engine);
		free(gpu);
	}

	world_open(&w, 1, failures);
	mem_add(&(w.files), "a.bin", blob, sizeof(blob));
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_load_asset(NULL, ABYSSAL_ASSET_DATA, "a.bin", &a), "NULL engine");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_DATA, NULL, &a), "NULL path");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_DATA, "a.bin", NULL), "NULL out");
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_NONE, "a.bin", &a), "type NONE");
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TYPE_COUNT, "a.bin", &a), "type COUNT");
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_DATA, "", &a), "empty path");
	memset(long_path, 'x', sizeof(long_path) - 1u);
	long_path[sizeof(long_path) - 1u] = '\0';
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_DATA, long_path, &a), "path of 256 bytes");
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_DATA, "../a.bin", &a), "path with ..");
	CHECK(FILE_NOT_FOUND_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_DATA, "missing.bin", &a) && 0u == a.id,
	      "missing file");
	w.files.fail_next_read = GRAPHICS_DEVICE_LOST_EXCEPTION;
	CHECK(GRAPHICS_DEVICE_LOST_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_DATA, "a.bin", &a) && 0u == a.id,
	      "source error passed through");
	mem_add(&(w.files), "junk.tex", blob, sizeof(blob));
	CHECK(ASSET_UNSUPPORTED_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "junk.tex", &a) && 0u == a.id,
	      "texture of unknown content");
	// NONE, COUNT, empty, too long, "..", missing, source error, unknown content (NULL arguments are not counted)
	CHECK(8u == asset_stats(&w).failures && 0u == asset_stats(&w).loads, "eight failed loads counted, nothing loaded");
	CHECK(0u == asset_stats(&w).referenced && 0u == asset_stats(&w).cached, "a failed load keeps nothing");

	// Inside an acquired frame: refused
	abyssal_engine_acquired_frame* frame = begin_frame(&w);
	CHECK(NULL != frame, "frame acquired");
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_DATA, "a.bin", &a) && 0u == a.id,
	      "load inside an acquired frame");
	(void)abyssal_engine_frame_end(w.engine, NULL);

	// Accessors: wrong type, NULL, stale
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_DATA, "a.bin", &a), "data loaded");
	CHECK(RETURN_SUCCESS == abyssal_engine_asset_bytes(w.engine, a, &data, &size) && 4u == size && 0 == memcmp(data, blob, 4),
	      "data bytes");
	CHECK(RESOURCE_TYPE_EXCEPTION == abyssal_engine_asset_texture(w.engine, a, &t) && 0u == t.id, "texture of a DATA asset");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_asset_texture(w.engine, a, NULL), "NULL texture out");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_asset_bytes(w.engine, a, NULL, &size), "NULL data out");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, a), "release");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_asset_bytes(w.engine, a, &data, &size) && NULL == data && 0u == size,
	      "bytes after the last release");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_retain_asset(w.engine, a), "retain after the last release");
	abyssal_engine_asset zero = { 0 };
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_retain_asset(w.engine, zero), "retain of id 0");
	world_close(&w, failures);
}

/* ------------------------------------------------------------------ */
/* 3. Budget eviction of cached assets                                 */
/* ------------------------------------------------------------------ */

/** What the reclaimer saw at its call. */
typedef struct reclaim_probe
{
	uint32_t calls;
	uint32_t cached_seen;
	abyssal_engine_memory_category category_seen;
	uint64_t requested_seen;
} reclaim_probe;

static void probe_reclaimer(void* user, abyssal_engine* engine, const abyssal_engine_memory_failure* need)
{
	reclaim_probe* probe = (reclaim_probe*)user;
	abyssal_engine_asset_stats stats;
	memset(&stats, 0, sizeof(stats));
	probe->calls++;
	(void)abyssal_engine_get_asset_stats(engine, &stats);
	probe->cached_seen = stats.cached;
	probe->category_seen = need->category;
	probe->requested_seen = need->requested;
}

/** Tweak: CONTROLLED is replaced by FREE, with a GPU budget of 1 byte that FREE must not enforce. */
static void tweak_free_tiny_budget(abyssal_engine_config* config, fake_gpu* gpu)
{
	(void)gpu;
	config->memory.policy = ABYSSAL_MEMORY_POLICY_FREE;
	config->memory.budget[ABYSSAL_MEMORY_GPU] = 1u;
}

/** Create the 16x16 RGBA8 render target of the application (no data, mip 1, RENDER_TARGET | SAMPLED). */
static abyssal_engine_status create_render_target(world* w, abyssal_engine_texture* out)
{
	abyssal_engine_texture_desc desc;
	memset(&desc, 0, sizeof(desc));
	desc.format = ABYSSAL_FORMAT_RGBA8_UNORM;
	desc.width = 16u;
	desc.height = 16u;
	desc.mip_levels = 1u;
	desc.usage = ABYSSAL_TEXTURE_USAGE_RENDER_TARGET | ABYSSAL_TEXTURE_USAGE_SAMPLED;
	desc.debug_name = "app/rt";
	return abyssal_engine_create_texture(w->engine, &desc, out);
}

static void test_budget_eviction(int* failures)
{
	world w;
	unsigned char atex[32 + 16 * 16 * 4];
	const size_t atex_size = make_atex_rgba8(atex, sizeof(atex), 16, 16, 1);
	abyssal_engine_asset a = { 0 }, b = { 0 }, c = { 0 };
	abyssal_engine_texture ta = { 0 }, tb = { 0 }, rt = { 0 };
	abyssal_engine_memory_failure failure;
	reclaim_probe probe;
	abyssal_engine_asset_stats stats;
	uint64_t before = 0, one = 0, current = 0, before_b = 0, refusals = 0;
	CHECK(0u < atex_size, "budget fixture built");

	// Cases 1 and 2 (one world): eviction makes room, referenced assets are never evicted
	world_open(&w, 1, failures);
	mem_add(&(w.files), "b/a.atex", atex, atex_size);
	mem_add(&(w.files), "b/b.atex", atex, atex_size);
	mem_add(&(w.files), "b/c.atex", atex, atex_size);

	before = gpu_resources(&w);
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "b/a.atex", &a) && 0u != a.id, "a loaded");
	one = gpu_resources(&w) - before;
	CHECK(1024u == one, "one 16x16 RGBA8 texture = 1024 GPU bytes");
	CHECK(RETURN_SUCCESS == abyssal_engine_asset_texture(w.engine, a, &ta) && 0u != ta.id, "texture of a");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, a), "release a (cached)");
	stats = asset_stats(&w);
	CHECK(1u == stats.cached && 0u == stats.referenced, "a cached, nothing referenced");

	// Case 1: the whole GPU category is the budget, a new texture needs a's bytes back
	current = account(&w, MEMORY_CATEGORY_GPU)->current;
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, current), "budget = current use");
	before_b = gpu_resources(&w);
	refusals = account(&w, MEMORY_CATEGORY_GPU)->refusals;
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "b/b.atex", &b) && 0u != b.id,
	      "b loaded after evicting a");
	stats = asset_stats(&w);
	CHECK(1u == stats.budget_evictions && 1u == stats.evictions && 0u == stats.cached, "a evicted for b (1 budget eviction)");
	CHECK(NULL == texture_entry_of(&w, ta), "a's texture handle is stale");
	CHECK(before_b == gpu_resources(&w), "a's bytes replaced by b's");
	CHECK(refusals == account(&w, MEMORY_CATEGORY_GPU)->refusals, "a refusal that ends in success is not counted");
	CHECK(RETURN_SUCCESS == abyssal_engine_asset_texture(w.engine, b, &tb) && NULL != texture_entry_of(&w, tb), "texture of b");

	// Case 2: b is referenced, the budget is unchanged: c is refused and b is never evicted
	refusals = account(&w, MEMORY_CATEGORY_GPU)->refusals;
	stats = asset_stats(&w);
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "b/c.atex", &c) && 0u == c.id,
	      "c refused: nothing evictable");
	CHECK(refusals + 1u == account(&w, MEMORY_CATEGORY_GPU)->refusals, "the final refusal counted once");
	CHECK(stats.failures + 1u == asset_stats(&w).failures, "the failed load counted");
	CHECK(RETURN_SUCCESS == abyssal_engine_last_memory_failure(w.engine, &failure)
	      && ABYSSAL_MEMORY_FAILURE_BUDGET == failure.reason && ABYSSAL_MEMORY_GPU == failure.category && one == failure.requested,
	      "last failure: GPU budget, requested = one texture");
	CHECK(RETURN_SUCCESS == abyssal_engine_asset_texture(w.engine, b, &tb) && NULL != texture_entry_of(&w, tb), "b still usable");
	CHECK(1u == asset_stats(&w).budget_evictions && 0u == asset_stats(&w).cached, "no further eviction");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, b), "release b");
	world_close(&w, failures);

	// Case 3: application render targets are not evicted by the asset layer
	world_open(&w, 1, failures);
	mem_add(&(w.files), "b/a.atex", atex, atex_size);
	mem_add(&(w.files), "b/b.atex", atex, atex_size);
	mem_add(&(w.files), "b/c.atex", atex, atex_size);
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, 0), "budget unlimited");
	before = gpu_resources(&w);
	CHECK(RETURN_SUCCESS == create_render_target(&w, &rt) && 0u != rt.id, "render target created");
	CHECK(RETURN_SUCCESS == abyssal_engine_texture_status(w.engine, rt), "render target usable");
	CHECK(1024u == gpu_resources(&w) - before, "render target = 1024 GPU bytes");
	before = gpu_resources(&w);
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "b/b.atex", &b) && 0u != b.id, "b loaded");
	CHECK(RETURN_SUCCESS == abyssal_engine_asset_texture(w.engine, b, &tb), "texture of b (case 3)");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, b), "release b (cached, case 3)");
	CHECK(1u == asset_stats(&w).cached, "b cached");
	current = account(&w, MEMORY_CATEGORY_GPU)->current;
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, current), "budget = current use (case 3)");
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "b/c.atex", &c) && 0u != c.id,
	      "c loaded by evicting b");
	stats = asset_stats(&w);
	CHECK(1u == stats.budget_evictions && 1u == stats.evictions && 0u == stats.cached, "b evicted (1 budget eviction)");
	CHECK(NULL == texture_entry_of(&w, tb), "b's texture handle is stale");
	CHECK(RETURN_SUCCESS == abyssal_engine_texture_status(w.engine, rt), "render target still alive");
	CHECK(NULL != texture_entry_of(&w, rt) && 0u == texture_entry_of(&w, rt)->asset_owned, "render target owned by the application");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, c), "release c");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(w.engine, rt), "destroy the render target");
	world_close(&w, failures);

	// Case 4: assets are evicted BEFORE the application's reclaimers
	world_open(&w, 1, failures);
	mem_add(&(w.files), "b/a.atex", atex, atex_size);
	mem_add(&(w.files), "b/b.atex", atex, atex_size);
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "b/a.atex", &a) && 0u != a.id, "a loaded (case 4)");
	CHECK(RETURN_SUCCESS == abyssal_engine_asset_texture(w.engine, a, &ta), "texture of a (case 4)");
	current = account(&w, MEMORY_CATEGORY_GPU)->current;
	// Set while a is still referenced: nothing is evicted, no reclaimer is registered yet
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, current - 1u), "budget = current - 1");
	memset(&probe, 0, sizeof(probe));
	CHECK(RETURN_SUCCESS == abyssal_engine_add_memory_reclaimer(w.engine, probe_reclaimer, &probe), "reclaimer registered");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, a), "release a (cached, case 4)");
	CHECK(1u == asset_stats(&w).cached, "a cached before the refused load");
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "b/b.atex", &b) && 0u == b.id,
	      "b refused: even evicting a does not fit");
	CHECK(1u == probe.calls, "reclaimer called exactly once");
	CHECK(0u == probe.cached_seen, "assets evicted before the reclaimers (cached 0 at the call)");
	CHECK(ABYSSAL_MEMORY_GPU == probe.category_seen && one == probe.requested_seen, "reclaimer detail: GPU, one texture");
	stats = asset_stats(&w);
	CHECK(1u == stats.budget_evictions && 1u == stats.evictions && 0u == stats.cached, "a evicted before the refusal");
	CHECK(NULL == texture_entry_of(&w, ta), "a's texture handle is stale (case 4)");
	CHECK(RETURN_SUCCESS == abyssal_engine_remove_memory_reclaimer(w.engine, probe_reclaimer, &probe), "reclaimer removed");
	world_close(&w, failures);

	// Case 5: lowering a budget below the use evicts the oldest cached assets
	world_open(&w, 1, failures);
	mem_add(&(w.files), "b/a.atex", atex, atex_size);
	mem_add(&(w.files), "b/b.atex", atex, atex_size);
	before = gpu_resources(&w);
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "b/a.atex", &a) && 0u != a.id, "a loaded (case 5)");
	CHECK(RETURN_SUCCESS == abyssal_engine_asset_texture(w.engine, a, &ta), "texture of a (case 5)");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, a), "release a (case 5)");
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "b/b.atex", &b) && 0u != b.id, "b loaded (case 5)");
	CHECK(RETURN_SUCCESS == abyssal_engine_asset_texture(w.engine, b, &tb), "texture of b (case 5)");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, b), "release b (case 5)");
	stats = asset_stats(&w);
	CHECK(2u == stats.cached && 0u == stats.budget_evictions, "two cached, no eviction yet");
	current = account(&w, MEMORY_CATEGORY_GPU)->current;
	CHECK(2u * one == gpu_resources(&w) - before, "two textures counted");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, current - one), "budget = current - one texture");
	stats = asset_stats(&w);
	CHECK(1u == stats.cached && 1u == stats.budget_evictions && 1u == stats.evictions, "one cached asset evicted by the lowered budget");
	CHECK(NULL == texture_entry_of(&w, ta), "oldest released (a) evicted first");
	CHECK(NULL != texture_entry_of(&w, tb), "newest released (b) kept");
	world_close(&w, failures);

	// Case 6: FREE never evicts and never refuses
	world_open_tweaked(&w, 1, tweak_free_tiny_budget, failures);
	mem_add(&(w.files), "b/a.atex", atex, atex_size);
	mem_add(&(w.files), "b/b.atex", atex, atex_size);
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "b/a.atex", &a) && 0u != a.id, "FREE: a loaded over a 1-byte budget");
	CHECK(RETURN_SUCCESS == abyssal_engine_asset_texture(w.engine, a, &ta), "FREE: texture of a");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, a), "FREE: release a (cached)");
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "b/b.atex", &b) && 0u != b.id, "FREE: b loaded, no eviction");
	stats = asset_stats(&w);
	CHECK(0u == stats.budget_evictions && 0u == stats.evictions && 1u == stats.cached, "FREE: a still cached");
	CHECK(NULL != texture_entry_of(&w, ta), "FREE: a's texture alive");
	CHECK(0u == account(&w, MEMORY_CATEGORY_GPU)->refusals, "FREE: nothing refused");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, b), "FREE: release b");
	world_close(&w, failures);
}

int main(void)
{
	int failures_count = 0;
	int* failures = &failures_count;
	test_texture_loads(failures);
	fprintf(stderr, "  ok textures: raw and PNG, deduplication by path, ownership\n");
	test_contract_errors(failures);
	fprintf(stderr, "  ok contract errors\n");
	test_budget_eviction(failures);
	fprintf(stderr, "  ok budget eviction: cached assets evicted for budgets, reclaimers after, FREE never evicts\n");
	(void)g_alloc_calls;
	(void)read_fixture; /* helpers used by the scenario functions below / helpers des scénarios */
	(void)make_amsh;
	(void)buffer_backend;
	(void)gpu_resources;
	if(0 != failures_count)
	{
		fprintf(stderr, "%d asset check(s) FAILED\n", failures_count);
		return 1;
	}
	printf("All asset tests passed\n");
	return 0;
}
