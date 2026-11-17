/**
 * @file    abyssal_engine.c
 * @brief   AbyssalEngine lifecycle orchestration and creation factory.
 *
 * @details Implements preInitialize (audio/window/graphics early setup +
 *          config path + GPU name enumeration), start (INI, gettext, GTK
 *          launcher, then initialize/run/shutdown/clean), and the remaining
 *          lifecycle steps that fan out to each subsystem vtable.
 *
 * @par Français
 *          Orchestration du cycle de vie AbyssalEngine et usine de création.
 *          preInitialize prépare audio/fenêtre/graphiques, le chemin de
 *          config et l'énumération GPU ; start charge l'INI, gettext, le
 *          lanceur GTK, puis initialize/run/shutdown/clean.
 *
 * @note    Abyssal Engine
 */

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

/* ------------------------------------------------------------------ */
/* Vulkan application / instance helpers (EN / FR)                    */
/* ------------------------------------------------------------------ */

/**
 * @brief   Build a default VkApplicationInfo for Abyssal.
 *
 * @par Français
 *          Construit un VkApplicationInfo par défaut pour Abyssal.
 *
 * @return  Filled VkApplicationInfo by value.
 */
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

/**
 * @brief   Build a minimal VkInstanceCreateInfo around applicationInfo.
 *
 * @par Français
 *          Construit un VkInstanceCreateInfo minimal autour de applicationInfo.
 *
 * @param[in] applicationInfo  Pointer to the application info (must outlive use).
 * @return  Filled VkInstanceCreateInfo by value.
 */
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

/**
 * @brief   Create a temporary VkInstance and list physical device names.
 *
 * @par Français
 *          Crée une VkInstance temporaire et liste les noms de GPU physiques.
 *
 * @param[in,out] vulkan_datas  Receives application/instance infos and names.
 * @return  EXIT_SUCCESS on success, EXIT_FAILURE on Vulkan errors.
 *
 * @warning The temporary VkInstance created here is never destroyed on the
 *          success path (only destroyed when enumeration fails).
 */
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

/* ------------------------------------------------------------------ */
/* Engine lifecycle (EN / FR)                                         */
/* ------------------------------------------------------------------ */

/**
 * @brief   Early-init audio, window (GLFW), graphics; set config path; enum GPUs.
 *
 * @par Français
 *          Init précoce audio, fenêtre (GLFW), graphiques ; chemin config ;
 *          énumération des GPU.
 *
 * @param[in,out] datas  Global engine context.
 * @return  AbyssalReturnInfo from the first failing step, or RETURN_SUCCESS.
 *
 * @warning Copies `datas->engine` by value (`AbyssalEngine engine =
 *          datas->engine;`); subsequent calls use the local copy of function
 *          pointers, not datas->engine directly.
 * @note    windowLayer.preInitialize must run before graphicEngine.preinitialize
 *          because glfwInit() is required before glfwGetRequiredInstanceExtensions().
 */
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

/**
 * @brief   Load config, set locale, run launcher, then init/run/shutdown/clean.
 *
 * @par Français
 *          Charge la config, fixe la locale, lance le launcher, puis
 *          init/run/shutdown/clean.
 *
 * @param[in,out] datas  Global engine context (restart/launch flags).
 * @param[in]     argc   argc forwarded to g_application_run.
 * @param[in]     argv   argv forwarded to g_application_run.
 * @return  AbyssalReturnInfo; currently often RETURN_SUCCESS even after
 *          printed subsystem failures.
 *
 * @warning Copies engine by value (`AbyssalEngine engine=datas->engine;`).
 * @warning shutdown and clean are only called when run() succeeds; on run
 *          failure, resources may not be torn down here.
 */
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

/**
 * @brief   Create GLFW window, Vulkan surface, then initialize graphics.
 *
 * @par Français
 *          Crée la fenêtre GLFW, la surface Vulkan, puis initialise le
 *          graphique.
 *
 * @param[in,out] datas  Global engine context.
 * @return  First failing AbyssalReturnInfo, or RETURN_SUCCESS.
 *
 * @warning Copies engine by value (`AbyssalEngine engine=datas->engine;`).
 */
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

/**
 * @brief   Run audio, graphics once, then the window event/render loop.
 *
 * @par Français
 *          Lance audio, un passage graphique, puis la boucle événements/
 *          rendu de la fenêtre.
 *
 * @param[in,out] datas  Global engine context.
 * @return  First failing AbyssalReturnInfo, or RETURN_SUCCESS.
 *
 * @warning Copies engine by value (`AbyssalEngine engine=datas->engine;`).
 */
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

/**
 * @brief   Shut down the engine (currently a no-op success stub).
 *
 * @par Français
 *          Arrête le moteur (stub de succès pour l'instant).
 *
 * @param[in,out] datas  Global engine context (unused).
 * @return  RETURN_SUCCESS wrapped in AbyssalReturnInfo.
 *
 * @todo    Delegate shutdown to subsystems when they gain real teardown.
 */
AbyssalReturnInfo abyssalEngineShutdown(AbyssalDatas* datas)
{
	printf("Shutdown AbyssalEngine\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief   Clean audio, window, then graphic subsystem resources.
 *
 * @par Français
 *          Nettoie les ressources audio, fenêtre, puis graphiques.
 *
 * @param[in,out] datas  Global engine context.
 * @return  First failing AbyssalReturnInfo, or RETURN_SUCCESS.
 *
 * @warning Copies engine by value (`AbyssalEngine engine=datas->engine;`).
 */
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

/**
 * @brief   Create all subsystem managers/engines and wire lifecycle pointers.
 *
 * @par Français
 *          Crée tous les gestionnaires/moteurs et relie les pointeurs de
 *          cycle de vie.
 *
 * @param[in,out] datas  Global context; nested *Datas are filled by factories.
 * @return  Fully wired AbyssalEngine (also assigned to datas->engine).
 */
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
