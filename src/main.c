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

#include "inih-r58/ini.h"

#include "main.h"
#include "config.h"

#include "abyssal_engine/abyssal_engine.h"

#include "vulkan_utils.h"
#include "brutal_launcher.h"
#include "brutal_engine.h"


// initialize the VkApplicationInfo structure
VkApplicationInfo initVkApplicationInfo()
{
	VkApplicationInfo applicationInfo;
	applicationInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	applicationInfo.pNext = NULL;
	applicationInfo.pApplicationName = "Brutal_Application";
	applicationInfo.applicationVersion = 1;
	applicationInfo.pEngineName = "Brutal_Engine";
	applicationInfo.engineVersion = VULKAN_UTILS_MAKE_VERSION(1, 0, 0);
	//applicationInfo.apiVersion = VK_MAKE_VERSION(1, 0, 61); //VK_API_VERSION_1_0; //VK_MAKE_VERSION(1, 0, 0);
	applicationInfo.apiVersion = VK_MAKE_VERSION(1, 3, 290); //VK_API_VERSION_1_0; //VK_MAKE_VERSION(1, 0, 0);
	return applicationInfo;
}

// initialize the VkInstanceCreateInfo structure
VkInstanceCreateInfo initVkInstanceCreateInfo(const VkApplicationInfo *applicationInfo)
{
	VkInstanceCreateInfo instanceCreateInfo;
	instanceCreateInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
	instanceCreateInfo.pNext = NULL;
	instanceCreateInfo.flags = 0;
	instanceCreateInfo.pApplicationInfo = applicationInfo;
	instanceCreateInfo.enabledExtensionCount = 0;
	instanceCreateInfo.ppEnabledExtensionNames = NULL;
	instanceCreateInfo.enabledLayerCount = 0;
	instanceCreateInfo.ppEnabledLayerNames = NULL;
	return instanceCreateInfo;
}

int initVulkanDatas(vulkan_datas_t* vulkan_datas)
{
	VkResult result; //<- Will contains results of Vulkan functions

	vulkan_datas->applicationInfo = initVkApplicationInfo();
	vulkan_datas->instanceCreateInfo = initVkInstanceCreateInfo(&(vulkan_datas->applicationInfo));	// initialize the VkInstanceCreateInfo structure
	VkInstance instance;

	result = vkCreateInstance(&(vulkan_datas->instanceCreateInfo), NULL, &instance); // <- undefined Reference here
	if(result != VK_SUCCESS)
	{
		fprintf(stderr, "VULKAN ERROR(%i): %s\n", result, vkuGetResultSignification(result));
		return EXIT_FAILURE;
	}

	// ENUMERATE PHYSICAL DEVICES
	vulkan_datas->physicalDevicesCount = 0;
	VkPhysicalDevice *physicalDevices = NULL;
	result = vkuGetPhysicalDevices(&instance, &(vulkan_datas->physicalDevicesCount), &physicalDevices);
	if(result != VK_SUCCESS)
	{
		fprintf(stderr, "VULKAN ERROR(%i): %s\n", result, vkuGetResultSignification(result));
		vkDestroyInstance(instance, NULL);				//Destroy Vulkan Instance
		return EXIT_FAILURE;
	}

	//char **physicalDevicesNames = vulkan_datas->physicalDevicesNames;
	vkuListPhysicalDevicesNamesIntoArray((vulkan_datas->physicalDevicesCount), physicalDevices, &(vulkan_datas->physicalDevicesNames));
	vulkan_datas->physicalDevicesNames = (char**)realloc(vulkan_datas->physicalDevicesNames, ((vulkan_datas->physicalDevicesCount)+1) * sizeof(char*));
	vulkan_datas->physicalDevicesNames[vulkan_datas->physicalDevicesCount] = NULL;
	/*int i = 0;
	for(i = 0; i < (vulkan_datas->physicalDevicesCount + 1); i++)
	{
		printf("%i/%i : %s\n", i+1, (vulkan_datas->physicalDevicesCount), (vulkan_datas->physicalDevicesNames)[i]);
	}*/
	/*for(i = 0; i < (vulkan_datas->physicalDevicesCount); i++)
	{
		free((vulkan_datas->physicalDevicesNames)[i]);
	}
	free((vulkan_datas->physicalDevicesNames));*/
	return EXIT_SUCCESS;
}




#ifdef _WIN32





int get_executable_directory(char* buffer, DWORD size)
{
	// Récupère le chemin complet de l'exécutable
	DWORD length = GetModuleFileName(NULL, buffer, size);
	if (length == 0 || length == size)
	{
		fprintf(stderr, "Unable to get EXEC PATH.\n");
		return EXIT_FAILURE;
	}
	// Supprime le nom de l'exécutable pour ne garder que le répertoire
	for (DWORD i = length; i > 0; --i)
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
    
    while ((len = readlink("/proc/self/exe", *buffer, size - 1)) == -1 && errno == ERANGE)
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
    
    if (len == -1) {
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
    char *exePath = NULL, *parentPath = NULL;
    
    if (get_executable_directory(&exePath) != EXIT_SUCCESS)
    {
        fprintf(stderr, "Unable to get EXEC PATH.\n");
        return EXIT_FAILURE;
    }
    fprintf(stdout, "EXEC PATH : %s\n", exePath);

    // Alloue de la mémoire pour parentPath
    parentPath = strdup(exePath);
    if (parentPath == NULL) {
        perror("strdup");
        free(exePath);
        return EXIT_FAILURE;
    }

    // Récupère le répertoire de l'exécutable
    if (get_parent_directory(&parentPath) != EXIT_SUCCESS) // Passe au répertoire contenant l'exécutable
    {
        fprintf(stderr, "Unable to get to exec directory.\n");
        free(exePath);
        free(parentPath);
        return EXIT_FAILURE;
    }
    if (get_parent_directory(&parentPath) != EXIT_SUCCESS) // Passe au répertoire parent
    {
        fprintf(stderr, "Unable to get to parent directory.\n");
        free(exePath);
        free(parentPath);
        return EXIT_FAILURE;
    }

    // Change le répertoire courant
    if (chdir(parentPath) != 0)
    {
        perror("chdir");
        free(exePath);
        free(parentPath);
        return EXIT_FAILURE;
    }

    // Vérifie le répertoire courant
    char *currentDir = getcwd(NULL, 0);
    if (currentDir == NULL)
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

	int result=0;

	config_t config = {0};
	main_datas_t main_datas = {"etc/config.ini", &config, {{0}}, 0, 0, 0};
	initVulkanDatas(&(main_datas.vulkanDatas));

	do
	{
		main_datas.restart=0;
		init_config(main_datas.config_ini, &main_datas);

		// Initialisation de la localisation
		char *lang = getenv("LANG");
		//printf("LANG : %s\n", lang);
		if (lang != NULL)
		{
			//printf("LANG PUTENV(%s)\n", lang);
			putenv(lang);
		}
		else if(NULL != config.lang)
		{
			lang = (char*) calloc(strlen("LANG=") + strlen(config.lang) + 1, sizeof(char));
			strcpy(lang, "LANG=\0");
			strcat(lang, config.lang);
			//putenv("LANG=en_US.UTF-8");
			//printf("CONFIG.LANG PUTENV(%s)\n", lang);
			putenv(lang);
			free(lang);
		}
		bindtextdomain("messages", "res/locales"); // Définir le chemin personnalisé pour les fichiers .mo
		bind_textdomain_codeset("messages", "UTF-8"); // Spécifier le coedeset de texte
		textdomain("messages"); // Spécifier le domaine de texte

		load_locale_langs(&main_datas);

		if(!main_datas.launcherless)
			result = g_application_run(G_APPLICATION(brutal_launcher_app_new(&main_datas)), argc, argv);

		if(main_datas.restart)
			putenv("LANG=");
		else if(main_datas.launch)
		{

			returnInfo = engine.initialize(&datas);
			if(RETURN_SUCCESS != returnInfo.code)
			{
				PRINT_EXCEPTION(returnInfo);
			}
			returnInfo = engine.run(&datas);
			if(RETURN_SUCCESS != returnInfo.code)
			{
				PRINT_EXCEPTION(returnInfo);
			}
		}

		free_config(&main_datas);
	} while(main_datas.restart);

	returnInfo = engine.shutdown(&datas);
	if(RETURN_SUCCESS != returnInfo.code)
	{
		PRINT_EXCEPTION(returnInfo);
	}

	returnInfo = engine.clean(&datas);
	if(RETURN_SUCCESS != returnInfo.code)
	{
		PRINT_EXCEPTION(returnInfo);
	}

	return EXIT_SUCCESS;
}
