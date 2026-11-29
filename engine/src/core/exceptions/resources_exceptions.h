/**
 * @file    resources_exceptions.h
 * @brief   X-macro exception list of the resource manager (resources/).
 *
 * @details Aggregated by core/return_codes.h AFTER ENGINE_EXCEPTIONS, so every
 *          existing AbyssalReturnCode keeps its numeric value. New rows are
 *          only ever appended at the end of this table.
 *
 * @par Français
 *          Liste X-macro des exceptions du gestionnaire de ressources,
 *          agrégée par return_codes.h APRÈS ENGINE_EXCEPTIONS : les valeurs
 *          existantes ne bougent pas ; on n'ajoute qu'en fin de table.
 *
 * @note    Abyssal Engine
 */

#ifndef RESOURCES_EXCEPTIONS_H
#define RESOURCES_EXCEPTIONS_H

/** Resource manager exception enumerators + messages. / Exceptions du gestionnaire de ressources + messages. */
#define RESOURCES_EXCEPTIONS \
	EXCEPTION(RESOURCE_INVALID_HANDLE_EXCEPTION,    "Resource handle invalid, stale or out of range") \
	EXCEPTION(RESOURCE_REFCOUNT_EXCEPTION,          "Resource reference count underflow (double release)") \
	EXCEPTION(RESOURCE_UNDECLARED_EXCEPTION,        "Resource not declared in the asset registry") \
	EXCEPTION(RESOURCE_TYPE_EXCEPTION,              "Resource type unknown or mismatched") \
	EXCEPTION(RESOURCE_TABLE_FULL_EXCEPTION,        "Resource table full") \
	EXCEPTION(RESOURCE_DECODE_EXCEPTION,            "Resource decoding failed") \
	EXCEPTION(RESOURCE_DEPENDENCY_CYCLE_EXCEPTION,  "Resource dependency cycle or depth limit") \
	EXCEPTION(RESOURCE_NOT_READY_EXCEPTION,         "Resource not loaded yet")

#endif /* RESOURCES_EXCEPTIONS_H */
