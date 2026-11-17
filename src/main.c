/**
 * @file    main.c
 * @brief   Program entry point and working-directory bootstrap.
 *
 * @details Parses the command line first (--help, --list-gpus and errors
 *          exit before any side effect; a relative --config is made
 *          absolute against the caller's directory), then resolves the
 *          executable location, chdirs to the project parent directory (so
 *          relative paths like etc/ and res/ work), creates the
 *          AbyssalEngine, runs preInitialize and start() once.
 *
 * @par Français
 *          Point d'entrée du programme et initialisation du répertoire de
 *          travail. Analyse d'abord la ligne de commande (--help,
 *          --list-gpus et les erreurs sortent sans effet de bord ; un
 *          --config relatif est rendu absolu par rapport au répertoire de
 *          l'appelant), puis localise l'exécutable, se place dans le
 *          répertoire parent du projet, crée le moteur, appelle
 *          preInitialize puis start() une fois.
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#elif defined(__linux__)
//#include <fontconfig/fontconfig.h>  // Nécessaire pour charger une police localement
//#include <dirent.h>

#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <limits.h> // Pour PATH_MAX pour l'utilisation dans readlink, mais pas pour définir des buffers
#endif
//#include <dirent.h>

#include "main.h"

#include "abyssal_engine/abyssal_engine.h"
#include "cli.h"

#ifdef _WIN32

/**
 * @brief   Fill buffer with the directory containing this executable.
 *
 * @par Français
 *          Remplit buffer avec le répertoire de l'exécutable courant.
 *
 * @param[out] buffer  Destination path buffer.
 * @param[in]  size    Capacity of buffer in characters (DWORD).
 * @return  EXIT_SUCCESS on success, EXIT_FAILURE otherwise.
 */
int get_executable_directory(char* buffer, DWORD size)
{
	// Récupère le chemin complet de l'exécutable
	DWORD length = GetModuleFileName(NULL, buffer, size);
	if(0 == length || size == length)
	{
		fprintf(stderr, "Unable to get EXEC PATH.\n");
		return EXIT_FAILURE;
	}
	// Supprime le nom de l'exécutable pour ne garder que le répertoire
	for(DWORD i = length; i > 0; --i)
	{
		if (buffer[i - 1] == '\\' || buffer[i - 1] == '/')
		{
			buffer[i] = '\0';
			break;
		}
	}
	return EXIT_SUCCESS;
}

/**
 * @brief   Truncate path at its last directory separator (in place).
 *
 * @par Français
 *          Tronque le chemin au dernier séparateur de répertoire (sur place).
 *
 * @param[in,out] path  Mutable path string.
 * @return  EXIT_SUCCESS on success, EXIT_FAILURE if path is empty.
 */
int get_parent_directory(char* path)
{
	size_t length = strlen(path);
	if (length == 0)
		return EXIT_FAILURE;

	// Supprime le dernier slash et tout ce qui le suit
	for (size_t i = length; i > 0; --i)
	{
		if (path[i - 1] == '\\' || path[i - 1] == '/')
		{
			path[i - 1] = '\0'; // Coupe le chemin au dernier slash
			break;
		}
	}
	return EXIT_SUCCESS;
}

/**
 * @brief   chdir to the project root (parent of the executable directory).
 *
 * @par Français
 *          Change le répertoire courant vers la racine projet (parent du
 *          répertoire de l'exécutable).
 *
 * @return  EXIT_SUCCESS on success, EXIT_FAILURE otherwise.
 *
 * @note    On Windows the executable often lives under bld/ or similar, so
 *          get_parent_directory is applied twice.
 */
int define_exec_directory()
{
	char exePath[MAX_PATH];
	char parentPath[MAX_PATH];
	if(EXIT_SUCCESS != get_executable_directory(exePath, MAX_PATH))
	{
		fprintf(stderr, "Unable to get EXEC PATH.\n");
		return EXIT_FAILURE;
	}
	fprintf(stdout, "EXEC PATH : %s\n", exePath);

	// Copie le chemin de l'exécutable pour manipulation
	strcpy(parentPath, exePath);

	// Récupère le répertoire de l'exécutable
	if(EXIT_SUCCESS != get_parent_directory(parentPath)) // Passe au répertoire contenant l'exécutable
	{
		fprintf(stderr, "Unable to get to exec directory.\n");
		return EXIT_FAILURE;
	}
	if(EXIT_SUCCESS != get_parent_directory(parentPath)) // Passe au répertoire parent
	{
		fprintf(stderr, "Unable to get to parent directory.\n");
		return EXIT_FAILURE;
	}

	// Change le répertoire courant
	if (!SetCurrentDirectory(parentPath))
	{
		fprintf(stderr, "Unable to change current directory.\n");
		return EXIT_FAILURE;
	}

	// Vérifie le répertoire courant
	char currentDir[MAX_PATH];
	GetCurrentDirectory(MAX_PATH, currentDir);
	fprintf(stdout, "Current directory : %s\n", currentDir);
	return EXIT_SUCCESS;
}

#elif defined(__linux__)

/**
 * @brief   Allocate and fill *buffer with the executable directory path.
 *
 * @par Français
 *          Alloue et remplit *buffer avec le chemin du répertoire de
 *          l'exécutable (via /proc/self/exe).
 *
 * @param[out] buffer  Receives a malloc'd path; caller must free it.
 * @return  EXIT_SUCCESS on success, EXIT_FAILURE otherwise.
 */
int get_executable_directory(char** buffer)
{
	ssize_t len;
	char* path_end;
	size_t size = 1024; // Taille initiale, peut être ajustée selon les besoins
	*buffer = malloc(size);
	if (*buffer == NULL) {
		perror("malloc");
		return EXIT_FAILURE;
	}

	while((len = readlink("/proc/self/exe", *buffer, size - 1)) == -1 && errno == ERANGE)
	{
		size *= 2; // Double la taille du buffer
		char* new_buffer = realloc(*buffer, size);
		if (new_buffer == NULL) {
			perror("realloc");
			free(*buffer);
			return EXIT_FAILURE;
		}
		*buffer = new_buffer;
	}

	if(-1 == len) {
		perror("readlink");
		free(*buffer);
		return EXIT_FAILURE;
	}

	(*buffer)[len] = '\0'; // Termine la chaîne
	path_end = strrchr(*buffer, '/'); // Trouve le dernier '/'
	if (path_end != NULL)
	{
		*path_end = '\0'; // Coupe le nom de l'exécutable
	}
	else
	{
		fprintf(stderr, "Unable to determine executable directory.\n");
		free(*buffer);
		return EXIT_FAILURE;
	}
	return EXIT_SUCCESS;
}

/**
 * @brief   Truncate *path at its last '/' (in place).
 *
 * @par Français
 *          Tronque *path au dernier '/' (sur place).
 *
 * @param[in,out] path  Pointer to a mutable path string.
 * @return  EXIT_SUCCESS on success, EXIT_FAILURE if no separator found.
 */
int get_parent_directory(char** path)
{
	char *last_slash = strrchr(*path, '/');
	if (last_slash != NULL)
	{
		*last_slash = '\0';
	}
	else
	{
		fprintf(stderr, "Path does not contain a directory separator.\n");
		return EXIT_FAILURE;
	}
	return EXIT_SUCCESS;
}

/**
 * @brief   chdir to the parent of the executable directory.
 *
 * @par Français
 *          Change le répertoire courant vers le parent du répertoire de
 *          l'exécutable.
 *
 * @return  EXIT_SUCCESS on success, EXIT_FAILURE otherwise.
 */
int define_exec_directory()
{
	char* exePath = NULL;
	char* parentPath = NULL;
	if(EXIT_SUCCESS != get_executable_directory(&exePath))
	{
		fprintf(stderr, "Unable to get EXEC PATH.\n");
		return EXIT_FAILURE;
	}
	fprintf(stdout, "EXEC PATH : %s\n", exePath);

	// Alloue de la mémoire pour parentPath
	parentPath = strdup(exePath);
	if(NULL == parentPath)
	{
		perror("strdup");
		free(exePath);
		return EXIT_FAILURE;
	}

	if(EXIT_SUCCESS != get_parent_directory(&parentPath)) // Passe au répertoire parent de l'exécutable
	{
		fprintf(stderr, "Unable to get to parent directory.\n");
		free(exePath);
		free(parentPath);
		return EXIT_FAILURE;
	}

	// Change le répertoire courant
	if(0 != chdir(parentPath))
	{
		perror("chdir");
		free(exePath);
		free(parentPath);
		return EXIT_FAILURE;
	}

	// Vérifie le répertoire courant
	char *currentDir = getcwd(NULL, 0);
	if(NULL == currentDir)
	{
		perror("getcwd");
		free(exePath);
		free(parentPath);
		return EXIT_FAILURE;
	}
	fprintf(stdout, "Current directory : %s\n", currentDir);

	free(currentDir);
	free(exePath);
	free(parentPath);

	return EXIT_SUCCESS;
}

#endif

/**
 * @brief   Application entry: parse CLI, fix CWD, create engine, pre-init, start.
 *
 * @par Français
 *          Point d'entrée : analyse la ligne de commande, fixe le CWD, crée
 *          le moteur, preInitialize puis start.
 *
 * @param[in] argc  Argument count.
 * @param[in] argv  Argument vector (options of docs/engine-contract.md).
 * @return  EXIT_SUCCESS; CLI_EXIT_USAGE (2) on command-line error;
 *          EXIT_FAILURE if --list-gpus, directory setup, preInitialize or
 *          start fails.
 */
int main(int argc, char** argv)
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
		return abyssalListGpus(stdout);
	}

	// Resolve a relative --config before changing directory
	// Résout un --config relatif avant de changer de répertoire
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

	if(EXIT_SUCCESS != define_exec_directory())
	{
		fprintf(stderr, "Error, unable to define exec directory.\n");
		free(configPath);
		return EXIT_FAILURE;
	}

	AbyssalReturnInfo returnInfo;

	AbyssalDatas datas = {0};
	datas.main_datas.cli = options;
	datas.main_datas.config_ini = configPath;
	AbyssalEngine engine = abyssalEngineCreation(&datas);

	returnInfo = engine.preInitialize(&datas);
	if(RETURN_SUCCESS != returnInfo.code)
	{
		free(datas.main_datas.config_ini);
		return EXIT_FAILURE;
	}

	returnInfo = engine.start(&datas, argc, argv);
	free(datas.main_datas.config_ini);
	if(RETURN_SUCCESS != returnInfo.code)
		return EXIT_FAILURE;

	return EXIT_SUCCESS;
}
