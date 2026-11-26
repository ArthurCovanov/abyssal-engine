/**
 * @file    resource_loader.h
 * @brief   INTERNAL: per-type loader interface of the resource manager.
 *
 * @details A loader turns bytes into a payload in up to two steps:
 *          decode (pure CPU, bytes -> cpu object; may declare dependencies
 *          and report memory) and optional finalize (cpu object -> final
 *          payload, the step where GPU/audio objects will be created in
 *          Phase 3; it runs on the thread that calls resource_manager_update).
 *          Every callback receives a resource_loader_ctx that gives the
 *          manager's allocator, the logical path, memory reporting (decode /
 *          finalize / make_placeholder) and dependency reporting (decode only:
 *          elsewhere resource_loader_add_dependency returns
 *          RESOURCE_NOT_READY_EXCEPTION).
 *          Loader callbacks must not call the resource manager API.
 *
 *          Ownership: the bytes given to decode belong to the manager. A
 *          loader may leave *cpu_out set when decode returns an error: the
 *          manager then discards that object (below), so the loader must not
 *          free it itself. After finalize the manager destroys the cpu object
 *          with destroy_cpu, unless a successful finalize returned it as the
 *          payload; on a finalize error the cpu object is always given to
 *          destroy_cpu (also when the loader set *payload_out = cpu), and a
 *          distinct non-NULL *payload_out is given to destroy.
 *          With finalize == NULL the cpu object IS the payload: a discarded
 *          decode result (decode error, cycle, failed dependency in strict
 *          mode) is then given to destroy, and destroy_cpu is never called.
 *
 * @par Français
 *          Interface de loader par type. decode (CPU pur : octets -> objet
 *          CPU, peut déclarer des dépendances et la mémoire), puis finalize
 *          optionnel (objet CPU -> charge utile finale ; création GPU/audio en
 *          phase 3). Chaque callback reçoit un resource_loader_ctx
 *          (allocateur, chemin, dépendances, mémoire). Les callbacks
 *          n'appellent pas l'API du gestionnaire.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_RESOURCE_LOADER_H_
#define _INC_RESOURCE_LOADER_H_

#include "resources/resource_types.h"

#ifdef __cplusplus
extern "C"
{
#endif

/** Largest loader user block copied by the manager (resource_loader.user_size). / Taille max copiée. */
#define RES_LOADER_USER_COPY_MAX 64u

/** Opaque loader context (owned by the manager). / Contexte de loader opaque (possédé par le gestionnaire). */
typedef struct resource_loader_ctx resource_loader_ctx;

/**
 * @brief   Loader vtable (copied by value at registration).
 *
 * @par Français
 *          Vtable de loader (copiée par valeur à l'enregistrement).
 */
typedef struct resource_loader
{
	resource_type type; /**< Handled type (unique per manager). / Type géré (unique par gestionnaire). */
	const char* name;   /**< Diagnostic name (static string). / Nom de diagnostic (chaîne statique). */
	void* user;         /**< Passed back to every callback. / Rendu à chaque callback. */
	/**
	 * 0: user is passed as is (the caller keeps what it points to alive
	 * until shutdown). 1..RES_LOADER_USER_COPY_MAX: at registration the
	 * manager copies user_size bytes of *user into storage owned by the
	 * loader slot and passes that copy to every callback, so *user may be
	 * short-lived (e.g. resource_loader_limits on the stack).
	 * 0 : user transmis tel quel ; > 0 : le gestionnaire copie user_size
	 * octets de *user à l'enregistrement et passe cette copie.
	 */
	size_t user_size;

	/** Required. bytes -> *cpu_out (non-NULL on success). / Requis. octets -> *cpu_out. */
	AbyssalReturnCode (*decode)(void* user, resource_loader_ctx* ctx, const void* bytes, size_t size, void** cpu_out);

	/** Optional (NULL = cpu object is the payload). / Optionnel (NULL = l'objet CPU est la charge utile). */
	AbyssalReturnCode (*finalize)(void* user, resource_loader_ctx* ctx, void* cpu, void** payload_out);

	/** Required if finalize is set (unused otherwise): destroy a cpu object. / Requis si finalize : détruit un objet CPU. */
	void (*destroy_cpu)(void* user, resource_loader_ctx* ctx, void* cpu);

	/** Required: destroy a payload (unload, shutdown). / Requis : détruit une charge utile. */
	void (*destroy)(void* user, resource_loader_ctx* ctx, void* payload);

	/** Optional: build the type placeholder at registration. / Optionnel : construit le placeholder du type. */
	AbyssalReturnCode (*make_placeholder)(void* user, resource_loader_ctx* ctx, void** payload_out);
} resource_loader;

/**
 * @brief   Declare a dependency of the resource being decoded / finalized.
 *          The manager requests it after decode (+1 reference held by the
 *          parent until the parent is unloaded) and publishes the parent
 *          only after every dependency is LOADED or FAILED.
 *
 * @par Français
 *          Déclare une dépendance de la ressource en cours de décodage. Le
 *          gestionnaire la demande après decode (+1 référence gardée par le
 *          parent jusqu'à son déchargement).
 *
 * @return  RETURN_SUCCESS, NULL_POINTER_EXCEPTION, RESOURCE_TABLE_FULL_EXCEPTION
 *          (more than RES_MAX_DEPS), RESOURCE_NOT_READY_EXCEPTION (called
 *          outside decode), INVALID_PARAMETER_EXCEPTION (path too long).
 */
AbyssalReturnCode resource_loader_add_dependency(resource_loader_ctx* ctx, resource_type type, const char* path);

/** Report the memory estimate of the object being built (replaces the previous value). / Déclare l'estimation mémoire. */
void resource_loader_set_memory(resource_loader_ctx* ctx, size_t cpu_bytes, size_t gpu_bytes);

/** Logical path of the resource ("" for a placeholder). / Chemin logique ("" pour un placeholder). */
const char* resource_loader_path(const resource_loader_ctx* ctx);

/** Allocate through the manager's allocator. / Alloue via l'allocateur du gestionnaire. */
void* resource_loader_alloc(resource_loader_ctx* ctx, size_t size);

/** Free memory from resource_loader_alloc (NULL accepted). / Libère une mémoire de resource_loader_alloc. */
void resource_loader_free(resource_loader_ctx* ctx, void* pointer);

/**
 * @brief   Payload of RES_TEXT: length bytes then a NUL.
 *
 * @par Français
 *          Charge utile de RES_TEXT : length octets puis un NUL.
 */
typedef struct resource_text
{
	size_t length; /**< Bytes, NUL excluded. / Octets, NUL exclu. */
	char text[];   /**< NUL-terminated. / Terminé par NUL. */
} resource_text;

/**
 * @brief   Payload of RES_DATA: a raw copy of the file.
 *
 * @par Français
 *          Charge utile de RES_DATA : copie brute du fichier.
 */
typedef struct resource_data
{
	size_t size;           /**< Bytes. / Octets. */
	unsigned char bytes[]; /**< File content. / Contenu du fichier. */
} resource_data;

/** Size of the font name buffers, NUL included. / Taille des noms de police, NUL compris. */
#define RES_FONT_NAME_MAX 64u

/**
 * @brief   Payload of RES_FONT: the raw TTF/OTF file, kept alive as long as
 *          the resource is loaded (FreeType's FT_New_Memory_Face reads from
 *          the caller's buffer and requires it to outlive the face), plus
 *          the metadata read by FreeType when the file was validated at
 *          decode (the face is closed right after: no FreeType object lives
 *          in the payload). Glyph cache / atlas: GPU phase.
 *
 * @par Français
 *          Charge utile de RES_FONT : le fichier TTF/OTF brut, conservé tant
 *          que la ressource est chargée, et les métadonnées lues par FreeType
 *          lors de la validation au décodage (face refermée aussitôt).
 *          Cache de glyphes / atlas : phase GPU.
 */
typedef struct resource_font
{
	size_t size;           /**< Bytes (0 for the placeholder). / Octets (0 pour le placeholder). */
	int is_placeholder;    /**< 1 for the built-in placeholder: no font, consumers must check it. / 1 pour le placeholder : pas de police. */
	int is_scalable;       /**< 1 for an outline (scalable) face. / 1 pour une face vectorielle. */
	uint32_t num_faces;    /**< Faces in the file (>= 1, 0 for the placeholder). / Faces du fichier. */
	uint32_t num_glyphs;   /**< Glyphs of face 0. / Glyphes de la face 0. */
	uint32_t units_per_em; /**< Design units per EM of face 0 (0 for bitmap fonts). / Unités par EM. */
	char family_name[RES_FONT_NAME_MAX]; /**< Face 0 family ("" if none), truncated. / Famille de la face 0. */
	char style_name[RES_FONT_NAME_MAX];  /**< Face 0 style ("" if none), truncated. / Style de la face 0. */
	unsigned char bytes[]; /**< Font file content. / Contenu du fichier de police. */
} resource_font;

/** RGBA8 channel count of every resource_image. / Nombre de canaux RGBA8 de toute resource_image. */
#define RES_IMAGE_CHANNELS 4u
/** Default largest accepted image width / height. / Largeur / hauteur max par défaut. */
#define RES_IMAGE_MAX_DIMENSION_DEFAULT 16384u
/** Default largest decoded image (width * height * 4) in bytes (256 MiB). / Taille max par défaut d'une image décodée. */
#define RES_IMAGE_MAX_BYTES_DEFAULT ((size_t)256u * 1024u * 1024u)
/** Default largest decoded PCM size in bytes (256 MiB). / Taille PCM décodée max par défaut. */
#define RES_AUDIO_MAX_BYTES_DEFAULT ((size_t)256u * 1024u * 1024u)
/** Default largest font file in bytes (64 MiB). / Taille max par défaut d'un fichier de police. */
#define RES_FONT_MAX_BYTES_DEFAULT ((size_t)64u * 1024u * 1024u)
/** Largest accepted audio channel count (mono, stereo). / Nombre de canaux audio max. */
#define RES_AUDIO_MAX_CHANNELS 2u

/**
 * @brief   Payload of RES_IMAGE: CPU pixels, always RGBA8, rows top to
 *          bottom, no padding (row stride = width * 4). One allocation:
 *          pixels points just after the header.
 *
 * @par Français
 *          Charge utile de RES_IMAGE : pixels CPU, toujours RGBA8, lignes de
 *          haut en bas, sans remplissage. Une seule allocation.
 */
typedef struct resource_image
{
	uint32_t width;        /**< Pixels. / Pixels. */
	uint32_t height;       /**< Pixels. / Pixels. */
	uint32_t channels;     /**< Always RES_IMAGE_CHANNELS (4). / Toujours 4. */
	int is_placeholder;    /**< 1 for the 8x8 checkerboard. / 1 pour le damier 8x8. */
	size_t size;           /**< width * height * 4 bytes. / Octets des pixels. */
	unsigned char* pixels; /**< RGBA8 bytes. / Octets RGBA8. */
} resource_image;

/**
 * @brief   Payload of RES_AUDIO: whole decoded stream, interleaved signed
 *          16-bit PCM in host byte order (left, right for stereo). One
 *          allocation: samples points just after the header.
 *
 * @par Français
 *          Charge utile de RES_AUDIO : flux entier décodé, PCM 16 bits signé
 *          entrelacé, ordre d'octets de l'hôte. Une seule allocation.
 */
typedef struct resource_audio_pcm
{
	uint32_t channels;     /**< 1 or 2. / 1 ou 2. */
	uint32_t sample_rate;  /**< Hz. */
	uint64_t frames;       /**< Samples per channel. / Échantillons par canal. */
	int is_placeholder;    /**< 1 for the one-frame silence. / 1 pour le silence d'une trame. */
	size_t size;           /**< frames * channels * 2 bytes. / Octets des échantillons. */
	int16_t* samples;      /**< frames * channels samples. / Échantillons. */
} resource_audio_pcm;

/**
 * @brief   Payload of RES_SHADER: a validated SPIR-V module in host byte
 *          order (a byte-swapped module is swapped back at decode), stored in
 *          uint32_t words (aligned). size_bytes = word_count * 4.
 *
 * @par Français
 *          Charge utile de RES_SHADER : module SPIR-V validé, dans l'ordre
 *          d'octets de l'hôte (un module inversé est remis à l'endroit),
 *          stocké en mots uint32_t alignés.
 */
typedef struct resource_shader
{
	size_t size_bytes;     /**< Bytes (multiple of 4, >= 20). / Octets (multiple de 4, >= 20). */
	size_t word_count;     /**< size_bytes / 4. */
	int is_placeholder;    /**< 1 for the embedded fallback module. / 1 pour le module de secours. */
	uint32_t words[];      /**< words[0] == RES_SPIRV_MAGIC. */
} resource_shader;

/**
 * @brief   Limits of the built-in decoders, given as the loader user
 *          pointer. NULL or a 0 field = default (zero-initialise the struct
 *          to get every default). The image / audio / font constructors set
 *          user_size = sizeof(resource_loader_limits): the manager copies
 *          the values at registration, so the struct may be short-lived
 *          (a stack variable is fine).
 *
 * @par Français
 *          Limites des décodeurs intégrés, passées comme pointeur
 *          utilisateur du loader. NULL ou champ à 0 = valeur par défaut. Le
 *          gestionnaire copie les valeurs à l'enregistrement : la struct
 *          peut être temporaire.
 */
typedef struct resource_loader_limits
{
	uint32_t image_max_dimension; /**< Largest width / height (0 = RES_IMAGE_MAX_DIMENSION_DEFAULT). */
	size_t image_max_bytes;       /**< Largest decoded pixels, width * height * 4, checked from the
	                                   header before allocating (0 = RES_IMAGE_MAX_BYTES_DEFAULT). /
	                                   Pixels décodés max, vérifié sur l'en-tête avant allocation. */
	size_t audio_max_bytes;       /**< Largest decoded PCM (0 = RES_AUDIO_MAX_BYTES_DEFAULT). A stream whose
	                                   claimed length exceeds it fails before decoding. */
	size_t audio_reserve_bytes;   /**< Largest FIRST PCM reservation (0 = 64 x the compressed size): bounds
	                                   what a forged length hint can reserve; longer streams grow by
	                                   doubling up to audio_max_bytes. / Première réservation PCM max. */
	size_t font_max_bytes;        /**< Largest font file, checked before FreeType (0 = RES_FONT_MAX_BYTES_DEFAULT). */
} resource_loader_limits;

/**
 * @brief   Fill out with the built-in RES_TEXT loader (loaders/loader_text.c).
 *          Placeholder: "<missing text>".
 *
 * @par Français
 *          Remplit out avec le loader RES_TEXT intégré. Placeholder : "<missing text>".
 */
void resource_loader_text(resource_loader* out);

/**
 * @brief   Fill out with the built-in RES_DATA loader (loaders/loader_data.c).
 *          Placeholder: zero-length blob.
 *
 * @par Français
 *          Remplit out avec le loader RES_DATA intégré. Placeholder : blob vide.
 */
void resource_loader_data(resource_loader* out);

/**
 * @brief   Fill out with the built-in RES_FONT loader (loader/font/loader_font.c,
 *          needs FreeType): FreeType must open face 0 of the file from memory
 *          (FT_New_Memory_Face) or decode fails with RESOURCE_DECODE_EXCEPTION;
 *          the metadata is copied and the face and FreeType library are closed
 *          at once; the payload keeps the file bytes. A zero-byte file fails
 *          with EMPTY_DATAS_EXCEPTION, a file above limits->font_max_bytes
 *          (default 64 MiB; limits NULL = defaults, copied at registration)
 *          with RESOURCE_DECODE_EXCEPTION before FreeType is called. Placeholder: zero-length blob with
 *          is_placeholder = 1 (no embedded font file).
 *
 * @par Français
 *          Remplit out avec le loader RES_FONT intégré (FreeType) : la face 0
 *          doit s'ouvrir depuis la mémoire, sinon RESOURCE_DECODE_EXCEPTION ;
 *          métadonnées copiées, face et bibliothèque fermées aussitôt ; la
 *          charge utile garde les octets. Placeholder : blob vide marqué
 *          is_placeholder (pas de police embarquée).
 */
void resource_loader_font(resource_loader* out, const resource_loader_limits* limits);

/**
 * @brief   Fill out with the built-in RES_IMAGE loader (loader/png/loader_image.c,
 *          needs libpng): PNG from memory -> RGBA8 (16-bit stripped, palette
 *          and gray expanded, tRNS -> alpha, opaque alpha added). limits
 *          (NULL = defaults; copied at registration, see user_size) bounds width and height (image_max_dimension) and
 *          the decoded size width * height * 4 (image_max_bytes): both are
 *          checked on the IHDR header before any allocation, so a tiny
 *          crafted file cannot request a huge buffer. Errors: corrupt /
 *          truncated data, a dimension of 0 or above the limit, or a size
 *          above image_max_bytes -> RESOURCE_DECODE_EXCEPTION. Placeholder: 8x8 magenta / black
 *          checkerboard (one pixel per cell).
 *
 * @par Français
 *          Remplit out avec le loader RES_IMAGE intégré (libpng) : PNG en
 *          mémoire -> RGBA8. limits (NULL = défauts, copiées à
 *          l'enregistrement) borne largeur, hauteur et taille décodée (vérifiées
 *          sur l'en-tête avant allocation). Données corrompues ou limite
 *          dépassée -> RESOURCE_DECODE_EXCEPTION. Placeholder :
 *          damier 8x8 magenta / noir.
 */
void resource_loader_image(resource_loader* out, const resource_loader_limits* limits);

/**
 * @brief   Fill out with the built-in RES_AUDIO loader (loader/ogg/loader_audio.c,
 *          needs vorbisfile): whole Ogg Vorbis stream from memory ->
 *          interleaved 16-bit PCM. 1 or 2 channels only (more ->
 *          RESOURCE_DECODE_EXCEPTION, like the OpenAL formats the engine
 *          uses); every chained link must keep the channel count and rate.
 *          The decoded size is bounded by limits->audio_max_bytes; the first
 *          buffer reservation trusts the stream's length hint only up to
 *          limits->audio_reserve_bytes (default 64 x the input size), then
 *          grows by doubling. Inputs above LONG_MAX bytes are refused. Errors:
 *          not Ogg Vorbis / corrupt -> RESOURCE_DECODE_EXCEPTION, over the
 *          limit -> RESOURCE_DECODE_EXCEPTION. Placeholder: one frame of
 *          silence, mono, 44100 Hz.
 *
 * @par Français
 *          Remplit out avec le loader RES_AUDIO intégré (vorbisfile) : flux
 *          Ogg Vorbis entier -> PCM 16 bits entrelacé. 1 ou 2 canaux
 *          seulement. Taille bornée par limits->audio_max_bytes. Placeholder :
 *          une trame de silence, mono, 44100 Hz.
 */
void resource_loader_audio(resource_loader* out, const resource_loader_limits* limits);

/**
 * @brief   Fill out with the built-in RES_SHADER loader (loader/shader/loader_shader.c,
 *          no external library): validates the SPIR-V header (spirv_module_check)
 *          and copies the words into aligned memory, swapped to host order if
 *          needed. Errors: RESOURCE_DECODE_EXCEPTION. Placeholder: embedded
 *          minimal fragment shader module (passes the same check).
 *
 * @par Français
 *          Remplit out avec le loader RES_SHADER intégré (aucune bibliothèque) :
 *          valide l'en-tête SPIR-V et copie les mots en mémoire alignée.
 *          Placeholder : petit module fragment embarqué.
 */
void resource_loader_shader(resource_loader* out);

#ifdef __cplusplus
}
#endif

#endif /* _INC_RESOURCE_LOADER_H_ */
