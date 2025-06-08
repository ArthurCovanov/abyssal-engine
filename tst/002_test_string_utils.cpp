#include <e_libs/catch2/catch_amalgamated.hpp>
#include <string.h>
#include "c_utils.h"

TEST_CASE( "002.001: String array are computed (pass)", "[c_utils:string_utils]" )
{
	char strings_array_values[][100] = {"First", "Second", "Second", "Third"};
	//printf("%lli\n", sizeof(strings_array_values)/sizeof(strings_array_values[0]));
	size_t size = sizeof(strings_array_values)/sizeof(strings_array_values[0]);
	size_t i = 0;
	char** strings_array = (char**) malloc((size+1) * sizeof(char*));
	for(i = 0; i < size; i++)
	{
		strings_array[i] = (char*) malloc(sizeof(strings_array_values[i]) * sizeof(char));
		strcpy(strings_array[i], strings_array_values[i]);
	}
	strings_array[i] = NULL;
    REQUIRE( is_string_in_strings_array("First", strings_array, size) == 0 );
    REQUIRE( is_string_in_strings_array("Second", strings_array, size) == 1 );
    REQUIRE( is_string_in_strings_array("Third", strings_array, size) == 3 );
    REQUIRE( is_string_in_strings_array("Inexistant", strings_array, size) == -1 );
    REQUIRE( is_string_in_strings_array(NULL, strings_array, size) == -1 );
	for(i = 0; i < size; i++)
		free(strings_array[i]);
	free(strings_array);
}
