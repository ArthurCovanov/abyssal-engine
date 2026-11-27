/**
 * @file    011_test_api.c
 * @brief   Headless unit tests of the public engine API (api/engine.h).
 *
 * @details Links only libabyssal_engine.a and its dependencies: no GLFW, no
 *          window, no GPU. Covers config_init, the host allocator (one
 *          allocation for the central state, its size following the config,
 *          allocation failure, one callback only, balance 0 after destroy),
 *          the argument errors of abyssal_engine_create, a headless frame
 *          lifecycle (frame index, quit, surface events without a surface,
 *          input events, render no-op, present never called), destroy
 *          semantics, shader description validation (status per rule, copy of
 *          descriptions / words / entry points into the central state,
 *          no-shader rule with a surface bridge), pipeline layout, vertex input,
 *          state and attachment validation (copies, order of the status codes),
 *          run-time graphics pipelines (pool handles, exact-size copies, no
 *          count limit, allocation failure, leaks destroyed and reported at
 *          destroy), status strings and the argument checks of
 *          abyssal_engine_list_gpus (its success path needs Vulkan and is not
 *          called here). The central state size is measured white box
 *          (engine_memory_carve, the pass create uses).
 *
 * @par Français
 *          Tests unitaires headless de l'API publique (api/engine.h) : seulement
 *          libabyssal_engine.a et ses dépendances, sans GLFW, sans fenêtre ni GPU.
 *          Couvre config_init, l'allocateur hôte, les erreurs d'arguments de
 *          abyssal_engine_create, le cycle de frame headless, la fin de vie
 *          (destroy), la validation des descriptions du pipeline, les pipelines
 *          créés à l'exécution et les chaînes de statut.
 *
 * @note    Abyssal Engine
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api/engine.h"
#include "core/engine_core.h" /* white box: copies in the central state, pipeline store, state size */
#include "rendering/description/graphics_pipeline_description.h" /* white box: exact copy size */
#include "shader_test_module.h"

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/** 1 when [p, p + size) lies inside [base, base + block_size). */
static int inside_block(const void* p, size_t size, const void* base, size_t block_size)
{
	const unsigned char* b = (const unsigned char*)base;
	const unsigned char* q = (const unsigned char*)p;
	return NULL != p && q >= b && q + size <= b + block_size;
}

/** Size and alignment of the central state create allocates for a config. */
typedef struct state_req
{
	size_t size;       /**< 0 = config refused. */
	size_t alignment;
} state_req;

/** White box: the measuring pass of engine_memory_carve (the one create uses). */
static state_req state_query(const abyssal_engine_config* config)
{
	state_req req = { 0, ENGINE_MEMORY_DEFAULT_ALIGNMENT };
	(void)engine_memory_carve(config, NULL, 0, &(req.size));
	return req;
}

/** Counting host allocator (state through the user pointer). */
typedef struct api_allocator
{
	unsigned calls;        /**< allocate calls, failed ones included. */
	unsigned fail_at;      /**< The fail_at-th call returns NULL (0 = never). */
	unsigned releases;     /**< release calls. */
	unsigned live_blocks;
	size_t live_bytes;
	void* last;            /**< Last successful allocation. */
	size_t last_size;
	size_t last_alignment;
	int keep;              /**< 1: release counts but does not free (arena-like host; freed by the test). */
	void* kept;            /**< With keep: the block released last. */
} api_allocator;

static void* api_allocate(void* user, size_t size, size_t alignment)
{
	api_allocator* allocator = (api_allocator*)user;
	allocator->calls++;
	if(allocator->calls == allocator->fail_at || alignment > _Alignof(max_align_t))
		return NULL;
	void* pointer = malloc(size);
	if(NULL != pointer)
	{
		allocator->live_blocks++;
		allocator->live_bytes += size;
		allocator->last = pointer;
		allocator->last_size = size;
		allocator->last_alignment = alignment;
	}
	return pointer;
}

static void api_release(void* user, void* pointer, size_t size, size_t alignment)
{
	api_allocator* allocator = (api_allocator*)user;
	(void)alignment;
	allocator->releases++;
	allocator->live_blocks--;
	allocator->live_bytes -= size;
	if(allocator->keep)
		allocator->kept = pointer;
	else
		free(pointer);
}

/** Zero the counters and route config through them. */
static void use_counting_allocator(abyssal_engine_config* config, api_allocator* allocator)
{
	memset(allocator, 0, sizeof(*allocator));
	config->allocator.user = allocator;
	config->allocator.allocate = api_allocate;
	config->allocator.release = api_release;
}

/** Log callback counting WARNING lines (leak reports). */
typedef struct log_counter
{
	int warnings;
} log_counter;

static void count_log(void* user, abyssal_engine_log_level level, const char* message)
{
	log_counter* counter = (log_counter*)user;
	(void)message;
	if(ABYSSAL_LOG_WARNING == level)
		counter->warnings++;
}

/**
 * @brief   Create a headless engine with the default config (default allocator).
 *
 * @par Français
 *          Crée un moteur headless avec la configuration par défaut.
 *
 * @param[in]  host  Host services (no surface bridge).
 * @return  The engine, or NULL on failure (reported by CHECK).
 */
static abyssal_engine* create_headless(const abyssal_engine_host* host, int* failures)
{
	abyssal_engine_config config;
	abyssal_engine_config_init(&config);
	abyssal_engine* engine = NULL;
	abyssal_engine_status status = abyssal_engine_create(host, &config, &engine);
	CHECK(RETURN_SUCCESS == status && NULL != engine, "create headless engine");
	return engine;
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
	CHECK(NULL == config.allocator.user && NULL == config.allocator.allocate && NULL == config.allocator.release,
	      "config_init: default host allocator (all zero)");
	abyssal_engine_config_init(NULL); /* must not crash */
	printf("  ok config_init\n");
}

static void test_state_size(int* failures)
{
	abyssal_engine_config config;
	abyssal_engine_config_init(&config);
	state_req req = state_query(&config);
	CHECK(req.size >= sizeof(struct abyssal_engine), "state size holds the engine struct");

	config.api_version = 0;
	CHECK(0 == state_query(&config).size, "state size: bad api_version -> 0");
	CHECK(0 == state_query(NULL).size, "state size: NULL -> 0");

	abyssal_engine_config_init(&config);
	config.settings.version = "1";
	size_t small = state_query(&config).size;
	config.settings.version = "a much longer version string, copied into the central state";
	size_t large = state_query(&config).size;
	CHECK(large > small, "state size grows with settings strings");
	printf("  ok central state size (%zu bytes)\n", req.size);
}

/** create: ONE allocation of the measured size; destroy: released, balance 0; failure and partial allocator refused. */
static void test_host_allocator(int* failures)
{
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	abyssal_engine_config config;
	api_allocator allocator;
	abyssal_engine* engine = NULL;
	abyssal_engine_frame_stats stats;

	/* a) one allocation, the central state, at the measured size and default alignment */
	abyssal_engine_config_init(&config);
	config.settings.version = "2.0";
	const size_t expected = state_query(&config).size;
	use_counting_allocator(&config, &allocator);
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &engine) && NULL != engine, "create on the counting allocator");
	CHECK(1u == allocator.calls && 1u == allocator.live_blocks && expected == allocator.live_bytes,
	      "create: exactly one allocation of the measured size");
	CHECK((void*)engine == allocator.last && expected == allocator.last_size && ENGINE_MEMORY_DEFAULT_ALIGNMENT == allocator.last_alignment,
	      "the engine is the central state allocation (default alignment)");
	CHECK(NULL != engine && expected == engine->memory.accounting.category[MEMORY_CATEGORY_HOST].current,
	      "HOST accounting holds the central state");
	int i = 0;
	for(i = 0; i < 100; i++)
		(void)abyssal_engine_frame(engine, 1000u + (uint64_t)i * 16666667u, NULL, 0, &stats);
	CHECK(1u == allocator.calls, "100 headless frames allocate nothing");
	abyssal_engine_destroy(engine);
	CHECK(1u == allocator.releases && 0u == allocator.live_blocks && 0u == allocator.live_bytes, "destroy releases the central state: balance 0");

	/* b) allocation failure: status, nothing kept, out NULL */
	abyssal_engine_config_init(&config);
	use_counting_allocator(&config, &allocator);
	allocator.fail_at = 1u;
	engine = (abyssal_engine*)1;
	CHECK(MEMORY_ALLOCATION_EXCEPTION == abyssal_engine_create(&host, &config, &engine), "allocator returns NULL -> MEMORY_ALLOCATION_EXCEPTION");
	CHECK(NULL == engine && 1u == allocator.calls && 0u == allocator.live_blocks && 0u == allocator.releases, "nothing kept after the failure");

	/* c) one callback only */
	abyssal_engine_config_init(&config);
	use_counting_allocator(&config, &allocator);
	config.allocator.release = NULL;
	engine = (abyssal_engine*)1;
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_create(&host, &config, &engine) && NULL == engine, "allocate without release refused");
	config.allocator.release = api_release;
	config.allocator.allocate = NULL;
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_create(&host, &config, &engine) && NULL == engine, "release without allocate refused");
	CHECK(0u == allocator.calls, "a refused allocator is never called");

	/* d) invalid config: refused before any allocation */
	abyssal_engine_config_init(&config);
	use_counting_allocator(&config, &allocator);
	config.max_pending_events = 65537u;
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_create(&host, &config, &engine) && NULL == engine
	      && 0u == allocator.calls, "max_pending_events above 65536 refused before allocating");
	printf("  ok host allocator (one central allocation, failure, partial allocator, balance 0)\n");
}

static void test_create_errors(int* failures)
{
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	abyssal_engine_config config;
	abyssal_engine_config_init(&config);
	abyssal_engine* engine = (abyssal_engine*)1;

	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_create(NULL, &config, &engine), "create NULL host");
	CHECK(NULL == engine, "out NULL after NULL host");
	engine = (abyssal_engine*)1;
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_create(&host, NULL, &engine), "create NULL config");
	CHECK(NULL == engine, "out NULL after NULL config");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_create(&host, &config, NULL), "create NULL out");

	config.api_version = 1;
	engine = (abyssal_engine*)1;
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_create(&host, &config, &engine), "create bad api_version");
	CHECK(NULL == engine, "out NULL after bad api_version");
	config.api_version = ABYSSAL_ENGINE_API_VERSION - 1u;
	engine = (abyssal_engine*)1;
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_create(&host, &config, &engine) && NULL == engine, "create previous api_version (8) refused");
	abyssal_engine_config_init(&config);

	abyssal_engine_host withExtensions = host;
	withExtensions.vk_instance_extension_count = 2;
	withExtensions.vk_instance_extensions = NULL;
	engine = (abyssal_engine*)1;
	CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_create(&withExtensions, &config, &engine), "create extension count without list");
	CHECK(NULL == engine, "out NULL after extension error");

	printf("  ok create argument errors\n");
}

static void test_headless_success(int* failures)
{
	char version[16] = "1.0.0";
	char gpu[16] = "Intel";
	abyssal_engine_config config;
	abyssal_engine_config_init(&config);
	config.settings.version = version;
	config.settings.gpu = gpu;
	state_req req = state_query(&config);
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	abyssal_engine* engine = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &engine), "create with settings strings");
	CHECK(NULL != engine, "engine pointer set");
	CHECK(NULL != engine && req.size == engine->state_size, "central state of the measured size");
	CHECK(NULL != engine && inside_block(engine->config.settings.version, sizeof("1.0.0"), engine, req.size)
	      && inside_block(engine->config.settings.gpu, sizeof("Intel"), engine, req.size), "settings strings copied into the central state");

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
	CHECK(NULL != engine && 0 == strcmp("1.0.0", engine->config.settings.version) && 0 == strcmp("Intel", engine->config.settings.gpu),
	      "copied settings intact after the host buffers were overwritten");

	abyssal_engine_destroy(engine);
	printf("  ok headless frame lifecycle and settings copy\n");
}

static void test_quit_event(int* failures)
{
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	abyssal_engine* engine = create_headless(&host, failures);
	CHECK(NULL != engine, "engine for quit test");

	abyssal_engine_event quit;
	memset(&quit, 0, sizeof(quit));
	quit.type = ABYSSAL_EV_QUIT;
	abyssal_engine_frame_stats stats;
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 1000, &quit, 1, &stats), "frame with QUIT");
	CHECK(1 == stats.quit_requested, "QUIT sets quit_requested");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 2000, NULL, 0, &stats), "frame after QUIT");
	CHECK(1 == stats.quit_requested, "quit_requested stays 1");

	abyssal_engine_destroy(engine);
	printf("  ok QUIT event is latched\n");
}

static void test_surface_and_input_events(int* failures)
{
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	abyssal_engine* engine = create_headless(&host, failures);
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

	abyssal_engine_destroy(engine);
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
	present_ctx ctx = {0};
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	host.user = &ctx;
	host.present = count_present;
	abyssal_engine* engine = create_headless(&host, failures);
	CHECK(NULL != engine, "engine for present test");

	abyssal_engine_frame_stats stats;
	for(int i = 0; i < 3; i++)
		CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 1000 + (uint64_t)i * 1000, NULL, 0, &stats), "frame with present callback");
	CHECK(RETURN_SUCCESS == abyssal_engine_render(engine, NULL, NULL, 0.5f), "render with present callback");
	CHECK(0 == ctx.present_calls, "present not called without surface");

	abyssal_engine_destroy(engine);
	printf("  ok present callback never called headless\n");
}

static void test_destroy(int* failures)
{
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	abyssal_engine_config config;
	abyssal_engine_config_init(&config);
	api_allocator allocator;
	use_counting_allocator(&config, &allocator);
	/* Arena-like host: release does not give the bytes back, so reading the
	   destroyed state stays defined (with a freeing allocator the pointer is
	   invalid after destroy, like a freed pointer). */
	allocator.keep = 1;
	abyssal_engine* engine = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &engine) && NULL != engine, "engine for destroy test");

	abyssal_engine_destroy(engine);
	CHECK(1u == allocator.releases && 0u == allocator.live_blocks && (void*)engine == allocator.kept, "destroy released the central state");
	abyssal_engine_frame_stats stats;
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_frame(engine, 1000, NULL, 0, &stats), "frame on a released state refused");
	abyssal_engine_destroy(engine); /* released state: harmless, nothing released twice */
	CHECK(1u == allocator.releases, "second destroy releases nothing");
	abyssal_engine_destroy(NULL);   /* NULL: harmless */
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_frame(NULL, 1000, NULL, 0, &stats), "frame NULL engine");
	free(allocator.kept);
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

/** An invalid shader set: state size 0 and create returns expected. */
static void expect_shaders_rejected(const char* what, const abyssal_engine_shader_desc* shaders, uint32_t count,
                                    abyssal_engine_status expected, int* failures)
{
	char msg[160];
	abyssal_engine_config config;
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	config_with_shaders(&config, shaders, count);

	snprintf(msg, sizeof(msg), "state size 0 for %s", what);
	CHECK(0 == state_query(&config).size, msg);

	abyssal_engine* engine = (abyssal_engine*)1;
	snprintf(msg, sizeof(msg), "create %s for %s", abyssal_engine_status_string(expected), what);
	CHECK(expected == abyssal_engine_create(&host, &config, &engine), msg);
	snprintf(msg, sizeof(msg), "out NULL after %s", what);
	CHECK(NULL == engine, msg);
}

/** create copies descriptions, words and entry points into the central state (white box: core/engine_core.h). */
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

	state_req req = state_query(&config);
	abyssal_engine* engine = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &engine) && NULL != engine,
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
		CHECK(inside_block(copy->shaders, 2 * sizeof(abyssal_engine_shader_desc), engine, engine->state_size),
		      "copied description array inside the central state");
		if(2 == copy->shader_count && inside_block(copy->shaders, 2 * sizeof(abyssal_engine_shader_desc), engine, engine->state_size))
		{
			CHECK(ABYSSAL_SHADER_STAGE_FRAGMENT == copy->shaders[0].stage
			      && ABYSSAL_SHADER_STAGE_VERTEX == copy->shaders[1].stage, "copy keeps stages and order");
			CHECK(frag_size == copy->shaders[0].size_bytes && vert_size == copy->shaders[1].size_bytes,
			      "copy keeps sizes");
			CHECK(inside_block(copy->shaders[0].code, frag_size, engine, engine->state_size)
			      && inside_block(copy->shaders[1].code, vert_size, engine, engine->state_size), "copied words inside the central state");
			CHECK(inside_block(copy->shaders[0].code, frag_size, engine, engine->state_size)
			      && inside_block(copy->shaders[1].code, vert_size, engine, engine->state_size)
			      && 0 == memcmp(copy->shaders[0].code, frag_saved, frag_size)
			      && 0 == memcmp(copy->shaders[1].code, vert_saved, vert_size),
			      "copied words intact after the source was overwritten");
			CHECK(inside_block(copy->shaders[0].entry_point, sizeof("fs_main"), engine, engine->state_size)
			      && inside_block(copy->shaders[1].entry_point, sizeof("vs_main"), engine, engine->state_size),
			      "copied entry points inside the central state");
			CHECK(0 == strcmp("fs_main", copy->shaders[0].entry_point) && 0 == strcmp("vs_main", copy->shaders[1].entry_point),
			      "copied entry points intact after the source was overwritten");
		}
	}
	abyssal_engine_frame_stats stats;
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 1000, NULL, 0, &stats), "frame after sources overwritten");
	abyssal_engine_destroy(engine);
	printf("  ok shader copy (descriptions, words, entry points in the central state, %zu bytes)\n", req.size);
}

static void test_shader_descriptions(int* failures)
{
	/* a) the central state grows by the array, the words and the entry points; alignment unchanged */
	abyssal_engine_config none;
	abyssal_engine_config_init(&none);
	CHECK(NULL == none.graphics_pipeline.shaders && 0 == none.graphics_pipeline.shader_count, "config_init: no shaders");
	state_req req_none = state_query(&none);
	abyssal_engine_shader_desc pair[2];
	valid_pair(pair);
	abyssal_engine_config valid;
	config_with_shaders(&valid, pair, 2);
	state_req req_valid = state_query(&valid);
	CHECK(req_valid.size >= req_none.size + 2 * (sizeof(abyssal_engine_shader_desc) + sizeof(k_spv) + sizeof("main")),
	      "state size with shaders grows by descriptions + words + entry points");
	CHECK(req_valid.alignment == req_none.alignment, "state size alignment unchanged by shaders");
	uint32_t long_words[24];
	const shader_test_entry long_ep = { SHADER_TEST_MODEL_VERTEX, "a_much_longer_entry_point_name" };
	size_t long_size = shader_test_module(long_words, 24, &long_ep, 1);
	abyssal_engine_shader_desc long_entry[2];
	valid_pair(long_entry);
	long_entry[0] = shader_desc(ABYSSAL_SHADER_STAGE_VERTEX, long_words, long_size, long_ep.name);
	config_with_shaders(&valid, long_entry, 2);
	CHECK(0 != long_size && state_query(&valid).size > req_valid.size,
	      "state size follows the module size and the entry point length");

	/* b) copy into the central state */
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
	abyssal_engine* engine = (abyssal_engine*)1;
	CHECK(GRAPHICS_SHADER_EXCEPTION == abyssal_engine_create(&surface_host, &no_shaders, &engine),
	      "no shaders with vk_create_surface -> GRAPHICS_SHADER_EXCEPTION");
	CHECK(NULL == engine, "out NULL after no-shader surface refusal");
	config_with_shaders(&valid, pair, 2);
	engine = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&surface_host, &valid, &engine) && NULL != engine,
	      "valid shaders with vk_create_surface -> success");
	CHECK(0 == sctx.surface_calls, "vk_create_surface not called by create");
	abyssal_engine_destroy(engine);

	/* e) status strings of the shader codes are distinct */
	const char* shader_str = abyssal_engine_status_string(GRAPHICS_SHADER_EXCEPTION);
	const char* stage_str = abyssal_engine_status_string(GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION);
	CHECK(NULL != shader_str && '\0' != shader_str[0], "GRAPHICS_SHADER_EXCEPTION string non-empty");
	CHECK(NULL != shader_str && 0 != strcmp(shader_str, abyssal_engine_status_string(INVALID_PARAMETER_EXCEPTION)),
	      "GRAPHICS_SHADER_EXCEPTION string differs from INVALID_PARAMETER_EXCEPTION");
	CHECK(NULL != stage_str && 0 != strcmp(stage_str, "Unknown error code") && 0 != strcmp(stage_str, shader_str),
	      "GRAPHICS_SHADER_STAGE_UNSUPPORTED_EXCEPTION string known and distinct");

	printf("  ok shader descriptions (state %zu -> %zu, validation, copy, no-shader rule)\n",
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

/** An invalid layout (valid shaders): state size 0 and create returns expected. */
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

	snprintf(msg, sizeof(msg), "state size 0 for %s", what);
	CHECK(0 == state_query(&config).size, msg);

	abyssal_engine* engine = (abyssal_engine*)1;
	snprintf(msg, sizeof(msg), "create %s for %s", abyssal_engine_status_string(expected), what);
	CHECK(expected == abyssal_engine_create(&host, &config, &engine), msg);
	snprintf(msg, sizeof(msg), "out NULL after %s", what);
	CHECK(NULL == engine, msg);
}

/** create copies the ranges, the set layouts and their bindings into the central state (white box). */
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

	abyssal_engine* engine = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &engine) && NULL != engine,
	      "create with push range + one set layout");

	/* The host frees / reuses its arrays right after create */
	memset(&f, 0xEE, sizeof(f));

	if(NULL != engine)
	{
		const abyssal_engine_pipeline_layout_desc* copy = &(engine->config.graphics_pipeline.layout);
		CHECK(1 == copy->push_constant_range_count && 1 == copy->set_layout_count, "copy keeps the counts");
		CHECK(inside_block(copy->push_constant_ranges, sizeof(saved.ranges), engine, engine->state_size)
		      && 0 == memcmp(copy->push_constant_ranges, saved.ranges, sizeof(saved.ranges)),
		      "copied push constant ranges inside the central state and intact");
		CHECK(inside_block(copy->set_layouts, sizeof(saved.sets), engine, engine->state_size), "copied set layouts inside the central state");
		if(inside_block(copy->set_layouts, sizeof(saved.sets), engine, engine->state_size))
		{
			CHECK(2 == copy->set_layouts[0].binding_count, "copy keeps the binding count");
			CHECK(inside_block(copy->set_layouts[0].bindings, sizeof(saved.bindings), engine, engine->state_size)
			      && 0 == memcmp(copy->set_layouts[0].bindings, saved.bindings, sizeof(saved.bindings)),
			      "copied bindings inside the central state and intact");
		}
	}
	abyssal_engine_frame_stats stats;
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 1000, NULL, 0, &stats), "frame after layout sources overwritten");
	abyssal_engine_destroy(engine);
}

static void test_pipeline_layout(int* failures)
{
	/* a) the central state grows by the ranges, the set layouts and the bindings */
	layout_fixture f;
	abyssal_engine_shader_desc pair[2];
	abyssal_engine_config config;
	valid_pair(pair);
	config_with_shaders(&config, pair, 2);
	state_req req_empty = state_query(&config);
	layout_fixture_init(&f);
	config.graphics_pipeline.layout = f.layout;
	state_req req_layout = state_query(&config);
	CHECK(0 != req_empty.size && req_layout.size >= req_empty.size + sizeof(f.ranges) + sizeof(f.sets) + sizeof(f.bindings),
	      "state size with a layout grows by ranges + set layouts + bindings");
	CHECK(req_layout.alignment == req_empty.alignment, "state size alignment unchanged by the layout");
	f.sets[0].binding_count = 0;
	f.sets[0].bindings = NULL;
	config.graphics_pipeline.layout = f.layout;
	CHECK(state_query(&config).size < req_layout.size, "state size follows the binding count (empty set accepted)");

	/* b) copy into the central state */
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
	abyssal_engine* engine = NULL;
	CHECK(GRAPHICS_SHADER_EXCEPTION == abyssal_engine_create(&host, &both_bad, &engine),
	      "invalid shaders + invalid layout -> GRAPHICS_SHADER_EXCEPTION first");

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

	printf("  ok pipeline layout (state %zu -> %zu, validation, copy, status order)\n",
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

/** An invalid vertex input (valid shaders, empty layout): state size 0 and create returns expected. */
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

	snprintf(msg, sizeof(msg), "state size 0 for %s", what);
	CHECK(0 == state_query(&config).size, msg);

	abyssal_engine* engine = (abyssal_engine*)1;
	snprintf(msg, sizeof(msg), "create %s for %s", abyssal_engine_status_string(expected), what);
	CHECK(expected == abyssal_engine_create(&host, &config, &engine), msg);
	snprintf(msg, sizeof(msg), "out NULL after %s", what);
	CHECK(NULL == engine, msg);
}

/** create copies the bindings and the attributes into the central state (white box). */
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

	abyssal_engine* engine = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &engine) && NULL != engine,
	      "create with two vertex bindings + four attributes");

	/* The host frees / reuses its arrays right after create */
	memset(&f, 0xEE, sizeof(f));

	if(NULL != engine)
	{
		const abyssal_engine_vertex_input_desc* copy = &(engine->config.graphics_pipeline.vertex_input);
		CHECK(2 == copy->binding_count && 4 == copy->attribute_count, "copy keeps the vertex input counts");
		CHECK(inside_block(copy->bindings, sizeof(saved.bindings), engine, engine->state_size)
		      && 0 == memcmp(copy->bindings, saved.bindings, sizeof(saved.bindings)),
		      "copied vertex bindings inside the central state and intact");
		CHECK(inside_block(copy->attributes, sizeof(saved.attributes), engine, engine->state_size)
		      && 0 == memcmp(copy->attributes, saved.attributes, sizeof(saved.attributes)),
		      "copied vertex attributes inside the central state and intact");
	}
	abyssal_engine_frame_stats stats;
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 1000, NULL, 0, &stats), "frame after vertex input sources overwritten");
	abyssal_engine_destroy(engine);
}

static void test_vertex_input(int* failures)
{
	/* a) the central state grows by the bindings and the attributes; empty = today's size */
	vertex_input_fixture f;
	abyssal_engine_shader_desc pair[2];
	abyssal_engine_config config;
	valid_pair(pair);
	config_with_shaders(&config, pair, 2);
	state_req req_empty = state_query(&config);
	vertex_input_fixture_init(&f);
	config.graphics_pipeline.vertex_input = f.vertex_input;
	state_req req_input = state_query(&config);
	// The total is rounded up to the alignment: the old tail padding may absorb up to alignment - 1 bytes
	// Le total est arrondi à l'alignement : l'ancien remplissage final peut absorber jusqu'à alignment - 1 octets
	CHECK(0 != req_empty.size && req_input.size + (req_empty.alignment - 1u) >= req_empty.size + sizeof(f.bindings) + sizeof(f.attributes),
	      "state size with a vertex input grows by bindings + attributes");
	CHECK(req_input.alignment == req_empty.alignment, "state size alignment unchanged by the vertex input");
	f.vertex_input.attribute_count = 0;
	f.vertex_input.attributes = NULL;
	config.graphics_pipeline.vertex_input = f.vertex_input;
	size_t req_bindings_only = state_query(&config).size;
	CHECK(req_bindings_only < req_input.size && req_bindings_only > req_empty.size,
	      "state size follows the attribute count (bindings without attributes accepted)");

	/* b) copy into the central state */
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
	abyssal_engine* engine = NULL;
	CHECK(GRAPHICS_PIPELINE_LAYOUT_EXCEPTION == abyssal_engine_create(&host, &both_bad, &engine),
	      "invalid layout + invalid vertex input -> GRAPHICS_PIPELINE_LAYOUT_EXCEPTION first");

	/* e) new codes: known strings, appended after every older code */
	const char* input_str = abyssal_engine_status_string(GRAPHICS_VERTEX_INPUT_EXCEPTION);
	const char* limit_str = abyssal_engine_status_string(GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION);
	CHECK(0 != strcmp(input_str, "Unknown error code") && 0 != strcmp(limit_str, "Unknown error code")
	      && 0 != strcmp(input_str, limit_str), "vertex input status strings known and distinct");
	CHECK(GRAPHICS_VERTEX_INPUT_EXCEPTION == GRAPHICS_PIPELINE_LAYOUT_LIMIT_EXCEPTION + 1
	      && GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION == GRAPHICS_VERTEX_INPUT_EXCEPTION + 1,
	      "vertex input codes appended after the pipeline layout codes");

	printf("  ok vertex input (state %zu -> %zu, validation, copy, status order)\n",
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

/** Invalid / unsupported pipeline states (valid shaders, empty layout and vertex input): state size 0 and create returns expected. */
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

	snprintf(msg, sizeof(msg), "state size 0 for %s", what);
	CHECK(0 == state_query(&config).size, msg);

	abyssal_engine* engine = (abyssal_engine*)1;
	snprintf(msg, sizeof(msg), "create %s for %s", abyssal_engine_status_string(expected), what);
	CHECK(expected == abyssal_engine_create(&host, &config, &engine), msg);
	snprintf(msg, sizeof(msg), "out NULL after %s", what);
	CHECK(NULL == engine, msg);
}

/** create copies the states and the blend array into the central state (white box). */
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

	abyssal_engine* engine = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &engine) && NULL != engine,
	      "create with explicit pipeline states");

	/* The host frees / reuses its array right after create */
	memset(&f, 0xEE, sizeof(f));

	if(NULL != engine)
	{
		const abyssal_engine_pipeline_state_desc* copy = &(engine->config.graphics_pipeline.state);
		CHECK(ABYSSAL_PRIMITIVE_TOPOLOGY_LINE_STRIP == copy->topology && ABYSSAL_CULL_MODE_NONE == copy->rasterization.cull_mode
		      && ABYSSAL_FRONT_FACE_COUNTER_CLOCKWISE == copy->rasterization.front_face, "copy keeps the scalar states");
		CHECK(1 == copy->color_blend_attachment_count
		      && inside_block(copy->color_blend_attachments, sizeof(saved.blend), engine, engine->state_size)
		      && 0 == memcmp(copy->color_blend_attachments, saved.blend, sizeof(saved.blend)),
		      "copied blend state inside the central state and intact");
	}
	abyssal_engine_frame_stats stats;
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 1000, NULL, 0, &stats), "frame after pipeline state sources overwritten");
	abyssal_engine_destroy(engine);
}

static void test_pipeline_state(int* failures)
{
	/* a) the central state grows by the blend array only; zero states = today's size */
	state_fixture f;
	abyssal_engine_shader_desc pair[2];
	abyssal_engine_config config;
	valid_pair(pair);
	config_with_shaders(&config, pair, 2);
	state_req req_default = state_query(&config);
	state_fixture_init(&f);
	f.state.color_blend_attachment_count = 0;
	f.state.color_blend_attachments = NULL;
	config.graphics_pipeline.state = f.state;
	CHECK(state_query(&config).size == req_default.size, "state size: scalar states need no extra memory");
	state_fixture_init(&f);
	config.graphics_pipeline.state = f.state;
	state_req req_blend = state_query(&config);
	// The total is rounded up to the alignment: the old tail padding may absorb up to alignment - 1 bytes
	// Le total est arrondi à l'alignement : l'ancien remplissage final peut absorber jusqu'à alignment - 1 octets
	CHECK(0 != req_default.size && req_blend.size + (req_default.alignment - 1u) >= req_default.size + sizeof(f.blend),
	      "state size with a blend state grows by the blend array");

	/* b) copy into the central state */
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
	abyssal_engine* engine = NULL;
	CHECK(GRAPHICS_VERTEX_INPUT_EXCEPTION == abyssal_engine_create(&host, &both_bad, &engine),
	      "invalid vertex input + unsupported state -> GRAPHICS_VERTEX_INPUT_EXCEPTION first");

	/* e) new codes: known strings, appended after every older code */
	const char* state_str = abyssal_engine_status_string(GRAPHICS_PIPELINE_STATE_EXCEPTION);
	const char* unsupported_str = abyssal_engine_status_string(GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION);
	CHECK(0 != strcmp(state_str, "Unknown error code") && 0 != strcmp(unsupported_str, "Unknown error code")
	      && 0 != strcmp(state_str, unsupported_str), "pipeline state status strings known and distinct");
	CHECK(GRAPHICS_PIPELINE_STATE_EXCEPTION == GRAPHICS_VERTEX_INPUT_LIMIT_EXCEPTION + 1
	      && GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION == GRAPHICS_PIPELINE_STATE_EXCEPTION + 1,
	      "pipeline state codes appended after the vertex input codes");

	printf("  ok pipeline states (state %zu -> %zu, validation, copy, status order)\n",
	       req_default.size, req_blend.size);
}

/* ------------------------------------------------------------------ */
/* Graphics pipelines (API v8): attachments, capacities, create/destroy */
/* ------------------------------------------------------------------ */

/** create with an invalid config.graphics_pipeline: state size 0 and create returns expected. */
static void expect_pipeline_rejected(const char* what, const abyssal_engine_config* config,
                                     abyssal_engine_status expected, int* failures)
{
	char msg[160];
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	snprintf(msg, sizeof(msg), "state size 0 for %s", what);
	CHECK(0 == state_query(config).size, msg);
	abyssal_engine* engine = (abyssal_engine*)1;
	snprintf(msg, sizeof(msg), "create -> %s for %s", abyssal_engine_status_string(expected), what);
	CHECK(expected == abyssal_engine_create(&host, config, &engine), msg);
	snprintf(msg, sizeof(msg), "out NULL after %s", what);
	CHECK(NULL == engine, msg);
}

static void test_pipeline_attachments(int* failures)
{
	abyssal_engine_shader_desc pair[2];
	abyssal_engine_config config;
	abyssal_engine_color_format formats[2] = { ABYSSAL_COLOR_FORMAT_SWAPCHAIN, ABYSSAL_COLOR_FORMAT_SWAPCHAIN };
	valid_pair(pair);

	/* a) config_init: no run-time pipeline, default attachments */
	abyssal_engine_config_init(&config);
	CHECK(NULL == config.graphics_pipeline.attachments.color_formats && 0 == config.graphics_pipeline.attachments.color_attachment_count,
	      "config_init: one swapchain colour attachment (all zero)");
	CHECK(0 == (int)ABYSSAL_COLOR_FORMAT_SWAPCHAIN, "SWAPCHAIN is the zero format");

	/* b) explicit single swapchain attachment = default, copied into the central state */
	config_with_shaders(&config, pair, 2);
	size_t default_size = state_query(&config).size;
	config.graphics_pipeline.attachments.color_formats = formats;
	config.graphics_pipeline.attachments.color_attachment_count = 1;
	size_t explicit_size = state_query(&config).size;
	CHECK(explicit_size >= default_size && explicit_size > 0, "explicit swapchain attachment accepted (format array copied)");
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	abyssal_engine* engine = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &engine), "create with an explicit swapchain attachment");
	if(NULL != engine)
	{
		const abyssal_engine_pipeline_attachments_desc* copy = &(engine->config.graphics_pipeline.attachments);
		CHECK(1 == copy->color_attachment_count && inside_block(copy->color_formats, sizeof(formats[0]), engine, engine->state_size)
		      && ABYSSAL_COLOR_FORMAT_SWAPCHAIN == copy->color_formats[0], "attachment formats copied into the central state");
		abyssal_engine_destroy(engine);
	}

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

	/* e) codes: known strings, appended after the pipeline state codes; CAPACITY kept (no longer returned)
	   so the later values do not move; VULKAN_VERSION (API v9) appended last */
	CHECK(GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION == GRAPHICS_PIPELINE_STATE_UNSUPPORTED_EXCEPTION + 1
	      && GRAPHICS_PIPELINE_CAPACITY_EXCEPTION == GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION + 1
	      && GRAPHICS_PIPELINE_HANDLE_EXCEPTION == GRAPHICS_PIPELINE_CAPACITY_EXCEPTION + 1
	      && GRAPHICS_VULKAN_VERSION_EXCEPTION == GRAPHICS_PIPELINE_HANDLE_EXCEPTION + 1, "pipeline codes appended in order");
	CHECK(0 != strcmp("Unknown error code", abyssal_engine_status_string(GRAPHICS_PIPELINE_ATTACHMENT_EXCEPTION))
	      && 0 != strcmp("Unknown error code", abyssal_engine_status_string(GRAPHICS_PIPELINE_CAPACITY_EXCEPTION))
	      && 0 != strcmp("Unknown error code", abyssal_engine_status_string(GRAPHICS_PIPELINE_HANDLE_EXCEPTION)),
	      "pipeline status strings known");
	CHECK(0 == strcmp("Vulkan 1.1 is required: the Vulkan loader or every graphics device is older",
	                  abyssal_engine_status_string(GRAPHICS_VULKAN_VERSION_EXCEPTION)), "Vulkan version status string");
	printf("  ok pipeline attachments, validation order, status codes\n");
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

	const size_t complex_size = graphics_pipeline_desc_copy_size(&complex_desc);
	abyssal_engine_graphics_pipeline_desc no_shaders = desc;
	no_shaders.shaders = NULL;
	no_shaders.shader_count = 0;
	abyssal_engine_graphics_pipeline_desc bad = desc;
	bad.state.topology = ABYSSAL_PRIMITIVE_TOPOLOGY_COUNT;
	abyssal_engine_push_constant_range range = { ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_VERTEX), 0, 8 };
	abyssal_engine_graphics_pipeline_desc layout_only = desc;
	layout_only.layout.push_constant_ranges = &range;
	layout_only.layout.push_constant_range_count = 1;
	layout_only.shaders = NULL;
	layout_only.shader_count = 0;

	/* a) headless engine on a counting allocator, with a log counting the leak reports */
	log_counter logs = { 0 };
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	host.user = &logs;
	host.log = count_log;
	abyssal_engine_config config;
	abyssal_engine_config_init(&config);
	api_allocator allocator;
	use_counting_allocator(&config, &allocator);
	abyssal_engine* engine = NULL;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &engine) && NULL != engine, "headless create (no pipeline memory reserved)");
	if(NULL == engine)
		return;
	CHECK(1u == allocator.calls, "create allocates the central state only: no pipeline slot before the first pipeline");

	/* b) refusals: nothing allocated, out zeroed */
	abyssal_engine_graphics_pipeline h1 = { 0xDEADu }, h2 = { 0 }, h3 = { 0 };
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_create_graphics_pipeline(NULL, &complex_desc, &h1) && 0 == h1.id, "create pipeline NULL engine (out zeroed)");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_create_graphics_pipeline(engine, NULL, &h1), "create pipeline NULL desc");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_create_graphics_pipeline(engine, &complex_desc, NULL), "create pipeline NULL out");
	h1.id = 0xDEADu;
	CHECK(GRAPHICS_PIPELINE_STATE_EXCEPTION == abyssal_engine_create_graphics_pipeline(engine, &bad, &h1) && 0 == h1.id, "create pipeline invalid state");
	CHECK(GRAPHICS_SHADER_EXCEPTION == abyssal_engine_create_graphics_pipeline(engine, &no_shaders, &h1), "create pipeline without shaders");
	CHECK(GRAPHICS_SHADER_EXCEPTION == abyssal_engine_create_graphics_pipeline(engine, &layout_only, &h1), "create pipeline with a layout but no shaders");
	CHECK(1u == allocator.calls, "refused descriptions allocate nothing (validated first)");

	/* c) first pipeline: one block of slots + its directory + the exact-size copy; copy independent of the host buffers */
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(engine, &complex_desc, &h1) && 0 != h1.id, "create complex pipeline 1");
	CHECK(4u == allocator.calls && complex_size == allocator.last_size, "first pipeline: block of slots + directory + copy of the exact size");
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

	uint32_t index = 0xFFFFu;
	CHECK(1 == pipeline_store_find(&(engine->pipelines), h1, &index) && 0u == index, "handle 1 resolves to slot 0");
	const pipeline_entry* slot = pipeline_store_entry(&(engine->pipelines), 0u);
	const void* copy = slot->copy;
	const size_t copy_size = slot->copy_size;
	CHECK(complex_size == copy_size && NULL != copy && 2 == slot->desc.shader_count
	      && inside_block(slot->desc.shaders, 2 * sizeof(abyssal_engine_shader_desc), copy, copy_size)
	      && slot->desc.shaders != host_pair
	      && inside_block(slot->desc.shaders[0].code, sizeof(k_spv), copy, copy_size)
	      && 0 == memcmp(slot->desc.shaders[0].code, k_spv, sizeof(k_spv))
	      && 0 == strcmp("main", slot->desc.shaders[1].entry_point)

	      && inside_block(slot->desc.layout.push_constant_ranges, sizeof(pcr), copy, copy_size)
	      && 1 == slot->desc.layout.push_constant_range_count
	      && slot->desc.layout.push_constant_ranges[0].size == 16u

	      && inside_block(slot->desc.layout.set_layouts, sizeof(set_layout), copy, copy_size)
	      && 1 == slot->desc.layout.set_layout_count

	      && inside_block(slot->desc.layout.set_layouts[0].bindings, sizeof(binding), copy, copy_size)
	      && 1 == slot->desc.layout.set_layouts[0].binding_count
	      && slot->desc.layout.set_layouts[0].bindings[0].count == 1u
	      && slot->desc.layout.set_layouts[0].bindings[0].type == ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER

	      && inside_block(slot->desc.vertex_input.bindings, sizeof(vb), copy, copy_size)
	      && 1 == slot->desc.vertex_input.binding_count
	      && slot->desc.vertex_input.bindings[0].stride == 16u

	      && inside_block(slot->desc.vertex_input.attributes, sizeof(attr), copy, copy_size)
	      && 1 == slot->desc.vertex_input.attribute_count
	      && slot->desc.vertex_input.attributes[0].format == ABYSSAL_VERTEX_FORMAT_FLOAT32X4

	      && inside_block(slot->desc.state.color_blend_attachments, sizeof(blend), copy, copy_size)
	      && 1 == slot->desc.state.color_blend_attachment_count
	      && slot->desc.state.color_blend_attachments[0].color_write_mask == ABYSSAL_COLOR_WRITE_ALL

	      && inside_block(slot->desc.attachments.color_formats, sizeof(fmt), copy, copy_size)
	      && 1 == slot->desc.attachments.color_attachment_count
	      && slot->desc.attachments.color_formats[0] == ABYSSAL_COLOR_FORMAT_SWAPCHAIN,
	      "complex pipeline copied into its own exact-size allocation, independent of the host buffers");

	/* d) 64-bit handles: generation << 32 | slot; destroy, stale handles, FIFO reuse (host arrays restored) */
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

	CHECK((1ull << 32) == h1.id, "handle 1 = generation 1, slot 0");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(engine, &complex_desc, &h2) && ((1ull << 32) | 1u) == h2.id,
	      "handle 2 = generation 1, slot 1");
	abyssal_engine_graphics_pipeline zero = { 0 }, other_generation = { h1.id + (1ull << 32) }, out_of_range = { (1ull << 32) | 1000u },
	                                 no_generation = { 1u };
	CHECK(GRAPHICS_PIPELINE_HANDLE_EXCEPTION == abyssal_engine_destroy_graphics_pipeline(engine, zero), "destroy handle 0");
	CHECK(GRAPHICS_PIPELINE_HANDLE_EXCEPTION == abyssal_engine_destroy_graphics_pipeline(engine, other_generation), "destroy another generation of slot 0");
	CHECK(GRAPHICS_PIPELINE_HANDLE_EXCEPTION == abyssal_engine_destroy_graphics_pipeline(engine, out_of_range), "destroy slot out of range");
	CHECK(GRAPHICS_PIPELINE_HANDLE_EXCEPTION == abyssal_engine_destroy_graphics_pipeline(engine, no_generation), "destroy generation 0");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_destroy_graphics_pipeline(NULL, h1), "destroy pipeline NULL engine");
	const unsigned calls_before_destroy = allocator.calls;
	const size_t bytes_before_destroy = allocator.live_bytes;
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(engine, h1), "destroy pipeline 1");
	CHECK(calls_before_destroy == allocator.calls && bytes_before_destroy - complex_size == allocator.live_bytes,
	      "destroy releases the copy and allocates nothing");
	CHECK(NULL == pipeline_store_entry(&(engine->pipelines), 0u)->copy, "destroyed entry cleared");
	CHECK(GRAPHICS_PIPELINE_HANDLE_EXCEPTION == abyssal_engine_destroy_graphics_pipeline(engine, h1), "destroy pipeline 1 twice");
	/* FIFO free list: the never-used slots of the block come before the released slot 0 */
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(engine, &complex_desc, &h3) && ((1ull << 32) | 2u) == h3.id,
	      "next pipeline takes the next never-used slot (2), not the released one");
	CHECK(GRAPHICS_PIPELINE_HANDLE_EXCEPTION == abyssal_engine_destroy_graphics_pipeline(engine, h1), "stale handle refused after reuse");

	/* e) no count limit: 150 more pipelines span several blocks of slots, every handle distinct and resolvable;
	   slot 0 comes back (generation 2) once the never-used slots of the first block are taken */
	enum { MORE = 150 };
	abyssal_engine_graphics_pipeline more[MORE];
	int all_created = 1, all_distinct = 1, all_found = 1, slot0_reused = 0;
	int k = 0, j = 0;
	for(k = 0; k < MORE; k++)
	{
		more[k].id = 0;
		if(RETURN_SUCCESS != abyssal_engine_create_graphics_pipeline(engine, &complex_desc, &(more[k])))
			all_created = 0;
		if((2ull << 32) == more[k].id)
			slot0_reused = 1;
		else if(1u != (uint32_t)(more[k].id >> 32))
			all_distinct = 0;
	}
	for(k = 0; k < MORE; k++)
	{
		uint32_t found = 0xFFFFFFFFu;
		if(!pipeline_store_find(&(engine->pipelines), more[k], &found) || (uint32_t)more[k].id != found)
			all_found = 0;
		if(more[k].id == h2.id || more[k].id == h3.id)
			all_distinct = 0;
		for(j = 0; j < k; j++)
		{
			if(more[j].id == more[k].id)
				all_distinct = 0;
		}
	}
	CHECK(all_created, "150 more pipelines created (no fixed capacity)");
	CHECK(all_distinct, "150 distinct handles, generation 1 except the reused slot 0");
	CHECK(slot0_reused, "released slot 0 reused with generation 2 after the never-used slots");
	CHECK(all_found, "every handle resolves to its slot");
	CHECK(152u == engine->pipelines.pool.live_count && engine->pipelines.pool.chunk_count >= 3u, "152 live pipelines over several blocks");
	CHECK(complex_size == pipeline_store_entry(&(engine->pipelines), 0u)->copy_size && copy != NULL,
	      "first blocks never moved: slot 0 still readable");

	/* f) frames keep working; destroy with live pipelines: each destroyed and reported, every byte released */
	abyssal_engine_frame_stats stats;
	const unsigned calls_before_frames = allocator.calls;
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 1000000ull, NULL, 0, &stats), "headless frame with run-time pipelines alive");
	CHECK(calls_before_frames == allocator.calls, "frames allocate nothing");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(engine, h2), "destroy pipeline 2 before the engine");
	const int warnings_before = logs.warnings;
	abyssal_engine_destroy(engine);
	CHECK(warnings_before + 1 + MORE == logs.warnings, "one WARNING per pipeline still alive at destroy (151)");
	CHECK(0u == allocator.live_blocks && 0u == allocator.live_bytes, "destroy releases copies, blocks, directory and state: balance 0");

	printf("  ok graphics pipeline create/destroy (copy %zu bytes, 152 pipelines, leaks reported, balance 0)\n", complex_size);
}

/** Allocation failure at each allocation of a pipeline creation: status, out zeroed, nothing kept, next create works. */
static void test_graphics_pipeline_allocation_failures(int* failures)
{
	abyssal_engine_shader_desc pair[2];
	valid_pair(pair);
	abyssal_engine_graphics_pipeline_desc desc;
	memset(&desc, 0, sizeof(desc));
	desc.shaders = pair;
	desc.shader_count = 2;
	abyssal_engine_host host;
	memset(&host, 0, sizeof(host));
	abyssal_engine_config config;
	api_allocator allocator;
	unsigned n = 0;
	int all_status = 1, all_zero = 1, all_unchanged = 1, all_recovered = 1, all_balanced = 1;

	/* The first pipeline makes 3 allocations: block of slots, directory, copy */
	for(n = 1; n <= 3u; n++)
	{
		abyssal_engine_config_init(&config);
		use_counting_allocator(&config, &allocator);
		abyssal_engine* engine = NULL;
		if(RETURN_SUCCESS != abyssal_engine_create(&host, &config, &engine) || NULL == engine)
		{
			all_status = 0;
			continue;
		}
		allocator.fail_at = allocator.calls + n;
		abyssal_engine_graphics_pipeline handle = { 0xDEADu };
		if(MEMORY_ALLOCATION_EXCEPTION != abyssal_engine_create_graphics_pipeline(engine, &desc, &handle))
			all_status = 0;
		if(0u != handle.id)
			all_zero = 0;
		if(0u != engine->pipelines.pool.live_count
		   || 1u != engine->memory.accounting.category[MEMORY_CATEGORY_HOST].failures
		   || 0u != engine->memory.accounting.category[MEMORY_CATEGORY_HOST].pending)
			all_unchanged = 0;
		/* Rolled back slots keep their generation: the next handle is generation 1 */
		if(RETURN_SUCCESS != abyssal_engine_create_graphics_pipeline(engine, &desc, &handle) || 1u != (uint32_t)(handle.id >> 32))
			all_recovered = 0;
		(void)abyssal_engine_destroy_graphics_pipeline(engine, handle);
		abyssal_engine_destroy(engine);
		if(0u != allocator.live_blocks || 0u != allocator.live_bytes)
			all_balanced = 0;
	}
	CHECK(all_status, "allocation failure at each of the 3 allocations -> MEMORY_ALLOCATION_EXCEPTION");
	CHECK(all_zero, "out zeroed on failure");
	CHECK(all_unchanged, "no live pipeline, one failure counted, nothing pending");
	CHECK(all_recovered, "next create succeeds with a generation 1 handle");
	CHECK(all_balanced, "balance 0 after destroy for every failure point");
	printf("  ok graphics pipeline allocation failure at each allocation (rollback, balance 0)\n");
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
	test_state_size(failures);
	test_host_allocator(failures);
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
	test_graphics_pipeline_allocation_failures(failures);
	test_list_gpus_arguments(failures);
	if(0 != failure_count)
	{
		printf("%d failure(s)\n", failure_count);
		return 1;
	}
	printf("All API tests passed\n");
	return 0;
}
