/**
 * @file    return_codes.c
 * @brief   Implement return-code stringification and AbyssalReturnInfo ctor.
 *
 * @details Expands the X-macro return/exception lists into a switch that
 *          yields description strings, and packs code+message+location into
 *          AbyssalReturnInfo for CREATE_RETURN_INFO.
 *
 * @par Français
 *          Implémente la conversion code->chaîne et le constructeur
 *          AbyssalReturnInfo. Déroule les listes X-macro en switch et
 *          renseigne message/fichier/ligne pour CREATE_RETURN_INFO.
 *
 * @note    Abyssal Engine
 */

#include "abyssal_engine/return_codes.h"

/**
 * @brief   Translate AbyssalReturnCode to a static description string.
 *
 * @par Français
 *          Traduit AbyssalReturnCode en chaîne de description statique.
 *
 * @param[in] code  Code to describe.
 * @return  Description string (static; do not free), or "Unknown error code".
 *
 * @warning Symbol is abyssalErrorCodeToString here; header declares
 *          abyssalReturnCodeToString. Comments-only; not renamed.
 * @warning After EXCEPTION cases, `#undef RETURN` is used instead of
 *          `#undef EXCEPTION` (pre-existing).
 */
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

/**
 * @brief   Construct AbyssalReturnInfo {code, message, file, line}.
 *
 * @par Français
 *          Construit AbyssalReturnInfo {code, message, file, line}.
 *
 * @param[in] code  Status code.
 * @param[in] file  Source file (__FILE__).
 * @param[in] line  Source line (__LINE__).
 * @return  Filled structure by value.
 */
AbyssalReturnInfo abyssalReturnInfo(AbyssalReturnCode code, char* file, int line)
{
	return (AbyssalReturnInfo){code, abyssalErrorCodeToString((const AbyssalReturnCode)code), file, line};
}
