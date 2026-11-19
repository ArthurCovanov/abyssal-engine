/**
 * @file    main.c
 * @brief   Generic engine demo executable (bin/main.exe).
 *
 * @details Thin client of libabyssal_engine: the whole behaviour of the
 *          executable (command line of docs/engine-contract.md, --help,
 *          --list-gpus, working directory = parent of bin/, window with the
 *          Vulkan triangle) lives in abyssal_engine_main().
 *
 * @par Français
 *          Exécutable de démonstration générique du moteur : simple client
 *          de libabyssal_engine ; tout le comportement est dans
 *          abyssal_engine_main().
 *
 * @note    Abyssal Engine
 */

#include "abyssal_engine/abyssal_engine_api.h"

/**
 * @brief   Program entry: delegate to the engine library.
 *
 * @param[in] argc  Argument count.
 * @param[in] argv  Argument vector (options of docs/engine-contract.md).
 * @return  0 success, 1 runtime failure, 2 command-line error.
 */
int main(int argc, char** argv)
{
	return abyssal_engine_main(argc, argv);
}
