/**
 * @file    android_demo_app.c
 * @brief   The demo application of the Android build: the rotating-triangle
 *          scene, given to the engine through abyssal_android_app (engine API
 *          v10 callbacks).
 *
 * @details Same scene as the PC demo (platform/glfw/demo/triangle_scene.c)
 *          and the apps: init loads the two SPIR-V assets (shaders/<name>.spv,
 *          compiled by Gradle from the demo GLSL) and creates the pipeline
 *          (VERTEX push constants {float angle; float aspect;}); update runs
 *          one fixed step (Back / Escape -> quit, Space / Enter on a keyboard);
 *          render records one pass (clear colour, bind, push, draw 3);
 *          shutdown destroys the pipeline and frees the scene. The scene is
 *          allocated by abyssal_android_app (no global state).
 *
 * @par Français
 *          L'application de démo du build Android : la scène du triangle
 *          tournant, donnée à l'engine via abyssal_android_app.
 *
 * @note    Abyssal Engine
 */

#include <stdlib.h>
#include <string.h>

#include <android/log.h>

#include "android_app.h"
#include "android_assets.h"

#define DEMO_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "AbyssalDemo", __VA_ARGS__)
#define DEMO_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "AbyssalDemo", __VA_ARGS__)

/** A quarter turn per second, in fractions of a turn (2^32 = one turn). */
#define TURN_Q32_PER_SECOND 0x40000000ull
#define DEMO_COLOR_COUNT 4u

static const float k_clear_colors[DEMO_COLOR_COUNT][4] = {
	{ 0.00f, 0.00f, 0.00f, 1.0f },
	{ 0.05f, 0.05f, 0.20f, 1.0f },
	{ 0.15f, 0.02f, 0.02f, 1.0f },
	{ 0.02f, 0.12f, 0.05f, 1.0f },
};

/** SPIR-V assets (generated at build time from the demo GLSL, see app/build.gradle.kts). */
static const android_shader_asset k_demo_shaders[2] = {
	{ ABYSSAL_SHADER_STAGE_VERTEX, "shaders/triangle.vert.spv", "main" },
	{ ABYSSAL_SHADER_STAGE_FRAGMENT, "shaders/base.frag.spv", "main" }
};

typedef struct demo_scene
{
	AAssetManager* assets;
	abyssal_engine_graphics_pipeline pipeline;
	uint64_t tick;
	uint32_t angle_q32, previous_angle_q32;
	int32_t speed_q32_per_step;
	uint32_t color_index;
	uint32_t paused;
	uint64_t render_errors;
} demo_scene;

static abyssal_engine_status demo_init(void* user, abyssal_engine* engine)
{
	demo_scene* scene = (demo_scene*)user;
	// triangle.vert: layout(push_constant) uniform Push { float angle; float aspect; }
	const abyssal_engine_push_constant_range push_range = { ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0u, 8u };
	abyssal_engine_shader_desc shaders[2];
	abyssal_engine_graphics_pipeline_desc desc;
	abyssal_engine_status status = android_assets_load_shaders(scene->assets, k_demo_shaders, 2u, shaders);
	if(RETURN_SUCCESS != status)
	{
		DEMO_LOGE("loading shaders failed: %s", abyssal_engine_status_string(status));
		return status;
	}
	memset(&desc, 0, sizeof(desc));
	desc.shaders = shaders;
	desc.shader_count = 2u;
	desc.layout.push_constant_ranges = &push_range;
	desc.layout.push_constant_range_count = 1u;
	// vertex_input / state / attachments zero: gl_VertexIndex only, default states, one swapchain colour attachment
	// vertex_input / state / attachments à zéro : gl_VertexIndex seulement, états par défaut, un attachment swapchain
	status = abyssal_engine_create_graphics_pipeline(engine, &desc, &(scene->pipeline));
	android_assets_free_shaders(shaders, 2u); // the engine copied them / l'engine les a copiés
	if(RETURN_SUCCESS != status)
		DEMO_LOGE("graphics pipeline refused: %s", abyssal_engine_status_string(status));
	return status;
}

static void demo_update(void* user, abyssal_engine* engine, const abyssal_engine_step_info* step)
{
	demo_scene* scene = (demo_scene*)user;
	uint32_t i = 0;
	for(i = 0; i < step->input_count; i++)
	{
		const abyssal_engine_event* ev = &(step->inputs[i]);
		if(ABYSSAL_EV_KEY_DOWN != ev->type || ev->data.key.repeat)
			continue;
		if(ABYSSAL_KEY_ESCAPE == ev->data.key.key)
			abyssal_engine_request_quit(engine);
		else if(ABYSSAL_KEY_SPACE == ev->data.key.key)
			scene->paused = !scene->paused;
		else if(ABYSSAL_KEY_ENTER == ev->data.key.key)
			scene->color_index = (scene->color_index + 1u) % DEMO_COLOR_COUNT;
	}
	scene->previous_angle_q32 = scene->angle_q32;
	if(!scene->paused)
		scene->angle_q32 += (uint32_t)scene->speed_q32_per_step;
	scene->tick++;
}

static void demo_render(void* user, abyssal_engine* engine, abyssal_engine_acquired_frame* frame, float alpha)
{
	demo_scene* scene = (demo_scene*)user;
	const double turn_to_rad = 6.283185307179586 / 4294967296.0;
	const int32_t delta = (int32_t)(scene->angle_q32 - scene->previous_angle_q32);
	abyssal_engine_color_target target;
	abyssal_engine_pass_desc pass;
	abyssal_engine_cmd* cmd = NULL;
	uint32_t width = 0, height = 0;
	float push[2];
	(void)engine;
	abyssal_engine_frame_extent(frame, &width, &height);
	push[0] = (float)(((double)scene->previous_angle_q32 + (double)alpha * (double)delta) * turn_to_rad);
	push[1] = (0u < height) ? (float)width / (float)height : 1.0f;
	memset(&target, 0, sizeof(target));
	target.load = ABYSSAL_LOAD_CLEAR;
	target.store = ABYSSAL_STORE_KEEP;
	memcpy(target.clear, k_clear_colors[scene->color_index % DEMO_COLOR_COUNT], sizeof(target.clear));
	memset(&pass, 0, sizeof(pass));
	pass.colors = &target;
	pass.color_count = 1u;
	if(RETURN_SUCCESS != abyssal_engine_pass_begin(frame, &pass, &cmd))
	{
		scene->render_errors++;
		return;
	}
	abyssal_engine_cmd_bind_pipeline(cmd, scene->pipeline);
	abyssal_engine_cmd_push_constants(cmd, ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0u, sizeof(push), push);
	abyssal_engine_cmd_draw(cmd, 3u, 1u, 0u, 0u);
	if(RETURN_SUCCESS != abyssal_engine_pass_end(cmd))
		scene->render_errors++;
}

static void demo_shutdown(void* user, abyssal_engine* engine)
{
	demo_scene* scene = (demo_scene*)user;
	(void)abyssal_engine_destroy_graphics_pipeline(engine, scene->pipeline);
	DEMO_LOGI("scene: steps=%llu render_errors=%llu", (unsigned long long)scene->tick, (unsigned long long)scene->render_errors);
	free(scene);
}

abyssal_engine_status abyssal_android_app(const abyssal_android_context* context, abyssal_engine_app* app)
{
	demo_scene* scene = NULL;
	if(NULL == context || NULL == app)
		return NULL_POINTER_EXCEPTION;
	scene = (demo_scene*)calloc(1u, sizeof(*scene));
	if(NULL == scene)
		return MEMORY_ALLOCATION_EXCEPTION;
	scene->assets = context->assets;
	// Default engine step (60 Hz): a quarter turn per second / pas par défaut de l'engine
	scene->speed_q32_per_step = (int32_t)((TURN_Q32_PER_SECOND * 16666667ull) / 1000000000ull);
	memset(app, 0, sizeof(*app));
	app->user = scene;
	app->init = demo_init;
	app->update = demo_update;
	app->render = demo_render;
	app->shutdown = demo_shutdown;
	return RETURN_SUCCESS;
}
