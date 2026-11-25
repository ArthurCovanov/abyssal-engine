/**
 * @file    abyssal_engine_api.c
 * @brief   Public library API of the engine (abyssal_engine_api.h).
 *
 * @details Wraps the internal lifecycle (abyssalEngineCreation,
 *          preInitialize, start) behind an opaque handle, adds GPU
 *          enumeration into caller buffers and abyssal_engine_main(), the
 *          whole behaviour of the main.exe executable (command line,
 *          working directory, run).
 *
 * @par Français
 *          API publique du moteur : encapsule le cycle de vie interne
 *          derrière un handle opaque, énumère les GPU dans un tableau de
 *          l'appelant et fournit abyssal_engine_main() (comportement complet
 *          de main.exe).
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#include <fcntl.h>
#include <io.h>
#define chdir _chdir
#else
#include <unistd.h>
#include <errno.h>
#endif

#include "abyssal_engine/abyssal_engine_api.h"
#include "core/abyssal_engine.h"
#include "config/config.h"
#include "config/cli.h"

/* Defined in abyssal_engine.c / Définies dans abyssal_engine.c */
VkApplicationInfo initVkApplicationInfo();
VkInstanceCreateInfo initVkInstanceCreateInfo(const VkApplicationInfo *applicationInfo);

#ifndef ABYSSAL_ENGINE_VERSION
#define ABYSSAL_ENGINE_VERSION "1.0.0"
#endif

/** Opaque handle content. / Contenu du handle opaque. */
struct AbyssalEngineHandle
{
	AbyssalDatas datas; /**< Whole engine context. / Contexte complet du moteur. */
	char* shadersDir;   /**< Owned "<resources_dir>/shaders". / Répertoire des shaders (détenu). */
	int ran;            /**< run() already called. / run() déjà appelé. */
};

/* ------------------------------------------------------------------ */
/* Helpers / Aides                                                     */
/* ------------------------------------------------------------------ */

/**
 * @brief   Directory of the running executable, without trailing separator.
 *
 * @par Français
 *          Répertoire de l'exécutable courant, sans séparateur final.
 *
 * @return  malloc'd path (caller frees) or NULL.
 */
static char* executable_directory(void)
{
#ifdef _WIN32
	char path[MAX_PATH];
	DWORD length = GetModuleFileNameA(NULL, path, MAX_PATH);
	if(0 == length || MAX_PATH == length)
		return NULL;
#else
	char path[4096];
	ssize_t length = readlink("/proc/self/exe", path, sizeof(path) - 1);
	if(0 >= length)
		return NULL;
	path[length] = '\0';
#endif
	char* slash = strrchr(path, '/');
#ifdef _WIN32
	char* backslash = strrchr(path, '\\');
	if(NULL == slash || (NULL != backslash && backslash > slash))
		slash = backslash;
#endif
	if(NULL == slash)
		return NULL;
	*slash = '\0';
	return strdup(path);
}

/**
 * @brief   chdir to the parent of the executable directory (<game>/).
 *
 * @par Français
 *          Se place dans le parent du répertoire de l'exécutable (<game>/).
 *
 * @return  0 on success, -1 otherwise (message on stderr).
 */
static int chdir_to_game_root(void)
{
	char* dir = executable_directory();
	if(NULL == dir)
	{
		fprintf(stderr, "Unable to get EXEC PATH.\n");
		return -1;
	}
	fprintf(stdout, "EXEC PATH : %s\n", dir);
	char* slash = strrchr(dir, '/');
#ifdef _WIN32
	char* backslash = strrchr(dir, '\\');
	if(NULL == slash || (NULL != backslash && backslash > slash))
		slash = backslash;
#endif
	if(NULL != slash)
		*slash = '\0';
	int rc = chdir(dir);
	if(0 != rc)
		fprintf(stderr, "Unable to change current directory to '%s'.\n", dir);
	else
		fprintf(stdout, "Current directory : %s\n", dir);
	free(dir);
	return (0 == rc) ? 0 : -1;
}

/**
 * @brief   Join dir and leaf with '/' into a new string.
 *
 * @return  malloc'd string or NULL.
 */
static char* join_path(const char* dir, const char* leaf)
{
	size_t length = strlen(dir) + 1 + strlen(leaf) + 1;
	char* result = (char*)malloc(length);
	if(NULL != result)
		snprintf(result, length, "%s/%s", dir, leaf);
	return result;
}

/* ------------------------------------------------------------------ */
/* Public API / API publique                                           */
/* ------------------------------------------------------------------ */

void abyssal_engine_options_init(AbyssalEngineOptions* options)
{
	if(NULL != options)
		memset(options, 0, sizeof(*options));
}

const char* abyssal_engine_version(void)
{
	return ABYSSAL_ENGINE_VERSION;
}

int abyssal_engine_create(const AbyssalEngineOptions* options, AbyssalEngineHandle** out)
{
	AbyssalEngineOptions defaults;
	if(NULL == out)
	{
		fprintf(stderr, "abyssal_engine: create: out is NULL\n");
		return ABYSSAL_ENGINE_USAGE;
	}
	*out = NULL;
	if(NULL == options)
	{
		abyssal_engine_options_init(&defaults);
		options = &defaults;
	}

	AbyssalEngineHandle* engine = (AbyssalEngineHandle*)calloc(1, sizeof(AbyssalEngineHandle));
	if(NULL == engine)
	{
		fprintf(stderr, "abyssal_engine: out of memory\n");
		return ABYSSAL_ENGINE_FAILURE;
	}
	AbyssalDatas* datas = &(engine->datas);

	// Command-line overrides (strings point into the caller's argv)
	// Surcharges de ligne de commande (chaînes dans l'argv de l'appelant)
	if(0 < options->argc && NULL != options->argv)
	{
		if(0 != cli_parse(options->argc, options->argv, &(datas->main_datas.cli), stderr))
		{
			free(engine);
			return ABYSSAL_ENGINE_USAGE;
		}
		if(datas->main_datas.cli.help || datas->main_datas.cli.list_gpus)
		{
			fprintf(stderr, "abyssal_engine: --help/--list-gpus are not accepted by abyssal_engine_create\n");
			free(engine);
			return ABYSSAL_ENGINE_USAGE;
		}
	}

	// Config path: --config > options.config_path > default (after chdir)
	// Chemin de config : --config > options.config_path > défaut (après chdir)
	const char* config = (NULL != datas->main_datas.cli.config_path) ? datas->main_datas.cli.config_path : options->config_path;
	if(NULL != config && '\0' != config[0])
	{
		datas->main_datas.config_ini = cli_absolute_path(config);
		if(NULL == datas->main_datas.config_ini)
		{
			fprintf(stderr, "abyssal_engine: unable to resolve config path '%s'\n", config);
			free(engine);
			return ABYSSAL_ENGINE_FAILURE;
		}
	}

	if(NULL != options->base_dir && '\0' != options->base_dir[0])
	{
		if(0 != chdir(options->base_dir))
		{
			fprintf(stderr, "abyssal_engine: unable to change directory to '%s'\n", options->base_dir);
			free(datas->main_datas.config_ini);
			free(engine);
			return ABYSSAL_ENGINE_FAILURE;
		}
	}

	// Resources: relative to base_dir (we are there now)
	// Ressources : relatives à base_dir (répertoire courant désormais)
	const char* resources = (NULL != options->resources_dir && '\0' != options->resources_dir[0]) ? options->resources_dir : "res";
	char* resourcesAbs = cli_absolute_path(resources);
	engine->shadersDir = (NULL != resourcesAbs) ? join_path(resourcesAbs, "shaders") : NULL;
	free(resourcesAbs);
	if(NULL == engine->shadersDir)
	{
		fprintf(stderr, "abyssal_engine: unable to resolve resources directory '%s'\n", resources);
		free(datas->main_datas.config_ini);
		free(engine);
		return ABYSSAL_ENGINE_FAILURE;
	}

	abyssalEngineCreation(datas);
	datas->windowDatas.maxFrames = options->max_frames;

	AbyssalReturnInfo returnInfo = datas->engine.preInitialize(datas);
	if(RETURN_SUCCESS != returnInfo.code)
	{
		PRINT_EXCEPTION(returnInfo);
		free(datas->main_datas.config_ini);
		free(engine->shadersDir);
		free(engine);
		return ABYSSAL_ENGINE_FAILURE;
	}
	// Shaders directory read by createGraphicsPipeline during run()
	// Répertoire des shaders lu par createGraphicsPipeline pendant run()
	datas->graphicDatas.vulkanDatas.shadersDir = engine->shadersDir;

	*out = engine;
	return ABYSSAL_ENGINE_OK;
}

int abyssal_engine_run(AbyssalEngineHandle* engine)
{
	if(NULL == engine)
	{
		fprintf(stderr, "abyssal_engine: run: engine is NULL\n");
		return ABYSSAL_ENGINE_FAILURE;
	}
	if(engine->ran)
	{
		fprintf(stderr, "abyssal_engine: run may only be called once per handle\n");
		return ABYSSAL_ENGINE_FAILURE;
	}
	engine->ran = 1;

	AbyssalReturnInfo returnInfo = engine->datas.engine.start(&(engine->datas), 0, NULL);
	return (RETURN_SUCCESS == returnInfo.code) ? ABYSSAL_ENGINE_OK : ABYSSAL_ENGINE_FAILURE;
}

void abyssal_engine_destroy(AbyssalEngineHandle* engine)
{
	if(NULL == engine)
		return;
	free(engine->datas.main_datas.config_ini);
	free(engine->shadersDir);
	free(engine);
}

int abyssal_engine_list_gpus(AbyssalEngineGpu* gpus, size_t capacity, size_t* count)
{
	if(NULL == count || (NULL == gpus && 0 < capacity))
	{
		fprintf(stderr, "abyssal_engine: list_gpus: invalid arguments\n");
		return ABYSSAL_ENGINE_USAGE;
	}
	*count = 0;

	VkApplicationInfo applicationInfo = initVkApplicationInfo();
	VkInstanceCreateInfo instanceCreateInfo = initVkInstanceCreateInfo(&applicationInfo);
	VkInstance instance = VK_NULL_HANDLE;
	VkResult result = vkCreateInstance(&instanceCreateInfo, NULL, &instance);
	if(VK_SUCCESS != result)
	{
		fprintf(stderr, "VULKAN ERROR(%i): %s\n", result, vkuGetResultSignification(result));
		return ABYSSAL_ENGINE_FAILURE;
	}

	uint32_t total = 0;
	VkPhysicalDevice* devices = NULL;
	result = vkEnumeratePhysicalDevices(instance, &total, NULL);
	if(VK_SUCCESS == result && 0 < total)
	{
		devices = (VkPhysicalDevice*)malloc(total * sizeof(VkPhysicalDevice));
		if(NULL == devices)
			result = VK_ERROR_OUT_OF_HOST_MEMORY;
		else
			result = vkEnumeratePhysicalDevices(instance, &total, devices);
	}
	if(VK_SUCCESS != result && VK_INCOMPLETE != result)
	{
		fprintf(stderr, "VULKAN ERROR(%i): %s\n", result, vkuGetResultSignification(result));
		free(devices);
		vkDestroyInstance(instance, NULL);
		return ABYSSAL_ENGINE_FAILURE;
	}

	for(uint32_t i = 0; i < total && i < capacity; i++)
	{
		VkPhysicalDeviceProperties properties;
		vkGetPhysicalDeviceProperties(devices[i], &properties);
		gpus[i].vendor_id = properties.vendorID;
		gpus[i].device_id = properties.deviceID;
		snprintf(gpus[i].name, sizeof(gpus[i].name), "%s", properties.deviceName);
	}
	*count = total;

	free(devices);
	vkDestroyInstance(instance, NULL);
	return ABYSSAL_ENGINE_OK;
}

int abyssal_engine_print_gpus(FILE* out)
{
	return (EXIT_SUCCESS == abyssalListGpus(out)) ? ABYSSAL_ENGINE_OK : ABYSSAL_ENGINE_FAILURE;
}

int abyssal_engine_main(int argc, char** argv)
{
	cli_options_t options;
	if(0 != cli_parse(argc, argv, &options, stderr))
	{
		cli_print_usage(stderr, argv[0]);
		return CLI_EXIT_USAGE;
	}
	if(options.help)
	{
		cli_print_usage(stdout, argv[0]);
		return EXIT_SUCCESS;
	}
	if(options.list_gpus)
	{
#ifdef _WIN32
		_setmode(_fileno(stdout), _O_BINARY); // "\n" line endings as documented / fins de ligne "\n" comme documenté
#endif
		return abyssal_engine_print_gpus(stdout);
	}

	// A relative --config is resolved by create() before any chdir, so do
	// the chdir to <game>/ here only after making it absolute.
	// Un --config relatif doit être résolu avant le chdir vers <game>/.
	char* configPath = NULL;
	if(NULL != options.config_path)
	{
		configPath = cli_absolute_path(options.config_path);
		if(NULL == configPath)
		{
			fprintf(stderr, "Error, unable to resolve config path '%s'.\n", options.config_path);
			return EXIT_FAILURE;
		}
	}
	if(0 != chdir_to_game_root())
	{
		fprintf(stderr, "Error, unable to define exec directory.\n");
		free(configPath);
		return EXIT_FAILURE;
	}

	AbyssalEngineOptions engineOptions;
	abyssal_engine_options_init(&engineOptions);
	engineOptions.argc = argc;
	engineOptions.argv = argv;
	engineOptions.config_path = configPath; // only used when argv has no --config (it has, if configPath != NULL)

	// argv's --config (possibly relative) would win in create(): replace it
	// by the already-resolved absolute path.
	// Le --config d'argv (peut-être relatif) l'emporterait : on passe le chemin absolu.
	AbyssalEngineHandle* engine = NULL;
	int status;
	if(NULL != configPath)
	{
		// Rebuild argv without --config / Reconstruit argv sans --config
		char** filtered = (char**)calloc((size_t)argc + 1, sizeof(char*));
		if(NULL == filtered)
		{
			free(configPath);
			return EXIT_FAILURE;
		}
		int n = 0;
		for(int i = 0; i < argc; i++)
		{
			if(0 < i && 0 == strcmp(argv[i], "--config")) { i++; continue; }
			if(0 < i && 0 == strncmp(argv[i], "--config=", 9)) continue;
			filtered[n++] = argv[i];
		}
		engineOptions.argc = n;
		engineOptions.argv = filtered;
		status = abyssal_engine_create(&engineOptions, &engine);
		free(filtered);
	}
	else
		status = abyssal_engine_create(&engineOptions, &engine);

	free(configPath);
	if(ABYSSAL_ENGINE_OK != status)
		return status;

	status = abyssal_engine_run(engine);
	abyssal_engine_destroy(engine);
	return status;
}
