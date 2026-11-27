/**
 * @file    main.c
 * @brief   Generic engine demo executable (bin/main.exe).
 *
 * @details Thin client of libabyssal_platform_glfw: the whole behaviour of the
 *          executable (command line of docs/engine-contract.md, --help,
 *          --list-gpus, working directory = parent of bin/, window with the
 *          Vulkan triangle) lives in abyssal_platform_glfw_main(). The demo
 *          only brings its shader code (demo/shaders/triangle.vert and
 *          base.frag, compiled to res/shaders/<name>.spv by the Makefile /
 *          CMake with glslangValidator) and the pipeline layout of those
 *          shaders: one VERTEX push constant range of 8 bytes (angle,
 *          aspect), no descriptor set.
 *
 * @par Français
 *          Exécutable de démonstration générique : simple client de
 *          libabyssal_platform_glfw ; tout le comportement est dans
 *          abyssal_platform_glfw_main().
 *
 * @note    Abyssal Engine
 */

#include <string.h>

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
	// Paths relative to platform/glfw (parent of bin/) / chemins relatifs à platform/glfw
	const abyssal_platform_glfw_shader_file shaders[] = {
		{ ABYSSAL_SHADER_STAGE_VERTEX, "res/shaders/triangle.vert.spv", "main" },
		{ ABYSSAL_SHADER_STAGE_FRAGMENT, "res/shaders/base.frag.spv", "main" }
	};
	// triangle.vert: layout(push_constant) uniform Push { float angle; float aspect; }
	const abyssal_engine_push_constant_range push_ranges[] = {
		{ ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0, 8 }
	};
	abyssal_platform_glfw_app app;
	memset(&app, 0, sizeof(app));
	app.title = "Abyssal Engine demo";
	app.shaders = shaders;
	app.shader_count = (uint32_t)(sizeof(shaders) / sizeof(shaders[0]));
	app.pipeline.layout.push_constant_ranges = push_ranges;
	app.pipeline.layout.push_constant_range_count = (uint32_t)(sizeof(push_ranges) / sizeof(push_ranges[0]));
	// app.pipeline.vertex_input stays zero: triangle.vert reads no vertex attribute (gl_VertexIndex only)
	// app.pipeline.vertex_input reste à zéro : triangle.vert ne lit aucun attribut (gl_VertexIndex seulement)
	// app.pipeline.state and .attachments stay zero: default states (triangle list, fill, back-face culling, clockwise,
	// no depth, no blending, 1 sample), one swapchain colour attachment
	// app.pipeline.state et .attachments restent à zéro : états par défaut (liste de triangles, remplissage, culling arrière, horaire, sans profondeur ni blend, 1 échantillon)
	return abyssal_platform_glfw_main(argc, argv, &app);
}
