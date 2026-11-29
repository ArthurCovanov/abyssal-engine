/**
 * @file    return_codes.h
 * @brief   AbyssalReturnCode enum, AbyssalReturnInfo and CREATE_RETURN_INFO.
 *
 * @details Aggregates BASIC_RETURNS / BASIC_EXCEPTIONS with X-macro lists from
 *          managers, layers, audio, graphics and engine exception headers into a
 *          single AbyssalReturnCode enum (new rows are only appended at the end,
 *          ENGINE_EXCEPTIONS, RESOURCES_EXCEPTIONS, GRAPHICS_DESCRIPTION_EXCEPTIONS,
 *          FRAME_EXCEPTIONS, then GPU_RESOURCE_EXCEPTIONS last). Helpers build and print AbyssalReturnInfo
 *          {code, message, file, line}.
 *
 * @par Français
 *          Enum AbyssalReturnCode, structure AbyssalReturnInfo et macro
 *          CREATE_RETURN_INFO. Agrège BASIC_RETURNS / BASIC_EXCEPTIONS et les
 *          listes X-macro managers/layers/audio/graphics.
 *
 * @note    Abyssal Engine
 */

#ifndef _RETURN_CODES_H_
#define _RETURN_CODES_H_

#include <stdio.h>

#include "core/exceptions/managers_exceptions.h"
#include "core/exceptions/layers_exceptions.h"
#include "core/exceptions/audio_exceptions.h"
#include "core/exceptions/graphic_exceptions.h"
#include "core/exceptions/engine_exceptions.h"
#include "core/exceptions/resources_exceptions.h"
#include "core/exceptions/graphics_description_exceptions.h"
#include "core/exceptions/frame_exceptions.h"
#include "core/exceptions/gpu_resource_exceptions.h"

/* Public header (installed): usable from C++ applications / utilisable depuis le C++ */
#ifdef __cplusplus
extern "C"
{
#endif

/** Basic success/error numeric returns. / Retours numériques de base. */
#define BASIC_RETURNS \
	RETURN(RETURN_SUCCESS, 0, "Success") \
	RETURN(RETURN_ERROR,   1, "Generic error")

/** Shared non-domain exceptions. / Exceptions communes hors domaine. */
#define BASIC_EXCEPTIONS \
	EXCEPTION(NULL_POINTER_EXCEPTION,      "Null pointer passed as an argument") \
	EXCEPTION(MEMORY_ALLOCATION_EXCEPTION, "Memory allocation failed") \
	EXCEPTION(INVALID_PARAMETER_EXCEPTION, "Invalid parameter") \
	EXCEPTION(FILE_NOT_FOUND_EXCEPTION,    "File not found") \
	EXCEPTION(EMPTY_DATAS_EXCEPTION,       "Empty datas error")

/**
 * @brief   Unified engine return / exception code.
 *
 * @par Français
 *          Code de retour / exception unifié du moteur.
 */
typedef enum
{
	#define RETURN(name, value, description) name = value,
		BASIC_RETURNS
	#undef RETURN
	#define EXCEPTION(name, description) name,
		BASIC_EXCEPTIONS
		MANAGERS_EXCEPTIONS
		LAYERS_EXCEPTIONS
		AUDIO_EXCEPTIONS
		GRAPHICS_EXCEPTIONS
		ENGINE_EXCEPTIONS
		RESOURCES_EXCEPTIONS
		GRAPHICS_DESCRIPTION_EXCEPTIONS
		FRAME_EXCEPTIONS
		GPU_RESOURCE_EXCEPTIONS
	#undef EXCEPTION
} AbyssalReturnCode;

/**
 * @brief   Rich return payload with source location.
 *
 * @par Français
 *          Charge utile de retour avec localisation source.
 */
typedef struct
{
	AbyssalReturnCode code; /**< Numeric / enum status. / Statut numérique / enum. */
	const char* message;    /**< Human-readable description. / Description lisible. */
	const char* file;       /**< Source file (__FILE__). / Fichier source. */
	int line;               /**< Source line (__LINE__). / Ligne source. */
} AbyssalReturnInfo;

/**
 * @brief   Map a return code to its English description string.
 *
 * @par Français
 *          Associe un code de retour à sa description anglaise.
 *
 * @param[in] code  Code to describe.
 * @return  Static description string (do not free), "Unknown error code"
 *          for a value outside the enum.
 */
const char* abyssalReturnCodeToString(const AbyssalReturnCode code);

/**
 * @brief   Build an AbyssalReturnInfo for code at file:line.
 *
 * @par Français
 *          Construit un AbyssalReturnInfo pour code à file:line.
 *
 * @param[in] code  Status code.
 * @param[in] file  Source file path string.
 * @param[in] line  Source line number.
 * @return  Filled AbyssalReturnInfo by value.
 */
AbyssalReturnInfo abyssalReturnInfo(AbyssalReturnCode code, const char* file, int line);

/** Capture code with current __FILE__/__LINE__. / Capture code avec __FILE__/__LINE__. */
#define CREATE_RETURN_INFO(code) \
	abyssalReturnInfo((code), __FILE__, __LINE__)

/** Print ReturnInfo to stderr. / Affiche ReturnInfo sur stderr. */
#define PRINT_EXCEPTION(ReturnInfo) \
	fprintf(stderr, "Error(%i) in %s:%i : %s\n", \
		(ReturnInfo).code, \
		(ReturnInfo).file, \
		(ReturnInfo).line, \
		(ReturnInfo).message)

#ifdef __cplusplus
}
#endif

#endif /* _RETURN_CODES_H_ */
