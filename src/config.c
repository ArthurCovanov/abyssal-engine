/**
 * @file    config.c
 * @brief   INI configuration load/save and locale label helpers.
 *
 * @details Implements the inih callback that maps [app]/[fonts]/[graphics]
 *          and [locales] keys into config_t, plus read/write/init/free and
 *          gettext-based locale_langs generation for the launcher UI.
 *
 * @par Français
 *          Chargement/sauvegarde de la configuration INI et aides pour les
 *          libellés de locale. Implémente le callback inih qui mappe les
 *          sections vers config_t, plus read/write/init/free et la génération
 *          de locale_langs pour le lanceur.
 *
 * @note    Abyssal Engine
 */

#include <libintl.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <inih/ini.h>
#include <c_utils/c_utils.h>

#include "config.h"

#define _(String) gettext(String)

/** Match INI section+name pair. / Correspondance section+clé INI. */
#define MATCH(s, n) strcmp(section, s) == 0 && strcmp(name, n) == 0

/**
 * @brief   inih callback: copy known keys into config_t.
 *
 * @par Français
 *          Callback inih : copie les clés connues dans config_t.
 *
 * @param[in,out] user     config_t* destination.
 * @param[in]     section  Current INI section name.
 * @param[in]     name     Current key name.
 * @param[in]     value    Key value as text.
 * @return  1 if the key was handled, 0 on unknown key / langs parse error.
 *
 * @warning The final else returns 0 for any non-langs key after a successful
 *          earlier MATCH in the same call chain; structure may reject valid
 *          keys depending on evaluation order. Left as-is (comments-only).
 */
int handler(void* user, const char* section, const char* name, const char* value)
{
	config_t* config = (config_t*)user;
	if (MATCH("app", "version"))
		config->version = strdup(value);
	if (MATCH("app", "debug"))
		config->debug = atoi(value);
	if (MATCH("fonts", "launcher_font_path"))
		config->launcher_font_path = strdup(value);
	if (MATCH("fonts", "launcher_font"))
		config->launcher_font = strdup(value);
	if (MATCH("fonts", "launcher_main_window_font_path"))
		config->launcher_main_window_font_path = strdup(value);
	if (MATCH("fonts", "launcher_main_window_font"))
		config->launcher_main_window_font = strdup(value);
	if (MATCH("graphics", "gpu"))
		config->gpu = strdup(value);
	if (MATCH("graphics", "gpu_calculation"))
		config->gpu_calculation = atoi(value);
	if (MATCH("locales", "lang"))
		config->lang = strdup(value);
	if (MATCH("locales", "langs"))
	{
		size_t length = (strlen(value) + 1);
		char* copied_value = (char*)malloc(length * sizeof(char));
		strcpy(copied_value, value);
		copied_value[length-1] = '\0';
		char* token = strtok(copied_value, ", ");
		if(NULL == token)
			return 0;
		size_t i = 1;
		config->langs = (char**)malloc(i * sizeof(char*));
		while(token != NULL)
		{
			config->langs = (char**)realloc(config->langs, i * sizeof(char*));
			length = strlen(token);
			config->langs[i-1] = (char*)malloc((length + 1) * sizeof(char*));
			strcpy(config->langs[i-1], token);
			config->langs[i-1][length] = '\0';
			i++;
			token = strtok(NULL, ", ");
		}
		config->langs = (char**)realloc(config->langs, i * sizeof(char*));
		config->langs[i-1] = NULL;
		free(copied_value);
	}
	else
		return 0;  /* unknown section/name, error */
	return 1;
}

/**
 * @brief   Parse filename with inih into config via handler.
 *
 * @par Français
 *          Parse filename avec inih dans config via handler.
 *
 * @param[in]     filename  Path to the INI file.
 * @param[in,out] config    Destination configuration.
 * @return  0 on success (ini_parse convention), non-zero on error.
 */
int read_config(const char* filename, config_t* config)
{
	return ini_parse(filename, handler, config);
}

/**
 * @brief   Write config sections back to an INI file.
 *
 * @par Français
 *          Réécrit les sections de configuration dans un fichier INI.
 *
 * @param[in] filename  Output path.
 * @param[in] config    Configuration to serialize.
 */
void write_config(const char* filename, /*const */config_t* config)
{
	FILE* file = fopen(filename, "w");
	if (!file) {
		printf("Impossible d'ouvrir le fichier: %s\n", filename);
		return;
	}
	fprintf(file, "[app]\n");
	fprintf(file, "version=%s\n", config->version);
	fprintf(file, "debug=%i\n", config->debug);

	fprintf(file, "[fonts]\n");
	fprintf(file, "launcher_font_path=%s\n", config->launcher_font_path);
	fprintf(file, "launcher_font=%s\n", config->launcher_font);
	fprintf(file, "launcher_main_window_font_path=%s\n", config->launcher_main_window_font_path);
	fprintf(file, "launcher_main_window_font=%s\n", config->launcher_main_window_font);

	fprintf(file, "[graphics]\n");
	fprintf(file, "gpu=%s\n", config->gpu);
	fprintf(file, "gpu_calculation=%i\n", config->gpu_calculation);

	fprintf(file, "[locales]\n");
	fprintf(file, "lang=%s\n", config->lang);
	fprintf(file, "langs=");
	size_t i = 0;
	for(i = 0; NULL != config->langs[i+1]; i++)
		fprintf(file, "%s, ", config->langs[i]);
	fprintf(file, "%s\n", config->langs[i]);
	fclose(file);
}

/*void determine_best_GPU(main_datas_t* main_datas)
{
	main_datas->config->gpu = (char*)realloc(main_datas->config->gpu, strlen(main_datas->vulkanDatas.physicalDevicesNames[0]) * sizeof(char));
	strcpy(main_datas->config->gpu, main_datas->vulkanDatas.physicalDevicesNames[0]);
}*/

/*int check_gpu_calculation_available(main_datas_t* maint_datas)
{
	//printf("%i - %i = %i\n", main_datas->vulkanDatas.physicalDevicesCount, 1, main_datas->vulkanDatas.physicalDevicesCount - 1);
	return main_datas->vulkanDatas.physicalDevicesCount - 1;
}*/

/**
 * @brief   Validate configuration against runtime GPU list (mostly stub).
 *
 * @par Français
 *          Valide la configuration face à la liste GPU runtime (surtout stub).
 *
 * @param[in,out] config  Configuration to check / possibly adjust.
 * @return  1 always at present (GPU checks are commented out).
 *
 * @todo    GPU presence and gpu_calculation checks are disabled; restore when
 *          vulkanDatas is wired back into this path.
 */
int check_config(config_t* config)
{
	int result = 1;
	/*printf("main_datas->config->gpu : %s\n", main_datas->config->gpu);
	printf("main_datas->vulkanDatas.physicalDevicesCount : %i\n", main_datas->vulkanDatas.physicalDevicesCount);
	uint32_t i = 0;
	for (i = 0; i < main_datas->vulkanDatas.physicalDevicesCount; i++)
	{
		printf("main_datas->vulkanDatas).physicalDevicesNames[%i] : %s\n", i, main_datas->vulkanDatas.physicalDevicesNames[i]);
	}*/
	/*if(0 > is_string_in_strings_array(config->gpu, ((main_datas->vulkanDatas).physicalDevicesNames), main_datas->vulkanDatas.physicalDevicesCount))
	{
		printf("GPU %s NOT FOUND!!!\n", config->gpu);
		//determine_best_GPU(main_datas);
		printf("REPLACED WITH %s!!!\n", config->gpu);
		result = -1; //GPU not found
	}
	config->available_gpu_calculation = check_gpu_calculation_available(config);
	if(0 >= config->available_gpu_calculation)
		config->gpu_calculation = 0;
	//printf("gpu_calculation : %i\n", main_datas->config->gpu_calculation);
	*/return result;
}

/**
 * @brief   Reset configuration to defaults (stub / not implemented yet).
 *
 * @par Français
 *          Réinitialise la configuration aux valeurs par défaut
 *          (stub / pas encore implémenté).
 *
 * @param[in,out] config  Configuration to reset.
 */
void reset_config(config_t* config)
{
}

/**
 * @brief   Allocate locale_langs by gettext() on each langs entry.
 *
 * @par Français
 *          Alloue locale_langs en passant chaque entrée de langs à gettext().
 *
 * @param[in,out] config  Must already hold a NULL-terminated langs array.
 * @return  1 on success, -1 if langs is NULL or empty.
 */
int load_locale_langs(config_t* config)
{
	size_t i = 0;
	if(NULL == config->langs || NULL == config->langs[0])
		return -1;
	char* locale_lang = NULL;
	size_t locale_length = -1;
	config->locale_langs = (char**)malloc(i * sizeof(char*));
	for(i = 0; NULL != config->langs[i]; i++)
	{
		config->locale_langs = (char**)realloc(config->locale_langs, (i+1) * sizeof(char*));
		locale_lang = gettext(config->langs[i]);
		locale_length = strlen(locale_lang);
		config->locale_langs[i] = (char*)malloc((locale_length + 1) * sizeof(char*));
		strcpy(config->locale_langs[i], locale_lang);
		config->locale_langs[i][locale_length] = '\0';
	}

	config->locale_langs = (char**)realloc(config->locale_langs, (i+1) * sizeof(char*));
	config->locale_langs[i] = NULL;
	return 1;
}

/**
 * @brief   Load INI then validate; rewrite file if check fails.
 *
 * @par Français
 *          Charge l'INI puis valide ; réécrit le fichier si la vérif échoue.
 *
 * @param[in]     filename  Path to config.ini.
 * @param[in,out] config    Destination configuration.
 * @return  1 on success, -1 on read or check failure.
 *
 * @note    read_config returns 0 on success (inih); the comparison treats 0
 *          as failure, so init_config currently always fails the first branch
 *          when parse succeeds — documented, not fixed.
 */
int init_config(const char* filename, config_t* config)
{
	if(0 == read_config(filename, config))
	{
		//reset_config(main_datas);
		return -1;
	}

	if(0 > check_config(config))
	{
		write_config(filename, config);
		//reset_config(main_datas);
		return -1;
	}
	return 1;
}

/**
 * @brief   Free langs and locale_langs string tables.
 *
 * @par Français
 *          Libère les tables de chaînes langs et locale_langs.
 *
 * @param[in,out] config  Configuration owning the arrays.
 *
 * @warning Other strdup'd fields (version, fonts, gpu, lang) are not freed.
 */
void free_config(config_t* config)
{
	size_t i = 0;
	for(i = 0; NULL != config->langs[i]; i++)
	{
		free(config->langs[i]);
		free(config->locale_langs[i]);
	}
	free(config->langs);
}
