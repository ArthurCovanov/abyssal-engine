/**
 * @file    011_test_api.c
 * @brief   Headless unit tests of the public engine API (api/engine.h).
 *
 * @details Links only libabyssal_engine.a and its dependencies: no GLFW, no
 *          window, no GPU. Covers config_init, query_memory, the argument
 *          and memory-block errors of abyssal_engine_create, a headless
 *          frame lifecycle (frame index, quit, surface events without a
 *          surface, input events, render no-op, present never called),
 *          destroy semantics, shader blob validation (create and query_memory,
 *          copy into the block, no-shader rule with a surface bridge), status
 *          strings and the argument checks of abyssal_engine_list_gpus (its
 *          success path needs Vulkan and is not called here).
 *
 * @par Français
 *          Tests unitaires headless de l'API publique (api/engine.h) : seulement
 *          libabyssal_engine.a et ses dépendances, sans GLFW, sans fenêtre ni GPU.
 *          Couvre config_init, query_memory, les erreurs d'arguments et de bloc
 *          mémoire de abyssal_engine_create, le cycle de frame headless, la fin
 *          de vie (destroy), la validation des blobs de shader et les chaînes de
 *          statut.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api/engine.h"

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
	CHECK(NULL == config.shaders.vertex.code && 0 == config.shaders.vertex.size_bytes
	      && NULL == config.shaders.fragment.code && 0 == config.shaders.fragment.size_bytes, "config_init shaders empty");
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

/* Fake SPIR-V: magic, version, generator, bound, schema. Never given to Vulkan here. */
static const uint32_t k_spv[8] = { 0x07230203u, 0x00010000u, 0, 8, 0, 0, 0, 0 };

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

static abyssal_engine_shader_blob shader_blob(const uint32_t* code, size_t size_bytes)
{
	abyssal_engine_shader_blob blob;
	blob.code = code;
	blob.size_bytes = size_bytes;
	return blob;
}

/** Default config with both shader stages set. */
static void config_with_shaders(abyssal_engine_config* config, abyssal_engine_shader_blob vertex,
                                abyssal_engine_shader_blob fragment)
{
	abyssal_engine_config_init(config);
	config->shaders.vertex = vertex;
	config->shaders.fragment = fragment;
}

/** Block size large enough for every config used in test_shader_blobs. */
static size_t shader_block_size(void)
{
	abyssal_engine_config config;
	config_with_shaders(&config, shader_blob(k_spv, sizeof(k_spv)), shader_blob(k_spv, sizeof(k_spv)));
	return abyssal_engine_query_memory(&config).size;
}

/** An invalid shader set: query_memory size 0 and create GRAPHICS_SHADER_EXCEPTION. */
static void expect_shaders_rejected(const char* what, abyssal_engine_shader_blob vertex,
                                    abyssal_engine_shader_blob fragment, int* failures)
{
	char msg[160];
	abyssal_engine_config config;
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	config_with_shaders(&config, vertex, fragment);

	snprintf(msg, sizeof(msg), "query_memory size 0 for %s", what);
	CHECK(0 == abyssal_engine_query_memory(&config).size, msg);

	size_t size = shader_block_size();
	void* block = malloc(size);
	CHECK(NULL != block, "malloc shader rejection block");
	abyssal_engine_memory memory = { block, size };
	abyssal_engine* engine = (abyssal_engine*)1;
	snprintf(msg, sizeof(msg), "create GRAPHICS_SHADER_EXCEPTION for %s", what);
	CHECK(GRAPHICS_SHADER_EXCEPTION == abyssal_engine_create(&host, &config, &memory, &engine), msg);
	snprintf(msg, sizeof(msg), "out NULL after %s", what);
	CHECK(NULL == engine, msg);
	free(block);
}

static void test_shader_blobs(int* failures)
{
	/* a) query_memory grows by the two blobs; alignment unchanged */
	abyssal_engine_config none;
	abyssal_engine_config_init(&none);
	abyssal_engine_memory_req req_none = abyssal_engine_query_memory(&none);
	abyssal_engine_config valid;
	config_with_shaders(&valid, shader_blob(k_spv, sizeof(k_spv)), shader_blob(k_spv, sizeof(k_spv)));
	abyssal_engine_memory_req req_valid = abyssal_engine_query_memory(&valid);
	CHECK(req_valid.size >= req_none.size + 2 * sizeof(k_spv), "query_memory with shaders grows by the two blobs");
	CHECK(req_valid.alignment == req_none.alignment, "query_memory alignment unchanged by shaders");

	/* b) create copies the words: overwrite the source, the engine still runs */
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	uint32_t spv[8];
	memcpy(spv, k_spv, sizeof(spv));
	config_with_shaders(&valid, shader_blob(spv, sizeof(spv)), shader_blob(spv, sizeof(spv)));
	req_valid = abyssal_engine_query_memory(&valid);
	void* block = malloc(req_valid.size);
	CHECK(NULL != block, "malloc valid shader block");
	abyssal_engine_memory memory = { block, req_valid.size };
	abyssal_engine* engine = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &valid, &memory, &engine) && NULL != engine,
	      "create with valid shader set");
	memset(spv, 0xEE, sizeof(spv)); /* the engine must have its own copy */
	abyssal_engine_frame_stats stats;
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 1000, NULL, 0, &stats), "frame after source overwritten");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 2000, NULL, 0, &stats), "second frame after source overwritten");
	destroy_headless(engine, block);

	/* c) invalid blobs, one case each */
	uint32_t bad_magic[8];
	memcpy(bad_magic, k_spv, sizeof(bad_magic));
	bad_magic[0] = 0x12345678u;
	abyssal_engine_shader_blob good = shader_blob(k_spv, sizeof(k_spv));
	abyssal_engine_shader_blob none_blob = shader_blob(NULL, 0);
	expect_shaders_rejected("vertex code NULL with size 32", shader_blob(NULL, 32), good, failures);
	expect_shaders_rejected("vertex size 30 (not a multiple of 4)", shader_blob(k_spv, 30), good, failures);
	expect_shaders_rejected("vertex size 16 (< 20)", shader_blob(k_spv, 16), good, failures);
	expect_shaders_rejected("vertex wrong magic", shader_blob(bad_magic, sizeof(bad_magic)), good, failures);
	expect_shaders_rejected("fragment size 30 (not a multiple of 4)", good, shader_blob(k_spv, 30), failures);
	expect_shaders_rejected("only vertex given", good, none_blob, failures);
	expect_shaders_rejected("only fragment given", none_blob, good, failures);

	/* d) no shaders + vk_create_surface: refused; with a valid set: accepted, surface never called */
	surface_ctx sctx = {0};
	abyssal_engine_host surface_host;
	memset(&surface_host, 0, sizeof(surface_host));
	surface_host.user = &sctx;
	surface_host.vk_create_surface = fake_create_surface;
	abyssal_engine_config no_shaders;
	abyssal_engine_config_init(&no_shaders);
	size_t size = shader_block_size();
	block = malloc(size);
	CHECK(NULL != block, "malloc surface block");
	memory.base = block;
	memory.size = size;
	engine = (abyssal_engine*)1;
	CHECK(GRAPHICS_SHADER_EXCEPTION == abyssal_engine_create(&surface_host, &no_shaders, &memory, &engine),
	      "no shaders with vk_create_surface -> GRAPHICS_SHADER_EXCEPTION");
	CHECK(NULL == engine, "out NULL after no-shader surface refusal");
	config_with_shaders(&valid, shader_blob(k_spv, sizeof(k_spv)), shader_blob(k_spv, sizeof(k_spv)));
	engine = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&surface_host, &valid, &memory, &engine) && NULL != engine,
	      "valid shaders with vk_create_surface -> success");
	CHECK(0 == sctx.surface_calls, "vk_create_surface not called by create");
	destroy_headless(engine, block);

	/* e) status string for the new code is distinct */
	const char* shader_str = abyssal_engine_status_string(GRAPHICS_SHADER_EXCEPTION);
	CHECK(NULL != shader_str && '\0' != shader_str[0], "GRAPHICS_SHADER_EXCEPTION string non-empty");
	CHECK(NULL != shader_str && 0 != strcmp(shader_str, abyssal_engine_status_string(INVALID_PARAMETER_EXCEPTION)),
	      "GRAPHICS_SHADER_EXCEPTION string differs from INVALID_PARAMETER_EXCEPTION");

	printf("  ok shader blobs (query_memory %zu -> %zu, validation, copy, no-shader rule)\n",
	       req_none.size, req_valid.size);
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
	test_shader_blobs(failures);
	test_list_gpus_arguments(failures);
	if(0 != failure_count)
	{
		printf("%d failure(s)\n", failure_count);
		return 1;
	}
	printf("All API tests passed\n");
	return 0;
}
