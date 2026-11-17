/**
 * @file    config.h
 * @brief   API for reading, writing and freeing etc/config.ini settings.
 *
 * @details Exposes init/load helpers used by AbyssalEngine.start to populate
 *          the shared config_t inside AbyssalDatas (version, fonts, GPU,
 *          locales). The config_t type itself lives in abyssal_engine.h.
 *
 * @par Français
 *          API de lecture/écriture/libération de la configuration
 *          (etc/config.ini). Utilisée par AbyssalEngine.start pour remplir
 *          config_t dans AbyssalDatas. Le type config_t est déclaré dans
 *          abyssal_engine.h.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_CONFIG_H_
#define _INC_CONFIG_H_

#include "abyssal_engine/abyssal_engine.h"

/**
 * @brief   Serialize config fields to an INI file.
 *
 * @par Français
 *          Écrit les champs de configuration dans un fichier INI.
 *
 * @param[in] filename  Output path (typically etc/config.ini).
 * @param[in] config    Configuration to write (non-const in signature).
 */
void write_config(const char* filename, /*const */config_t* config);

/**
 * @brief   Build translated language labels (locale_langs) via gettext.
 *
 * @par Français
 *          Construit les libellés de langues traduits (locale_langs) via
 *          gettext.
 *
 * @param[in,out] config  Source langs array; fills locale_langs.
 * @return  1 on success, -1 if langs is missing or empty.
 */
int load_locale_langs(config_t* config);

/**
 * @brief   Parse INI into config and run check_config validation.
 *
 * @par Français
 *          Parse le fichier INI dans config puis valide via check_config.
 *
 * @param[in]     filename  Path to the INI file.
 * @param[in,out] config    Destination configuration struct.
 * @return  1 on success, -1 on parse or validation failure.
 */
int init_config(const char* filename, config_t* config);

/**
 * @brief   Free language string arrays owned by config.
 *
 * @par Français
 *          Libère les tableaux de chaînes de langues détenus par config.
 *
 * @param[in,out] config  Configuration whose langs/locale_langs are freed.
 *
 * @warning Does not free version, font paths, gpu, lang, or other strdup'd
 *          scalar string fields.
 */
void free_config(config_t* config);

#endif /* _INC_CONFIG_H_ */
