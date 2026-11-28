/**
 * @file    049_test_pass_description.c
 * @brief   Unit tests of the pure pass description checks and target
 *          signatures (rendering/description/pass_description.h / .c, API v14).
 *
 * @details Linked with pass_description.c, texture_description.c and
 *          return_codes.c only: no Vulkan, no engine instance, no allocation.
 *          One function per rule group; every refusal asserts the EXACT status.
 *
 * @par Français
 *          Tests unitaires des contrôles purs des passes et des signatures de
 *          cibles : statuts exacts, sans Vulkan ni allocation.
 *
 * @note    Abyssal Engine
 */

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "core/return_codes.h"
#include "rendering/description/pass_description.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/* ------------------------------------------------------------------ */
/* Helpers                                                              */
/* ------------------------------------------------------------------ */

/** A colour target on texture id (0 = swapchain), cleared and stored. */
static abyssal_engine_color_target color_on(uint64_t id)
{
	abyssal_engine_color_target target;
	memset(&target, 0, sizeof(target));
	target.texture.id = id;
	target.load = ABYSSAL_LOAD_CLEAR;
	target.store = ABYSSAL_STORE_KEEP;
	target.clear[3] = 1.0f;
	return target;
}

/** A depth target on texture id, cleared to 1, stored. */
static abyssal_engine_depth_target depth_on(uint64_t id)
{
	abyssal_engine_depth_target target;
	memset(&target, 0, sizeof(target));
	target.texture.id = id;
	target.load = ABYSSAL_LOAD_CLEAR;
	target.store = ABYSSAL_STORE_KEEP;
	target.clear_depth = 1.0f;
	return target;
}

/** A resolved render target texture: found, ready, RENDER_TARGET | SAMPLED, size w x h. */
static pass_target_info info_texture(uint64_t id, abyssal_engine_format format, uint32_t w, uint32_t h)
{
	pass_target_info info;
	memset(&info, 0, sizeof(info));
	info.id = id;
	info.format = format;
	info.usage = ABYSSAL_TEXTURE_USAGE_RENDER_TARGET | ABYSSAL_TEXTURE_USAGE_SAMPLED;
	info.width = w;
	info.height = h;
	info.unready_status = RETURN_SUCCESS;
	info.found = 1;
	info.ready = 1;
	return info;
}

/** The resolved swapchain image of size w x h. */
static pass_target_info info_swapchain(uint32_t w, uint32_t h)
{
	pass_target_info info;
	memset(&info, 0, sizeof(info));
	info.format = ABYSSAL_FORMAT_SWAPCHAIN;
	info.width = w;
	info.height = h;
	info.swapchain = 1;
	info.found = 1;
	info.ready = 1;
	return info;
}

/* ------------------------------------------------------------------ */
/* pass_desc_check                                                      */
/* ------------------------------------------------------------------ */

static void test_shape_accepts(int* failures)
{
	abyssal_engine_color_target colors[ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS];
	abyssal_engine_depth_target depth = depth_on(9);
	abyssal_engine_pass_desc pass;
	uint32_t i = 0;
	for(i = 0; i < ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS; i++)
		colors[i] = color_on(i + 1u);
	memset(&pass, 0, sizeof(pass));
	pass.colors = colors;
	pass.color_count = 1;
	CHECK(RETURN_SUCCESS == pass_desc_check(&pass), "one render target");
	pass.color_count = ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS;
	pass.depth = &depth;
	CHECK(RETURN_SUCCESS == pass_desc_check(&pass), "max colours + depth");
	pass.colors = NULL;
	pass.color_count = 0;
	CHECK(RETURN_SUCCESS == pass_desc_check(&pass), "depth only, colors NULL");
	CHECK(NULL_POINTER_EXCEPTION == pass_desc_check(NULL), "NULL pass");
}

static void test_shape_refusals(int* failures)
{
	static const float bad_clear_depth[4] = { -0.0001f, 1.0001f, NAN, INFINITY };
	abyssal_engine_color_target colors[ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS + 1u];
	abyssal_engine_depth_target depth = depth_on(9);
	abyssal_engine_pass_desc pass;
	uint32_t i = 0;
	for(i = 0; i < ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS + 1u; i++)
		colors[i] = color_on(i + 1u);
	memset(&pass, 0, sizeof(pass));
	pass.colors = colors;
	pass.color_count = 1;

	/* colour count: MAX accepted, MAX + 1 refused */
	pass.color_count = ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS + 1u;
	CHECK(GRAPHICS_PASS_EXCEPTION == pass_desc_check(&pass), "colour count MAX + 1");
	pass.color_count = ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS;
	CHECK(RETURN_SUCCESS == pass_desc_check(&pass), "colour count MAX accepted");
	pass.color_count = 1;

	/* colours NULL with one colour */
	pass.colors = NULL;
	CHECK(GRAPHICS_PASS_EXCEPTION == pass_desc_check(&pass), "colors NULL with one colour");
	pass.colors = colors;

	/* no target at all */
	pass.color_count = 0;
	pass.depth = NULL;
	CHECK(GRAPHICS_PASS_EXCEPTION == pass_desc_check(&pass), "no colour and no depth");
	pass.color_count = 1;

	/* load / store operations below their COUNT */
	colors[0].load = ABYSSAL_LOAD_COUNT;
	CHECK(GRAPHICS_PASS_EXCEPTION == pass_desc_check(&pass), "colour load COUNT");
	colors[0].load = ABYSSAL_LOAD_KEEP;
	CHECK(RETURN_SUCCESS == pass_desc_check(&pass), "colour load KEEP on a render target");
	colors[0].load = ABYSSAL_LOAD_DONT_CARE;
	CHECK(RETURN_SUCCESS == pass_desc_check(&pass), "colour load DONT_CARE on a render target");
	colors[0].load = ABYSSAL_LOAD_CLEAR;
	colors[0].store = ABYSSAL_STORE_COUNT;
	CHECK(GRAPHICS_PASS_EXCEPTION == pass_desc_check(&pass), "colour store COUNT");
	colors[0].store = ABYSSAL_STORE_DONT_CARE;
	CHECK(RETURN_SUCCESS == pass_desc_check(&pass), "colour store DONT_CARE on a render target");
	colors[0].store = ABYSSAL_STORE_KEEP;
	pass.depth = &depth;
	depth.load = ABYSSAL_LOAD_COUNT;
	CHECK(GRAPHICS_PASS_EXCEPTION == pass_desc_check(&pass), "depth load COUNT");
	depth.load = ABYSSAL_LOAD_KEEP;
	CHECK(RETURN_SUCCESS == pass_desc_check(&pass), "depth load KEEP");
	depth.load = ABYSSAL_LOAD_CLEAR;
	depth.store = ABYSSAL_STORE_COUNT;
	CHECK(GRAPHICS_PASS_EXCEPTION == pass_desc_check(&pass), "depth store COUNT");
	depth.store = ABYSSAL_STORE_DONT_CARE;
	CHECK(RETURN_SUCCESS == pass_desc_check(&pass), "depth store DONT_CARE");
	depth.store = ABYSSAL_STORE_KEEP;

	/* depth clear value: finite and in [0, 1] when cleared */
	for(i = 0; i < 4; i++)
	{
		depth.clear_depth = bad_clear_depth[i];
		CHECK(GRAPHICS_PASS_EXCEPTION == pass_desc_check(&pass), "clear depth outside [0, 1] or not finite");
	}
	depth.clear_depth = 0.0f;
	CHECK(RETURN_SUCCESS == pass_desc_check(&pass), "clear depth 0 accepted");
	depth.clear_depth = 1.0f;
	CHECK(RETURN_SUCCESS == pass_desc_check(&pass), "clear depth 1 accepted");
	depth.load = ABYSSAL_LOAD_KEEP;
	depth.clear_depth = 2.0f;
	CHECK(RETURN_SUCCESS == pass_desc_check(&pass), "clear depth ignored when depth is not cleared");
	depth.load = ABYSSAL_LOAD_CLEAR;
	depth.clear_depth = 1.0f;

	/* swapchain colour: at most one, stored */
	colors[0] = color_on(0);
	colors[1] = color_on(0);
	pass.color_count = 2;
	pass.depth = NULL;
	CHECK(GRAPHICS_PASS_EXCEPTION == pass_desc_check(&pass), "two swapchain colour targets");
	pass.color_count = 1;
	colors[0].store = ABYSSAL_STORE_DONT_CARE;
	CHECK(GRAPHICS_PASS_EXCEPTION == pass_desc_check(&pass), "swapchain target with store DONT_CARE");
	colors[0].store = ABYSSAL_STORE_KEEP;
	colors[0].load = ABYSSAL_LOAD_KEEP;
	CHECK(RETURN_SUCCESS == pass_desc_check(&pass), "swapchain target with load KEEP accepted");

	/* depth must name a texture */
	colors[0] = color_on(1);
	depth = depth_on(0);
	pass.depth = &depth;
	CHECK(GRAPHICS_PASS_EXCEPTION == pass_desc_check(&pass), "depth target with texture id 0");
	depth = depth_on(9);
	pass.depth = NULL;

	/* pass_desc_is_default */
	memset(&pass, 0, sizeof(pass));
	colors[0] = color_on(0);
	colors[1] = color_on(5);
	CHECK(1 == pass_desc_is_default(NULL), "default: NULL pass");
	pass.colors = colors;
	pass.color_count = 1;
	CHECK(1 == pass_desc_is_default(&pass), "default: one swapchain CLEAR/KEEP, no depth");
	colors[0].load = ABYSSAL_LOAD_KEEP;
	CHECK(0 == pass_desc_is_default(&pass), "not default: swapchain load KEEP");
	colors[0].load = ABYSSAL_LOAD_CLEAR;
	pass.depth = &depth;
	CHECK(0 == pass_desc_is_default(&pass), "not default: with a depth");
	pass.depth = NULL;
	colors[0] = color_on(5);
	CHECK(0 == pass_desc_is_default(&pass), "not default: one render target");
	colors[0] = color_on(0);
	pass.color_count = 2;
	colors[1] = color_on(5);
	CHECK(0 == pass_desc_is_default(&pass), "not default: swapchain + render target");

	/* pass_target_count */
	memset(&pass, 0, sizeof(pass));
	colors[0] = color_on(1);
	colors[1] = color_on(2);
	colors[2] = color_on(3);
	pass.colors = colors;
	pass.color_count = 3;
	pass.depth = &depth;
	CHECK(4u == pass_target_count(&pass), "three colours + depth: 4 targets");
	pass.colors = NULL;
	pass.color_count = 0;
	CHECK(1u == pass_target_count(&pass), "no colour + depth: 1 target");
	pass.depth = NULL;
	pass.colors = colors;
	pass.color_count = 2;
	CHECK(2u == pass_target_count(&pass), "two colours, no depth: 2 targets");
}

/* ------------------------------------------------------------------ */
/* pass_targets_check                                                   */
/* ------------------------------------------------------------------ */

static void test_targets_accepts(int* failures)
{
	abyssal_engine_color_target colors[2];
	abyssal_engine_depth_target depth = depth_on(3);
	abyssal_engine_pass_desc pass;
	pass_target_info infos[3];
	uint32_t w = 0;
	uint32_t h = 0;
	colors[0] = color_on(0);
	colors[1] = color_on(2);
	pass.colors = colors;
	pass.color_count = 2;
	pass.depth = &depth;
	infos[0] = info_swapchain(64, 32);
	infos[1] = info_texture(2, ABYSSAL_FORMAT_RGBA16_FLOAT, 64, 32);
	infos[2] = info_texture(3, ABYSSAL_FORMAT_D32_FLOAT, 64, 32);
	CHECK(RETURN_SUCCESS == pass_targets_check(&pass, infos, 4, &w, &h), "swapchain + render target + depth");
	CHECK(64u == w && 32u == h, "size of the targets");
}

/* ------------------------------------------------------------------ */
/* Signatures                                                           */
/* ------------------------------------------------------------------ */

static void test_signature_default(int* failures)
{
	abyssal_engine_pipeline_attachments_desc attachments;
	memset(&attachments, 0, sizeof(attachments));
	CHECK(pass_signature_default() == pass_signature_of_pipeline(&attachments), "zero attachments = default pass");
	CHECK(pass_desc_is_default(NULL), "NULL pass is the default pass");
}

int main(void)
{
	int failures = 0;
	test_shape_accepts(&failures);
	test_shape_refusals(&failures);
	test_targets_accepts(&failures);
	test_signature_default(&failures);
	if(0 != failures)
	{
		fprintf(stderr, "049 pass description: %d failure(s)\n", failures);
		return 1;
	}
	printf("049 pass description: OK\n");
	return 0;
}
