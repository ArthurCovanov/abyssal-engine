/**
 * @file    resources_manager.c
 * @brief   Resources manager lifecycle stubs and creation factory.
 *
 * @details initialize/run/shutdown currently only log and return success.
 *          clean is a stub that currently returns GRAPHICS_INIT_EXCEPTION
 *          (copy-paste). loadResource* hooks are not assigned yet.
 *
 * @par Français
 *          Stubs de cycle de vie du gestionnaire de ressources et usine de
 *          création. initialize/run/shutdown journalisent et réussissent ;
 *          clean renvoie GRAPHICS_INIT_EXCEPTION (copier-coller). Les hooks
 *          loadResource* ne sont pas encore branchés.
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <stdlib.h>

#include "abyssal_engine/resources_manager.h"

/**
 * @brief   Initialize the resources manager (stub / not implemented yet).
 *
 * @par Français
 *          Initialise le gestionnaire de ressources (stub / pas encore
 *          implémenté).
 *
 * @param[in,out] datas  Resources datas (unused).
 * @return  RETURN_SUCCESS.
 */
AbyssalReturnInfo abyssalResourcesManagerInitialize(AbyssalResourcesDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Initialize abyssalResourcesManager\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief   Run the resources manager (stub / not implemented yet).
 *
 * @par Français
 *          Exécute le gestionnaire de ressources (stub / pas encore
 *          implémenté).
 *
 * @param[in,out] datas  Resources datas (unused).
 * @return  RETURN_SUCCESS.
 */
AbyssalReturnInfo abyssalResourcesManagerRun(AbyssalResourcesDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Run abyssalResourcesManager\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief   Shut down the resources manager (stub / not implemented yet).
 *
 * @par Français
 *          Arrête le gestionnaire de ressources (stub / pas encore
 *          implémenté).
 *
 * @param[in,out] datas  Resources datas (unused).
 * @return  RETURN_SUCCESS.
 */
AbyssalReturnInfo abyssalResourcesManagerShutdown(AbyssalResourcesDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Shutdown abyssalResourcesManager\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief   Clean the resources manager (stub / not implemented yet).
 *
 * @par Français
 *          Nettoie le gestionnaire de ressources (stub / pas encore
 *          implémenté).
 *
 * @param[in,out] datas  Resources datas (unused).
 * @return  Currently GRAPHICS_INIT_EXCEPTION (see warning).
 *
 * @warning Returns GRAPHICS_INIT_EXCEPTION instead of RETURN_SUCCESS —
 *          likely copy-paste from the graphic engine clean stub.
 */
AbyssalReturnInfo abyssalResourcesManagerClean(AbyssalResourcesDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Clean abyssalResourcesManager\n");

	return CREATE_RETURN_INFO(GRAPHICS_INIT_EXCEPTION);
}

/**
 * @brief   Create the resources manager vtable and attach it to datas.
 *
 * @par Français
 *          Crée la vtable du gestionnaire de ressources et l'attache à datas.
 *
 * @param[in,out] datas  Destination resources datas.
 * @return  Wired AbyssalResourcesManager by value.
 *
 * @note    loadResourceByName/Hash and ifResourceLoaded are left unset.
 */
AbyssalResourcesManager abyssalResourcesManagerCreation(AbyssalResourcesDatas *datas)
{
	AbyssalResourcesManager resourcesManager;

	resourcesManager.initialize = abyssalResourcesManagerInitialize;
	resourcesManager.run = abyssalResourcesManagerRun;
	resourcesManager.shutdown = abyssalResourcesManagerShutdown;
	resourcesManager.clean = abyssalResourcesManagerClean;

	datas->resourcesManager = resourcesManager;

	return resourcesManager;
}
