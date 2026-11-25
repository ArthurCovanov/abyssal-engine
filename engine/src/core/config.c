/**
 * @file    config.c
 * @brief   Engine settings: defaults, INI loading and command-line overrides.
 *
 * @details Implements the inih callback that maps [app]/[fonts]/[graphics]
 *          and [locales] keys into config_t (unknown keys are ignored), the
 *          built-in defaults, the command-line overrides and the complete
 *          load sequence defaults < config file < command line described in
 *          docs/engine-contract.md. The engine never writes the config file.
 *
 * @par Français
 *          Réglages du moteur : valeurs par défaut, chargement INI et
 *          surcharges de la ligne de commande. Implémente le callback inih
 *          qui mappe les sections vers config_t (clés inconnues ignorées),
 *          les valeurs par défaut, les surcharges CLI et la séquence
 *          complète défauts < fichier < ligne de commande décrite dans
 *          docs/engine-contract.md. Le moteur n'écrit jamais le fichier.
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <inih/ini.h>

#include "config.h"
#include "abyssal_engine/graphic_engine/gpu_selection.h"

/** Match INI section+name pair. / Correspondance section+clé INI. */
#define MATCH(s, n) strcmp(section, s) == 0 && strcmp(name, n) == 0

/**
 * @brief   Replace an owned string by a copy of value.
 *
 * @par Français
 *          Remplace une chaîne détenue par une copie de value.
 *
 * @param[in,out] destination  Owned string pointer (freed then replaced).
 * @param[in]     value        New value to copy.
 * @return  1 on success, 0 on allocation failure (destination unchanged).
 */
static int replace_string(char** destination, const char* value)
{
	char* copy = strdup(value);
	if(NULL == copy)
		return 0;
	free(*destination);
	*destination = copy;
	return 1;
}

/**
 * @brief   Free a NULL-terminated array of owned strings.
 *
 * @par Français
 *          Libère un tableau de chaînes détenues terminé par NULL.
 *
 * @param[in,out] strings  Array to free (may be NULL).
 */
static void free_strings(char** strings)
{
	if(NULL == strings)
		return;
	for(size_t i = 0; NULL != strings[i]; i++)
		free(strings[i]);
	free(strings);
}

/**
 * @brief   Split a comma/space separated list into a NULL-terminated array.
 *
 * @par Français
 *          Découpe une liste séparée par virgules/espaces en tableau terminé
 *          par NULL.
 *
 * @param[in] value  List text, e.g. "de_DE, en_US".
 * @return  malloc'd array (caller frees), or NULL if empty / out of memory.
 */
static char** split_langs(const char* value)
{
	char* copied_value = strdup(value);
	if(NULL == copied_value)
		return NULL;

	char** langs = NULL;
	size_t count = 0;
	for(char* token = strtok(copied_value, ", "); NULL != token; token = strtok(NULL, ", "))
	{
		char** grown = (char**)realloc(langs, (count + 2) * sizeof(char*));
		if(NULL == grown)
			break;
		langs = grown;
		langs[count] = strdup(token);
		if(NULL == langs[count])
			break;
		count++;
		langs[count] = NULL;
	}
	free(copied_value);
	if(0 == count)
	{
		free(langs);
		return NULL;
	}
	return langs;
}

/**
 * @brief   inih callback: copy known keys into config_t, ignore the others.
 *
 * @par Français
 *          Callback inih : copie les clés connues dans config_t, ignore les
 *          autres.
 *
 * @param[in,out] user     config_t* destination.
 * @param[in]     section  Current INI section name.
 * @param[in]     name     Current key name.
 * @param[in]     value    Key value as text.
 * @return  1 if the line is accepted (known or unknown key), 0 on an empty
 *          langs list or allocation failure (inih reports the line).
 */
int handler(void* user, const char* section, const char* name, const char* value)
{
	config_t* config = (config_t*)user;
	int ok = 1;
	if (MATCH("app", "version"))
		ok = replace_string(&(config->version), value);
	else if (MATCH("app", "debug"))
		config->debug = atoi(value);
	else if (MATCH("fonts", "launcher_font_path"))
		ok = replace_string(&(config->launcher_font_path), value);
	else if (MATCH("fonts", "launcher_font"))
		ok = replace_string(&(config->launcher_font), value);
	else if (MATCH("fonts", "launcher_main_window_font_path"))
		ok = replace_string(&(config->launcher_main_window_font_path), value);
	else if (MATCH("fonts", "launcher_main_window_font"))
		ok = replace_string(&(config->launcher_main_window_font), value);
	else if (MATCH("graphics", "gpu"))
		ok = replace_string(&(config->gpu), value);
	else if (MATCH("graphics", "gpu_id"))
	{
		if('\0' == value[0])
			config->has_gpu_id = 0;
		else if(gpuSelectionParseId(value, &(config->gpu_vendor_id), &(config->gpu_device_id)))
			config->has_gpu_id = 1;
		else
			fprintf(stderr, "Warning: config: invalid gpu_id '%s' (expected VVVV:DDDD), ignored.\n", value);
	}
	else if (MATCH("graphics", "gpu_instance"))
	{
		int instance = atoi(value);
		if(0 <= instance)
			config->gpu_instance = instance;
		else
			fprintf(stderr, "Warning: config: invalid gpu_instance '%s', ignored.\n", value);
	}
	else if (MATCH("graphics", "gpu_calculation"))
		config->gpu_calculation = atoi(value);
	else if (MATCH("locales", "lang"))
		ok = replace_string(&(config->lang), value);
	else if (MATCH("locales", "langs"))
	{
		char** langs = split_langs(value);
		if(NULL == langs)
			return 0;  /* empty langs list, error / liste vide, erreur */
		free_strings(config->langs);
		config->langs = langs;
	}
	/* else: unknown section/name, ignored (tolerant parsing) / clé inconnue ignorée */
	return ok;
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
 * @todo    GPU presence and gpu_calculation checks are disabled; the GPU
 *          is now validated by pickPhysicalDevice (fallback with warning).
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
 * @brief   Set every field of config to its built-in default.
 *
 * @par Français
 *          Met chaque champ de config à sa valeur par défaut.
 *
 * @param[out] config  Configuration to reset (must not own memory).
 * @return  1 on success, -1 on allocation failure.
 */
int reset_config(config_t* config)
{
	memset(config, 0, sizeof(*config));

	config->version = strdup("");
	config->launcher_font_path = strdup("");
	config->launcher_font = strdup("");
	config->launcher_main_window_font_path = strdup("");
	config->launcher_main_window_font = strdup("");
	config->gpu = strdup("");
	config->lang = strdup("en_US");
	config->langs = split_langs("en_US");

	if(NULL == config->version || NULL == config->launcher_font_path || NULL == config->launcher_font
		|| NULL == config->launcher_main_window_font_path || NULL == config->launcher_main_window_font
		|| NULL == config->gpu || NULL == config->lang || NULL == config->langs)
	{
		free_config(config);
		return -1;
	}
	return 1;
}

/**
 * @brief   Parse an INI file on top of the current config values.
 *
 * @par Français
 *          Analyse un fichier INI par-dessus les valeurs courantes de config.
 *
 * @param[in]     filename  Path to config.ini.
 * @param[in,out] config    Destination configuration.
 * @return  1 if read, 0 if missing (defaults kept), -1 on fatal error.
 *
 * @note    ini_parse returns 0 on success, -1 if the file cannot be opened,
 *          -2 on memory error, or the first erroneous line number.
 */
int init_config(const char* filename, config_t* config)
{
	int result = ini_parse(filename, handler, config);
	if(-1 == result)
	{
		fprintf(stderr, "Warning: config file '%s' not found, using defaults.\n", filename);
		return 0;
	}
	if(-2 == result)
	{
		fprintf(stderr, "Error: out of memory while reading config file '%s'.\n", filename);
		return -1;
	}
	if(0 < result)
		fprintf(stderr, "Warning: config file '%s': invalid line %i (other lines applied).\n", filename, result);

	check_config(config);
	return 1;
}

/**
 * @brief   Apply command-line overrides on top of config.
 *
 * @par Français
 *          Applique les surcharges de la ligne de commande sur config.
 *
 * @param[in]     options  Parsed command line.
 * @param[in,out] config   Configuration to override.
 * @return  1 on success, -1 on allocation failure.
 */
int apply_cli_options(const cli_options_t* options, config_t* config)
{
	if(NULL == options)
		return 1;

	if(options->has_gpu_id)
	{
		config->has_gpu_id = 1;
		config->gpu_vendor_id = options->gpu_vendor_id;
		config->gpu_device_id = options->gpu_device_id;
	}
	if(NULL != options->gpu_name)
	{
		if(!replace_string(&(config->gpu), options->gpu_name))
			return -1;
		if(!options->has_gpu_id)
			config->has_gpu_id = 0;  /* name given alone: use it / nom seul : il est utilisé */
	}
	if(options->has_gpu_instance)
		config->gpu_instance = (int)options->gpu_instance;
	if(options->has_gpu_calculation)
		config->gpu_calculation = options->gpu_calculation;
	if(options->has_debug)
		config->debug = options->debug;
	if(NULL != options->lang && !replace_string(&(config->lang), options->lang))
		return -1;
	return 1;
}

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
 * @return  1 on success, -1 on fatal error.
 */
int load_settings(config_t* config, const char* filename, const cli_options_t* options)
{
	if(0 > reset_config(config))
		return -1;
	if(0 > init_config((NULL != filename) ? filename : CONFIG_DEFAULT_PATH, config))
		return -1;
	if(0 > apply_cli_options(options, config))
		return -1;
	return 1;
}

/**
 * @brief   Free every string owned by config and reset the pointers.
 *
 * @par Français
 *          Libère toutes les chaînes détenues par config et remet les
 *          pointeurs à NULL.
 *
 * @param[in,out] config  Configuration to release.
 */
void free_config(config_t* config)
{
	free(config->version);
	free(config->launcher_font_path);
	free(config->launcher_font);
	free(config->launcher_main_window_font_path);
	free(config->launcher_main_window_font);
	free(config->gpu);
	free(config->lang);
	free_strings(config->langs);

	config->version = NULL;
	config->launcher_font_path = NULL;
	config->launcher_font = NULL;
	config->launcher_main_window_font_path = NULL;
	config->launcher_main_window_font = NULL;
	config->gpu = NULL;
	config->lang = NULL;
	config->langs = NULL;
}
