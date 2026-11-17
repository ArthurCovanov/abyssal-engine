/**
 * @file    threads_manager.h
 * @brief   Threads manager vtable and datas container.
 *
 * @details Declares AbyssalThreadsManager lifecycle hooks and
 *          AbyssalThreadsDatas. The implementation is currently a stub / not
 *          implemented yet beyond logging and pointer wiring.
 *
 * @par Français
 *          Vtable et conteneur de données du gestionnaire de threads.
 *          L'implémentation est pour l'instant un stub (journalisation et
 *          branchement des pointeurs uniquement).
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_THREADS_MANAGER_H_
#define _INC_THREADS_MANAGER_H_

#include "abyssal_engine/return_codes.h"

#ifdef __cplusplus
extern "C"
{
#endif

typedef struct AbyssalThreadsDatas AbyssalThreadsDatas;

/** Lifecycle callback on threads datas. / Callback de cycle de vie threads. */
typedef AbyssalReturnInfo (*ThreadsManagerFunction)(AbyssalThreadsDatas* datas);

/**
 * @brief   Threads manager function-pointer table.
 *
 * @par Français
 *          Table de pointeurs de fonctions du gestionnaire de threads.
 */
typedef struct AbyssalThreadsManager
{
	ThreadsManagerFunction initialize; /**< Prepare pool/state (stub). / Prépare le pool (stub). */
	ThreadsManagerFunction run;        /**< Runtime tick (stub). / Tick runtime (stub). */
	ThreadsManagerFunction shutdown;   /**< Stop workers (stub). / Arrêt workers (stub). */
	ThreadsManagerFunction clean;      /**< Free resources (stub). / Libération (stub). */
} AbyssalThreadsManager;

/**
 * @brief   Threads subsystem state held in AbyssalDatas.
 *
 * @par Français
 *          État du sous-système threads dans AbyssalDatas.
 */
typedef struct AbyssalThreadsDatas
{
	AbyssalThreadsManager threadsManager; /**< Owned vtable copy. / Copie de vtable. */
} AbyssalThreadsDatas;

/**
 * @brief   Wire lifecycle function pointers and store on datas.
 *
 * @par Français
 *          Branche les pointeurs de cycle de vie et stocke dans datas.
 *
 * @param[in,out] datas  Threads datas to initialize.
 * @return  Configured AbyssalThreadsManager by value.
 */
AbyssalThreadsManager abyssalThreadsManagerCreation(AbyssalThreadsDatas* datas);

#ifdef __cplusplus
}
#endif

#endif /* _INC_THREADS_MANAGER_H_ */
