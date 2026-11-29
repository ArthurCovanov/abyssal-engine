/**
 * @file    asset_registry.c
 * @brief   INTERNAL: asset inventory (declare, lookup, manifest, DEV scan).
 *
 * @details The registry struct and the two open-addressing indexes (path hash
 *          and id, linear probing, values are entry index + 1, 0 = empty) are
 *          allocated at create. Asset entries live in fixed chunks reached
 *          through a chunk directory, both allocated on demand; entries never
 *          move, so asset_info pointers stay valid until destroy. An index is
 *          rebuilt at double size before it becomes half full. The entry list
 *          is append-only, so no deletion logic is needed. No IO except
 *          through file_system.
 *
 * @par Français
 *          Inventaire des assets. Le registre et les deux index à adressage
 *          ouvert sont alloués à la création. Les entrées sont rangées par
 *          blocs alloués à la demande, référencés par un répertoire de blocs ;
 *          elles ne bougent jamais. Un index est reconstruit au double de
 *          taille avant d'être à moitié plein. Liste en ajout seul (pas de
 *          suppression). Aucune E/S hors file_system.
 *
 * @note    Abyssal Engine
 */

#include "resources/registry/asset_registry.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/** Hard capacity limit, also the capacity used for config.capacity == 0 (keeps size computations far from overflow). / Limite dure de capacité. */
#define ASSET_REGISTRY_MAX_CAPACITY (1u << 20)
/** Initial size of each hash index (slots). / Taille initiale de chaque index (cases). */
#define ASSET_REGISTRY_INDEX_INITIAL 64u
/** Asset entries per chunk. / Entrées par bloc. */
#define ASSET_REGISTRY_CHUNK_ENTRIES 32u
/** Longest accepted manifest line. / Ligne de manifeste la plus longue acceptée. */
#define ASSET_MANIFEST_LINE_MAX (RES_PATH_MAX + 512u)

struct asset_registry
{
	resource_allocator allocator;
	resource_log_fn log;
	void* log_user;
	asset_registry_mode mode;
	uint32_t capacity;     /**< Maximum number of assets. / Nombre maximum d'assets. */
	uint32_t count;
	uint32_t index_mask;   /**< index size - 1 (power of two). */
	asset_info** chunks;   /**< Chunk directory, chunk_slots entries (NULL = not allocated yet). */
	uint32_t chunk_slots;  /**< Entries of chunks. */
	uint32_t* path_index;  /**< index_mask + 1 slots. */
	uint32_t* id_index;    /**< index_mask + 1 slots. */
};

/** Extension -> type table of the DEV scan. / Table extension -> type du scan DEV. */
typedef struct asset_extension_type
{
	const char* extension;
	resource_type type;
} asset_extension_type;

static const asset_extension_type ASSET_EXTENSION_TYPES[] =
{
	{".txt",  RES_TEXT},
	{".json", RES_TEXT},
	{".ini",  RES_TEXT},
	{".bin",  RES_DATA},
	{".dat",  RES_DATA},
	{".ttf",  RES_FONT},
	{".otf",  RES_FONT},
	{".png",  RES_IMAGE},
	{".ogg",  RES_AUDIO},
	{".spv",  RES_SHADER}
};

/** Type name table of the manifest. / Table des noms de types du manifeste. */
typedef struct asset_type_name
{
	const char* name;
	resource_type type;
} asset_type_name;

static const asset_type_name ASSET_TYPE_NAMES[] =
{
	{"data",    RES_DATA},
	{"text",    RES_TEXT},
	{"image",   RES_IMAGE},
	{"texture", RES_TEXTURE},
	{"audio",   RES_AUDIO},
	{"model",   RES_MODEL},
	{"shader",  RES_SHADER},
	{"font",    RES_FONT}
};

/* ------------------------------------------------------------------ */
/* Helpers                                                             */
/* ------------------------------------------------------------------ */

static void* registry_default_alloc(void* user, size_t size)
{
	(void)user;
	return malloc(size);
}

static void registry_default_release(void* user, void* pointer)
{
	(void)user;
	free(pointer);
}

static void registry_log(const asset_registry* registry, resource_log_level level, const char* format, ...)
{
	char message[512];
	va_list args;
	if(NULL == registry || NULL == registry->log)
	{
		return;
	}
	va_start(args, format);
	vsnprintf(message, sizeof(message), format, args);
	va_end(args);
	registry->log(registry->log_user, level, message);
}

static uint32_t registry_hash_string(const char* text)
{
	uint32_t hash = 2166136261u;
	while('\0' != *text)
	{
		hash ^= (uint8_t)*text;
		hash *= 16777619u;
		text++;
	}
	return hash;
}

static uint32_t registry_hash_id(asset_id id)
{
	uint32_t hash = id * 2654435761u;
	return hash ^ (hash >> 16);
}

/** Entry at index; its chunk must be allocated (see registry_reserve_entry). */
static asset_info* registry_entry(const asset_registry* registry, uint32_t index)
{
	return &registry->chunks[index / ASSET_REGISTRY_CHUNK_ENTRIES][index % ASSET_REGISTRY_CHUNK_ENTRIES];
}

/** Zeroed block of count elements. / Bloc de count éléments à zéro. */
static void* registry_alloc_zeroed(const resource_allocator* allocator, size_t count, size_t size)
{
	size_t bytes = count * size;
	void* block = allocator->alloc(allocator->user, bytes);
	if(NULL != block)
	{
		memset(block, 0, bytes);
	}
	return block;
}

/**
 * Rebuild both indexes with new_size slots from the entries. On failure the
 * registry keeps its old indexes. / Reconstruit les index ; en cas d'échec, les anciens restent.
 */
static AbyssalReturnCode registry_rehash(asset_registry* registry, uint32_t new_size)
{
	uint32_t mask = new_size - 1u;
	uint32_t* path_index;
	uint32_t* id_index;
	uint32_t i;
	path_index = (uint32_t*)registry_alloc_zeroed(&registry->allocator, new_size, sizeof(uint32_t));
	if(NULL == path_index)
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	id_index = (uint32_t*)registry_alloc_zeroed(&registry->allocator, new_size, sizeof(uint32_t));
	if(NULL == id_index)
	{
		registry->allocator.release(registry->allocator.user, path_index);
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	for(i = 0; i < registry->count; i++)
	{
		const asset_info* info = registry_entry(registry, i);
		uint32_t slot = registry_hash_string(info->path) & mask;
		while(0u != path_index[slot])
		{
			slot = (slot + 1u) & mask;
		}
		path_index[slot] = i + 1u;
		slot = registry_hash_id(info->id) & mask;
		while(0u != id_index[slot])
		{
			slot = (slot + 1u) & mask;
		}
		id_index[slot] = i + 1u;
	}
	registry->allocator.release(registry->allocator.user, registry->path_index);
	registry->allocator.release(registry->allocator.user, registry->id_index);
	registry->path_index = path_index;
	registry->id_index = id_index;
	registry->index_mask = mask;
	return RETURN_SUCCESS;
}

/** Replace the chunk directory by one of new_slots entries (old chunk pointers copied). */
static AbyssalReturnCode registry_grow_directory(asset_registry* registry, uint32_t new_slots)
{
	asset_info** directory = (asset_info**)registry_alloc_zeroed(&registry->allocator, new_slots, sizeof(asset_info*));
	if(NULL == directory)
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	if(0u != registry->chunk_slots)
	{
		memcpy(directory, registry->chunks, sizeof(asset_info*) * registry->chunk_slots);
		registry->allocator.release(registry->allocator.user, registry->chunks);
	}
	registry->chunks = directory;
	registry->chunk_slots = new_slots;
	return RETURN_SUCCESS;
}

/**
 * Make room for one more entry (index count): double the indexes when half
 * full, grow the directory, allocate the chunk. Nothing is counted here, so a
 * failure leaves the registry usable with the same entries.
 * / Prépare une entrée supplémentaire ; un échec laisse le registre utilisable.
 */
static AbyssalReturnCode registry_reserve_entry(asset_registry* registry)
{
	uint32_t index = registry->count;
	uint32_t chunk = index / ASSET_REGISTRY_CHUNK_ENTRIES;
	asset_info* entries;
	AbyssalReturnCode code;
	if(index + 1u > (registry->index_mask + 1u) / 2u)
	{
		code = registry_rehash(registry, (registry->index_mask + 1u) * 2u);
		if(RETURN_SUCCESS != code)
		{
			return code;
		}
	}
	if(chunk >= registry->chunk_slots)
	{
		code = registry_grow_directory(registry, (0u == registry->chunk_slots) ? 1u : registry->chunk_slots * 2u);
		if(RETURN_SUCCESS != code)
		{
			return code;
		}
	}
	if(NULL == registry->chunks[chunk])
	{
		entries = (asset_info*)registry->allocator.alloc(registry->allocator.user,
			sizeof(asset_info) * ASSET_REGISTRY_CHUNK_ENTRIES);
		if(NULL == entries)
		{
			return MEMORY_ALLOCATION_EXCEPTION;
		}
		registry->chunks[chunk] = entries;
	}
	return RETURN_SUCCESS;
}

/** Parse a decimal or 0x-hex unsigned 32-bit number filling [begin, end). */
static int registry_parse_u32(const char* begin, const char* end, uint32_t* out)
{
	uint64_t value = 0;
	uint32_t base = 10;
	if(begin >= end)
	{
		return 0;
	}
	if((end - begin) > 2 && '0' == begin[0] && ('x' == begin[1] || 'X' == begin[1]))
	{
		base = 16;
		begin += 2;
	}
	while(begin < end)
	{
		uint32_t digit;
		char c = *begin;
		if(c >= '0' && c <= '9')
		{
			digit = (uint32_t)(c - '0');
		}
		else if(16u == base && c >= 'a' && c <= 'f')
		{
			digit = (uint32_t)(c - 'a') + 10u;
		}
		else if(16u == base && c >= 'A' && c <= 'F')
		{
			digit = (uint32_t)(c - 'A') + 10u;
		}
		else
		{
			return 0;
		}
		if(digit >= base)
		{
			return 0;
		}
		value = value * base + digit;
		if(value > 0xFFFFFFFFull)
		{
			return 0;
		}
		begin++;
	}
	*out = (uint32_t)value;
	return 1;
}

/* ------------------------------------------------------------------ */
/* Public helpers                                                      */
/* ------------------------------------------------------------------ */

AbyssalReturnCode asset_path_normalize(const char* path, char* out, size_t cap)
{
	size_t length = 0;
	const char* cursor = path;
	if(NULL == path || NULL == out)
	{
		return NULL_POINTER_EXCEPTION;
	}
	if(0 == cap)
	{
		return INVALID_PARAMETER_EXCEPTION;
	}
	out[0] = '\0';
	if('/' == path[0] || '\\' == path[0] || (('\0' != path[0]) && ':' == path[1]))
	{
		return INVALID_PARAMETER_EXCEPTION;
	}
	while('\0' != *cursor)
	{
		const char* segment = cursor;
		size_t segment_length;
		while('\0' != *cursor && '/' != *cursor && '\\' != *cursor)
		{
			cursor++;
		}
		segment_length = (size_t)(cursor - segment);
		if('\0' != *cursor)
		{
			cursor++;
		}
		if(0 == segment_length || (1 == segment_length && '.' == segment[0]))
		{
			continue;
		}
		if(2 == segment_length && '.' == segment[0] && '.' == segment[1])
		{
			out[0] = '\0';
			return INVALID_PARAMETER_EXCEPTION;
		}
		if(length + (length > 0 ? 1u : 0u) + segment_length + 1u > cap)
		{
			out[0] = '\0';
			return INVALID_PARAMETER_EXCEPTION;
		}
		if(length > 0)
		{
			out[length++] = '/';
		}
		memcpy(out + length, segment, segment_length);
		length += segment_length;
		out[length] = '\0';
	}
	return (0 == length) ? INVALID_PARAMETER_EXCEPTION : RETURN_SUCCESS;
}

asset_id asset_id_from_path(const char* normalized_path)
{
	uint32_t hash;
	if(NULL == normalized_path)
	{
		return 0;
	}
	hash = registry_hash_string(normalized_path);
	return (0u == hash) ? 1u : hash;
}

resource_type asset_type_from_name(const char* name)
{
	size_t i;
	uint32_t value = 0;
	if(NULL == name || '\0' == name[0])
	{
		return RES_NONE;
	}
	for(i = 0; i < sizeof(ASSET_TYPE_NAMES) / sizeof(ASSET_TYPE_NAMES[0]); i++)
	{
		if(0 == strcmp(ASSET_TYPE_NAMES[i].name, name))
		{
			return ASSET_TYPE_NAMES[i].type;
		}
	}
	if(registry_parse_u32(name, name + strlen(name), &value))
	{
		/* a number names a built-in type of the table above or an application type (>= RES_USER_BASE);
		 * the reserved range in between (future built-ins) is refused */
		if(value >= RES_USER_BASE)
		{
			return (resource_type)value;
		}
		for(i = 0; i < sizeof(ASSET_TYPE_NAMES) / sizeof(ASSET_TYPE_NAMES[0]); i++)
		{
			if(ASSET_TYPE_NAMES[i].type == value)
			{
				return (resource_type)value;
			}
		}
	}
	return RES_NONE;
}

/* ------------------------------------------------------------------ */
/* Lifetime                                                            */
/* ------------------------------------------------------------------ */

void asset_registry_config_init(asset_registry_config* config)
{
	if(NULL == config)
	{
		return;
	}
	memset(config, 0, sizeof(*config));
	config->capacity = 0u;
	config->mode = ASSET_MODE_DEV;
}

AbyssalReturnCode asset_registry_create(const asset_registry_config* config, asset_registry** out)
{
	asset_registry* registry;
	resource_allocator allocator;
	uint32_t capacity;
	if(NULL == config || NULL == out)
	{
		return NULL_POINTER_EXCEPTION;
	}
	*out = NULL;
	capacity = (0u == config->capacity) ? ASSET_REGISTRY_MAX_CAPACITY : config->capacity;
	if(capacity > ASSET_REGISTRY_MAX_CAPACITY || (ASSET_MODE_DEV != config->mode && ASSET_MODE_PROD != config->mode))
	{
		return INVALID_PARAMETER_EXCEPTION;
	}
	allocator = config->allocator;
	if(NULL == allocator.alloc || NULL == allocator.release)
	{
		allocator.alloc = registry_default_alloc;
		allocator.release = registry_default_release;
		allocator.user = NULL;
	}
	registry = (asset_registry*)allocator.alloc(allocator.user, sizeof(asset_registry));
	if(NULL == registry)
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	memset(registry, 0, sizeof(*registry));
	registry->allocator = allocator;
	registry->log = config->log;
	registry->log_user = config->log_user;
	registry->mode = config->mode;
	registry->capacity = capacity;
	registry->index_mask = ASSET_REGISTRY_INDEX_INITIAL - 1u;
	registry->path_index = (uint32_t*)registry_alloc_zeroed(&allocator, ASSET_REGISTRY_INDEX_INITIAL, sizeof(uint32_t));
	if(NULL == registry->path_index)
	{
		allocator.release(allocator.user, registry);
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	registry->id_index = (uint32_t*)registry_alloc_zeroed(&allocator, ASSET_REGISTRY_INDEX_INITIAL, sizeof(uint32_t));
	if(NULL == registry->id_index)
	{
		allocator.release(allocator.user, registry->path_index);
		allocator.release(allocator.user, registry);
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	*out = registry;
	return RETURN_SUCCESS;
}

void asset_registry_destroy(asset_registry* registry)
{
	resource_allocator allocator;
	uint32_t i;
	if(NULL == registry)
	{
		return;
	}
	allocator = registry->allocator;
	for(i = 0; i < registry->chunk_slots; i++)
	{
		if(NULL != registry->chunks[i])
		{
			allocator.release(allocator.user, registry->chunks[i]);
		}
	}
	if(0u != registry->chunk_slots)
	{
		allocator.release(allocator.user, registry->chunks);
	}
	allocator.release(allocator.user, registry->path_index);
	allocator.release(allocator.user, registry->id_index);
	allocator.release(allocator.user, registry);
}

/* ------------------------------------------------------------------ */
/* Declare / lookup                                                    */
/* ------------------------------------------------------------------ */

/** Lookup by an already normalised path. */
static const asset_info* registry_find_normalized(const asset_registry* registry, const char* path)
{
	uint32_t slot = registry_hash_string(path) & registry->index_mask;
	while(0u != registry->path_index[slot])
	{
		const asset_info* info = registry_entry(registry, registry->path_index[slot] - 1u);
		if(0 == strcmp(info->path, path))
		{
			return info;
		}
		slot = (slot + 1u) & registry->index_mask;
	}
	return NULL;
}

const asset_info* asset_registry_find_id(const asset_registry* registry, asset_id id)
{
	uint32_t slot;
	if(NULL == registry || 0u == id)
	{
		return NULL;
	}
	slot = registry_hash_id(id) & registry->index_mask;
	while(0u != registry->id_index[slot])
	{
		const asset_info* info = registry_entry(registry, registry->id_index[slot] - 1u);
		if(info->id == id)
		{
			return info;
		}
		slot = (slot + 1u) & registry->index_mask;
	}
	return NULL;
}

const asset_info* asset_registry_find_path(const asset_registry* registry, const char* path)
{
	char normalized[RES_PATH_MAX];
	if(NULL == registry || RETURN_SUCCESS != asset_path_normalize(path, normalized, sizeof(normalized)))
	{
		return NULL;
	}
	return registry_find_normalized(registry, normalized);
}

/**
 * Insert a normalised path with its id: same declaration is a no-op, a conflict
 * is refused, growth goes through registry_reserve_entry (on
 * MEMORY_ALLOCATION_EXCEPTION the registry is unchanged). added, if not NULL,
 * receives the new entry.
 * / Insère un chemin normalisé avec son id ; un échec mémoire ne change rien.
 */
static AbyssalReturnCode registry_insert(asset_registry* registry, asset_id id, resource_type type,
	const char* normalized, const asset_id* deps, uint32_t dep_count, asset_info** added)
{
	const asset_info* existing;
	asset_info* info;
	uint32_t index, slot;
	AbyssalReturnCode code;
	existing = registry_find_normalized(registry, normalized);
	if(NULL != existing)
	{
		if(existing->id == id && existing->type == type && existing->dep_count == dep_count
			&& (0u == dep_count || 0 == memcmp(existing->deps, deps, sizeof(asset_id) * dep_count)))
		{
			if(NULL != added)
			{
				*added = NULL;
			}
			return RETURN_SUCCESS;
		}
		registry_log(registry, RES_LOG_ERROR, "asset declare '%s': already declared with id 0x%08x type %u and %u other dependencies",
			normalized, (unsigned)existing->id, (unsigned)existing->type, (unsigned)existing->dep_count);
		return INVALID_PARAMETER_EXCEPTION;
	}
	existing = asset_registry_find_id(registry, id);
	if(NULL != existing)
	{
		registry_log(registry, RES_LOG_ERROR, "asset declare '%s': id 0x%08x collides with '%s'",
			normalized, (unsigned)id, existing->path);
		return INVALID_PARAMETER_EXCEPTION;
	}
	if(registry->count >= registry->capacity)
	{
		registry_log(registry, RES_LOG_ERROR, "asset declare '%s': registry full (%u)", normalized,
			(unsigned)registry->capacity);
		return RESOURCE_TABLE_FULL_EXCEPTION;
	}
	code = registry_reserve_entry(registry);
	if(RETURN_SUCCESS != code)
	{
		registry_log(registry, RES_LOG_ERROR, "asset declare '%s': out of memory", normalized);
		return code;
	}
	index = registry->count++;
	info = registry_entry(registry, index);
	memset(info, 0, sizeof(*info));
	info->id = id;
	info->type = type;
	info->dep_count = dep_count;
	if(dep_count > 0u)
	{
		memcpy(info->deps, deps, sizeof(asset_id) * dep_count);
	}
	memcpy(info->path, normalized, strlen(normalized) + 1u);
	slot = registry_hash_string(normalized) & registry->index_mask;
	while(0u != registry->path_index[slot])
	{
		slot = (slot + 1u) & registry->index_mask;
	}
	registry->path_index[slot] = index + 1u;
	slot = registry_hash_id(id) & registry->index_mask;
	while(0u != registry->id_index[slot])
	{
		slot = (slot + 1u) & registry->index_mask;
	}
	registry->id_index[slot] = index + 1u;
	if(NULL != added)
	{
		*added = info;
	}
	return RETURN_SUCCESS;
}

AbyssalReturnCode asset_registry_declare(asset_registry* registry, asset_id id, resource_type type,
	const char* path, const asset_id* deps, uint32_t dep_count)
{
	char normalized[RES_PATH_MAX];
	AbyssalReturnCode code;
	if(NULL == registry || NULL == path || (dep_count > 0u && NULL == deps))
	{
		return NULL_POINTER_EXCEPTION;
	}
	if(RES_NONE == type || dep_count > RES_MAX_DEPS)
	{
		registry_log(registry, RES_LOG_ERROR, "asset declare '%s': invalid type or too many dependencies", path);
		return INVALID_PARAMETER_EXCEPTION;
	}
	code = asset_path_normalize(path, normalized, sizeof(normalized));
	if(RETURN_SUCCESS != code)
	{
		registry_log(registry, RES_LOG_ERROR, "asset declare '%s': invalid logical path", path);
		return code;
	}
	if(0u == id)
	{
		id = asset_id_from_path(normalized);
	}
	return registry_insert(registry, id, type, normalized, deps, dep_count, NULL);
}

AbyssalReturnCode asset_registry_resolve(asset_registry* registry, resource_type type, const char* path,
	const asset_info** out)
{
	char normalized[RES_PATH_MAX];
	const asset_info* info;
	asset_info* added;
	AbyssalReturnCode code;
	if(NULL == registry || NULL == path || NULL == out)
	{
		return NULL_POINTER_EXCEPTION;
	}
	*out = NULL;
	code = asset_path_normalize(path, normalized, sizeof(normalized));
	if(RETURN_SUCCESS != code)
	{
		return code;
	}
	info = registry_find_normalized(registry, normalized);
	if(NULL != info)
	{
		if(RES_NONE != type && type != info->type)
		{
			return RESOURCE_TYPE_EXCEPTION;
		}
		*out = info;
		return RETURN_SUCCESS;
	}
	if(RES_NONE == type || ASSET_MODE_DEV != registry->mode)
	{
		return RESOURCE_UNDECLARED_EXCEPTION;
	}
	code = registry_insert(registry, asset_id_from_path(normalized), type, normalized, NULL, 0, &added);
	if(RETURN_SUCCESS != code)
	{
		return code;
	}
	added->flags |= ASSET_FLAG_AUTO_DECLARED;
	registry_log(registry, RES_LOG_WARNING, "asset '%s' was not declared: auto-declared (DEV mode)", normalized);
	*out = added;
	return RETURN_SUCCESS;
}

uint32_t asset_registry_count(const asset_registry* registry)
{
	return (NULL == registry) ? 0u : registry->count;
}

asset_registry_mode asset_registry_get_mode(const asset_registry* registry)
{
	return (NULL == registry) ? ASSET_MODE_PROD : registry->mode;
}

/* ------------------------------------------------------------------ */
/* Manifest                                                            */
/* ------------------------------------------------------------------ */

/** One parsed manifest line (path points into the caller's line buffer). */
typedef struct manifest_line
{
	asset_id id;
	resource_type type;
	const char* path;
	uint32_t dep_count;
	asset_id deps[RES_MAX_DEPS];
} manifest_line;

/**
 * Split a data line in place (tabs become NULs) and parse its fields.
 * Returns NULL on success, else the reason (static string) for the log.
 */
static const char* manifest_parse_fields(char* line, manifest_line* out)
{
	char* fields[4] = {NULL, NULL, NULL, NULL};
	char* cursor = line;
	char normalized[RES_PATH_MAX];
	uint32_t field_count = 1, i;
	fields[0] = line;
	while('\0' != *cursor)
	{
		if('\t' == *cursor)
		{
			if(field_count >= 4u)
			{
				return "more than 4 fields";
			}
			*cursor = '\0';
			fields[field_count++] = cursor + 1;
		}
		cursor++;
	}
	if(field_count < 3u)
	{
		return "fewer than 3 fields";
	}
	for(i = 0; i < field_count; i++)
	{
		size_t length = strlen(fields[i]);
		if(length > 0u && (' ' == fields[i][0] || ' ' == fields[i][length - 1u]))
		{
			return "field with a leading or trailing space";
		}
	}
	memset(out, 0, sizeof(*out));
	if(!registry_parse_u32(fields[0], fields[0] + strlen(fields[0]), &out->id))
	{
		return "bad id";
	}
	out->type = asset_type_from_name(fields[1]);
	if(RES_NONE == out->type)
	{
		return "unknown or reserved type";
	}
	if(RETURN_SUCCESS != asset_path_normalize(fields[2], normalized, sizeof(normalized)))
	{
		return "invalid path";
	}
	out->path = fields[2];
	if(4u == field_count && '\0' != fields[3][0])
	{
		const char* begin = fields[3];
		while(1)
		{
			const char* end = begin;
			while('\0' != *end && ',' != *end)
			{
				end++;
			}
			if(out->dep_count >= RES_MAX_DEPS || !registry_parse_u32(begin, end, &out->deps[out->dep_count])
				|| 0u == out->deps[out->dep_count])
			{
				return "bad dependency list";
			}
			out->dep_count++;
			if('\0' == *end)
			{
				break;
			}
			begin = end + 1;
		}
	}
	return NULL;
}

/** Walk every line; declare == 0: syntax check only. */
static AbyssalReturnCode manifest_walk(asset_registry* registry, const char* text, size_t size, int declare,
	uint32_t* error_line)
{
	char line[ASSET_MANIFEST_LINE_MAX];
	size_t position = 0;
	uint32_t line_number = 0;
	int header_seen = 0;
	while(position < size)
	{
		size_t start = position, length;
		char* trimmed;
		const char* reason;
		manifest_line parsed;
		AbyssalReturnCode code;
		while(position < size && '\n' != text[position])
		{
			position++;
		}
		length = position - start;
		if(position < size)
		{
			position++;
		}
		line_number++;
		if(length > 0 && '\r' == text[start + length - 1u])
		{
			length--;
		}
		if(length >= sizeof(line))
		{
			*error_line = line_number;
			registry_log(registry, RES_LOG_ERROR, "manifest line %u: too long", (unsigned)line_number);
			return INVALID_PARAMETER_EXCEPTION;
		}
		if(NULL != memchr(text + start, '\0', length))
		{
			*error_line = line_number;
			registry_log(registry, RES_LOG_ERROR, "manifest line %u: embedded NUL byte", (unsigned)line_number);
			return INVALID_PARAMETER_EXCEPTION;
		}
		memcpy(line, text + start, length);
		line[length] = '\0';
		/* blank / comment / header detection ignores surrounding blanks; data fields do not */
		trimmed = line;
		while(' ' == *trimmed || '\t' == *trimmed)
		{
			trimmed++;
		}
		if('\0' == *trimmed || '#' == *trimmed)
		{
			continue;
		}
		if(!header_seen)
		{
			size_t header_length = strlen(trimmed);
			while(header_length > 0u && (' ' == trimmed[header_length - 1u] || '\t' == trimmed[header_length - 1u]))
			{
				trimmed[--header_length] = '\0';
			}
			if(0 != strcmp(trimmed, ASSET_MANIFEST_HEADER))
			{
				*error_line = line_number;
				registry_log(registry, RES_LOG_ERROR, "manifest line %u: header '%s' expected",
					(unsigned)line_number, ASSET_MANIFEST_HEADER);
				return INVALID_PARAMETER_EXCEPTION;
			}
			header_seen = 1;
			continue;
		}
		reason = manifest_parse_fields(line, &parsed);
		if(NULL != reason)
		{
			*error_line = line_number;
			registry_log(registry, RES_LOG_ERROR, "manifest line %u: malformed entry (%s)", (unsigned)line_number, reason);
			return INVALID_PARAMETER_EXCEPTION;
		}
		if(declare)
		{
			code = asset_registry_declare(registry, parsed.id, parsed.type, parsed.path, parsed.deps, parsed.dep_count);
			if(RETURN_SUCCESS != code)
			{
				*error_line = line_number;
				return code;
			}
		}
	}
	if(!header_seen)
	{
		*error_line = line_number;
		registry_log(registry, RES_LOG_ERROR, "manifest: header '%s' missing", ASSET_MANIFEST_HEADER);
		return EMPTY_DATAS_EXCEPTION;
	}
	return RETURN_SUCCESS;
}

AbyssalReturnCode asset_registry_parse_manifest(asset_registry* registry, const char* text, size_t size,
	uint32_t* error_line)
{
	uint32_t ignored = 0;
	AbyssalReturnCode code;
	uint32_t* line = (NULL == error_line) ? &ignored : error_line;
	*line = 0;
	if(NULL == registry || (NULL == text && size > 0u))
	{
		return NULL_POINTER_EXCEPTION;
	}
	code = manifest_walk(registry, text, size, 0, line);
	if(RETURN_SUCCESS != code)
	{
		return code;
	}
	return manifest_walk(registry, text, size, 1, line);
}

AbyssalReturnCode asset_registry_load_manifest(asset_registry* registry, const file_system* fs, const char* path,
	uint32_t* error_line)
{
	char normalized[RES_PATH_MAX];
	void* data = NULL;
	size_t size = 0;
	AbyssalReturnCode code;
	if(NULL != error_line)
	{
		*error_line = 0;
	}
	if(NULL == registry || NULL == fs || NULL == fs->read_all || NULL == fs->free_data || NULL == path)
	{
		return NULL_POINTER_EXCEPTION;
	}
	code = asset_path_normalize(path, normalized, sizeof(normalized));
	if(RETURN_SUCCESS != code)
	{
		return code;
	}
	code = fs->read_all(fs->user, normalized, &data, &size);
	if(RETURN_SUCCESS != code)
	{
		registry_log(registry, RES_LOG_ERROR, "manifest '%s': read failed (%s)", normalized,
			abyssalReturnCodeToString(code));
		return code;
	}
	code = asset_registry_parse_manifest(registry, (const char*)data, size, error_line);
	fs->free_data(fs->user, data);
	return code;
}

/* ------------------------------------------------------------------ */
/* DEV scan                                                            */
/* ------------------------------------------------------------------ */

typedef struct registry_scan_state
{
	asset_registry* registry;
	AbyssalReturnCode code;   /**< Hard error that stopped the walk. */
	uint32_t skipped;         /**< Files refused by declare and skipped. */
} registry_scan_state;

/** ASCII case-insensitive equality (extensions are ASCII; no locale dependency). */
static int registry_equal_ascii_nocase(const char* a, const char* b)
{
	while('\0' != *a && '\0' != *b)
	{
		char ca = (*a >= 'A' && *a <= 'Z') ? (char)(*a - 'A' + 'a') : *a;
		char cb = (*b >= 'A' && *b <= 'Z') ? (char)(*b - 'A' + 'a') : *b;
		if(ca != cb)
		{
			return 0;
		}
		a++;
		b++;
	}
	return *a == *b;
}

static resource_type registry_type_from_extension(const char* path)
{
	size_t i, length = strlen(path);
	for(i = 0; i < sizeof(ASSET_EXTENSION_TYPES) / sizeof(ASSET_EXTENSION_TYPES[0]); i++)
	{
		size_t ext_length = strlen(ASSET_EXTENSION_TYPES[i].extension);
		if(length > ext_length && registry_equal_ascii_nocase(path + length - ext_length, ASSET_EXTENSION_TYPES[i].extension))
		{
			return ASSET_EXTENSION_TYPES[i].type;
		}
	}
	return RES_DATA; /* any other file is a raw blob */
}

static int registry_scan_visit(void* visit_user, const char* path)
{
	registry_scan_state* state = (registry_scan_state*)visit_user;
	resource_type type;
	AbyssalReturnCode code;
	if(NULL == path)
	{
		return 0;
	}
	type = registry_type_from_extension(path);
	if(RES_NONE == type || NULL != asset_registry_find_path(state->registry, path))
	{
		return 0;
	}
	code = asset_registry_declare(state->registry, 0, type, path, NULL, 0);
	if(INVALID_PARAMETER_EXCEPTION == code)
	{
		/* this file only (bad / too long path, id collision): skip it, keep scanning */
		state->skipped++;
		registry_log(state->registry, RES_LOG_WARNING, "DEV scan: '%s' skipped (cannot be declared)", path);
		return 0;
	}
	state->code = code;
	return (RETURN_SUCCESS != code) ? 1 : 0;
}

AbyssalReturnCode asset_registry_scan_dev(asset_registry* registry, const file_system* fs, const char* root,
	uint32_t* skipped)
{
	registry_scan_state state;
	AbyssalReturnCode code;
	if(NULL != skipped)
	{
		*skipped = 0;
	}
	if(NULL == registry || NULL == fs || NULL == root)
	{
		return NULL_POINTER_EXCEPTION;
	}
	if(NULL == fs->list)
	{
		return INVALID_PARAMETER_EXCEPTION;
	}
	state.registry = registry;
	state.code = RETURN_SUCCESS;
	state.skipped = 0;
	code = fs->list(fs->user, root, registry_scan_visit, &state);
	if(NULL != skipped)
	{
		*skipped = state.skipped;
	}
	if(RETURN_SUCCESS != state.code)
	{
		return state.code;
	}
	return code;
}
