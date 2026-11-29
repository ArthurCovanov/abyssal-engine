/**
 * @file    043_test_texture_sampler_description.c
 * @brief   Unit tests of the pure texture and sampler description checks
 *          (rendering/description/texture_description.h / .c and
 *          rendering/description/sampler_description.h / .c).
 *
 * @details Linked with texture_description.c and sampler_description.c only: no
 *          Vulkan, no engine instance, no allocation. Covers texel sizes, depth
 *          formats, mip chains and level extents, every validate rule with its
 *          exact status and boundaries, the device checks, byte counts, region
 *          resolution (overflow included), and the sampler rules (enums, floats,
 *          anisotropy, LOD range, bias, device feature, effective anisotropy).
 *
 * @par Français
 *          Tests unitaires des contrôles purs des descriptions de textures et de
 *          samplers : une règle par cas, statuts exacts, sans Vulkan ni allocation.
 *
 * @note    Abyssal Engine
 */

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "core/return_codes.h"
#include "rendering/description/sampler_description.h"
#include "rendering/description/texture_description.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

#define ALL_FEATURES (TEXTURE_FEATURE_SAMPLED | TEXTURE_FEATURE_FILTER_LINEAR | TEXTURE_FEATURE_BLIT_SRC | \
                      TEXTURE_FEATURE_BLIT_DST | TEXTURE_FEATURE_TRANSFER_DST)

/* ------------------------------------------------------------------ */
/* Helpers                                                              */
/* ------------------------------------------------------------------ */

/* A valid 4x4 RGBA8 sampled texture, full chain, no generated mips. */
static abyssal_engine_texture_desc tex_ok(void)
{
	abyssal_engine_texture_desc d;
	memset(&d, 0, sizeof(d));
	d.format = ABYSSAL_FORMAT_RGBA8_UNORM;
	d.width = 4u;
	d.height = 4u;
	d.mip_levels = ABYSSAL_TEXTURE_MIP_FULL_CHAIN;
	d.usage = ABYSSAL_TEXTURE_USAGE_SAMPLED;
	d.generate_mips = 0u;
	return d;
}

static texture_device_caps caps_make(uint32_t max_dim, uint32_t features)
{
	texture_device_caps c;
	uint32_t i = 0u;
	c.max_dimension_2d = max_dim;
	for(i = 0u; i < (uint32_t)ABYSSAL_FORMAT_COUNT; i++)
		c.format_features[i] = features;
	return c;
}

static abyssal_engine_sampler_desc samp_ok(void)
{
	abyssal_engine_sampler_desc s;
	memset(&s, 0, sizeof(s));
	return s;
}

static abyssal_engine_texture_region reg(uint32_t mip, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
	abyssal_engine_texture_region r;
	r.mip_level = mip;
	r.x = x;
	r.y = y;
	r.width = w;
	r.height = h;
	return r;
}

static int region_equals(const abyssal_engine_texture_region* a, uint32_t mip, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
	return a->mip_level == mip && a->x == x && a->y == y && a->width == w && a->height == h;
}

/* ------------------------------------------------------------------ */
/* Texel size, depth, mip chain, level extents                          */
/* ------------------------------------------------------------------ */

static void test_texel_sizes(int* failures)
{
	CHECK(4u == texture_format_texel_size(ABYSSAL_FORMAT_RGBA8_UNORM), "RGBA8_UNORM texel 4");
	CHECK(4u == texture_format_texel_size(ABYSSAL_FORMAT_RGBA8_SRGB), "RGBA8_SRGB texel 4");
	CHECK(8u == texture_format_texel_size(ABYSSAL_FORMAT_RGBA16_FLOAT), "RGBA16_FLOAT texel 8");
	CHECK(4u == texture_format_texel_size(ABYSSAL_FORMAT_R32_FLOAT), "R32_FLOAT texel 4");
	CHECK(4u == texture_format_texel_size(ABYSSAL_FORMAT_D32_FLOAT), "D32_FLOAT texel 4");
	CHECK(4u == texture_format_texel_size(ABYSSAL_FORMAT_D24_UNORM_S8_UINT), "D24_UNORM_S8_UINT texel 4");
	CHECK(2u == texture_format_texel_size(ABYSSAL_FORMAT_D16_UNORM), "D16_UNORM texel 2");
	CHECK(1u == texture_format_texel_size(ABYSSAL_FORMAT_R8_UNORM), "R8_UNORM texel 1");
	CHECK(2u == texture_format_texel_size(ABYSSAL_FORMAT_RG8_UNORM), "RG8_UNORM texel 2");
	CHECK(4u == texture_format_texel_size(ABYSSAL_FORMAT_BGRA8_UNORM), "BGRA8_UNORM texel 4");
	CHECK(4u == texture_format_texel_size(ABYSSAL_FORMAT_BGRA8_SRGB), "BGRA8_SRGB texel 4");
	CHECK(16u == texture_format_texel_size(ABYSSAL_FORMAT_RGBA32_FLOAT), "RGBA32_FLOAT texel 16");
	CHECK(0u == texture_format_texel_size(ABYSSAL_FORMAT_SWAPCHAIN), "SWAPCHAIN texel 0");
	CHECK(0u == texture_format_texel_size(ABYSSAL_FORMAT_COUNT), "COUNT texel 0");
	CHECK(0u == texture_format_texel_size((abyssal_engine_format)99), "out of range texel 0");
}

static void test_depth(int* failures)
{
	CHECK(1 == texture_format_is_depth(ABYSSAL_FORMAT_D32_FLOAT), "D32_FLOAT is depth");
	CHECK(1 == texture_format_is_depth(ABYSSAL_FORMAT_D24_UNORM_S8_UINT), "D24_UNORM_S8_UINT is depth");
	CHECK(1 == texture_format_is_depth(ABYSSAL_FORMAT_D16_UNORM), "D16_UNORM is depth");
	CHECK(0 == texture_format_is_depth(ABYSSAL_FORMAT_SWAPCHAIN), "SWAPCHAIN not depth");
	CHECK(0 == texture_format_is_depth(ABYSSAL_FORMAT_RGBA8_UNORM), "RGBA8_UNORM not depth");
	CHECK(0 == texture_format_is_depth(ABYSSAL_FORMAT_RGBA8_SRGB), "RGBA8_SRGB not depth");
	CHECK(0 == texture_format_is_depth(ABYSSAL_FORMAT_RGBA16_FLOAT), "RGBA16_FLOAT not depth");
	CHECK(0 == texture_format_is_depth(ABYSSAL_FORMAT_R32_FLOAT), "R32_FLOAT not depth");
	CHECK(0 == texture_format_is_depth(ABYSSAL_FORMAT_R8_UNORM), "R8_UNORM not depth");
	CHECK(0 == texture_format_is_depth(ABYSSAL_FORMAT_RG8_UNORM), "RG8_UNORM not depth");
	CHECK(0 == texture_format_is_depth(ABYSSAL_FORMAT_BGRA8_UNORM), "BGRA8_UNORM not depth");
	CHECK(0 == texture_format_is_depth(ABYSSAL_FORMAT_BGRA8_SRGB), "BGRA8_SRGB not depth");
	CHECK(0 == texture_format_is_depth(ABYSSAL_FORMAT_RGBA32_FLOAT), "RGBA32_FLOAT not depth");
	CHECK(0 == texture_format_is_depth(ABYSSAL_FORMAT_COUNT), "COUNT not depth");
	CHECK(0 == texture_format_is_depth((abyssal_engine_format)99), "out of range not depth");
}

static void test_full_mip_count(int* failures)
{
	CHECK(1u == texture_full_mip_count(1u, 1u), "1x1 -> 1 level");
	CHECK(2u == texture_full_mip_count(2u, 1u), "2x1 -> 2 levels");
	CHECK(2u == texture_full_mip_count(3u, 3u), "3x3 -> 2 levels");
	CHECK(11u == texture_full_mip_count(1024u, 1u), "1024x1 -> 11 levels");
	CHECK(15u == texture_full_mip_count(16384u, 16384u), "16384x16384 -> 15 levels");
	CHECK(2u == texture_full_mip_count(1u, 2u), "1x2 -> 2 levels (height is the long side)");
	CHECK(0u == texture_full_mip_count(0u, 5u), "0xN -> 0");
	CHECK(0u == texture_full_mip_count(5u, 0u), "Nx0 -> 0");
	CHECK(0u == texture_full_mip_count(0u, 0u), "0x0 -> 0");
	CHECK(3u == texture_full_mip_count(4u, 4u), "4x4 -> 3 levels");
	CHECK(5u == texture_full_mip_count(16u, 1u), "16x1 -> 5 levels");
}

static void test_mip_count(int* failures)
{
	abyssal_engine_texture_desc d = tex_ok();
	d.width = 1024u;
	d.height = 1u;
	d.mip_levels = ABYSSAL_TEXTURE_MIP_FULL_CHAIN;
	CHECK(11u == texture_mip_count(&d), "full chain of 1024x1 -> 11");
	d.mip_levels = 3u;
	CHECK(3u == texture_mip_count(&d), "explicit 3 levels -> 3");
	d.width = 4u;
	d.height = 4u;
	d.mip_levels = 0u;
	CHECK(3u == texture_mip_count(&d), "4x4 full chain -> 3");
}

static void test_level_extent(int* failures)
{
	CHECK(1024u == texture_level_extent(1024u, 0u), "level 0 is the size");
	CHECK(512u == texture_level_extent(1024u, 1u), "level 1 halves");
	CHECK(1u == texture_level_extent(1024u, 10u), "level 10 of 1024 is 1");
	CHECK(1u == texture_level_extent(1024u, 11u), "level 11 of 1024 clamps to 1");
	CHECK(1u == texture_level_extent(1024u, 31u), "level 31 clamps to 1");
	CHECK(1u == texture_level_extent(1024u, 32u), "level 32 is 1 (no shift)");
	CHECK(1u == texture_level_extent(1024u, 40u), "level 40 is 1 (no shift)");
	CHECK(1u == texture_level_extent(0x80000000u, 31u), "2^31 at level 31 is 1");
	CHECK(2u == texture_level_extent(0x80000000u, 30u), "2^31 at level 30 is 2");
	CHECK(1u == texture_level_extent(3u, 1u), "3 at level 1 is 1");
	CHECK(1u == texture_level_extent(5u, 2u), "5 at level 2 is 1");
	CHECK(2u == texture_level_extent(5u, 1u), "5 at level 1 is 2");
}

/* ------------------------------------------------------------------ */
/* texture_desc_validate                                                 */
/* ------------------------------------------------------------------ */

static void test_validate_accepts(int* failures)
{
	abyssal_engine_texture_desc d = tex_ok();
	uint32_t f = 0u;

	CHECK(RETURN_SUCCESS == texture_desc_validate(&d), "valid 4x4 RGBA8 sampled");

	d.width = 1u;
	d.height = 1u;
	CHECK(RETURN_SUCCESS == texture_desc_validate(&d), "1x1 full chain accepted");
	d.mip_levels = 1u;
	CHECK(RETURN_SUCCESS == texture_desc_validate(&d), "1x1 explicit 1 level accepted");
	d.mip_levels = 0u;
	d.generate_mips = 0u;

	d.width = TEXTURE_DESC_MAX_DIMENSION;
	d.height = 1u;
	CHECK(RETURN_SUCCESS == texture_desc_validate(&d), "width == MAX_DIMENSION accepted");
	d.width = 1u;
	d.height = TEXTURE_DESC_MAX_DIMENSION;
	CHECK(RETURN_SUCCESS == texture_desc_validate(&d), "height == MAX_DIMENSION accepted");

	d.width = 1024u;
	d.height = 1u;
	d.mip_levels = 11u;
	CHECK(RETURN_SUCCESS == texture_desc_validate(&d), "explicit full chain (11) of 1024x1 accepted");
	d.mip_levels = 1u;
	CHECK(RETURN_SUCCESS == texture_desc_validate(&d), "one level of 1024x1 accepted");
	d.mip_levels = 0u;
	d.generate_mips = 1u;
	CHECK(RETURN_SUCCESS == texture_desc_validate(&d), "generate_mips 1 with full chain accepted");

	d = tex_ok();
	d.generate_mips = 1u;
	CHECK(RETURN_SUCCESS == texture_desc_validate(&d), "generate_mips 1 on 4x4 accepted");
	d.generate_mips = 0u;
	d.mip_levels = 3u;
	CHECK(RETURN_SUCCESS == texture_desc_validate(&d), "mip_levels == full (3) of 4x4 accepted");

	/* Every non-depth, non-swapchain format */
	for(f = 1u; f < (uint32_t)ABYSSAL_FORMAT_COUNT; f++)
	{
		if(0 != texture_format_is_depth((abyssal_engine_format)f))
			continue;
		d = tex_ok();
		d.format = (abyssal_engine_format)f;
		CHECK(RETURN_SUCCESS == texture_desc_validate(&d), "every colour format accepted");
	}
}

static void test_validate_refusals(int* failures)
{
	abyssal_engine_texture_desc d = tex_ok();

	CHECK(NULL_POINTER_EXCEPTION == texture_desc_validate(NULL), "NULL desc -> NULL_POINTER");

	d.format = ABYSSAL_FORMAT_COUNT;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "format COUNT -> TEXTURE_EXCEPTION");
	d.format = (abyssal_engine_format)99;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "format 99 -> TEXTURE_EXCEPTION");
	d.format = ABYSSAL_FORMAT_SWAPCHAIN;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "SWAPCHAIN -> TEXTURE_EXCEPTION");

	d = tex_ok();
	d.format = ABYSSAL_FORMAT_D32_FLOAT;
	CHECK(GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION == texture_desc_validate(&d), "D32_FLOAT -> UNSUPPORTED");
	d.format = ABYSSAL_FORMAT_D24_UNORM_S8_UINT;
	CHECK(GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION == texture_desc_validate(&d), "D24_UNORM_S8_UINT -> UNSUPPORTED");
	d.format = ABYSSAL_FORMAT_D16_UNORM;
	CHECK(GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION == texture_desc_validate(&d), "D16_UNORM -> UNSUPPORTED");

	d = tex_ok();
	d.width = 0u;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "width 0 -> TEXTURE_EXCEPTION");
	d = tex_ok();
	d.height = 0u;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "height 0 -> TEXTURE_EXCEPTION");
	d = tex_ok();
	d.width = TEXTURE_DESC_MAX_DIMENSION + 1u;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "width MAX+1 -> TEXTURE_EXCEPTION");
	d = tex_ok();
	d.height = TEXTURE_DESC_MAX_DIMENSION + 1u;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "height MAX+1 -> TEXTURE_EXCEPTION");
	d = tex_ok();
	d.width = 0xFFFFFFFFu;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "width UINT32_MAX -> TEXTURE_EXCEPTION");

	/* mip_levels: full chain of 4x4 is 3 */
	d = tex_ok();
	d.mip_levels = 4u;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "mip_levels full+1 refused");
	d.mip_levels = 0xFFFFFFFFu;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "mip_levels UINT32_MAX refused");
	d = tex_ok();
	d.width = 1u;
	d.height = 1u;
	d.mip_levels = 2u;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "1x1 with 2 levels refused");

	d = tex_ok();
	d.usage = 0u;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "usage 0 -> TEXTURE_EXCEPTION");
	d.usage = 0x2u;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "unknown usage bit 0x2 -> TEXTURE_EXCEPTION");
	d.usage = ABYSSAL_TEXTURE_USAGE_SAMPLED | 0x2u;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "sampled + unknown bit refused");

	d = tex_ok();
	d.generate_mips = 2u;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "generate_mips 2 -> TEXTURE_EXCEPTION");
	d.generate_mips = 0xFFFFFFFFu;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "generate_mips UINT32_MAX refused");
	d = tex_ok();
	d.mip_levels = 1u;
	d.generate_mips = 1u;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "generate_mips 1 with 1 level refused");
	d = tex_ok();
	d.width = 1u;
	d.height = 1u;
	d.mip_levels = 0u;
	d.generate_mips = 1u;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "generate_mips 1 on 1x1 full chain (1 level) refused");
	d = tex_ok();
	d.width = 2u;
	d.height = 1u;
	d.mip_levels = 1u;
	d.generate_mips = 1u;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "generate_mips 1 on 2x1 with 1 level refused");
}

static void test_validate_order(int* failures)
{
	abyssal_engine_texture_desc d = tex_ok();

	/* Depth (unsupported) is checked before the dimensions: unsupported wins over width 0 */
	d.format = ABYSSAL_FORMAT_D16_UNORM;
	d.width = 0u;
	CHECK(GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION == texture_desc_validate(&d), "depth before width: UNSUPPORTED first");
	d = tex_ok();
	d.format = ABYSSAL_FORMAT_D32_FLOAT;
	d.usage = 0u;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "usage before depth (API v14): EXCEPTION first");
	d = tex_ok();
	d.format = ABYSSAL_FORMAT_D24_UNORM_S8_UINT;
	d.generate_mips = 2u;
	CHECK(GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION == texture_desc_validate(&d), "depth before generate_mips: UNSUPPORTED first");
	/* Format is checked before everything else: SWAPCHAIN with a depth-free but broken desc */
	d = tex_ok();
	d.format = ABYSSAL_FORMAT_SWAPCHAIN;
	d.width = 0u;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "SWAPCHAIN with bad width: TEXTURE_EXCEPTION");
}

/* ------------------------------------------------------------------ */
/* texture_desc_check_device                                             */
/* ------------------------------------------------------------------ */

static void test_check_device(int* failures)
{
	abyssal_engine_texture_desc d = tex_ok();
	texture_device_caps caps = caps_make(4096u, ALL_FEATURES);
	texture_device_caps none = caps_make(4096u, 0u);
	texture_device_caps lacks = caps_make(4096u, ALL_FEATURES & ~TEXTURE_FEATURE_SAMPLED);

	CHECK(RETURN_SUCCESS == texture_desc_check_device(&d, &caps), "4x4 sampled on full GPU");

	/* Dimension boundary (== max accepted, +1 refused) */
	d.width = 4096u;
	d.height = 1u;
	CHECK(RETURN_SUCCESS == texture_desc_check_device(&d, &caps), "width == caps max accepted");
	d.width = 4097u;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_check_device(&d, &caps), "width caps max+1 -> TEXTURE_EXCEPTION");
	d.width = 1u;
	d.height = 4096u;
	CHECK(RETURN_SUCCESS == texture_desc_check_device(&d, &caps), "height == caps max accepted");
	d.height = 4097u;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_check_device(&d, &caps), "height caps max+1 -> TEXTURE_EXCEPTION");
	/* Dimension is checked before the features */
	d.width = 4097u;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_check_device(&d, &none), "dimension before features");

	/* Sampling needs SAMPLED and TRANSFER_DST, each removed individually */
	d = tex_ok();
	CHECK(GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION == texture_desc_check_device(&d, &lacks), "no SAMPLED feature -> UNSUPPORTED");
	caps = caps_make(4096u, ALL_FEATURES & ~TEXTURE_FEATURE_TRANSFER_DST);
	CHECK(GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION == texture_desc_check_device(&d, &caps), "no TRANSFER_DST feature -> UNSUPPORTED");
	caps = caps_make(4096u, TEXTURE_FEATURE_SAMPLED);
	CHECK(GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION == texture_desc_check_device(&d, &caps), "SAMPLED alone: no TRANSFER_DST -> UNSUPPORTED");
	caps = caps_make(4096u, TEXTURE_FEATURE_TRANSFER_DST);
	CHECK(GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION == texture_desc_check_device(&d, &caps), "TRANSFER_DST alone: no SAMPLED -> UNSUPPORTED");
	caps = caps_make(4096u, TEXTURE_FEATURE_SAMPLED | TEXTURE_FEATURE_TRANSFER_DST);
	CHECK(RETURN_SUCCESS == texture_desc_check_device(&d, &caps), "SAMPLED + TRANSFER_DST only: accepted");

	/* Generated mips: FILTER_LINEAR, BLIT_SRC, BLIT_DST, each removed individually */
	d = tex_ok();
	d.generate_mips = 1u;
	caps = caps_make(4096u, ALL_FEATURES & ~TEXTURE_FEATURE_FILTER_LINEAR);
	CHECK(GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION == texture_desc_check_device(&d, &caps), "generate_mips without FILTER_LINEAR -> UNSUPPORTED");
	caps = caps_make(4096u, ALL_FEATURES & ~TEXTURE_FEATURE_BLIT_SRC);
	CHECK(GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION == texture_desc_check_device(&d, &caps), "generate_mips without BLIT_SRC -> UNSUPPORTED");
	caps = caps_make(4096u, ALL_FEATURES & ~TEXTURE_FEATURE_BLIT_DST);
	CHECK(GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION == texture_desc_check_device(&d, &caps), "generate_mips without BLIT_DST -> UNSUPPORTED");
	caps = caps_make(4096u, ALL_FEATURES);
	CHECK(RETURN_SUCCESS == texture_desc_check_device(&d, &caps), "generate_mips with every feature accepted");

	/* Without generate_mips the blit / filter features are not required */
	d = tex_ok();
	caps = caps_make(4096u, TEXTURE_FEATURE_SAMPLED | TEXTURE_FEATURE_TRANSFER_DST);
	CHECK(RETURN_SUCCESS == texture_desc_check_device(&d, &caps), "no generate_mips: blit / filter not required");

	/* Extra unused features are irrelevant */
	caps = caps_make(4096u, 0xFFFFFFFFu);
	CHECK(RETURN_SUCCESS == texture_desc_check_device(&d, &caps), "extra features irrelevant");

	/* The features are read on the description format only */
	d = tex_ok();
	d.format = ABYSSAL_FORMAT_R32_FLOAT;
	caps = caps_make(4096u, ALL_FEATURES);
	caps.format_features[ABYSSAL_FORMAT_R32_FLOAT] = 0u;
	CHECK(GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION == texture_desc_check_device(&d, &caps), "features of the format (R32 has none)");
	d.format = ABYSSAL_FORMAT_RGBA8_UNORM;
	CHECK(RETURN_SUCCESS == texture_desc_check_device(&d, &caps), "features of RGBA8 unaffected");
}

/* ------------------------------------------------------------------ */
/* Byte counts                                                           */
/* ------------------------------------------------------------------ */

static void test_bytes(int* failures)
{
	abyssal_engine_texture_desc d = tex_ok();

	CHECK(64u == texture_region_bytes(ABYSSAL_FORMAT_RGBA8_UNORM, 4u, 4u), "RGBA8 4x4 region 64");
	CHECK(3u == texture_region_bytes(ABYSSAL_FORMAT_R8_UNORM, 3u, 1u), "R8 3x1 region 3");
	CHECK(32u == texture_region_bytes(ABYSSAL_FORMAT_RGBA16_FLOAT, 2u, 2u), "RGBA16F 2x2 region 32");
	CHECK(0u == texture_region_bytes(ABYSSAL_FORMAT_SWAPCHAIN, 4u, 4u), "SWAPCHAIN region 0");
	CHECK(0u == texture_region_bytes(ABYSSAL_FORMAT_COUNT, 4u, 4u), "COUNT region 0");
	CHECK(0u == texture_region_bytes(ABYSSAL_FORMAT_RGBA8_UNORM, 0u, 4u), "zero width region 0");
	CHECK(4294967296ULL == texture_region_bytes(ABYSSAL_FORMAT_RGBA32_FLOAT, 16384u, 16384u),
	      "RGBA32F 16384x16384 region is 4 GiB exactly (no 32-bit overflow)");

	CHECK(84u == texture_estimate_bytes(&d), "RGBA8 4x4 full chain: 64+16+4 = 84");
	d.format = ABYSSAL_FORMAT_R8_UNORM;
	d.width = 3u;
	d.height = 1u;
	d.mip_levels = 2u;
	CHECK(4u == texture_estimate_bytes(&d), "R8 3x1 two levels: 3+1 = 4");
	d.width = 8u;
	d.height = 2u;
	d.mip_levels = ABYSSAL_TEXTURE_MIP_FULL_CHAIN;
	CHECK(23u == texture_estimate_bytes(&d), "R8 8x2 full chain: 16+4+2+1 = 23 (height is not width)");
	d.format = ABYSSAL_FORMAT_RGBA32_FLOAT;
	d.width = 16384u;
	d.height = 16384u;
	d.mip_levels = 1u;
	CHECK(4294967296ULL == texture_estimate_bytes(&d), "RGBA32F 16384 level 0 only is 4 GiB");
	d.mip_levels = ABYSSAL_TEXTURE_MIP_FULL_CHAIN;
	CHECK(5726623056ULL == texture_estimate_bytes(&d), "RGBA32F 16384 full chain: 16 * (4^15 - 1) / 3");
}

/* ------------------------------------------------------------------ */
/* Region resolution                                                     */
/* ------------------------------------------------------------------ */

static void test_region_resolve(int* failures)
{
	/* An 8x4 texture with 3 levels: 8x4, 4x2, 2x1 */
	abyssal_engine_texture_region out;
	abyssal_engine_texture_region r;
	abyssal_engine_texture_region sentinel;
	abyssal_engine_status s = RETURN_SUCCESS;

	s = texture_region_resolve(8u, 4u, 3u, NULL, &out);
	CHECK(RETURN_SUCCESS == s, "NULL region accepted");
	CHECK(region_equals(&out, 0u, 0u, 0u, 8u, 4u), "NULL region = {0,0,0,w,h}");

	r = reg(2u, 0u, 0u, 2u, 1u);
	CHECK(RETURN_SUCCESS == texture_region_resolve(8u, 4u, 3u, &r, &out), "last level (mip_count-1) accepted");
	CHECK(region_equals(&out, 2u, 0u, 0u, 2u, 1u), "last level region copied");
	r = reg(3u, 0u, 0u, 1u, 1u);
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_region_resolve(8u, 4u, 3u, &r, &out), "mip_level == mip_count refused");
	r = reg(0xFFFFFFFFu, 0u, 0u, 1u, 1u);
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_region_resolve(8u, 4u, 3u, &r, &out), "mip_level UINT32_MAX refused");

	r = reg(0u, 0u, 0u, 8u, 4u);
	CHECK(RETURN_SUCCESS == texture_region_resolve(8u, 4u, 3u, &r, &out), "region exactly covering level 0 accepted");
	r = reg(1u, 0u, 0u, 4u, 2u);
	CHECK(RETURN_SUCCESS == texture_region_resolve(8u, 4u, 3u, &r, &out), "region exactly covering level 1 accepted");
	r = reg(0u, 0u, 0u, 9u, 4u);
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_region_resolve(8u, 4u, 3u, &r, &out), "width +1 refused");
	r = reg(0u, 0u, 0u, 8u, 5u);
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_region_resolve(8u, 4u, 3u, &r, &out), "height +1 refused");
	r = reg(1u, 0u, 0u, 5u, 2u);
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_region_resolve(8u, 4u, 3u, &r, &out), "level 1 width +1 refused");
	r = reg(1u, 0u, 0u, 4u, 3u);
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_region_resolve(8u, 4u, 3u, &r, &out), "level 1 height +1 refused");

	r = reg(0u, 7u, 0u, 1u, 1u);
	CHECK(RETURN_SUCCESS == texture_region_resolve(8u, 4u, 3u, &r, &out), "x = width-1 accepted");
	r = reg(0u, 8u, 0u, 1u, 1u);
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_region_resolve(8u, 4u, 3u, &r, &out), "x = width refused");
	r = reg(0u, 0u, 3u, 8u, 1u);
	CHECK(RETURN_SUCCESS == texture_region_resolve(8u, 4u, 3u, &r, &out), "y = height-1 accepted");
	r = reg(0u, 0u, 4u, 1u, 1u);
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_region_resolve(8u, 4u, 3u, &r, &out), "y = height refused");

	/* Overflow: x or y near UINT32_MAX must not wrap */
	r = reg(0u, 0xFFFFFFFFu, 0u, 1u, 1u);
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_region_resolve(8u, 4u, 3u, &r, &out), "x UINT32_MAX width 1 refused");
	r = reg(0u, 0u, 0xFFFFFFFFu, 1u, 1u);
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_region_resolve(8u, 4u, 3u, &r, &out), "y UINT32_MAX height 1 refused");
	r = reg(0u, 0xFFFFFFF9u, 0u, 15u, 1u);
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_region_resolve(8u, 4u, 3u, &r, &out), "x + width wrapping to 8 refused");
	r = reg(0u, 0u, 0xFFFFFFFCu, 1u, 5u);
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_region_resolve(8u, 4u, 3u, &r, &out), "y + height wrapping refused");

	/* Zero sizes */
	r = reg(0u, 0u, 0u, 0u, 4u);
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_region_resolve(8u, 4u, 3u, &r, &out), "width 0 refused");
	r = reg(0u, 0u, 0u, 8u, 0u);
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_region_resolve(8u, 4u, 3u, &r, &out), "height 0 refused");

	/* out is untouched on error */
	sentinel = reg(99u, 98u, 97u, 96u, 95u);
	out = sentinel;
	r = reg(0u, 0u, 0u, 9u, 4u);
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_region_resolve(8u, 4u, 3u, &r, &out), "error returned for out check");
	CHECK(region_equals(&out, 99u, 98u, 97u, 96u, 95u), "out untouched on error");
}

/* ------------------------------------------------------------------ */
/* Sampler: validate                                                     */
/* ------------------------------------------------------------------ */

static void test_sampler_defaults(int* failures)
{
	abyssal_engine_sampler_desc s = samp_ok();
	CHECK(RETURN_SUCCESS == sampler_desc_validate(&s), "all-zero sampler is valid");
	CHECK(NULL_POINTER_EXCEPTION == sampler_desc_validate(NULL), "NULL sampler -> NULL_POINTER");
}

static void test_sampler_enums(int* failures)
{
	abyssal_engine_sampler_desc s = samp_ok();

	s.mag_filter = ABYSSAL_FILTER_COUNT;
	CHECK(GRAPHICS_SAMPLER_EXCEPTION == sampler_desc_validate(&s), "mag_filter COUNT refused");
	s = samp_ok();
	s.min_filter = ABYSSAL_FILTER_COUNT;
	CHECK(GRAPHICS_SAMPLER_EXCEPTION == sampler_desc_validate(&s), "min_filter COUNT refused");
	s = samp_ok();
	s.mipmap_mode = ABYSSAL_MIPMAP_MODE_COUNT;
	CHECK(GRAPHICS_SAMPLER_EXCEPTION == sampler_desc_validate(&s), "mipmap_mode COUNT refused");
	s = samp_ok();
	s.address_u = ABYSSAL_ADDRESS_MODE_COUNT;
	CHECK(GRAPHICS_SAMPLER_EXCEPTION == sampler_desc_validate(&s), "address_u COUNT refused");
	s = samp_ok();
	s.address_v = ABYSSAL_ADDRESS_MODE_COUNT;
	CHECK(GRAPHICS_SAMPLER_EXCEPTION == sampler_desc_validate(&s), "address_v COUNT refused");
	s = samp_ok();
	s.address_w = ABYSSAL_ADDRESS_MODE_COUNT;
	CHECK(GRAPHICS_SAMPLER_EXCEPTION == sampler_desc_validate(&s), "address_w COUNT refused");

	/* Last valid values accepted */
	s = samp_ok();
	s.mag_filter = ABYSSAL_FILTER_NEAREST;
	s.min_filter = ABYSSAL_FILTER_NEAREST;
	s.mipmap_mode = ABYSSAL_MIPMAP_MODE_NEAREST;
	s.address_u = ABYSSAL_ADDRESS_MODE_CLAMP_TO_EDGE;
	s.address_v = ABYSSAL_ADDRESS_MODE_MIRRORED_REPEAT;
	s.address_w = ABYSSAL_ADDRESS_MODE_CLAMP_TO_EDGE;
	CHECK(RETURN_SUCCESS == sampler_desc_validate(&s), "last valid enum values accepted");
}

static void test_sampler_floats_finite(int* failures)
{
	abyssal_engine_sampler_desc s = samp_ok();

	s.max_anisotropy = NAN;
	CHECK(GRAPHICS_SAMPLER_EXCEPTION == sampler_desc_validate(&s), "NaN max_anisotropy refused");
	s = samp_ok();
	s.max_anisotropy = INFINITY;
	CHECK(GRAPHICS_SAMPLER_EXCEPTION == sampler_desc_validate(&s), "+inf max_anisotropy refused");
	s = samp_ok();
	s.max_anisotropy = -INFINITY;
	CHECK(GRAPHICS_SAMPLER_EXCEPTION == sampler_desc_validate(&s), "-inf max_anisotropy refused");
	s = samp_ok();
	s.min_lod = NAN;
	CHECK(GRAPHICS_SAMPLER_EXCEPTION == sampler_desc_validate(&s), "NaN min_lod refused");
	s = samp_ok();
	s.min_lod = INFINITY;
	CHECK(GRAPHICS_SAMPLER_EXCEPTION == sampler_desc_validate(&s), "+inf min_lod refused");
	s = samp_ok();
	s.max_lod = NAN;
	CHECK(GRAPHICS_SAMPLER_EXCEPTION == sampler_desc_validate(&s), "NaN max_lod refused");
	s = samp_ok();
	s.max_lod = INFINITY;
	CHECK(GRAPHICS_SAMPLER_EXCEPTION == sampler_desc_validate(&s), "+inf max_lod refused");
	s = samp_ok();
	s.max_lod = -INFINITY;
	CHECK(GRAPHICS_SAMPLER_EXCEPTION == sampler_desc_validate(&s), "-inf max_lod refused");
	s = samp_ok();
	s.mip_lod_bias = NAN;
	CHECK(GRAPHICS_SAMPLER_EXCEPTION == sampler_desc_validate(&s), "NaN mip_lod_bias refused");
	s = samp_ok();
	s.mip_lod_bias = INFINITY;
	CHECK(GRAPHICS_SAMPLER_EXCEPTION == sampler_desc_validate(&s), "+inf mip_lod_bias refused");
	s = samp_ok();
	s.mip_lod_bias = -INFINITY;
	CHECK(GRAPHICS_SAMPLER_EXCEPTION == sampler_desc_validate(&s), "-inf mip_lod_bias refused");
}

static void test_sampler_anisotropy(int* failures)
{
	abyssal_engine_sampler_desc s = samp_ok();

	s.max_anisotropy = 0.0f;
	CHECK(RETURN_SUCCESS == sampler_desc_validate(&s), "max_anisotropy 0 (off) accepted");
	s.max_anisotropy = 1.0f;
	CHECK(RETURN_SUCCESS == sampler_desc_validate(&s), "max_anisotropy 1 (off) accepted");
	s.max_anisotropy = 16.0f;
	CHECK(RETURN_SUCCESS == sampler_desc_validate(&s), "max_anisotropy 16 accepted");
	s.max_anisotropy = 0.5f;
	CHECK(GRAPHICS_SAMPLER_EXCEPTION == sampler_desc_validate(&s), "max_anisotropy 0.5 refused");
	s.max_anisotropy = -1.0f;
	CHECK(GRAPHICS_SAMPLER_EXCEPTION == sampler_desc_validate(&s), "max_anisotropy -1 refused");
}

static void test_sampler_lod(int* failures)
{
	abyssal_engine_sampler_desc s = samp_ok();

	s.min_lod = -0.001f;
	CHECK(GRAPHICS_SAMPLER_EXCEPTION == sampler_desc_validate(&s), "min_lod -0.001 refused");
	s.min_lod = 0.0f;
	CHECK(RETURN_SUCCESS == sampler_desc_validate(&s), "min_lod 0 accepted");
	s.min_lod = 5.0f;
	s.max_lod = 0.0f;
	CHECK(RETURN_SUCCESS == sampler_desc_validate(&s), "max_lod 0 (no clamp) with min_lod 5 accepted");
	s.max_lod = 4.0f;
	CHECK(GRAPHICS_SAMPLER_EXCEPTION == sampler_desc_validate(&s), "max_lod 4 below min_lod 5 refused");
	s.max_lod = 5.0f;
	CHECK(RETURN_SUCCESS == sampler_desc_validate(&s), "max_lod == min_lod accepted");
	s.max_lod = 6.0f;
	CHECK(RETURN_SUCCESS == sampler_desc_validate(&s), "max_lod above min_lod accepted");
	s.min_lod = 0.0f;
	s.max_lod = -1.0f;
	CHECK(GRAPHICS_SAMPLER_EXCEPTION == sampler_desc_validate(&s), "negative max_lod refused");
}

static void test_sampler_bias(int* failures)
{
	abyssal_engine_sampler_desc s = samp_ok();

	s.mip_lod_bias = 2.0f;
	CHECK(RETURN_SUCCESS == sampler_desc_validate(&s), "bias +2 accepted");
	s.mip_lod_bias = -2.0f;
	CHECK(RETURN_SUCCESS == sampler_desc_validate(&s), "bias -2 accepted");
	s.mip_lod_bias = 2.0001f;
	CHECK(GRAPHICS_SAMPLER_EXCEPTION == sampler_desc_validate(&s), "bias 2.0001 refused");
	s.mip_lod_bias = -2.0001f;
	CHECK(GRAPHICS_SAMPLER_EXCEPTION == sampler_desc_validate(&s), "bias -2.0001 refused");
}

static void test_sampler_device(int* failures)
{
	abyssal_engine_sampler_desc s = samp_ok();
	sampler_device_caps no_aniso;
	sampler_device_caps aniso;

	no_aniso.anisotropy = 0u;
	no_aniso.max_anisotropy = 16.0f;
	aniso.anisotropy = 1u;
	aniso.max_anisotropy = 16.0f;

	s.max_anisotropy = 16.0f;
	CHECK(GRAPHICS_SAMPLER_UNSUPPORTED_EXCEPTION == sampler_desc_check_device(&s, &no_aniso), "anisotropy 16 without feature refused (GRAPHICS_SAMPLER_UNSUPPORTED_EXCEPTION)");
	CHECK(RETURN_SUCCESS == sampler_desc_check_device(&s, &aniso), "anisotropy 16 with feature accepted");
	s.max_anisotropy = 1.0f;
	CHECK(RETURN_SUCCESS == sampler_desc_check_device(&s, &no_aniso), "anisotropy 1 without feature accepted");
	s.max_anisotropy = 0.0f;
	CHECK(RETURN_SUCCESS == sampler_desc_check_device(&s, &no_aniso), "anisotropy 0 without feature accepted");
}

static void test_sampler_effective(int* failures)
{
	abyssal_engine_sampler_desc s = samp_ok();
	sampler_device_caps caps;
	caps.anisotropy = 1u;
	caps.max_anisotropy = 16.0f;

	s.max_anisotropy = 0.0f;
	CHECK(1.0f == sampler_effective_anisotropy(&s, &caps), "effective: off (0) -> 1");
	s.max_anisotropy = 1.0f;
	CHECK(1.0f == sampler_effective_anisotropy(&s, &caps), "effective: off (1) -> 1");
	s.max_anisotropy = 8.0f;
	CHECK(8.0f == sampler_effective_anisotropy(&s, &caps), "effective: 8 under max 16 -> 8");
	s.max_anisotropy = 32.0f;
	CHECK(16.0f == sampler_effective_anisotropy(&s, &caps), "effective: 32 clamped to max 16");
}

/* A valid 64x32 RGBA8 colour render target: one level, written by passes, sampled later. */
static abyssal_engine_texture_desc rt_ok(void)
{
	abyssal_engine_texture_desc d;
	memset(&d, 0, sizeof(d));
	d.format = ABYSSAL_FORMAT_RGBA8_UNORM;
	d.width = 64u;
	d.height = 32u;
	d.mip_levels = 1u;
	d.usage = ABYSSAL_TEXTURE_USAGE_RENDER_TARGET | ABYSSAL_TEXTURE_USAGE_SAMPLED;
	d.generate_mips = 0u;
	d.initial_data = NULL;
	d.size_mode = ABYSSAL_TEXTURE_SIZE_FIXED;
	return d;
}

/* Render targets (API v14): validate, device checks, swapchain size, byte estimate. */
static void test_render_targets(int* failures)
{
	abyssal_engine_texture_desc d = rt_ok();
	abyssal_engine_texture_desc sw;
	abyssal_engine_format depths[3];
	uint8_t data[64];
	uint32_t i = 0u;
	texture_device_caps caps;

	depths[0] = ABYSSAL_FORMAT_D32_FLOAT;
	depths[1] = ABYSSAL_FORMAT_D24_UNORM_S8_UINT;
	depths[2] = ABYSSAL_FORMAT_D16_UNORM;
	memset(data, 0, sizeof(data));

	/* Accepted descriptions */
	CHECK(RETURN_SUCCESS == texture_desc_validate(&d), "valid 64x32 RGBA8 render target (RT | SAMPLED)");
	d.usage = ABYSSAL_TEXTURE_USAGE_RENDER_TARGET;
	CHECK(RETURN_SUCCESS == texture_desc_validate(&d), "render target without SAMPLED accepted");
	for(i = 0u; i < 3u; i++)
	{
		d = rt_ok();
		d.format = depths[i];
		d.usage = ABYSSAL_TEXTURE_USAGE_RENDER_TARGET;
		CHECK(RETURN_SUCCESS == texture_desc_validate(&d), "depth render target (RENDER_TARGET only) accepted");
	}
	sw = rt_ok();
	sw.size_mode = ABYSSAL_TEXTURE_SIZE_SWAPCHAIN;
	sw.width = 0u;
	sw.height = 0u;
	sw.usage = ABYSSAL_TEXTURE_USAGE_RENDER_TARGET;
	CHECK(RETURN_SUCCESS == texture_desc_validate(&sw), "swapchain-sized colour render target accepted");
	sw.format = ABYSSAL_FORMAT_D32_FLOAT;
	CHECK(RETURN_SUCCESS == texture_desc_validate(&sw), "swapchain-sized D32 render target accepted");

	/* Refusals: each starts from the valid render target and breaks one rule */
	d = rt_ok();
	d.mip_levels = ABYSSAL_TEXTURE_MIP_FULL_CHAIN;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "render target full chain (mip 0) refused");
	d = rt_ok();
	d.mip_levels = 2u;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "render target with 2 levels refused");
	d = rt_ok();
	d.generate_mips = 1u;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "render target with generate_mips refused");
	d = rt_ok();
	d.initial_data = data;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "render target with initial_data refused");

	d = rt_ok();
	d.format = ABYSSAL_FORMAT_D16_UNORM;
	d.usage = ABYSSAL_TEXTURE_USAGE_RENDER_TARGET | ABYSSAL_TEXTURE_USAGE_SAMPLED;
	CHECK(GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION == texture_desc_validate(&d), "depth RENDER_TARGET | SAMPLED -> UNSUPPORTED");
	d.usage = ABYSSAL_TEXTURE_USAGE_SAMPLED;
	CHECK(GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION == texture_desc_validate(&d), "depth SAMPLED only -> UNSUPPORTED");

	sw = rt_ok();
	sw.size_mode = ABYSSAL_TEXTURE_SIZE_SWAPCHAIN;
	sw.width = 0u;
	sw.height = 0u;
	sw.usage = ABYSSAL_TEXTURE_USAGE_RENDER_TARGET;
	sw.width = 1u;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&sw), "swapchain-sized with width 1 refused");
	sw.width = 0u;
	sw.height = 1u;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&sw), "swapchain-sized with height 1 refused");
	sw.height = 0u;
	sw.usage = ABYSSAL_TEXTURE_USAGE_SAMPLED;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&sw), "swapchain-sized SAMPLED only refused");

	d = rt_ok();
	d.size_mode = ABYSSAL_TEXTURE_SIZE_COUNT;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "size_mode COUNT refused");
	d = rt_ok();
	d.usage = 0x4u | ABYSSAL_TEXTURE_USAGE_RENDER_TARGET;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "unknown usage bit 0x4 with RENDER_TARGET refused");

	/* Order: usage and size_mode before depth support, depth support before size */
	d = rt_ok();
	d.size_mode = ABYSSAL_TEXTURE_SIZE_COUNT;
	d.usage = 0u;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "size_mode COUNT with usage 0 -> TEXTURE_EXCEPTION");
	d = rt_ok();
	d.format = ABYSSAL_FORMAT_D32_FLOAT;
	d.usage = 0u;
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_validate(&d), "depth with usage 0 -> TEXTURE_EXCEPTION (usage first)");
	d = rt_ok();
	d.format = ABYSSAL_FORMAT_D32_FLOAT;
	d.usage = ABYSSAL_TEXTURE_USAGE_SAMPLED;
	d.width = 0u;
	CHECK(GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION == texture_desc_validate(&d), "depth SAMPLED-only width 0 -> UNSUPPORTED (depth first)");

	/* Device checks */
	d = rt_ok();
	caps = caps_make(4096u, TEXTURE_FEATURE_SAMPLED | TEXTURE_FEATURE_COLOR_ATTACHMENT);
	CHECK(RETURN_SUCCESS == texture_desc_check_device(&d, &caps), "colour RT | SAMPLED with SAMPLED + COLOR_ATTACHMENT accepted (no TRANSFER_DST)");
	caps = caps_make(4096u, TEXTURE_FEATURE_SAMPLED);
	CHECK(GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION == texture_desc_check_device(&d, &caps), "colour RT without COLOR_ATTACHMENT -> UNSUPPORTED");
	caps = caps_make(4096u, TEXTURE_FEATURE_COLOR_ATTACHMENT);
	CHECK(GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION == texture_desc_check_device(&d, &caps), "colour RT without SAMPLED -> UNSUPPORTED");
	d.usage = ABYSSAL_TEXTURE_USAGE_RENDER_TARGET;
	CHECK(RETURN_SUCCESS == texture_desc_check_device(&d, &caps), "colour RT only with COLOR_ATTACHMENT accepted");

	d = rt_ok();
	d.format = ABYSSAL_FORMAT_D16_UNORM;
	d.usage = ABYSSAL_TEXTURE_USAGE_RENDER_TARGET;
	caps = caps_make(4096u, TEXTURE_FEATURE_DEPTH_ATTACHMENT);
	CHECK(RETURN_SUCCESS == texture_desc_check_device(&d, &caps), "depth RT with DEPTH_ATTACHMENT accepted");
	caps = caps_make(4096u, TEXTURE_FEATURE_COLOR_ATTACHMENT);
	CHECK(GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION == texture_desc_check_device(&d, &caps), "depth RT with only COLOR_ATTACHMENT -> UNSUPPORTED");

	d = tex_ok();
	caps = caps_make(4096u, TEXTURE_FEATURE_SAMPLED);
	CHECK(GRAPHICS_TEXTURE_UNSUPPORTED_EXCEPTION == texture_desc_check_device(&d, &caps), "plain sampled texture without TRANSFER_DST -> UNSUPPORTED");

	d = rt_ok();
	caps = caps_make(63u, ALL_FEATURES | TEXTURE_FEATURE_COLOR_ATTACHMENT);
	CHECK(GRAPHICS_TEXTURE_EXCEPTION == texture_desc_check_device(&d, &caps), "render target 64x32 with max dimension 63 -> TEXTURE_EXCEPTION");
	caps = caps_make(64u, ALL_FEATURES | TEXTURE_FEATURE_COLOR_ATTACHMENT);
	CHECK(RETURN_SUCCESS == texture_desc_check_device(&d, &caps), "render target 64x32 with max dimension 64 accepted");

	/* Byte estimate of a colour render target (level 0 only) */
	d = rt_ok();
	d.format = ABYSSAL_FORMAT_RGBA16_FLOAT;
	CHECK(16384ULL == texture_estimate_bytes(&d), "RGBA16_FLOAT render target 64x32 = 64*32*8 = 16384");
}

int main(void)
{
	int failures = 0;
	test_texel_sizes(&failures);
	test_depth(&failures);
	test_full_mip_count(&failures);
	test_mip_count(&failures);
	test_level_extent(&failures);
	test_validate_accepts(&failures);
	test_validate_refusals(&failures);
	test_validate_order(&failures);
	test_check_device(&failures);
	test_render_targets(&failures);
	test_bytes(&failures);
	test_region_resolve(&failures);
	test_sampler_defaults(&failures);
	test_sampler_enums(&failures);
	test_sampler_floats_finite(&failures);
	test_sampler_anisotropy(&failures);
	test_sampler_lod(&failures);
	test_sampler_bias(&failures);
	test_sampler_device(&failures);
	test_sampler_effective(&failures);
	if(0 != failures)
	{
		fprintf(stderr, "043_test_texture_sampler_description: %d failure(s)\n", failures);
		return 1;
	}
	printf("043_test_texture_sampler_description: OK\n");
	return 0;
}
