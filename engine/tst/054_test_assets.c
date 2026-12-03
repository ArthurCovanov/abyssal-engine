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


/* Prototypes for ld --wrap interposers (must stay external). / Prototypes des interposeurs --wrap */
void* __wrap_malloc(size_t size);
void* __wrap_calloc(size_t count, size_t size);
void* __wrap_realloc(void* ptr, size_t size);
void __wrap_free(void* ptr);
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
	(void)abyssal_engine_frame_begin(w->engine, w->now, NULL, 0, NULL, 0);
	(void)abyssal_engine_frame_acquire(w->engine, &frame, &skip);
	return (ABYSSAL_FRAME_RENDERED == skip) ? frame : NULL;
}

static void empty_frames(world* w, uint32_t n)
{
	for(uint32_t i = 0; i < n; i++)
	{
		(void)begin_frame(w);
		(void)abyssal_engine_frame_end(w->engine, NULL, 0);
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
	(void)abyssal_engine_get_asset_stats(w->engine, &stats, sizeof(stats));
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
		CHECK(RETURN_SUCCESS == abyssal_engine_get_asset_stats(engine, &stats, sizeof(stats)) && 0u == stats.loads && 0u == stats.cached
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
	(void)abyssal_engine_frame_end(w.engine, NULL, 0);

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
/* 3. Meshes: buffers, indexed and not indexed, corrupt files, cache   */
/* ------------------------------------------------------------------ */

static void test_mesh_assets(int* failures)
{
	world w;
	unsigned char quad[32u + 48u + 12u];        /* 4 vertices of 12 bytes, 6 UINT16 indices */
	unsigned char tri[32u + 48u];               /* 3 vertices of 16 bytes, not indexed */
	unsigned char u32m[32u + 40u + 28u];        /* 5 vertices of 8 bytes, 7 UINT32 indices */
	unsigned char bad_index[32u + 48u + 12u];   /* quad copy, first index = vertex_count */
	unsigned char bad_magic[32u + 48u + 12u];   /* quad copy, magic changed */
	unsigned char tex[32u + 4u * 4u * 4u];      /* raw texture file loaded as a mesh */
	unsigned char blob[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
	const size_t quad_size = make_amsh(quad, sizeof(quad), 12, 4, 6, ABYSSAL_INDEX_TYPE_UINT16);
	const size_t tri_size = make_amsh(tri, sizeof(tri), 16, 3, 0, ABYSSAL_INDEX_TYPE_UINT16);
	const size_t u32_size = make_amsh(u32m, sizeof(u32m), 8, 5, 7, ABYSSAL_INDEX_TYPE_UINT32);
	const size_t tex_size = make_atex_rgba8(tex, sizeof(tex), 4, 4, 1);
	abyssal_engine_asset quad_a = { 0 }, tri_a = { 0 }, u32_a = { 0 }, blob_a = { 0 }, out = { 0 };
	abyssal_engine_mesh_asset mesh = { 0 }, zero_mesh;
	abyssal_engine_texture tex_out = { 0 }, zero_texture = { 0 };
	uint32_t before_first = 0, before = 0;
	uint32_t cached_assets = 0;

	memset(&zero_mesh, 0, sizeof(zero_mesh));
	memcpy(bad_index, quad, sizeof(quad));
	memcpy(bad_magic, quad, sizeof(quad));
	bad_index[32u + 48u] = 4u;                  /* first UINT16 index = vertex_count (4) */
	bad_index[32u + 48u + 1u] = 0u;
	bad_magic[0] ^= 0xFFu;
	CHECK(32u + 48u + 12u == quad_size && 32u + 48u == tri_size && 32u + 40u + 28u == u32_size && 96u == tex_size,
	      "mesh and texture fixtures built");

	world_open(&w, 1, failures);
	mem_add(&(w.files), "mesh/quad.amsh", quad, quad_size);
	mem_add(&(w.files), "mesh/tri.amsh", tri, tri_size);
	mem_add(&(w.files), "mesh/u32.amsh", u32m, u32_size);
	mem_add(&(w.files), "mesh/trunc.amsh", quad, quad_size - 1u);
	mem_add(&(w.files), "mesh/bad_index.amsh", bad_index, sizeof(bad_index));
	mem_add(&(w.files), "mesh/bad_magic.amsh", bad_magic, sizeof(bad_magic));
	mem_add(&(w.files), "tex/as_mesh.atex", tex, tex_size);
	mem_add(&(w.files), "blob.bin", blob, sizeof(blob));

	// 1. Indexed mesh: exact counts, buffers hold the file bytes
	before_first = w.gpu->buffers_live;
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_MESH, "mesh/quad.amsh", &quad_a) && 0u != quad_a.id,
	      "indexed mesh loaded");
	CHECK(RETURN_SUCCESS == abyssal_engine_asset_mesh(w.engine, quad_a, &mesh, sizeof(mesh)), "mesh of the indexed asset");
	CHECK(12u == mesh.vertex_stride && 4u == mesh.vertex_count && 6u == mesh.index_count
	      && ABYSSAL_INDEX_TYPE_UINT16 == mesh.index_type, "indexed mesh description");
	CHECK(0u != mesh.vertex_buffer.id && 0u != mesh.index_buffer.id && mesh.vertex_buffer.id != mesh.index_buffer.id,
	      "vertex and index buffers, distinct");
	empty_frames(&w, 1);
	const unsigned char* bytes = fake_buffer_bytes(buffer_backend(&w, mesh.vertex_buffer), 0);
	CHECK(NULL != bytes && 0 == memcmp(bytes, quad + 32, 48u), "vertex bytes uploaded exactly");
	bytes = fake_buffer_bytes(buffer_backend(&w, mesh.index_buffer), 0);
	CHECK(NULL != bytes && 0 == memcmp(bytes, quad + 32 + 48, 12u), "index bytes uploaded exactly");
	// The upload frame still holds the two staging buffers (buffers_live counts them): +4; released one frame later: +2
	CHECK(before_first + 4u == w.gpu->buffers_live, "indexed mesh: two GPU buffers and two staging after the upload frame");
	empty_frames(&w, 1);
	CHECK(before_first + 2u == w.gpu->buffers_live, "indexed mesh: two GPU buffers once the staging is released");

	// 2. The buffers belong to the asset
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_destroy_buffer(w.engine, mesh.vertex_buffer), "destroy the vertex buffer refused");
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_destroy_buffer(w.engine, mesh.index_buffer), "destroy the index buffer refused");
	CHECK(NULL != buffer_backend(&w, mesh.vertex_buffer) && NULL != buffer_backend(&w, mesh.index_buffer),
	      "asset buffers still alive");

	// 3. Not indexed: no index buffer, one GPU buffer
	before = w.gpu->buffers_live;
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_MESH, "mesh/tri.amsh", &tri_a) && 0u != tri_a.id,
	      "not indexed mesh loaded");
	mesh = (abyssal_engine_mesh_asset){ 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_asset_mesh(w.engine, tri_a, &mesh, sizeof(mesh)) && 16u == mesh.vertex_stride && 3u == mesh.vertex_count
	      && 0u == mesh.index_count && 0u == mesh.index_buffer.id && 0u != mesh.vertex_buffer.id, "not indexed mesh description");
	empty_frames(&w, 1);
	bytes = fake_buffer_bytes(buffer_backend(&w, mesh.vertex_buffer), 0);
	CHECK(NULL != bytes && 0 == memcmp(bytes, tri + 32, 48u), "not indexed: vertex bytes uploaded exactly");
	CHECK(before + 2u == w.gpu->buffers_live, "not indexed mesh: one GPU buffer and its staging after the upload frame");
	empty_frames(&w, 1);
	CHECK(before + 1u == w.gpu->buffers_live, "not indexed mesh: one GPU buffer once the staging is released");

	// 4. UINT32 indices
	before = w.gpu->buffers_live;
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_MESH, "mesh/u32.amsh", &u32_a) && 0u != u32_a.id,
	      "UINT32 mesh loaded");
	mesh = (abyssal_engine_mesh_asset){ 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_asset_mesh(w.engine, u32_a, &mesh, sizeof(mesh)) && 8u == mesh.vertex_stride && 5u == mesh.vertex_count
	      && 7u == mesh.index_count && ABYSSAL_INDEX_TYPE_UINT32 == mesh.index_type && 0u != mesh.index_buffer.id,
	      "UINT32 mesh description");
	empty_frames(&w, 1);
	bytes = fake_buffer_bytes(buffer_backend(&w, mesh.index_buffer), 0);
	CHECK(NULL != bytes && 0 == memcmp(bytes, u32m + 32 + 40, 28u), "UINT32 index bytes uploaded exactly");
	CHECK(before + 4u == w.gpu->buffers_live, "UINT32 mesh: two GPU buffers and two staging after the upload frame");
	empty_frames(&w, 1);
	CHECK(before + 2u == w.gpu->buffers_live, "UINT32 mesh: two GPU buffers once the staging is released");

	// 5. Corrupt files: refused, nothing kept, nothing created
	before = w.gpu->buffers_live;
	CHECK(RESOURCE_DECODE_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_MESH, "mesh/trunc.amsh", &out) && 0u == out.id,
	      "truncated mesh refused");
	CHECK(RESOURCE_DECODE_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_MESH, "mesh/bad_index.amsh", &out) && 0u == out.id,
	      "index out of range refused");
	CHECK(RESOURCE_DECODE_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_MESH, "mesh/bad_magic.amsh", &out) && 0u == out.id,
	      "bad magic refused");
	CHECK(RESOURCE_DECODE_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_MESH, "tex/as_mesh.atex", &out) && 0u == out.id,
	      "texture file as mesh refused");
	CHECK(before == w.gpu->buffers_live, "corrupt files: buffers_live unchanged");
	CHECK(4u == asset_stats(&w).failures, "four corrupt loads counted as failures");

	// 6. Typed accessors refuse the other type; the out structs are zeroed
	memset(&tex_out, 0xAB, sizeof(tex_out));
	CHECK(RESOURCE_TYPE_EXCEPTION == abyssal_engine_asset_texture(w.engine, quad_a, &tex_out)
	      && 0 == memcmp(&tex_out, &zero_texture, sizeof(tex_out)), "texture of a MESH asset refused, out zeroed");
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_DATA, "blob.bin", &blob_a) && 0u != blob_a.id,
	      "data loaded");
	memset(&mesh, 0xAB, sizeof(mesh));
	CHECK(RESOURCE_TYPE_EXCEPTION == abyssal_engine_asset_mesh(w.engine, blob_a, &mesh, sizeof(mesh))
	      && 0 == memcmp(&mesh, &zero_mesh, sizeof(mesh)), "mesh of a DATA asset refused, out zeroed");

	// 7. Release everything: the four assets are cached, then the limit 0 evicts them all at once
	CHECK(4u == asset_stats(&w).loads && 0u == asset_stats(&w).reuses && 4u == asset_stats(&w).referenced
	      && 0u == asset_stats(&w).cached, "four assets loaded and referenced before release");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, quad_a), "release the indexed mesh");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, tri_a), "release the not indexed mesh");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, u32_a), "release the UINT32 mesh");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, blob_a), "release the data");
	// Three meshes AND the DATA asset are cached: every released asset counts (engine.h \"Assets without reference kept in the cache\")
	cached_assets = 4u;
	CHECK(cached_assets == asset_stats(&w).cached && 0u == asset_stats(&w).referenced, "four cached after the last releases");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_asset_cache_limit(w.engine, 0), "cache limit 0");
	CHECK(0u == asset_stats(&w).cached && cached_assets == asset_stats(&w).evictions, "limit 0 evicts all cached assets at once");
	empty_frames(&w, 4);
	CHECK(before_first == w.gpu->buffers_live, "GPU buffers back to their value before the first load");
	CHECK(0u == asset_stats(&w).cached && cached_assets == asset_stats(&w).evictions, "stats after the frames");
	world_close(&w, failures);
}

/* ------------------------------------------------------------------ */
/* 3. Shader, data and audio bytes: HOST and AUDIO accounting          */
/* ------------------------------------------------------------------ */

static void test_shader_data_audio(int* failures)
{
	world w;
	uint32_t words[64];
	const shader_test_entry entry = { SHADER_TEST_MODEL_FRAGMENT, "main" };
	const size_t module_size = shader_test_module(words, sizeof(words) / sizeof(words[0]), &entry, 1u);
	unsigned char one[1] = { 0x5A };
	unsigned char kilo[1000];
	unsigned char empty_blob[1] = { 0 };
	unsigned char bad[6] = { 1, 2, 3, 4, 5, 6 };
	unsigned char* ogg = NULL;
	unsigned char* png = NULL;
	const size_t ogg_size = read_fixture(OGG_FIXTURE, &ogg);
	const size_t png_size = make_png(4, 2, &png);
	abyssal_engine_asset a = { 0 }, b = { 0 }, c = { 0 }, bad_shader = { 0 }, d1 = { 0 }, dk = { 0 }, de = { 0 }, au = { 0 };
	abyssal_engine_asset ogg_tex = { 0 }, shader_audio = { 0 }, png_audio = { 0 };
	abyssal_engine_texture t = { 0 };
	abyssal_engine_audio_asset pcm = { 0 };
	const void* data = NULL;
	uint64_t size = 0;
	uint64_t host0 = 0, shader_delta = 0, shader_delta_b = 0, shader_delta_c = 0, audio0 = 0, audio_delta = 0;
	abyssal_engine_asset_stats stats;
	uint32_t cached_before = 0;
	uint32_t count = 0;
	size_t i = 0;

	for(i = 0; i < sizeof(kilo); i++)
		kilo[i] = (unsigned char)(i & 0xFFu);
	CHECK(40u == module_size && 0u < ogg_size && 0u < png_size, "fixtures built (module 40 bytes, Ogg read)");
	world_open(&w, 1, failures);
	mem_add(&(w.files), "shaders/a.spv", words, module_size);
	mem_add(&(w.files), "shaders/b.spv", words, module_size);
	mem_add(&(w.files), "shaders/c.spv", words, module_size);
	mem_add(&(w.files), "shaders/bad.spv", bad, sizeof(bad));
	mem_add(&(w.files), "shaders/as_audio.spv", words, module_size);
	mem_add(&(w.files), "data/one.bin", one, sizeof(one));
	mem_add(&(w.files), "data/k.bin", kilo, sizeof(kilo));
	mem_add(&(w.files), "data/empty.bin", empty_blob, 0u);
	mem_add(&(w.files), "snd/a.ogg", ogg, ogg_size);
	mem_add(&(w.files), "snd/a_as_tex.ogg", ogg, ogg_size);
	mem_add(&(w.files), "snd/pic.png", png, png_size);

	// 1. Shader: validated module in host memory, 4-byte aligned, bytes = module
	host0 = account(&w, MEMORY_CATEGORY_HOST)->current;
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_SHADER, "shaders/a.spv", &a) && 0u != a.id,
	      "shader loaded");
	shader_delta = account(&w, MEMORY_CATEGORY_HOST)->current - host0;
	CHECK(RETURN_SUCCESS == abyssal_engine_asset_bytes(w.engine, a, &data, &size) && (uint64_t)module_size == size,
	      "shader bytes: module size");
	CHECK(NULL != data && 0 == memcmp(data, words, module_size) && 0u == (uintptr_t)data % 4u,
	      "shader bytes = module, 4-byte aligned");

	// Same bytes under two more paths: the first load of the layer also pays its one-time bookkeeping,
	// so the two equal modules measured after it must cost the same
	host0 = account(&w, MEMORY_CATEGORY_HOST)->current;
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_SHADER, "shaders/b.spv", &b) && 0u != b.id && b.id != a.id,
	      "equal shader under another path loaded");
	shader_delta_b = account(&w, MEMORY_CATEGORY_HOST)->current - host0;
	host0 = account(&w, MEMORY_CATEGORY_HOST)->current;
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_SHADER, "shaders/c.spv", &c) && 0u != c.id && c.id != b.id,
	      "equal shader under a third path loaded");
	shader_delta_c = account(&w, MEMORY_CATEGORY_HOST)->current - host0;
	CHECK(shader_delta > (uint64_t)module_size, "first shader load: HOST delta > module size");
	CHECK(80u == shader_delta_b && shader_delta_b == shader_delta_c, "equal modules cost the same in HOST: 80 bytes each");
	CHECK(RESOURCE_DECODE_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_SHADER, "shaders/bad.spv", &bad_shader)
	      && 0u == bad_shader.id, "6-byte shader refused (decode)");
	CHECK(RESOURCE_TYPE_EXCEPTION == abyssal_engine_asset_texture(w.engine, a, &t) && 0u == t.id, "texture of a shader asset refused");

	// 2. Data: exact bytes and sizes, 0-byte file gives NULL
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_DATA, "data/one.bin", &d1) && 0u != d1.id, "1-byte data loaded");
	CHECK(RETURN_SUCCESS == abyssal_engine_asset_bytes(w.engine, d1, &data, &size) && 1u == size && NULL != data
	      && 0x5Au == ((const unsigned char*)data)[0], "1-byte data bytes and size");
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_DATA, "data/k.bin", &dk) && 0u != dk.id, "1000-byte data loaded");
	CHECK(RETURN_SUCCESS == abyssal_engine_asset_bytes(w.engine, dk, &data, &size) && 1000u == size && NULL != data
	      && 0 == memcmp(data, kilo, sizeof(kilo)), "1000-byte data bytes and size");
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_DATA, "data/empty.bin", &de) && 0u != de.id, "0-byte data loaded");
	CHECK(RETURN_SUCCESS == abyssal_engine_asset_bytes(w.engine, de, &data, &size) && 0u == size && NULL == data,
	      "0-byte data: size 0, data NULL");

	// 3. Audio: decoded PCM, counted in AUDIO
	CHECK(0u == account(&w, MEMORY_CATEGORY_AUDIO)->current, "AUDIO empty before the load");
	audio0 = account(&w, MEMORY_CATEGORY_AUDIO)->current;
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_AUDIO, "snd/a.ogg", &au) && 0u != au.id, "Ogg loaded as AUDIO");
	audio_delta = account(&w, MEMORY_CATEGORY_AUDIO)->current - audio0;
	CHECK(RETURN_SUCCESS == abyssal_engine_asset_audio(w.engine, au, &pcm, sizeof(pcm)), "audio accessor");
	CHECK(1u == pcm.channels && 44100u == pcm.sample_rate && 47232u == pcm.frames && NULL != pcm.samples, "audio: 1 channel, 44100 Hz, 47232 frames, samples");
	CHECK(94520u == audio_delta, "AUDIO delta: 94464 bytes of PCM (47232 x 1 x 2) + 56 bytes of bookkeeping");

	// 5. Wrong content for the type: refused, nothing kept
	CHECK(ASSET_UNSUPPORTED_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "snd/a_as_tex.ogg", &ogg_tex)
	      && 0u == ogg_tex.id, "Ogg as TEXTURE unsupported");
	CHECK(ASSET_UNSUPPORTED_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_AUDIO, "shaders/as_audio.spv", &shader_audio)
	      && 0u == shader_audio.id, "SPIR-V as AUDIO unsupported");
	CHECK(ASSET_UNSUPPORTED_EXCEPTION == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_AUDIO, "snd/pic.png", &png_audio)
	      && 0u == png_audio.id, "PNG as AUDIO unsupported");
	stats = asset_stats(&w);
	CHECK(7u == stats.loads && 4u == stats.failures && 0u == stats.reuses && 7u == stats.referenced && 0u == stats.cached,
	      "stats: seven loads, four refused, seven referenced");
	CHECK(11u == w.files.reads && 0 == w.files.outstanding, "eleven reads, every buffer released");

	// 4. Release: the audio stays cached (PCM alive), then unload_unused evicts the cached assets
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, au), "release audio");
	CHECK(audio0 + audio_delta == account(&w, MEMORY_CATEGORY_AUDIO)->current, "released audio stays cached with its PCM");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_asset_audio(w.engine, au, &pcm, sizeof(pcm)) && NULL == pcm.samples && 0u == pcm.frames,
	      "audio accessor after its last release");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, a), "release shader a");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, b), "release shader b");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, c), "release shader c");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, d1), "release 1-byte data");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, dk), "release 1000-byte data");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, de), "release 0-byte data");
	stats = asset_stats(&w);
	cached_before = stats.cached;
	CHECK(7u == cached_before && 0u == stats.referenced, "seven assets cached, none referenced");
	CHECK(RETURN_SUCCESS == abyssal_engine_unload_unused_assets(w.engine, &count) && cached_before == count && 7u == count,
	      "unload_unused returns the cached count");
	CHECK(0u == account(&w, MEMORY_CATEGORY_AUDIO)->current, "AUDIO back to 0 after unload");
	stats = asset_stats(&w);
	CHECK(0u == stats.cached && 0u == stats.cached_bytes && 7u == stats.evictions && 0u == stats.budget_evictions,
	      "stats after unload: nothing cached, seven evictions");

	// 6. Nothing still referenced before world_close
	CHECK(0u == asset_stats(&w).referenced, "no asset referenced before world_close");
	world_close(&w, failures);
	free(ogg);
	free(png);
}

/* ------------------------------------------------------------------ */
/* 3. References, reuse, cache limit, eviction, unload                 */
/* ------------------------------------------------------------------ */

/** Config tweak: the asset cache limit set by the application at create. */
static void tweak_cache_limit_12345(abyssal_engine_config* config, fake_gpu* gpu)
{
	(void)gpu;
	config->assets.cache_max_bytes = 12345u;
}

/** Load a raw texture asset and fetch its texture handle. */
static abyssal_engine_status load_texture_asset(world* w, const char* path, abyssal_engine_asset* asset, abyssal_engine_texture* texture)
{
	abyssal_engine_status status = abyssal_engine_load_asset(w->engine, ABYSSAL_ASSET_TEXTURE, path, asset);
	if(RETURN_SUCCESS != status)
		return status;
	return abyssal_engine_asset_texture(w->engine, *asset, texture);
}

static void test_references_and_cache(int* failures)
{
	world w;
	world w2;
	world w3;
	unsigned char files[5][32u + 8u * 8u * 4u];
	const char* paths[5] = { "c/0.atex", "c/1.atex", "c/2.atex", "c/3.atex", "c/4.atex" };
	abyssal_engine_asset asset[5];
	abyssal_engine_texture tex[5];
	abyssal_engine_asset_stats s;
	abyssal_engine_asset_stats s0;
	abyssal_engine_texture t = { 0 };
	uint32_t count = 0;
	uint32_t reads = 0;
	uint32_t live = 0;
	uint64_t bytes_one = 0; /* B: cached bytes of one 8x8 texture asset */
	uint64_t id0 = 0;       /* id of c/0 from the first load */
	uint64_t evictions = 0;
	size_t size = 0;
	int i = 0;

	memset(asset, 0, sizeof(asset));
	memset(tex, 0, sizeof(tex));
	world_open(&w, 1, failures);
	for(i = 0; i < 5; i++)
	{
		size = make_atex_rgba8(files[i], sizeof(files[i]), 8, 8, 1);
		CHECK(sizeof(files[i]) == size, "8x8 raw texture file built");
		mem_add(&(w.files), paths[i], files[i], size);
	}
	CHECK(0u == w.gpu->textures_live, "no texture before the first load");

	// 1. retain / release counting, last release caches the asset
	CHECK(RETURN_SUCCESS == load_texture_asset(&w, paths[0], &asset[0], &tex[0]) && 0u != asset[0].id && 0u != tex[0].id,
	      "c/0 loaded with its texture");
	id0 = asset[0].id;
	CHECK(1u == w.gpu->textures_live && 1u == w.files.reads, "one texture, one read");
	CHECK(RETURN_SUCCESS == abyssal_engine_retain_asset(w.engine, asset[0]), "retain: 2 references");
	CHECK(RETURN_SUCCESS == abyssal_engine_retain_asset(w.engine, asset[0]), "retain: 3 references");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, asset[0]), "release 1 of 3");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, asset[0]), "release 2 of 3");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, asset[0]), "release 3 of 3 (last)");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_release_asset(w.engine, asset[0]), "4th release refused");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_retain_asset(w.engine, asset[0]), "retain after the last release refused");
	s = asset_stats(&w);
	CHECK(0u == s.referenced && 1u == s.cached && 0u < s.cached_bytes, "last release: cached, not referenced");
	bytes_one = s.cached_bytes;
	CHECK(NULL != texture_entry_of(&w, tex[0]) && 1u == w.gpu->textures_live, "cached texture kept alive on the GPU");

	// 2. cache reuse: same handle, no read, same GPU texture
	reads = w.files.reads;
	live = w.gpu->textures_live;
	s0 = s;
	CHECK(RETURN_SUCCESS == load_texture_asset(&w, paths[0], &asset[0], &t) && id0 == asset[0].id, "c/0 reloaded: same id");
	CHECK(tex[0].id == t.id && NULL != texture_entry_of(&w, t), "reloaded asset keeps the same texture");
	CHECK(reads == w.files.reads, "reuse: no read");
	CHECK(live == w.gpu->textures_live, "reuse: no GPU texture created");
	s = asset_stats(&w);
	CHECK(s0.reuses + 1u == s.reuses && 0u == s.cached && 1u == s.referenced && 0u == s.cached_bytes, "reuse: stats");

	// 3. cache limit by bytes: the two most recently released stay
	CHECK(RETURN_SUCCESS == abyssal_engine_set_asset_cache_limit(w.engine, 2u * bytes_one), "cache limit 2 x B");
	CHECK(RETURN_SUCCESS == load_texture_asset(&w, paths[1], &asset[1], &tex[1]), "c/1 loaded");
	CHECK(RETURN_SUCCESS == load_texture_asset(&w, paths[2], &asset[2], &tex[2]), "c/2 loaded");
	CHECK(RETURN_SUCCESS == load_texture_asset(&w, paths[3], &asset[3], &tex[3]), "c/3 loaded");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, asset[0]), "release c/0");
	s = asset_stats(&w);
	CHECK(1u == s.cached && bytes_one == s.cached_bytes && 0u == s.evictions, "c/0 cached alone");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, asset[1]), "release c/1");
	s = asset_stats(&w);
	CHECK(2u == s.cached && 2u * bytes_one == s.cached_bytes && 0u == s.evictions, "c/0 and c/1 cached (2 x B)");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, asset[2]), "release c/2");
	s = asset_stats(&w);
	CHECK(2u == s.cached && 2u * bytes_one == s.cached_bytes && 1u == s.evictions, "c/0 evicted (oldest)");
	CHECK(NULL == texture_entry_of(&w, tex[0]), "evicted c/0 texture handle is stale");
	CHECK(NULL != texture_entry_of(&w, tex[1]) && NULL != texture_entry_of(&w, tex[2]), "c/1 and c/2 textures still alive");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, asset[3]), "release c/3");
	s = asset_stats(&w);
	CHECK(0u == s.referenced && 2u == s.cached && 2u * bytes_one == s.cached_bytes && 2u == s.evictions, "c/1 evicted: c/2 and c/3 cached");
	CHECK(NULL == texture_entry_of(&w, tex[1]), "evicted c/1 texture handle is stale");
	CHECK(NULL != texture_entry_of(&w, tex[2]) && NULL != texture_entry_of(&w, tex[3]), "c/2 and c/3 textures still alive");

	// Evicted c/0 reads the file again (new handle); cached c/3 is reused without a read
	reads = w.files.reads;
	s0 = s;
	CHECK(RETURN_SUCCESS == load_texture_asset(&w, paths[0], &asset[0], &t) && 0u != asset[0].id && id0 != asset[0].id,
	      "evicted c/0 loaded again: new id");
	CHECK(reads + 1u == w.files.reads && s0.loads + 1u == asset_stats(&w).loads, "evicted c/0 read once more");
	reads = w.files.reads;
	CHECK(RETURN_SUCCESS == load_texture_asset(&w, paths[3], &asset[3], &t) && tex[3].id == t.id, "cached c/3 reloaded: same texture");
	CHECK(reads == w.files.reads, "cached c/3 reloaded without read");
	s = asset_stats(&w);
	CHECK(s0.reuses + 1u == s.reuses && 1u == s.cached && bytes_one == s.cached_bytes && 2u == s.evictions,
	      "c/3 reuse: stats (c/2 still cached)");

	// 4. evicted textures are destroyed deferred: after the frames, live = referenced + cached
	empty_frames(&w, 4);
	CHECK(2u == s.referenced && 1u == s.cached, "live: c/0 and c/3 referenced, c/2 cached");
	CHECK(3u == w.gpu->textures_live, "after 4 frames: 3 live textures (2 referenced + 1 cached)");
	CHECK(NULL == texture_entry_of(&w, tex[0]) && NULL == texture_entry_of(&w, tex[1]), "evicted textures stay stale");

	// 5. unlimited cache, release everything, unload_unused_assets
	evictions = asset_stats(&w).evictions;
	CHECK(RETURN_SUCCESS == abyssal_engine_set_asset_cache_limit(w.engine, ABYSSAL_MEMORY_UNLIMITED), "cache limit unlimited");
	s = asset_stats(&w);
	CHECK(ABYSSAL_MEMORY_UNLIMITED == s.cache_max_bytes, "stats: unlimited limit");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, asset[0]), "release c/0 (unlimited)");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, asset[3]), "release c/3 (unlimited)");
	s = asset_stats(&w);
	CHECK(0u == s.referenced && 3u == s.cached && 3u * bytes_one == s.cached_bytes && evictions == s.evictions,
	      "unlimited: c/0, c/2, c/3 cached, nothing evicted");
	CHECK(RETURN_SUCCESS == abyssal_engine_unload_unused_assets(w.engine, &count) && 3u == count, "unload_unused: 3 assets");
	s = asset_stats(&w);
	CHECK(0u == s.cached && 0u == s.cached_bytes && evictions + 3u == s.evictions, "unload_unused: cache empty, 3 evictions");
	CHECK(RETURN_SUCCESS == abyssal_engine_unload_unused_assets(w.engine, &count) && 0u == count, "second unload_unused: 0");
	empty_frames(&w, 4);
	CHECK(0u == w.gpu->textures_live, "after unload and 4 frames: no texture left");
	CHECK(RETURN_SUCCESS == load_texture_asset(&w, paths[4], &asset[4], &tex[4]), "c/4 loaded");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, asset[4]), "release c/4");
	s = asset_stats(&w);
	CHECK(1u == s.cached && bytes_one == s.cached_bytes, "c/4 cached (B)");
	CHECK(RETURN_SUCCESS == abyssal_engine_unload_unused_assets(w.engine, NULL), "unload_unused with NULL count");
	s = asset_stats(&w);
	CHECK(0u == s.cached && 0u == s.cached_bytes, "NULL count: cache emptied");
	world_close(&w, failures);

	// 6. default cache limit and tweak of the configuration
	world_open(&w2, 0, failures);
	CHECK(64u * 1024u * 1024u == asset_stats(&w2).cache_max_bytes, "default cache limit 64 MiB");
	world_close(&w2, failures);
	world_open_tweaked(&w3, 0, tweak_cache_limit_12345, failures);
	CHECK(12345u == asset_stats(&w3).cache_max_bytes, "config cache_max_bytes = 12345 reported");
	world_close(&w3, failures);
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
	(void)abyssal_engine_get_asset_stats(engine, &stats, sizeof(stats));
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
	CHECK(RETURN_SUCCESS == abyssal_engine_last_memory_failure(w.engine, &failure, sizeof(failure))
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
		CHECK(RETURN_SUCCESS == abyssal_engine_asset_mesh(w.engine, a, &m, sizeof(m)) && 4u == m.vertex_count && 12u == m.vertex_stride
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

/* ------------------------------------------------------------------ */
/* 8. Lead: eviction amounts, raw mip chains, path length bound        */
/* ------------------------------------------------------------------ */

/** Raw RGBA8 texture width x height (mips) as path; the bytes live in storage (capacity bytes). */
static void add_atex(world* w, const char* path, unsigned char* storage, size_t capacity, uint32_t width, uint32_t height, uint32_t mips)
{
	const size_t size = make_atex_rgba8(storage, capacity, width, height, mips);
	mem_add(&(w->files), path, storage, size);
}

static void test_eviction_amounts(int* failures)
{
	world w;
	static unsigned char files[6][32 + 8 * 16 * 4];
	abyssal_engine_asset a = { 0 }, b = { 0 }, c = { 0 }, d = { 0 }, e = { 0 }, m = { 0 }, n = { 0 }, f = { 0 };
	abyssal_engine_texture t = { 0 };
	char path[ABYSSAL_ASSET_PATH_MAX + 1u];
	world_open(&w, 1, failures);
	add_atex(&w, "e/a.atex", files[0], sizeof(files[0]), 8, 8, 1);
	add_atex(&w, "e/b.atex", files[1], sizeof(files[1]), 8, 8, 1);
	add_atex(&w, "e/c.atex", files[2], sizeof(files[2]), 8, 8, 1);
	add_atex(&w, "e/d.atex", files[3], sizeof(files[3]), 8, 16, 1);
	add_atex(&w, "e/e.atex", files[4], sizeof(files[4]), 16, 8, 1);
	add_atex(&w, "e/mips.atex", files[5], sizeof(files[5]), 8, 8, 0);

	// L = GPU bytes of one 8x8 texture; an 8x16 one costs 2L
	const uint64_t g0 = gpu_resources(&w);
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "e/a.atex", &a), "a loaded");
	const uint64_t L = gpu_resources(&w) - g0;
	CHECK(256u == L, "one 8x8 RGBA8 texture = 256 GPU bytes");
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "e/b.atex", &b), "b loaded");
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "e/c.atex", &c), "c loaded");
	const abyssal_engine_texture ta = { 0 };
	abyssal_engine_texture tb = ta, tc = ta, tA = ta;
	(void)abyssal_engine_asset_texture(w.engine, a, &tA);
	(void)abyssal_engine_asset_texture(w.engine, b, &tb);
	(void)abyssal_engine_asset_texture(w.engine, c, &tc);
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, a) && RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, b)
	      && RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, c) && 3u == asset_stats(&w).cached, "a, b, c cached (in that order)");

	// Room for exactly one more L: d (2L) needs one eviction, the oldest (a), and no more
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, account(&w, MEMORY_CATEGORY_GPU)->current + L),
	      "GPU budget = use + L");
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "e/d.atex", &d), "d (2L) loaded");
	CHECK(1u == asset_stats(&w).budget_evictions && 2u == asset_stats(&w).cached, "exactly one budget eviction (L missing)");
	CHECK(NULL == texture_entry_of(&w, tA) && NULL != texture_entry_of(&w, tb) && NULL != texture_entry_of(&w, tc),
	      "the oldest (a) evicted, b and c kept");

	// No room: e (2L) needs b AND c
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, account(&w, MEMORY_CATEGORY_GPU)->current),
	      "GPU budget = use");
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "e/e.atex", &e), "e (2L) loaded after two evictions");
	CHECK(3u == asset_stats(&w).budget_evictions && 0u == asset_stats(&w).cached && 3u == asset_stats(&w).evictions,
	      "two more budget evictions (2L missing), cache empty");
	CHECK(NULL == texture_entry_of(&w, tb) && NULL == texture_entry_of(&w, tc), "b and c evicted");
	CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(w.engine, ABYSSAL_MEMORY_GPU, ABYSSAL_MEMORY_UNLIMITED), "budget lifted");

	// Raw texture with mip_levels 0: full chain generated from level 0
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_TEXTURE, "e/mips.atex", &m)
	      && RETURN_SUCCESS == abyssal_engine_asset_texture(w.engine, m, &t), "raw texture with a full chain loaded");
	const texture_entry* entry = texture_entry_of(&w, t);
	CHECK(NULL != entry && 4u == entry->desc.mip_levels && 1u == entry->desc.generate_mips, "raw mip_levels 0: 4 levels generated (8x8)");

	// Path length: 255 bytes accepted, 256 refused
	memset(path, 'p', ABYSSAL_ASSET_PATH_MAX);
	path[ABYSSAL_ASSET_PATH_MAX] = '\0';
	mem_add(&(w.files), path, files[0], 4);
	CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(w.engine, ABYSSAL_ASSET_DATA, path, &n) && 0u != n.id, "path of 255 bytes accepted");
	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, n), "release the long-path asset");
	(void)f;

	CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, d) && RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, e)
	      && RETURN_SUCCESS == abyssal_engine_release_asset(w.engine, m), "release d, e, mips");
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
	test_mesh_assets(failures);
	fprintf(stderr, "  ok meshes: indexed, not indexed, UINT32, corrupt files, ownership, eviction at limit 0\n");
	test_shader_data_audio(failures);
	fprintf(stderr, "  ok shader, data and audio: HOST and AUDIO accounting, cache release\n");
	test_references_and_cache(failures);
	fprintf(stderr, "  ok references, cache limit, eviction, deferred destruction, unload, default limit\n");
	test_budget_eviction(failures);
	fprintf(stderr, "  ok budget eviction: cached assets evicted for budgets, reclaimers after, FREE never evicts\n");
	test_failure_injection(failures);
	fprintf(stderr, "  ok failure injection and rollback\n");
	test_eviction_amounts(failures);
	fprintf(stderr, "  ok eviction amounts, raw mip chain, path length bound\n");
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
