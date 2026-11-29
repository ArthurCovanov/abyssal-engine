/**
 * @file    engine_assets.c
 * @brief   Asset layer of an engine instance (see engine_assets.h).
 *
 * @par Français
 *          Couche assets d'une instance (voir engine_assets.h).
 *
 * @note    Abyssal Engine
 */

#include <inttypes.h>
#include <string.h>

#include "core/engine_assets.h"
#include "core/engine_buffers.h"
#include "core/engine_core.h"
#include "core/engine_textures.h"
#include "resources/assets/asset_codecs.h"
#include "resources/assets/asset_formats.h"
#include "resources/manager/resource_manager.h"

/** Header the host-allocator bridge puts before every block of the manager: the size and category the
 *  release needs (resource_allocator.release gets neither). 16 bytes keep the payload 16-aligned. */
typedef struct asset_block_header
{
	uint64_t size;      /**< Bytes requested by the manager / a loader. */
	uint32_t category;  /**< memory_category counted. */
	uint32_t magic;     /**< ASSET_BLOCK_MAGIC. */
} asset_block_header;

#define ASSET_BLOCK_MAGIC 0x41424C4Bu /* "ABLK" */
#define ASSET_BLOCK_ALIGNMENT 16u

_Static_assert(sizeof(asset_block_header) == ASSET_BLOCK_ALIGNMENT, "bridge header keeps blocks 16-aligned");

struct engine_assets
{
	abyssal_engine* engine;              /**< Owner. */
	resource_manager* manager;           /**< The asset cache (handles, refcounts, LRU, path index). */
	abyssal_engine_file_source source;   /**< Copy of config.assets.source. */
	void* read_data;                     /**< Buffer of the read in progress (one at a time: the manager */
	size_t read_size;                    /**< frees it right after decode), for source.release's size. */
	resource_loader image_codec;         /**< PNG decoder of this build (decode + destroy only). */
	resource_loader audio_codec;         /**< Ogg Vorbis decoder of this build (decode + destroy only). */
	uint32_t alloc_category;             /**< Category of the next bridge allocations (HOST, AUDIO in audio decode). */
	uint64_t cache_max_bytes;            /**< Cache limit (ABYSSAL_MEMORY_UNLIMITED = none). */
	uint64_t loads, reuses, failures, evictions, budget_evictions;
};

/** CPU object of a TEXTURE between decode and finalize. */
typedef struct asset_texture_cpu
{
	abyssal_engine_texture_desc desc;    /**< initial_data points into image or just after this struct. */
	resource_image* image;               /**< PNG decode result (destroyed with the codec), NULL for raw. */
} asset_texture_cpu;

/** CPU object of a MESH between decode and finalize: the parsed view, bytes copied just after it. */
typedef struct asset_mesh_cpu
{
	asset_mesh_file file;
} asset_mesh_cpu;

/* Payloads of LOADED entries */
typedef struct asset_texture_payload
{
	abyssal_engine_texture texture;
} asset_texture_payload;

typedef struct asset_mesh_payload
{
	abyssal_engine_mesh_asset mesh;
} asset_mesh_payload;

/** Bytes of a struct rounded up so a trailing copy is 16-aligned. */
static size_t aligned_head(size_t size)
{
	return (size + (ASSET_BLOCK_ALIGNMENT - 1u)) & ~(size_t)(ASSET_BLOCK_ALIGNMENT - 1u);
}

static engine_assets* assets_of(const abyssal_engine* engine)
{
	return engine->assets;
}

/* ------------------------------------------------------------------ */
/* Bridges: allocator, file system, log                                */
/* ------------------------------------------------------------------ */

static void* bridge_alloc(void* user, size_t size)
{
	engine_assets* assets = (engine_assets*)user;
	if(size > SIZE_MAX - sizeof(asset_block_header))
		return NULL;
	asset_block_header* header = (asset_block_header*)engine_memory_alloc(
		&(assets->engine->memory), (memory_category)assets->alloc_category, size + sizeof(asset_block_header), ASSET_BLOCK_ALIGNMENT);
	if(NULL == header)
		return NULL;
	header->size = size;
	header->category = assets->alloc_category;
	header->magic = ASSET_BLOCK_MAGIC;
	return header + 1;
}

static void bridge_release(void* user, void* pointer)
{
	engine_assets* assets = (engine_assets*)user;
	if(NULL == pointer)
		return;
	asset_block_header* header = ((asset_block_header*)pointer) - 1;
	header->magic = 0;
	engine_memory_free(&(assets->engine->memory), (memory_category)header->category, header,
	                   (size_t)header->size + sizeof(asset_block_header), ASSET_BLOCK_ALIGNMENT);
}

static AbyssalReturnCode bridge_read(void* user, const char* path, void** data, size_t* size)
{
	engine_assets* assets = (engine_assets*)user;
	*data = NULL;
	*size = 0;
	abyssal_engine_status status = assets->source.read(assets->source.user, path, data, size);
	if(RETURN_SUCCESS != status)
	{
		*data = NULL;
		*size = 0;
		return status;
	}
	assets->read_data = *data;
	assets->read_size = *size;
	return RETURN_SUCCESS;
}

static void bridge_free_data(void* user, void* data)
{
	engine_assets* assets = (engine_assets*)user;
	const size_t size = (data == assets->read_data) ? assets->read_size : 0u;
	assets->read_data = NULL;
	assets->read_size = 0;
	assets->source.release(assets->source.user, data, size);
}

static void bridge_log(void* user, resource_log_level level, const char* message)
{
	engine_assets* assets = (engine_assets*)user;
	engine_log(assets->engine, (abyssal_engine_log_level)level, "asset layer: %s", message);
}

/* ------------------------------------------------------------------ */
/* Handles                                                             */
/* ------------------------------------------------------------------ */

static abyssal_engine_asset public_handle(resource_handle handle)
{
	abyssal_engine_asset asset;
	asset.id = (uint64_t)handle.index | ((uint64_t)handle.generation << 32);
	return asset;
}

static resource_handle manager_handle(abyssal_engine_asset asset)
{
	resource_handle handle;
	handle.index = (uint32_t)(asset.id & 0xFFFFFFFFu);
	handle.generation = (uint32_t)(asset.id >> 32);
	return handle;
}

/** The handle when it names an asset the caller still references (LOADED, refcount > 0). */
static int referenced(const engine_assets* assets, abyssal_engine_asset asset, resource_handle* handle)
{
	if(NULL == assets)
		return 0;
	*handle = manager_handle(asset);
	return resource_handle_is_set(*handle) && RES_LOADED == resource_state_of(assets->manager, *handle)
	       && 0u < resource_refcount(assets->manager, *handle);
}

/** Payload of a referenced asset of resource type type: RETURN_SUCCESS, RESOURCE_INVALID_HANDLE_EXCEPTION,
 *  RESOURCE_TYPE_EXCEPTION. */
static abyssal_engine_status typed_payload(const abyssal_engine* engine, abyssal_engine_asset asset, resource_type type,
                                           const void** payload)
{
	resource_handle handle;
	const engine_assets* assets = assets_of(engine);
	*payload = NULL;
	if(!referenced(assets, asset, &handle))
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	if(type != resource_type_of(assets->manager, handle))
		return RESOURCE_TYPE_EXCEPTION;
	*payload = resource_get(assets->manager, handle);
	return (NULL != *payload) ? RETURN_SUCCESS : RESOURCE_INVALID_HANDLE_EXCEPTION;
}

/* ------------------------------------------------------------------ */
/* TEXTURE loader                                                      */
/* ------------------------------------------------------------------ */

static AbyssalReturnCode texture_decode(void* user, resource_loader_ctx* ctx, const void* bytes, size_t size, void** cpu_out)
{
	engine_assets* assets = (engine_assets*)user;
	asset_texture_cpu* cpu = NULL;
	*cpu_out = NULL;
	if(asset_is_raw_texture(bytes, size))
	{
		asset_texture_file file;
		abyssal_engine_status status = asset_parse_texture_file(bytes, size, &file);
		if(RETURN_SUCCESS != status)
			return status;
		const size_t head = aligned_head(sizeof(asset_texture_cpu));
		if(file.texel_bytes > (uint64_t)(SIZE_MAX - head))
			return RESOURCE_DECODE_EXCEPTION;
		cpu = (asset_texture_cpu*)resource_loader_alloc(ctx, head + (size_t)file.texel_bytes);
		if(NULL == cpu)
			return MEMORY_ALLOCATION_EXCEPTION;
		memset(cpu, 0, sizeof(*cpu));
		unsigned char* texels = ((unsigned char*)cpu) + head;
		memcpy(texels, file.texels, (size_t)file.texel_bytes);
		cpu->desc.format = file.format;
		cpu->desc.width = file.width;
		cpu->desc.height = file.height;
		cpu->desc.mip_levels = file.mip_levels;
		cpu->desc.generate_mips = (1u != file.mip_levels) ? 1u : 0u;
		cpu->desc.initial_data = texels;
	}
	else if(asset_is_png(bytes, size))
	{
		void* image = NULL;
		AbyssalReturnCode code = assets->image_codec.decode(assets->image_codec.user, ctx, bytes, size, &image);
		if(RETURN_SUCCESS != code || NULL == image)
		{
			if(NULL != image)
				assets->image_codec.destroy(assets->image_codec.user, ctx, image);
			return (RETURN_SUCCESS != code) ? code : RESOURCE_DECODE_EXCEPTION;
		}
		cpu = (asset_texture_cpu*)resource_loader_alloc(ctx, sizeof(asset_texture_cpu));
		if(NULL == cpu)
		{
			assets->image_codec.destroy(assets->image_codec.user, ctx, image);
			return MEMORY_ALLOCATION_EXCEPTION;
		}
		memset(cpu, 0, sizeof(*cpu));
		cpu->image = (resource_image*)image;
		cpu->desc.format = ABYSSAL_FORMAT_RGBA8_SRGB;
		cpu->desc.width = cpu->image->width;
		cpu->desc.height = cpu->image->height;
		cpu->desc.mip_levels = ABYSSAL_TEXTURE_MIP_FULL_CHAIN;
		cpu->desc.generate_mips = (1u < cpu->image->width || 1u < cpu->image->height) ? 1u : 0u;
		cpu->desc.initial_data = cpu->image->pixels;
	}
	else
	{
		return ASSET_UNSUPPORTED_EXCEPTION;
	}
	cpu->desc.usage = ABYSSAL_TEXTURE_USAGE_SAMPLED;
	cpu->desc.size_mode = ABYSSAL_TEXTURE_SIZE_FIXED;
	*cpu_out = cpu;
	return RETURN_SUCCESS;
}

static void texture_destroy_cpu(void* user, resource_loader_ctx* ctx, void* object)
{
	engine_assets* assets = (engine_assets*)user;
	asset_texture_cpu* cpu = (asset_texture_cpu*)object;
	if(NULL != cpu->image)
		assets->image_codec.destroy(assets->image_codec.user, ctx, cpu->image);
	resource_loader_free(ctx, cpu);
}

/** GPU bytes counted for a live texture (0 for an invalid handle). */
static uint64_t texture_bytes(const abyssal_engine* engine, abyssal_engine_texture texture)
{
	uint32_t slot = 0;
	if(!texture_store_find(&(engine->textures), texture, &slot))
		return 0;
	return texture_store_entry(&(engine->textures), slot)->logical_bytes;
}

static AbyssalReturnCode texture_finalize(void* user, resource_loader_ctx* ctx, void* object, void** payload_out)
{
	engine_assets* assets = (engine_assets*)user;
	asset_texture_cpu* cpu = (asset_texture_cpu*)object;
	asset_texture_payload* payload = (asset_texture_payload*)resource_loader_alloc(ctx, sizeof(asset_texture_payload));
	*payload_out = NULL;
	if(NULL == payload)
		return MEMORY_ALLOCATION_EXCEPTION;
	cpu->desc.debug_name = resource_loader_path(ctx);
	abyssal_engine_status status = engine_core_create_texture(assets->engine, &(cpu->desc), &(payload->texture));
	if(RETURN_SUCCESS != status)
	{
		resource_loader_free(ctx, payload);
		return status;
	}
	uint32_t slot = 0;
	if(texture_store_find(&(assets->engine->textures), payload->texture, &slot))
		texture_store_entry(&(assets->engine->textures), slot)->asset_owned = 1;
	resource_loader_set_memory(ctx, sizeof(asset_texture_payload) + sizeof(asset_block_header),
	                           (size_t)texture_bytes(assets->engine, payload->texture));
	*payload_out = payload;
	return RETURN_SUCCESS;
}

static void texture_destroy(void* user, resource_loader_ctx* ctx, void* object)
{
	engine_assets* assets = (engine_assets*)user;
	asset_texture_payload* payload = (asset_texture_payload*)object;
	(void)engine_core_destroy_texture(assets->engine, payload->texture); // deferred / différée
	resource_loader_free(ctx, payload);
}

/* ------------------------------------------------------------------ */
/* MESH loader                                                         */
/* ------------------------------------------------------------------ */

static AbyssalReturnCode mesh_decode(void* user, resource_loader_ctx* ctx, const void* bytes, size_t size, void** cpu_out)
{
	asset_mesh_file file;
	(void)user;
	*cpu_out = NULL;
	abyssal_engine_status status = asset_parse_mesh_file(bytes, size, &file);
	if(RETURN_SUCCESS != status)
		return status;
	// Vertices then indices copied after the view (the file bytes are freed after decode)
	// Sommets puis indices copiés après la vue (les octets du fichier sont libérés après decode)
	const size_t head = aligned_head(sizeof(asset_mesh_cpu));
	const size_t vertex_bytes = (size_t)file.vertex_bytes;
	const size_t index_bytes = (size_t)file.index_bytes;
	asset_mesh_cpu* cpu = (asset_mesh_cpu*)resource_loader_alloc(ctx, head + vertex_bytes + index_bytes);
	if(NULL == cpu)
		return MEMORY_ALLOCATION_EXCEPTION;
	unsigned char* copy = ((unsigned char*)cpu) + head;
	memcpy(copy, file.vertices, vertex_bytes);
	if(0u < index_bytes)
		memcpy(copy + vertex_bytes, file.indices, index_bytes);
	cpu->file = file;
	cpu->file.vertices = copy;
	cpu->file.indices = (0u < index_bytes) ? copy + vertex_bytes : NULL;
	*cpu_out = cpu;
	return RETURN_SUCCESS;
}

static void mesh_destroy_cpu(void* user, resource_loader_ctx* ctx, void* object)
{
	(void)user;
	resource_loader_free(ctx, object);
}

static uint64_t buffer_bytes(const abyssal_engine* engine, abyssal_engine_buffer buffer)
{
	uint32_t slot = 0;
	if(!buffer_store_find(&(engine->buffers), buffer, &slot))
		return 0;
	return buffer_store_entry(&(engine->buffers), slot)->logical_bytes;
}

static void mark_buffer_owned(abyssal_engine* engine, abyssal_engine_buffer buffer)
{
	uint32_t slot = 0;
	if(buffer_store_find(&(engine->buffers), buffer, &slot))
		buffer_store_entry(&(engine->buffers), slot)->asset_owned = 1;
}

static AbyssalReturnCode mesh_finalize(void* user, resource_loader_ctx* ctx, void* object, void** payload_out)
{
	engine_assets* assets = (engine_assets*)user;
	const asset_mesh_cpu* cpu = (const asset_mesh_cpu*)object;
	abyssal_engine_buffer_desc desc;
	*payload_out = NULL;
	asset_mesh_payload* payload = (asset_mesh_payload*)resource_loader_alloc(ctx, sizeof(asset_mesh_payload));
	if(NULL == payload)
		return MEMORY_ALLOCATION_EXCEPTION;
	memset(payload, 0, sizeof(*payload));
	memset(&desc, 0, sizeof(desc));
	desc.size = cpu->file.vertex_bytes;
	desc.usage = ABYSSAL_BUFFER_USAGE_VERTEX;
	desc.update_rate = ABYSSAL_UPDATE_STATIC;
	desc.initial_data = cpu->file.vertices;
	desc.debug_name = resource_loader_path(ctx);
	abyssal_engine_status status = engine_core_create_buffer(assets->engine, &desc, &(payload->mesh.vertex_buffer));
	if(RETURN_SUCCESS == status && 0u < cpu->file.index_count)
	{
		desc.size = cpu->file.index_bytes;
		desc.usage = ABYSSAL_BUFFER_USAGE_INDEX;
		desc.initial_data = cpu->file.indices;
		status = engine_core_create_buffer(assets->engine, &desc, &(payload->mesh.index_buffer));
		if(RETURN_SUCCESS != status) // rollback: the vertex buffer was never used / jamais utilisé
			(void)engine_core_destroy_buffer(assets->engine, payload->mesh.vertex_buffer);
	}
	if(RETURN_SUCCESS != status)
	{
		resource_loader_free(ctx, payload);
		return status;
	}
	mark_buffer_owned(assets->engine, payload->mesh.vertex_buffer);
	mark_buffer_owned(assets->engine, payload->mesh.index_buffer);
	payload->mesh.vertex_stride = cpu->file.vertex_stride;
	payload->mesh.vertex_count = cpu->file.vertex_count;
	payload->mesh.index_count = cpu->file.index_count;
	payload->mesh.index_type = cpu->file.index_type;
	resource_loader_set_memory(ctx, sizeof(asset_mesh_payload) + sizeof(asset_block_header),
	                           (size_t)(buffer_bytes(assets->engine, payload->mesh.vertex_buffer)
	                                    + buffer_bytes(assets->engine, payload->mesh.index_buffer)));
	*payload_out = payload;
	return RETURN_SUCCESS;
}

static void mesh_destroy(void* user, resource_loader_ctx* ctx, void* object)
{
	engine_assets* assets = (engine_assets*)user;
	asset_mesh_payload* payload = (asset_mesh_payload*)object;
	(void)engine_core_destroy_buffer(assets->engine, payload->mesh.vertex_buffer);
	if(0u != payload->mesh.index_buffer.id)
		(void)engine_core_destroy_buffer(assets->engine, payload->mesh.index_buffer);
	resource_loader_free(ctx, payload);
}

/* ------------------------------------------------------------------ */
/* AUDIO loader: the codec, with its PCM counted in AUDIO              */
/* ------------------------------------------------------------------ */

static AbyssalReturnCode audio_decode(void* user, resource_loader_ctx* ctx, const void* bytes, size_t size, void** cpu_out)
{
	engine_assets* assets = (engine_assets*)user;
	*cpu_out = NULL;
	if(!asset_is_ogg(bytes, size))
		return ASSET_UNSUPPORTED_EXCEPTION;
	assets->alloc_category = (uint32_t)MEMORY_CATEGORY_AUDIO;
	AbyssalReturnCode code = assets->audio_codec.decode(assets->audio_codec.user, ctx, bytes, size, cpu_out);
	assets->alloc_category = (uint32_t)MEMORY_CATEGORY_HOST;
	return code;
}

static void audio_destroy(void* user, resource_loader_ctx* ctx, void* object)
{
	engine_assets* assets = (engine_assets*)user;
	assets->audio_codec.destroy(assets->audio_codec.user, ctx, object); // the header knows AUDIO / l'en-tête connaît AUDIO
}

/* ------------------------------------------------------------------ */
/* Registration                                                        */
/* ------------------------------------------------------------------ */

static resource_type resource_type_for(abyssal_engine_asset_type type)
{
	switch(type)
	{
		case ABYSSAL_ASSET_TEXTURE:
			return RES_TEXTURE;
		case ABYSSAL_ASSET_MESH:
			return RES_MODEL;
		case ABYSSAL_ASSET_SHADER:
			return RES_SHADER;
		case ABYSSAL_ASSET_AUDIO:
			return RES_AUDIO;
		case ABYSSAL_ASSET_DATA:
			return RES_DATA;
		default:
			return RES_NONE;
	}
}

static abyssal_engine_status register_loaders(engine_assets* assets)
{
	resource_loader loaders[5];
	uint32_t i = 0;
	memset(loaders, 0, sizeof(loaders));
	loaders[0].type = RES_TEXTURE;
	loaders[0].name = "texture";
	loaders[0].decode = texture_decode;
	loaders[0].finalize = texture_finalize;
	loaders[0].destroy_cpu = texture_destroy_cpu;
	loaders[0].destroy = texture_destroy;
	loaders[1].type = RES_MODEL;
	loaders[1].name = "mesh";
	loaders[1].decode = mesh_decode;
	loaders[1].finalize = mesh_finalize;
	loaders[1].destroy_cpu = mesh_destroy_cpu;
	loaders[1].destroy = mesh_destroy;
	loaders[2].type = RES_AUDIO;
	loaders[2].name = "audio";
	loaders[2].decode = audio_decode;
	loaders[2].destroy = audio_destroy;
	for(i = 0; i < 3u; i++)
		loaders[i].user = assets;
	resource_loader_shader(&loaders[3]);
	resource_loader_data(&loaders[4]);
	for(i = 3; i < 5u; i++)
		loaders[i].make_placeholder = NULL; // a failed load is returned, never replaced / jamais remplacé
	for(i = 0; i < 5u; i++)
	{
		AbyssalReturnCode code = resource_manager_register_loader(assets->manager, &loaders[i]);
		if(RETURN_SUCCESS != code)
			return code;
	}
	return RETURN_SUCCESS;
}

/* ------------------------------------------------------------------ */
/* Lifetime                                                            */
/* ------------------------------------------------------------------ */

abyssal_engine_status engine_assets_create(abyssal_engine* engine)
{
	const abyssal_engine_asset_config* config = &(engine->config.assets);
	resource_manager_config manager_config;
	engine_assets* assets = (engine_assets*)engine_memory_alloc(&(engine->memory), MEMORY_CATEGORY_HOST, sizeof(engine_assets),
	                                                            ENGINE_MEMORY_DEFAULT_ALIGNMENT);
	if(NULL == assets)
		return MEMORY_ALLOCATION_EXCEPTION;
	memset(assets, 0, sizeof(*assets));
	assets->engine = engine;
	assets->source = config->source;
	assets->alloc_category = (uint32_t)MEMORY_CATEGORY_HOST;
	assets->cache_max_bytes = (0u == config->cache_max_bytes) ? engine->tuning.asset_cache_max_bytes : config->cache_max_bytes;
	asset_codec_image(&(assets->image_codec));
	asset_codec_audio(&(assets->audio_codec));

	resource_manager_config_init(&manager_config);
	manager_config.fs.user = assets;
	manager_config.fs.read_all = bridge_read;
	manager_config.fs.free_data = bridge_free_data;
	manager_config.allocator.user = assets;
	manager_config.allocator.alloc = bridge_alloc;
	manager_config.allocator.release = bridge_release;
	manager_config.log = bridge_log;
	manager_config.log_user = assets;
	manager_config.mode = ASSET_MODE_PROD; // paths declared by load, one type each / chemins déclarés au chargement
	abyssal_engine_status status = resource_manager_init(&manager_config, &(assets->manager));
	if(RETURN_SUCCESS == status)
	{
		engine->assets = assets;
		status = register_loaders(assets);
	}
	if(RETURN_SUCCESS != status)
	{
		resource_manager_shutdown(assets->manager);
		engine->assets = NULL;
		engine_memory_free(&(engine->memory), MEMORY_CATEGORY_HOST, assets, sizeof(engine_assets), ENGINE_MEMORY_DEFAULT_ALIGNMENT);
		return status;
	}
	return RETURN_SUCCESS;
}

void engine_assets_destroy(abyssal_engine* engine)
{
	engine_assets* assets = assets_of(engine);
	if(NULL == assets)
		return;
	resource_manager_shutdown(assets->manager); // leaks listed, payloads destroyed / fuites listées
	engine->assets = NULL;
	engine_memory_free(&(engine->memory), MEMORY_CATEGORY_HOST, assets, sizeof(engine_assets), ENGINE_MEMORY_DEFAULT_ALIGNMENT);
}

/* ------------------------------------------------------------------ */
/* Load, references                                                    */
/* ------------------------------------------------------------------ */

/** Declare path with rtype in the registry (no-op when already declared so); RESOURCE_TYPE_EXCEPTION when it
 *  is declared with another type. */
static abyssal_engine_status declare_path(engine_assets* assets, resource_type rtype, const char* path)
{
	asset_registry* registry = resource_manager_registry(assets->manager);
	const asset_info* info = asset_registry_find_path(registry, path);
	if(NULL != info)
		return (info->type == rtype) ? RETURN_SUCCESS : RESOURCE_TYPE_EXCEPTION;
	return asset_registry_declare(registry, 0u, rtype, path, NULL, 0u);
}

abyssal_engine_status engine_assets_load(abyssal_engine* engine, abyssal_engine_asset_type type, const char* path,
                                         abyssal_engine_asset* out)
{
	engine_assets* assets = assets_of(engine);
	AbyssalReturnInfo info;
	out->id = 0;
	if(NULL == assets)
		return ENGINE_STATE_EXCEPTION;
	const resource_type rtype = resource_type_for(type);
	const size_t length = strlen(path);
	if(RES_NONE == rtype || 0u == length || length > ABYSSAL_ASSET_PATH_MAX)
		return INVALID_PARAMETER_EXCEPTION;
	abyssal_engine_status status = declare_path(assets, rtype, path);
	if(RETURN_SUCCESS != status)
		return status;
	resource_stats before;
	resource_manager_stats(assets->manager, &before);
	resource_handle handle = resource_request(assets->manager, rtype, path, RES_SYNC | RES_NO_FALLBACK);
	if(!resource_handle_is_set(handle))
	{
		(void)resource_manager_last_error(assets->manager, &info, NULL, 0);
		return (RETURN_SUCCESS != info.code) ? info.code : INVALID_PARAMETER_EXCEPTION;
	}
	if(RES_LOADED != resource_state_of(assets->manager, handle))
	{
		// A failed load is not kept: the entry is freed with its only reference / non conservé
		(void)resource_error(assets->manager, handle, &info, NULL, 0);
		(void)resource_release(assets->manager, handle);
		return (RETURN_SUCCESS != info.code) ? info.code : RESOURCE_DECODE_EXCEPTION;
	}
	resource_stats after;
	resource_manager_stats(assets->manager, &after);
	if(after.loads_completed != before.loads_completed)
		assets->loads++;
	else
		assets->reuses++;
	*out = public_handle(handle);
	return RETURN_SUCCESS;
}

void engine_assets_count_failure(abyssal_engine* engine)
{
	if(NULL != assets_of(engine))
		engine->assets->failures++;
}

abyssal_engine_status engine_assets_retain(abyssal_engine* engine, abyssal_engine_asset asset)
{
	resource_handle handle;
	engine_assets* assets = assets_of(engine);
	if(!referenced(assets, asset, &handle))
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	if(UINT32_MAX == resource_refcount(assets->manager, handle))
		return RESOURCE_REFCOUNT_EXCEPTION;
	return resource_retain(assets->manager, handle);
}

/** Evict the oldest cached assets while the cache is above its limit. */
static void trim_cache(engine_assets* assets)
{
	for(;;)
	{
		size_t cpu = 0;
		size_t gpu = 0;
		resource_cache_bytes(assets->manager, &cpu, &gpu);
		if(ABYSSAL_MEMORY_UNLIMITED == assets->cache_max_bytes || (uint64_t)cpu + (uint64_t)gpu <= assets->cache_max_bytes)
			return;
		const resource_handle oldest = resource_cache_oldest(assets->manager);
		if(!resource_handle_is_set(oldest) || RETURN_SUCCESS != resource_unload(assets->manager, oldest))
			return;
		assets->evictions++;
	}
}

abyssal_engine_status engine_assets_release(abyssal_engine* engine, abyssal_engine_asset asset)
{
	resource_handle handle;
	engine_assets* assets = assets_of(engine);
	if(!referenced(assets, asset, &handle))
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	abyssal_engine_status status = resource_release(assets->manager, handle);
	if(RETURN_SUCCESS == status)
		trim_cache(assets);
	return status;
}

/* ------------------------------------------------------------------ */
/* Accessors                                                           */
/* ------------------------------------------------------------------ */

abyssal_engine_status engine_assets_texture(const abyssal_engine* engine, abyssal_engine_asset asset, abyssal_engine_texture* out)
{
	const void* payload = NULL;
	out->id = 0;
	abyssal_engine_status status = typed_payload(engine, asset, RES_TEXTURE, &payload);
	if(RETURN_SUCCESS == status)
		*out = ((const asset_texture_payload*)payload)->texture;
	return status;
}

abyssal_engine_status engine_assets_mesh(const abyssal_engine* engine, abyssal_engine_asset asset, abyssal_engine_mesh_asset* out)
{
	const void* payload = NULL;
	memset(out, 0, sizeof(*out));
	abyssal_engine_status status = typed_payload(engine, asset, RES_MODEL, &payload);
	if(RETURN_SUCCESS == status)
		*out = ((const asset_mesh_payload*)payload)->mesh;
	return status;
}

abyssal_engine_status engine_assets_audio(const abyssal_engine* engine, abyssal_engine_asset asset, abyssal_engine_audio_asset* out)
{
	const void* payload = NULL;
	memset(out, 0, sizeof(*out));
	abyssal_engine_status status = typed_payload(engine, asset, RES_AUDIO, &payload);
	if(RETURN_SUCCESS == status)
	{
		const resource_audio_pcm* pcm = (const resource_audio_pcm*)payload;
		out->channels = pcm->channels;
		out->sample_rate = pcm->sample_rate;
		out->frames = pcm->frames;
		out->samples = pcm->samples;
	}
	return status;
}

abyssal_engine_status engine_assets_bytes(const abyssal_engine* engine, abyssal_engine_asset asset, const void** data, uint64_t* size)
{
	resource_handle handle;
	const engine_assets* assets = assets_of(engine);
	*data = NULL;
	*size = 0;
	if(!referenced(assets, asset, &handle))
		return RESOURCE_INVALID_HANDLE_EXCEPTION;
	const resource_type rtype = resource_type_of(assets->manager, handle);
	if(RES_SHADER == rtype)
	{
		const resource_shader* shader = resource_get_shader(assets->manager, handle);
		*data = shader->words;
		*size = shader->size_bytes;
		return RETURN_SUCCESS;
	}
	if(RES_DATA == rtype)
	{
		const resource_data* blob = resource_get_data(assets->manager, handle);
		*data = (0u < blob->size) ? blob->bytes : NULL;
		*size = blob->size;
		return RETURN_SUCCESS;
	}
	return RESOURCE_TYPE_EXCEPTION;
}

/* ------------------------------------------------------------------ */
/* Statistics, cache control, budget eviction                          */
/* ------------------------------------------------------------------ */

void engine_assets_stats(const abyssal_engine* engine, abyssal_engine_asset_stats* stats)
{
	const engine_assets* assets = assets_of(engine);
	resource_stats manager_stats;
	memset(stats, 0, sizeof(*stats));
	if(NULL == assets)
		return;
	resource_manager_stats(assets->manager, &manager_stats);
	stats->cached = manager_stats.unused;
	stats->referenced = manager_stats.loaded - manager_stats.unused;
	stats->cached_bytes = (uint64_t)manager_stats.unused_cpu_bytes + (uint64_t)manager_stats.unused_gpu_bytes;
	stats->cache_max_bytes = assets->cache_max_bytes;
	stats->loads = assets->loads;
	stats->reuses = assets->reuses;
	stats->failures = assets->failures;
	stats->evictions = assets->evictions;
	stats->budget_evictions = assets->budget_evictions;
}

uint32_t engine_assets_unload_unused(abyssal_engine* engine)
{
	engine_assets* assets = assets_of(engine);
	uint32_t count = 0;
	if(NULL == assets)
		return 0;
	for(;;)
	{
		const resource_handle oldest = resource_cache_oldest(assets->manager);
		if(!resource_handle_is_set(oldest) || RETURN_SUCCESS != resource_unload(assets->manager, oldest))
			break;
		count++;
	}
	assets->evictions += count;
	return count;
}

void engine_assets_set_cache_limit(abyssal_engine* engine, uint64_t bytes)
{
	engine_assets* assets = assets_of(engine);
	if(NULL == assets)
		return;
	assets->cache_max_bytes = bytes;
	trim_cache(assets);
}

int engine_assets_have_cache(const abyssal_engine* engine)
{
	const engine_assets* assets = assets_of(engine);
	return NULL != assets && resource_handle_is_set(resource_cache_oldest(assets->manager));
}

/** Bytes an evicted entry gives back to the category of need (or in total). */
static uint64_t bytes_for(const engine_assets* assets, resource_handle handle, const abyssal_engine_memory_failure* need)
{
	size_t cpu = 0;
	size_t gpu = 0;
	resource_memory_of(assets->manager, handle, &cpu, &gpu);
	if(ABYSSAL_MEMORY_FAILURE_TOTAL_BUDGET == need->reason)
		return (uint64_t)cpu + (uint64_t)gpu;
	const int audio = (RES_AUDIO == resource_type_of(assets->manager, handle));
	switch(need->category)
	{
		case ABYSSAL_MEMORY_GPU:
			return gpu;
		case ABYSSAL_MEMORY_AUDIO:
			return audio ? cpu : 0u;
		case ABYSSAL_MEMORY_HOST:
			return audio ? 0u : cpu;
		default:
			return 0u;
	}
}

void engine_assets_reclaim(abyssal_engine* engine, const abyssal_engine_memory_failure* need)
{
	engine_assets* assets = assets_of(engine);
	if(NULL == assets || (ABYSSAL_MEMORY_FAILURE_TOTAL_BUDGET != need->reason && ABYSSAL_MEMORY_FAILURE_BUDGET != need->reason))
		return;
	if(ABYSSAL_MEMORY_FAILURE_TOTAL_BUDGET != need->reason && ABYSSAL_MEMORY_STAGING == need->category)
		return;
	const uint64_t wanted = need->used + need->requested;
	if(wanted <= need->budget)
		return;
	const uint64_t missing = wanted - need->budget;
	uint64_t freed = 0;
	while(freed < missing)
	{
		const resource_handle oldest = resource_cache_oldest(assets->manager);
		if(!resource_handle_is_set(oldest))
			break;
		const uint64_t gained = bytes_for(assets, oldest, need);
		if(RETURN_SUCCESS != resource_unload(assets->manager, oldest))
			break;
		freed += gained;
		assets->evictions++;
		assets->budget_evictions++;
	}
	if(0u < freed)
		engine_log(engine, ABYSSAL_LOG_DEBUG, "asset layer: %" PRIu64 " bytes of cached assets evicted for a refused request", freed);
}

/* ------------------------------------------------------------------ */
/* Ownership                                                           */
/* ------------------------------------------------------------------ */

int engine_assets_own_texture(const abyssal_engine* engine, abyssal_engine_texture texture)
{
	uint32_t slot = 0;
	return texture_store_find(&(engine->textures), texture, &slot) && texture_store_entry(&(engine->textures), slot)->asset_owned;
}

int engine_assets_own_buffer(const abyssal_engine* engine, abyssal_engine_buffer buffer)
{
	uint32_t slot = 0;
	return buffer_store_find(&(engine->buffers), buffer, &slot) && buffer_store_entry(&(engine->buffers), slot)->asset_owned;
}
