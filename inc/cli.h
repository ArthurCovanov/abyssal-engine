/**
 * @file    cli.h
 * @brief   Command-line options of the engine executable.
 *
 * @details Declares @c cli_options_t (the parsed command line), the parser,
 *          the usage printer and the path helper used to resolve --config
 *          before the engine changes its working directory. Applying the
 *          options on top of the configuration file is done by config.h
 *          (apply_cli_options / load_settings). The option list and the
 *          precedence rules are documented in docs/engine-contract.md.
 *
 * @par Français
 *          Options de ligne de commande de l'exécutable moteur. Déclare
 *          @c cli_options_t (ligne de commande analysée), l'analyseur,
 *          l'affichage de l'aide et l'aide de chemin qui résout --config
 *          avant que le moteur ne change de répertoire courant.
 *          L'application des options par-dessus le fichier de configuration
 *          est faite par config.h. Options et priorités : voir
 *          docs/engine-contract.md.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_CLI_H_
#define _INC_CLI_H_

#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C"
{
#endif

/** Exit code for command-line errors. / Code de sortie des erreurs de ligne de commande. */
#define CLI_EXIT_USAGE 2

/**
 * @brief   Parsed command line (strings point into argv, not owned).
 *
 * @par Français
 *          Ligne de commande analysée (les chaînes pointent dans argv, non
 *          détenues).
 */
typedef struct
{
	const char* config_path;     /**< --config value or NULL. / Valeur de --config ou NULL. */
	int list_gpus;               /**< --list-gpus given. / --list-gpus présent. */
	int help;                    /**< --help given. / --help présent. */

	int has_gpu_id;              /**< --gpu-id given. / --gpu-id présent. */
	uint32_t gpu_vendor_id;      /**< Parsed vendor id. / Identifiant fabricant analysé. */
	uint32_t gpu_device_id;      /**< Parsed device id. / Identifiant périphérique analysé. */
	int has_gpu_instance;        /**< --gpu-instance given. / --gpu-instance présent. */
	uint32_t gpu_instance;       /**< Parsed instance rank. / Rang d'instance analysé. */
	const char* gpu_name;        /**< --gpu value or NULL. / Valeur de --gpu ou NULL. */

	int has_gpu_calculation;     /**< --gpu-calculation given. / --gpu-calculation présent. */
	int gpu_calculation;         /**< Parsed 0/1 value. / Valeur 0/1 analysée. */
	const char* lang;            /**< --lang value or NULL. / Valeur de --lang ou NULL. */
	int has_debug;               /**< --debug given. / --debug présent. */
	int debug;                   /**< Parsed 0/1 value. / Valeur 0/1 analysée. */
} cli_options_t;

/**
 * @brief   Parse argv into options (no side effect besides error messages).
 *
 * @par Français
 *          Analyse argv dans options (aucun effet de bord hormis les messages
 *          d'erreur).
 *
 * @param[in]  argc     Argument count.
 * @param[in]  argv     Argument vector (argv[0] is skipped).
 * @param[out] options  Zeroed then filled with the parsed options.
 * @param[in]  err      Stream receiving error messages (may be NULL).
 * @return  0 on success, -1 on unknown option, missing or invalid value.
 */
int cli_parse(int argc, char** argv, cli_options_t* options, FILE* err);

/**
 * @brief   Print the usage text.
 *
 * @par Français
 *          Affiche le texte d'aide.
 *
 * @param[in] out      Destination stream (stdout for --help, stderr on error).
 * @param[in] program  Program name shown in the usage line (may be NULL).
 */
void cli_print_usage(FILE* out, const char* program);

/**
 * @brief   Make a path absolute against the current working directory.
 *
 * @par Français
 *          Rend un chemin absolu par rapport au répertoire courant.
 *
 * @param[in] path  Absolute or relative path.
 * @return  malloc'd absolute path (caller frees), or NULL on failure.
 *
 * @note    Call it before the engine changes directory so a relative
 *          --config is relative to the caller's directory.
 */
char* cli_absolute_path(const char* path);

#ifdef __cplusplus
}
#endif

#endif /* _INC_CLI_H_ */
