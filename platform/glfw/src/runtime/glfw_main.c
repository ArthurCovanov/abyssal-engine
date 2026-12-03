/**
 * @file    glfw_main.c
 * @brief   abyssal_platform_glfw_run_app — full bin/main.exe PC runtime
 *          behaviour in engine-driven mode.
 *
 * @details Extracts platform options from argv, then: CLI, --help,
 *          --list-gpus (binary stdout on Windows), chdir to parent of bin/,
 *          settings, window, engine created with the application callbacks
 *          (config.app), the platform loop (abyssal_platform_glfw_run),
 *          teardown. Exit codes 0 / 1 / 2.
 *
 * @par Français
 *          Point d'entrée PC de bin/main.exe en mode piloté par l'engine :
 *          options plateforme, CLI, chdir, réglages, fenêtre, moteur créé
 *          avec les callbacks de l'application, boucle et codes de sortie.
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

#include "api/platform_glfw.h"
#include "config/cli.h"
#include "config/config.h"

/**
 * @brief   Platform-only CLI flags extracted before cli_parse.
 *
 * @par Français
 *          Options réservées à la plateforme, extraites avant cli_parse.
 */
typedef struct platform_cli
{
	uint64_t max_frames;
	uint64_t surface_cycle;
	int windowed;
	int resizable;
	int resize_test;
	int stats;
	int no_audio;        /**< --no-audio seen while scanning: run without an audio device. */
	int help;       /**< --help seen while scanning (also left for cli). */
	int list_gpus;  /**< --list-gpus seen while scanning. */
	int usage_error;
} platform_cli;

/**
 * @brief   Directory of the running executable, without trailing separator.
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
	{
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
}

/**
 * @brief   chdir to the parent of the executable directory (<game>/).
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
	{
		char* slash = strrchr(dir, '/');
#ifdef _WIN32
		char* backslash = strrchr(dir, '\\');
		if(NULL == slash || (NULL != backslash && backslash > slash))
			slash = backslash;
#endif
		if(NULL != slash)
			*slash = '\0';
	}
	{
		int rc = chdir(dir);
		if(0 != rc)
			fprintf(stderr, "Unable to change current directory to '%s'.\n", dir);
		else
			fprintf(stdout, "Current directory : %s\n", dir);
		free(dir);
		return (0 == rc) ? 0 : -1;
	}
}

/**
 * @brief   Parse a non-negative decimal integer into uint64_t.
 *
 * @return  1 on success, 0 otherwise.
 */
static int parse_u64(const char* text, uint64_t* value)
{
	char* end = NULL;
	unsigned long long parsed;

	if(NULL == text || '\0' == text[0])
		return 0;
	for(const char* c = text; '\0' != *c; c++)
	{
		if(*c < '0' || *c > '9')
			return 0;
	}
	parsed = strtoull(text, &end, 10);
	if(NULL == end || '\0' != *end)
		return 0;
	*value = (uint64_t)parsed;
	return 1;
}

/**
 * @brief   Print platform-specific options block after cli usage.
 *
 * @param[in] out  Destination stream.
 */
static void print_platform_options(FILE* out)
{
	fprintf(out,
		"Platform options:\n"
		"  --max-frames N|=N       Stop after N frames (0 = until quit)\n"
		"  --windowed              Open a window instead of fullscreen\n"
		"  --resizable             Resizable window (implies --windowed)\n"
		"  --surface-cycle N|=N    Debug: destroy/recreate surface every N frames\n"
		"  --resize-test           Debug: scripted resize/iconify (implies windowed+resizable)\n"
		"  --stats                 Print a run summary line on stdout\n"
		"  --no-audio              Run without an audio device (silent mixer)\n");
	}

/**
 * @brief   Split argv into platform flags and engine/cli flags.
 *
 * @param[in]  argc       Argument count.
 * @param[in]  argv       Argument vector.
 * @param[out] plat       Platform options.
 * @param[out] filtered   Caller-provided array of size >= argc+1; filled with non-platform args.
 * @param[out] filtered_n Number of entries written to filtered (incl. argv[0]).
 * @return  0 on success, -1 on platform option usage error.
 */
static int extract_platform_options(int argc, char** argv, platform_cli* plat,
                                    char** filtered, int* filtered_n)
{
	int n = 0;
	int i;

	memset(plat, 0, sizeof(*plat));
	if(0 < argc && NULL != argv)
		filtered[n++] = argv[0];

	for(i = 1; i < argc; i++)
	{
		const char* argument = argv[i];
		const char* equal;
		char name[64];
		size_t nameLength;
		const char* value;

		if(0 != strncmp(argument, "--", 2) || '\0' == argument[2])
		{
			/* Leave unexpected tokens for cli_parse. */
			filtered[n++] = argv[i];
			continue;
		}

		equal = strchr(argument, '=');
		nameLength = (NULL != equal) ? (size_t)(equal - argument - 2) : strlen(argument + 2);
		if(nameLength >= sizeof(name))
		{
			filtered[n++] = argv[i];
			continue;
		}
		memcpy(name, argument + 2, nameLength);
		name[nameLength] = '\0';
		value = (NULL != equal) ? equal + 1 : NULL;

		if(0 == strcmp(name, "max-frames"))
		{
			if(NULL == value)
			{
				if(i + 1 >= argc)
				{
					fprintf(stderr, "Error: option '--max-frames' requires a value.\n");
					plat->usage_error = 1;
					return -1;
				}
				value = argv[++i];
			}
			if(!parse_u64(value, &plat->max_frames))
			{
				fprintf(stderr, "Error: invalid value '%s' for --max-frames.\n", value);
				plat->usage_error = 1;
				return -1;
			}
			continue;
		}
		if(0 == strcmp(name, "surface-cycle"))
		{
			if(NULL == value)
			{
				if(i + 1 >= argc)
				{
					fprintf(stderr, "Error: option '--surface-cycle' requires a value.\n");
					plat->usage_error = 1;
					return -1;
				}
				value = argv[++i];
			}
			if(!parse_u64(value, &plat->surface_cycle))
			{
				fprintf(stderr, "Error: invalid value '%s' for --surface-cycle.\n", value);
				plat->usage_error = 1;
				return -1;
			}
			continue;
		}
		if(0 == strcmp(name, "windowed"))
		{
			if(NULL != value)
			{
				fprintf(stderr, "Error: option '--windowed' takes no value.\n");
				plat->usage_error = 1;
				return -1;
			}
			plat->windowed = 1;
			continue;
		}
		if(0 == strcmp(name, "resizable"))
		{
			if(NULL != value)
			{
				fprintf(stderr, "Error: option '--resizable' takes no value.\n");
				plat->usage_error = 1;
				return -1;
			}
			plat->resizable = 1;
			plat->windowed = 1;
			continue;
		}
		if(0 == strcmp(name, "resize-test"))
		{
			if(NULL != value)
			{
				fprintf(stderr, "Error: option '--resize-test' takes no value.\n");
				plat->usage_error = 1;
				return -1;
			}
			plat->resize_test = 1;
			plat->resizable = 1;
			plat->windowed = 1;
			continue;
		}
		if(0 == strcmp(name, "stats"))
		{
			if(NULL != value)
			{
				fprintf(stderr, "Error: option '--stats' takes no value.\n");
				plat->usage_error = 1;
				return -1;
			}
			plat->stats = 1;
			continue;
		}
		if(0 == strcmp(name, "no-audio"))
		{
			if(NULL != value)
			{
				fprintf(stderr, "Error: option '--no-audio' takes no value.\n");
				plat->usage_error = 1;
				return -1;
			}
			plat->no_audio = 1;
			continue;
		}

		/* Everything else (incl. --help / --list-gpus / engine options) goes to cli. */
		filtered[n++] = argv[i];
	}

	*filtered_n = n;
	filtered[n] = NULL;
	return 0;
}

/**
 * @brief   Rebuild argv without --config / --config= (already resolved absolute).
 *
 * @return  malloc'd argv (caller frees the array only), or NULL.
 */
static char** strip_config_argv(int argc, char** argv, int* out_argc)
{
	char** filtered = (char**)calloc((size_t)argc + 1u, sizeof(char*));
	int n = 0;
	int i;

	if(NULL == filtered)
		return NULL;
	for(i = 0; i < argc; i++)
	{
		if(0 < i && 0 == strcmp(argv[i], "--config")) { i++; continue; }
		if(0 < i && 0 == strncmp(argv[i], "--config=", 9)) continue;
		filtered[n++] = argv[i];
	}
	*out_argc = n;
	return filtered;
}

int abyssal_platform_glfw_run_app(int argc, char** argv, const abyssal_platform_glfw_app_desc* desc,
                                  const abyssal_engine_app* app)
{
	platform_cli plat;
	char** filtered = NULL;
	int filtered_n = 0;
	cli_options_t options;
	char* configPath = NULL;
	abyssal_engine_settings settings;
	abyssal_engine_config ecfg;
	abyssal_platform_glfw_config pcfg;
	abyssal_platform_glfw* platform = NULL;
	abyssal_engine_host host;
	abyssal_engine* engine = NULL;
	abyssal_platform_glfw_run_options run_opts;
	abyssal_platform_glfw_run_summary summary;
	abyssal_engine_status status;
	char** load_argv = NULL;
	int load_argc = 0;
	const char* program = (0 < argc && NULL != argv) ? argv[0] : "main";
	int exit_code = 0;

	if(NULL == app)
	{
		fprintf(stderr, "Error, no application callbacks given to the platform runtime.\n");
		return EXIT_FAILURE;
	}
	filtered = (char**)calloc((size_t)argc + 1u, sizeof(char*));
	if(NULL == filtered)
		return EXIT_FAILURE;

	if(0 != extract_platform_options(argc, argv, &plat, filtered, &filtered_n))
	{
		cli_print_usage(stderr, program);
		print_platform_options(stderr);
		free(filtered);
		return CLI_EXIT_USAGE;
	}

	if(0 != cli_parse(filtered_n, filtered, &options, stderr))
	{
		cli_print_usage(stderr, program);
		print_platform_options(stderr);
		free(filtered);
		return CLI_EXIT_USAGE;
	}

	if(options.help)
	{
		cli_print_usage(stdout, program);
		print_platform_options(stdout);
		free(filtered);
		return EXIT_SUCCESS;
	}

	if(options.list_gpus)
	{
#ifdef _WIN32
		_setmode(_fileno(stdout), _O_BINARY);
#endif
		exit_code = abyssal_platform_glfw_print_gpus(stdout);
		free(filtered);
		return exit_code;
	}

	/* Resolve --config to absolute BEFORE chdir_to_game_root. */
	if(NULL != options.config_path)
	{
		configPath = cli_absolute_path(options.config_path);
		if(NULL == configPath)
		{
			fprintf(stderr, "Error, unable to resolve config path '%s'.\n", options.config_path);
			free(filtered);
			return EXIT_FAILURE;
		}
	}

	if(0 != chdir_to_game_root())
	{
		fprintf(stderr, "Error, unable to define exec directory.\n");
		free(configPath);
		free(filtered);
		return EXIT_FAILURE;
	}

	/* load_settings with filtered argv minus --config (like old main). */
	if(NULL != configPath)
	{
		load_argv = strip_config_argv(filtered_n, filtered, &load_argc);
		if(NULL == load_argv)
		{
			free(configPath);
			free(filtered);
			return EXIT_FAILURE;
		}
	}
	else
	{
		load_argv = filtered;
		load_argc = filtered_n;
	}

	memset(&settings, 0, sizeof(settings));
	status = abyssal_platform_glfw_load_settings(configPath, load_argc, load_argv, &settings);
	if(NULL != configPath)
		free(load_argv);
	free(configPath);
	free(filtered);
	filtered = NULL;
	if(RETURN_SUCCESS != status)
	{
		if(INVALID_PARAMETER_EXCEPTION == status)
		{
			cli_print_usage(stderr, program);
			print_platform_options(stderr);
			return CLI_EXIT_USAGE;
		}
		fprintf(stderr, "Error loading settings: %s\n", abyssal_engine_status_string(status));
		return EXIT_FAILURE;
	}

	abyssal_engine_config_init(&ecfg);
	ecfg.settings = settings;

	// The application callbacks: init creates its pipelines (files relative to <game>/, the cwd now)
	// Les callbacks de l'application : init crée ses pipelines (fichiers relatifs à <game>/, le cwd)
	ecfg.app = app;
	// Asset layer on the platform file source (API v15): paths relative to <game>/ / chemins relatifs à <game>/
	abyssal_platform_glfw_file_source(&(ecfg.assets.source));

	abyssal_platform_glfw_config_init(&pcfg);
	pcfg.title = (NULL != desc && NULL != desc->title) ? desc->title : "Abyssal Engine";
	pcfg.fullscreen = plat.windowed ? 0 : 1;
	pcfg.resizable = plat.resizable;

	status = abyssal_platform_glfw_init(&pcfg, &platform);
	if(RETURN_SUCCESS != status)
	{
		fprintf(stderr, "Platform init failed: %s\n", abyssal_engine_status_string(status));
		abyssal_platform_glfw_free_settings(&settings);
		return EXIT_FAILURE;
	}

	abyssal_platform_glfw_fill_host(platform, &host);
	// Default host allocator (ecfg.allocator all zero) / allocateur hôte par défaut
	// app->init runs inside create (after the engine is usable) / app->init s'exécute dans create
	status = abyssal_engine_create(&host, &ecfg, &engine);
	if(RETURN_SUCCESS != status)
	{
		fprintf(stderr, "Engine create failed: %s\n", abyssal_engine_status_string(status));
		abyssal_platform_glfw_shutdown(platform);
		abyssal_platform_glfw_free_settings(&settings);
		return EXIT_FAILURE;
	}

	/* The host owns the audio device: start the backend after the engine exists.
	 * --no-audio / missing device => silent mode, the game keeps running. */
	abyssal_platform_glfw_audio_config acfg;
	abyssal_platform_glfw_audio_config_init(&acfg);
	acfg.silent = plat.no_audio;
	abyssal_platform_glfw_audio* audio = NULL;
	status = abyssal_platform_glfw_audio_start(engine, &acfg, &audio);
	if(RETURN_SUCCESS != status)
	{
		fprintf(stderr, "Audio start failed: %s\n", abyssal_engine_status_string(status));
		audio = NULL;
	}

	memset(&run_opts, 0, sizeof(run_opts));
	run_opts.max_frames = plat.max_frames;
	run_opts.surface_cycle = plat.surface_cycle;
	run_opts.resize_test = plat.resize_test;
	run_opts.print_summary = plat.stats;
	memset(&summary, 0, sizeof(summary));

	status = abyssal_platform_glfw_run(platform, engine, &run_opts, &summary);

	/* app->shutdown runs inside destroy, before the window goes /
	 * app->shutdown dans destroy, avant la fenêtre. Stop the audio backend
	 * before destroying the engine (that is what closes the mixer). */
	if(NULL != audio)
	{
		if(plat.stats)
		{
			abyssal_platform_glfw_audio_stats astats;
			abyssal_platform_glfw_audio_get_stats(audio, &astats);
			printf("audio: device=%d name=\"%s\" rate=%u queued=%llu processed=%llu underruns=%llu frames=%llu\n",
				astats.device_open, astats.device_name,
				(unsigned)astats.sample_rate,
				(unsigned long long)astats.buffers_queued,
				(unsigned long long)astats.buffers_processed,
				(unsigned long long)astats.underruns,
				(unsigned long long)astats.frames_rendered);
			fflush(stdout);
		}
		abyssal_platform_glfw_audio_stop(audio);
	}

	abyssal_engine_destroy(engine);
	abyssal_platform_glfw_shutdown(platform);
	abyssal_platform_glfw_free_settings(&settings);

	if(RETURN_SUCCESS != status)
		return EXIT_FAILURE;
	return EXIT_SUCCESS;
}
