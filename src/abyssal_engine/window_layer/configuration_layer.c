/**
 * @file    configuration_layer.c
 * @brief   Configuration layer lifecycle stubs and creation factory.
 *
 * @details Placeholder layer (header under abyssal_engine/layers/). initialize/
 *          run/shutdown log and return success. clean currently returns
 *          GRAPHICS_INIT_EXCEPTION (copy-paste). Stub / not implemented yet.
 *
 * @par Français
 *          Stubs de cycle de vie de la couche configuration et usine de
 *          création. initialize/run/shutdown réussissent ; clean renvoie
 *          GRAPHICS_INIT_EXCEPTION (copier-coller). Stub / pas encore
 *          implémenté.
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <stdlib.h>

#include "abyssal_engine/layers/configuration_layer.h"

/**
 * @brief   Initialize the configuration layer (stub / not implemented yet).
 *
 * @par Français
 *          Initialise la couche configuration (stub / pas encore implémenté).
 *
 * @param[in,out] datas  Configuration datas (unused).
 * @return  RETURN_SUCCESS.
 */
AbyssalReturnInfo AbyssalConfigurationLayerInitialize(AbyssalConfigurationDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Initialize AbyssalConfigurationLayer\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief   Run the configuration layer (stub / not implemented yet).
 *
 * @par Français
 *          Exécute la couche configuration (stub / pas encore implémenté).
 *
 * @param[in,out] datas  Configuration datas (unused).
 * @return  RETURN_SUCCESS.
 *
 * @note    Symbol is AbyssalConfigurationLayereRun (trailing 'e' in "Layere").
 */
AbyssalReturnInfo AbyssalConfigurationLayereRun(AbyssalConfigurationDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Run AbyssalConfigurationLayer\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief   Shut down the configuration layer (stub / not implemented yet).
 *
 * @par Français
 *          Arrête la couche configuration (stub / pas encore implémenté).
 *
 * @param[in,out] datas  Configuration datas (unused).
 * @return  RETURN_SUCCESS.
 */
AbyssalReturnInfo AbyssalConfigurationLayerShutdown(AbyssalConfigurationDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Shutdown AbyssalConfigurationLayer\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief   Clean the configuration layer (stub / not implemented yet).
 *
 * @par Français
 *          Nettoie la couche configuration (stub / pas encore implémenté).
 *
 * @param[in,out] datas  Configuration datas (unused).
 * @return  Currently GRAPHICS_INIT_EXCEPTION (see warning).
 *
 * @warning Returns GRAPHICS_INIT_EXCEPTION instead of RETURN_SUCCESS —
 *          likely copy-paste from the graphic engine clean stub.
 */
AbyssalReturnInfo AbyssalConfigurationLayerClean(AbyssalConfigurationDatas* datas)
{
	//AbyssalReturnInfo returnInfo;

	printf("Clean AbyssalConfigurationLayer\n");

	return CREATE_RETURN_INFO(GRAPHICS_INIT_EXCEPTION);
}

/**
 * @brief   Create the configuration layer vtable and attach it to datas.
 *
 * @par Français
 *          Crée la vtable de la couche configuration et l'attache à datas.
 *
 * @param[in,out] datas  Destination configuration datas.
 * @return  Wired AbyssalConfigurationLayer by value.
 */
AbyssalConfigurationLayer AbyssalConfigurationLayerCreation(AbyssalConfigurationDatas *datas)
{
	AbyssalConfigurationLayer configurationLayer;

	configurationLayer.initialize = AbyssalConfigurationLayerInitialize;
	configurationLayer.run = AbyssalConfigurationLayereRun;
	configurationLayer.shutdown = AbyssalConfigurationLayerShutdown;
	configurationLayer.clean = AbyssalConfigurationLayerClean;

	datas->configurationLayer = configurationLayer;

	return configurationLayer;
}
