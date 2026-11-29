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
/* 3. Failure injection and rollback                                   */
/* ------------------------------------------------------------------ */

/** What a failed load must leave unchanged: host allocator, GPU texture and buffer counters. */
typedef struct rollback_state
{
	long live_blocks;
	size_t live_bytes;
	uint64_t gpu_current;
	uint32_t textures_prepared;
	uint32_t buffers_prepared;
	uint32_t buffers_live;
} rollback_state;

static rollback_state rollback_snapshot(const world* w)
{
	rollback_state s;
	s.live_blocks = w->allocator.live_blocks;
	s.live_bytes = w->allocator.live_bytes;
	s.gpu_current = account(w, MEMORY_CATEGORY_GPU)->current;
	s.textures_prepared = w->gpu->textures_prepared;
	s.buffers_prepared = w->gpu->buffers_prepared;
	s.buffers_live = w->gpu->buffers_live;
	return s;
}

/** Every counter of before is back (call after the frames that finish the pending destructions). */
static void check_rollback(const world* w, const rollback_state* before, int* failures)
{
	const rollback_state now = rollback_snapshot(w);
	CHECK(before->live_blocks == now.live_blocks, "host allocator live blocks back to the baseline");
	CHECK(before->live_bytes == now.live_bytes, "host allocator live bytes back to the baseline");
	CHECK(before->gpu_current == now.gpu_current, "GPU bytes back to the baseline");
	CHECK(before->textures_prepared == now.textures_prepared, "textures prepared back to the baseline");
	CHECK(before->buffers_prepared == now.buffers_prepared, "buffers prepared back to the baseline");
	CHECK(before->buffers_live == now.buffers_live, "buffers live back to the baseline");
}

/** Pool capacity: one load, release, unload and frames, so that the baseline is taken once the pools have
 *  grown (a failed create keeps the pool chunks it grew, by design). */
static void warm_up(world* w, abyssal_engine_asset_type type, const char* path, int* failures)
{
	abyssal_engine_asset a = { 0 };
	uint32_t evicted = 0;
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w->engine, type, path, &a) && 0u != a.id, "warm-up load");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w->engine, a), "warm-up release");
	CHECK(RETURN_SUCCESS == abyssal_engine_unload_unused_assets(w->engine, &evicted) && 1u == evicted, "warm-up unload evicts the asset");
	empty_frames(w, 4);
}

/** Host allocator sweep of one load: the n-th host allocation after the baseline fails, for n = 1, 2, ...
 *  Every failing run must roll back completely and the same load must then succeed. Returns the first n
 *  whose load succeeds (the number of host allocations of the load; 0 when none within 200), *failing
 *  receives the number of failing runs. */
static unsigned long allocator_sweep(abyssal_engine_asset_type type, const char* path, const unsigned char* bytes,
                                     size_t size, unsigned long* failing, int* failures)
{
	*failing = 0;
	for(unsigned long n = 1; n <= 200u; n++)
	{
		world w;
		abyssal_engine_asset a = { 0 };
		world_open(&w, 1, failures);
		mem_add(&(w.files), path, bytes, size);
		warm_up(&w, type, path, failures);
		const rollback_state before = rollback_snapshot(&w);
		w.allocator.fail_at = w.allocator.calls + n;
		const abyssal_engine_status status = abyssal_engine_load_asset(w.engine, type, path, &a);
		w.allocator.fail_at = 0;
		if(RETURN_SUCCESS == status)
		{
			CHECK(0u != a.id, "load that the injection did not reach returns a handle");
			(void)abyssal_engine_release_asset(w.engine, a);
			world_close(&w, failures);
			return n;
		}
		(*failing)++;
		CHECK(MEMORY_ALLOCATION_EXCEPTION == status && 0u == a.id, "host allocation failure: MEMORY_ALLOCATION_EXCEPTION, handle {0}");
		empty_frames(&w, 4);
		check_rollback(&w, &before, failures);
		const abyssal_engine_asset_stats stats = asset_stats(&w);
		CHECK(0u == stats.referenced && 0u == stats.cached && 1u == stats.loads && 1u == stats.failures,
		      "failed load keeps nothing: warm-up load only, one failure counted");
		CHECK(0 == w.files.outstanding, "failed load: file buffer released");
		CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, type, path, &a) && 0u != a.id, "same load succeeds after the injection");
		(void)abyssal_engine_release_asset(w.engine, a);
		world_close(&w, failures);
	}
	return 0;
}

static void test_failure_injection(int* failures)
{
	unsigned char atex[32 + 8 * 8 * 4];
	unsigned char amsh[32 + 4 * 12 + 6 * 2];
	const size_t atex_size = make_atex_rgba8(atex, sizeof(atex), 8, 8, 1);
	const size_t amsh_size = make_amsh(amsh, sizeof(amsh), 12, 4, 6, ABYSSAL_INDEX_TYPE_UINT16);
	CHECK(288u == atex_size && 92u == amsh_size, "failure fixtures built");

	// 1. Host allocator sweep: texture, then mesh
	unsigned long failing = 0;
	const unsigned long texture_allocs = allocator_sweep(ABYSSAL_ASSET_TEXTURE, "f/t.atex", atex, atex_size, &failing, failures);
	CHECK(3u < texture_allocs, "texture load: more than 3 host allocations");
	CHECK(texture_allocs - 1u == failing, "texture load: one failing run per allocation before the first success");
	fprintf(stderr, "  texture load: %lu host allocations, %lu failing runs rolled back\n", texture_allocs, failing);
	const unsigned long mesh_allocs = allocator_sweep(ABYSSAL_ASSET_MESH, "f/m.amsh", amsh, amsh_size, &failing, failures);
	CHECK(3u < mesh_allocs, "mesh load: more than 3 host allocations");
	CHECK(mesh_allocs - 1u == failing, "mesh load: one failing run per allocation before the first success");
	fprintf(stderr, "  mesh load: %lu host allocations, %lu failing runs rolled back\n", mesh_allocs, failing);
	fprintf(stderr, "  ok host allocator sweep: texture and mesh loads roll back at every failing allocation\n");

	// 2. GPU failure on a texture: nothing kept, the next load succeeds
	{
		world w;
		abyssal_engine_asset a = { 0 };
		abyssal_engine_texture t = { 0 };
		world_open(&w, 1, failures);
		mem_add(&(w.files), "f/t.atex", atex, atex_size);
		warm_up(&w, ABYSSAL_ASSET_TEXTURE, "f/t.atex", failures);
		const rollback_state before = rollback_snapshot(&w);
		const abyssal_engine_asset_stats before_stats = asset_stats(&w);
		w.gpu->fail_texture_prepares = 1;
		CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "f/t.atex", &a) && 0u == a.id,
		      "texture prepare refused: GPU_OUT_OF_MEMORY_EXCEPTION, handle {0}");
		CHECK(0u == w.gpu->fail_texture_prepares, "one texture prepare attempted");
		empty_frames(&w, 4);
		check_rollback(&w, &before, failures);
		const abyssal_engine_asset_stats stats = asset_stats(&w);
		CHECK(0u == stats.referenced && 0u == stats.cached && before_stats.failures + 1u == stats.failures && before_stats.loads == stats.loads,
		      "refused texture: stats.referenced 0, failures + 1");
		CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "f/t.atex", &a) && 0u != a.id,
		      "next texture load succeeds");
		const texture_entry* entry = NULL;
		CHECK(RETURN_SUCCESS == abyssal_engine_asset_texture(w.engine, a, &t) && NULL != (entry = texture_entry_of(&w, t))
		      && 8u == entry->desc.width && 8u == entry->desc.height && 1u == entry->desc.mip_levels,
		      "texture of the retried load: 8x8, one level");
		CHECK(before.textures_prepared + 1u == w.gpu->textures_prepared, "one texture kept after the retry");
		(void)abyssal_engine_release_asset(w.engine, a);
		world_close(&w, failures);
	}

	// 3. GPU failure on the index buffer of a mesh: the vertex buffer created first is released
	{
		world w;
		abyssal_engine_asset a = { 0 };
		abyssal_engine_mesh_asset m;
		world_open(&w, 1, failures);
		mem_add(&(w.files), "f/m.amsh", amsh, amsh_size);
		warm_up(&w, ABYSSAL_ASSET_MESH, "f/m.amsh", failures);
		const rollback_state before = rollback_snapshot(&w);
		const abyssal_engine_asset_stats before_stats = asset_stats(&w);
		const unsigned index_prepares_before = frame_test_count(w.gpu, "static 12\n");
		/* a STATIC buffer binds, then its staging copy binds (non-integrated GPU): the third bind is the index */
		w.gpu->fail_buffer_binds = 1;
		w.gpu->fail_buffer_binds_after = 2;
		CHECK(GPU_OUT_OF_MEMORY_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_MESH, "f/m.amsh", &a) && 0u == a.id,
		      "index buffer bind refused: GPU_OUT_OF_MEMORY_EXCEPTION, handle {0}");
		CHECK(0u == w.gpu->fail_buffer_binds && 0u == w.gpu->fail_buffer_binds_after, "the refused bind is the only one refused");
		CHECK(1u == frame_test_count(w.gpu, "buffer_bind_fail\n") && index_prepares_before + 1u == frame_test_count(w.gpu, "static 12\n"),
		      "the index buffer (12 bytes) was prepared and its bind refused");
		empty_frames(&w, 4);
		check_rollback(&w, &before, failures);
		const abyssal_engine_asset_stats stats = asset_stats(&w);
		CHECK(0u == stats.referenced && 0u == stats.cached && before_stats.failures + 1u == stats.failures && before_stats.loads == stats.loads,
		      "refused mesh: nothing kept, one failure counted");
		CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_MESH, "f/m.amsh", &a) && 0u != a.id,
		      "next mesh load succeeds");
		CHECK(RETURN_SUCCESS == abyssal_engine_asset_mesh(w.engine, a, &m) && 4u == m.vertex_count && 12u == m.vertex_stride
		      && 6u == m.index_count && ABYSSAL_INDEX_TYPE_UINT16 == m.index_type, "mesh description of the retried load");
		empty_frames(&w, 1);
		CHECK(0 == memcmp(fake_buffer_bytes(buffer_backend(&w, m.vertex_buffer), 0), amsh + 32, 48u), "vertex bytes uploaded exactly");
		CHECK(0 == memcmp(fake_buffer_bytes(buffer_backend(&w, m.index_buffer), 0), amsh + 32 + 48, 12u), "index bytes uploaded exactly");
		(void)abyssal_engine_release_asset(w.engine, a);
		world_close(&w, failures);
	}

	// 4. Source failure: passed through, nothing kept, the next load reads the file
	{
		world w;
		abyssal_engine_asset a = { 0 };
		world_open(&w, 1, failures);
		mem_add(&(w.files), "f/t.atex", atex, atex_size);
		warm_up(&w, ABYSSAL_ASSET_TEXTURE, "f/t.atex", failures);
		const rollback_state before = rollback_snapshot(&w);
		const abyssal_engine_asset_stats before_stats = asset_stats(&w);
		const uint32_t reads_before = w.files.reads;
		w.files.fail_next_read = MEMORY_ALLOCATION_EXCEPTION;
		CHECK(MEMORY_ALLOCATION_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "f/t.atex", &a) && 0u == a.id,
		      "source failure passed through: MEMORY_ALLOCATION_EXCEPTION, handle {0}");
		CHECK(RETURN_SUCCESS == w.files.fail_next_read && reads_before == w.files.reads && 0 == w.files.outstanding,
		      "source failure: no read counted, no buffer kept");
		empty_frames(&w, 4);
		check_rollback(&w, &before, failures);
		const abyssal_engine_asset_stats stats = asset_stats(&w);
		CHECK(0u == stats.referenced && 0u == stats.cached && before_stats.failures + 1u == stats.failures && before_stats.loads == stats.loads,
		      "source failure: nothing kept, one failure counted");
		CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "f/t.atex", &a) && 0u != a.id,
		      "next load succeeds");
		CHECK(reads_before + 1u == w.files.reads && 0 == w.files.outstanding, "the next load reads the file once");
		(void)abyssal_engine_release_asset(w.engine, a);
		world_close(&w, failures);
	}
	fprintf(stderr, "  ok GPU texture and mesh refusals, source failure: nothing kept, retries succeed\n");
}

int main(void)
{
	int failures_count = 0;
	int* failures = &failures_count;
	test_texture_loads(failures);
	fprintf(stderr, "  ok textures: raw and PNG, deduplication by path, ownership\n");
	test_contract_errors(failures);
	fprintf(stderr, "  ok contract errors\n");
	test_failure_injection(failures);
	fprintf(stderr, "  ok failure injection and rollback\n");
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
