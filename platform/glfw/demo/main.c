/**
 * @file    main.c
 * @brief   Generic engine demo executable (bin/main.exe).
 *
 * @details Thin client of libabyssal_platform_glfw in engine-driven mode: the
 *          whole behaviour of the executable (command line of
 *          docs/engine-contract.md, --help, --list-gpus, working directory =
 *          parent of bin/, window, engine, OS loop) lives in
 *          abyssal_platform_glfw_run_app(). The demo brings its application:
 *          the rotating-triangle scene (demo/triangle_scene.c: simulation,
 *          pipeline, push constants angle/aspect, draw) given to the engine as
 *          callbacks, and its shader code (demo/shaders/triangle.vert and
 *          base.frag, compiled to res/shaders/<name>.spv by the Makefile /
 *          CMake with glslangValidator).
 *
 * @par Français
 *          Exécutable de démonstration générique : simple client de
 *          libabyssal_platform_glfw en mode piloté par l'engine ; la démo
 *          apporte sa scène (triangle tournant) sous forme de callbacks.
 *
 * @note    Abyssal Engine
 */

#include "platform_glfw.h"
#include "triangle_scene.h"

/**
 * @brief   Program entry: the scene callbacks, run by the PC platform runtime.
 *
 * @param[in] argc  Argument count.
 * @param[in] argv  Argument vector (options of docs/engine-contract.md).
 * @return  0 success, 1 runtime failure, 2 command-line error.
 */
int main(int argc, char** argv)
{
	triangle_scene scene;
	abyssal_engine_app app;
	abyssal_platform_glfw_app_desc desc;
	// Paths relative to platform/glfw (parent of bin/, the cwd when init runs) / chemins relatifs à platform/glfw
	// Step 0: the engine default (60 Hz), the run_app config leaves sim_step_ns at 0 / pas par défaut de l'engine
	triangle_scene_app(&scene, "res/shaders/triangle.vert.spv", "res/shaders/base.frag.spv", 0u, &app);
	desc.title = "Abyssal Engine demo";
	return abyssal_platform_glfw_run_app(argc, argv, &desc, &app);
}
