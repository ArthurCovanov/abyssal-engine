/**
 * @file    managers_exceptions.h
 * @brief   X-macro exception list for resources and threads managers.
 *
 * @details Defines MANAGERS_EXCEPTIONS consumed by return_codes.h when
 *          building AbyssalReturnCode.
 *
 * @par Français
 *          Liste X-macro d'exceptions pour les gestionnaires ressources et
 *          threads. MANAGERS_EXCEPTIONS est consommé par return_codes.h.
 *
 * @note    Abyssal Engine
 */

#ifndef _MANAGERS_EXCEPTION_H_
#define _MANAGERS_EXCEPTION_H_

/** Manager-domain exception enumerators + messages. / Exceptions des managers + messages. */
#define MANAGERS_EXCEPTIONS \
	EXCEPTION(RESOURCES_MANAGER_EXCEPTION, "Failed to init the resources manager") \
	EXCEPTION(THREADS_MANAGER_EXCEPTION,   "Failed to init the threads manager")

#endif /* _MANAGERS_EXCEPTION_H_ */
