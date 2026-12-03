/**
 * @file    055_test_gpu_assets.c
 * @brief   GPU test of the asset layer (DESIGN-0003 S8, engine API v15) on a
 *          real (hidden) window, a real Vulkan device and, when installed, the
 *          validation layer.
 *
 * @details The engine gets the PC platform file source
 *          (abyssal_platform_glfw_file_source). The test writes its asset
 *          files in tst/out/ when that directory exists (make), else in the
 *          current directory (CTest build directory) (055_quad.amsh: engine raw mesh of a
 *          textured quad; 055_checker.atex: engine raw texture 64x64 RGBA8;
 *          055_checker.png: the same checkerboard as PNG; 055_spare.atex), then:
 *            - BEFORE the device: the demo shaders textured.vert/.frag loaded
 *              as SHADER assets and given to create_graphics_pipeline, the
 *              mesh and the textures loaded as assets (CPU copies until the
 *              first surface);
 *            - the quad of the mesh asset drawn sampling the texture asset;
 *              both textures read back (TEST ONLY) equal the file texels;
 *            - a second load of a path returns the same asset without a read;
 *            - budget eviction on the device: a cached asset is evicted to
 *              make room for a new load under a GPU budget at the current use;
 *              a referenced asset is never evicted (MEMORY_BUDGET_EXCEEDED);
 *            - destroy in flight: the last reference of a texture asset sampled
 *              by the frame just submitted is released with a cache limit of
 *              0: the texture is destroyed deferred (VkImage alive until its
 *              serial completes, no device wait);
 *            - leak listing: one asset left referenced is listed at destroy.
 *          Validation: every message fails the test. `--negative-control`
 *          sets the test-only switch retire_immediately and evicts a texture
 *          asset right after the submit of a frame sampling it: the layer
 *          must report it.
 *
 *          Exit codes: 0 pass, 1 failure, 77 skipped (no window system, no
 *          Vulkan GPU, demo shaders not built, or no validation layer for the
 *          negative control). Run from a directory holding res/shaders/.
 *          Usage: 055_test_gpu_assets [--negative-control] [--log <file>]
 *
 * @par Français
 *          Test GPU de la couche assets : shaders, maillage et textures chargés
 *          par chemin, quad dessiné et relu, éviction sur budget, destruction
 *          en vol, fuite listée ; contrôle négatif.
 *
 * @note    Abyssal Engine
 */

#include <inttypes.h>
#include <png.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vulkan/vulkan.h>
#include <GLFW/glfw3.h>

#include "platform_glfw.h"
#include "window/glfw_surface.h"
#include "core/engine_core.h"
#include "rendering/vulkan/vulkan_renderer.h"
#include "rendering/vulkan/vulkan_texture.h"
#include "rendering/texture/texture_store.h"
#include "gpu_test_select.h"

/** Exit code of a skipped test (CTest SKIP_RETURN_CODE). */
#define TEST_SKIPPED 77

/** Texture side (texels) and uniform block size (offset_scale + tint). */
#define TEX_SIZE 64u
#define BLOCK_SIZE 32u

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } \
                              else { fprintf(stderr, "  ok   %s\n", msg); } } while(0)

/** Paths of the asset files the test writes (prefix tst/out/ or none). */
typedef struct asset_paths
{
	char mesh[64];
	char atex[64];
	char png[64];
	char spare[64];
	char extra[64];
	char leak[64];
} asset_paths;

static void asset_paths_init(asset_paths* p, const char* prefix)
{
	snprintf(p->mesh, sizeof(p->mesh), "%s055_quad.amsh", prefix);
	snprintf(p->atex, sizeof(p->atex), "%s055_checker.atex", prefix);
	snprintf(p->png, sizeof(p->png), "%s055_checker.png", prefix);
	snprintf(p->spare, sizeof(p->spare), "%s055_spare.atex", prefix);
	snprintf(p->extra, sizeof(p->extra), "%s055_extra.atex", prefix);
	snprintf(p->leak, sizeof(p->leak), "%s055_leak.atex", prefix);
}
#define VERT_PATH "res/shaders/textured.vert.spv"
#define FRAG_PATH "res/shaders/textured.frag.spv"

/* Quad: position vec2 + uv vec2 per vertex (16 bytes) */
static const float k_vertices[4 * 4] = {
	-1.0f, -1.0f, 0.0f, 0.0f,
	 1.0f, -1.0f, 1.0f, 0.0f,
	 1.0f,  1.0f, 1.0f, 1.0f,
	-1.0f,  1.0f, 0.0f, 1.0f
};
static const uint16_t k_indices[6] = { 0, 1, 2, 2, 3, 0 };

/* ------------------------------------------------------------------ */
/* Environment probes (skip, never fail, without a Vulkan GPU)          */
/* ------------------------------------------------------------------ */

static uint32_t vulkan_gpu_count(void)
{
	VkApplicationInfo app;
	VkInstanceCreateInfo info;
	VkInstance instance = VK_NULL_HANDLE;
	uint32_t count = 0;
	memset(&app, 0, sizeof(app));
	app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	app.apiVersion = VK_API_VERSION_1_0;
	memset(&info, 0, sizeof(info));
	info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
	info.pApplicationInfo = &app;
	if(VK_SUCCESS != vkCreateInstance(&info, NULL, &instance))
		return 0;
	if(VK_SUCCESS != vkEnumeratePhysicalDevices(instance, &count, NULL))
		count = 0;
	vkDestroyInstance(instance, NULL);
	return count;
}

static int validation_layer_installed(void)
{
	uint32_t count = 0;
	uint32_t i = 0;
	int found = 0;
	if(VK_SUCCESS != vkEnumerateInstanceLayerProperties(&count, NULL) || 0 == count)
		return 0;
	VkLayerProperties* layers = (VkLayerProperties*)calloc(count, sizeof(VkLayerProperties));
	if(NULL == layers)
		return 0;
	if(VK_SUCCESS == vkEnumerateInstanceLayerProperties(&count, layers))
	{
		for(i = 0; i < count; i++)
			found |= (0 == strcmp("VK_LAYER_KHRONOS_validation", layers[i].layerName));
	}
	free(layers);
	return found;
}

/** Lines of the captured stdout containing needle (the first 5 echoed when echo). */
static int count_lines(const char* path, const char* needle, int echo)
{
	char line[1024];
	int count = 0;
	FILE* file = fopen(path, "r");
	if(NULL == file)
		return -1;
	while(NULL != fgets(line, sizeof(line), file))
	{
		if(NULL != strstr(line, needle))
		{
			count++;
			if(echo && count <= 5)
				fprintf(stderr, "    %s", line);
		}
	}
	fclose(file);
	return count;
}

/** host.log of the test: engine lines into the captured stdout (leak report checked there). */
static void test_log(void* user, abyssal_engine_log_level level, const char* message)
{
	(void)user;
	printf("engine log %d: %s\n", (int)level, message);
}

/* ------------------------------------------------------------------ */
/* Counting host allocator                                              */
/* ------------------------------------------------------------------ */

typedef struct test_allocator_user
{
	uint64_t live_blocks;
	uint64_t live_bytes;
	uint64_t calls;
} test_allocator_user;

static void* test_allocate(void* user, size_t size, size_t alignment)
{
	test_allocator_user* u = (test_allocator_user*)user;
	u->calls++;
	if(alignment > _Alignof(max_align_t))
		return NULL;
	void* ptr = malloc(size);
	if(ptr != NULL)
	{
		u->live_blocks++;
		u->live_bytes += size;
	}
	return ptr;
}

static void test_release(void* user, void* pointer, size_t size, size_t alignment)
{
	test_allocator_user* u = (test_allocator_user*)user;
	(void)alignment;
	if(pointer != NULL)
	{
		u->live_blocks--;
		u->live_bytes -= size;
		free(pointer);
	}
}

/* ------------------------------------------------------------------ */
/* Asset files                                                          */
/* ------------------------------------------------------------------ */

static void put_u32(unsigned char* p, uint32_t v)
{
	p[0] = (unsigned char)(v & 0xFFu);
	p[1] = (unsigned char)((v >> 8) & 0xFFu);
	p[2] = (unsigned char)((v >> 16) & 0xFFu);
	p[3] = (unsigned char)((v >> 24) & 0xFFu);
}

static int write_file(const char* path, const void* bytes, size_t size)
{
	FILE* f = fopen(path, "wb");
	if(NULL == f)
		return 0;
	const int ok = (1u == fwrite(bytes, size, 1, f));
	return (0 == fclose(f)) && ok;
}

/** Checkerboard of 8x8 cells (colours a / b) of the level 0 texels, little-endian RGBA8 words. */
static void fill_checker(uint32_t* texels, uint32_t a, uint32_t b)
{
	uint32_t x = 0, y = 0;
	for(y = 0; y < TEX_SIZE; y++)
		for(x = 0; x < TEX_SIZE; x++)
			texels[y * TEX_SIZE + x] = (0u == (((x >> 3) ^ (y >> 3)) & 1u)) ? a : b;
}

/** Engine raw texture file: RGBA8_UNORM, TEX_SIZE square, mip_levels (0 = full chain). */
static int write_atex(const char* path, const uint32_t* texels, uint32_t mip_levels)
{
	static unsigned char file[32u + TEX_SIZE * TEX_SIZE * 4u];
	memset(file, 0, 32);
	put_u32(file + 0, ABYSSAL_ASSET_TEXTURE_MAGIC);
	put_u32(file + 4, ABYSSAL_ASSET_FILE_VERSION);
	put_u32(file + 8, (uint32_t)ABYSSAL_FORMAT_RGBA8_UNORM);
	put_u32(file + 12, TEX_SIZE);
	put_u32(file + 16, TEX_SIZE);
	put_u32(file + 20, mip_levels);
	memcpy(file + 32, texels, TEX_SIZE * TEX_SIZE * 4u);
	return write_file(path, file, sizeof(file));
}

/** Engine raw mesh file of the quad (stride 16, 4 vertices, 6 UINT16 indices). */
static int write_amsh(const char* path)
{
	unsigned char file[32u + sizeof(k_vertices) + sizeof(k_indices)];
	memset(file, 0, 32);
	put_u32(file + 0, ABYSSAL_ASSET_MESH_MAGIC);
	put_u32(file + 4, ABYSSAL_ASSET_FILE_VERSION);
	put_u32(file + 8, 16u);
	put_u32(file + 12, 4u);
	put_u32(file + 16, 6u);
	put_u32(file + 20, (uint32_t)ABYSSAL_INDEX_TYPE_UINT16);
	memcpy(file + 32, k_vertices, sizeof(k_vertices));
	memcpy(file + 32 + sizeof(k_vertices), k_indices, sizeof(k_indices));
	return write_file(path, file, sizeof(file));
}

/** PNG of the texels (RGBA8) through libpng's simplified API. */
static int write_png(const char* path, const uint32_t* texels)
{
	png_image image;
	memset(&image, 0, sizeof(image));
	image.version = PNG_IMAGE_VERSION;
	image.width = TEX_SIZE;
	image.height = TEX_SIZE;
	image.format = PNG_FORMAT_RGBA;
	return 0 != png_image_write_to_file(&image, path, 0, texels, 0, NULL);
}

/* ------------------------------------------------------------------ */
/* Frames (application-driven)                                          */
/* ------------------------------------------------------------------ */

typedef struct gpu_test
{
	abyssal_platform_glfw* platform;
	abyssal_engine* engine;
	test_allocator_user* alloc;
	abyssal_engine_graphics_pipeline pipeline;
	abyssal_engine_asset mesh;
	abyssal_engine_mesh_asset quad;
	abyssal_engine_sampler sampler;
	abyssal_engine_binding_set set;   /**< Samples the texture asset paths.atex. */
	asset_paths paths;
	uint64_t frames;
	uint64_t frame_errors;
	abyssal_engine_status first_error;
} gpu_test;

/** One frame drawing the mesh asset quad twice, sampling set (0 = t->set). Returns stats.skip_reason. */
static uint32_t frame(gpu_test* t, abyssal_engine_binding_set set, abyssal_engine_frame_stats* stats)
{
	abyssal_engine_event events[64];
	uint32_t count = 0;
	uint32_t d = 0;
	abyssal_engine_acquired_frame* acquired = NULL;
	abyssal_engine_frame_skip skip = ABYSSAL_FRAME_SKIP_ERROR;
	abyssal_engine_cmd* cmd = NULL;
	const abyssal_engine_binding_set bound_set = (0u != set.id) ? set : t->set;
	abyssal_platform_glfw_poll_events(t->platform, events, 64, &count);
	(void)abyssal_engine_frame_begin(t->engine, abyssal_platform_glfw_now_ns(), events, count, NULL, 0);
	(void)abyssal_engine_frame_acquire(t->engine, &acquired, &skip);
	if(ABYSSAL_FRAME_RENDERED == skip && RETURN_SUCCESS == abyssal_engine_pass_begin(acquired, NULL, &cmd))
	{
		const abyssal_engine_buffer bound[1] = { t->quad.vertex_buffer };
		const uint64_t zero[1] = { 0 };
		abyssal_engine_cmd_bind_pipeline(cmd, t->pipeline);
		abyssal_engine_cmd_bind_vertex_buffers(cmd, 0, 1, bound, zero);
		abyssal_engine_cmd_bind_index_buffer(cmd, t->quad.index_buffer, 0, t->quad.index_type);
		for(d = 0; d < 2u; d++)
		{
			const float block[8] = { -0.5f + (float)d, 0.0f, 0.4f, 0.4f, 1.0f, 1.0f, 1.0f, 1.0f };
			uint32_t offset = 0;
			abyssal_engine_cmd_transient_uniform(cmd, BLOCK_SIZE, block, &offset);
			abyssal_engine_cmd_bind_binding_set(cmd, 0, bound_set, 1, &offset);
			abyssal_engine_cmd_draw_indexed(cmd, t->quad.index_count, 1, 0, 0, 0);
		}
		(void)abyssal_engine_pass_end(cmd);
	}
	const abyssal_engine_status status = abyssal_engine_frame_end(t->engine, stats, sizeof(*stats));
	t->frames++;
	if(RETURN_SUCCESS != status)
	{
		if(0u == t->frame_errors)
			t->first_error = status;
		t->frame_errors++;
	}
	return stats->skip_reason;
}

static void frames(gpu_test* t, uint32_t n, abyssal_engine_frame_stats* stats)
{
	const abyssal_engine_binding_set none = { 0 };
	uint32_t i = 0;
	for(i = 0; i < n; i++)
		(void)frame(t, none, stats);
}

/** Binding set from the pipeline layout: ring at binding 0, texture + sampler at binding 1. */
static abyssal_engine_status create_set(gpu_test* t, abyssal_engine_texture texture, const char* name, abyssal_engine_binding_set* out)
{
	abyssal_engine_binding_set_entry entries[2];
	abyssal_engine_binding_set_desc desc;
	memset(entries, 0, sizeof(entries));
	entries[0].binding = 0;
	entries[0].range = BLOCK_SIZE; // buffer { 0 }: the transient ring
	entries[1].binding = 1;
	entries[1].texture = texture;
	entries[1].sampler = t->sampler;
	memset(&desc, 0, sizeof(desc));
	desc.pipeline = t->pipeline;
	desc.set_index = 0;
	desc.entries = entries;
	desc.entry_count = 2;
	desc.debug_name = name;
	return abyssal_engine_create_binding_set(t->engine, &desc, out);
}

static abyssal_engine_texture texture_of(gpu_test* t, abyssal_engine_asset asset)
{
	abyssal_engine_texture texture = { 0 };
	(void)abyssal_engine_asset_texture(t->engine, asset, &texture);
	return texture;
}

static const renderer_texture* gpu_texture(const abyssal_engine* engine, abyssal_engine_texture handle)
{
	return texture_store_backend(&engine->textures, (uint32_t)(handle.id & 0xFFFFFFFFu));
}

/** Read back level 0 of handle (TEST ONLY, waits for the device) and compare it with expected. */
static int texture_equals(gpu_test* t, abyssal_engine_texture handle, const uint32_t* expected)
{
	static uint32_t read[TEX_SIZE * TEX_SIZE];
	memset(read, 0, sizeof(read));
	AbyssalReturnInfo info = renderer_test_read_texture(t->engine->renderer, gpu_texture(t->engine, handle), 0, read, sizeof(read));
	if(RETURN_SUCCESS != info.code)
	{
		fprintf(stderr, "  read-back failed: %s\n", abyssal_engine_status_string(info.code));
		return 0;
	}
	return 0 == memcmp(read, expected, sizeof(read));
}

static abyssal_engine_asset_stats asset_stats(gpu_test* t)
{
	abyssal_engine_asset_stats stats;
	memset(&stats, 0, sizeof(stats));
	(void)abyssal_engine_get_asset_stats(t->engine, &stats, sizeof(stats));
	return stats;
}

/* ------------------------------------------------------------------ */
/* Scenarios                                                            */
/* ------------------------------------------------------------------ */

static void scenario_assets(gpu_test* t, abyssal_engine_asset texture_asset, abyssal_engine_asset png_asset, const uint32_t* checker,
                            const uint32_t* other, int* failures)
{
	abyssal_engine_frame_stats stats;
	abyssal_engine_memory_stats memory;
	abyssal_engine* engine = t->engine;
	renderer* r = engine->renderer;

	/* 0. First surface: assets loaded before the device get their GPU part; the quad is drawn */
	frames(t, 3, &stats);
	if(!r->deviceReady || !r->swapchainReady)
	{
		CHECK(0, "device and swapchain created by the first surface");
		return;
	}
	CHECK(ABYSSAL_FRAME_RENDERED == stats.skip_reason && 1u == stats.rendered && RETURN_SUCCESS == stats.command_error,
	      "quad of the mesh asset drawn twice sampling the texture asset (no command error)");
	const abyssal_engine_texture texture = texture_of(t, texture_asset);
	const abyssal_engine_texture png_texture = texture_of(t, png_asset);
	CHECK(RETURN_SUCCESS == abyssal_engine_texture_status(engine, texture) && RETURN_SUCCESS == abyssal_engine_texture_status(engine, png_texture),
	      "asset textures created before the device are READY");
	CHECK(7u == gpu_texture(engine, texture)->mip_levels && 7u == gpu_texture(engine, png_texture)->mip_levels,
	      "full mip chains generated (64x64 = 7 levels)");
	CHECK(VK_FORMAT_R8G8B8A8_SRGB == gpu_texture(engine, png_texture)->format, "PNG asset: VK_FORMAT_R8G8B8A8_SRGB");
	CHECK(texture_equals(t, texture, checker), "raw texture asset: level 0 read back equals the file texels");
	CHECK(texture_equals(t, png_texture, checker), "PNG texture asset: level 0 read back equals the PNG pixels");

	/* 1. Deduplication: a second load returns the same asset, nothing read nor created */
	{
		abyssal_engine_asset again = { 0 };
		const abyssal_engine_asset_stats before = asset_stats(t);
		CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(engine, ABYSSAL_ASSET_TEXTURE, t->paths.atex, &again) && again.id == texture_asset.id,
		      "same path -> same asset");
		const abyssal_engine_asset_stats after = asset_stats(t);
		CHECK(before.loads == after.loads && before.reuses + 1u == after.reuses, "served without reading the file");
		CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(engine, again), "extra reference released");
	}

	/* 2. Budget eviction on the device: a cached asset makes room for a new load */
	t->frame_errors = 0;
	{
		uint32_t unloaded = 0;
		CHECK(RETURN_SUCCESS == abyssal_engine_unload_unused_assets(engine, &unloaded) && 2u == unloaded && 0u == asset_stats(t).cached,
		      "the two shader assets released after the pipeline creation were cached: unloaded");
		abyssal_engine_asset spare = { 0 }, extra = { 0 }, refused = { 7 };
		CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(engine, ABYSSAL_ASSET_TEXTURE, t->paths.spare, &spare), "spare texture asset loaded");
		const abyssal_engine_texture spare_texture = texture_of(t, spare);
		frames(t, 2, &stats);
		CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(engine, spare) && 1u == asset_stats(t).cached, "spare released: cached");
		CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(engine, &memory, sizeof(memory)), "memory stats before the budget");
		const uint64_t gpu = memory.category[ABYSSAL_MEMORY_GPU].current;
		CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(engine, ABYSSAL_MEMORY_GPU, gpu), "GPU budget set to its current use");
		const uint64_t evictions = asset_stats(t).budget_evictions;
		CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(engine, ABYSSAL_ASSET_TEXTURE, t->paths.extra, &extra),
		      "load under the budget succeeds by evicting the cached asset");
		CHECK(evictions + 1u == asset_stats(t).budget_evictions && 0u == asset_stats(t).cached, "one budget eviction, cache empty");
		CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_texture_status(engine, spare_texture), "evicted texture handle stale");
		CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(engine, &memory, sizeof(memory)) && memory.category[ABYSSAL_MEMORY_GPU].current <= gpu,
		      "GPU use within the budget");
		CHECK(MEMORY_BUDGET_EXCEEDED_EXCEPTION == abyssal_engine_load_asset(engine, ABYSSAL_ASSET_TEXTURE, t->paths.spare, &refused) && 0u == refused.id,
		      "referenced assets are never evicted: MEMORY_BUDGET_EXCEEDED_EXCEPTION");
		CHECK(RETURN_SUCCESS == abyssal_engine_texture_status(engine, texture_of(t, extra)), "the referenced asset kept its texture");
		CHECK(RETURN_SUCCESS == abyssal_engine_set_memory_budget(engine, ABYSSAL_MEMORY_GPU, ABYSSAL_MEMORY_UNLIMITED), "GPU budget lifted");
		CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(engine, extra), "extra released");
		frames(t, 4, &stats);
		CHECK(0u == t->frame_errors, "frames clean during the budget scenario");
	}

	/* 3. Destroy in flight: the last reference of a texture asset sampled by the frame just submitted */
	{
		abyssal_engine_asset spare = { 0 };
		abyssal_engine_binding_set spare_set = { 0 };
		CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(engine, ABYSSAL_ASSET_TEXTURE, t->paths.spare, &spare), "spare reloaded");
		const abyssal_engine_texture spare_texture = texture_of(t, spare);
		CHECK(RETURN_SUCCESS == create_set(t, spare_texture, "spare-set", &spare_set), "binding set on the spare asset texture");
		(void)frame(t, spare_set, &stats);
		(void)frame(t, spare_set, &stats);
		CHECK(1u == stats.rendered && RETURN_SUCCESS == stats.command_error, "frame sampling the spare asset submitted");
		CHECK(texture_equals(t, spare_texture, other), "spare asset texels read back");
		(void)frame(t, spare_set, &stats);
		const uint64_t idle = renderer_idle_count(r);
		const VkImage image = gpu_texture(engine, spare_texture)->image;
		CHECK(RETURN_SUCCESS == abyssal_engine_set_asset_cache_limit(engine, 0), "cache limit 0: released assets are evicted at once");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(engine, spare_set) && RETURN_SUCCESS == abyssal_engine_release_asset(engine, spare),
		      "set destroyed and last asset reference released while in flight");
		CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == abyssal_engine_texture_status(engine, spare_texture)
		      && VK_NULL_HANDLE != image && image == gpu_texture(engine, spare_texture)->image, "evicted: handle stale, VkImage still alive");
		frames(t, 4, &stats);
		CHECK(VK_NULL_HANDLE == gpu_texture(engine, spare_texture)->image, "VkImage released once its serial completed");
		CHECK(idle == renderer_idle_count(r), "no vkDeviceWaitIdle from the release to the destruction");
		CHECK(RETURN_SUCCESS == abyssal_engine_set_asset_cache_limit(engine, ABYSSAL_MEMORY_UNLIMITED), "cache limit lifted");
	}

	/* 4. Leak at teardown: one asset left referenced */
	{
		abyssal_engine_asset leak = { 0 };
		CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(engine, ABYSSAL_ASSET_TEXTURE, t->paths.leak, &leak), "asset left referenced for the leak report");
	}
	frames(t, 1, &stats);
	CHECK(0u == t->frame_errors, "no frame error in the scenario");
	if(0u != t->frame_errors)
		fprintf(stderr, "  first frame error: %s\n", abyssal_engine_status_string(t->first_error));
}

static void scenario_negative(gpu_test* t)
{
	abyssal_engine_frame_stats stats;
	abyssal_engine_asset spare = { 0 };
	abyssal_engine_binding_set spare_set = { 0 };
	frames(t, 3, &stats);
	(void)abyssal_engine_load_asset(t->engine, ABYSSAL_ASSET_TEXTURE, t->paths.spare, &spare);
	(void)create_set(t, texture_of(t, spare), "spare-set", &spare_set);
	(void)frame(t, spare_set, &stats);
	t->engine->retire_immediately = 1; // TEST ONLY: unsafe immediate release
	(void)frame(t, spare_set, &stats);
	(void)abyssal_engine_set_asset_cache_limit(t->engine, 0);
	(void)abyssal_engine_release_asset(t->engine, spare); // evicted: texture released at once while in flight
	(void)abyssal_engine_destroy_binding_set(t->engine, spare_set);
	frames(t, 2, &stats);
}

int main(int argc, char** argv)
{
	static uint32_t checker[TEX_SIZE * TEX_SIZE];
	static uint32_t other[TEX_SIZE * TEX_SIZE];
	int failures_count = 0;
	int* failures = &failures_count;
	const char* log_path = "055_test_gpu_assets.log";
	int negative = 0;
	int i = 0;
	for(i = 1; i < argc; i++)
	{
		if(0 == strcmp("--negative-control", argv[i]))
			negative = 1;
		else if(0 == strcmp("--log", argv[i]) && i + 1 < argc)
			log_path = argv[++i];
		else
		{
			fprintf(stderr, "usage: %s [--negative-control] [--log <file>]\n", argv[0]);
			return 1;
		}
	}
	fprintf(stderr, "Abyssal Engine GPU asset tests%s\n", negative ? " (negative control)" : "");

	const int validation = validation_layer_installed();
	if(negative && !validation)
	{
		fprintf(stderr, "SKIP: VK_LAYER_KHRONOS_validation not installed (negative control needs it)\n");
		return TEST_SKIPPED;
	}
	if(0 == vulkan_gpu_count())
	{
		fprintf(stderr, "SKIP: no Vulkan driver or GPU\n");
		return TEST_SKIPPED;
	}
	FILE* probe = fopen(VERT_PATH, "rb");
	if(NULL == probe)
	{
		fprintf(stderr, "SKIP: demo shaders not built (%s)\n", VERT_PATH);
		return TEST_SKIPPED;
	}
	fclose(probe);
	gpu_test t;
	memset(&t, 0, sizeof(t));
	// tst/out/ under make (gitignored), the current directory under CTest (the build directory)
	asset_paths_init(&(t.paths), "tst/out/");
	fill_checker(checker, 0xFF2040E0u, 0xFFE0E0E0u);
	fill_checker(other, 0xFF10A010u, 0xFF101010u);
	if(!write_amsh(t.paths.mesh))
		asset_paths_init(&(t.paths), "");
	// Textures read back have mips (TEST ONLY read-back needs the transfer source usage of the blits)
	if(!write_amsh(t.paths.mesh) || !write_atex(t.paths.atex, checker, 0) || !write_png(t.paths.png, checker)
	   || !write_atex(t.paths.spare, other, 0) || !write_atex(t.paths.extra, other, 1) || !write_atex(t.paths.leak, other, 1))
	{
		fprintf(stderr, "FAIL: cannot write the asset files (tst/out/ or the current directory)\n");
		return 1;
	}
	if(NULL == freopen(log_path, "w", stdout))
	{
		fprintf(stderr, "FAIL: cannot write %s\n", log_path);
		return 1;
	}

	abyssal_platform_glfw_config pcfg;
	abyssal_platform_glfw_config_init(&pcfg);
	pcfg.title = "055 GPU assets";
	pcfg.fullscreen = 0;
	pcfg.width = 320;
	pcfg.height = 240;
	if(RETURN_SUCCESS != abyssal_platform_glfw_init(&pcfg, &(t.platform)))
	{
		fprintf(stderr, "SKIP: no window system (abyssal_platform_glfw_init failed)\n");
		return TEST_SKIPPED;
	}
	glfwHideWindow(abyssal_platform_glfw_window_of(t.platform));
	abyssal_engine_host host;
	abyssal_platform_glfw_fill_host(t.platform, &host);
	host.log = test_log;

	abyssal_engine_config config;
	abyssal_engine_config_init(&config);
	memset(&(config.settings), 0, sizeof(config.settings));
	config.settings.debug = validation;
	(void)gpu_test_select(&(config.settings));
	config.memory.policy = ABYSSAL_MEMORY_POLICY_CONTROLLED; // budgets enforced (scenario 2), none set yet
	config.transient_ring_bytes = 1024;
	abyssal_platform_glfw_file_source(&(config.assets.source));
	test_allocator_user alloc;
	memset(&alloc, 0, sizeof(alloc));
	config.allocator.user = &alloc;
	config.allocator.allocate = test_allocate;
	config.allocator.release = test_release;
	t.alloc = &alloc;

	abyssal_engine_status status = abyssal_engine_create(&host, &config, &(t.engine));
	CHECK(RETURN_SUCCESS == status, "engine created with the platform file source");
	if(RETURN_SUCCESS == status)
	{
		/* Before the first frame: no device yet (SURFACE_CREATED is still queued) */
		abyssal_engine_asset vert = { 0 }, frag = { 0 }, texture_asset = { 0 }, png_asset = { 0 };
		const void* code[2] = { NULL, NULL };
		uint64_t code_size[2] = { 0, 0 };
		int created = (RETURN_SUCCESS == abyssal_engine_load_asset(t.engine, ABYSSAL_ASSET_SHADER, VERT_PATH, &vert));
		created &= (RETURN_SUCCESS == abyssal_engine_load_asset(t.engine, ABYSSAL_ASSET_SHADER, FRAG_PATH, &frag));
		created &= (RETURN_SUCCESS == abyssal_engine_asset_bytes(t.engine, vert, &code[0], &code_size[0]));
		created &= (RETURN_SUCCESS == abyssal_engine_asset_bytes(t.engine, frag, &code[1], &code_size[1]));
		CHECK(created && 0u < code_size[0] && 0u == code_size[0] % 4u && 0u < code_size[1], "shader assets loaded (SPIR-V words)");

		abyssal_engine_shader_desc shaders[2];
		memset(shaders, 0, sizeof(shaders));
		shaders[0].stage = ABYSSAL_SHADER_STAGE_VERTEX;
		shaders[0].code = code[0];
		shaders[0].size_bytes = (size_t)code_size[0];
		shaders[0].entry_point = "main";
		shaders[1].stage = ABYSSAL_SHADER_STAGE_FRAGMENT;
		shaders[1].code = code[1];
		shaders[1].size_bytes = (size_t)code_size[1];
		shaders[1].entry_point = "main";
		abyssal_engine_vertex_binding_desc binding;
		abyssal_engine_vertex_attribute_desc attributes[2];
		memset(&binding, 0, sizeof(binding));
		memset(attributes, 0, sizeof(attributes));
		binding.binding = 0;
		binding.stride = 16u;
		binding.input_rate = ABYSSAL_VERTEX_INPUT_RATE_VERTEX;
		attributes[0].location = 0;
		attributes[0].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X2;
		attributes[1].location = 1;
		attributes[1].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X2;
		attributes[1].offset = 8u;
		abyssal_engine_descriptor_binding set_bindings[2];
		memset(set_bindings, 0, sizeof(set_bindings));
		set_bindings[0].binding = 0;
		set_bindings[0].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC;
		set_bindings[0].count = 1;
		set_bindings[0].stage_flags = ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX);
		set_bindings[1].binding = 1;
		set_bindings[1].type = ABYSSAL_DESCRIPTOR_COMBINED_IMAGE_SAMPLER;
		set_bindings[1].count = 1;
		set_bindings[1].stage_flags = ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_FRAGMENT);
		abyssal_engine_descriptor_set_layout_desc set_layout;
		set_layout.bindings = set_bindings;
		set_layout.binding_count = 2;
		abyssal_engine_graphics_pipeline_desc desc;
		memset(&desc, 0, sizeof(desc));
		desc.shaders = shaders;
		desc.shader_count = 2;
		desc.layout.set_layouts = &set_layout;
		desc.layout.set_layout_count = 1;
		desc.vertex_input.bindings = &binding;
		desc.vertex_input.binding_count = 1;
		desc.vertex_input.attributes = attributes;
		desc.vertex_input.attribute_count = 2;
		abyssal_engine_sampler_desc sdesc;
		memset(&sdesc, 0, sizeof(sdesc));
		sdesc.mag_filter = ABYSSAL_FILTER_NEAREST;
		sdesc.min_filter = ABYSSAL_FILTER_LINEAR;
		sdesc.mipmap_mode = ABYSSAL_MIPMAP_MODE_LINEAR;
		sdesc.debug_name = "asset-sampler";

		created = (RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(t.engine, &desc, &(t.pipeline)));
		created &= (RETURN_SUCCESS == abyssal_engine_load_asset(t.engine, ABYSSAL_ASSET_MESH, t.paths.mesh, &(t.mesh)));
		created &= (RETURN_SUCCESS == abyssal_engine_asset_mesh(t.engine, t.mesh, &(t.quad), sizeof(t.quad)));
		created &= (RETURN_SUCCESS == abyssal_engine_load_asset(t.engine, ABYSSAL_ASSET_TEXTURE, t.paths.atex, &texture_asset));
		created &= (RETURN_SUCCESS == abyssal_engine_load_asset(t.engine, ABYSSAL_ASSET_TEXTURE, t.paths.png, &png_asset));
		created &= (RETURN_SUCCESS == abyssal_engine_create_sampler(t.engine, &sdesc, &(t.sampler)));
		created &= (RETURN_SUCCESS == create_set(&t, texture_of(&t, texture_asset), "asset-set", &(t.set)));
		CHECK(created, "pipeline from shader assets, mesh and texture assets, sampler, binding set created before the device");
		CHECK(4u == t.quad.vertex_count && 6u == t.quad.index_count && 16u == t.quad.vertex_stride, "mesh asset: 4 vertices, 6 indices, stride 16");
		// The pipeline keeps its own copy of the SPIR-V: the shader assets can go now / le pipeline a sa copie
		CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(t.engine, vert) && RETURN_SUCCESS == abyssal_engine_release_asset(t.engine, frag),
		      "shader assets released after the pipeline creation");
		if(negative)
			scenario_negative(&t);
		else
			scenario_assets(&t, texture_asset, png_asset, checker, other, failures);
		// Everything but the leak asset given back (cached, destroyed silently at destroy) / tout sauf la fuite
		CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(t.engine, texture_asset) && RETURN_SUCCESS == abyssal_engine_release_asset(t.engine, png_asset)
		      && RETURN_SUCCESS == abyssal_engine_release_asset(t.engine, t.mesh), "mesh and texture assets released");
		abyssal_engine_destroy(t.engine);
		CHECK(0u == alloc.live_blocks && 0u == alloc.live_bytes, "every engine host allocation released at destroy");
	}
	abyssal_platform_glfw_shutdown(t.platform);
	fflush(stdout);

	if(!negative)
	{
		char needle[128];
		snprintf(needle, sizeof(needle), "'%s' still referenced at shutdown", t.paths.leak);
		CHECK(1 == count_lines(log_path, needle, 0), "asset left referenced listed by path at destroy");
		CHECK(1 == count_lines(log_path, "still referenced at shutdown", 0), "only that asset listed (the others were released)");
		CHECK(0 == count_lines(log_path, "GPU allocation(s) still alive at device destruction", 1), "GPU allocator empty at device destruction");
	}
	const int messages = count_lines(log_path, "validation layer:", 1);
	if(negative)
		CHECK(messages > 0, "negative control: a texture asset evicted in flight is reported by the validation layer");
	else if(validation)
		CHECK(0 == messages, "no validation message (asset uploads, mips, draws, budget eviction, destroy in flight, teardown)");
	else
		fprintf(stderr, "  note: VK_LAYER_KHRONOS_validation not installed, validation not checked\n");

	if(0 != failures_count)
	{
		fprintf(stderr, "%d failure(s), engine output in %s\n", failures_count, log_path);
		return 1;
	}
	fprintf(stderr, "All GPU asset tests passed%s\n", negative ? " (negative control)" : "");
	return 0;
}
