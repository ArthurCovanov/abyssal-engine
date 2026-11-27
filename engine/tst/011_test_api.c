/**
 * @file    011_test_api.c
 * @brief   Headless unit tests of the public engine API (api/engine.h).
 *
 * @details Links only libabyssal_engine.a and its dependencies: no GLFW, no
 *          window, no GPU. Covers config_init, query_memory, the argument
 *          and memory-block errors of abyssal_engine_create, a headless
 *          frame lifecycle (frame index, quit, surface events without a
 *          surface, input events, render no-op, present never called),
 *          destroy semantics, shader description validation (create and
 *          query_memory, status per rule, copy of descriptions / words / entry
 *          points into the block, no-shader rule with a surface bridge), pipeline
 *          layout validation (create and query_memory, copy of ranges / set
 *          layouts / bindings into the block, order of the status codes), status
 *          strings and the argument checks of abyssal_engine_list_gpus (its
 *          success path needs Vulkan and is not called here).
 *
 * @par Français
 *          Tests unitaires headless de l'API publique (api/engine.h) : seulement
 *          libabyssal_engine.a et ses dépendances, sans GLFW, sans fenêtre ni GPU.
 *          Couvre config_init, query_memory, les erreurs d'arguments et de bloc
 *          mémoire de abyssal_engine_create, le cycle de frame headless, la fin
 *          de vie (destroy), la validation des descriptions de shaders et du
 *          pipeline layout et les chaînes de statut.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api/engine.h"
#include "core/engine_core.h" /* white box: the shader copy of test_shader_copy */
#include "shader_test_module.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/**
 * @brief   Create a headless engine with a malloc'd memory block.
 *
 * @par Français
 *          Crée un moteur headless avec un bloc mémoire malloc.
 *
 * @param[in]  host       Host services (no surface bridge).
 * @param[out] block_out  Memory block to free after destroy.
 * @return  The engine, or NULL on failure (reported by CHECK).
 */
static abyssal_engine* create_headless(const abyssal_engine_host* host, void** block_out, int* failures)
{
	abyssal_engine_config config;
	abyssal_engine_config_init(&config);
	abyssal_engine_memory_req req = abyssal_engine_query_memory(&config);
	void* block = malloc(req.size);
	CHECK(NULL != block, "malloc memory block");
	abyssal_engine_memory memory = { block, req.size };
	abyssal_engine* engine = NULL;
	abyssal_engine_status status = abyssal_engine_create(host, &config, &memory, &engine);
	CHECK(RETURN_SUCCESS == status && NULL != engine, "create headless engine");
	*block_out = block;
	return engine;
}

/** Destroy the engine then release its block (both safe with NULL). */
static void destroy_headless(abyssal_engine* engine, void* block)
{
	abyssal_engine_destroy(engine);
	free(block);
}

static void test_config_init(int* failures)
{
	abyssal_engine_config config;
	memset(&config, 0xAB, sizeof(config));
	abyssal_engine_config_init(&config);
	CHECK(ABYSSAL_ENGINE_API_VERSION == config.api_version, "config_init api_version");
	CHECK(NULL == config.settings.version && NULL == config.settings.gpu, "config_init strings NULL");
	CHECK(NULL == config.graphics_pipeline.shaders && 0 == config.graphics_pipeline.shader_count, "config_init shaders empty");
	CHECK(NULL == config.graphics_pipeline.layout.push_constant_ranges && 0 == config.graphics_pipeline.layout.push_constant_range_count
	      && NULL == config.graphics_pipeline.layout.set_layouts && 0 == config.graphics_pipeline.layout.set_layout_count,
	      "config_init pipeline layout empty");
	CHECK(NULL == config.graphics_pipeline.vertex_input.bindings && 0 == config.graphics_pipeline.vertex_input.binding_count
	      && NULL == config.graphics_pipeline.vertex_input.attributes && 0 == config.graphics_pipeline.vertex_input.attribute_count,
	      "config_init vertex input empty");
	abyssal_engine_pipeline_state_desc zero_state;
	memset(&zero_state, 0, sizeof(zero_state));
	CHECK(0 == memcmp(&zero_state, &(config.graphics_pipeline.state), sizeof(zero_state)), "config_init pipeline states all zero (defaults)");
	CHECK(0 == config.settings.debug && 0 == config.settings.has_gpu_id, "config_init debug/has_gpu_id zero");
	CHECK(0 == config.settings.gpu_vendor_id && 0 == config.settings.gpu_device_id, "config_init gpu ids zero");
	CHECK(0 == config.settings.gpu_instance && 0 == config.settings.gpu_calculation, "config_init gpu scalars zero");
	CHECK(0 == config.settings.available_gpu_calculation, "config_init available_gpu_calculation zero");
	CHECK(0 == config.sim_step_ns && 0 == config.max_steps_per_frame && 0 == config.max_pending_events, "config_init tunables zero (engine picks defaults)");
	abyssal_engine_config_init(NULL); /* must not crash */
	printf("  ok config_init\n");
}

static void test_query_memory(int* failures)
{
	abyssal_engine_config config;
	abyssal_engine_config_init(&config);
	abyssal_engine_memory_req req = abyssal_engine_query_memory(&config);
	CHECK(req.size > 0, "query_memory size > 0");
	CHECK(req.alignment > 0 && req.alignment <= _Alignof(max_align_t), "query_memory alignment in (0, alignof(max_align_t)]");

	config.api_version = 0;
	CHECK(0 == abyssal_engine_query_memory(&config).size, "query_memory bad api_version -> size 0");
	CHECK(0 == abyssal_engine_query_memory(NULL).size, "query_memory NULL -> size 0");

	abyssal_engine_config_init(&config);
	config.settings.version = "1";
	size_t small = abyssal_engine_query_memory(&config).size;
	config.settings.version = "a much longer version string, copied into the memory block";
	size_t large = abyssal_engine_query_memory(&config).size;
	CHECK(large > small, "query_memory grows with settings strings");
	printf("  ok query_memory (size %zu, alignment %zu)\n", req.size, req.alignment);
}

static void test_create_errors(int* failures)
{
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	abyssal_engine_config config;
	abyssal_engine_config_init(&config);
	abyssal_engine_memory_req req = abyssal_engine_query_memory(&config);
	void* block = malloc(req.size + 2 * req.alignment);
	CHECK(NULL != block, "malloc error-test block");
	abyssal_engine_memory memory = { block, req.size };
	abyssal_engine* engine = (abyssal_engine*)1;

	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_create(NULL, &config, &memory, &engine), "create NULL host");
	CHECK(NULL == engine, "out NULL after NULL host");
	engine = (abyssal_engine*)1;
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_create(&host, NULL, &memory, &engine), "create NULL config");
	CHECK(NULL == engine, "out NULL after NULL config");
	engine = (abyssal_engine*)1;
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_create(&host, &config, NULL, &engine), "create NULL memory");
	CHECK(NULL == engine, "out NULL after NULL memory");
	engine = (abyssal_engine*)1;
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_create(&host, &config, &memory, NULL), "create NULL out");

	config.api_version = 1;
	engine = (abyssal_engine*)1;
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_create(&host, &config, &memory, &engine), "create bad api_version");
	CHECK(NULL == engine, "out NULL after bad api_version");
	abyssal_engine_config_init(&config);

	abyssal_engine_memory small = { block, req.size - 1 };
	engine = (abyssal_engine*)1;
	CHECK(ENGINE_MEMORY_EXCEPTION == abyssal_engine_create(&host, &config, &small, &engine), "create block size-1");
	CHECK(NULL == engine, "out NULL after small block");

	abyssal_engine_memory misaligned = { (char*)block + 1, req.size };
	engine = (abyssal_engine*)1;
	if(req.alignment > 1)
	{
		CHECK(ENGINE_MEMORY_EXCEPTION == abyssal_engine_create(&host, &config, &misaligned, &engine), "create misaligned base");
		CHECK(NULL == engine, "out NULL after misaligned base");
	}

	abyssal_engine_memory nullBase = { NULL, req.size };
	engine = (abyssal_engine*)1;
	CHECK(ENGINE_MEMORY_EXCEPTION == abyssal_engine_create(&host, &config, &nullBase, &engine), "create NULL base");
	CHECK(NULL == engine, "out NULL after NULL base");

	abyssal_engine_host withExtensions = host;
	withExtensions.vk_instance_extension_count = 2;
	withExtensions.vk_instance_extensions = NULL;
	engine = (abyssal_engine*)1;
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_create(&withExtensions, &config, &memory, &engine), "create extension count without list");
	CHECK(NULL == engine, "out NULL after extension error");

	free(block);
	printf("  ok create argument and memory-block errors\n");
}

static void test_headless_success(int* failures)
{
	char version[16] = "1.0.0";
	char gpu[16] = "Intel";
	abyssal_engine_config config;
	abyssal_engine_config_init(&config);
	config.settings.version = version;
	config.settings.gpu = gpu;
	abyssal_engine_memory_req req = abyssal_engine_query_memory(&config);
	void* block = malloc(req.size);
	CHECK(NULL != block, "malloc success block");
	abyssal_engine_memory memory = { block, req.size };
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	abyssal_engine* engine = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &memory, &engine), "create with settings strings");
	CHECK(NULL != engine, "engine pointer set");
	CHECK((char*)engine >= (char*)block && (char*)engine < (char*)block + req.size, "engine lives inside the host block");

	/* The engine must copy the strings: overwrite the host buffers. */
	strcpy(version, "XXXXX");
	strcpy(gpu, "YYYYY");

	abyssal_engine_frame_stats stats;
	memset(&stats, 0xFF, sizeof(stats));
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 1000, NULL, 0, &stats), "frame 0 success");
	CHECK(0 == stats.frame_index, "frame 0 index");
	CHECK(0 == stats.rendered && 0 == stats.has_surface && 0 == stats.quit_requested, "frame 0 headless flags");
	CHECK(RETURN_SUCCESS == abyssal_engine_last_error(engine).code, "no error after frame 0");

	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 2000, NULL, 0, &stats), "frame 1 success");
	CHECK(1 == stats.frame_index, "frame 1 index");
	CHECK(0 == stats.rendered && 0 == stats.has_surface, "frame 1 headless flags");

	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 3000, NULL, 0, NULL), "frame with NULL stats");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_frame(engine, 4000, NULL, 1, &stats), "event_count 1 with NULL events");

	CHECK(RETURN_SUCCESS == abyssal_engine_render(engine, NULL, NULL, 0.5f), "render headless no-op");

	destroy_headless(engine, block);
	printf("  ok headless frame lifecycle and settings copy\n");
}

static void test_quit_event(int* failures)
{
	void* block = NULL;
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	abyssal_engine* engine = create_headless(&host, &block, failures);
	CHECK(NULL != engine, "engine for quit test");

	abyssal_engine_event quit;
	memset(&quit, 0, sizeof(quit));
	quit.type = ABYSSAL_EV_QUIT;
	abyssal_engine_frame_stats stats;
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 1000, &quit, 1, &stats), "frame with QUIT");
	CHECK(1 == stats.quit_requested, "QUIT sets quit_requested");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 2000, NULL, 0, &stats), "frame after QUIT");
	CHECK(1 == stats.quit_requested, "quit_requested stays 1");

	destroy_headless(engine, block);
	printf("  ok QUIT event is latched\n");
}

static void test_surface_and_input_events(int* failures)
{
	void* block = NULL;
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	abyssal_engine* engine = create_headless(&host, &block, failures);
	CHECK(NULL != engine, "engine for surface test");

	abyssal_engine_event ev;
	abyssal_engine_frame_stats stats;

	/* SURFACE_CREATED without vk_create_surface: refused, engine still usable. */
	memset(&ev, 0, sizeof(ev));
	ev.type = ABYSSAL_EV_SURFACE_CREATED;
	ev.data.surface.width_px = 1280;
	ev.data.surface.height_px = 720;
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_frame(engine, 1000, &ev, 1, &stats), "SURFACE_CREATED headless refused");
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_last_error(engine).code, "last_error after refused surface");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 2000, NULL, 0, &stats), "frame after refused surface");
	CHECK(0 == stats.has_surface && 0 == stats.rendered, "no surface after refused SURFACE_CREATED");

	/* RESIZED / DESTROYED without a surface: nothing to do. */
	memset(&ev, 0, sizeof(ev));
	ev.type = ABYSSAL_EV_SURFACE_RESIZED;
	ev.data.surface.width_px = 800;
	ev.data.surface.height_px = 600;
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 3000, &ev, 1, &stats), "SURFACE_RESIZED without surface");
	memset(&ev, 0, sizeof(ev));
	ev.type = ABYSSAL_EV_SURFACE_DESTROYED;
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 4000, &ev, 1, &stats), "SURFACE_DESTROYED without surface");

	/* Input event: queued, success. */
	memset(&ev, 0, sizeof(ev));
	ev.type = ABYSSAL_EV_KEY_DOWN;
	ev.data.key.key = ABYSSAL_KEY_A;
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 5000, &ev, 1, &stats), "KEY_DOWN accepted");
	CHECK(1 == stats.events_received, "events_received counts the batch");

	destroy_headless(engine, block);
	printf("  ok surface events without surface, input events\n");
}

typedef struct present_ctx
{
	int present_calls;
} present_ctx;

static void count_present(void* user)
{
	present_ctx* ctx = (present_ctx*)user;
	ctx->present_calls++;
}

static void test_present_never_called_headless(int* failures)
{
	void* block = NULL;
	present_ctx ctx = {0};
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	host.user = &ctx;
	host.present = count_present;
	abyssal_engine* engine = create_headless(&host, &block, failures);
	CHECK(NULL != engine, "engine for present test");

	abyssal_engine_frame_stats stats;
	for(int i = 0; i < 3; i++)
		CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 1000 + (uint64_t)i * 1000, NULL, 0, &stats), "frame with present callback");
	CHECK(RETURN_SUCCESS == abyssal_engine_render(engine, NULL, NULL, 0.5f), "render with present callback");
	CHECK(0 == ctx.present_calls, "present not called without surface");

	destroy_headless(engine, block);
	printf("  ok present callback never called headless\n");
}

static void test_destroy(int* failures)
{
	void* block = NULL;
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	abyssal_engine* engine = create_headless(&host, &block, failures);
	CHECK(NULL != engine, "engine for destroy test");

	abyssal_engine_destroy(engine);
	abyssal_engine_frame_stats stats;
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_frame(engine, 1000, NULL, 0, &stats), "frame after destroy");
	abyssal_engine_destroy(engine); /* twice: harmless */
	abyssal_engine_destroy(NULL);   /* NULL: harmless */
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_frame(NULL, 1000, NULL, 0, &stats), "frame NULL engine");
	free(block);
	printf("  ok destroy semantics\n");
}

static void test_status_strings(int* failures)
{
	CHECK(0 == strcmp(abyssal_engine_status_string(RETURN_SUCCESS), "Success"), "status string success");
	CHECK(0 == strcmp(abyssal_engine_status_string(ENGINE_MEMORY_EXCEPTION), "Engine memory block missing, too small or misaligned"), "status string engine memory");
	CHECK(0 == strcmp(abyssal_engine_status_string((abyssal_engine_status)9999), "Unknown error code"), "status string unknown");
	CHECK(0 == strcmp(abyssalReturnCodeToString(RETURN_SUCCESS), "Success"), "abyssalReturnCodeToString direct");
	CHECK(NULL != abyssal_engine_version() && '\0' != abyssal_engine_version()[0], "version non-empty");
	CHECK(sizeof(abyssal_engine_event) == 32, "event is 32 bytes");
	printf("  ok status strings, version, event size (version %s)\n", abyssal_engine_version());
}

/* Minimal SPIR-V: header (magic, version, generator, bound, schema) + OpEntryPoint
   Vertex "main" + OpEntryPoint Fragment "main" ("main" = 0x6e69616d, then NUL word).
   Never given to Vulkan here. */
static const uint32_t k_spv[15] = {
	0x07230203u, 0x00010000u, 0, 8, 0,
	0x0005000Fu, 0, 1, 0x6e69616du, 0,
	0x0005000Fu, 4, 2, 0x6e69616du, 0
};

typedef struct surface_ctx
{
	int surface_calls;
} surface_ctx;

/** Stand-in vk_create_surface: must never be called by these tests. */
static abyssal_engine_status fake_create_surface(void* user, void* vk_instance, uint64_t* vk_surface)
{
	surface_ctx* ctx = (surface_ctx*)user;
	(void)vk_instance;
	(void)vk_surface;
	ctx->surface_calls++;
	return RETURN_SUCCESS;
}

/** One description (stage, code, size, entry point). */
static abyssal_engine_shader_desc shader_desc(abyssal_engine_shader_stage stage, const uint32_t* code,
                                              size_t size_bytes, const char* entry_point)
{
	abyssal_engine_shader_desc desc;
	desc.stage = stage;
	desc.code = code;
	desc.size_bytes = size_bytes;
	desc.entry_point = entry_point;
	return desc;
}

/** shaders[0..1] = valid VERTEX + FRAGMENT descriptions on k_spv. */
static void valid_pair(abyssal_engine_shader_desc shaders[2])
{
	shaders[0] = shader_desc(ABYSSAL_SHADER_STAGE_VERTEX, k_spv, sizeof(k_spv), "main");
	shaders[1] = shader_desc(ABYSSAL_SHADER_STAGE_FRAGMENT, k_spv, sizeof(k_spv), "main");
}

/** Default config pointing to count descriptions. */
static void config_with_shaders(abyssal_engine_config* config, const abyssal_engine_shader_desc* shaders, uint32_t count)
{
	abyssal_engine_config_init(config);
	config->graphics_pipeline.shaders = shaders;
	config->graphics_pipeline.shader_count = count;
}

/** Block size large enough for every config used in test_shader_descriptions. */
static size_t shader_block_size(void)
{
	abyssal_engine_shader_desc shaders[2];
	abyssal_engine_config config;
	valid_pair(shaders);
	config_with_shaders(&config, shaders, 2);
	return abyssal_engine_query_memory(&config).size;
}

/** An invalid shader set: query_memory size 0 and create returns expected. */
static void expect_shaders_rejected(const char* what, const abyssal_engine_shader_desc* shaders, uint32_t count,
                                    abyssal_engine_status expected, int* failures)
{
	char msg[160];
	abyssal_engine_config config;
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	config_with_shaders(&config, shaders, count);

	snprintf(msg, sizeof(msg), "query_memory size 0 for %s", what);
	CHECK(0 == abyssal_engine_query_memory(&config).size, msg);

	size_t size = shader_block_size();
	void* block = malloc(size);
	CHECK(NULL != block, "malloc shader rejection block");
	abyssal_engine_memory memory = { block, size };
	abyssal_engine* engine = (abyssal_engine*)1;
	snprintf(msg, sizeof(msg), "create %s for %s", abyssal_engine_status_string(expected), what);
	CHECK(expected == abyssal_engine_create(&host, &config, &memory, &engine), msg);
	snprintf(msg, sizeof(msg), "out NULL after %s", what);
	CHECK(NULL == engine, msg);
	free(block);
}

/** 1 when [p, p + size) lies inside [base, base + block_size). */
static int inside_block(const void* p, size_t size, const void* base, size_t block_size)
{
	const unsigned char* b = (const unsigned char*)base;
	const unsigned char* q = (const unsigned char*)p;
	return NULL != p && q >= b && q + size <= b + block_size;
}

/** create copies descriptions, words and entry points into the block (white box: core/engine_core.h). */
static void test_shader_copy(int* failures)
{
	uint32_t vert_words[16];
	uint32_t frag_words[16];
	uint32_t vert_saved[16];
	uint32_t frag_saved[16];
	char vert_entry[ABYSSAL_SHADER_ENTRY_POINT_MAX];
	char frag_entry[ABYSSAL_SHADER_ENTRY_POINT_MAX];
	abyssal_engine_shader_desc shaders[2];
	abyssal_engine_config config;
	abyssal_engine_host host;
	const shader_test_entry vert_ep = { SHADER_TEST_MODEL_VERTEX, "vs_main" };
	const shader_test_entry frag_ep = { SHADER_TEST_MODEL_FRAGMENT, "fs_main" };
	memset(&host, 0, sizeof(host));
	size_t vert_size = shader_test_module(vert_words, 16, &vert_ep, 1);
	size_t frag_size = shader_test_module(frag_words, 16, &frag_ep, 1);
	CHECK(0 != vert_size && 0 != frag_size, "build vs_main / fs_main test modules");
	memcpy(vert_saved, vert_words, sizeof(vert_saved));
	memcpy(frag_saved, frag_words, sizeof(frag_saved));
	snprintf(vert_entry, sizeof(vert_entry), "%s", "vs_main");
	snprintf(frag_entry, sizeof(frag_entry), "%s", "fs_main");
	/* Any order is accepted (FRAGMENT first here) and kept by the copy */
	shaders[0] = shader_desc(ABYSSAL_SHADER_STAGE_FRAGMENT, frag_words, frag_size, frag_entry);
	shaders[1] = shader_desc(ABYSSAL_SHADER_STAGE_VERTEX, vert_words, vert_size, vert_entry);
	config_with_shaders(&config, shaders, 2);

	abyssal_engine_memory_req req = abyssal_engine_query_memory(&config);
	void* block = malloc(req.size);
	CHECK(NULL != block, "malloc shader copy block");
	abyssal_engine_memory memory = { block, req.size };
	abyssal_engine* engine = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &memory, &engine) && NULL != engine,
	      "create with FRAGMENT + VERTEX and custom entry points");

	/* The host frees / reuses everything right after create */
	memset(vert_words, 0xEE, sizeof(vert_words));
	memset(frag_words, 0xEE, sizeof(frag_words));
	memset(vert_entry, 'x', sizeof(vert_entry) - 1);
	memset(frag_entry, 'x', sizeof(frag_entry) - 1);
	memset(shaders, 0xEE, sizeof(shaders));

	if(NULL != engine)
	{
		const abyssal_engine_graphics_pipeline_desc* copy = &(engine->config.graphics_pipeline);
		CHECK(2 == copy->shader_count, "copy shader_count");
		CHECK(inside_block(copy->shaders, 2 * sizeof(abyssal_engine_shader_desc), block, req.size),
		      "copied description array inside the block");
		if(2 == copy->shader_count && inside_block(copy->shaders, 2 * sizeof(abyssal_engine_shader_desc), block, req.size))
		{
			CHECK(ABYSSAL_SHADER_STAGE_FRAGMENT == copy->shaders[0].stage
			      && ABYSSAL_SHADER_STAGE_VERTEX == copy->shaders[1].stage, "copy keeps stages and order");
			CHECK(frag_size == copy->shaders[0].size_bytes && vert_size == copy->shaders[1].size_bytes,
			      "copy keeps sizes");
			CHECK(inside_block(copy->shaders[0].code, frag_size, block, req.size)
			      && inside_block(copy->shaders[1].code, vert_size, block, req.size), "copied words inside the block");
			CHECK(inside_block(copy->shaders[0].code, frag_size, block, req.size)
			      && inside_block(copy->shaders[1].code, vert_size, block, req.size)
			      && 0 == memcmp(copy->shaders[0].code, frag_saved, frag_size)
			      && 0 == memcmp(copy->shaders[1].code, vert_saved, vert_size),
			      "copied words intact after the source was overwritten");
			CHECK(inside_block(copy->shaders[0].entry_point, sizeof("fs_main"), block, req.size)
			      && inside_block(copy->shaders[1].entry_point, sizeof("vs_main"), block, req.size),
			      "copied entry points inside the block");
			CHECK(0 == strcmp("fs_main", copy->shaders[0].entry_point) && 0 == strcmp("vs_main", copy->shaders[1].entry_point),
			      "copied entry points intact after the source was overwritten");
		}
	}
	abyssal_engine_frame_stats stats;
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 1000, NULL, 0, &stats), "frame after sources overwritten");
	destroy_headless(engine, block);
	printf("  ok shader copy (descriptions, words, entry points in the block, %zu bytes)\n", req.size);
}

static void test_shader_descriptions(int* failures)
{
	/* a) query_memory grows by the array, the words and the entry points; alignment unchanged */
	abyssal_engine_config none;
	abyssal_engine_config_init(&none);
	CHECK(NULL == none.graphics_pipeline.shaders && 0 == none.graphics_pipeline.shader_count, "config_init: no shaders");
	abyssal_engine_memory_req req_none = abyssal_engine_query_memory(&none);
	abyssal_engine_shader_desc pair[2];
	valid_pair(pair);
	abyssal_engine_config valid;
	config_with_shaders(&valid, pair, 2);
	abyssal_engine_memory_req req_valid = abyssal_engine_query_memory(&valid);
	CHECK(req_valid.size >= req_none.size + 2 * (sizeof(abyssal_engine_shader_desc) + sizeof(k_spv) + sizeof("main")),
	      "query_memory with shaders grows by descriptions + words + entry points");
	CHECK(req_valid.alignment == req_none.alignment, "query_memory alignment unchanged by shaders");
	uint32_t long_words[24];
	const shader_test_entry long_ep = { SHADER_TEST_MODEL_VERTEX, "a_much_longer_entry_point_name" };
	size_t long_size = shader_test_module(long_words, 24, &long_ep, 1);
	abyssal_engine_shader_desc long_entry[2];
	valid_pair(long_entry);
	long_entry[0] = shader_desc(ABYSSAL_SHADER_STAGE_VERTEX, long_words, long_size, long_ep.name);
	config_with_shaders(&valid, long_entry, 2);
	CHECK(0 != long_size && abyssal_engine_query_memory(&valid).size > req_valid.size,
	      "query_memory follows the module size and the entry point length");

	/* b) copy into the block */
	test_shader_copy(failures);

	/* c) invalid sets, one rule each (the pure rules are covered in depth by 021) */
	uint32_t bad_magic[15];
	memcpy(bad_magic, k_spv, sizeof(bad_magic));
	bad_magic[0] = 0x12345678u;
	abyssal_engine_shader_desc set[ABYSSAL_ENGINE_MAX_SHADERS + 1];
	char too_long[ABYSSAL_SHADER_ENTRY_POINT_MAX + 1];
	memset(too_long, 'e', sizeof(too_long) - 1);
	too_long[sizeof(too_long) - 1] = '\0';

	expect_shaders_rejected("shaders NULL with count 2", NULL, 2, GRAPHICS_SHADER_EXCEPTION, failures);
	valid_pair(set);
	set[0].code = NULL;
	expect_shaders_rejected("vertex code NULL", set, 2, GRAPHICS_SHADER_EXCEPTION, failures);
	valid_pair(set);
	set[0].size_bytes = 30;
	expect_shaders_rejected("vertex size 30 (not a multiple of 4)", set, 2, GRAPHICS_SHADER_EXCEPTION, failures);
	valid_pair(set);
	set[0].size_bytes = 16;
	expect_shaders_rejected("vertex size 16 (< 20)", set, 2, GRAPHICS_SHADER_EXCEPTION, failures);
	valid_pair(set);
	set[1].code = bad_magic;
	expect_shaders_rejected("fragment wrong magic", set, 2, GRAPHICS_SHADER_EXCEPTION, failures);
	valid_pair(set);
	set[1].entry_point = NULL;
	expect_shaders_rejected("fragment entry point NULL", set, 2, GRAPHICS_SHADER_EXCEPTION, failures);
	valid_pair(set);
	set[1].entry_point = "";
	expect_shaders_rejected("fragment entry point empty", set, 2, GRAPHICS_SHADER_EXCEPTION, failures);
	valid_pair(set);
	set[0].entry_point = too_long;
	expect_shaders_rejected("vertex entry point too long", set, 2, GRAPHICS_SHADER_EXCEPTION, failures);
	valid_pair(set);
	set[0].entry_point = "vs_main";
	expect_shaders_rejected("vertex entry point not declared by the module", set, 2, GRAPHICS_SHADER_EXCEPTION, failures);
	valid_pair(set);
	set[1].stage = (abyssal_engine_shader_stage)ABYSSAL_SHADER_STAGE_COUNT;
	expect_shaders_rejected("unknown stage", set, 2, GRAPHICS_SHADER_EXCEPTION, failures);
	valid_pair(set);
	set[1].stage = ABYSSAL_SHADER_STAGE_VERTEX;
	expect_shaders_rejected("VERTEX twice", set, 2, GRAPHICS_SHADER_EXCEPTION, failures);
	valid_pair(set);
	expect_shaders_rejected("only VERTEX", set, 1, GRAPHICS_SHADER_EXCEPTION, failures);
	expect_shaders_rejected("only FRAGMENT", &(set[1]), 1, GRAPHICS_SHADER_EXCEPTION, failures);
	valid_pair(set);
	set[2] = shader_desc(ABYSSAL_SHADER_STAGE_GEOMETRY, k_spv, sizeof(k_spv), "main");
	expect_shaders_rejected("GEOMETRY stage", set, 3, GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION, failures);
	set[2].stage = ABYSSAL_SHADER_STAGE_COMPUTE;
	expect_shaders_rejected("COMPUTE stage", set, 3, GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION, failures);
	uint32_t i = 0;
	for(i = 0; i <= ABYSSAL_ENGINE_MAX_SHADERS; i++)
		set[i] = shader_desc(ABYSSAL_SHADER_STAGE_VERTEX, k_spv, sizeof(k_spv), "main");
	expect_shaders_rejected("count above ABYSSAL_ENGINE_MAX_SHADERS", set, ABYSSAL_ENGINE_MAX_SHADERS + 1,
	                        GRAPHICS_SHADER_EXCEPTION, failures);

	/* d) no shaders + vk_create_surface: refused; with a valid set: accepted, surface never called */
	surface_ctx sctx = {0};
	abyssal_engine_host surface_host;
	memset(&surface_host, 0, sizeof(surface_host));
	surface_host.user = &sctx;
	surface_host.vk_create_surface = fake_create_surface;
	abyssal_engine_config no_shaders;
	abyssal_engine_config_init(&no_shaders);
	size_t size = shader_block_size();
	void* block = malloc(size);
	CHECK(NULL != block, "malloc surface block");
	abyssal_engine_memory memory = { block, size };
	abyssal_engine* engine = (abyssal_engine*)1;
	CHECK(GRAPHICS_SHADER_EXCEPTION == abyssal_engine_create(&surface_host, &no_shaders, &memory, &engine),
	      "no shaders with vk_create_surface -> GRAPHICS_SHADER_EXCEPTION");
	CHECK(NULL == engine, "out NULL after no-shader surface refusal");
	config_with_shaders(&valid, pair, 2);
	engine = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&surface_host, &valid, &memory, &engine) && NULL != engine,
	      "valid shaders with vk_create_surface -> success");
	CHECK(0 == sctx.surface_calls, "vk_create_surface not called by create");
	destroy_headless(engine, block);

	/* e) status strings of the shader codes are distinct */
	const char* shader_str = abyssal_engine_status_string(GRAPHICS_SHADER_EXCEPTION);
	const char* stage_str = abyssal_engine_status_string(GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION);
	CHECK(NULL != shader_str && '\0' != shader_str[0], "GRAPHICS_SHADER_EXCEPTION string non-empty");
	CHECK(NULL != shader_str && 0 != strcmp(shader_str, abyssal_engine_status_string(INVALID_PARAMETER_EXCEPTION)),
	      "GRAPHICS_SHADER_EXCEPTION string differs from INVALID_PARAMETER_EXCEPTION");
	CHECK(NULL != stage_str && 0 != strcmp(stage_str, "Unknown error code") && 0 != strcmp(stage_str, shader_str),
	      "GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION string known and distinct");

	printf("  ok shader descriptions (query_memory %zu -> %zu, validation, copy, no-shader rule)\n",
	       req_none.size, req_valid.size);
}

/** Engine push range (VERTEX, [0, 8)) + one set with a uniform buffer and a sampled image. */
typedef struct layout_fixture
{
	abyssal_engine_push_constant_range ranges[1];
	abyssal_engine_descriptor_binding bindings[2];
	abyssal_engine_descriptor_set_layout_desc sets[1];
	abyssal_engine_pipeline_layout_desc layout;
} layout_fixture;

static void layout_fixture_init(layout_fixture* f)
{
	const uint32_t vertex = ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX);
	const uint32_t fragment = ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_FRAGMENT);
	memset(f, 0, sizeof(*f));
	f->ranges[0].stage_flags = vertex;
	f->ranges[0].offset = 0;
	f->ranges[0].size = 8;
	f->bindings[0].binding = 0;
	f->bindings[0].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER;
	f->bindings[0].count = 1;
	f->bindings[0].stage_flags = vertex | fragment;
	f->bindings[1].binding = 3;
	f->bindings[1].type = ABYSSAL_DESCRIPTOR_SAMPLED_IMAGE;
	f->bindings[1].count = 2;
	f->bindings[1].stage_flags = fragment;
	f->sets[0].bindings = f->bindings;
	f->sets[0].binding_count = 2;
	f->layout.push_constant_ranges = f->ranges;
	f->layout.push_constant_range_count = 1;
	f->layout.set_layouts = f->sets;
	f->layout.set_layout_count = 1;
}

/** An invalid layout (valid shaders): query_memory size 0 and create returns expected. */
static void expect_layout_rejected(const char* what, const abyssal_engine_pipeline_layout_desc* layout,
                                   abyssal_engine_status expected, int* failures)
{
	char msg[160];
	abyssal_engine_shader_desc pair[2];
	abyssal_engine_config config;
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	valid_pair(pair);
	config_with_shaders(&config, pair, 2);
	config.graphics_pipeline.layout = *layout;

	snprintf(msg, sizeof(msg), "query_memory size 0 for %s", what);
	CHECK(0 == abyssal_engine_query_memory(&config).size, msg);

	size_t size = shader_block_size();
	void* block = malloc(size);
	CHECK(NULL != block, "malloc layout rejection block");
	abyssal_engine_memory memory = { block, size };
	abyssal_engine* engine = (abyssal_engine*)1;
	snprintf(msg, sizeof(msg), "create %s for %s", abyssal_engine_status_string(expected), what);
	CHECK(expected == abyssal_engine_create(&host, &config, &memory, &engine), msg);
	snprintf(msg, sizeof(msg), "out NULL after %s", what);
	CHECK(NULL == engine, msg);
	free(block);
}

/** create copies the ranges, the set layouts and their bindings into the block (white box). */
static void test_pipeline_layout_copy(int* failures)
{
	layout_fixture f;
	layout_fixture saved;
	abyssal_engine_shader_desc pair[2];
	abyssal_engine_config config;
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	layout_fixture_init(&f);
	layout_fixture_init(&saved);
	valid_pair(pair);
	config_with_shaders(&config, pair, 2);
	config.graphics_pipeline.layout = f.layout;

	abyssal_engine_memory_req req = abyssal_engine_query_memory(&config);
	void* block = malloc(req.size);
	CHECK(NULL != block, "malloc layout copy block");
	abyssal_engine_memory memory = { block, req.size };
	abyssal_engine* engine = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &memory, &engine) && NULL != engine,
	      "create with push range + one set layout");

	/* The host frees / reuses its arrays right after create */
	memset(&f, 0xEE, sizeof(f));

	if(NULL != engine)
	{
		const abyssal_engine_pipeline_layout_desc* copy = &(engine->config.graphics_pipeline.layout);
		CHECK(1 == copy->push_constant_range_count && 1 == copy->set_layout_count, "copy keeps the counts");
		CHECK(inside_block(copy->push_constant_ranges, sizeof(saved.ranges), block, req.size)
		      && 0 == memcmp(copy->push_constant_ranges, saved.ranges, sizeof(saved.ranges)),
		      "copied push constant ranges inside the block and intact");
		CHECK(inside_block(copy->set_layouts, sizeof(saved.sets), block, req.size), "copied set layouts inside the block");
		if(inside_block(copy->set_layouts, sizeof(saved.sets), block, req.size))
		{
			CHECK(2 == copy->set_layouts[0].binding_count, "copy keeps the binding count");
			CHECK(inside_block(copy->set_layouts[0].bindings, sizeof(saved.bindings), block, req.size)
			      && 0 == memcmp(copy->set_layouts[0].bindings, saved.bindings, sizeof(saved.bindings)),
			      "copied bindings inside the block and intact");
		}
	}
	abyssal_engine_frame_stats stats;
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 1000, NULL, 0, &stats), "frame after layout sources overwritten");
	destroy_headless(engine, block);
}

static void test_pipeline_layout(int* failures)
{
	/* a) query_memory grows by the ranges, the set layouts and the bindings */
	layout_fixture f;
	abyssal_engine_shader_desc pair[2];
	abyssal_engine_config config;
	valid_pair(pair);
	config_with_shaders(&config, pair, 2);
	abyssal_engine_memory_req req_empty = abyssal_engine_query_memory(&config);
	layout_fixture_init(&f);
	config.graphics_pipeline.layout = f.layout;
	abyssal_engine_memory_req req_layout = abyssal_engine_query_memory(&config);
	CHECK(0 != req_empty.size && req_layout.size >= req_empty.size + sizeof(f.ranges) + sizeof(f.sets) + sizeof(f.bindings),
	      "query_memory with a layout grows by ranges + set layouts + bindings");
	CHECK(req_layout.alignment == req_empty.alignment, "query_memory alignment unchanged by the layout");
	f.sets[0].binding_count = 0;
	f.sets[0].bindings = NULL;
	config.graphics_pipeline.layout = f.layout;
	CHECK(abyssal_engine_query_memory(&config).size < req_layout.size, "query_memory follows the binding count (empty set accepted)");

	/* b) copy into the block */
	test_pipeline_layout_copy(failures);

	/* c) invalid layouts, one rule each (the pure rules are covered in depth by 022) */
	layout_fixture_init(&f);
	f.layout.push_constant_ranges = NULL;
	expect_layout_rejected("ranges NULL with count 1", &(f.layout), GRAPHICS_PIPELINE_LAYOUT_EXCEPTION, failures);
	layout_fixture_init(&f);
	f.ranges[0].size = 6;
	expect_layout_rejected("range size 6 (not a multiple of 4)", &(f.layout), GRAPHICS_PIPELINE_LAYOUT_EXCEPTION, failures);
	layout_fixture_init(&f);
	f.ranges[0].offset = 124;
	expect_layout_rejected("range end 132 > 128", &(f.layout), GRAPHICS_PIPELINE_LAYOUT_EXCEPTION, failures);
	layout_fixture_init(&f);
	f.ranges[0].stage_flags |= ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_GEOMETRY);
	expect_layout_rejected("range with the GEOMETRY stage", &(f.layout), GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION, failures);
	layout_fixture_init(&f);
	f.bindings[1].binding = 0;
	expect_layout_rejected("binding 0 twice", &(f.layout), GRAPHICS_PIPELINE_LAYOUT_EXCEPTION, failures);
	layout_fixture_init(&f);
	f.bindings[1].type = ABYSSAL_DESCRIPTOR_TYPE_COUNT;
	expect_layout_rejected("unknown descriptor type", &(f.layout), GRAPHICS_PIPELINE_LAYOUT_EXCEPTION, failures);
	layout_fixture_init(&f);
	f.layout.set_layout_count = ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS + 1u;
	expect_layout_rejected("set count above ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS", &(f.layout), GRAPHICS_PIPELINE_LAYOUT_EXCEPTION, failures);

	/* d) the shader set is checked first */
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	abyssal_engine_config both_bad;
	valid_pair(pair);
	pair[1].entry_point = NULL;
	config_with_shaders(&both_bad, pair, 2);
	layout_fixture_init(&f);
	f.ranges[0].size = 0;
	both_bad.graphics_pipeline.layout = f.layout;
	size_t size = shader_block_size();
	void* block = malloc(size);
	CHECK(NULL != block, "malloc order block");
	abyssal_engine_memory memory = { block, size };
	abyssal_engine* engine = NULL;
	CHECK(GRAPHICS_SHADER_EXCEPTION == abyssal_engine_create(&host, &both_bad, &memory, &engine),
	      "invalid shaders + invalid layout -> GRAPHICS_SHADER_EXCEPTION first");
	free(block);

	/* e) new codes: known strings, appended after every older code (values of older codes unchanged) */
	const char* layout_str = abyssal_engine_status_string(GRAPHICS_PIPELINE_LAYOUT_EXCEPTION);
	const char* limit_str = abyssal_engine_status_string(GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION);
	CHECK(0 != strcmp(layout_str, "Unknown error code") && 0 != strcmp(limit_str, "Unknown error code")
	      && 0 != strcmp(layout_str, limit_str), "pipeline layout status strings known and distinct");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == GRAPHICS_SHADER_EXCEPTION + 1
	      && GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION == RESOURCE_NOT_READY_EXCEPTION + 1
	      && GRAPHICS_PIPELINE_LAYOUT_EXCEPTION == GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION + 1
	      && GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION == GRAPHICS_PIPELINE_LAYOUT_EXCEPTION + 1,
	      "graphics description codes appended after RESOURCE_* (RESOURCE_* follow GRAPHICS_SHADER_EXCEPTION)");

	printf("  ok pipeline layout (query_memory %zu -> %zu, validation, copy, status order)\n",
	       req_empty.size, req_layout.size);
}

/** Interleaved per-vertex binding (position, normal, colour) + per-instance binding (offset). */
typedef struct vertex_input_fixture
{
	abyssal_engine_vertex_binding_desc bindings[2];
	abyssal_engine_vertex_attribute_desc attributes[4];
	abyssal_engine_vertex_input_desc vertex_input;
} vertex_input_fixture;

static void vertex_input_fixture_init(vertex_input_fixture* f)
{
	memset(f, 0, sizeof(*f));
	f->bindings[0].binding = 0;
	f->bindings[0].stride = 28;
	f->bindings[0].input_rate = ABYSSAL_VERTEX_INPUT_RATE_VERTEX;
	f->bindings[1].binding = 4;
	f->bindings[1].stride = 8;
	f->bindings[1].input_rate = ABYSSAL_VERTEX_INPUT_RATE_INSTANCE;
	f->attributes[0].location = 0;
	f->attributes[0].binding = 0;
	f->attributes[0].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X3;
	f->attributes[0].offset = 0;
	f->attributes[1].location = 1;
	f->attributes[1].binding = 0;
	f->attributes[1].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X3;
	f->attributes[1].offset = 12;
	f->attributes[2].location = 2;
	f->attributes[2].binding = 0;
	f->attributes[2].format = ABYSSAL_VERTEX_FORMAT_UNORM8X4;
	f->attributes[2].offset = 24;
	f->attributes[3].location = 5;
	f->attributes[3].binding = 4;
	f->attributes[3].format = ABYSSAL_VERTEX_FORMAT_FLOAT32X2;
	f->attributes[3].offset = 0;
	f->vertex_input.bindings = f->bindings;
	f->vertex_input.binding_count = 2;
	f->vertex_input.attributes = f->attributes;
	f->vertex_input.attribute_count = 4;
}

/** An invalid vertex input (valid shaders, empty layout): query_memory size 0 and create returns expected. */
static void expect_vertex_input_rejected(const char* what, const abyssal_engine_vertex_input_desc* vertex_input,
                                         abyssal_engine_status expected, int* failures)
{
	char msg[160];
	abyssal_engine_shader_desc pair[2];
	abyssal_engine_config config;
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	valid_pair(pair);
	config_with_shaders(&config, pair, 2);
	config.graphics_pipeline.vertex_input = *vertex_input;

	snprintf(msg, sizeof(msg), "query_memory size 0 for %s", what);
	CHECK(0 == abyssal_engine_query_memory(&config).size, msg);

	size_t size = shader_block_size();
	void* block = malloc(size);
	CHECK(NULL != block, "malloc vertex input rejection block");
	abyssal_engine_memory memory = { block, size };
	abyssal_engine* engine = (abyssal_engine*)1;
	snprintf(msg, sizeof(msg), "create %s for %s", abyssal_engine_status_string(expected), what);
	CHECK(expected == abyssal_engine_create(&host, &config, &memory, &engine), msg);
	snprintf(msg, sizeof(msg), "out NULL after %s", what);
	CHECK(NULL == engine, msg);
	free(block);
}

/** create copies the bindings and the attributes into the block (white box). */
static void test_vertex_input_copy(int* failures)
{
	vertex_input_fixture f;
	vertex_input_fixture saved;
	abyssal_engine_shader_desc pair[2];
	abyssal_engine_config config;
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	vertex_input_fixture_init(&f);
	vertex_input_fixture_init(&saved);
	valid_pair(pair);
	config_with_shaders(&config, pair, 2);
	config.graphics_pipeline.vertex_input = f.vertex_input;

	abyssal_engine_memory_req req = abyssal_engine_query_memory(&config);
	void* block = malloc(req.size);
	CHECK(NULL != block, "malloc vertex input copy block");
	abyssal_engine_memory memory = { block, req.size };
	abyssal_engine* engine = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &memory, &engine) && NULL != engine,
	      "create with two vertex bindings + four attributes");

	/* The host frees / reuses its arrays right after create */
	memset(&f, 0xEE, sizeof(f));

	if(NULL != engine)
	{
		const abyssal_engine_vertex_input_desc* copy = &(engine->config.graphics_pipeline.vertex_input);
		CHECK(2 == copy->binding_count && 4 == copy->attribute_count, "copy keeps the vertex input counts");
		CHECK(inside_block(copy->bindings, sizeof(saved.bindings), block, req.size)
		      && 0 == memcmp(copy->bindings, saved.bindings, sizeof(saved.bindings)),
		      "copied vertex bindings inside the block and intact");
		CHECK(inside_block(copy->attributes, sizeof(saved.attributes), block, req.size)
		      && 0 == memcmp(copy->attributes, saved.attributes, sizeof(saved.attributes)),
		      "copied vertex attributes inside the block and intact");
	}
	abyssal_engine_frame_stats stats;
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 1000, NULL, 0, &stats), "frame after vertex input sources overwritten");
	destroy_headless(engine, block);
}

static void test_vertex_input(int* failures)
{
	/* a) query_memory grows by the bindings and the attributes; empty = today's size */
	vertex_input_fixture f;
	abyssal_engine_shader_desc pair[2];
	abyssal_engine_config config;
	valid_pair(pair);
	config_with_shaders(&config, pair, 2);
	abyssal_engine_memory_req req_empty = abyssal_engine_query_memory(&config);
	vertex_input_fixture_init(&f);
	config.graphics_pipeline.vertex_input = f.vertex_input;
	abyssal_engine_memory_req req_input = abyssal_engine_query_memory(&config);
	// The total is rounded up to the alignment: the old tail padding may absorb up to alignment - 1 bytes
	// Le total est arrondi à l'alignement : l'ancien remplissage final peut absorber jusqu'à alignment - 1 octets
	CHECK(0 != req_empty.size && req_input.size + (req_empty.alignment - 1u) >= req_empty.size + sizeof(f.bindings) + sizeof(f.attributes),
	      "query_memory with a vertex input grows by bindings + attributes");
	CHECK(req_input.alignment == req_empty.alignment, "query_memory alignment unchanged by the vertex input");
	f.vertex_input.attribute_count = 0;
	f.vertex_input.attributes = NULL;
	config.graphics_pipeline.vertex_input = f.vertex_input;
	size_t req_bindings_only = abyssal_engine_query_memory(&config).size;
	CHECK(req_bindings_only < req_input.size && req_bindings_only > req_empty.size,
	      "query_memory follows the attribute count (bindings without attributes accepted)");

	/* b) copy into the block */
	test_vertex_input_copy(failures);

	/* c) invalid vertex inputs, one rule family each (the pure rules are covered in depth by 023) */
	vertex_input_fixture_init(&f);
	f.vertex_input.bindings = NULL;
	expect_vertex_input_rejected("bindings NULL with count 2", &(f.vertex_input), GRAPHICS_VERTEX_INPUT_EXCEPTION, failures);
	vertex_input_fixture_init(&f);
	f.vertex_input.binding_count = 0;
	f.vertex_input.bindings = NULL;
	expect_vertex_input_rejected("attributes without bindings", &(f.vertex_input), GRAPHICS_VERTEX_INPUT_EXCEPTION, failures);
	vertex_input_fixture_init(&f);
	f.bindings[1].binding = 0;
	expect_vertex_input_rejected("binding 0 twice", &(f.vertex_input), GRAPHICS_VERTEX_INPUT_EXCEPTION, failures);
	vertex_input_fixture_init(&f);
	f.attributes[3].location = 1;
	expect_vertex_input_rejected("location 1 twice", &(f.vertex_input), GRAPHICS_VERTEX_INPUT_EXCEPTION, failures);
	vertex_input_fixture_init(&f);
	f.attributes[2].format = ABYSSAL_VERTEX_FORMAT_COUNT;
	expect_vertex_input_rejected("unknown vertex format", &(f.vertex_input), GRAPHICS_VERTEX_INPUT_EXCEPTION, failures);
	vertex_input_fixture_init(&f);
	f.bindings[1].input_rate = ABYSSAL_VERTEX_INPUT_RATE_COUNT;
	expect_vertex_input_rejected("unknown input rate", &(f.vertex_input), GRAPHICS_VERTEX_INPUT_EXCEPTION, failures);
	vertex_input_fixture_init(&f);
	f.attributes[3].binding = 7;
	expect_vertex_input_rejected("attribute on an undeclared binding", &(f.vertex_input), GRAPHICS_VERTEX_INPUT_EXCEPTION, failures);
	vertex_input_fixture_init(&f);
	f.attributes[2].offset = 25;
	expect_vertex_input_rejected("attribute past the stride (25 + 4 > 28)", &(f.vertex_input), GRAPHICS_VERTEX_INPUT_EXCEPTION, failures);
	vertex_input_fixture_init(&f);
	f.vertex_input.attribute_count = ABYSSAL_ENGINE_MAX_VERTEX_ATTRIBUTES + 1u;
	expect_vertex_input_rejected("attribute count above ABYSSAL_ENGINE_MAX_VERTEX_ATTRIBUTES", &(f.vertex_input), GRAPHICS_VERTEX_INPUT_EXCEPTION, failures);

	/* d) the pipeline layout is checked first */
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	abyssal_engine_config both_bad;
	layout_fixture lf;
	valid_pair(pair);
	config_with_shaders(&both_bad, pair, 2);
	layout_fixture_init(&lf);
	lf.ranges[0].size = 0;
	both_bad.graphics_pipeline.layout = lf.layout;
	vertex_input_fixture_init(&f);
	f.bindings[1].binding = 0;
	both_bad.graphics_pipeline.vertex_input = f.vertex_input;
	size_t size = shader_block_size();
	void* block = malloc(size);
	CHECK(NULL != block, "malloc vertex input order block");
	abyssal_engine_memory memory = { block, size };
	abyssal_engine* engine = NULL;
	CHECK(GRAPHICS_PIPELINE_LAYOUT_EXCEPTION == abyssal_engine_create(&host, &both_bad, &memory, &engine),
	      "invalid layout + invalid vertex input -> GRAPHICS_PIPELINE_LAYOUT_EXCEPTION first");
	free(block);

	/* e) new codes: known strings, appended after every older code */
	const char* input_str = abyssal_engine_status_string(GRAPHICS_VERTEX_INPUT_EXCEPTION);
	const char* limit_str = abyssal_engine_status_string(GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION);
	CHECK(0 != strcmp(input_str, "Unknown error code") && 0 != strcmp(limit_str, "Unknown error code")
	      && 0 != strcmp(input_str, limit_str), "vertex input status strings known and distinct");
	CHECK(GRAPHICS_VERTEX_INPUT_EXCEPTION == GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION + 1
	      && GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION == GRAPHICS_VERTEX_INPUT_EXCEPTION + 1,
	      "vertex input codes appended after the pipeline layout codes");

	printf("  ok vertex input (query_memory %zu -> %zu, validation, copy, status order)\n",
	       req_empty.size, req_input.size);
}

/** Alpha blending on the single colour attachment, front face counter-clockwise, no culling, line strip. */
typedef struct state_fixture
{
	abyssal_engine_color_blend_attachment_state blend[1];
	abyssal_engine_pipeline_state_desc state;
} state_fixture;

static void state_fixture_init(state_fixture* f)
{
	memset(f, 0, sizeof(*f));
	f->blend[0].blend_enable = 1;
	f->blend[0].src_color_factor = ABYSSAL_BLEND_FACTOR_SRC_ALPHA;
	f->blend[0].dst_color_factor = ABYSSAL_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
	f->blend[0].color_op = ABYSSAL_BLEND_OP_ADD;
	f->blend[0].src_alpha_factor = ABYSSAL_BLEND_FACTOR_ONE;
	f->blend[0].dst_alpha_factor = ABYSSAL_BLEND_FACTOR_ZERO;
	f->blend[0].alpha_op = ABYSSAL_BLEND_OP_ADD;
	f->blend[0].color_write_mask = ABYSSAL_COLOR_WRITE_ALL;
	f->state.topology = ABYSSAL_PRIMITIVE_TOPOLOGY_LINE_STRIP;
	f->state.rasterization.cull_mode = ABYSSAL_CULL_MODE_NONE;
	f->state.rasterization.front_face = ABYSSAL_FRONT_FACE_COUNTER_CLOCKWISE;
	f->state.color_blend_attachments = f->blend;
	f->state.color_blend_attachment_count = 1;
}

/** Invalid / unsupported pipeline states (valid shaders, empty layout and vertex input): query_memory size 0 and create returns expected. */
static void expect_state_rejected(const char* what, const abyssal_engine_pipeline_state_desc* state,
                                  abyssal_engine_status expected, int* failures)
{
	char msg[160];
	abyssal_engine_shader_desc pair[2];
	abyssal_engine_config config;
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	valid_pair(pair);
	config_with_shaders(&config, pair, 2);
	config.graphics_pipeline.state = *state;

	snprintf(msg, sizeof(msg), "query_memory size 0 for %s", what);
	CHECK(0 == abyssal_engine_query_memory(&config).size, msg);

	size_t size = shader_block_size();
	void* block = malloc(size);
	CHECK(NULL != block, "malloc pipeline state rejection block");
	abyssal_engine_memory memory = { block, size };
	abyssal_engine* engine = (abyssal_engine*)1;
	snprintf(msg, sizeof(msg), "create %s for %s", abyssal_engine_status_string(expected), what);
	CHECK(expected == abyssal_engine_create(&host, &config, &memory, &engine), msg);
	snprintf(msg, sizeof(msg), "out NULL after %s", what);
	CHECK(NULL == engine, msg);
	free(block);
}

/** create copies the states and the blend array into the block (white box). */
static void test_pipeline_state_copy(int* failures)
{
	state_fixture f;
	state_fixture saved;
	abyssal_engine_shader_desc pair[2];
	abyssal_engine_config config;
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	state_fixture_init(&f);
	state_fixture_init(&saved);
	valid_pair(pair);
	config_with_shaders(&config, pair, 2);
	config.graphics_pipeline.state = f.state;

	abyssal_engine_memory_req req = abyssal_engine_query_memory(&config);
	void* block = malloc(req.size);
	CHECK(NULL != block, "malloc pipeline state copy block");
	abyssal_engine_memory memory = { block, req.size };
	abyssal_engine* engine = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &memory, &engine) && NULL != engine,
	      "create with explicit pipeline states");

	/* The host frees / reuses its array right after create */
	memset(&f, 0xEE, sizeof(f));

	if(NULL != engine)
	{
		const abyssal_engine_pipeline_state_desc* copy = &(engine->config.graphics_pipeline.state);
		CHECK(ABYSSAL_PRIMITIVE_TOPOLOGY_LINE_STRIP == copy->topology && ABYSSAL_CULL_MODE_NONE == copy->rasterization.cull_mode
		      && ABYSSAL_FRONT_FACE_COUNTER_CLOCKWISE == copy->rasterization.front_face, "copy keeps the scalar states");
		CHECK(1 == copy->color_blend_attachment_count
		      && inside_block(copy->color_blend_attachments, sizeof(saved.blend), block, req.size)
		      && 0 == memcmp(copy->color_blend_attachments, saved.blend, sizeof(saved.blend)),
		      "copied blend state inside the block and intact");
	}
	abyssal_engine_frame_stats stats;
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 1000, NULL, 0, &stats), "frame after pipeline state sources overwritten");
	destroy_headless(engine, block);
}

static void test_pipeline_state(int* failures)
{
	/* a) query_memory grows by the blend array only; zero states = today's size */
	state_fixture f;
	abyssal_engine_shader_desc pair[2];
	abyssal_engine_config config;
	valid_pair(pair);
	config_with_shaders(&config, pair, 2);
	abyssal_engine_memory_req req_default = abyssal_engine_query_memory(&config);
	state_fixture_init(&f);
	f.state.color_blend_attachment_count = 0;
	f.state.color_blend_attachments = NULL;
	config.graphics_pipeline.state = f.state;
	CHECK(abyssal_engine_query_memory(&config).size == req_default.size, "query_memory: scalar states need no extra memory");
	state_fixture_init(&f);
	config.graphics_pipeline.state = f.state;
	abyssal_engine_memory_req req_blend = abyssal_engine_query_memory(&config);
	// The total is rounded up to the alignment: the old tail padding may absorb up to alignment - 1 bytes
	// Le total est arrondi à l'alignement : l'ancien remplissage final peut absorber jusqu'à alignment - 1 octets
	CHECK(0 != req_default.size && req_blend.size + (req_default.alignment - 1u) >= req_default.size + sizeof(f.blend),
	      "query_memory with a blend state grows by the blend array");

	/* b) copy into the block */
	test_pipeline_state_copy(failures);

	/* c) invalid and declared-but-unsupported states, one rule family each (the pure rules are covered in depth by 025) */
	state_fixture_init(&f);
	f.state.topology = ABYSSAL_PRIMITIVE_TOPOLOGY_COUNT;
	expect_state_rejected("unknown topology", &(f.state), GRAPHICS_PIPELINE_STATE_EXCEPTION, failures);
	state_fixture_init(&f);
	f.state.rasterization.rasterizer_discard = 2;
	expect_state_rejected("rasterizer_discard 2", &(f.state), GRAPHICS_PIPELINE_STATE_EXCEPTION, failures);
	state_fixture_init(&f);
	f.state.depth.write_enable = 1;
	expect_state_rejected("depth write without depth test", &(f.state), GRAPHICS_PIPELINE_STATE_EXCEPTION, failures);
	state_fixture_init(&f);
	f.state.color_blend_attachments = NULL;
	expect_state_rejected("blend array NULL with count 1", &(f.state), GRAPHICS_PIPELINE_STATE_EXCEPTION, failures);
	state_fixture_init(&f);
	f.state.color_blend_attachment_count = 2;
	expect_state_rejected("two blend states for one colour attachment", &(f.state), GRAPHICS_PIPELINE_STATE_EXCEPTION, failures);
	state_fixture_init(&f);
	f.blend[0].color_write_mask = 0x10u;
	expect_state_rejected("write mask above RGBA", &(f.state), GRAPHICS_PIPELINE_STATE_EXCEPTION, failures);
	state_fixture_init(&f);
	f.state.multisample.sample_count = 3;
	expect_state_rejected("sample count 3", &(f.state), GRAPHICS_PIPELINE_STATE_EXCEPTION, failures);
	state_fixture_init(&f);
	f.state.rasterization.polygon_mode = ABYSSAL_POLYGON_MODE_LINE;
	expect_state_rejected("polygon mode LINE", &(f.state), GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION, failures);
	state_fixture_init(&f);
	f.state.rasterization.rasterizer_discard = 1;
	expect_state_rejected("rasterizer discard (needs a pipeline without fragment stage)", &(f.state), GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION, failures);
	state_fixture_init(&f);
	f.state.depth.test_enable = 1;
	expect_state_rejected("depth test without depth attachment", &(f.state), GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION, failures);
	state_fixture_init(&f);
	f.state.multisample.sample_count = 4;
	expect_state_rejected("4 samples", &(f.state), GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION, failures);

	/* d) the vertex input is checked first */
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	abyssal_engine_config both_bad;
	vertex_input_fixture vf;
	valid_pair(pair);
	config_with_shaders(&both_bad, pair, 2);
	vertex_input_fixture_init(&vf);
	vf.bindings[1].binding = 0;
	both_bad.graphics_pipeline.vertex_input = vf.vertex_input;
	state_fixture_init(&f);
	f.state.multisample.sample_count = 4;
	both_bad.graphics_pipeline.state = f.state;
	size_t size = shader_block_size();
	void* block = malloc(size);
	CHECK(NULL != block, "malloc pipeline state order block");
	abyssal_engine_memory memory = { block, size };
	abyssal_engine* engine = NULL;
	CHECK(GRAPHICS_VERTEX_INPUT_EXCEPTION == abyssal_engine_create(&host, &both_bad, &memory, &engine),
	      "invalid vertex input + unsupported state -> GRAPHICS_VERTEX_INPUT_EXCEPTION first");
	free(block);

	/* e) new codes: known strings, appended after every older code */
	const char* state_str = abyssal_engine_status_string(GRAPHICS_PIPELINE_STATE_EXCEPTION);
	const char* unsupported_str = abyssal_engine_status_string(GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION);
	CHECK(0 != strcmp(state_str, "Unknown error code") && 0 != strcmp(unsupported_str, "Unknown error code")
	      && 0 != strcmp(state_str, unsupported_str), "pipeline state status strings known and distinct");
	CHECK(GRAPHICS_PIPELINE_STATE_EXCEPTION == GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION + 1
	      && GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION == GRAPHICS_PIPELINE_STATE_EXCEPTION + 1,
	      "pipeline state codes appended after the vertex input codes");

	printf("  ok pipeline states (query_memory %zu -> %zu, validation, copy, status order)\n",
	       req_default.size, req_blend.size);
}

/* ------------------------------------------------------------------ */
/* Graphics pipelines (API v8): attachments, capacities, create/destroy */
/* ------------------------------------------------------------------ */

/** create with an invalid config.graphics_pipeline: query_memory 0 and create returns expected. */
static void expect_pipeline_rejected(const char* what, const abyssal_engine_config* config,
                                     abyssal_engine_status expected, int* failures)
{
	char msg[160];
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	snprintf(msg, sizeof(msg), "query_memory size 0 for %s", what);
	CHECK(0 == abyssal_engine_query_memory(config).size, msg);
	size_t size = shader_block_size();
	void* block = malloc(size);
	abyssal_engine_memory memory = { block, size };
	abyssal_engine* engine = (abyssal_engine*)1;
	snprintf(msg, sizeof(msg), "create -> %s for %s", abyssal_engine_status_string(expected), what);
	CHECK(expected == abyssal_engine_create(&host, config, &memory, &engine), msg);
	snprintf(msg, sizeof(msg), "out NULL after %s", what);
	CHECK(NULL == engine, msg);
	free(block);
}

static void test_pipeline_attachments(int* failures)
{
	abyssal_engine_shader_desc pair[2];
	abyssal_engine_config config;
	abyssal_engine_color_format formats[2] = { ABYSSAL_COLOR_FORMAT_SWAPCHAIN, ABYSSAL_COLOR_FORMAT_SWAPCHAIN };
	valid_pair(pair);

	/* a) config_init: no run-time pipeline, default attachments */
	abyssal_engine_config_init(&config);
	CHECK(0 == config.max_graphics_pipelines && 0 == config.graphics_pipeline_bytes, "config_init: no run-time pipeline");
	CHECK(NULL == config.graphics_pipeline.attachments.color_formats && 0 == config.graphics_pipeline.attachments.color_attachment_count,
	      "config_init: one swapchain colour attachment (all zero)");
	CHECK(0 == (int)ABYSSAL_COLOR_FORMAT_SWAPCHAIN, "SWAPCHAIN is the zero format");

	/* b) explicit single swapchain attachment = default, copied into the block */
	config_with_shaders(&config, pair, 2);
	size_t default_size = abyssal_engine_query_memory(&config).size;
	config.graphics_pipeline.attachments.color_formats = formats;
	config.graphics_pipeline.attachments.color_attachment_count = 1;
	size_t explicit_size = abyssal_engine_query_memory(&config).size;
	CHECK(explicit_size >= default_size && explicit_size > 0, "explicit swapchain attachment accepted (format array copied)");
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	void* block = malloc(explicit_size);
	abyssal_engine_memory memory = { block, explicit_size };
	abyssal_engine* engine = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &memory, &engine), "create with an explicit swapchain attachment");
	if(NULL != engine)
	{
		const abyssal_engine_pipeline_attachments_desc* copy = &(engine->config.graphics_pipeline.attachments);
		CHECK(1 == copy->color_attachment_count && inside_block(copy->color_formats, sizeof(formats[0]), block, explicit_size)
		      && ABYSSAL_COLOR_FORMAT_SWAPCHAIN == copy->color_formats[0], "attachment formats copied into the block");
		abyssal_engine_destroy(engine);
	}
	free(block);

	/* c) attachment rules */
	config.graphics_pipeline.attachments.color_attachment_count = 2;
	expect_pipeline_rejected("two colour attachments (max 1)", &config, GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION, failures);
	config.graphics_pipeline.attachments.color_attachment_count = 1;
	formats[0] = ABYSSAL_COLOR_FORMAT_COUNT;
	expect_pipeline_rejected("unknown colour format", &config, GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION, failures);
	formats[0] = ABYSSAL_COLOR_FORMAT_SWAPCHAIN;
	config.graphics_pipeline.attachments.color_formats = NULL;
	expect_pipeline_rejected("formats NULL with count 1", &config, GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION, failures);

	/* d) order: vertex input < attachments < states */
	abyssal_engine_vertex_input_desc bad_input;
	memset(&bad_input, 0, sizeof(bad_input));
	bad_input.binding_count = 1;  /* bindings NULL */
	config.graphics_pipeline.vertex_input = bad_input;
	config.graphics_pipeline.state.multisample.sample_count = 4;
	expect_pipeline_rejected("bad vertex input + bad attachments + unsupported state", &config, GRAPHICS_VERTEX_INPUT_EXCEPTION, failures);
	memset(&(config.graphics_pipeline.vertex_input), 0, sizeof(config.graphics_pipeline.vertex_input));
	expect_pipeline_rejected("bad attachments + unsupported state", &config, GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION, failures);

	/* e) capacities of the run-time pipelines */
	config_with_shaders(&config, pair, 2);
	size_t none = abyssal_engine_query_memory(&config).size;
	config.max_graphics_pipelines = 1;
	config.graphics_pipeline_bytes = ABYSSAL_ENGINE_MAX_GRAPHICS_PIPELINE_BYTES;
	size_t max_bytes_size = abyssal_engine_query_memory(&config).size;
	CHECK(max_bytes_size >= none + ABYSSAL_ENGINE_MAX_GRAPHICS_PIPELINE_BYTES && max_bytes_size > 0,
	      "query_memory accepts ABYSSAL_ENGINE_MAX_GRAPHICS_PIPELINE_BYTES");
	config.graphics_pipeline_bytes = ABYSSAL_ENGINE_MAX_GRAPHICS_PIPELINE_BYTES + 1u;
	expect_pipeline_rejected("graphics_pipeline_bytes above ABYSSAL_ENGINE_MAX_GRAPHICS_PIPELINE_BYTES", &config, INVALID_PARAMETER_EXCEPTION, failures);
	config.max_graphics_pipelines = 2;
	config.graphics_pipeline_bytes = 1000;
	size_t two = abyssal_engine_query_memory(&config).size;
	CHECK(two >= none + 2 * 1000, "query_memory reserves max_graphics_pipelines x graphics_pipeline_bytes");
	config.max_graphics_pipelines = 3;
	CHECK(abyssal_engine_query_memory(&config).size >= two + 1000, "query_memory grows with max_graphics_pipelines");
	config.max_graphics_pipelines = 2;
	config.graphics_pipeline_bytes = 0;
	expect_pipeline_rejected("run-time pipelines without bytes", &config, INVALID_PARAMETER_EXCEPTION, failures);
	config.graphics_pipeline_bytes = 1000;
	config.max_graphics_pipelines = ABYSSAL_ENGINE_MAX_GRAPHICS_PIPELINES + 1u;
	expect_pipeline_rejected("max_graphics_pipelines above the maximum", &config, INVALID_PARAMETER_EXCEPTION, failures);
	config.max_graphics_pipelines = ABYSSAL_ENGINE_MAX_GRAPHICS_PIPELINES;
	config.graphics_pipeline_bytes = (size_t)-1 / 2;
	expect_pipeline_rejected("graphics_pipeline_bytes above the per-pipeline maximum", &config, INVALID_PARAMETER_EXCEPTION, failures);
	config.max_graphics_pipelines = 0;
	config.graphics_pipeline_bytes = 64;
	CHECK(abyssal_engine_query_memory(&config).size == none, "bytes without pipelines reserve nothing");

	/* f) new codes: known strings, appended after the pipeline state codes */
	CHECK(GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION == GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION + 1
	      && GRAPHICS_PIPELINE_CAPACITY_EXCEPTION == GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION + 1
	      && GRAPHICS_PIPELINE_HANDLE_EXCEPTION == GRAPHICS_PIPELINE_CAPACITY_EXCEPTION + 1, "pipeline codes appended in order");
	CHECK(0 != strcmp("Unknown error code", abyssal_engine_status_string(GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION))
	      && 0 != strcmp("Unknown error code", abyssal_engine_status_string(GRAPHICS_PIPELINE_CAPACITY_EXCEPTION))
	      && 0 != strcmp("Unknown error code", abyssal_engine_status_string(GRAPHICS_PIPELINE_HANDLE_EXCEPTION)),
	      "pipeline status strings known");
	printf("  ok pipeline attachments, run-time pipeline capacities, validation order\n");
}

static void test_graphics_pipeline_api(int* failures)
{
	abyssal_engine_shader_desc pair[2];
	valid_pair(pair);
	abyssal_engine_graphics_pipeline_desc desc;
	memset(&desc, 0, sizeof(desc));
	desc.shaders = pair;
	desc.shader_count = 2;

	abyssal_engine_push_constant_range pcr = { ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0, 16 };
	abyssal_engine_descriptor_binding binding = { 0, ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER, 1, ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX) };
	abyssal_engine_descriptor_set_layout_desc set_layout = { &binding, 1 };
	abyssal_engine_pipeline_layout_desc layout = { &pcr, 1, &set_layout, 1 };

	abyssal_engine_vertex_binding_desc vb = { 0, 16, ABYSSAL_VERTEX_INPUT_RATE_VERTEX };
	abyssal_engine_vertex_attribute_desc attr = { 0, 0, ABYSSAL_VERTEX_FORMAT_FLOAT32X4, 0 };
	abyssal_engine_vertex_input_desc vi = { &vb, 1, &attr, 1 };

	abyssal_engine_color_blend_attachment_state blend = { 0, ABYSSAL_BLEND_FACTOR_ZERO, ABYSSAL_BLEND_FACTOR_ZERO, ABYSSAL_BLEND_OP_ADD, ABYSSAL_BLEND_FACTOR_ZERO, ABYSSAL_BLEND_FACTOR_ZERO, ABYSSAL_BLEND_OP_ADD, ABYSSAL_COLOR_WRITE_ALL };
	abyssal_engine_pipeline_state_desc state = desc.state;
	state.color_blend_attachments = &blend;
	state.color_blend_attachment_count = 1;

	abyssal_engine_color_format fmt = ABYSSAL_COLOR_FORMAT_SWAPCHAIN;
	abyssal_engine_pipeline_attachments_desc att = { &fmt, 1 };

	uint32_t words[15];
	memcpy(words, k_spv, sizeof(words));
	char entry[] = "main";
	abyssal_engine_shader_desc host_pair[2];
	host_pair[0] = shader_desc(ABYSSAL_SHADER_STAGE_VERTEX, words, sizeof(words), entry);
	host_pair[1] = shader_desc(ABYSSAL_SHADER_STAGE_FRAGMENT, words, sizeof(words), entry);

	abyssal_engine_graphics_pipeline_desc complex_desc = desc;
	complex_desc.shaders = host_pair;
	complex_desc.shader_count = 2;
	complex_desc.layout = layout;
	complex_desc.vertex_input = vi;
	complex_desc.state = state;
	complex_desc.attachments = att;

	const size_t complex_size = abyssal_engine_graphics_pipeline_size(&complex_desc);

	/* a) graphics_pipeline_size */
	const size_t size = abyssal_engine_graphics_pipeline_size(&desc);
	CHECK(size >= 2 * sizeof(abyssal_engine_shader_desc) + 2 * sizeof(k_spv) + 2 * sizeof("main"), "pipeline size covers shaders, words, names");
	CHECK(0 == abyssal_engine_graphics_pipeline_size(NULL), "pipeline size NULL -> 0");
	abyssal_engine_graphics_pipeline_desc no_shaders = desc;
	no_shaders.shaders = NULL;
	no_shaders.shader_count = 0;
	CHECK(0 == abyssal_engine_graphics_pipeline_size(&no_shaders), "pipeline size without shaders -> 0");
	abyssal_engine_graphics_pipeline_desc bad = desc;
	bad.state.topology = ABYSSAL_PRIMITIVE_TOPOLOGY_COUNT;
	CHECK(0 == abyssal_engine_graphics_pipeline_size(&bad), "pipeline size invalid -> 0");
	abyssal_engine_push_constant_range range = { ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0, 8 };
	abyssal_engine_graphics_pipeline_desc bigger = desc;
	bigger.layout.push_constant_ranges = &range;
	bigger.layout.push_constant_range_count = 1;
	CHECK(abyssal_engine_graphics_pipeline_size(&bigger) >= size + sizeof(range), "pipeline size grows with the layout arrays");
	abyssal_engine_graphics_pipeline_desc layout_only = bigger;
	layout_only.shaders = NULL;
	layout_only.shader_count = 0;
	CHECK(0 == abyssal_engine_graphics_pipeline_size(&layout_only), "pipeline size without shaders but with a layout -> 0");

	/* b) headless engine with 2 run-time slots of at least `complex_size` bytes */
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	abyssal_engine_config config;
	abyssal_engine_config_init(&config);
	config.max_graphics_pipelines = 2;
	config.graphics_pipeline_bytes = complex_size;
	abyssal_engine_memory_req req = abyssal_engine_query_memory(&config);
	void* block = malloc(req.size);
	abyssal_engine_memory memory = { block, req.size };
	abyssal_engine* engine = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &memory, &engine), "headless create with 2 pipeline slots");
	if(NULL == engine)
	{
		free(block);
		return;
	}

	abyssal_engine_graphics_pipeline h1 = { 0xDEADu }, h2 = { 0 }, h3 = { 0 };
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_create_graphics_pipeline(NULL, &complex_desc, &h1) && 0 == h1.id, "create pipeline NULL engine (out zeroed)");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_create_graphics_pipeline(engine, NULL, &h1), "create pipeline NULL desc");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_create_graphics_pipeline(engine, &complex_desc, NULL), "create pipeline NULL out");
	CHECK(GRAPHICS_PIPELINE_STATE_EXCEPTION == abyssal_engine_create_graphics_pipeline(engine, &bad, &h1) && 0 == h1.id, "create pipeline invalid state");
	CHECK(GRAPHICS_SHADER_EXCEPTION == abyssal_engine_create_graphics_pipeline(engine, &no_shaders, &h1), "create pipeline without shaders");
	abyssal_engine_push_constant_range ranges[2] = {
		{ ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0, 16 },
		{ ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_FRAGMENT), 16, 16 }
	};
	abyssal_engine_graphics_pipeline_desc bigger_desc = complex_desc;
	bigger_desc.layout.push_constant_ranges = ranges;
	bigger_desc.layout.push_constant_range_count = 2;
	CHECK(GRAPHICS_PIPELINE_CAPACITY_EXCEPTION == abyssal_engine_create_graphics_pipeline(engine, &bigger_desc, &h1) && 0 == h1.id,
	      "create pipeline larger than graphics_pipeline_bytes");

	/* c) copy: independent of the host buffers, inside the block, deep copy check of all array pointers */
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(engine, &complex_desc, &h1) && 0 != h1.id, "create complex pipeline 1");
	memset(words, 0, sizeof(words));
	entry[0] = 'X';
	memset(host_pair, 0, sizeof(host_pair));
	memset(&pcr, 0xFF, sizeof(pcr));
	memset(&binding, 0xFF, sizeof(binding));
	memset(&set_layout, 0, sizeof(set_layout));
	memset(&vb, 0xFF, sizeof(vb));
	memset(&attr, 0xFF, sizeof(attr));
	memset(&blend, 0xFF, sizeof(blend));
	fmt = ABYSSAL_COLOR_FORMAT_COUNT;

	const pipeline_slot* slot = &(engine->pipelines.slots[h1.id & 0xFFFFu]);
	CHECK(1 == slot->live && 2 == slot->desc.shader_count
	      && inside_block(slot->desc.shaders, 2 * sizeof(abyssal_engine_shader_desc), block, req.size)
	      && slot->desc.shaders != host_pair
	      && inside_block(slot->desc.shaders[0].code, sizeof(k_spv), block, req.size)
	      && 0 == memcmp(slot->desc.shaders[0].code, k_spv, sizeof(k_spv))
	      && 0 == strcmp("main", slot->desc.shaders[1].entry_point)

	      && inside_block(slot->desc.layout.push_constant_ranges, sizeof(pcr), block, req.size)
	      && slot->desc.layout.push_constant_ranges != &pcr
	      && 1 == slot->desc.layout.push_constant_range_count
	      && slot->desc.layout.push_constant_ranges[0].size == 16u

	      && inside_block(slot->desc.layout.set_layouts, sizeof(set_layout), block, req.size)
	      && slot->desc.layout.set_layouts != &set_layout
	      && 1 == slot->desc.layout.set_layout_count

	      && inside_block(slot->desc.layout.set_layouts[0].bindings, sizeof(binding), block, req.size)
	      && slot->desc.layout.set_layouts[0].bindings != &binding
	      && 1 == slot->desc.layout.set_layouts[0].binding_count
	      && slot->desc.layout.set_layouts[0].bindings[0].count == 1u
	      && slot->desc.layout.set_layouts[0].bindings[0].type == ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER

	      && inside_block(slot->desc.vertex_input.bindings, sizeof(vb), block, req.size)
	      && slot->desc.vertex_input.bindings != &vb
	      && 1 == slot->desc.vertex_input.binding_count
	      && slot->desc.vertex_input.bindings[0].stride == 16u

	      && inside_block(slot->desc.vertex_input.attributes, sizeof(attr), block, req.size)
	      && slot->desc.vertex_input.attributes != &attr
	      && 1 == slot->desc.vertex_input.attribute_count
	      && slot->desc.vertex_input.attributes[0].format == ABYSSAL_VERTEX_FORMAT_FLOAT32X4

	      && inside_block(slot->desc.state.color_blend_attachments, sizeof(blend), block, req.size)
	      && slot->desc.state.color_blend_attachments != &blend
	      && 1 == slot->desc.state.color_blend_attachment_count
	      && slot->desc.state.color_blend_attachments[0].color_write_mask == ABYSSAL_COLOR_WRITE_ALL

	      && inside_block(slot->desc.attachments.color_formats, sizeof(fmt), block, req.size)
	      && slot->desc.attachments.color_formats != &fmt
	      && 1 == slot->desc.attachments.color_attachment_count
	      && slot->desc.attachments.color_formats[0] == ABYSSAL_COLOR_FORMAT_SWAPCHAIN,
	      "complex pipeline copy inside the block, independent of host buffers and pointers");

	/* d) capacity, handles, slot reuse (host arrays restored: complex_desc points to them) */
	pcr = (abyssal_engine_push_constant_range){ ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0, 16 };
	binding = (abyssal_engine_descriptor_binding){ 0, ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER, 1, ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX) };
	set_layout = (abyssal_engine_descriptor_set_layout_desc){ &binding, 1 };
	vb = (abyssal_engine_vertex_binding_desc){ 0, 16, ABYSSAL_VERTEX_INPUT_RATE_VERTEX };
	attr = (abyssal_engine_vertex_attribute_desc){ 0, 0, ABYSSAL_VERTEX_FORMAT_FLOAT32X4, 0 };
	blend = (abyssal_engine_color_blend_attachment_state){ 0, ABYSSAL_BLEND_FACTOR_ZERO, ABYSSAL_BLEND_FACTOR_ZERO, ABYSSAL_BLEND_OP_ADD,
	                                                       ABYSSAL_BLEND_FACTOR_ZERO, ABYSSAL_BLEND_FACTOR_ZERO, ABYSSAL_BLEND_OP_ADD, ABYSSAL_COLOR_WRITE_ALL };
	fmt = ABYSSAL_COLOR_FORMAT_SWAPCHAIN;
	memcpy(words, k_spv, sizeof(words));
	strcpy(entry, "main");
	host_pair[0] = shader_desc(ABYSSAL_SHADER_STAGE_VERTEX, words, sizeof(words), entry);
	host_pair[1] = shader_desc(ABYSSAL_SHADER_STAGE_FRAGMENT, words, sizeof(words), entry);
	complex_desc.shaders = host_pair;

	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(engine, &complex_desc, &h2) && 0 != h2.id && h2.id != h1.id, "create pipeline 2");
	CHECK(GRAPHICS_PIPELINE_CAPACITY_EXCEPTION == abyssal_engine_create_graphics_pipeline(engine, &complex_desc, &h3) && 0 == h3.id, "third pipeline: no free slot");
	abyssal_engine_graphics_pipeline zero = { 0 }, frame_slot = { 0x10000u }, out_of_range = { 3u };
	CHECK(GRAPHICS_PIPELINE_HANDLE_EXCEPTION == abyssal_engine_destroy_graphics_pipeline(engine, zero), "destroy handle 0");
	CHECK(GRAPHICS_PIPELINE_HANDLE_EXCEPTION == abyssal_engine_destroy_graphics_pipeline(engine, frame_slot), "destroy the drawn pipeline slot refused");
	CHECK(GRAPHICS_PIPELINE_HANDLE_EXCEPTION == abyssal_engine_destroy_graphics_pipeline(engine, out_of_range), "destroy slot out of range");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_destroy_graphics_pipeline(NULL, h1), "destroy pipeline NULL engine");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(engine, h1), "destroy pipeline 1");
	CHECK(0 == slot->live && NULL == slot->desc.shaders, "destroyed slot cleared");
	CHECK(GRAPHICS_PIPELINE_HANDLE_EXCEPTION == abyssal_engine_destroy_graphics_pipeline(engine, h1), "destroy pipeline 1 twice");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(engine, &complex_desc, &h3) && 0 != h3.id && h3.id != h1.id
	      && (h3.id & 0xFFFFu) == (h1.id & 0xFFFFu), "slot reused with a new handle");
	CHECK(GRAPHICS_PIPELINE_HANDLE_EXCEPTION == abyssal_engine_destroy_graphics_pipeline(engine, h1), "stale handle refused after reuse");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(engine, h3), "destroy the reused slot");

	/* e) frames keep working, destroyed engine refuses */
	abyssal_engine_frame_stats stats;
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 1000000ull, NULL, 0, &stats), "headless frame with a run-time pipeline alive");
	abyssal_engine_destroy(engine);
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_create_graphics_pipeline(engine, &complex_desc, &h3), "create pipeline after destroy");
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_destroy_graphics_pipeline(engine, h2), "destroy pipeline after destroy");
	free(block);

	/* f) exact size through public API: size - 1 -> CAPACITY_EXCEPTION; == size -> SUCCESS */
	abyssal_engine_config exact_config;
	abyssal_engine_config_init(&exact_config);
	exact_config.max_graphics_pipelines = 1;
	exact_config.graphics_pipeline_bytes = complex_size - 1;
	abyssal_engine_memory_req req_sub1 = abyssal_engine_query_memory(&exact_config);
	void* block_sub1 = malloc(req_sub1.size);
	abyssal_engine_memory mem_sub1 = { block_sub1, req_sub1.size };
	abyssal_engine* engine_sub1 = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &exact_config, &mem_sub1, &engine_sub1), "headless create with size - 1 pipeline bytes");
	if(NULL != engine_sub1)
	{
		abyssal_engine_graphics_pipeline h_test = { 0xDEADu };
		CHECK(GRAPHICS_PIPELINE_CAPACITY_EXCEPTION == abyssal_engine_create_graphics_pipeline(engine_sub1, &complex_desc, &h_test)
		      && 0 == h_test.id, "create pipeline with size - 1 returns CAPACITY_EXCEPTION");
		abyssal_engine_destroy(engine_sub1);
	}
	free(block_sub1);

	exact_config.graphics_pipeline_bytes = complex_size;
	abyssal_engine_memory_req req_exact = abyssal_engine_query_memory(&exact_config);
	void* block_exact = malloc(req_exact.size);
	abyssal_engine_memory mem_exact = { block_exact, req_exact.size };
	abyssal_engine* engine_exact = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &exact_config, &mem_exact, &engine_exact), "headless create with exact size pipeline bytes");
	if(NULL != engine_exact)
	{
		abyssal_engine_graphics_pipeline h_test = { 0 };
		CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(engine_exact, &complex_desc, &h_test)
		      && 0 != h_test.id, "create pipeline with exact size succeeds");
		abyssal_engine_destroy(engine_exact);
	}
	free(block_exact);

	printf("  ok graphics pipeline create/destroy (complex size %zu, block %zu)\n", complex_size, req.size);
}

static void test_list_gpus_arguments(int* failures)
{
	size_t count = 0;
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_list_gpus(NULL, 0, NULL), "list_gpus NULL count");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_list_gpus(NULL, 3, &count), "list_gpus NULL array with capacity");
	printf("  ok list_gpus argument checks\n");
}

int main(void)
{
	int failure_count = 0;
	int* failures = &failure_count;

	printf("Abyssal Engine API tests (headless)\n");
	test_config_init(failures);
	test_query_memory(failures);
	test_create_errors(failures);
	test_headless_success(failures);
	test_quit_event(failures);
	test_surface_and_input_events(failures);
	test_present_never_called_headless(failures);
	test_destroy(failures);
	test_status_strings(failures);
	test_shader_descriptions(failures);
	test_pipeline_layout(failures);
	test_vertex_input(failures);
	test_pipeline_state(failures);
	test_pipeline_attachments(failures);
	test_graphics_pipeline_api(failures);
	test_list_gpus_arguments(failures);
	if(0 != failure_count)
	{
		printf("%d failure(s)\n", failure_count);
		return 1;
	}
	printf("All API tests passed\n");
	return 0;
}
