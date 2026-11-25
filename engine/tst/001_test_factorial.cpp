/**
 * @file    001_test_factorial.cpp
 * @brief   Catch2 sample: recursive factorial assertions.
 *
 * @details Classic Catch multi-file example adapted for Abyssal. Provides
 *          `Factorial` and a TEST_CASE for n >= 1. Built via
 *          `bld/Makefile_tests` into `001_test_factorial.o` and linked in
 *          `test.exe`. `main()` comes from Catch (or 000_test_main when
 *          enabled). Run: `make test`.
 *
 * @par Français
 *          Exemple Catch multi-fichiers : `Factorial` et TEST_CASE pour
 *          n >= 1. Construit via `bld/Makefile_tests` en
 *          `001_test_factorial.o`, lié dans `test.exe`. Exécution :
 *          `make test`.
 *
 * @note    Abyssal Engine
 */

#include <catch2/catch_amalgamated.hpp>

/**
 * @brief   Compute factorial of @p number (recursive; 0 path is wrong).
 *
 * @par Français
 *          Calcule la factorielle de @p number (récursif ; cas 0 incorrect).
 *
 * @param[in] number  Non-negative integer input.
 * @return  Factorial value (note: Factorial(0) returns 0, not 1).
 *
 * @warning Intentionally fails for 0 (returns number when <= 1).
 * @warning Échoue volontairement pour 0 (retourne number si <= 1).
 */
int Factorial( int number ) {
   return number <= 1 ? number : Factorial( number - 1 ) * number;  // fail
// return number <= 1 ? 1      : Factorial( number - 1 ) * number;  // pass
}

/*TEST_CASE( "2: Factorial of 0 is 1 (fail)", "[multi-file:2]" ) {
    REQUIRE( Factorial(0) == 1 );
}*/

TEST_CASE( "001.000: Factorials of 1 and higher are computed (pass)", "[factorial]" ) {
    REQUIRE( Factorial(1) == 1 );
    REQUIRE( Factorial(2) == 2 );
    REQUIRE( Factorial(3) == 6 );
    REQUIRE( Factorial(10) == 3628800 );
}

// Compile: see 001_test_factorial.cpp

// Expected compact output (all assertions):
//
// prompt> 001_test_factorial --reporter compact --success
// 001_test_factorial.cpp:13: failed: Factorial(0) == 1 for: 0 == 1
// 001_test_factorial.cpp:17: passed: Factorial(1) == 1 for: 1 == 1
// 001_test_factorial.cpp:18: passed: Factorial(2) == 2 for: 2 == 2
// 001_test_factorial.cpp:19: passed: Factorial(3) == 6 for: 6 == 6
// 001_test_factorial.cpp:20: passed: Factorial(10) == 3628800 for: 3628800 (0x375f00) == 3628800 (0x375f00)
// Failed 1 test case, failed 1 assertion.
