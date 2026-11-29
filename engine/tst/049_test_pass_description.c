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
/* pass_targets_check refusals: one broken rule per case, rule order    */
/* ------------------------------------------------------------------ */

static void test_targets_refusals(int* failures)
{
	abyssal_engine_color_target colors[2];
	abyssal_engine_depth_target depth = depth_on(3);
	abyssal_engine_pass_desc pass;
	pass_target_info infos[3];
	pass_target_info base[3];
	uint32_t w = 0;
	uint32_t h = 0;
	colors[0] = color_on(0);
	colors[1] = color_on(2);
	pass.colors = colors;
	pass.color_count = 2;
	pass.depth = &depth;
	base[0] = info_swapchain(64, 32);
	base[1] = info_texture(2, ABYSSAL_FORMAT_RGBA16_FLOAT, 64, 32);
	base[2] = info_texture(3, ABYSSAL_FORMAT_D32_FLOAT, 64, 32);
	infos[0] = base[0];
	infos[1] = base[1];
	infos[2] = base[2];

	/* Resolution: found, ready, usage, format class (colour 1 = texture 2) */
	infos[1].found = 0;
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == pass_targets_check(&pass, infos, 4, &w, &h), "colour texture not found");
	infos[1] = base[1];

	infos[1].ready = 0;
	infos[1].unready_status = MEMORY_BUDGET_EXCEEDED_EXCEPTION;
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == pass_targets_check(&pass, infos, 4, &w, &h), "colour not ready, budget status");
	infos[1].unready_status = RETURN_SUCCESS;
	CHECK(GRAPHICS_RESOURCE_UNREADY_EXCEPTION == pass_targets_check(&pass, infos, 4, &w, &h), "colour not ready, no status");
	infos[1] = base[1];

	infos[1].usage = ABYSSAL_TEXTURE_USAGE_SAMPLED;
	CHECK(GRAPHICS_PASS_EXCEPTION == pass_targets_check(&pass, infos, 4, &w, &h), "colour without RENDER_TARGET usage");
	infos[1] = base[1];

	infos[1].format = ABYSSAL_FORMAT_D16_UNORM;
	CHECK(GRAPHICS_PASS_EXCEPTION == pass_targets_check(&pass, infos, 4, &w, &h), "colour with a depth format");
	infos[1] = base[1];

	infos[2].format = ABYSSAL_FORMAT_RGBA8_UNORM;
	CHECK(GRAPHICS_PASS_EXCEPTION == pass_targets_check(&pass, infos, 4, &w, &h), "depth with a colour format");
	infos[2] = base[2];

	/* Same texture named twice */
	depth.texture.id = 2;
	infos[2] = info_texture(2, ABYSSAL_FORMAT_D32_FLOAT, 64, 32);
	CHECK(GRAPHICS_PASS_EXCEPTION == pass_targets_check(&pass, infos, 4, &w, &h), "depth names colour texture 2");
	depth = depth_on(3);
	infos[2] = base[2];

	colors[0] = color_on(2);
	infos[0] = info_texture(2, ABYSSAL_FORMAT_RGBA16_FLOAT, 64, 32);
	CHECK(GRAPHICS_PASS_EXCEPTION == pass_targets_check(&pass, infos, 4, &w, &h), "two colours both texture 2");
	colors[0] = color_on(0);
	infos[0] = base[0];

	/* Sizes */
	infos[1] = info_texture(2, ABYSSAL_FORMAT_RGBA16_FLOAT, 64, 33);
	CHECK(GRAPHICS_PASS_EXCEPTION == pass_targets_check(&pass, infos, 4, &w, &h), "colour texture 64x33");
	infos[1] = base[1];

	infos[2] = info_texture(3, ABYSSAL_FORMAT_D32_FLOAT, 63, 32);
	CHECK(GRAPHICS_PASS_EXCEPTION == pass_targets_check(&pass, infos, 4, &w, &h), "depth 63x32");
	infos[2] = base[2];

	/* max_color_attachments: boundary, 2 accepted, 1 refused */
	CHECK(RETURN_SUCCESS == pass_targets_check(&pass, infos, 2, &w, &h), "two colours, max 2 accepted");
	CHECK(GRAPHICS_PASS_EXCEPTION == pass_targets_check(&pass, infos, 1, &w, &h), "two colours, max 1 refused");

	/* Order: resolution before sizes, targets in order */
	infos[1] = info_texture(2, ABYSSAL_FORMAT_RGBA16_FLOAT, 64, 33);
	infos[2].found = 0;
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == pass_targets_check(&pass, infos, 4, &w, &h), "depth not found before size mismatch");
	infos[1] = base[1];
	infos[1].ready = 0;
	infos[1].unready_status = MEMORY_BUDGET_EXCEEDED_EXCEPTION;
	CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == pass_targets_check(&pass, infos, 4, &w, &h), "colour 1 not ready before depth not found");
	infos[1] = base[1];
	infos[2] = base[2];

	/* NULL out pointers */
	CHECK(RETURN_SUCCESS == pass_targets_check(&pass, infos, 4, NULL, NULL), "NULL width and height");

	/* Depth-only pass: size from the depth, max 0 accepted */
	pass.colors = NULL;
	pass.color_count = 0;
	infos[0] = info_texture(3, ABYSSAL_FORMAT_D32_FLOAT, 32, 16);
	w = 0;
	h = 0;
	CHECK(RETURN_SUCCESS == pass_targets_check(&pass, infos, 0, &w, &h), "depth-only pass, max 0");
	CHECK(32u == w && 16u == h, "depth-only pass size");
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
	test_targets_accepts(&failures);
	test_targets_refusals(&failures);
	test_signature_default(&failures);
	if(0 != failures)
	{
		fprintf(stderr, "049 pass description: %d failure(s)\n", failures);
		return 1;
	}
	printf("049 pass description: OK\n");
	return 0;
}
