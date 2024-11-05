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

#include "inih-r58/ini.h"

#include "main.h"
#include "config.h"
#include "vulkan_utils.h"
#include "brutal_launcher.h"
#include "brutal_engine.hpp"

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

#define _(String) gettext(String)
int main(int argc, char** argv)
{
	int result=0;
	
	// Charger une police locale sous Windows
	int font_loaded = 0;
	char* font_path = "assets/fonts/AbyssalGothicTextura.otf";
/*	#ifdef _WIN32
	if(load_custom_font(font_path) > 0)
	#elif defined(__linux__)
	// Charger une police locale avec Fontconfig (exemple pour Linux)
	FcConfig *config = FcInitLoadConfigAndFonts();
	if (FcConfigAppFontAddFile(config, (const FcChar8 *)font_path))
	#else
	if(FALSE)
	#endif
	{
		g_print("Police AbyssalGothicTextura chargee\n");
	} else {
		g_print("Erreur lors du chargement de la police AbyssalGothicTextura\n");
	}
*/

	config_t config = {0};
	main_datas_t main_datas = {"etc/config.ini", &config, {{0}}, 0, 0, 0};
	initVulkanDatas(&(main_datas.vulkanDatas));

	do
	{
		main_datas.restart=0;

		init_config(main_datas.config_ini, &main_datas);

		// Afficher les valeurs lues
		//printf("START MAIN\n", config.version);
		printf("Version: %s\n", config.version);
		printf("Lang: %s\n", config.lang);
		printf("Debug: %i\n", config.debug);
		printf("GPU: %s\n", config.gpu);

		/*// Modifier la configuration et l'écrire
		config.version = "alpha-0.1";
		config.version_int = 1;
		config.username = "new_user";
		config.password = "new_password";
		write_config("etc/config.ini", &config);*/

		/*// Libération de la mémoire
		free((char*)config.username);
		free((char*)config.password);*/

		// Initialisation de la localisation
		char *lang = getenv("LANG");
		//printf("LANG : %s\n", lang);
		if (lang != NULL)
		{
			printf("LANG PUTENV(%s)\n", lang);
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

		/*
		//    setenv("LANG", "en_US", 1);
		setlocale(LC_ALL, "");
		//setlocale(LC_ALL,  "en_US");
		if(setlocale(LC_ALL, "English_United States.UTF-8") == NULL)
			printf("error while setlocale()\n");
		#ifdef _WIN32
		SetEnvironmentVariable("LANG", "en_US.UTF-8");
		SetEnvironmentVariable("LANGUAGE", "en_US.UTF-8");
		SetEnvironmentVariable("LC_MESSAGES", "en_US.UTF-8");
		SetEnvironmentVariable("LC_ALL", "en_US.UTF-8");
		char* lang = (char*)(malloc(100*sizeof(char)));
		GetEnvironmentVariable("LANG", lang, 100);
		printf("LANG : %s\n", lang);
		GetEnvironmentVariable("LC_MESSAGES", lang, 100);
		printf("LC_MESSAGES : %s\n", lang);
		free(lang);
		#else
		// Pour Linux/Unix
		setenv("LANG", "en_US.UTF-8", 1);
		#endif*/

		/*printf("Locale set: %s\n", setlocale(LC_ALL, NULL));
		printf("Text domain: %s\n", textdomain(NULL));
		printf("Chemin des locales : %s\n", bindtextdomain("messages", NULL));
		printf("Codeset : %s\n", bind_textdomain_codeset("messages", NULL));*/

		if(!main_datas.launcherless)
			result = g_application_run(G_APPLICATION(brutal_launcher_app_new(&main_datas)), argc, argv);

		if(main_datas.restart)
			putenv("LANG=");
		else if(main_datas.launch)
			brutal_engine();

		free_config(&main_datas);
	} while(main_datas.restart);

	#ifdef _WIN32
	if(font_loaded)
	{
		RemoveFontResourceEx(font_path, FR_PRIVATE, 0);
		g_print("Police AbyssalGothicTextura déchargée\n");
	}
	#endif
	return result;
}
