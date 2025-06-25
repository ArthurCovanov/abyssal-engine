#ifndef _RETURN_CODES_H_
#define _RETURN_CODES_H_

#include <stdio.h>

#include "abyssal_engine/managers_exceptions.h"
#include "abyssal_engine/layers_exceptions.h"
#include "abyssal_engine/audio_engine/audio_exceptions.h"
#include "abyssal_engine/graphic_engine/graphic_exceptions.h"

#define BASIC_RETURNS \
	RETURN(RETURN_SUCCESS, 0, "Success") \
	RETURN(RETURN_ERROR,   1, "Generic error")

#define BASIC_EXCEPTIONS \
	EXCEPTION(NULL_POINTER_EXCEPTION,      "Null pointer passed as an argument") \
	EXCEPTION(MEMORY_ALLOCATION_EXCEPTION, "Memory allocation failed") \
	EXCEPTION(INVALID_PARAMETER_EXCEPTION, "Invalid parameter") \
	EXCEPTION(FILE_NOT_FOUND_EXCEPTION,    "File not found") \
	EXCEPTION(EMPTY_DATAS_EXCEPTION,       "Empty datas error")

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
	#undef EXCEPTION
} AbyssalReturnCode;

typedef struct
{
	AbyssalReturnCode code;
	char* message;
	char* file;
	int line;
} AbyssalReturnInfo;

// Fonctions pour obtenir une description textuelle d'un code d'erreur
const char* abyssalReturnCodeToString(const AbyssalReturnCode code);

AbyssalReturnInfo abyssalReturnInfo(AbyssalReturnCode code, char* file, int line);
#define CREATE_RETURN_INFO(code) \
	abyssalReturnInfo((code), __FILE__, __LINE__)

#define PRINT_EXCEPTION(ReturnInfo) \
	fprintf(stderr, "Error(%i) in %s:%i : %s\n", \
		(ReturnInfo).code, \
		(ReturnInfo).file, \
		(ReturnInfo).line, \
		(ReturnInfo).message)

#endif // _RETURN_CODES_H_
