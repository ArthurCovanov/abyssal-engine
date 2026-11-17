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

#include <inih-r58/ini.h>




#include "abyssal/tools/abyssal_launcher.h"
#include "abyssal_engine/abyssal_engine.h"
#include "config.h"





// initialize the VkApplicationInfo structure
VkApplicationInfo initVkApplicationInfo()
{
	VkApplicationInfo applicationInfo;
	applicationInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	applicationInfo.pNext = NULL;
	applicationInfo.pApplicationName = "Abyssal_Application";
	applicationInfo.applicationVersion = 1;
	applicationInfo.pEngineName = "Abyssal_Engine";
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



AbyssalReturnInfo abyssalEnginePreInitialize(AbyssalDatas* datas)
{
	AbyssalReturnInfo returnInfo;

	printf("PreInitialize AbyssalEngine\n");
    AbyssalEngine engine=datas->engine;

	returnInfo = engine.audioEngine.initialize(NULL);
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	returnInfo = engine.windowLayer.preInitialize(&(datas->windowDatas)); // MUST GO BEFORE engine.graphicEngine.preinitialize BECAUSE glfwInit() MUST BE CALLED before calling glfwGetRequiredInstanceExtensions()
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	returnInfo = engine.graphicEngine.preinitialize(&(datas->graphicDatas));
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	//config_t config = {0};
	//main_datas_t main_datas = {"etc/config.ini", {{0}}, 0, 0, 0};
	datas->main_datas.config_ini=calloc(sizeof("etc/config.ini")+1, sizeof(char));
	strcpy((datas->main_datas.config_ini), "etc/config.ini");
	initVulkanDatas(&(datas->main_datas.vulkanDatas));

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalEngineStart(AbyssalDatas* datas, int argc, char** argv)
{
	int result = 0;
	AbyssalReturnInfo returnInfo;
	
	printf("PreInitialize AbyssalEngine\n");
    AbyssalEngine engine=datas->engine;

	datas->main_datas.restart=0;
	init_config(datas->main_datas.config_ini, &(datas->config));

	// Initialisation de la localisation
	char *lang = getenv("LANG");
	//printf("LANG : %s\n", lang);
	if (lang != NULL)
	{
		//printf("LANG PUTENV(%s)\n", lang);
		putenv(lang);
	}
	else if(NULL != datas->config.lang)
	{
		lang = (char*) calloc(strlen("LANG=") + strlen(datas->config.lang) + 1, sizeof(char));
		strcpy(lang, "LANG=\0");
		strcat(lang, datas->config.lang);
		//putenv("LANG=en_US.UTF-8");
		//printf("CONFIG.LANG PUTENV(%s)\n", lang);
		putenv(lang);
		free(lang);
	}
	bindtextdomain("messages", "res/locales"); // Définir le chemin personnalisé pour les fichiers .mo
	bind_textdomain_codeset("messages", "UTF-8"); // Spécifier le coedeset de texte
	textdomain("messages"); // Spécifier le domaine de texte

	load_locale_langs(&(datas->config));

	printf("datas->main_datas.launcherless : %i\n", datas->main_datas.launcherless);

	if(!datas->main_datas.launcherless)
	{
		result = g_application_run(G_APPLICATION(abyssal_launcher_app_new(datas)), argc, argv);
		if(0 != result)
			return CREATE_RETURN_INFO(RETURN_ERROR);
	}

	if(datas->main_datas.restart)
		putenv("LANG=");
	else if(datas->main_datas.launch)
	{
		returnInfo = engine.initialize(datas);
		if(RETURN_SUCCESS != returnInfo.code)
		{
			PRINT_EXCEPTION(returnInfo);
		}
		returnInfo = engine.run(datas);
		if(RETURN_SUCCESS != returnInfo.code)
		{
			PRINT_EXCEPTION(returnInfo);
		}
		else
		{
			returnInfo = engine.shutdown(datas);
			if(RETURN_SUCCESS != returnInfo.code)
			{
				PRINT_EXCEPTION(returnInfo);
			}

			returnInfo = engine.clean(datas);
			if(RETURN_SUCCESS != returnInfo.code)
			{
				PRINT_EXCEPTION(returnInfo);
			}
		}
	}

	//free_config(&main_datas);
	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalEngineInitialize(AbyssalDatas* datas)
{
	AbyssalReturnInfo returnInfo;

	printf("Initialize AbyssalEngine\n");
    AbyssalEngine engine=datas->engine;

	returnInfo = engine.windowLayer.initialize(&(datas->windowDatas));
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	//config_t config = {0};
	/*main_datas_t main_datas = {"etc/config.ini", {{0}}, 0, 0, 0};
	datas->main_datas.config_ini=calloc(sizeof("etc/config.ini")+1, sizeof(char));
	strcpy((datas->main_datas.config_ini), "etc/config.ini");
	initVulkanDatas(&(datas->main_datas.vulkanDatas));*/

	returnInfo = engine.windowLayer.createSurface(&(datas->windowDatas), &(datas->graphicDatas));
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	returnInfo = engine.graphicEngine.initialize(&(datas->graphicDatas));
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalEngineRun(AbyssalDatas* datas)
{
	AbyssalReturnInfo returnInfo;

	//printf("Run AbyssalEngine\n");
    AbyssalEngine engine=datas->engine;

	returnInfo = engine.audioEngine.run(&(datas->audioDatas));
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	returnInfo = engine.graphicEngine.run(&(datas->graphicDatas));
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	returnInfo = engine.windowLayer.run(&(datas->windowDatas), &(datas->engine.graphicEngine), &(datas->graphicDatas));
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;


	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalEngineShutdown(AbyssalDatas* datas)
{
	printf("Shutdown AbyssalEngine\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalReturnInfo abyssalEngineClean(AbyssalDatas* datas)
{
	AbyssalReturnInfo returnInfo;

	printf("Clean AbyssalEngine\n");
    AbyssalEngine engine=datas->engine;

	returnInfo = engine.audioEngine.clean(&(datas->audioDatas));
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	returnInfo = engine.windowLayer.clean(&(datas->windowDatas));
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	returnInfo = engine.graphicEngine.clean(&(datas->graphicDatas));
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

AbyssalEngine abyssalEngineCreation(AbyssalDatas *datas)
{
	AbyssalEngine engine;

	engine.resourcesManager = abyssalResourcesManagerCreation(&(datas->resourcesDatas));
	engine.threadsManager   = abyssalThreadsManagerCreation(&(datas->threadsDatas));

	engine.windowLayer      = abyssalWindowLayerCreation(&(datas->windowDatas));

	engine.audioEngine      = abyssalAudioEngineCreation(&(datas->audioDatas));
	engine.graphicEngine    = abyssalGraphicEngineCreation(&(datas->graphicDatas));

	engine.preInitialize = abyssalEnginePreInitialize;
	engine.start = abyssalEngineStart;
	engine.initialize = abyssalEngineInitialize;
	engine.run = abyssalEngineRun;
	engine.shutdown = abyssalEngineShutdown;
	engine.clean = abyssalEngineClean;

	datas->engine = engine;

	return engine;
}
