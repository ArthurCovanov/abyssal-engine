#include <stdio.h>
#include <stdlib.h>
#include <gtk/gtk.h>

#include <libintl.h>
#include <locale.h>

#ifdef _WIN32
#include <windows.h>
#elif defined(__linux__)
//#include <fontconfig/fontconfig.h>  // Nécessaire pour charger une police localement
//#include <dirent.h>

#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <limits.h> // Pour PATH_MAX pour l'utilisation dans readlink, mais pas pour définir des buffers
#endif
//#include <dirent.h>

#include "e_libs/inih-r58/ini.h"

#include "main.h"

#include "abyssal_engine/abyssal_engine.h"

#include "vulkan_utils.h"
#include "brutal_launcher.h"
#include "brutal_engine.h"




#ifdef _WIN32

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

// Fonction pour récupérer le répertoire parent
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

// Fonction pour obtenir le répertoire de l'exécutable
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

// Fonction pour obtenir le répertoire parent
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

int define_exec_directory()
{
	char* exePath = NULL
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

#define _(String) gettext(String)
int main(int argc, char** argv)
{
	if(EXIT_SUCCESS != define_exec_directory())
	{
		fprintf(stderr, "Error, unable to define exec directory.\n");
		return EXIT_FAILURE;
	}

	AbyssalReturnInfo returnInfo;

	AbyssalDatas datas;
	AbyssalEngine engine = abyssalEngineCreation(&datas);

	//int result=0;

	//initVulkanDatas(&(main_datas.vulkanDatas));
	returnInfo = engine.preInitialize(&datas);
	if(RETURN_SUCCESS != returnInfo.code)
		return EXIT_FAILURE;

	do
	{
		engine.start(&datas, argc, argv);
	} while(datas.main_datas.restart);

	return EXIT_SUCCESS;
}
