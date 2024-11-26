#include "abyssal_engine/return_codes.h"

char* abyssalErrorCodeToString(const AbyssalReturnCode code)
{
	switch (code)
	{
		case RETURN_SUCCESS:              return "Success";
		case RETURN_ERROR:                return "Generic error";
		case NULL_POINTER_EXCEPTION:      return "Null pointer passed as argument";
		case MEMORY_ALLOCATION_EXCEPTION: return "Memory allocation failed";
		case INVALID_PARAMETER_EXCEPTION: return "Invalid parameter";
		case FILE_NOT_FOUND_EXCEPTION:    return "File not found";
		case EMPTY_DATAS_EXCEPTION:       return "Empty data error";
		default:                          return "Unknown error code";
	}
}

AbyssalReturnInfo abyssalReturnInfo(AbyssalReturnCode code, /*const char* context, */char* file, int line)
{
	return (AbyssalReturnInfo){code, abyssalErrorCodeToString((const AbyssalReturnCode)code), /*context, */file, line};
}