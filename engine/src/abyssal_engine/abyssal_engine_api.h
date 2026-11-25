/**
 * @file    abyssal_engine_api.h
 * @brief   Public API of libabyssal_engine (GLFW window + Vulkan renderer).
 *
 * @details Small, stable entry points for games that link the engine as a
 *          library. The engine internals (AbyssalDatas, subsystem vtables)
 *          stay private: games only see an opaque handle.
 *
 *          Typical use (game main):
 * @code
 *   AbyssalEngineOptions options;
 *   AbyssalEngineHandle* engine = NULL;
 *   abyssal_engine_options_init(&options);
 *   options.base_dir      = "C:/Games/MyGame";        // holds etc/ and res/
 *   options.config_path   = "etc/config.ini";         // engine-contract INI
 *   options.resources_dir = "res";                    // res/shaders/ (SPIR-V)
 *   if (ABYSSAL_ENGINE_OK == abyssal_engine_create(&options, &engine))
 *       abyssal_engine_run(engine);                   // returns when the window closes
 *   abyssal_engine_destroy(engine);
 * @endcode
 *
 *          Settings precedence and config keys follow docs/engine-contract.md
 *          (defaults < config file < command-line overrides). Call every
 *          function from the main thread (GLFW requirement).
 *
 * @par Français
 *          API publique de libabyssal_engine (fenêtre GLFW + rendu Vulkan).
 *          Les jeux ne voient qu'un handle opaque. Les réglages suivent
 *          docs/engine-contract.md. À appeler depuis le thread principal.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ABYSSAL_ENGINE_API_H_
#define _INC_ABYSSAL_ENGINE_API_H_

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C"
{
#endif

/** Version of this API (bumped on incompatible change). / Version de l'API. */
#define ABYSSAL_ENGINE_API_VERSION 1

/** Maximum GPU name length, terminator included (= VK_MAX_PHYSICAL_DEVICE_NAME_SIZE). */
#define ABYSSAL_ENGINE_GPU_NAME_SIZE 256

/**
 * @brief   Return codes; values equal the process exit codes of main.exe.
 *
 * @par Français
 *          Codes de retour ; valeurs identiques aux codes de sortie de main.exe.
 */
typedef enum AbyssalEngineStatus
{
	ABYSSAL_ENGINE_OK      = 0, /**< Success. / Succès. */
	ABYSSAL_ENGINE_FAILURE = 1, /**< Runtime failure (message on stderr). / Échec d'exécution. */
	ABYSSAL_ENGINE_USAGE   = 2  /**< Invalid options / arguments. / Options ou arguments invalides. */
} AbyssalEngineStatus;

/** Opaque engine instance. / Instance moteur opaque. */
typedef struct AbyssalEngineHandle AbyssalEngineHandle;

/**
 * @brief   One physical GPU, in Vulkan enumeration order.
 *
 * @par Français
 *          Un GPU physique, dans l'ordre d'énumération Vulkan.
 */
typedef struct AbyssalEngineGpu
{
	uint32_t vendor_id;                       /**< VkPhysicalDeviceProperties::vendorID. */
	uint32_t device_id;                       /**< VkPhysicalDeviceProperties::deviceID. */
	char     name[ABYSSAL_ENGINE_GPU_NAME_SIZE]; /**< deviceName (UTF-8). / Nom du périphérique. */
} AbyssalEngineGpu;

/**
 * @brief   Input of abyssal_engine_create(); initialise with
 *          abyssal_engine_options_init() then set the fields you need.
 *
 * @par Français
 *          Entrée de abyssal_engine_create() ; initialiser avec
 *          abyssal_engine_options_init() puis renseigner les champs utiles.
 */
typedef struct AbyssalEngineOptions
{
	/** Game root. The engine changes the process working directory to it
	 *  in abyssal_engine_create(), so relative paths (etc/, res/) resolve
	 *  from there. NULL = keep the current directory.
	 *  / Racine du jeu ; le moteur s'y place (chdir). NULL = inchangé. */
	const char *base_dir;

	/** Config file (docs/engine-contract.md). NULL = "etc/config.ini"
	 *  relative to base_dir. A relative path is resolved against the
	 *  working directory at the time of the call (before the chdir).
	 *  A missing file is not an error (defaults are used).
	 *  / Fichier de config ; NULL = etc/config.ini sous base_dir. */
	const char *config_path;

	/** Engine resources directory (expects shaders/triangle.vert.spv and
	 *  shaders/base.frag.spv). NULL = "res" relative to base_dir. Relative
	 *  = against base_dir. Games ship their own copy (the engine installs
	 *  a generic default set in <prefix>/share/abyssal_engine/res).
	 *  / Répertoire des ressources moteur ; NULL = "res" sous base_dir. */
	const char *resources_dir;

	/** Optional command-line overrides, same syntax as main.exe
	 *  (docs/engine-contract.md section 4), argv[0] is skipped. --config
	 *  given here replaces config_path. --help and --list-gpus are refused
	 *  (ABYSSAL_ENGINE_USAGE): use abyssal_engine_main() or
	 *  abyssal_engine_print_gpus() for those. argc = 0 / argv = NULL: none.
	 *  / Surcharges ligne de commande optionnelles (argv[0] ignoré). */
	int    argc;
	char **argv;

	/** Stop the render loop after this many frames (0 = run until the
	 *  window is closed). For automated tests and demos.
	 *  / Arrêt après ce nombre d'images (0 = jusqu'à fermeture). */
	unsigned long max_frames;
} AbyssalEngineOptions;

/**
 * @brief   Set every field of @p options to its default (all NULL / 0).
 *
 * @param[out] options  Options to initialise (must not be NULL).
 */
void abyssal_engine_options_init(AbyssalEngineOptions *options);

/**
 * @brief   Create the engine: parse overrides, chdir to base_dir, early
 *          initialisation (audio, GLFW, Vulkan instance).
 *
 * @details No window is opened yet. On failure *out is set to NULL and
 *          nothing needs to be destroyed.
 *
 * @par Français
 *          Crée le moteur : surcharges, chdir vers base_dir, initialisation
 *          précoce (audio, GLFW, instance Vulkan). Aucune fenêtre ouverte.
 *
 * @param[in]  options  Options (NULL = all defaults).
 * @param[out] out      Receives the new handle.
 * @return  ABYSSAL_ENGINE_OK, ABYSSAL_ENGINE_USAGE (bad overrides) or
 *          ABYSSAL_ENGINE_FAILURE.
 */
int abyssal_engine_create(const AbyssalEngineOptions *options, AbyssalEngineHandle **out);

/**
 * @brief   Load the settings, select the GPU, open the window, render until
 *          the window is closed (or max_frames), then release the window and
 *          the Vulkan objects.
 *
 * @details Can be called once per handle (a second call returns
 *          ABYSSAL_ENGINE_FAILURE). Prints "Using GPU: ..." on stdout.
 *
 * @par Français
 *          Charge les réglages, choisit le GPU, ouvre la fenêtre, dessine
 *          jusqu'à fermeture puis libère fenêtre et objets Vulkan. Un seul
 *          appel par handle.
 *
 * @param[in,out] engine  Handle from abyssal_engine_create().
 * @return  ABYSSAL_ENGINE_OK or ABYSSAL_ENGINE_FAILURE.
 */
int abyssal_engine_run(AbyssalEngineHandle *engine);

/**
 * @brief   Free the handle (NULL is accepted).
 *
 * @param[in] engine  Handle to free.
 */
void abyssal_engine_destroy(AbyssalEngineHandle *engine);

/**
 * @brief   Enumerate the physical GPUs without opening a window.
 *
 * @par Français
 *          Énumère les GPU physiques sans ouvrir de fenêtre.
 *
 * @param[out] gpus      Destination array (may be NULL if capacity is 0).
 * @param[in]  capacity  Number of entries available in gpus.
 * @param[out] count     Receives the total number of devices (may exceed
 *                       capacity; only min(count, capacity) are written).
 * @return  ABYSSAL_ENGINE_OK, ABYSSAL_ENGINE_FAILURE if Vulkan is
 *          unavailable, ABYSSAL_ENGINE_USAGE if count is NULL.
 */
int abyssal_engine_list_gpus(AbyssalEngineGpu *gpus, size_t capacity, size_t *count);

/**
 * @brief   Print the GPU list in the `--list-gpus` format of the contract.
 *
 * @param[in] out  Destination stream.
 * @return  ABYSSAL_ENGINE_OK or ABYSSAL_ENGINE_FAILURE.
 */
int abyssal_engine_print_gpus(FILE *out);

/**
 * @brief   Full main.exe behaviour: parse the command line of the contract,
 *          handle --help / --list-gpus, chdir to the parent of the
 *          executable directory, then create/run/destroy.
 *
 * @par Français
 *          Comportement complet de main.exe (ligne de commande du contrat).
 *
 * @param[in] argc  Argument count.
 * @param[in] argv  Argument vector.
 * @return  Process exit code (0, 1 or 2 as documented in the contract).
 */
int abyssal_engine_main(int argc, char **argv);

/**
 * @brief   Library version string, e.g. "1.0.0".
 *
 * @return  Static string, never NULL.
 */
const char *abyssal_engine_version(void);

#ifdef __cplusplus
}
#endif

#endif /* _INC_ABYSSAL_ENGINE_API_H_ */
