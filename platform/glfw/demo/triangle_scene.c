/**
 * @file    triangle_scene.c
 * @brief   The rotating-triangle scene of the application (see triangle_scene.h).
 *
 * @par Français
 *          La scène du triangle tournant de l'application (voir triangle_scene.h).
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <string.h>

#include "platform_glfw.h"

#include "triangle_scene.h"

/** A quarter turn per second, in fractions of a turn (2^32 = one turn). */
#define TURN_Q32_PER_SECOND 0x40000000ull
/** Default fixed step of the engine (60 Hz) when the config leaves it 0. */
#define DEFAULT_STEP_NS 16666667ull

static const float k_clear_colors[TRIANGLE_SCENE_COLOR_COUNT][4] = {
	{ 0.00f, 0.00f, 0.00f, 1.0f },  /* black */
	{ 0.05f, 0.05f, 0.20f, 1.0f },  /* abyssal blue */
	{ 0.15f, 0.02f, 0.02f, 1.0f },  /* dark red */
	{ 0.02f, 0.12f, 0.05f, 1.0f },  /* dark green */
};

/** Rotation per step for a quarter turn per second, integer only. */
static int32_t default_speed(uint64_t step_ns)
{
	uint64_t q = (TURN_Q32_PER_SECOND * step_ns) / 1000000000ull;
	if(0u == q)
		q = 1u;
	if(q > (uint64_t)INT32_MAX / 4u)
		q = (uint64_t)INT32_MAX / 4u;
	return (int32_t)q;
}

/** Reaction to one press (key down without repeat, or pad button down). */
static void on_press(triangle_scene* scene, abyssal_engine* engine, int faster, int slower, int pause, int next_color, int quit)
{
	const int32_t base = default_speed(scene->step_ns);
	const int32_t delta = (base / 4 > 0) ? base / 4 : 1;
	const int32_t limit = base * 4;
	if(faster && scene->speed_q32_per_step <= limit - delta)
		scene->speed_q32_per_step += delta;
	if(slower && scene->speed_q32_per_step >= -limit + delta)
		scene->speed_q32_per_step -= delta;
	if(pause)
		scene->paused = !scene->paused;
	if(next_color)
		scene->color_index = (scene->color_index + 1u) % TRIANGLE_SCENE_COLOR_COUNT;
	if(quit)
		abyssal_engine_request_quit(engine);
}

static abyssal_engine_status scene_init(void* user, abyssal_engine* engine)
{
	triangle_scene* scene = (triangle_scene*)user;
	const abyssal_platform_glfw_shader_file files[2] = {
		{ ABYSSAL_SHADER_STAGE_VERTEX, scene->vertex_path, "main" },
		{ ABYSSAL_SHADER_STAGE_FRAGMENT, scene->fragment_path, "main" }
	};
	// triangle.vert: layout(push_constant) uniform Push { float angle; float aspect; }
	const abyssal_engine_push_constant_range push_range = { ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0u, 8u };
	abyssal_engine_shader_desc shaders[2];
	abyssal_engine_graphics_pipeline_desc desc;

	abyssal_engine_status status = abyssal_platform_glfw_load_shaders(files, 2u, shaders);
	if(RETURN_SUCCESS != status)
	{
		fprintf(stderr, "Error: unable to load the shaders %s, %s (%s)\n", scene->vertex_path, scene->fragment_path,
		        abyssal_engine_status_string(status));
		return status;
	}
	memset(&desc, 0, sizeof(desc));
	desc.shaders = shaders;
	desc.shader_count = 2u;
	desc.layout.push_constant_ranges = &push_range;
	desc.layout.push_constant_range_count = 1u;
	// vertex_input zero: the vertex shader reads no attribute (gl_VertexIndex only)
	// vertex_input à zéro : le vertex shader ne lit aucun attribut (gl_VertexIndex seulement)
	// state / attachments zero: default states (triangle list, fill, back-face culling, clockwise, no depth,
	// no blending, 1 sample), one swapchain colour attachment
	// state / attachments à zéro : états par défaut, un attachment couleur swapchain
	status = abyssal_engine_create_graphics_pipeline(engine, &desc, &(scene->pipeline));
	// The engine copied the description and the SPIR-V / l'engine a copié la description et le SPIR-V
	abyssal_platform_glfw_free_shaders(shaders, 2u);
	if(RETURN_SUCCESS != status)
		fprintf(stderr, "Error: graphics pipeline refused (%s)\n", abyssal_engine_status_string(status));
	return status;
}

static void scene_update(void* user, abyssal_engine* engine, const abyssal_engine_step_info* step)
{
	triangle_scene* scene = (triangle_scene*)user;
	uint32_t i = 0;
	for(i = 0; i < step->input_count; i++)
	{
		const abyssal_engine_event* ev = &(step->inputs[i]);
		if(ABYSSAL_EV_KEY_DOWN == ev->type && !ev->data.key.repeat)
		{
			const uint32_t key = ev->data.key.key;
			on_press(scene, engine, ABYSSAL_KEY_RIGHT == key, ABYSSAL_KEY_LEFT == key, ABYSSAL_KEY_SPACE == key,
			         ABYSSAL_KEY_ENTER == key, ABYSSAL_KEY_ESCAPE == key);
		}
		else if(ABYSSAL_EV_GAMEPAD_BUTTON_DOWN == ev->type)
		{
			const uint32_t button = ev->data.gamepad_button.button;
			on_press(scene, engine, ABYSSAL_PAD_DPAD_RIGHT == button, ABYSSAL_PAD_DPAD_LEFT == button, ABYSSAL_PAD_START == button,
			         ABYSSAL_PAD_A == button, ABYSSAL_PAD_BACK == button);
		}
	}
	scene->previous_angle_q32 = scene->angle_q32;
	if(!scene->paused)
		scene->angle_q32 += (uint32_t)scene->speed_q32_per_step; // unsigned wrap = modulo one turn / modulo un tour
	scene->tick++;
}

static void scene_render(void* user, abyssal_engine* engine, abyssal_engine_acquired_frame* frame, float alpha)
{
	triangle_scene* scene = (triangle_scene*)user;
	const double turn_to_rad = 6.283185307179586 / 4294967296.0;
	abyssal_engine_color_target target;
	abyssal_engine_pass_desc pass;
	abyssal_engine_cmd* cmd = NULL;
	uint32_t width = 0, height = 0;
	float push[2];
	(void)engine;

	// Interpolate between the last two steps, the short way across the wrap
	// Interpolation entre les deux derniers pas, par le plus court chemin
	const int32_t delta = (int32_t)(scene->angle_q32 - scene->previous_angle_q32);
	push[0] = (float)(((double)scene->previous_angle_q32 + (double)alpha * (double)delta) * turn_to_rad);
	abyssal_engine_frame_extent(frame, &width, &height);
	push[1] = (0u < height) ? (float)width / (float)height : 1.0f;

	memset(&target, 0, sizeof(target));
	target.load = ABYSSAL_LOAD_CLEAR;
	target.store = ABYSSAL_STORE_KEEP;
	memcpy(target.clear, k_clear_colors[scene->color_index % TRIANGLE_SCENE_COLOR_COUNT], sizeof(target.clear));
	memset(&pass, 0, sizeof(pass));
	pass.colors = &target;   // the swapchain image (texture {0}) / l'image de la swapchain
	pass.color_count = 1u;

	// The pass sets the viewport and the scissor to the whole image / la passe règle viewport et scissor sur l'image
	if(RETURN_SUCCESS != abyssal_engine_pass_begin(frame, &pass, &cmd))
	{
		scene->render_errors++;
		return;
	}
	abyssal_engine_cmd_bind_pipeline(cmd, scene->pipeline);
	abyssal_engine_cmd_push_constants(cmd, ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0u, sizeof(push), push);
	abyssal_engine_cmd_draw(cmd, 3u, 1u, 0u, 0u);
	// First command error of the pass (also returned by the frame) / première erreur de commande de la passe
	if(RETURN_SUCCESS != abyssal_engine_pass_end(cmd))
		scene->render_errors++;
}

static void scene_shutdown(void* user, abyssal_engine* engine)
{
	triangle_scene* scene = (triangle_scene*)user;
	(void)abyssal_engine_destroy_graphics_pipeline(engine, scene->pipeline);
	printf("Scene: steps=%llu state_hash=%016llx render_errors=%llu\n", (unsigned long long)scene->tick,
	       (unsigned long long)triangle_scene_hash(scene), (unsigned long long)scene->render_errors);
	fflush(stdout);
}

void triangle_scene_app(triangle_scene* scene, const char* vertex_path, const char* fragment_path, uint64_t step_ns,
                        abyssal_engine_app* app)
{
	memset(scene, 0, sizeof(*scene));
	scene->step_ns = (0u != step_ns) ? step_ns : DEFAULT_STEP_NS;
	scene->speed_q32_per_step = default_speed(scene->step_ns);
	scene->vertex_path = vertex_path;
	scene->fragment_path = fragment_path;
	memset(app, 0, sizeof(*app));
	app->user = scene;
	app->init = scene_init;
	app->update = scene_update;
	app->render = scene_render;
	app->shutdown = scene_shutdown;
}

uint64_t triangle_scene_hash(const triangle_scene* scene)
{
	// Field by field: no padding byte enters the hash / champ par champ : aucun octet de bourrage
	const uint64_t fields[7] = { scene->tick, scene->step_ns, scene->angle_q32, scene->previous_angle_q32,
	                             (uint64_t)(uint32_t)scene->speed_q32_per_step, scene->color_index, scene->paused };
	const unsigned char* bytes = (const unsigned char*)fields;
	uint64_t hash = 14695981039346656037ull;
	size_t i = 0;
	for(i = 0; i < sizeof(fields); i++)
	{
		hash ^= bytes[i];
		hash *= 1099511628211ull;
	}
	return hash;
}
