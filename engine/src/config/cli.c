/**
 * @file    cli.c
 * @brief   Command-line parsing for the engine executable.
 *
 * @details Parses the options of docs/engine-contract.md (--config,
 *          --gpu-id, --gpu-instance, --gpu, --gpu-calculation, --lang,
 *          --debug, --list-gpus, --help). Value options accept both
 *          "--opt=value" and "--opt value". Any unknown option, positional
 *          argument, missing or invalid value is an error.
 *
 * @par Français
 *          Analyse de la ligne de commande de l'exécutable moteur. Gère les
 *          options de docs/engine-contract.md. Les options à valeur
 *          acceptent "--opt=valeur" et "--opt valeur". Toute option inconnue,
 *          argument positionnel, valeur manquante ou invalide est une erreur.
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#else
#include <unistd.h>
#endif

#include "cli.h"
#include "abyssal_engine/graphic_engine/gpu_selection.h"

/**
 * @brief   Parse a non-negative decimal integer that fits in uint32_t.
 *
 * @par Français
 *          Analyse un entier décimal positif qui tient dans un uint32_t.
 *
 * @param[in]  text   Text to parse.
 * @param[out] value  Receives the value on success.
 * @return  1 on success, 0 otherwise.
 */
static int parse_uint(const char* text, uint32_t* value)
{
	if(NULL == text || '\0' == text[0])
		return 0;
	for(const char* c = text; '\0' != *c; c++)
	{
		if(*c < '0' || *c > '9')
			return 0;
	}
	char* end = NULL;
	unsigned long long parsed = strtoull(text, &end, 10);
	if('\0' != *end || parsed > 0xFFFFFFFFull)
		return 0;
	*value = (uint32_t)parsed;
	return 1;
}

/**
 * @brief   Parse a boolean flag written "0" or "1".
 *
 * @par Français
 *          Analyse un booléen écrit "0" ou "1".
 *
 * @param[in]  text   Text to parse.
 * @param[out] value  Receives 0 or 1 on success.
 * @return  1 on success, 0 otherwise.
 */
static int parse_flag(const char* text, int* value)
{
	if(NULL == text)
		return 0;
	if(0 == strcmp(text, "0"))
		*value = 0;
	else if(0 == strcmp(text, "1"))
		*value = 1;
	else
		return 0;
	return 1;
}

/**
 * @brief   Parse argv into options.
 *
 * @par Français
 *          Analyse argv dans options.
 *
 * @param[in]  argc     Argument count.
 * @param[in]  argv     Argument vector.
 * @param[out] options  Parsed options.
 * @param[in]  err      Stream for error messages (may be NULL).
 * @return  0 on success, -1 on error.
 */
int cli_parse(int argc, char** argv, cli_options_t* options, FILE* err)
{
	memset(options, 0, sizeof(*options));

	for(int i = 1; i < argc; i++)
	{
		const char* argument = argv[i];
		if(0 != strncmp(argument, "--", 2) || '\0' == argument[2])
		{
			if(err) fprintf(err, "Error: unexpected argument '%s'.\n", argument);
			return -1;
		}

		/* Split "--name=value" / Sépare "--nom=valeur" */
		char name[64];
		const char* equal = strchr(argument, '=');
		size_t nameLength = (NULL != equal) ? (size_t)(equal - argument - 2) : strlen(argument + 2);
		if(nameLength >= sizeof(name))
		{
			if(err) fprintf(err, "Error: unknown option '%s'.\n", argument);
			return -1;
		}
		memcpy(name, argument + 2, nameLength);
		name[nameLength] = '\0';
		const char* value = (NULL != equal) ? equal + 1 : NULL;

		/* Flags without value / Options sans valeur */
		if(0 == strcmp(name, "help") || 0 == strcmp(name, "list-gpus"))
		{
			if(NULL != value)
			{
				if(err) fprintf(err, "Error: option '--%s' takes no value.\n", name);
				return -1;
			}
			if('h' == name[0])
				options->help = 1;
			else
				options->list_gpus = 1;
			continue;
		}

		/* --debug: optional value, only through '=' / valeur optionnelle via '=' */
		if(0 == strcmp(name, "debug"))
		{
			options->has_debug = 1;
			options->debug = 1;
			if(NULL != value && !parse_flag(value, &(options->debug)))
			{
				if(err) fprintf(err, "Error: invalid value '%s' for --debug (expected 0 or 1).\n", value);
				return -1;
			}
			continue;
		}

		int known = (0 == strcmp(name, "config") || 0 == strcmp(name, "gpu-id") || 0 == strcmp(name, "gpu-instance")
				|| 0 == strcmp(name, "gpu") || 0 == strcmp(name, "gpu-calculation") || 0 == strcmp(name, "lang"));
		if(!known)
		{
			if(err) fprintf(err, "Error: unknown option '%s'.\n", argument);
			return -1;
		}

		/* Value options: "--opt=value" or "--opt value" / Options à valeur */
		if(NULL == value)
		{
			if(i + 1 >= argc)
			{
				if(err) fprintf(err, "Error: option '--%s' requires a value.\n", name);
				return -1;
			}
			value = argv[++i];
		}
		if('\0' == value[0])
		{
			if(err) fprintf(err, "Error: option '--%s' requires a non-empty value.\n", name);
			return -1;
		}

		int valid = 1;
		if(0 == strcmp(name, "config"))
			options->config_path = value;
		else if(0 == strcmp(name, "gpu-id"))
			valid = options->has_gpu_id = gpuSelectionParseId(value, &(options->gpu_vendor_id), &(options->gpu_device_id));
		else if(0 == strcmp(name, "gpu-instance"))
			valid = options->has_gpu_instance = parse_uint(value, &(options->gpu_instance));
		else if(0 == strcmp(name, "gpu"))
			options->gpu_name = value;
		else if(0 == strcmp(name, "gpu-calculation"))
			valid = options->has_gpu_calculation = parse_flag(value, &(options->gpu_calculation));
		else
			options->lang = value;

		if(!valid)
		{
			if(err) fprintf(err, "Error: invalid value '%s' for --%s.\n", value, name);
			return -1;
		}
	}
	return 0;
}

/**
 * @brief   Print the usage text.
 *
 * @par Français
 *          Affiche le texte d'aide.
 *
 * @param[in] out      Destination stream.
 * @param[in] program  Program name (may be NULL).
 */
void cli_print_usage(FILE* out, const char* program)
{
	fprintf(out, "Usage: %s [options]\n", (NULL != program) ? program : "main");
	fprintf(out,
		"Options:\n"
		"  --config <path>          Config file (default: etc/config.ini in the game directory;\n"
		"                           a relative path is relative to the current directory)\n"
		"  --gpu-id=VVVV:DDDD       GPU vendor:device ids (hexadecimal)\n"
		"  --gpu-instance=N         Rank among GPUs sharing the same ids (default 0)\n"
		"  --gpu=<name>             GPU name (used when no gpu id is given)\n"
		"  --gpu-calculation=0|1    Prefer GPU compute\n"
		"  --lang=<code>            Language code (e.g. en_US)\n"
		"  --debug[=0|1]            Debug mode (--debug alone means 1)\n"
		"  --list-gpus              Print the GPUs (index, vendor, device, name; TAB separated) and exit\n"
		"  --help                   Print this help and exit\n"
		"Precedence: built-in defaults < config file < command line.\n");
}

/**
 * @brief   Make a path absolute against the current working directory.
 *
 * @par Français
 *          Rend un chemin absolu par rapport au répertoire courant.
 *
 * @param[in] path  Absolute or relative path.
 * @return  malloc'd absolute path, or NULL on failure.
 */
char* cli_absolute_path(const char* path)
{
	if(NULL == path)
		return NULL;

	int absolute = ('/' == path[0] || '\\' == path[0]);
#ifdef _WIN32
	if(!absolute && '\0' != path[0] && ':' == path[1])
		absolute = 1;
#endif
	if(absolute)
		return strdup(path);

	char* cwd = getcwd(NULL, 0);
	if(NULL == cwd)
		return NULL;

	size_t length = strlen(cwd) + 1 + strlen(path) + 1;
	char* result = (char*)malloc(length);
	if(NULL != result)
		snprintf(result, length, "%s/%s", cwd, path);
	free(cwd);
	return result;
}
