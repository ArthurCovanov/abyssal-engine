// 020-TestCase-2.cpp

// main() provided by Catch in file 020-TestCase-1.cpp.

#include <catch2/catch.hpp>
#include "c_utils.h"

TEST_CASE( "002: String array are computed (pass)", "[multi-file:2]" ) {
	char strings[100][100] = {"First", "Second", "Third"};
	char searched_1[] = "First";
    //REQUIRE( is_string_in_strings_array(searched_1, (char**)strings, 3) == 1 );
}