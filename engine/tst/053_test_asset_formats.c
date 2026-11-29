/**
 * @file    053_test_asset_formats.c
 * @brief   Pure tests of the asset file formats (S8): engine raw texture
 *          "ATEX" and raw mesh "AMSH" parsing, PNG / Ogg / ATEX sniffing.
 *          No Vulkan, no engine instance, no allocation.
 *
 * @par Français
 *          Tests purs des formats de fichiers d'assets (S8).
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "core/return_codes.h"
#include "resources/assets/asset_formats.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

#define TEST_BUFFER_BYTES 256u

/** Write a little-endian uint32 at p. */
static void put_u32(unsigned char* p, uint32_t v)
{
	p[0] = (unsigned char)(v & 0xFFu);
	p[1] = (unsigned char)((v >> 8) & 0xFFu);
	p[2] = (unsigned char)((v >> 16) & 0xFFu);
	p[3] = (unsigned char)((v >> 24) & 0xFFu);
}

/** Write a little-endian uint16 at p. */
static void put_u16(unsigned char* p, uint16_t v)
{
	p[0] = (unsigned char)(v & 0xFFu);
	p[1] = (unsigned char)((v >> 8) & 0xFFu);
}

/** Texture header (32 bytes) with version 1 and reserved words 0. */
static void put_texture_header(unsigned char* b, uint32_t format, uint32_t width, uint32_t height, uint32_t mip_levels)
{
	put_u32(b + 0, ABYSSAL_ASSET_TEXTURE_MAGIC);
	put_u32(b + 4, ABYSSAL_ASSET_FILE_VERSION);
	put_u32(b + 8, format);
	put_u32(b + 12, width);
	put_u32(b + 16, height);
	put_u32(b + 20, mip_levels);
	put_u32(b + 24, 0u);
	put_u32(b + 28, 0u);
}

/** Mesh header (32 bytes) with version 1 and reserved words 0. */
static void put_mesh_header(unsigned char* b, uint32_t stride, uint32_t vertex_count, uint32_t index_count, uint32_t index_type)
{
	put_u32(b + 0, ABYSSAL_ASSET_MESH_MAGIC);
	put_u32(b + 4, ABYSSAL_ASSET_FILE_VERSION);
	put_u32(b + 8, stride);
	put_u32(b + 12, vertex_count);
	put_u32(b + 16, index_count);
	put_u32(b + 20, index_type);
	put_u32(b + 24, 0u);
	put_u32(b + 28, 0u);
}

/** Valid 2x3 RGBA8_UNORM texture, mip_levels 1: returns its file size (56). */
static size_t make_texture_2x3(unsigned char* b)
{
	size_t i = 0;

	memset(b, 0, TEST_BUFFER_BYTES);
	put_texture_header(b, (uint32_t)ABYSSAL_FORMAT_RGBA8_UNORM, 2u, 3u, 1u);
	for(i = 0; i < 24u; i++)
		b[32u + i] = (unsigned char)(i + 1u);
	return 56u;
}

/** Valid 4x4 R32_FLOAT texture, mip_levels 3: returns its file size (96). */
static size_t make_texture_4x4(unsigned char* b)
{
	size_t i = 0;

	memset(b, 0, TEST_BUFFER_BYTES);
	put_texture_header(b, (uint32_t)ABYSSAL_FORMAT_R32_FLOAT, 4u, 4u, 3u);
	for(i = 0; i < 64u; i++)
		b[32u + i] = (unsigned char)(0x40u + i);
	return 96u;
}

/** Valid mesh: 3 vertices of stride 12, 3 UINT16 indices {0,1,2}: returns 74. */
static size_t make_mesh_u16(unsigned char* b)
{
	size_t i = 0;

	memset(b, 0, TEST_BUFFER_BYTES);
	put_mesh_header(b, 12u, 3u, 3u, (uint32_t)ABYSSAL_INDEX_TYPE_UINT16);
	for(i = 0; i < 36u; i++)
		b[32u + i] = (unsigned char)(0x20u + i);
	put_u16(b + 68u, 0u);
	put_u16(b + 70u, 1u);
	put_u16(b + 72u, 2u);
	return 74u;
}

/** Valid mesh: 3 vertices of stride 12, 3 UINT32 indices {0,1,2}: returns 80. */
static size_t make_mesh_u32(unsigned char* b)
{
	size_t i = 0;

	memset(b, 0, TEST_BUFFER_BYTES);
	put_mesh_header(b, 12u, 3u, 3u, (uint32_t)ABYSSAL_INDEX_TYPE_UINT32);
	for(i = 0; i < 36u; i++)
		b[32u + i] = (unsigned char)(0x20u + i);
	put_u32(b + 68u, 0u);
	put_u32(b + 72u, 1u);
	put_u32(b + 76u, 2u);
	return 80u;
}

/** A texture parse must fail as RESOURCE_DECODE_EXCEPTION and leave *out all zero. */
static void expect_texture_fail(const void* bytes, size_t size, int* failures, const char* msg)
{
	asset_texture_file t;
	asset_texture_file zero;
	abyssal_engine_status status = RETURN_SUCCESS;

	memset(&t, 0xAB, sizeof(t));
	memset(&zero, 0, sizeof(zero));
	status = asset_parse_texture_file(bytes, size, &t);
	CHECK(RESOURCE_DECODE_EXCEPTION == status, msg);
	CHECK(0 == memcmp(&t, &zero, sizeof(t)), msg);
}

/** A mesh parse must fail as RESOURCE_DECODE_EXCEPTION and leave *out all zero. */
static void expect_mesh_fail(const void* bytes, size_t size, int* failures, const char* msg)
{
	asset_mesh_file m;
	asset_mesh_file zero;
	abyssal_engine_status status = RETURN_SUCCESS;

	memset(&m, 0xAB, sizeof(m));
	memset(&zero, 0, sizeof(zero));
	status = asset_parse_mesh_file(bytes, size, &m);
	CHECK(RESOURCE_DECODE_EXCEPTION == status, msg);
	CHECK(0 == memcmp(&m, &zero, sizeof(m)), msg);
}

static void test_texture_valid(int* failures)
{
	unsigned char b[TEST_BUFFER_BYTES];
	size_t size = make_texture_2x3(b);
	asset_texture_file t;
	abyssal_engine_status status = RETURN_SUCCESS;
	const unsigned char* texels = NULL;

	memset(&t, 0xAB, sizeof(t));
	status = asset_parse_texture_file(b, size, &t);
	CHECK(RETURN_SUCCESS == status, "texture 2x3 RGBA8: status");
	CHECK(ABYSSAL_FORMAT_RGBA8_UNORM == t.format, "texture 2x3 RGBA8: format");
	CHECK(2u == t.width, "texture 2x3 RGBA8: width");
	CHECK(3u == t.height, "texture 2x3 RGBA8: height");
	CHECK(1u == t.mip_levels, "texture 2x3 RGBA8: mip_levels");
	CHECK((const void*)(b + 32) == t.texels, "texture 2x3 RGBA8: texels point after the header");
	CHECK(24u == t.texel_bytes, "texture 2x3 RGBA8: texel_bytes");
	texels = (const unsigned char*)t.texels;
	CHECK(1u == texels[0], "texture 2x3 RGBA8: first texel byte");
	CHECK(24u == texels[23], "texture 2x3 RGBA8: last texel byte");

	size = make_texture_4x4(b);
	memset(&t, 0xAB, sizeof(t));
	status = asset_parse_texture_file(b, size, &t);
	CHECK(RETURN_SUCCESS == status, "texture 4x4 R32 mip 3: status");
	CHECK(ABYSSAL_FORMAT_R32_FLOAT == t.format, "texture 4x4 R32 mip 3: format");
	CHECK(3u == t.mip_levels, "texture 4x4 R32 mip 3: mip_levels kept");
	CHECK(64u == t.texel_bytes, "texture 4x4 R32 mip 3: texel_bytes");

	put_u32(b + 20, 0u);
	memset(&t, 0xAB, sizeof(t));
	status = asset_parse_texture_file(b, size, &t);
	CHECK(RETURN_SUCCESS == status, "texture 4x4 R32 mip 0 (full chain): status");
	CHECK(0u == t.mip_levels, "texture 4x4 R32 mip 0: mip_levels kept");
	CHECK(64u == t.texel_bytes, "texture 4x4 R32 mip 0: texel_bytes");
}

static void test_texture_invalid(int* failures)
{
	unsigned char b[TEST_BUFFER_BYTES];
	size_t size = 0;
	asset_texture_file t;
	abyssal_engine_status status = RETURN_SUCCESS;

	size = make_texture_2x3(b);
	expect_texture_fail(b, 31u, failures, "texture: size 31");

	size = make_texture_2x3(b);
	put_u32(b + 0, ABYSSAL_ASSET_MESH_MAGIC);
	expect_texture_fail(b, size, failures, "texture: wrong magic");

	size = make_texture_2x3(b);
	put_u32(b + 4, 2u);
	expect_texture_fail(b, size, failures, "texture: version 2");

	size = make_texture_2x3(b);
	put_u32(b + 24, 1u);
	expect_texture_fail(b, size, failures, "texture: reserved[0] = 1");

	size = make_texture_2x3(b);
	put_u32(b + 28, 1u);
	expect_texture_fail(b, size, failures, "texture: reserved[1] = 1");

	size = make_texture_2x3(b);
	put_u32(b + 8, (uint32_t)ABYSSAL_FORMAT_SWAPCHAIN);
	expect_texture_fail(b, size, failures, "texture: SWAPCHAIN format");

	size = make_texture_2x3(b);
	put_u32(b + 8, (uint32_t)ABYSSAL_FORMAT_D32_FLOAT);
	expect_texture_fail(b, size, failures, "texture: depth format D32_FLOAT");

	size = make_texture_2x3(b);
	put_u32(b + 8, (uint32_t)ABYSSAL_FORMAT_COUNT);
	expect_texture_fail(b, size, failures, "texture: format COUNT");

	size = make_texture_2x3(b);
	put_u32(b + 12, 0u);
	expect_texture_fail(b, size, failures, "texture: width 0");

	size = make_texture_2x3(b);
	put_u32(b + 16, 0u);
	expect_texture_fail(b, size, failures, "texture: height 0");

	size = make_texture_2x3(b);
	put_u32(b + 12, 16385u);
	expect_texture_fail(b, size, failures, "texture: width 16385");

	size = make_texture_4x4(b);
	put_u32(b + 20, 4u);
	expect_texture_fail(b, size, failures, "texture: mip_levels 4 for 4x4");

	size = make_texture_2x3(b);
	expect_texture_fail(b, size - 1u, failures, "texture: one byte short");

	size = make_texture_2x3(b);
	expect_texture_fail(b, size + 1u, failures, "texture: one byte long");

	expect_texture_fail(NULL, 32u, failures, "texture: NULL bytes with size 32");

	size = make_texture_2x3(b);
	memset(&t, 0xAB, sizeof(t));
	status = asset_parse_texture_file(b, size, NULL);
	CHECK(NULL_POINTER_EXCEPTION == status, "texture: NULL out");
}

static void test_mesh_valid(int* failures)
{
	unsigned char b[TEST_BUFFER_BYTES];
	size_t size = make_mesh_u16(b);
	asset_mesh_file m;
	abyssal_engine_status status = RETURN_SUCCESS;

	memset(&m, 0xAB, sizeof(m));
	status = asset_parse_mesh_file(b, size, &m);
	CHECK(RETURN_SUCCESS == status, "mesh u16: status");
	CHECK(12u == m.vertex_stride, "mesh u16: vertex_stride");
	CHECK(3u == m.vertex_count, "mesh u16: vertex_count");
	CHECK(3u == m.index_count, "mesh u16: index_count");
	CHECK(ABYSSAL_INDEX_TYPE_UINT16 == m.index_type, "mesh u16: index_type");
	CHECK((const void*)(b + 32) == m.vertices, "mesh u16: vertices after the header");
	CHECK(36u == m.vertex_bytes, "mesh u16: vertex_bytes");
	CHECK((const void*)(b + 68) == m.indices, "mesh u16: indices after the vertices");
	CHECK(6u == m.index_bytes, "mesh u16: index_bytes");

	size = make_mesh_u32(b);
	memset(&m, 0xAB, sizeof(m));
	status = asset_parse_mesh_file(b, size, &m);
	CHECK(RETURN_SUCCESS == status, "mesh u32: status");
	CHECK(ABYSSAL_INDEX_TYPE_UINT32 == m.index_type, "mesh u32: index_type");
	CHECK((const void*)(b + 32) == m.vertices, "mesh u32: vertices after the header");
	CHECK(36u == m.vertex_bytes, "mesh u32: vertex_bytes");
	CHECK((const void*)(b + 68) == m.indices, "mesh u32: indices after the vertices");
	CHECK(12u == m.index_bytes, "mesh u32: index_bytes");

	memset(b, 0, TEST_BUFFER_BYTES);
	put_mesh_header(b, 12u, 3u, 0u, 0u);
	memset(&m, 0xAB, sizeof(m));
	status = asset_parse_mesh_file(b, 68u, &m);
	CHECK(RETURN_SUCCESS == status, "mesh not indexed: status");
	CHECK(0u == m.index_count, "mesh not indexed: index_count");
	CHECK(ABYSSAL_INDEX_TYPE_UINT16 == m.index_type, "mesh not indexed: index_type");
	CHECK(NULL == m.indices, "mesh not indexed: indices NULL");
	CHECK(0u == m.index_bytes, "mesh not indexed: index_bytes");
	CHECK((const void*)(b + 32) == m.vertices, "mesh not indexed: vertices");
	CHECK(36u == m.vertex_bytes, "mesh not indexed: vertex_bytes");
}

static void test_mesh_invalid(int* failures)
{
	unsigned char b[TEST_BUFFER_BYTES];
	size_t size = 0;
	asset_mesh_file m;
	abyssal_engine_status status = RETURN_SUCCESS;

	size = make_mesh_u16(b);
	expect_mesh_fail(b, 31u, failures, "mesh: size 31");

	size = make_mesh_u16(b);
	put_u32(b + 0, ABYSSAL_ASSET_TEXTURE_MAGIC);
	expect_mesh_fail(b, size, failures, "mesh: wrong magic");

	size = make_mesh_u16(b);
	put_u32(b + 4, 2u);
	expect_mesh_fail(b, size, failures, "mesh: version 2");

	size = make_mesh_u16(b);
	put_u32(b + 24, 1u);
	expect_mesh_fail(b, size, failures, "mesh: reserved[0] = 1");

	size = make_mesh_u16(b);
	put_u32(b + 28, 1u);
	expect_mesh_fail(b, size, failures, "mesh: reserved[1] = 1");

	size = make_mesh_u16(b);
	put_u32(b + 8, 0u);
	expect_mesh_fail(b, size, failures, "mesh: stride 0");

	size = make_mesh_u16(b);
	put_u32(b + 12, 0u);
	expect_mesh_fail(b, size, failures, "mesh: vertex_count 0");

	size = make_mesh_u16(b);
	put_u32(b + 20, 2u);
	expect_mesh_fail(b, size, failures, "mesh: index_type 2");

	size = make_mesh_u16(b);
	put_u32(b + 16, 0u);
	put_u32(b + 20, 1u);
	expect_mesh_fail(b, 68u, failures, "mesh: index_count 0 with index_type 1");

	size = make_mesh_u16(b);
	expect_mesh_fail(b, size - 1u, failures, "mesh: one byte short");

	size = make_mesh_u16(b);
	expect_mesh_fail(b, size + 1u, failures, "mesh: one byte long");

	size = make_mesh_u16(b);
	put_u16(b + 72u, 3u);
	expect_mesh_fail(b, size, failures, "mesh u16: index == vertex_count");

	size = make_mesh_u32(b);
	put_u32(b + 76u, 3u);
	expect_mesh_fail(b, size, failures, "mesh u32: index == vertex_count");

	memset(b, 0, TEST_BUFFER_BYTES);
	put_mesh_header(b, 0xFFFFFFFFu, 0xFFFFFFFFu, 0u, 0u);
	expect_mesh_fail(b, 32u, failures, "mesh: stride and vertex_count overflow");

	expect_mesh_fail(NULL, 32u, failures, "mesh: NULL bytes with size 32");

	size = make_mesh_u16(b);
	memset(&m, 0xAB, sizeof(m));
	status = asset_parse_mesh_file(b, size, NULL);
	CHECK(NULL_POINTER_EXCEPTION == status, "mesh: NULL out");
}

static void test_sniffing(int* failures)
{
	static const unsigned char png[8] = { 0x89u, 'P', 'N', 'G', 0x0Du, 0x0Au, 0x1Au, 0x0Au };
	unsigned char png_bad[8];
	static const unsigned char ogg[6] = { 'O', 'g', 'g', 'S', 0u, 0u };
	static const unsigned char ogg_bad[4] = { 'O', 'g', 'g', 'X' };
	unsigned char texture[TEST_BUFFER_BYTES];
	unsigned char mesh[TEST_BUFFER_BYTES];

	memcpy(png_bad, png, sizeof(png_bad));
	png_bad[1] = 'X';

	CHECK(1 == asset_is_png(png, 8u), "png: signature true");
	CHECK(0 == asset_is_png(png, 7u), "png: 7 bytes false");
	CHECK(0 == asset_is_png(png_bad, 8u), "png: one byte differs false");
	CHECK(0 == asset_is_png(NULL, 8u), "png: NULL false");

	CHECK(1 == asset_is_ogg(ogg, 6u), "ogg: OggS true");
	CHECK(0 == asset_is_ogg(ogg_bad, 4u), "ogg: OggX false");
	CHECK(0 == asset_is_ogg(ogg, 3u), "ogg: 3 bytes false");

	make_texture_2x3(texture);
	CHECK(1 == asset_is_raw_texture(texture, 32u), "raw texture: ATEX header true");
	make_mesh_u16(mesh);
	CHECK(0 == asset_is_raw_texture(mesh, 32u), "raw texture: AMSH header false");
}

int main(void)
{
	int failures_count = 0;
	int* failures = &failures_count;
	test_texture_valid(failures);
	test_texture_invalid(failures);
	test_mesh_valid(failures);
	test_mesh_invalid(failures);
	test_sniffing(failures);
	if(0 != failures_count)
	{
		fprintf(stderr, "%d asset format check(s) FAILED\n", failures_count);
		return 1;
	}
	printf("All asset format tests passed\n");
	return 0;
}
