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

#include "cli.h"

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * @brief   Runtime settings: defaults < etc/config.ini < command line.
 *
 * @par Français
 *          Réglages runtime : défauts < etc/config.ini < ligne de commande.
 *
 * @see     docs/engine-contract.md
 */
typedef struct
{
	char* version; /**< App version string. / Chaîne de version. */
	int debug;     /**< Debug flag. / Indicateur de debug. */

	char*launcher_font_path;              /**< Launcher UI font file path. / Chemin police lanceur. */
	char*launcher_font;                   /**< Launcher UI font family name. / Nom famille police lanceur. */
	char*launcher_main_window_font_path;  /**< Main window font path. / Chemin police fenêtre principale. */
	char*launcher_main_window_font;       /**< Main window font family. / Famille police fenêtre principale. */

	char* gpu;                      /**< Selected GPU name (used when no gpu_id). / Nom du GPU (utilisé sans gpu_id). */
	int has_gpu_id;                 /**< gpu_vendor_id/gpu_device_id are set. / gpu_vendor_id/gpu_device_id renseignés. */
	uint32_t gpu_vendor_id;         /**< Selected GPU vendor id. / Identifiant fabricant du GPU. */
	uint32_t gpu_device_id;         /**< Selected GPU device id. / Identifiant périphérique du GPU. */
	int gpu_instance;               /**< Rank among GPUs sharing the id. / Rang parmi les GPU de même id. */
	int gpu_calculation;            /**< Prefer GPU compute when set. / Préférer le calcul GPU. */
	int available_gpu_calculation;  /**< Whether GPU compute is available. / Calcul GPU disponible. */

	char* lang;           /**< Active language code. / Code langue active. */
	char** langs;         /**< Available language codes (NULL-terminated). / Codes langues disponibles. */
} config_t;

/**
 * @brief   Process-level options and paths owned by main().
 *
 * @par Français
 *          Options et chemins de processus détenus par main().
 */
typedef struct
{
	char* config_ini;   /**< Config file path (malloc'd, NULL = default). / Chemin du fichier de config (NULL = défaut). */
	cli_options_t cli;  /**< Parsed command line. / Ligne de commande analysée. */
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

	EngineFunction preInitialize; /**< Early init before start. / Init précoce avant start. */
	AbyssalReturnInfo (*start)(AbyssalDatas* datas, int argc, char** argv); /**< Settings, then initialize/run/shutdown/clean. / Réglages puis initialize/run/shutdown/clean. */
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
	main_datas_t main_datas; /**< Command line and config path. / Ligne de commande et chemin de config. */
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

/**
 * @brief   Print the physical GPUs, one per line (--list-gpus).
 *
 * @details Creates a plain VkInstance (no surface extension), enumerates the
 *          physical devices, prints `<index>\t<vendor>\t<device>\t<name>`
 *          lines (hexadecimal ids, see docs/engine-contract.md) and destroys
 *          the instance. Diagnostics go to stderr.
 *
 * @par Français
 *          Affiche les GPU physiques, un par ligne (--list-gpus). Crée une
 *          VkInstance simple (sans extension de surface), énumère les
 *          périphériques, écrit les lignes `<index>\t<fabricant>\t<id>\t<nom>`
 *          puis détruit l'instance. Les diagnostics vont sur stderr.
 *
 * @param[in] out  Destination stream (stdout).
 * @return  EXIT_SUCCESS on success, EXIT_FAILURE if Vulkan fails.
 */
int abyssalListGpus(FILE* out);

#ifdef __cplusplus
}
#endif

#endif /* _INC_ABYSSAL_ENGINE_H_ */
