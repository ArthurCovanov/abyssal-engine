#ifndef RETURN_CODES_H
#define RETURN_CODES_H

#include <stdio.h>

#define RETURN_CORE \
	RETURN(RETURN_SUCCESS, 0) \
	RETURN(RETURN_ERROR, 1)

#define EXCEPTIONS_CORE \
	EXCEPTION(NULL_POINTER_EXCEPTION) \
	EXCEPTION(MEMORY_ALLOCATION_EXCEPTION) \
	EXCEPTION(INVALID_PARAMETER_EXCEPTION) \
	EXCEPTION(FILE_NOT_FOUND_EXCEPTION) \
	EXCEPTION(EMPTY_DATAS_EXCEPTION)

#define EXCEPTIONS_GRAPHICS \
	EXCEPTION(GRAPHICS_INIT_EXCEPTION) \
	EXCEPTION(GRAPHICS_RENDER_EXCEPTION)

typedef enum
{
	#define RETURN(name, value) name = value,
	RETURN_CORE
	#undef RETURN
	#define EXCEPTION(name) name,
	EXCEPTIONS_CORE
	EXCEPTIONS_GRAPHICS
	#undef EXCEPTION
} AbyssalReturnCode;

typedef struct
{
	AbyssalReturnCode code;
	char* message;
	//const char* context; // Nom de la fonction ou fichier
	char* file;
	int line;
} AbyssalReturnInfo;

// Fonctions pour obtenir une description textuelle d'un code d'erreur
const char* abyssalReturnCodeToString(const AbyssalReturnCode code);

AbyssalReturnInfo abyssalReturnInfo(AbyssalReturnCode code, /*const char* context, */char* file, int line);
#define CREATE_RETURN_INFO(code) \
	abyssalReturnInfo((code), __FILE__, __LINE__)

#define PRINT_EXCEPTION(ReturnInfo) \
	fprintf(stderr, "Error(%i) in %s:%i : %s\n", \
		(ReturnInfo).code, \
		(ReturnInfo).file, \
		(ReturnInfo).line, \
		(ReturnInfo).message)

/*#define CREATE_RETURN_INFO(code, context) \
	abyssalReturnInfo((code), (context), __FILE__, __LINE__)*/
// Usage :
// AbyssalReturnInfo info = abyssalReturnInfo(NULL_POINTER_ERROR, "graphic_engine_init");
// printf("Error [%i]: %s (in %s[%i])\n", error.code, error.message, error.file, error.line);

#endif // RETURN_CODES_H