/**
 * @file    threads_manager.c
 * @brief   Threads manager lifecycle stubs and creation factory.
 *
 * @details initialize/run/shutdown/clean log and return success. No real
 *          thread pool is created yet.
 *
 * @par Français
 *          Stubs de cycle de vie du gestionnaire de threads et usine de
 *          création. initialize/run/shutdown/clean réussissent. Pas de pool
 *          réel encore.
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <stdlib.h>

#include "core/threads_manager.h"

/**
 * @brief   Initialize the threads manager (stub / not implemented yet).
 *
 * @par Français
 *          Initialise le gestionnaire de threads (stub / pas encore
 *          implémenté).
 *
 * @param[in,out] datas  Threads datas (unused).
 * @return  RETURN_SUCCESS.
 */
static AbyssalReturnInfo abyssalThreadsManagerInitialize(AbyssalThreadsDatas* datas)
{
	(void)datas; /* lifecycle stub signature imposed by ThreadsManagerFunction / signature imposée */

	printf("Initialize AbyssalThreadsManager\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief   Run the threads manager (stub / not implemented yet).
 *
 * @par Français
 *          Exécute le gestionnaire de threads (stub / pas encore implémenté).
 *
 * @param[in,out] datas  Threads datas (unused).
 * @return  RETURN_SUCCESS.
 */
static AbyssalReturnInfo abyssalThreadsManagerRun(AbyssalThreadsDatas* datas)
{
	(void)datas; /* lifecycle stub signature imposed by ThreadsManagerFunction / signature imposée */

	printf("Run AbyssalThreadsManager\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief   Shut down the threads manager (stub / not implemented yet).
 *
 * @par Français
 *          Arrête le gestionnaire de threads (stub / pas encore implémenté).
 *
 * @param[in,out] datas  Threads datas (unused).
 * @return  RETURN_SUCCESS.
 */
static AbyssalReturnInfo abyssalThreadsManagerShutdown(AbyssalThreadsDatas* datas)
{
	(void)datas; /* lifecycle stub signature imposed by ThreadsManagerFunction / signature imposée */

	printf("Shutdown AbyssalThreadsManager\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief   Clean the threads manager (stub / not implemented yet).
 *
 * @par Français
 *          Nettoie le gestionnaire de threads (stub / pas encore implémenté).
 *
 * @param[in,out] datas  Threads datas (unused).
 * @return  RETURN_SUCCESS.
 */
static AbyssalReturnInfo abyssalThreadsManagerClean(AbyssalThreadsDatas* datas)
{
	(void)datas; /* lifecycle stub signature imposed by ThreadsManagerFunction / signature imposée */

	printf("Clean AbyssalThreadsManager\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief   Create the threads manager vtable and attach it to datas.
 *
 * @par Français
 *          Crée la vtable du gestionnaire de threads et l'attache à datas.
 *
 * @param[in,out] datas  Destination threads datas.
 * @return  Wired AbyssalThreadsManager by value.
 */
AbyssalThreadsManager abyssalThreadsManagerCreation(AbyssalThreadsDatas *datas)
{
	AbyssalThreadsManager threadsManager;

	threadsManager.initialize = abyssalThreadsManagerInitialize;
	threadsManager.run = abyssalThreadsManagerRun;
	threadsManager.shutdown = abyssalThreadsManagerShutdown;
	threadsManager.clean = abyssalThreadsManagerClean;

	datas->threadsManager = threadsManager;

	return threadsManager;
}
