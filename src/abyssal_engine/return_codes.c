#include "abyssal_engine/return_codes.h"

char* abyssalErrorCodeToString(const AbyssalReturnCode code)
{
	switch (code)
	{
		#define RETURN(name, value, description) case name: return description;
			CORE_RETURNS
		#undef RETURN
		/*case RETURN_SUCCESS:              return "Success";
		case RETURN_ERROR:                return "Generic error";*/
		#define EXCEPTION(name, description) case name: return description;
			CORE_EXCEPTIONS
			AUDIO_EXCEPTIONS
			GRAPHICS_EXCEPTIONS
		#undef RETURN
		/*case NULL_POINTER_EXCEPTION:      return "Null pointer passed as an argument";
		case MEMORY_ALLOCATION_EXCEPTION: return "Memory allocation failed";
		case INVALID_PARAMETER_EXCEPTION: return "Invalid parameter";
		case FILE_NOT_FOUND_EXCEPTION:    return "File not found";
		case EMPTY_DATAS_EXCEPTION:       return "Empty datas error";*/
		default: return "Unknown error code";
	}
}

AbyssalReturnInfo abyssalReturnInfo(AbyssalReturnCode code, char* file, int line)
{
	return (AbyssalReturnInfo){code, abyssalErrorCodeToString((const AbyssalReturnCode)code), file, line};
}