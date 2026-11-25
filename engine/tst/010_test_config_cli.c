/**
 * @file    010_test_config_cli.c
 * @brief   Unit tests: settings precedence, CLI parsing and GPU selection.
 *
 * @details Plain C assert-based tests (no GPU, no window) for config.c,
 *          cli.c and graphic_engine/gpu_selection.c: built-in defaults <
 *          config file < command line, missing file, unknown keys/sections
 *          tolerated, invalid values, CLI errors, "VVVV:DDDD" parsing,
 *          instance rank and requested device lookup. Temporary INI files
 *          are written under tst/out/ (run from the repository root).
 *
 * @par Français
 *          Tests unitaires en C pur (assert, sans GPU ni fenêtre) pour
 *          config.c, cli.c et graphic_engine/gpu_selection.c : priorité
 *          défauts < fichier < ligne de commande, fichier absent, clés et
 *          sections inconnues tolérées, valeurs invalides, erreurs CLI,
 *          analyse "VVVV:DDDD", rang d'instance et recherche du périphérique
 *          demandé. Les INI temporaires sont écrits dans tst/out/ (lancer
 *          depuis la racine du dépôt).
 *
 * @note    Abyssal Engine
 */

#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#define MAKE_DIR(path) _mkdir(path)
#else
#include <sys/stat.h>
#define MAKE_DIR(path) mkdir(path, 0755)
#endif

#include "config.h"
#include "cli.h"
#include "abyssal_engine/graphic_engine/gpu_selection.h"

/** Directory for temporary files. / Répertoire des fichiers temporaires. */
#define OUT_DIR "tst/out"

/**
 * @brief   Write text into a file (test fixture helper).
 *
 * @par Français
 *          Écrit du texte dans un fichier (aide de test).
 *
 * @param[in] path  Destination file.
 * @param[in] text  Content to write.
 */
static void write_file(const char* path, const char* text)
{
	FILE* file = fopen(path, "wb");
	assert(NULL != file);
	fputs(text, file);
	fclose(file);
}

/**
 * @brief   Parse a NULL-terminated argument list (argv[0] included).
 *
 * @par Français
 *          Analyse une liste d'arguments terminée par NULL (argv[0] inclus).
 *
 * @param[out] options  Parsed options.
 * @param[in]  args     NULL-terminated argument vector.
 * @return  cli_parse result.
 */
static int parse(cli_options_t* options, const char** args)
{
	int argc = 0;
	while(NULL != args[argc])
		argc++;
	return cli_parse(argc, (char**)args, options, NULL);
}

/**
 * @brief   Defaults are used when the config file is missing.
 *
 * @par Français
 *          Les défauts sont utilisés quand le fichier est absent.
 */
static void test_defaults_when_file_missing(void)
{
	config_t config;
	assert(1 == load_settings(&config, OUT_DIR "/does_not_exist.ini", NULL));
	assert(0 == strcmp(config.version, ""));
	assert(0 == config.debug);
	assert(0 == strcmp(config.gpu, ""));
	assert(0 == config.has_gpu_id);
	assert(0 == config.gpu_instance);
	assert(0 == config.gpu_calculation);
	assert(0 == strcmp(config.lang, "en_US"));
	assert(0 == strcmp(config.langs[0], "en_US") && NULL == config.langs[1]);
	free_config(&config);
	printf("  ok defaults when config file is missing\n");
}

/**
 * @brief   The config file overrides defaults; unknown keys are ignored.
 *
 * @par Français
 *          Le fichier surcharge les défauts ; clés inconnues ignorées.
 */
static void test_file_over_defaults(void)
{
	write_file(OUT_DIR "/file.ini",
		"; comment\n"
		"[app]\nversion=alpha-0.1\ndebug=1\nnew_app_key=1\n"
		"[graphics]\ngpu=NVIDIA X\ngpu_id=10DE:2db8\ngpu_instance=1\ngpu_calculation=1\n"
		"[future]\nanything=goes\n"
		"[locales]\nlang=fr_FR\nlangs=de_DE, en_US, fr_FR\n");
	config_t config;
	assert(1 == load_settings(&config, OUT_DIR "/file.ini", NULL));
	assert(0 == strcmp(config.version, "alpha-0.1"));
	assert(1 == config.debug);
	assert(0 == strcmp(config.gpu, "NVIDIA X"));
	assert(1 == config.has_gpu_id && 0x10de == config.gpu_vendor_id && 0x2db8 == config.gpu_device_id);
	assert(1 == config.gpu_instance);
	assert(1 == config.gpu_calculation);
	assert(0 == strcmp(config.lang, "fr_FR"));
	assert(0 == strcmp(config.langs[2], "fr_FR") && NULL == config.langs[3]);
	free_config(&config);
	printf("  ok config file over defaults, unknown keys/sections ignored\n");
}

/**
 * @brief   Invalid values are reported and the other lines still applied.
 *
 * @par Français
 *          Valeurs invalides signalées, les autres lignes appliquées.
 */
static void test_invalid_values_tolerated(void)
{
	write_file(OUT_DIR "/invalid.ini",
		"[graphics]\ngpu_id=not-an-id\ngpu_instance=-3\n"
		"[locales]\nlangs=\nlang=ru_RU\n");
	config_t config;
	assert(1 == load_settings(&config, OUT_DIR "/invalid.ini", NULL));
	assert(0 == config.has_gpu_id);
	assert(0 == config.gpu_instance);
	assert(0 == strcmp(config.langs[0], "en_US"));
	assert(0 == strcmp(config.lang, "ru_RU"));
	free_config(&config);
	printf("  ok invalid values reported and ignored, other lines applied\n");
}

/**
 * @brief   Command line overrides the config file.
 *
 * @par Français
 *          La ligne de commande surcharge le fichier.
 */
static void test_cli_over_file(void)
{
	cli_options_t options;
	const char* args[] = { "main", "--gpu-id", "8086:7d67", "--lang=de_DE", "--debug=0", "--gpu-calculation=0", NULL };
	assert(0 == parse(&options, args));

	config_t config;
	assert(1 == load_settings(&config, OUT_DIR "/file.ini", &options));
	assert(1 == config.has_gpu_id && 0x8086 == config.gpu_vendor_id && 0x7d67 == config.gpu_device_id);
	assert(1 == config.gpu_instance);                /* not given on CLI: file value kept */
	assert(0 == strcmp(config.gpu, "NVIDIA X"));      /* not given on CLI: file value kept */
	assert(0 == config.debug);
	assert(0 == config.gpu_calculation);
	assert(0 == strcmp(config.lang, "de_DE"));
	free_config(&config);

	const char* byName[] = { "main", "--gpu=Intel(R) Graphics", "--gpu-instance=0", "--debug", NULL };
	assert(0 == parse(&options, byName));
	assert(1 == load_settings(&config, OUT_DIR "/file.ini", &options));
	assert(0 == config.has_gpu_id);                   /* --gpu alone discards the file gpu_id */
	assert(0 == strcmp(config.gpu, "Intel(R) Graphics"));
	assert(0 == config.gpu_instance);
	assert(1 == config.debug);
	free_config(&config);

	assert(0 == parse(&options, (const char*[]){ "main", "--lang=sp_SP", NULL }));
	assert(1 == load_settings(&config, OUT_DIR "/does_not_exist.ini", &options));
	assert(0 == strcmp(config.lang, "sp_SP"));        /* CLI over defaults */
	free_config(&config);
	printf("  ok command line over config file (and over defaults)\n");
}

/**
 * @brief   Command-line parsing: accepted forms and errors.
 *
 * @par Français
 *          Analyse de la ligne de commande : formes acceptées et erreurs.
 */
static void test_cli_parse(void)
{
	cli_options_t options;
	assert(0 == parse(&options, (const char*[]){ "main", NULL }));
	assert(NULL == options.config_path && !options.list_gpus && !options.help && !options.has_debug);

	assert(0 == parse(&options, (const char*[]){ "main", "--config", "a.ini", "--list-gpus", "--help", NULL }));
	assert(0 == strcmp(options.config_path, "a.ini") && options.list_gpus && options.help);
	assert(0 == parse(&options, (const char*[]){ "main", "--config=b.ini", "--gpu-instance", "2", NULL }));
	assert(0 == strcmp(options.config_path, "b.ini") && options.has_gpu_instance && 2 == options.gpu_instance);

	assert(-1 == parse(&options, (const char*[]){ "main", "--unknown", NULL }));
	assert(-1 == parse(&options, (const char*[]){ "main", "positional", NULL }));
	assert(-1 == parse(&options, (const char*[]){ "main", "--config", NULL }));
	assert(-1 == parse(&options, (const char*[]){ "main", "--config=", NULL }));
	assert(-1 == parse(&options, (const char*[]){ "main", "--gpu-id=10de", NULL }));
	assert(-1 == parse(&options, (const char*[]){ "main", "--gpu-id=xyz:1", NULL }));
	assert(-1 == parse(&options, (const char*[]){ "main", "--gpu-instance=-1", NULL }));
	assert(-1 == parse(&options, (const char*[]){ "main", "--gpu-calculation=2", NULL }));
	assert(-1 == parse(&options, (const char*[]){ "main", "--debug=yes", NULL }));
	assert(-1 == parse(&options, (const char*[]){ "main", "--help=1", NULL }));
	assert(-1 == parse(&options, (const char*[]){ "main", "-h", NULL }));

	char* absolute = cli_absolute_path("etc/config.ini");
	assert(NULL != absolute && NULL != strstr(absolute, "etc/config.ini") && absolute[0] != 'e');
	free(absolute);
	absolute = cli_absolute_path("C:/x/config.ini");
	assert(0 == strcmp(absolute, "C:/x/config.ini"));
	free(absolute);
	printf("  ok command-line parsing (forms, errors, absolute path)\n");
}

/**
 * @brief   GPU identity parsing, instance rank and requested device lookup.
 *
 * @par Français
 *          Analyse d'identité GPU, rang d'instance et recherche du
 *          périphérique demandé.
 */
static void test_gpu_selection(void)
{
	uint32_t vendor = 0, device = 0;
	assert(1 == gpuSelectionParseId("10de:2DB8", &vendor, &device) && 0x10de == vendor && 0x2db8 == device);
	assert(0 == gpuSelectionParseId("10de", &vendor, &device));
	assert(0 == gpuSelectionParseId(":1", &vendor, &device));
	assert(0 == gpuSelectionParseId("1:", &vendor, &device));
	assert(0 == gpuSelectionParseId("123456789:1", &vendor, &device));
	assert(0 == gpuSelectionParseId("10de:2db8 ", &vendor, &device));

	GpuDescription devices[] = {
		{ 0x8086, 0x7d67, "Intel" },
		{ 0x10de, 0x2db8, "NVIDIA" },
		{ 0x10de, 0x2db8, "NVIDIA" },
	};
	assert(0 == gpuSelectionInstanceOf(devices, 3, 0));
	assert(0 == gpuSelectionInstanceOf(devices, 3, 1));
	assert(1 == gpuSelectionInstanceOf(devices, 3, 2));

	GpuSelection none = { 0, 0, 0, 0, NULL };
	GpuSelection emptyName = { 0, 0, 0, 0, "" };
	GpuSelection second = { 1, 0x10de, 0x2db8, 1, "ignored" };
	GpuSelection missingInstance = { 1, 0x10de, 0x2db8, 2, NULL };
	GpuSelection unknownId = { 1, 0x1234, 0xabcd, 0, "Intel" };
	GpuSelection byName = { 0, 0, 0, 0, "NVIDIA" };
	GpuSelection unknownName = { 0, 0, 0, 0, "AMD" };
	assert(!gpuSelectionIsRequested(&none) && -1 == gpuSelectionFind(devices, 3, &none));
	assert(!gpuSelectionIsRequested(&emptyName) && -1 == gpuSelectionFind(devices, 3, &emptyName));
	assert(2 == gpuSelectionFind(devices, 3, &second));
	assert(-1 == gpuSelectionFind(devices, 3, &missingInstance));
	assert(-1 == gpuSelectionFind(devices, 3, &unknownId));  /* id given: the name is not a fallback */
	assert(1 == gpuSelectionFind(devices, 3, &byName));
	assert(-1 == gpuSelectionFind(devices, 3, &unknownName));
	printf("  ok GPU id parsing, instance rank, requested device lookup\n");
}

/**
 * @brief   Run every test (abort on the first failing assert).
 *
 * @par Français
 *          Lance tous les tests (abandon au premier assert en échec).
 *
 * @return  EXIT_SUCCESS when every test passes.
 */
int main(void)
{
	MAKE_DIR(OUT_DIR);
	printf("Abyssal Engine unit tests (config / cli / gpu selection)\n");
	test_defaults_when_file_missing();
	test_file_over_defaults();
	test_invalid_values_tolerated();
	test_cli_over_file();
	test_cli_parse();
	test_gpu_selection();
	printf("All tests passed\n");
	return EXIT_SUCCESS;
}
