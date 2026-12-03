/**
 * @file    asset_registry.h
 * @brief   INTERNAL: inventory of the assets the resource manager may load.
 *
 * @details Maps asset id <-> normalised logical path <-> type, plus the
 *          dependency ids declared by a manifest. Append-only table grown
 *          on demand by chunks of entries that never move (asset_info
 *          pointers stay valid until destroy), with two open-addressing
 *          indexes (path hash, id) rebuilt at double size before they are
 *          half full; capacity is a maximum, nothing is preallocated. Policies: DEV mode
 *          auto-declares an unknown path requested with an explicit type
 *          (one WARNING), PROD mode refuses it (RESOURCE_UNDECLARED_EXCEPTION).
 *          Manifest format (line based UTF-8 text):
 *          @code
 *          abyssal-manifest 1
 *          # comment
 *          <id>\t<type>\t<path>[\t<dep_id>,<dep_id>...]
 *          @endcode
 *          id: decimal or 0x-hex (0 = derived from the path);
 *          type: data|text|image|texture|audio|model|shader|font or a number
 *          that is one of those built-in ids or >= RES_USER_BASE (the
 *          reserved range in between is refused). Fields are separated by
 *          one tab and must not start or end with a space; a line holding a
 *          NUL byte or longer than the internal line limit (RES_PATH_MAX +
 *          512 bytes) is refused. Blank lines and '#' comments may be
 *          indented.
 *
 * @par Français
 *          Inventaire des assets chargeables : id <-> chemin logique
 *          normalisé <-> type, plus les dépendances du manifeste. Table en
 *          ajout seul allouée une fois. Mode DEV : un chemin inconnu demandé
 *          avec un type explicite est déclaré automatiquement (un WARNING) ;
 *          mode PROD : refus (RESOURCE_UNDECLARED_EXCEPTION). Manifeste texte
 *          ligne à ligne (format ci-dessus).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ASSET_REGISTRY_H_
#define _INC_ASSET_REGISTRY_H_

#include "resources/fs/file_system.h"
#include "resources/resource_types.h"

#ifdef __cplusplus
extern "C"
{
#endif

/** Manifest header line. / Ligne d'en-tête du manifeste. */
#define ASSET_MANIFEST_HEADER "abyssal-manifest 1"

/** asset_info.flags: declared automatically in DEV mode. / Déclaré automatiquement en mode DEV. */
#define ASSET_FLAG_AUTO_DECLARED 1u

/**
 * @brief   Undeclared-asset policy.
 *
 * @par Français
 *          Politique pour les assets non déclarés.
 */
typedef enum
{
	ASSET_MODE_DEV = 0, /**< Auto-declare unknown paths (warning). / Déclaration auto (warning). */
	ASSET_MODE_PROD     /**< Refuse unknown paths. / Refus des chemins inconnus. */
} asset_registry_mode;

/**
 * @brief   One declared asset.
 *
 * @par Français
 *          Un asset déclaré.
 */
typedef struct asset_info
{
	asset_id id;                 /**< Non-zero, unique. / Non nul, unique. */
	resource_type type;          /**< Declared type. / Type déclaré. */
	uint32_t flags;              /**< ASSET_FLAG_*. */
	uint32_t dep_count;          /**< Valid entries of deps. / Entrées valides de deps. */
	asset_id deps[RES_MAX_DEPS]; /**< Dependency ids (resolved at load). / Ids des dépendances. */
	char path[RES_PATH_MAX];     /**< Normalised logical path. / Chemin logique normalisé. */
} asset_info;

/**
 * @brief   Creation parameters.
 *
 * @par Français
 *          Paramètres de création.
 */
typedef struct asset_registry_config
{
	uint32_t capacity;            /**< Max assets (0 = grow on demand up to 1 << 20). / Nombre max d'assets (0 = croissance à la demande). */
	asset_registry_mode mode;     /**< DEV or PROD. */
	resource_allocator allocator; /**< alloc NULL = malloc/free. */
	resource_log_fn log;          /**< NULL = silent. / NULL = muet. */
	void* log_user;               /**< User pointer of log. / Pointeur utilisateur du log. */
} asset_registry_config;

/** Opaque registry. / Registre opaque. */
typedef struct asset_registry asset_registry;

/**
 * @brief   Normalise a logical path: '\\' -> '/', drop "./" segments and
 *          repeated '/', refuse "..", absolute paths, empty paths and paths
 *          that do not fit in cap.
 *
 * @par Français
 *          Normalise un chemin logique ; refuse "..", les chemins absolus,
 *          vides ou trop longs.
 *
 * @param[in]  path  Input path.
 * @param[out] out   Output buffer.
 * @param[in]  cap   Size of out.
 * @return  RETURN_SUCCESS, NULL_POINTER_EXCEPTION or INVALID_PARAMETER_EXCEPTION.
 */
AbyssalReturnCode asset_path_normalize(const char* path, char* out, size_t cap);

/**
 * @brief   Id derived from a normalised path (FNV-1a 32, never 0).
 *
 * @par Français
 *          Id dérivé d'un chemin normalisé (FNV-1a 32, jamais 0).
 */
asset_id asset_id_from_path(const char* normalized_path);

/**
 * @brief   Parse a type name ("text", "data", ...) or a decimal/hex number.
 *          A number must be a built-in type id (RES_DATA..RES_FONT) or
 *          >= RES_USER_BASE.
 *
 * @par Français
 *          Analyse un nom de type ou un nombre (id intégré ou >= RES_USER_BASE).
 *
 * @return  The type, RES_NONE if unknown or reserved. / Le type, RES_NONE si inconnu ou réservé.
 */
resource_type asset_type_from_name(const char* name);

/** Fill config with defaults (capacity 0 = grow on demand, DEV, malloc, silent). / Valeurs par défaut (capacité 0 = à la demande). */
void asset_registry_config_init(asset_registry_config* config);

/**
 * @brief   Create a registry: the registry and two small indexes; entries
 *          are allocated by chunks on demand.
 *
 * @par Français
 *          Crée un registre : le registre et deux petits index ; les entrées
 *          sont allouées par blocs à la demande.
 *
 * @return  RETURN_SUCCESS, NULL_POINTER_EXCEPTION, INVALID_PARAMETER_EXCEPTION,
 *          MEMORY_ALLOCATION_EXCEPTION.
 */
AbyssalReturnCode asset_registry_create(const asset_registry_config* config, asset_registry** out);

/** Destroy a registry (NULL accepted). / Détruit un registre (NULL accepté). */
void asset_registry_destroy(asset_registry* registry);

/**
 * @brief   Declare an asset. id 0 = asset_id_from_path. Declaring the exact
 *          same (id, type, path, dependency list in the same order) again is
 *          accepted (no-op).
 *
 * @par Français
 *          Déclare un asset. id 0 = dérivé du chemin. Redéclarer à
 *          l'identique (dépendances comprises) est accepté (sans effet).
 *
 * @return  RETURN_SUCCESS; INVALID_PARAMETER_EXCEPTION (bad path, type
 *          RES_NONE, too many deps, id collision, path redeclared with
 *          another id/type/dependency list); RESOURCE_TABLE_FULL_EXCEPTION
 *          (also for a DEV auto-declare through asset_registry_resolve);
 *          NULL_POINTER_EXCEPTION.
 */
AbyssalReturnCode asset_registry_declare(asset_registry* registry, asset_id id, resource_type type,
	const char* path, const asset_id* deps, uint32_t dep_count);

/**
 * @brief   Find an asset by logical path (normalised before lookup).
 *
 * @par Français
 *          Cherche un asset par chemin logique (normalisé avant).
 *
 * @return  Pointer valid until destroy, or NULL. / Pointeur valide jusqu'à destroy, ou NULL.
 */
const asset_info* asset_registry_find_path(const asset_registry* registry, const char* path);

/** Find an asset by id; NULL if unknown. / Cherche un asset par id ; NULL si inconnu. */
const asset_info* asset_registry_find_id(const asset_registry* registry, asset_id id);

/**
 * @brief   Resolve a request by path with the undeclared policy: declared ->
 *          type check (RES_NONE accepts the declared type); undeclared ->
 *          DEV auto-declare (WARNING) or PROD RESOURCE_UNDECLARED_EXCEPTION.
 *
 * @par Français
 *          Résout une requête par chemin avec la politique non-déclarée.
 *
 * @return  RETURN_SUCCESS (*out set), RESOURCE_TYPE_EXCEPTION,
 *          RESOURCE_UNDECLARED_EXCEPTION, INVALID_PARAMETER_EXCEPTION, ...
 */
AbyssalReturnCode asset_registry_resolve(asset_registry* registry, resource_type type, const char* path,
	const asset_info** out);

/**
 * @brief   Parse a manifest held in memory. Pass 1 checks the syntax of
 *          every line (nothing declared on error), pass 2 declares. A
 *          declare error in pass 2 (collision) leaves the earlier lines
 *          declared.
 *
 * @par Français
 *          Analyse un manifeste en mémoire. Passe 1 : syntaxe (rien n'est
 *          déclaré en cas d'erreur) ; passe 2 : déclarations.
 *
 * @param registry      Asset registry the declarations are added to.
 * @param text          Manifest text in memory.
 * @param size          Size of text in bytes.
 * @param[out] error_line  Optional: 1-based line of the first error, 0 if none.
 * @return  RETURN_SUCCESS, INVALID_PARAMETER_EXCEPTION (syntax or wrong header
 *          line), EMPTY_DATAS_EXCEPTION (no header at all), or the
 *          asset_registry_declare error.
 */
AbyssalReturnCode asset_registry_parse_manifest(asset_registry* registry, const char* text, size_t size,
	uint32_t* error_line);

/**
 * @brief   Read a manifest through fs, then asset_registry_parse_manifest.
 *
 * @par Français
 *          Lit un manifeste via fs puis l'analyse.
 */
AbyssalReturnCode asset_registry_load_manifest(asset_registry* registry, const file_system* fs, const char* path,
	uint32_t* error_line);

/**
 * @brief   DEV scan: declare every file below root reported by fs->list,
 *          typed by extension, ASCII case-insensitive (.TTF matches too):
 *          .txt/.json/.ini -> RES_TEXT, .ttf/.otf -> RES_FONT, .png ->
 *          RES_IMAGE, .ogg -> RES_AUDIO, .spv -> RES_SHADER, .bin/.dat and
 *          any other file (no extension included) -> RES_DATA.
 *          Files already declared are kept. A file that cannot be declared
 *          on its own (invalid or too long path, id collision: declare
 *          returns INVALID_PARAMETER_EXCEPTION) is skipped with one WARNING
 *          and the scan goes on; a full registry or a fs->list error stops
 *          the scan and is returned (files declared before stay declared).
 *
 * @par Français
 *          Scan DEV : déclare chaque fichier sous root via fs->list, typé
 *          par extension (inconnue -> RES_DATA).
 *          Un fichier non déclarable est ignoré (WARNING) ; registre plein ou
 *          erreur de list : arrêt.
 *
 * @param registry      Asset registry to declare into.
 * @param fs            File system used to list the files below root.
 * @param root          Directory root of the scan.
 * @param[out] skipped  Optional: number of skipped files. / Optionnel : fichiers ignorés.
 * @return  RETURN_SUCCESS (even with skipped files), NULL_POINTER_EXCEPTION,
 *          INVALID_PARAMETER_EXCEPTION (fs->list missing),
 *          RESOURCE_TABLE_FULL_EXCEPTION, or the fs->list error.
 */
AbyssalReturnCode asset_registry_scan_dev(asset_registry* registry, const file_system* fs, const char* root,
	uint32_t* skipped);

/** Number of declared assets. / Nombre d'assets déclarés. */
uint32_t asset_registry_count(const asset_registry* registry);

/** Current policy. / Politique courante. */
asset_registry_mode asset_registry_get_mode(const asset_registry* registry);

#ifdef __cplusplus
}
#endif

#endif /* _INC_ASSET_REGISTRY_H_ */
