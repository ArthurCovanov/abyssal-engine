#include <stdio.h>
#include <stdlib.h>
#include <gtk/gtk.h>

#include <libintl.h>
#include <locale.h>

#ifdef _WIN32
#include <windows.h>
#elif defined(__linux__)
#include <fontconfig/fontconfig.h>  // Nécessaire pour charger une police localement
#endif
#include <dirent.h>

#include "inih-r58/ini.h"

#include "main.h"
#include "config.h"

#include "abyssal_engine/abyssal_engine.h"

#include "vulkan_utils.h"
#include "brutal_launcher.h"
#include "brutal_engine.h"

#ifdef _WIN32
// Fonction pour charger une police sous Windows
int load_custom_font(const char *font_path)
{
	int fonts_added = AddFontResourceEx(font_path, FR_PRIVATE, 0);
	if (fonts_added == 0)
	{
		g_print("Echec du chargement de la police : %s\n", font_path);
		return 0;
	}
	else
	{
		g_print("Police chargee avec succes : %s\n", font_path);
		return fonts_added;
	}
}

int load_fonts_from_directory(const char *dir_path)
{
	return 0;
	/*// Ouvrir le répertoire sous Windows
	WIN32_FIND_DATA findFileData;
	HANDLE hFind = INVALID_HANDLE_VALUE;

	char search_path[MAX_PATH];
	snprintf(search_path, MAX_PATH, "%s\\*.ttf", dir_path);  // Recherche des fichiers .ttf

	hFind = FindFirstFile(search_path, &findFileData);
	if (hFind == INVALID_HANDLE_VALUE)
	{
		g_warning("Failed to open directory: %s", dir_path);
		return 0;
	}

	int font_added = 0;

	// Parcourir les fichiers du répertoire
	do
	{
		if(!(findFileData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
		{
			// Vérifier si le fichier est une police valide (ttf ou otf)
			const char *ext = strrchr(findFileData.cFileName, '.');
			if(ext && (strcmp(ext, ".ttf") == 0 || strcmp(ext, ".otf") == 0))
			{
				char font_path[MAX_PATH];
				snprintf(font_path, MAX_PATH, "%s\\%s", dir_path, findFileData.cFileName);

				// Ajouter la police via Pango et GDK
				PangoFontFamily *font_family = pango_font_family_load_from_file(font_path);
				if(font_family)
				{
					g_print("Loaded font: %s\n", font_path);
					font_added++;
				}
				else
				{
					g_warning("Failed to load font: %s", font_path);
				}
			}
		}
	} while (FindNextFile(hFind, &findFileData) != 0);

	FindClose(hFind);

	return font_added;*/
}
#elif defined(__linux__)
void list_fonts(FcFontSet* font_set)
{
	if (font_set == NULL)
	{
		printf("No fonts found.\n");
		return;
	}

	// Parcourir la liste des polices et afficher leurs familles
	for (int i = 0; i < font_set->nfont; i++)
	{
		FcPattern *font = font_set->fonts[i];

		FcChar8 *family = NULL;
		if (FcPatternGetString(font, FC_FAMILY, 0, &family) == FcResultMatch)
			printf("Font %d: %s\n", i + 1, family);
		else
			printf("Font %d: (no family)\n", i + 1);
	}
}

int load_custom_font(const char* font_path, const char* font_name)
{
	FcInitReinitialize();
	// Initialiser Fontconfig et charger la configuration
	FcConfig *config = FcInitLoadConfigAndFonts();
	if (!config)
	{
		g_warning("Failed to initialize Fontconfig");
		return 0;
	}

	// Ajouter la police personnalisée
	if (!FcConfigAppFontAddFile(config, (const FcChar8 *)font_path))
	{
		g_warning("Failed to load font at path: %s", font_path);
		return 0;
	}

	// Appliquer la configuration
	FcConfigSetCurrent(config);
	//FcInitReinitialize();

	// Vérifier que la police est bien accessible en recherchant son nom
	FcPattern *pattern = FcNameParse((const FcChar8 *)font_name);
	FcObjectSet *props = FcObjectSetBuild(FC_FAMILY, FC_STYLE, (char *)0);
	FcFontSet *font_set = FcFontList(config, pattern, props);
	// Lister les polices trouvées
	list_fonts(font_set);

	int font_found = (font_set && font_set->nfont > 0);

	// Libération des ressources temporaires de Fontconfig
	FcFontSetDestroy(font_set);
	FcObjectSetDestroy(props);
	FcPatternDestroy(pattern);

	if (!font_found)
		g_warning("Font '%s' not found in the configuration", font_name);

	return font_found;
}

int load_fonts_from_directory(const char* dir_path)
{
	FcInitReinitialize();
	DIR *dir = opendir(dir_path);
	if (!dir)
	{
		g_warning("Failed to open directory: %s", dir_path);
		return 0;
	}

	struct dirent *entry;
	int font_added = 0;

	// Initialiser Fontconfig et charger la configuration
	FcConfig *config = FcInitLoadConfigAndFonts();
	if (!config)
	{
		g_warning("Failed to initialize Fontconfig");
		closedir(dir);
		return 0;
	}

	// Parcourir le répertoire et ajouter les polices
	while ((entry = readdir(dir)) != NULL)
	{
		// Vérifier que le fichier est une police valide (extension .ttf ou .otf)
		const char *ext = strrchr(entry->d_name, '.');
		if (ext && (strcmp(ext, ".ttf") == 0 || strcmp(ext, ".otf") == 0))
		{
			char font_path[1024];
			snprintf(font_path, sizeof(font_path), "%s/%s", dir_path, entry->d_name);

			// Ajouter la police à Fontconfig
			if (FcConfigAppFontAddFile(config, (const FcChar8 *)font_path))
			{
				g_print("Loaded font: %s\n", font_path);
				font_added++;
			}
			else
			{
				g_warning("Failed to load font: %s", font_path);
			}
		}
	}

	// Appliquer la configuration
	FcConfigSetCurrent(config);

	/*// Vérifier que la police est bien accessible en recherchant son nom
	FcPattern *pattern = FcNameParse("ComicHelvetic");
	FcObjectSet *props = FcObjectSetBuild(FC_FAMILY, FC_STYLE, (char *)0);
	FcFontSet *font_set = FcFontList(config, pattern, props);
	// Lister les polices trouvées
	list_fonts(font_set);*/

	closedir(dir);

	return font_added;
}
#endif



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
	if(EXIT_SUCCESS != get_executable_directory(exePath, MAX_PATH) || !GetModuleFileName(NULL, exePath, MAX_PATH))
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

#define _(String) gettext(String)
int main(int argc, char** argv)
{
	if(EXIT_SUCCESS != define_exec_directory())
	{
		fprintf(stderr, "Error, unable to define exec directory.\n");
		return EXIT_FAILURE;
	}




	/*#ifdef _WIN32
	char dllDir[MAX_PATH];
	strcpy(dllDir, currentDir);
	strcat(dllDir, "\\lib\\dll");
	printf("Répertoire des dll défini : %s\n", dllDir);
	SetDllDirectory(dllDir);
    DLL_DIRECTORY_COOKIE cookie = AddDllDirectory(L"dllDir");
    if (cookie) {
        // Chargez votre DLL ici
        HINSTANCE hLib = LoadLibraryExA("glfw3.dll", NULL, LOAD_LIBRARY_SEARCH_USER_DIRS);
        if (!hLib) {
            // Gérer l'erreur de chargement de la DLL
        }
        // Ne pas oublier de supprimer le répertoire ajouté lorsque vous n'en avez plus besoin
        RemoveDllDirectory(cookie);
    }
	#endif*/


	AbyssalReturnInfo returnInfo;

	AbyssalDatas datas;
	AbyssalEngine engine = abyssalEngineCreation(&datas);

	int result=0;

	// Charger une police locale sous Windows
	int font_loaded = 0;

	config_t config = {0};
	main_datas_t main_datas = {"etc/config.ini", &config, {{0}}, 0, 0, 0};
	initVulkanDatas(&(main_datas.vulkanDatas));

	do
	{
		main_datas.restart=0;
		init_config(main_datas.config_ini, &main_datas);

/*		//font_loaded = load_custom_font(main_datas.config->launcher_main_window_font_path, main_datas.config->launcher_main_window_font);
		font_loaded = load_fonts_from_directory("assets/fonts");
		if(0 < font_loaded)
			g_print("Fonts loaded successfully.\n");
		else
			g_warning("No fonts were loaded.\n");
*/
		// Afficher les valeurs lues
		//printf("START MAIN\n", config.version);
		/*printf("Version: %s\n", config.version);
		printf("Lang: %s\n", config.lang);
		printf("Debug: %i\n", config.debug);
		printf("GPU: %s\n", config.gpu);*/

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
		bindtextdomain("messages", "assets/locales"); // Définir le chemin personnalisé pour les fichiers .mo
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


	#ifdef _WIN32
	/*if(font_loaded)
	{
		RemoveFontResourceEx(font_path, FR_PRIVATE, 0);
		g_print("Police AbyssalGothicTextura déchargée\n");
	}*/
	#endif
	//return result;

	return EXIT_SUCCESS;
}
