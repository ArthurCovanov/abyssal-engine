/**
 * @file    abyssal_engine.c
 * @brief   AbyssalEngine lifecycle orchestration and creation factory.
 *
 * @details Implements preInitialize (audio/window/graphics early setup +
 *          default config path), start (settings: defaults < config file <
 *          command line, GPU selection, then initialize/run/shutdown/clean),
 *          the remaining lifecycle steps that fan out to each subsystem
 *          vtable, and the --list-gpus enumeration (abyssalListGpus).
 *
 * @par Français
 *          Orchestration du cycle de vie AbyssalEngine et usine de création.
 *          preInitialize prépare audio/fenêtre/graphiques et le chemin de
 *          config par défaut ; start charge les réglages (défauts < fichier
 *          < ligne de commande), la sélection du GPU, puis
 *          initialize/run/shutdown/clean. abyssalListGpus implémente
 *          --list-gpus.
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
 * @brief   Print the physical GPUs, one per line (--list-gpus).
 *
 * @par Français
 *          Affiche les GPU physiques, un par ligne (--list-gpus).
 *
 * @param[in] out  Destination stream (stdout).
 * @return  EXIT_SUCCESS on success, EXIT_FAILURE on Vulkan errors.
 *
 * @note    The temporary VkInstance is always destroyed before returning.
 */
int abyssalListGpus(FILE* out)
{
	VkApplicationInfo applicationInfo = initVkApplicationInfo();
	VkInstanceCreateInfo instanceCreateInfo = initVkInstanceCreateInfo(&applicationInfo);
	VkInstance instance = VK_NULL_HANDLE;

	VkResult result = vkCreateInstance(&instanceCreateInfo, NULL, &instance);
	if(VK_SUCCESS != result)
	{
		fprintf(stderr, "VULKAN ERROR(%i): %s\n", result, vkuGetResultSignification(result));
		return EXIT_FAILURE;
	}

	uint32_t count = 0;
	result = vkEnumeratePhysicalDevices(instance, &count, NULL);
	if(VK_SUCCESS != result)
	{
		fprintf(stderr, "VULKAN ERROR(%i): %s\n", result, vkuGetResultSignification(result));
		vkDestroyInstance(instance, NULL);
		return EXIT_FAILURE;
	}

	VkPhysicalDevice* physicalDevices = NULL;
	if(0 < count)
	{
		physicalDevices = (VkPhysicalDevice*)malloc(count * sizeof(VkPhysicalDevice));
		if(NULL == physicalDevices)
		{
			fprintf(stderr, "Out of memory while listing GPUs.\n");
			vkDestroyInstance(instance, NULL);
			return EXIT_FAILURE;
		}
		result = vkEnumeratePhysicalDevices(instance, &count, physicalDevices);
		if(VK_SUCCESS != result && VK_INCOMPLETE != result)
		{
			fprintf(stderr, "VULKAN ERROR(%i): %s\n", result, vkuGetResultSignification(result));
			free(physicalDevices);
			vkDestroyInstance(instance, NULL);
			return EXIT_FAILURE;
		}
	}

	for(uint32_t i = 0; i < count; i++)
	{
		VkPhysicalDeviceProperties properties;
		vkGetPhysicalDeviceProperties(physicalDevices[i], &properties);
		fprintf(out, "%u\t%04x\t%04x\t%s\n", i, properties.vendorID, properties.deviceID, properties.deviceName);
	}
	fflush(out);

	free(physicalDevices);
	vkDestroyInstance(instance, NULL);
	return EXIT_SUCCESS;
}

/* ------------------------------------------------------------------ */
/* Engine lifecycle (EN / FR)                                         */
/* ------------------------------------------------------------------ */

/**
 * @brief   Early-init audio, window (GLFW), graphics; default config path.
 *
 * @par Français
 *          Init précoce audio, fenêtre (GLFW), graphiques ; chemin de config
 *          par défaut.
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

	if(NULL == datas->main_datas.config_ini)
	{
		datas->main_datas.config_ini = strdup(CONFIG_DEFAULT_PATH);
		if(NULL == datas->main_datas.config_ini)
			return CREATE_RETURN_INFO(RETURN_ERROR);
	}

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief   Load settings, select the GPU, then init/run/shutdown/clean.
 *
 * @par Français
 *          Charge les réglages, choisit le GPU, puis
 *          init/run/shutdown/clean.
 *
 * @param[in,out] datas  Global engine context (config path, parsed CLI).
 * @param[in]     argc   Unused (the command line is parsed by main into
 *                       datas->main_datas.cli); kept for the vtable.
 * @param[in]     argv   Unused, see argc.
 * @return  RETURN_ERROR if the settings cannot be loaded; otherwise
 *          RETURN_SUCCESS even after printed subsystem failures.
 *
 * @warning Copies engine by value (`AbyssalEngine engine=datas->engine;`).
 * @warning shutdown and clean are only called when run() succeeds; on run
 *          failure, resources may not be torn down here.
 */
AbyssalReturnInfo abyssalEngineStart(AbyssalDatas* datas, int argc, char** argv)
{
	AbyssalReturnInfo returnInfo;

	printf("Start AbyssalEngine\n");
	AbyssalEngine engine=datas->engine;

	// Settings: defaults < config file < command line
	// Réglages : défauts < fichier de config < ligne de commande
	if(0 > load_settings(&(datas->config), datas->main_datas.config_ini, &(datas->main_datas.cli)))
	{
		fprintf(stderr, "Unable to load the settings.\n");
		return CREATE_RETURN_INFO(RETURN_ERROR);
	}

	// GPU request consumed by pickPhysicalDevice
	// Demande de GPU utilisée par pickPhysicalDevice
	GpuSelection* gpuSelection = &(datas->graphicDatas.vulkanDatas.gpuSelection);
	gpuSelection->hasId = datas->config.has_gpu_id;
	gpuSelection->vendorID = datas->config.gpu_vendor_id;
	gpuSelection->deviceID = datas->config.gpu_device_id;
	gpuSelection->instance = (uint32_t)datas->config.gpu_instance;
	gpuSelection->name = datas->config.gpu;

	returnInfo = engine.initialize(datas);
	if(RETURN_SUCCESS != returnInfo.code)
	{
		// Do not render with a half-initialised device
		// Pas de rendu avec un périphérique à moitié initialisé
		PRINT_EXCEPTION(returnInfo);
		gpuSelection->name = NULL;
		free_config(&(datas->config));
		return returnInfo;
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

	gpuSelection->name = NULL;
	free_config(&(datas->config));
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

	// Vulkan objects (surface included) before the GLFW window / glfwTerminate
	// Objets Vulkan (surface comprise) avant la fenêtre GLFW / glfwTerminate
	returnInfo = engine.graphicEngine.clean(&(datas->graphicDatas));
	if(RETURN_SUCCESS != returnInfo.code) return returnInfo;

	returnInfo = engine.windowLayer.clean(&(datas->windowDatas));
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
