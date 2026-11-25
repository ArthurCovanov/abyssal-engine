/**
 * @file    main.c
 * @brief   Generic engine demo executable (bin/main.exe).
 *
 * @details Thin client of libabyssal_platform_glfw: the whole behaviour of the
 *          executable (command line of docs/engine-contract.md, --help,
 *          --list-gpus, working directory = parent of bin/, window with the
 *          Vulkan triangle) lives in abyssal_platform_glfw_main(). The demo
 *          only brings its shader code: demo/shaders/triangle.vert and
 *          base.frag, compiled to res/shaders/<name>.spv by the Makefile /
 *          CMake (glslangValidator).
 *
 * @par Français
 *          Exécutable de démonstration générique : simple client de
 *          libabyssal_platform_glfw ; tout le comportement est dans
 *          abyssal_platform_glfw_main().
 *
 * @note    Abyssal Engine
 */

#include "platform_glfw.h"

/**
 * @brief   Program entry: delegate to the PC platform runtime.
 *
 * @param[in] argc  Argument count.
 * @param[in] argv  Argument vector (options of docs/engine-contract.md).
 * @return  0 success, 1 runtime failure, 2 command-line error.
 */
int main(int argc, char** argv)
{
	abyssal_platform_glfw_app app;
	app.title = "Abyssal Engine demo";
	app.vertex_shader_path = "res/shaders/triangle.vert.spv";   // relative to platform/glfw (parent of bin/)
	app.fragment_shader_path = "res/shaders/base.frag.spv";
	return abyssal_platform_glfw_main(argc, argv, &app);
}
