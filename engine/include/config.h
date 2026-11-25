/**
 * @file    config.h
 * @brief   API for loading the engine settings (defaults, config file, CLI).
 *
 * @details Exposes the helpers used by AbyssalEngine.start to populate the
 *          shared config_t inside AbyssalDatas with the precedence
 *          built-in defaults < config file (etc/config.ini) < command line.
 *          The config_t type itself lives in abyssal_engine.h; the keys are
 *          documented in docs/engine-contract.md. The engine never writes
 *          the config file.
 *
 * @par Français
 *          API de chargement des réglages du moteur (défauts, fichier,
 *          ligne de commande). Utilisée par AbyssalEngine.start pour remplir
 *          config_t dans AbyssalDatas avec la priorité
 *          défauts < fichier (etc/config.ini) < ligne de commande.
 *          Le type config_t est déclaré dans abyssal_engine.h ; les clés
 *          sont décrites dans docs/engine-contract.md. Le moteur n'écrit
 *          jamais le fichier de configuration.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_CONFIG_H_
#define _INC_CONFIG_H_

#include "abyssal_engine/abyssal_engine.h"
#include "cli.h"

/** Default config file, relative to the game directory. / Fichier par défaut, relatif au répertoire du jeu. */
#define CONFIG_DEFAULT_PATH "etc/config.ini"

/**
 * @brief   Set every field of config to its built-in default.
 *
 * @par Français
 *          Met chaque champ de config à sa valeur par défaut.
 *
 * @param[out] config  Configuration to reset; must not own memory (call
 *                     free_config first if it does).
 * @return  1 on success, -1 on allocation failure.
 */
int reset_config(config_t* config);

/**
 * @brief   Parse an INI file on top of the current config values.
 *
 * @par Français
 *          Analyse un fichier INI par-dessus les valeurs courantes de config.
 *
 * @param[in]     filename  Path to the INI file.
 * @param[in,out] config    Destination configuration (usually defaults).
 * @return  1 if the file was read, 0 if it is missing (warning on stderr,
 *          values unchanged), -1 on fatal error (allocation).
 *
 * @note    Unknown sections/keys are ignored; malformed lines are reported
 *          on stderr and the other lines are still applied.
 */
int init_config(const char* filename, config_t* config);

/**
 * @brief   Apply command-line overrides on top of config.
 *
 * @par Français
 *          Applique les surcharges de la ligne de commande sur config.
 *
 * @param[in]     options  Parsed command line.
 * @param[in,out] config   Configuration to override.
 * @return  1 on success, -1 on allocation failure.
 *
 * @note    --gpu-id or --gpu discard the gpu_id of the file (the command
 *          line selection replaces the file selection); --gpu-instance only
 *          sets the rank.
 */
int apply_cli_options(const cli_options_t* options, config_t* config);

/**
 * @brief   Build the final settings: defaults < config file < command line.
 *
 * @par Français
 *          Construit les réglages finaux : défauts < fichier < ligne de
 *          commande.
 *
 * @param[out] config    Configuration to fill (must not own memory).
 * @param[in]  filename  Config file path (NULL means CONFIG_DEFAULT_PATH).
 * @param[in]  options   Parsed command line (may be NULL).
 * @return  1 on success (a missing file is not an error), -1 on fatal error.
 */
int load_settings(config_t* config, const char* filename, const cli_options_t* options);

/**
 * @brief   Free every string owned by config and reset the pointers.
 *
 * @par Français
 *          Libère toutes les chaînes détenues par config et remet les
 *          pointeurs à NULL.
 *
 * @param[in,out] config  Configuration to release (NULL fields allowed).
 */
void free_config(config_t* config);

#endif /* _INC_CONFIG_H_ */
