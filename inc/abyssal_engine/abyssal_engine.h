/**
 * @file    abyssal_engine.h
 * @brief   Core AbyssalEngine vtable, AbyssalDatas context and shared config.
 *
 * @details Central orchestration header. Each subsystem is a struct of
 *          function pointers created by a *Creation() factory and paired with
 *          a *Datas state struct. AbyssalEngine wires managers, window layer,
 *          audio and graphic engines and exposes the lifecycle:
 *          preInitialize -> start -> initialize -> run -> shutdown -> clean.
 *          AbyssalDatas is the global context passed everywhere.
 *
 * @par Français
 *          En-tête central : vtable AbyssalEngine, contexte AbyssalDatas et
 *          configuration partagée. Chaque sous-système est un struct de
 *          pointeurs de fonctions créé par *Creation() avec un *Datas frère.
 *          Le cycle de vie est preInitialize -> start -> initialize -> run
 *          -> shutdown -> clean.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ABYSSAL_ENGINE_H_
#define _INC_ABYSSAL_ENGINE_H_

#include "abyssal_engine/return_codes.h"

#include "abyssal_engine/resources_manager.h"
#include "abyssal_engine/threads_manager.h"

#include "abyssal_engine/window_layer.h"

#include "abyssal_engine/abyssal_audio_engine.h"
#include "abyssal_engine/abyssal_graphic_engine.h"

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * @brief   Early Vulkan enumeration data used by the launcher/config path.
 *
 * @par Français
 *          Données Vulkan précoces pour le lanceur / la configuration.
 */
typedef struct
{
	VkApplicationInfo applicationInfo;       /**< App info for instance creation. / Infos app pour l'instance. */
	VkInstanceCreateInfo instanceCreateInfo; /**< Instance create parameters. / Paramètres de création d'instance. */
	uint32_t physicalDevicesCount;           /**< Number of physical GPUs. / Nombre de GPU physiques. */
	char **physicalDevicesNames;             /**< NULL-terminated name list. / Liste de noms terminée par NULL. */
} vulkan_datas_t;

/**
 * @brief   Runtime settings loaded from etc/config.ini.
 *
 * @par Français
 *          Réglages runtime chargés depuis etc/config.ini.
 */
typedef struct
{
	char* version; /**< App version string. / Chaîne de version. */
	int debug;     /**< Debug flag. / Indicateur de debug. */

	char*launcher_font_path;              /**< Launcher UI font file path. / Chemin police lanceur. */
	char*launcher_font;                   /**< Launcher UI font family name. / Nom famille police lanceur. */
	char*launcher_main_window_font_path;  /**< Main window font path. / Chemin police fenêtre principale. */
	char*launcher_main_window_font;       /**< Main window font family. / Famille police fenêtre principale. */

	char* gpu;                      /**< Selected GPU name. / Nom du GPU sélectionné. */
	int gpu_calculation;            /**< Prefer GPU compute when set. / Préférer le calcul GPU. */
	int available_gpu_calculation;  /**< Whether GPU compute is available. / Calcul GPU disponible. */

	char* lang;           /**< Active language code. / Code langue active. */
	char** langs;         /**< Available language codes (NULL-terminated). / Codes langues disponibles. */
	char** locale_langs;  /**< Translated language labels. / Libellés de langues traduits. */
} config_t;

/**
 * @brief   Process-level flags and paths owned by the main loop.
 *
 * @par Français
 *          Drapeaux et chemins de processus pour la boucle principale.
 */
typedef struct
{
	char* config_ini;            /**< Path to config.ini. / Chemin vers config.ini. */
	vulkan_datas_t vulkanDatas;  /**< Early GPU enumeration. / Énumération GPU précoce. */

	int launch;       /**< User chose Launch in the launcher. / Lancement demandé. */
	int launcherless; /**< Skip GTK launcher when non-zero. / Sans lanceur GTK. */
	int restart;      /**< Restart start() loop (e.g. language change). / Redémarrer la boucle start(). */
} main_datas_t;

typedef struct AbyssalDatas AbyssalDatas;

/** Lifecycle step taking the global AbyssalDatas context. / Étape de cycle de vie sur AbyssalDatas. */
typedef AbyssalReturnInfo (*EngineFunction)(AbyssalDatas* datas);

/**
 * @brief   Engine facade: subsystem vtables + lifecycle function pointers.
 *
 * @par Français
 *          Façade moteur : vtables des sous-systèmes + pointeurs de cycle de vie.
 */
typedef struct AbyssalEngine
{
	AbyssalResourcesManager resourcesManager; /**< Resource loading manager. / Gestionnaire de ressources. */
	AbyssalThreadsManager threadsManager;     /**< Thread pool manager. / Gestionnaire de threads. */

	AbyssalWindowLayer windowLayer; /**< GLFW window / surface layer. / Couche fenêtre GLFW / surface. */

	AbyssalAudioEngine audioEngine;     /**< OpenAL audio subsystem. / Sous-système audio OpenAL. */
	AbyssalGraphicEngine graphicEngine; /**< Vulkan graphics subsystem. / Sous-système graphique Vulkan. */

	EngineFunction preInitialize; /**< Early init before launcher. / Init précoce avant le lanceur. */
	AbyssalReturnInfo (*start)(AbyssalDatas* datas, int argc, char** argv); /**< Config, launcher, run. / Config, lanceur, run. */
	EngineFunction initialize; /**< Full subsystem initialize. / Initialisation complète. */
	EngineFunction run;        /**< Main runtime loop orchestration. / Orchestration de la boucle runtime. */
	EngineFunction shutdown;   /**< Orderly subsystem shutdown. / Arrêt ordonné des sous-systèmes. */
	EngineFunction clean;      /**< Free subsystem resources. / Libération des ressources. */
} AbyssalEngine;

/**
 * @brief   Global engine context passed to every subsystem call.
 *
 * @par Français
 *          Contexte global du moteur passé à chaque appel de sous-système.
 */
typedef struct AbyssalDatas
{
	AbyssalResourcesDatas resourcesDatas; /**< Resources manager state. / État gestionnaire ressources. */
	AbyssalThreadsDatas threadsDatas;     /**< Threads manager state. / État gestionnaire threads. */

	AbyssalWindowDatas windowDatas; /**< Window layer state. / État couche fenêtre. */

	AbyssalAudioDatas audioDatas;     /**< Audio engine state. / État moteur audio. */
	AbyssalGraphicDatas graphicDatas; /**< Graphic engine state. / État moteur graphique. */

	AbyssalEngine engine; /**< Owned copy of the engine vtable. / Copie détenue de la vtable moteur. */

	config_t config;         /**< Loaded INI configuration. / Configuration INI chargée. */
	main_datas_t main_datas; /**< Launch/restart flags and paths. / Drapeaux et chemins de lancement. */
} AbyssalDatas;

/**
 * @brief   Build subsystem vtables, wire lifecycle pointers, store on datas.
 *
 * @par Français
 *          Construit les vtables, relie le cycle de vie et stocke dans datas.
 *
 * @param[in,out] datas  Global context; receives engine and nested datas.
 * @return  AbyssalEngine value (also stored in datas->engine).
 */
AbyssalEngine abyssalEngineCreation(AbyssalDatas *datas);

#ifdef __cplusplus
}
#endif

#endif /* _INC_ABYSSAL_ENGINE_H_ */
