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

static void test_signatures(int* failures)
{
	/* Case 1: pipeline attachments {color_formats = {SWAPCHAIN}, count 1, depth NONE}
	== pass_signature_default() == zero attachments */
	{
		static const abyssal_engine_format swapchain_formats[1] = { ABYSSAL_FORMAT_SWAPCHAIN };
		abyssal_engine_pipeline_attachments_desc attachments;
		memset(&attachments, 0, sizeof(attachments));
		attachments.color_formats = swapchain_formats;
		attachments.color_attachment_count = 1u;
		attachments.depth_format = ABYSSAL_FORMAT_NONE;
		CHECK(pass_signature_of_pipeline(&attachments) == pass_signature_default(),
			"pipeline SWAPCHAIN+no depth == default");
	}

	/* Case 2: pipeline {count 0, depth D32_FLOAT} (depth-only) != default */
	{
		static const abyssal_engine_format depth_only_formats[1] = { ABYSSAL_FORMAT_D32_FLOAT };
		abyssal_engine_pipeline_attachments_desc attachments;
		memset(&attachments, 0, sizeof(attachments));
		attachments.color_formats = depth_only_formats;
		attachments.color_attachment_count = 0u;
		attachments.depth_format = ABYSSAL_FORMAT_D32_FLOAT;
		CHECK(pass_signature_of_pipeline(&attachments) != pass_signature_default(),
			"depth-only pipeline != default");
		{
			abyssal_engine_depth_target depth = depth_on(7);
			abyssal_engine_pass_desc pass;
			pass_target_info info = info_texture(7, ABYSSAL_FORMAT_D32_FLOAT, 16, 16);
			memset(&pass, 0, sizeof(pass));
			pass.depth = &depth;
			CHECK(pass_signature_of_pipeline(&attachments) == pass_signature_of_targets(&pass, &info),
				"depth-only pipeline == depth-only pass targets");
		}
	}

	/* Case 3a: one colour format (RGBA8_UNORM vs RGBA8_SRGB) */
	{
		static const abyssal_engine_format fmt_unorm[1] = { ABYSSAL_FORMAT_RGBA8_UNORM };
		static const abyssal_engine_format fmt_srgb[1] = { ABYSSAL_FORMAT_RGBA8_SRGB };
		CHECK(pass_signature_make(fmt_unorm, 1, ABYSSAL_FORMAT_NONE, 1) !=
			pass_signature_make(fmt_srgb, 1, ABYSSAL_FORMAT_NONE, 1),
			"RGBA8_UNORM vs RGBA8_SRGB differ");
	}

	/* Case 3b: colour order ({RGBA8, RGBA16F} vs {RGBA16F, RGBA8}) */
	{
		static const abyssal_engine_format order1[2] = { ABYSSAL_FORMAT_RGBA8_UNORM, ABYSSAL_FORMAT_RGBA16_FLOAT };
		static const abyssal_engine_format order2[2] = { ABYSSAL_FORMAT_RGBA16_FLOAT, ABYSSAL_FORMAT_RGBA8_UNORM };
		CHECK(pass_signature_make(order1, 2, ABYSSAL_FORMAT_NONE, 1) !=
			pass_signature_make(order2, 2, ABYSSAL_FORMAT_NONE, 1),
			"color order differs");
	}

	/* Case 3c: colour count ({RGBA8} vs {RGBA8, RGBA8}) */
	{
		static const abyssal_engine_format single[1] = { ABYSSAL_FORMAT_RGBA8_UNORM };
		static const abyssal_engine_format duo[2] = { ABYSSAL_FORMAT_RGBA8_UNORM, ABYSSAL_FORMAT_RGBA8_UNORM };
		CHECK(pass_signature_make(single, 1, ABYSSAL_FORMAT_NONE, 1) !=
			pass_signature_make(duo, 2, ABYSSAL_FORMAT_NONE, 1),
			"color count differs");
	}

	/* Case 3d: depth format (NONE vs D16 vs D32) */
	{
		static const abyssal_engine_format fmt_rgba8_1[1] = { ABYSSAL_FORMAT_RGBA8_UNORM };
		CHECK(pass_signature_make(fmt_rgba8_1, 1, ABYSSAL_FORMAT_NONE, 1) !=
			pass_signature_make(fmt_rgba8_1, 1, ABYSSAL_FORMAT_D16_UNORM, 1),
			"depth NONE vs D16 differ");
		CHECK(pass_signature_make(fmt_rgba8_1, 1, ABYSSAL_FORMAT_NONE, 1) !=
			pass_signature_make(fmt_rgba8_1, 1, ABYSSAL_FORMAT_D32_FLOAT, 1),
			"depth NONE vs D32 differ");
	}

	/* Case 3e: sample count (1 vs 2 in pass_signature_make) */
	{
		static const abyssal_engine_format fmt[1] = { ABYSSAL_FORMAT_RGBA8_UNORM };
		CHECK(pass_signature_make(fmt, 1, ABYSSAL_FORMAT_NONE, 1) !=
			pass_signature_make(fmt, 1, ABYSSAL_FORMAT_NONE, 2),
			"sample count 1 vs 2 differ");
	}

	/* Case 4: SWAPCHAIN vs BGRA8_SRGB differ */
	{
		static const abyssal_engine_format swapchain = ABYSSAL_FORMAT_SWAPCHAIN;
		static const abyssal_engine_format bgra_srgb = ABYSSAL_FORMAT_BGRA8_SRGB;
		CHECK(pass_signature_make(&swapchain, 1, ABYSSAL_FORMAT_NONE, 1) !=
			pass_signature_make(&bgra_srgb, 1, ABYSSAL_FORMAT_NONE, 1),
			"SWAPCHAIN vs BGRA8_SRGB differ");
	}

	/* Case 5: pipeline {RGBA16F, SWAPCHAIN}, depth D24_UNORM_S8_UINT
		== targets of a pass {texture RGBA16F, swapchain image}, depth texture D24_UNORM_S8_UINT */
	{
		/* Pipeline signature */
		static const abyssal_engine_format pipeline_formats[2] = {
				ABYSSAL_FORMAT_RGBA16_FLOAT, ABYSSAL_FORMAT_SWAPCHAIN
			};
		abyssal_engine_pipeline_attachments_desc pipeline_attachments;
		memset(&pipeline_attachments, 0, sizeof(pipeline_attachments));
		pipeline_attachments.color_formats = pipeline_formats;
		pipeline_attachments.color_attachment_count = 2u;
		pipeline_attachments.depth_format = ABYSSAL_FORMAT_D24_UNORM_S8_UINT;

		/* Targets signature - create pass description and resolved targets */
		{
			/* Pass description with 2 colour targets and a depth target */
			static const abyssal_engine_color_target colors[2] = {
				/* colour 0: RGBA16F texture */
				{
					.texture = { .id = 1u }, /* texture handle for RGBA16F */
					.load = ABYSSAL_LOAD_CLEAR,
						.store = ABYSSAL_STORE_KEEP,
						.clear = { 1.0f, 1.0f, 1.0f, 1.0f }
				},
				/* colour 1: swapchain image */
				{
					.texture = { .id = 0u }, /* 0 = swapchain image */
					.load = ABYSSAL_LOAD_CLEAR,
						.store = ABYSSAL_STORE_KEEP,
						.clear = { 1.0f, 1.0f, 1.0f, 1.0f }
				}
			};
			abyssal_engine_pass_desc pass;
			memset(&pass, 0, sizeof(pass));
			pass.colors = colors;
			pass.color_count = 2u;
			/* depth target: D24 texture */
			{
				static const abyssal_engine_depth_target depth = {
					.texture = { .id = 2u }, /* texture handle for D24 */
					.load = ABYSSAL_LOAD_CLEAR,
						.store = ABYSSAL_STORE_KEEP,
						.clear_depth = 1.0f,
						.clear_stencil = 0u
					};
				pass.depth = &depth;
			}

			/* Resolved target info - at least color_count + 1 entries */
			static pass_target_info infos[3];
			infos[0] = info_texture(1u, ABYSSAL_FORMAT_RGBA16_FLOAT, 64, 64);
			infos[0].swapchain = 0; /* it's a texture, not swapchain */
			infos[1] = info_swapchain(64, 64); /* swapchain image */
			infos[2] = info_texture(2u, ABYSSAL_FORMAT_D24_UNORM_S8_UINT, 64, 64);

			uint64_t sig_pipeline = pass_signature_of_pipeline(&pipeline_attachments);
			uint64_t sig_targets = pass_signature_of_targets(&pass, infos);
			CHECK(sig_pipeline == sig_targets,
				"pipeline {RGBA16F,SWAPCHAIN}+D24 == targets of same config");
		}
	}

	/* Case 6: 8 colours (ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS) with only the last one differing
		give different signatures (the high bits are used) */
	{
		abyssal_engine_format a[ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS];
		abyssal_engine_format b[ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS];
		uint32_t i = 0;
		for(i = 0; i < ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS; i++)
		{
			a[i] = ABYSSAL_FORMAT_RGBA8_UNORM;
			b[i] = ABYSSAL_FORMAT_RGBA8_UNORM;
		}
		b[ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS - 1u] = ABYSSAL_FORMAT_RGBA32_FLOAT;
		CHECK(pass_signature_make(a, ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS, ABYSSAL_FORMAT_NONE, 1) !=
			pass_signature_make(b, ABYSSAL_ENGINE_MAX_COLOR_ATTACHMENTS, ABYSSAL_FORMAT_NONE, 1),
			"8 colours with only the last differing give different signatures");
	}

	/* Case 7: pass_signature_make with color_count = MAX + 3 equals the same call with MAX
		(count clamped) */
	{
		static const abyssal_engine_format many_formats[11] = {
				ABYSSAL_FORMAT_RGBA8_UNORM, ABYSSAL_FORMAT_RGBA8_UNORM, ABYSSAL_FORMAT_RGBA8_UNORM, ABYSSAL_FORMAT_RGBA8_UNORM,
				ABYSSAL_FORMAT_RGBA8_UNORM, ABYSSAL_FORMAT_RGBA8_UNORM, ABYSSAL_FORMAT_RGBA8_UNORM, ABYSSAL_FORMAT_RGBA8_UNORM,
				ABYSSAL_FORMAT_RGBA8_UNORM, ABYSSAL_FORMAT_RGBA8_UNORM, ABYSSAL_FORMAT_RGBA8_UNORM
			};
		static const abyssal_engine_format eight_formats[8] = {
				ABYSSAL_FORMAT_RGBA8_UNORM, ABYSSAL_FORMAT_RGBA8_UNORM, ABYSSAL_FORMAT_RGBA8_UNORM, ABYSSAL_FORMAT_RGBA8_UNORM,
				ABYSSAL_FORMAT_RGBA8_UNORM, ABYSSAL_FORMAT_RGBA8_UNORM, ABYSSAL_FORMAT_RGBA8_UNORM, ABYSSAL_FORMAT_RGBA8_UNORM
			};
		CHECK(pass_signature_make(many_formats, 11, ABYSSAL_FORMAT_NONE, 1) ==
			pass_signature_make(eight_formats, 8, ABYSSAL_FORMAT_NONE, 1),
			"count clamped: MAX+3 == MAX");
	}
}

int main(void)
{
	int failures = 0;
	test_shape_accepts(&failures);
	test_shape_refusals(&failures);
	test_targets_accepts(&failures);
	test_targets_refusals(&failures);
	test_signature_default(&failures);
	test_signatures(&failures);
	if(0 != failures)
	{
		fprintf(stderr, "049 pass description: %d failure(s)\n", failures);
		return 1;
	}
	printf("049 pass description: OK\n");
	return 0;
}
