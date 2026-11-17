/**
 * @file    000_test_main.cpp
 * @brief   Catch2 main entry for the multi-file test suite.
 *
 * @details Defines `CATCH_CONFIG_MAIN` so Catch2 provides `main()`, and
 *          holds a placeholder TEST_CASE. Built via `bld/Makefile_tests`
 *          as `000_test_main.o` (TSTMAIN; currently commented out of the
 *          default TESTS list). Linked into `test.exe` with other cases.
 *          Run: `make test` -> `test.exe --success --order lex`.
 *
 * @par Français
 *          Point d'entrée Catch2 (`CATCH_CONFIG_MAIN`) pour la suite
 *          multi-fichiers, avec un TEST_CASE placeholder. Construit via
 *          `bld/Makefile_tests` en `000_test_main.o` (TSTMAIN, hors liste
 *          TESTS par défaut). Lié dans `test.exe`. Exécution : `make test`.
 *
 * @note    Abyssal Engine
 */

// In a Catch project with multiple files, dedicate one file to compile the
// source code of Catch itself and reuse the resulting object file for linking.

// Let Catch provide main():
#define CATCH_CONFIG_MAIN

#include <catch2/catch_amalgamated.hpp>

TEST_CASE( "000.000: All test cases reside in other .cpp files (empty)", "[multi-file:1]" ) {
}

// ^^^
// Normally no TEST_CASEs in this file.
// Here just to show there are two source files via option --list-tests.

// Compile & run (see also bld/Makefile_tests):
// - g++ -std=c++11 -Wall -I$(CATCH_SINGLE_INCLUDE) -c 020-TestCase-1.cpp
// - g++ -std=c++11 -Wall -I$(CATCH_SINGLE_INCLUDE) -o 020-TestCase TestCase-1.o 020-TestCase-2.cpp && 020-TestCase --success
//
// - cl -EHsc -I%CATCH_SINGLE_INCLUDE% -c 020-TestCase-1.cpp
// - cl -EHsc -I%CATCH_SINGLE_INCLUDE% -Fe020-TestCase.exe 020-TestCase-1.obj 020-TestCase-2.cpp && 020-TestCase --success

// Expected test case listing:
//
// prompt> 020-TestCase --list-tests *
// Matching test cases:
//   1: All test cases reside in other .cpp files (empty)
//       [multi-file:1]
//   2: Factorial of 0 is computed (fail)
//       [multi-file:2]
//   2: Factorials of 1 and higher are computed (pass)
//       [multi-file:2]
// 3 matching test cases
