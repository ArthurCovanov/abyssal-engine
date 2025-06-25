#include "abyssal_engine/return_codes.h"

char* abyssalErrorCodeToString(const AbyssalReturnCode code)
{
	switch(code)
	{
		#define RETURN(name, value, description) case name: return description;
			BASIC_RETURNS
		#undef RETURN
		#define EXCEPTION(name, description) case name: return description;
			BASIC_EXCEPTIONS
			MANAGERS_EXCEPTIONS
			LAYERS_EXCEPTIONS
			AUDIO_EXCEPTIONS
			GRAPHICS_EXCEPTIONS
		#undef RETURN
		default: return "Unknown error code";
	}
}

AbyssalReturnInfo abyssalReturnInfo(AbyssalReturnCode code, char* file, int line)
{
	return (AbyssalReturnInfo){code, abyssalErrorCodeToString((const AbyssalReturnCode)code), file, line};
}
