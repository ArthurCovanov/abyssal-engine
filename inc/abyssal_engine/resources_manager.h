/**
 * @file    resources_manager.h
 * @brief   Resources manager vtable, resource types and datas container.
 *
 * @details Declares AbyssalResourcesManager (initialize/run/shutdown/clean plus
 *          load-by-name/hash hooks), Resource/ResourcesSet storage shapes, and
 *          AbyssalResourcesDatas. Several load hooks are declared but not yet
 *          assigned by the creation factory (stub / not implemented yet).
 *
 * @par Français
 *          Vtable du gestionnaire de ressources, types et conteneur de
 *          données. Déclare initialize/run/shutdown/clean et les hooks de
 *          chargement ; plusieurs restent non branchés (stub).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_RESOURCES_MANAGER_H_
#define _INC_RESOURCES_MANAGER_H_

#include "abyssal_engine/return_codes.h"

#ifdef __cplusplus
extern "C"
{
#endif

typedef struct AbyssalResourcesDatas AbyssalResourcesDatas;

/** Lifecycle callback on resources datas. / Callback de cycle de vie ressources. */
typedef AbyssalReturnInfo (*ResourcesManagerFunction)(AbyssalResourcesDatas* datas);

/**
 * @brief   Resources manager function-pointer table.
 *
 * @par Français
 *          Table de pointeurs de fonctions du gestionnaire de ressources.
 */
typedef struct AbyssalResourcesManager
{
	ResourcesManagerFunction initialize; /**< Prepare manager state. / Prépare l'état. */
	ResourcesManagerFunction run;        /**< Runtime tick (stub). / Tick runtime (stub). */
	ResourcesManagerFunction shutdown;   /**< Stop manager (stub). / Arrêt (stub). */
	ResourcesManagerFunction clean;      /**< Free resources (stub). / Libération (stub). */

	AbyssalReturnInfo (*loadResourceByName)(AbyssalResourcesDatas* datas, char* name); /**< Load by logical name. / Chargement par nom. */
	AbyssalReturnInfo (*loadResourceByHash)(AbyssalResourcesDatas* datas, char* name); /**< Load by hash key. / Chargement par hash. */
	AbyssalReturnInfo (*ifResourceLoaded)(AbyssalResourcesDatas* datas, char* name);   /**< Query loaded state. / Test si chargé. */
} AbyssalResourcesManager;

/**
 * @brief   High-level resource kind tags.
 *
 * @par Français
 *          Étiquettes de type de ressource de haut niveau.
 */
typedef enum {
	RESOURCE_MAIN_CONFIGURATION, /**< Main configuration asset. / Config principale. */
	//RESOURCE_NEURAL_NETWORK,
	RESOURCE_TEXTURE,  /**< Texture image. / Image texture. */
	RESOURCE_MODEL,    /**< 3D model. / Modèle 3D. */
	RESOURCE_SOUND,    /**< Audio clip. / Clip audio. */
	RESOURCE_SHADER,   /**< Shader program source/binary. / Shader. */
	RESOURCE_UNKNOWN   /**< Unclassified. / Non classé. */
} ResourceType;

/**
 * @brief   One loaded (or tracked) resource entry.
 *
 * @par Français
 *          Une entrée de ressource chargée (ou suivie).
 */
typedef struct {
	int id;            /**< Resource identifier. / Identifiant. */
	ResourceType type; /**< Kind tag. / Type. */
	char* name;        /**< Logical name. / Nom logique. */
	void* datas;       /**< Type-specific payload. / Charge utile typée. */
} Resource;

/**
 * @brief   Growable set of resources of one type.
 *
 * @par Français
 *          Ensemble extensible de ressources d'un type.
 */
typedef struct
{
	ResourceType type;    /**< Set type filter. / Filtre de type. */
	Resource** resources; /**< Pointer array. / Tableau de pointeurs. */
	size_t count;         /**< Used entries. / Entrées utilisées. */
	size_t capacity;      /**< Allocated capacity. / Capacité allouée. */
} ResourcesSet;

/**
 * @brief   Resources subsystem state held in AbyssalDatas.
 *
 * @par Français
 *          État du sous-système ressources dans AbyssalDatas.
 */
typedef struct AbyssalResourcesDatas
{
	AbyssalResourcesManager resourcesManager; /**< Owned vtable copy. / Copie de vtable. */
	ResourcesSet* resourcesSets;              /**< Per-type sets (stub). / Ensembles par type (stub). */
} AbyssalResourcesDatas;

/**
 * @brief   Wire lifecycle function pointers and store on datas.
 *
 * @par Français
 *          Branche les pointeurs de cycle de vie et stocke dans datas.
 *
 * @param[in,out] datas  Resources datas to initialize.
 * @return  Configured AbyssalResourcesManager by value.
 */
AbyssalResourcesManager abyssalResourcesManagerCreation(AbyssalResourcesDatas* datas);

#ifdef __cplusplus
}
#endif

#endif /* _INC_RESOURCES_MANAGER_H_ */
