/**
 * @file    018_test_resource_manager.c
 * @brief   Unit tests of the resource manager core (synchronous mode).
 *
 * @details Plain C, no window, no GPU, no thread. In-memory file system,
 *          counting allocator and fake loaders (all counters through user
 *          pointers). Covers: load one resource; same resource requested N
 *          times (one decode, refcount N, same handle); retain / release;
 *          unload after cache ttl (ttl-1 still loaded, ttl unloaded, one
 *          destroy); missing file; failed decode / finalize; placeholders
 *          (FAILED get, survive unload_unused and budget pressure,
 *          RES_NO_FALLBACK); invalid handles (zero, out of range, stale, NULL
 *          manager); double release; shutdown with live resources (each
 *          payload destroyed once, allocator balance zero, leak warnings);
 *          table full, unknown type, PROD undeclared, request by id, bounded
 *          update, cancelled request, budget eviction; dependencies (order,
 *          shared dependency, cycle, self cycle, depth limit, failed
 *          dependency degraded or failing the parent, manifest dependencies).
 *          Simultaneous requests from several threads are deferred with the
 *          worker threads (decision D2).
 *
 * @par Français
 *          Tests unitaires du cœur du gestionnaire de ressources (mode
 *          synchrone) : chargement, références, cache, erreurs,
 *          placeholders, handles invalides, arrêt avec fuites, dépendances.
 *          Les requêtes simultanées multi-threads sont reportées avec les
 *          threads (décision D2).
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <string.h>

#include "resources/manager/resource_manager.h"
#include "resource_test_helpers.h"

#define FAKE_TYPE ((resource_type)RES_USER_BASE)
#define FAKE_MAGIC 0xFA4Eu

/* ------------------------------------------------------------------ */
/* Fake loader                                                         */
/* ------------------------------------------------------------------ */

typedef struct fake_dep
{
	const char* parent;
	resource_type type;
	const char* child;
} fake_dep;

typedef struct fake_payload
{
	uint32_t magic;
	int is_placeholder;
	int is_cpu;
	char path[64];
} fake_payload;

typedef struct fake_loader_state
{
	uint32_t decode_calls;
	uint32_t finalize_calls;
	uint32_t destroy_calls;
	uint32_t destroy_cpu_calls;
	uint32_t placeholder_destroyed;
	uint32_t bad_destroys;
	int with_finalize;
	const char* fail_decode_path;
	const char* fail_finalize_path;
	const char* fail_decode_keep_cpu_path;     /**< decode sets *cpu_out then fails. */
	const char* fail_finalize_same_path;       /**< finalize sets *payload_out = cpu then fails. */
	const char* fail_finalize_payload_path;    /**< finalize builds a payload then fails. */
	AbyssalReturnCode finalize_add_dep_code;   /**< resource_loader_add_dependency result seen in finalize. */
	size_t cpu_bytes;
	size_t gpu_bytes;
	const fake_dep* deps;
	uint32_t dep_count;
	char order[512];  /**< "path;" appended when a payload is completed. */
	void* placeholder;
} fake_loader_state;

static fake_payload* fake_new(resource_loader_ctx* ctx, const char* path, int is_cpu, int is_placeholder)
{
	fake_payload* payload = (fake_payload*)resource_loader_alloc(ctx, sizeof(fake_payload));
	if(NULL == payload)
	{
		return NULL;
	}
	payload->magic = FAKE_MAGIC;
	payload->is_cpu = is_cpu;
	payload->is_placeholder = is_placeholder;
	snprintf(payload->path, sizeof(payload->path), "%s", path);
	return payload;
}

static void fake_order(fake_loader_state* state, const char* path)
{
	size_t used = strlen(state->order);
	snprintf(state->order + used, sizeof(state->order) - used, "%s;", path);
}

static AbyssalReturnCode fake_decode(void* user, resource_loader_ctx* ctx, const void* bytes, size_t size, void** cpu_out)
{
	fake_loader_state* state = (fake_loader_state*)user;
	const char* path = resource_loader_path(ctx);
	uint32_t i;
	(void)bytes;
	(void)size;
	state->decode_calls++;
	if(NULL != state->fail_decode_path && 0 == strcmp(path, state->fail_decode_path))
	{
		return RESOURCE_DECODE_EXCEPTION;
	}
	if(NULL != state->fail_decode_keep_cpu_path && 0 == strcmp(path, state->fail_decode_keep_cpu_path))
	{
		*cpu_out = fake_new(ctx, path, state->with_finalize, 0);
		return RESOURCE_DECODE_EXCEPTION;
	}
	for(i = 0; i < state->dep_count; i++)
	{
		if(0 == strcmp(state->deps[i].parent, path))
		{
			resource_loader_add_dependency(ctx, state->deps[i].type, state->deps[i].child);
		}
	}
	*cpu_out = fake_new(ctx, path, state->with_finalize, 0);
	if(NULL == *cpu_out)
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	resource_loader_set_memory(ctx, state->cpu_bytes, state->gpu_bytes);
	if(!state->with_finalize)
	{
		fake_order(state, path);
	}
	return RETURN_SUCCESS;
}

static AbyssalReturnCode fake_finalize(void* user, resource_loader_ctx* ctx, void* cpu, void** payload_out)
{
	fake_loader_state* state = (fake_loader_state*)user;
	const fake_payload* source = (const fake_payload*)cpu;
	state->finalize_calls++;
	state->finalize_add_dep_code = resource_loader_add_dependency(ctx, FAKE_TYPE, "late.fake");
	if(NULL != state->fail_finalize_path && 0 == strcmp(source->path, state->fail_finalize_path))
	{
		return GRAPHICS_INIT_EXCEPTION;
	}
	if(NULL != state->fail_finalize_same_path && 0 == strcmp(source->path, state->fail_finalize_same_path))
	{
		*payload_out = cpu;
		return GRAPHICS_INIT_EXCEPTION;
	}
	if(NULL != state->fail_finalize_payload_path && 0 == strcmp(source->path, state->fail_finalize_payload_path))
	{
		*payload_out = fake_new(ctx, source->path, 0, 0);
		return GRAPHICS_INIT_EXCEPTION;
	}
	*payload_out = fake_new(ctx, source->path, 0, 0);
	if(NULL == *payload_out)
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	fake_order(state, source->path);
	return RETURN_SUCCESS;
}

static void fake_destroy_cpu(void* user, resource_loader_ctx* ctx, void* cpu)
{
	fake_loader_state* state = (fake_loader_state*)user;
	fake_payload* payload = (fake_payload*)cpu;
	if(NULL == payload || FAKE_MAGIC != payload->magic || !payload->is_cpu)
	{
		state->bad_destroys++;
		return;
	}
	payload->magic = 0;
	state->destroy_cpu_calls++;
	resource_loader_free(ctx, payload);
}

static void fake_destroy(void* user, resource_loader_ctx* ctx, void* object)
{
	fake_loader_state* state = (fake_loader_state*)user;
	fake_payload* payload = (fake_payload*)object;
	if(NULL == payload || FAKE_MAGIC != payload->magic)
	{
		state->bad_destroys++;
		return;
	}
	payload->magic = 0;
	if(payload->is_placeholder)
	{
		state->placeholder_destroyed++;
	}
	else
	{
		state->destroy_calls++;
	}
	resource_loader_free(ctx, payload);
}

static AbyssalReturnCode fake_placeholder(void* user, resource_loader_ctx* ctx, void** payload_out)
{
	fake_loader_state* state = (fake_loader_state*)user;
	*payload_out = fake_new(ctx, "<placeholder>", 0, 1);
	state->placeholder = *payload_out;
	resource_loader_set_memory(ctx, sizeof(fake_payload), 0);
	return (NULL == *payload_out) ? MEMORY_ALLOCATION_EXCEPTION : RETURN_SUCCESS;
}

/* ------------------------------------------------------------------ */
/* Fixture                                                             */
/* ------------------------------------------------------------------ */

typedef struct rm_fixture
{
	test_alloc alloc;
	test_log log;
	mem_fs files;
	fake_loader_state fake;
	resource_manager_config config;
	resource_manager* rm;
} rm_fixture;

/** Counters zeroed, default config (DEV, ttl 1000 ns, 64 slots) and a few files. */
static void fixture_prepare(rm_fixture* f)
{
	memset(f, 0, sizeof(*f));
	test_alloc_init(&f->alloc);
	test_log_init(&f->log);
	mem_fs_init(&f->files);
	mem_fs_add_text(&f->files, "a.txt", "hello");
	mem_fs_add_text(&f->files, "b.bin", "\x01\x02\x03");
	mem_fs_add_text(&f->files, "x.fake", "x");
	mem_fs_add_text(&f->files, "y.fake", "y");
	mem_fs_add_text(&f->files, "z.fake", "z");
	mem_fs_add_text(&f->files, "p.fake", "p");
	mem_fs_add_text(&f->files, "q.fake", "q");
	mem_fs_add_text(&f->files, "c1.fake", "c1");
	mem_fs_add_text(&f->files, "c2.fake", "c2");
	mem_fs_add_text(&f->files, "s.fake", "s");
	resource_manager_config_init(&f->config);
	f->config.fs = mem_fs_vtable(&f->files);
	f->config.allocator = test_alloc_allocator(&f->alloc);
	f->config.log = test_log_sink;
	f->config.log_user = &f->log;
	f->config.max_resources = 64;
	f->config.cache_ttl_ns = 1000;
}

/** Register the portable text and data loaders (the library-backed ones are tested by 019). */
static int register_core_loaders(resource_manager* rm)
{
	resource_loader loader;
	resource_loader_text(&loader);
	if(RETURN_SUCCESS != resource_manager_register_loader(rm, &loader))
	{
		return 0;
	}
	resource_loader_data(&loader);
	return RETURN_SUCCESS == resource_manager_register_loader(rm, &loader);
}

/** Create the manager, register text/data and the fake loader (with placeholder). */
static int fixture_start(rm_fixture* f)
{
	resource_loader loader;
	if(RETURN_SUCCESS != resource_manager_init(&f->config, &f->rm))
	{
		return 0;
	}
	if(!register_core_loaders(f->rm))
	{
		return 0;
	}
	memset(&loader, 0, sizeof(loader));
	loader.type = FAKE_TYPE;
	loader.name = "fake";
	loader.user = &f->fake;
	loader.decode = fake_decode;
	loader.finalize = f->fake.with_finalize ? fake_finalize : NULL;
	loader.destroy_cpu = fake_destroy_cpu;
	loader.destroy = fake_destroy;
	loader.make_placeholder = fake_placeholder;
	return RETURN_SUCCESS == resource_manager_register_loader(f->rm, &loader);
}

/** Shutdown and check that every allocation and file buffer came back. */
static void fixture_close(rm_fixture* f, int* failures)
{
	resource_manager_shutdown(f->rm);
	f->rm = NULL;
	CHECK(0u == f->alloc.live, "allocator balance zero after shutdown");
	CHECK(0u == f->alloc.bad_frees, "no double free");
	CHECK(0u == f->files.outstanding, "every file buffer given back");
	CHECK(0u == f->fake.bad_destroys, "no destroy of a dead / foreign object");
	CHECK(1u == f->fake.placeholder_destroyed, "fake placeholder destroyed once");
}

/* ------------------------------------------------------------------ */
/* Tests                                                               */
/* ------------------------------------------------------------------ */

static void test_load_one(int* failures)
{
	rm_fixture f;
	resource_handle h;
	const resource_text* text;
	const resource_data* data;
	resource_stats stats;
	fixture_prepare(&f);
	CHECK(fixture_start(&f), "start");
	h = resource_request(f.rm, RES_TEXT, "a.txt", 0);
	CHECK(resource_handle_is_set(h), "request returns a handle");
	CHECK(RES_LOADING == resource_state_of(f.rm, h) && NULL == resource_get(f.rm, h), "LOADING before update, get NULL");
	resource_manager_update(f.rm, 0);
	CHECK(RES_LOADED == resource_state_of(f.rm, h) && resource_is_ready(f.rm, h), "LOADED after update");
	text = resource_get_text(f.rm, h);
	CHECK(NULL != text && 5u == text->length && 0 == strcmp(text->text, "hello"), "text payload content");
	CHECK(NULL == resource_get_data(f.rm, h), "typed getter refuses another type");
	CHECK(RES_TEXT == resource_type_of(f.rm, h) && 1u == resource_refcount(f.rm, h), "type and refcount 1");
	resource_manager_stats(f.rm, &stats);
	CHECK(1u == stats.loaded && 0u == stats.loading && 1u == stats.references && stats.cpu_bytes > 5u
		&& 1u == stats.loads_completed && 3u == stats.placeholders, "stats after one load (3 placeholders: text, data, fake)");
	h = resource_request(f.rm, RES_DATA, "b.bin", RES_SYNC);
	data = resource_get_data(f.rm, h);
	CHECK(NULL != data && 3u == data->size && 3u == data->bytes[2], "RES_SYNC data load completes in the request");
	fixture_close(&f, failures);
}

static void test_same_resource_many_times(int* failures)
{
	rm_fixture f;
	resource_handle first, again;
	uint32_t i;
	int same = 1;
	fixture_prepare(&f);
	CHECK(fixture_start(&f), "start");
	first = resource_request(f.rm, FAKE_TYPE, "x.fake", 0);
	for(i = 1; i < 5u; i++)
	{
		again = resource_request(f.rm, FAKE_TYPE, (2u == i) ? "./x.fake" : "x.fake", 0);
		same = same && resource_handle_equal(first, again);
	}
	CHECK(same, "five requests (one unnormalised) -> same handle while LOADING");
	resource_manager_update(f.rm, 0);
	again = resource_request(f.rm, FAKE_TYPE, "x.fake", RES_SYNC);
	CHECK(resource_handle_equal(first, again), "request when LOADED -> same handle");
	CHECK(1u == f.fake.decode_calls && 1u == f.files.reads, "decode and read called once");
	CHECK(6u == resource_refcount(f.rm, first), "refcount 6");
	CHECK(RES_LOADED == resource_state_of(f.rm, first), "LOADED");
	fixture_close(&f, failures);
}

static void test_retain_release(int* failures)
{
	rm_fixture f;
	resource_handle h;
	resource_stats stats;
	fixture_prepare(&f);
	CHECK(fixture_start(&f), "start");
	h = resource_request(f.rm, FAKE_TYPE, "x.fake", RES_SYNC);
	CHECK(RETURN_SUCCESS == resource_retain(f.rm, h) && RETURN_SUCCESS == resource_retain(f.rm, h), "retain x2");
	CHECK(3u == resource_refcount(f.rm, h), "refcount 3");
	CHECK(RETURN_SUCCESS == resource_release(f.rm, h) && 2u == resource_refcount(f.rm, h), "release -> 2");
	CHECK(RETURN_SUCCESS == resource_release(f.rm, h) && RETURN_SUCCESS == resource_release(f.rm, h), "release -> 0");
	resource_manager_stats(f.rm, &stats);
	CHECK(0u == stats.references && 1u == stats.unused && 1u == stats.loaded, "0 refs: cached, still LOADED");
	CHECK(RES_LOADED == resource_state_of(f.rm, h) && NULL != resource_get(f.rm, h), "cached entry usable through the handle");
	CHECK(RETURN_SUCCESS == resource_retain(f.rm, h), "retain from the cache");
	resource_manager_stats(f.rm, &stats);
	CHECK(0u == stats.unused && 1u == stats.references && 1u == f.fake.decode_calls, "retain leaves the cache, no reload");
	fixture_close(&f, failures);
}

static void test_cache_expiry(int* failures)
{
	rm_fixture f;
	resource_handle h, again;
	resource_stats stats;
	fixture_prepare(&f);
	CHECK(fixture_start(&f), "start");
	h = resource_request(f.rm, FAKE_TYPE, "x.fake", RES_SYNC);
	resource_manager_update(f.rm, 5000);
	CHECK(RETURN_SUCCESS == resource_release(f.rm, h), "release at t=5000");
	resource_manager_update(f.rm, 5000 + 1000 - 1);
	CHECK(RES_LOADED == resource_state_of(f.rm, h) && 0u == f.fake.destroy_calls, "ttl-1: still loaded");
	resource_manager_update(f.rm, 5000 + 1000);
	CHECK(RES_UNLOADED == resource_state_of(f.rm, h) && 1u == f.fake.destroy_calls, "ttl: unloaded, destroy called once");
	resource_manager_stats(f.rm, &stats);
	CHECK(0u == stats.loaded && 0u == stats.cpu_bytes && 1u == stats.unloads, "stats after expiry");
	resource_manager_update(f.rm, 9000);
	CHECK(1u == f.fake.destroy_calls, "no second destroy");
	again = resource_request(f.rm, FAKE_TYPE, "x.fake", RES_SYNC);
	CHECK(!resource_handle_equal(h, again) && 2u == f.fake.decode_calls, "request after unload reloads with a new handle");
	fixture_close(&f, failures);
}

static void test_missing_resource(int* failures)
{
	rm_fixture f;
	resource_handle h;
	AbyssalReturnInfo info;
	char detail[RES_ERROR_DETAIL_MAX];
	fixture_prepare(&f);
	CHECK(fixture_start(&f), "start");
	h = resource_request(f.rm, RES_TEXT, "missing/none.txt", RES_SYNC);
	CHECK(resource_handle_is_set(h), "missing file still returns a handle");
	CHECK(RES_FAILED == resource_state_of(f.rm, h) && !resource_is_ready(f.rm, h), "missing file FAILED");
	CHECK(RETURN_SUCCESS == resource_error(f.rm, h, &info, detail, sizeof(detail)), "error query");
	CHECK(FILE_NOT_FOUND_EXCEPTION == info.code, "error code FILE_NOT_FOUND_EXCEPTION");
	CHECK(NULL != strstr(detail, "missing/none.txt"), "error detail holds the path");
	CHECK(f.log.counts[RES_LOG_ERROR] >= 1u && NULL != strstr(f.log.last_error, "missing/none.txt"), "error logged with the path");
	CHECK(1u == f.files.misses, "one read attempt");
	fixture_close(&f, failures);
}

static void test_failed_decode(int* failures)
{
	rm_fixture f;
	resource_handle h, again;
	AbyssalReturnInfo info;
	resource_stats stats;
	fixture_prepare(&f);
	f.fake.fail_decode_path = "x.fake";
	CHECK(fixture_start(&f), "start");
	h = resource_request(f.rm, FAKE_TYPE, "x.fake", RES_SYNC);
	CHECK(RES_FAILED == resource_state_of(f.rm, h), "decode failure -> FAILED");
	resource_error(f.rm, h, &info, NULL, 0);
	CHECK(RESOURCE_DECODE_EXCEPTION == info.code, "decoder error kept");
	CHECK(f.log.counts[RES_LOG_ERROR] >= 1u && NULL != strstr(f.log.last_error, "x.fake")
		&& NULL != strstr(f.log.last_error, "FAILED"), "decode failure logged as ERROR with the path");
	again = resource_request(f.rm, FAKE_TYPE, "x.fake", RES_SYNC);
	CHECK(resource_handle_equal(h, again) && 1u == f.fake.decode_calls, "FAILED held: same handle, no automatic retry");
	resource_manager_stats(f.rm, &stats);
	CHECK(1u == stats.failed && 1u == stats.loads_failed && 0u == f.fake.destroy_calls, "stats failed");
	resource_release(f.rm, h);
	resource_release(f.rm, again);
	CHECK(RES_UNLOADED == resource_state_of(f.rm, h), "FAILED with no reference is freed");
	fixture_close(&f, failures);

	fixture_prepare(&f);
	f.fake.with_finalize = 1;
	f.fake.fail_finalize_path = "y.fake";
	CHECK(fixture_start(&f), "start finalize");
	h = resource_request(f.rm, FAKE_TYPE, "y.fake", RES_SYNC);
	resource_error(f.rm, h, &info, NULL, 0);
	CHECK(RES_FAILED == resource_state_of(f.rm, h) && GRAPHICS_INIT_EXCEPTION == info.code, "finalize failure -> FAILED, error kept");
	CHECK(1u == f.fake.destroy_cpu_calls, "cpu object destroyed after failed finalize");
	h = resource_request(f.rm, FAKE_TYPE, "x.fake", RES_SYNC);
	CHECK(RES_LOADED == resource_state_of(f.rm, h) && 2u == f.fake.destroy_cpu_calls && 2u == f.fake.finalize_calls,
		"finalize success: cpu object destroyed, payload kept");
	CHECK(0 == ((const fake_payload*)resource_get(f.rm, h))->is_cpu, "payload is the finalized object");
	CHECK(RESOURCE_NOT_READY_EXCEPTION == f.fake.finalize_add_dep_code, "add_dependency outside decode refused (no list)");
	fixture_close(&f, failures);
}

static void test_placeholder(int* failures)
{
	rm_fixture f;
	resource_handle failed, nofallback, other;
	const void* placeholder;
	fixture_prepare(&f);
	f.fake.fail_decode_path = "x.fake";
	f.config.cache_max_cpu_bytes = 100;
	f.fake.cpu_bytes = 80;
	CHECK(fixture_start(&f), "start");
	placeholder = f.fake.placeholder;
	failed = resource_request(f.rm, FAKE_TYPE, "x.fake", RES_SYNC);
	CHECK(NULL != placeholder && placeholder == resource_get(f.rm, failed), "FAILED get returns the placeholder");
	CHECK(!resource_is_ready(f.rm, failed), "placeholder: is_ready stays 0");
	CHECK(resource_unload_unused(f.rm) == 0u && placeholder == resource_get(f.rm, failed), "placeholder survives unload_unused");
	/* budget pressure: two 80-byte entries, budget 100 */
	other = resource_request(f.rm, FAKE_TYPE, "y.fake", RES_SYNC);
	resource_release(f.rm, other);
	other = resource_request(f.rm, FAKE_TYPE, "z.fake", RES_SYNC);
	resource_manager_update(f.rm, 10);
	CHECK(1u == f.fake.destroy_calls, "budget pressure evicts the cached entry");
	CHECK(RES_LOADED == resource_state_of(f.rm, other), "referenced entry not evicted");
	CHECK(placeholder == resource_get(f.rm, failed), "placeholder survives budget pressure");
	nofallback = resource_request(f.rm, RES_TEXT, "nothing.txt", RES_SYNC | RES_NO_FALLBACK);
	CHECK(RES_FAILED == resource_state_of(f.rm, nofallback) && NULL == resource_get(f.rm, nofallback), "RES_NO_FALLBACK: get NULL");
	nofallback = resource_request(f.rm, RES_TEXT, "nothing2.txt", RES_SYNC);
	CHECK(NULL != resource_get_text(f.rm, nofallback) && 0 == strcmp(resource_get_text(f.rm, nofallback)->text, "<missing text>"),
		"text placeholder");
	fixture_close(&f, failures);
}

static void test_invalid_handles(int* failures)
{
	rm_fixture f;
	resource_handle zero = resource_handle_invalid();
	resource_handle out_of_range = {64u + 5u, 1u};
	resource_handle h, wrong_generation;
	AbyssalReturnInfo info;
	fixture_prepare(&f);
	CHECK(fixture_start(&f), "start");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == resource_retain(f.rm, zero), "retain {0,0}");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == resource_release(f.rm, zero), "release {0,0}");
	CHECK(RES_UNLOADED == resource_state_of(f.rm, zero) && NULL == resource_get(f.rm, zero), "state/get {0,0}");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == resource_release(f.rm, out_of_range), "release out of range");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == resource_error(f.rm, out_of_range, &info, NULL, 0), "error out of range");
	h = resource_request(f.rm, FAKE_TYPE, "x.fake", RES_SYNC);
	wrong_generation = h;
	wrong_generation.generation++;
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == resource_retain(f.rm, wrong_generation), "wrong generation refused");
	resource_release(f.rm, h);
	resource_unload_unused(f.rm);
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == resource_release(f.rm, h), "stale handle after unload refused");
	CHECK(RES_UNLOADED == resource_state_of(f.rm, h) && NULL == resource_get(f.rm, h) && 0u == resource_refcount(f.rm, h), "stale handle queries");
	resource_manager_last_error(f.rm, &info, NULL, 0);
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == info.code, "last_error records the invalid handle");
	CHECK(NULL_POINTER_EXCEPTION == resource_retain(NULL, h) && NULL_POINTER_EXCEPTION == resource_release(NULL, h), "NULL manager retain/release");
	CHECK(RES_UNLOADED == resource_state_of(NULL, h) && NULL == resource_get(NULL, h), "NULL manager queries");
	CHECK(!resource_handle_is_set(resource_request(NULL, RES_TEXT, "a.txt", 0)), "NULL manager request");
	CHECK(!resource_handle_is_set(resource_request(f.rm, RES_TEXT, NULL, 0)), "NULL path request");
	resource_manager_update(NULL, 0);
	CHECK(0u == resource_unload_unused(NULL), "NULL manager update / unload");
	resource_manager_shutdown(NULL);
	fixture_close(&f, failures);
}

static void test_double_release(int* failures)
{
	rm_fixture f;
	resource_handle h;
	fixture_prepare(&f);
	CHECK(fixture_start(&f), "start");
	h = resource_request(f.rm, FAKE_TYPE, "x.fake", RES_SYNC);
	CHECK(RETURN_SUCCESS == resource_release(f.rm, h), "first release");
	CHECK(RESOURCE_REFCOUNT_EXCEPTION == resource_release(f.rm, h), "second release: RESOURCE_REFCOUNT_EXCEPTION");
	CHECK(0u == resource_refcount(f.rm, h) && RES_LOADED == resource_state_of(f.rm, h), "count unchanged, still cached");
	CHECK(f.log.counts[RES_LOG_WARNING] >= 1u && NULL != strstr(f.log.last_warning, "double release"), "double release logged");
	fixture_close(&f, failures);
}

static void test_shutdown_with_live_resources(int* failures)
{
	rm_fixture f;
	resource_handle cached;
	uint32_t warnings_before;
	fixture_prepare(&f);
	f.fake.with_finalize = 1;
	CHECK(fixture_start(&f), "start");
	resource_request(f.rm, FAKE_TYPE, "x.fake", RES_SYNC);
	resource_request(f.rm, FAKE_TYPE, "y.fake", RES_SYNC);
	resource_request(f.rm, FAKE_TYPE, "y.fake", RES_SYNC);
	resource_request(f.rm, FAKE_TYPE, "z.fake", RES_SYNC | RES_PERMANENT);
	cached = resource_request(f.rm, FAKE_TYPE, "p.fake", RES_SYNC);
	resource_release(f.rm, cached);
	resource_request(f.rm, FAKE_TYPE, "q.fake", 0); /* still queued at shutdown */
	resource_request(f.rm, RES_TEXT, "a.txt", RES_SYNC);
	warnings_before = f.log.counts[RES_LOG_WARNING];
	resource_manager_shutdown(f.rm);
	f.rm = NULL;
	CHECK(4u == f.fake.destroy_calls, "4 fake payloads destroyed exactly once (x, y, z, p)");
	CHECK(4u == f.fake.destroy_cpu_calls, "cpu objects of the 4 finalized loads destroyed");
	CHECK(4u == f.fake.decode_calls, "queued request never decoded");
	CHECK(warnings_before + 4u == f.log.counts[RES_LOG_WARNING],
		"one leak warning per leaked entry, not per reference (x, y held twice, q, a.txt)");
	CHECK(NULL != strstr(f.log.last_warning, "a.txt") && NULL != strstr(f.log.last_warning, "(1 reference(s))"),
		"leak warning names the entry and its reference count");
	CHECK(0u == f.alloc.live && 0u == f.alloc.bad_frees, "allocator balance zero");
	CHECK(0u == f.files.outstanding && 1u == f.fake.placeholder_destroyed && 0u == f.fake.bad_destroys, "fs buffers and placeholder");
}

static void test_limits_and_policies(int* failures)
{
	rm_fixture f;
	resource_handle h, by_path;
	AbyssalReturnInfo info;
	char detail[RES_ERROR_DETAIL_MAX];
	resource_stats stats;
	asset_id id;

	fixture_prepare(&f);
	f.config.max_resources = 2;
	CHECK(fixture_start(&f), "start (2 slots)");
	resource_request(f.rm, FAKE_TYPE, "x.fake", 0);
	resource_request(f.rm, FAKE_TYPE, "y.fake", 0);
	h = resource_request(f.rm, FAKE_TYPE, "z.fake", 0);
	resource_manager_last_error(f.rm, &info, detail, sizeof(detail));
	CHECK(!resource_handle_is_set(h) && RESOURCE_TABLE_FULL_EXCEPTION == info.code && NULL != strstr(detail, "z.fake"), "table full");
	h = resource_request(f.rm, RES_IMAGE, "pic.png", 0);
	resource_manager_last_error(f.rm, &info, NULL, 0);
	CHECK(!resource_handle_is_set(h) && RESOURCE_TYPE_EXCEPTION == info.code, "no loader for type");
	h = resource_request(f.rm, RES_DATA, "x.fake", 0);
	resource_manager_last_error(f.rm, &info, NULL, 0);
	CHECK(!resource_handle_is_set(h) && RESOURCE_TYPE_EXCEPTION == info.code, "type mismatch with the declared type");
	fixture_close(&f, failures);

	fixture_prepare(&f);
	f.config.mode = ASSET_MODE_PROD;
	CHECK(fixture_start(&f), "start PROD");
	h = resource_request(f.rm, RES_TEXT, "a.txt", RES_SYNC);
	resource_manager_last_error(f.rm, &info, NULL, 0);
	CHECK(!resource_handle_is_set(h) && RESOURCE_UNDECLARED_EXCEPTION == info.code, "PROD undeclared refused");
	CHECK(RETURN_SUCCESS == asset_registry_declare(resource_manager_registry(f.rm), 0, RES_TEXT, "a.txt", NULL, 0), "declare a.txt");
	id = asset_id_from_path("a.txt");
	h = resource_request_id(f.rm, id, RES_SYNC);
	by_path = resource_request(f.rm, RES_NONE, "a.txt", 0);
	CHECK(RES_LOADED == resource_state_of(f.rm, h) && resource_handle_equal(h, by_path),
		"request by id == request by path (RES_NONE = declared type)");
	h = resource_request_id(f.rm, 12345u, 0);
	resource_manager_last_error(f.rm, &info, NULL, 0);
	CHECK(!resource_handle_is_set(h) && RESOURCE_UNDECLARED_EXCEPTION == info.code, "unknown id");
	fixture_close(&f, failures);

	fixture_prepare(&f);
	f.config.max_loads_per_update = 2;
	CHECK(fixture_start(&f), "start bounded");
	resource_request(f.rm, FAKE_TYPE, "x.fake", 0);
	resource_request(f.rm, FAKE_TYPE, "y.fake", 0);
	resource_request(f.rm, FAKE_TYPE, "z.fake", 0);
	resource_request(f.rm, FAKE_TYPE, "p.fake", 0);
	h = resource_request(f.rm, FAKE_TYPE, "q.fake", 0);
	resource_manager_update(f.rm, 0);
	resource_manager_stats(f.rm, &stats);
	CHECK(2u == stats.loaded && 3u == stats.loading, "update processes at most 2 requests");
	CHECK(RETURN_SUCCESS == resource_release(f.rm, h), "release a queued request");
	resource_manager_update(f.rm, 1);
	resource_manager_update(f.rm, 2);
	resource_manager_stats(f.rm, &stats);
	CHECK(4u == stats.loaded && 0u == stats.loading && 4u == f.fake.decode_calls, "cancelled request never decoded");
	CHECK(RES_UNLOADED == resource_state_of(f.rm, h), "cancelled handle stale");
	fixture_close(&f, failures);
}

static void test_dependencies(int* failures)
{
	static const fake_dep tree[] =
	{
		{"p.fake", FAKE_TYPE, "c1.fake"},
		{"p.fake", FAKE_TYPE, "c2.fake"},
		{"p.fake", FAKE_TYPE, "s.fake"},
		{"q.fake", FAKE_TYPE, "s.fake"}
	};
	rm_fixture f;
	resource_handle p, q, s, c1;
	resource_stats stats;
	fixture_prepare(&f);
	f.fake.with_finalize = 1;
	f.fake.deps = tree;
	f.fake.dep_count = 4;
	CHECK(fixture_start(&f), "start");
	p = resource_request(f.rm, FAKE_TYPE, "p.fake", 0);
	resource_manager_update(f.rm, 0);
	CHECK(RES_LOADED == resource_state_of(f.rm, p) && !resource_is_degraded(f.rm, p), "parent LOADED");
	CHECK(0 == strcmp(f.fake.order, "c1.fake;c2.fake;s.fake;p.fake;"), "children finalized before the parent");
	q = resource_request(f.rm, FAKE_TYPE, "q.fake", RES_SYNC);
	s = resource_request(f.rm, FAKE_TYPE, "s.fake", 0);
	CHECK(3u == resource_refcount(f.rm, s), "shared dependency: 2 parents + 1 external");
	resource_release(f.rm, s);
	resource_release(f.rm, p);
	c1 = resource_request(f.rm, FAKE_TYPE, "c1.fake", 0);
	CHECK(RES_LOADED == resource_state_of(f.rm, c1) && 2u == resource_refcount(f.rm, c1), "cached parent keeps its deps (D4)");
	resource_release(f.rm, c1);
	CHECK(3u == resource_unload_unused(f.rm), "unload_unused: parent then its 2 private deps");
	CHECK(RES_UNLOADED == resource_state_of(f.rm, p), "parent unloaded");
	CHECK(RES_LOADED == resource_state_of(f.rm, s) && 1u == resource_refcount(f.rm, s), "shared dep survives one parent unload");
	CHECK(3u == f.fake.destroy_calls, "p, c1, c2 destroyed by the cascade");
	resource_release(f.rm, q);
	CHECK(2u == resource_unload_unused(f.rm) && 5u == f.fake.destroy_calls, "q then s unloaded in one call");
	resource_manager_stats(f.rm, &stats);
	CHECK(0u == stats.loaded && 0u == stats.references, "nothing left");
	fixture_close(&f, failures);
}

static void test_dependency_cycles(int* failures)
{
	static const fake_dep cycle[] =
	{
		{"x.fake", FAKE_TYPE, "y.fake"},
		{"y.fake", FAKE_TYPE, "x.fake"},
		{"z.fake", FAKE_TYPE, "z.fake"}
	};
	rm_fixture f;
	resource_handle x, y, z;
	AbyssalReturnInfo info;
	fixture_prepare(&f);
	f.fake.deps = cycle;
	f.fake.dep_count = 3;
	CHECK(fixture_start(&f), "start");
	x = resource_request(f.rm, FAKE_TYPE, "x.fake", RES_SYNC);
	y = resource_request(f.rm, FAKE_TYPE, "y.fake", 0);
	resource_error(f.rm, y, &info, NULL, 0);
	CHECK(RES_FAILED == resource_state_of(f.rm, y) && RESOURCE_DEPENDENCY_CYCLE_EXCEPTION == info.code, "edge closing the cycle rejected");
	CHECK(RES_LOADED == resource_state_of(f.rm, x) && resource_is_degraded(f.rm, x), "cycle root degraded, not stuck");
	CHECK(2u == resource_refcount(f.rm, y), "y: held by x + external");
	z = resource_request(f.rm, FAKE_TYPE, "z.fake", RES_SYNC);
	resource_error(f.rm, z, &info, NULL, 0);
	CHECK(RES_FAILED == resource_state_of(f.rm, z) && RESOURCE_DEPENDENCY_CYCLE_EXCEPTION == info.code
		&& 1u == resource_refcount(f.rm, z), "self dependency rejected, no self reference");
	resource_release(f.rm, x);
	resource_release(f.rm, y);
	resource_release(f.rm, z);
	resource_unload_unused(f.rm);
	CHECK(RES_UNLOADED == resource_state_of(f.rm, x) && RES_UNLOADED == resource_state_of(f.rm, y), "cycle members freed");
	fixture_close(&f, failures);
}

static void test_dependency_depth(int* failures)
{
	static const fake_dep chain[] =
	{
		{"d0.fake", FAKE_TYPE, "d1.fake"}, {"d1.fake", FAKE_TYPE, "d2.fake"}, {"d2.fake", FAKE_TYPE, "d3.fake"},
		{"d3.fake", FAKE_TYPE, "d4.fake"}, {"d4.fake", FAKE_TYPE, "d5.fake"}, {"d5.fake", FAKE_TYPE, "d6.fake"},
		{"d6.fake", FAKE_TYPE, "d7.fake"}, {"d7.fake", FAKE_TYPE, "d8.fake"}, {"d8.fake", FAKE_TYPE, "d9.fake"},
		{"d9.fake", FAKE_TYPE, "d10.fake"}
	};
	static const char* const names[] =
	{
		"d0.fake", "d1.fake", "d2.fake", "d3.fake", "d4.fake", "d5.fake", "d6.fake", "d7.fake", "d8.fake", "d9.fake", "d10.fake"
	};
	rm_fixture f;
	resource_handle root, deepest, parent;
	AbyssalReturnInfo info;
	uint32_t i;
	fixture_prepare(&f);
	for(i = 0; i < 11u; i++)
	{
		mem_fs_add_text(&f.files, names[i], "d");
	}
	f.fake.deps = chain;
	f.fake.dep_count = 10;
	CHECK(fixture_start(&f), "start");
	root = resource_request(f.rm, FAKE_TYPE, "d0.fake", RES_SYNC);
	CHECK(9u == f.fake.decode_calls, "d0..d8 decoded, nothing past the depth limit");
	CHECK(RES_LOADED == resource_state_of(f.rm, root) && !resource_is_degraded(f.rm, root), "deep chain: root loaded");
	deepest = resource_request(f.rm, FAKE_TYPE, "d8.fake", 0);
	resource_error(f.rm, deepest, &info, NULL, 0);
	CHECK(RES_FAILED == resource_state_of(f.rm, deepest) && RESOURCE_DEPENDENCY_CYCLE_EXCEPTION == info.code,
		"entry at depth limit fails with RESOURCE_DEPENDENCY_CYCLE_EXCEPTION");
	parent = resource_request(f.rm, FAKE_TYPE, "d7.fake", 0);
	CHECK(RES_LOADED == resource_state_of(f.rm, parent) && resource_is_degraded(f.rm, parent), "its parent is degraded");
	resource_release(f.rm, parent);
	resource_release(f.rm, deepest);
	resource_release(f.rm, root);
	CHECK(8u == resource_unload_unused(f.rm), "d0..d7 unloaded by one call (cascade)");
	CHECK(RES_UNLOADED == resource_state_of(f.rm, deepest), "failed d8 freed when d7 dropped its reference");
	fixture_close(&f, failures);
}

static void test_failed_dependency(int* failures)
{
	static const fake_dep missing[] =
	{
		{"p.fake", FAKE_TYPE, "c1.fake"},
		{"p.fake", FAKE_TYPE, "gone.fake"}
	};
	rm_fixture f;
	resource_handle p, gone;
	AbyssalReturnInfo info;
	resource_stats stats;
	fixture_prepare(&f);
	f.fake.deps = missing;
	f.fake.dep_count = 2;
	CHECK(fixture_start(&f), "start");
	p = resource_request(f.rm, FAKE_TYPE, "p.fake", RES_SYNC);
	gone = resource_request(f.rm, FAKE_TYPE, "gone.fake", 0);
	resource_error(f.rm, gone, &info, NULL, 0);
	CHECK(RES_FAILED == resource_state_of(f.rm, gone) && FILE_NOT_FOUND_EXCEPTION == info.code, "missing dependency FAILED");
	CHECK(RES_LOADED == resource_state_of(f.rm, p) && resource_is_degraded(f.rm, p), "parent LOADED degraded");
	CHECK(NULL != strstr(f.log.last_warning, "gone.fake"), "degraded warning names the dependency");
	resource_manager_stats(f.rm, &stats);
	CHECK(1u == stats.degraded, "stats degraded 1");
	resource_release(f.rm, gone);
	fixture_close(&f, failures);

	fixture_prepare(&f);
	f.fake.deps = missing;
	f.fake.dep_count = 2;
	f.config.dependency_failure_fails_parent = 1;
	CHECK(fixture_start(&f), "start strict");
	p = resource_request(f.rm, FAKE_TYPE, "p.fake", RES_SYNC);
	resource_error(f.rm, p, &info, NULL, 0);
	CHECK(RES_FAILED == resource_state_of(f.rm, p) && FILE_NOT_FOUND_EXCEPTION == info.code, "strict mode: parent FAILED with the dependency error");
	CHECK(1u == f.fake.destroy_calls && 0u == f.fake.destroy_cpu_calls, "parent decode result discarded with destroy (no finalize)");
	resource_release(f.rm, p);
	CHECK(RES_UNLOADED == resource_state_of(f.rm, p), "failed parent freed at 0 references");
	CHECK(1u == resource_unload_unused(f.rm) && 2u == f.fake.destroy_calls, "its loaded dependency c1 released to the cache and unloaded");
	fixture_close(&f, failures);
}

static void test_manifest_dependencies(int* failures)
{
	static const char manifest[] =
		"abyssal-manifest 1\n"
		"1\t256\tc1.fake\n"
		"2\t256\tc2.fake\n"
		"3\t256\tp.fake\t1,2\n";
	rm_fixture f;
	resource_handle p, c1;
	uint32_t line = 0;
	fixture_prepare(&f);
	f.config.mode = ASSET_MODE_PROD;
	CHECK(fixture_start(&f), "start");
	CHECK(RETURN_SUCCESS == asset_registry_parse_manifest(resource_manager_registry(f.rm), manifest, sizeof(manifest) - 1u, &line), "manifest");
	p = resource_request_id(f.rm, 3u, RES_SYNC);
	CHECK(RES_LOADED == resource_state_of(f.rm, p) && !resource_is_degraded(f.rm, p), "manifest parent LOADED");
	CHECK(0 == strcmp(f.fake.order, "p.fake;c1.fake;c2.fake;"), "decode order without finalize: parent decoded first");
	c1 = resource_request_id(f.rm, 1u, 0);
	CHECK(2u == resource_refcount(f.rm, c1), "manifest dependency held by the parent (+1 external)");
	resource_release(f.rm, c1);
	resource_release(f.rm, p);
	CHECK(3u == resource_unload_unused(f.rm), "parent and 2 manifest deps unloaded");
	fixture_close(&f, failures);
}

static void test_error_path_ownership(int* failures)
{
	rm_fixture f;
	resource_handle h;
	AbyssalReturnInfo info;

	/* decode fails but leaves *cpu_out set, no finalize: discarded with destroy */
	fixture_prepare(&f);
	f.fake.fail_decode_keep_cpu_path = "x.fake";
	CHECK(fixture_start(&f), "start");
	h = resource_request(f.rm, FAKE_TYPE, "x.fake", RES_SYNC);
	resource_error(f.rm, h, &info, NULL, 0);
	CHECK(RES_FAILED == resource_state_of(f.rm, h) && RESOURCE_DECODE_EXCEPTION == info.code, "decode error with cpu set -> FAILED");
	CHECK(1u == f.fake.destroy_calls && 0u == f.fake.destroy_cpu_calls, "cpu object left by a failed decode destroyed (no finalize: destroy)");
	resource_release(f.rm, h);
	fixture_close(&f, failures);

	/* same with a finalizing loader: discarded with destroy_cpu */
	fixture_prepare(&f);
	f.fake.with_finalize = 1;
	f.fake.fail_decode_keep_cpu_path = "x.fake";
	CHECK(fixture_start(&f), "start finalize");
	h = resource_request(f.rm, FAKE_TYPE, "x.fake", RES_SYNC);
	CHECK(RES_FAILED == resource_state_of(f.rm, h), "decode error with cpu set (finalizing loader) -> FAILED");
	CHECK(1u == f.fake.destroy_cpu_calls && 0u == f.fake.destroy_calls && 0u == f.fake.finalize_calls,
		"cpu object left by a failed decode destroyed with destroy_cpu, finalize skipped");
	CHECK(0u == f.fake.bad_destroys, "no bad destroy");
	resource_release(f.rm, h);
	fixture_close(&f, failures);

	/* finalize fails after setting payload == cpu: cpu destroyed once with destroy_cpu */
	fixture_prepare(&f);
	f.fake.with_finalize = 1;
	f.fake.fail_finalize_same_path = "y.fake";
	f.fake.fail_finalize_payload_path = "z.fake";
	CHECK(fixture_start(&f), "start finalize errors");
	h = resource_request(f.rm, FAKE_TYPE, "y.fake", RES_SYNC);
	resource_error(f.rm, h, &info, NULL, 0);
	CHECK(RES_FAILED == resource_state_of(f.rm, h) && GRAPHICS_INIT_EXCEPTION == info.code, "finalize error with payload == cpu -> FAILED");
	CHECK(1u == f.fake.destroy_cpu_calls && 0u == f.fake.destroy_calls, "payload == cpu on error: destroyed once with destroy_cpu");
	resource_release(f.rm, h);
	/* finalize fails after building a distinct payload: payload destroyed, cpu destroyed */
	h = resource_request(f.rm, FAKE_TYPE, "z.fake", RES_SYNC);
	CHECK(RES_FAILED == resource_state_of(f.rm, h), "finalize error with a distinct payload -> FAILED");
	CHECK(2u == f.fake.destroy_cpu_calls && 1u == f.fake.destroy_calls, "distinct payload destroyed, cpu object destroyed");
	resource_release(f.rm, h);
	CHECK(0u == f.fake.bad_destroys, "no double / foreign destroy");
	fixture_close(&f, failures);
}

static void test_release_clock(int* failures)
{
	rm_fixture f;
	resource_handle h;

	/* release after a later update: stamped with that update's now_ns, not the real release time */
	fixture_prepare(&f);
	CHECK(fixture_start(&f), "start");
	h = resource_request(f.rm, FAKE_TYPE, "x.fake", RES_SYNC);
	resource_manager_update(f.rm, 10000);
	/* the host releases "at t = 10900" but has not called update since t = 10000 */
	CHECK(RETURN_SUCCESS == resource_release(f.rm, h), "release between two updates");
	resource_manager_update(f.rm, 10000 + 1000 - 1);
	CHECK(RES_LOADED == resource_state_of(f.rm, h), "stamp = last update (10000): ttl-1 after it, still cached");
	resource_manager_update(f.rm, 10000 + 1000);
	CHECK(RES_UNLOADED == resource_state_of(f.rm, h) && 1u == f.fake.destroy_calls,
		"aged from the last update (10000), not from the real release (10900): unloaded at 11000");
	fixture_close(&f, failures);

	/* release before any update: stamped with time 0 */
	fixture_prepare(&f);
	CHECK(fixture_start(&f), "start");
	h = resource_request(f.rm, FAKE_TYPE, "x.fake", RES_SYNC);
	CHECK(RETURN_SUCCESS == resource_release(f.rm, h), "release with no prior update");
	resource_manager_update(f.rm, 1000 - 1);
	CHECK(RES_LOADED == resource_state_of(f.rm, h), "stamp 0: still cached at ttl-1");
	resource_manager_update(f.rm, 1000);
	CHECK(RES_UNLOADED == resource_state_of(f.rm, h), "stamp 0: unloaded at ttl");
	fixture_close(&f, failures);

	/* consequence: with a late first update, an entry released before it expires at once */
	fixture_prepare(&f);
	CHECK(fixture_start(&f), "start");
	h = resource_request(f.rm, FAKE_TYPE, "x.fake", RES_SYNC);
	resource_release(f.rm, h);
	resource_manager_update(f.rm, 5000000);
	CHECK(RES_UNLOADED == resource_state_of(f.rm, h), "stamp 0 + first update at 5 ms: expired on that update");
	fixture_close(&f, failures);
}

static void test_wrong_manager_handle(int* failures)
{
	rm_fixture a, b;
	resource_handle from_a, in_b;
	fixture_prepare(&a);
	fixture_prepare(&b);
	CHECK(fixture_start(&a) && fixture_start(&b), "start two managers");
	from_a = resource_request(a.rm, FAKE_TYPE, "x.fake", RES_SYNC);
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == resource_retain(b.rm, from_a), "handle of A on an empty B refused");
	CHECK(RES_UNLOADED == resource_state_of(b.rm, from_a) && NULL == resource_get(b.rm, from_a), "B queries of A's handle");
	/* recycle B's slot 0 so its generation differs from A's handle */
	in_b = resource_request(b.rm, FAKE_TYPE, "y.fake", RES_SYNC);
	resource_release(b.rm, in_b);
	resource_unload_unused(b.rm);
	in_b = resource_request(b.rm, FAKE_TYPE, "y.fake", RES_SYNC);
	CHECK(in_b.index == from_a.index && in_b.generation != from_a.generation, "B reuses the slot with a new generation");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == resource_release(b.rm, from_a), "handle of A refused by B (generation differs)");
	CHECK(1u == resource_refcount(a.rm, from_a) && 1u == resource_refcount(b.rm, in_b), "counts untouched");
	resource_release(a.rm, from_a);
	resource_release(b.rm, in_b);
	fixture_close(&a, failures);
	fixture_close(&b, failures);
}

static void test_undeclared_dependency_id(int* failures)
{
	static const asset_id deps[2] = {1u, 99u};
	rm_fixture f;
	resource_handle p;
	AbyssalReturnInfo info;
	asset_registry* registry;

	fixture_prepare(&f);
	f.config.mode = ASSET_MODE_PROD;
	CHECK(fixture_start(&f), "start");
	registry = resource_manager_registry(f.rm);
	CHECK(RETURN_SUCCESS == asset_registry_declare(registry, 1u, FAKE_TYPE, "c1.fake", NULL, 0)
		&& RETURN_SUCCESS == asset_registry_declare(registry, 3u, FAKE_TYPE, "p.fake", deps, 2), "declare parent with id 99 undeclared");
	p = resource_request_id(f.rm, 3u, RES_SYNC);
	CHECK(RES_LOADED == resource_state_of(f.rm, p) && resource_is_degraded(f.rm, p), "undeclared dependency id: parent degraded");
	CHECK(NULL != strstr(f.log.last_warning, "id 0x00000063"),
		"warning names the undeclared id");
	resource_release(f.rm, p);
	CHECK(2u == resource_unload_unused(f.rm), "parent and its declared dependency unloaded");
	fixture_close(&f, failures);

	fixture_prepare(&f);
	f.config.mode = ASSET_MODE_PROD;
	f.config.dependency_failure_fails_parent = 1;
	CHECK(fixture_start(&f), "start strict");
	registry = resource_manager_registry(f.rm);
	asset_registry_declare(registry, 1u, FAKE_TYPE, "c1.fake", NULL, 0);
	asset_registry_declare(registry, 3u, FAKE_TYPE, "p.fake", deps, 2);
	p = resource_request_id(f.rm, 3u, RES_SYNC);
	resource_error(f.rm, p, &info, NULL, 0);
	CHECK(RES_FAILED == resource_state_of(f.rm, p) && RESOURCE_UNDECLARED_EXCEPTION == info.code,
		"strict: undeclared dependency id fails the parent");
	resource_release(f.rm, p);
	resource_unload_unused(f.rm);
	fixture_close(&f, failures);
}

static void test_budget_exceeded_by_in_use(int* failures)
{
	rm_fixture f;
	resource_handle x, y, z, p;
	resource_stats stats;
	fixture_prepare(&f);
	f.config.cache_max_cpu_bytes = 100;
	f.config.cache_ttl_ns = 1000000;
	f.fake.cpu_bytes = 80;
	CHECK(fixture_start(&f), "start");
	x = resource_request(f.rm, FAKE_TYPE, "x.fake", RES_SYNC);
	y = resource_request(f.rm, FAKE_TYPE, "y.fake", RES_SYNC);
	z = resource_request(f.rm, FAKE_TYPE, "z.fake", RES_SYNC);
	p = resource_request(f.rm, FAKE_TYPE, "p.fake", RES_SYNC);
	resource_release(f.rm, z);
	resource_release(f.rm, p);
	resource_manager_update(f.rm, 10);
	resource_manager_stats(f.rm, &stats);
	CHECK(0u == f.fake.destroy_calls && 2u == stats.unused && 320u == stats.cpu_bytes && 160u == stats.unused_cpu_bytes,
		"in-use bytes (160) alone exceed the budget (100): cache kept, no flush");
	resource_release(f.rm, x);
	resource_manager_update(f.rm, 20);
	resource_manager_stats(f.rm, &stats);
	CHECK(3u == f.fake.destroy_calls && 80u == stats.cpu_bytes && 0u == stats.unused,
		"in-use back under the budget: oldest cached entries evicted until under (z, p, x)");
	CHECK(RES_LOADED == resource_state_of(f.rm, y) && RES_UNLOADED == resource_state_of(f.rm, z), "referenced entry kept");
	z = resource_request(f.rm, FAKE_TYPE, "z.fake", RES_SYNC);
	resource_release(f.rm, z);
	resource_request(f.rm, FAKE_TYPE, "p.fake", RES_SYNC); /* in use: 160 > 100 again */
	resource_manager_update(f.rm, 30);
	CHECK(RES_LOADED == resource_state_of(f.rm, z), "budget not reachable: cached z kept");
	resource_manager_update(f.rm, 30 + 1000000);
	CHECK(RES_UNLOADED == resource_state_of(f.rm, z) && 4u == f.fake.destroy_calls, "ttl still unloads it");
	fixture_close(&f, failures);
}

static void test_permanent_entries(int* failures)
{
	rm_fixture f;
	resource_handle kept, failed, again, other;
	AbyssalReturnInfo info;
	char detail[RES_ERROR_DETAIL_MAX];
	resource_stats stats;
	uint32_t reads;
	fixture_prepare(&f);
	f.config.cache_max_cpu_bytes = 100;
	f.config.cache_ttl_ns = 0;
	f.fake.cpu_bytes = 80;
	f.fake.fail_decode_path = "y.fake";
	CHECK(fixture_start(&f), "start");
	kept = resource_request(f.rm, FAKE_TYPE, "x.fake", RES_SYNC | RES_PERMANENT);
	failed = resource_request(f.rm, FAKE_TYPE, "y.fake", RES_SYNC | RES_PERMANENT);
	CHECK(RETURN_SUCCESS == resource_release(f.rm, kept) && RETURN_SUCCESS == resource_release(f.rm, failed), "release both to 0");
	CHECK(0u == resource_unload_unused(f.rm), "unload_unused skips permanent entries");
	other = resource_request(f.rm, FAKE_TYPE, "z.fake", RES_SYNC);
	resource_release(f.rm, other);
	resource_manager_update(f.rm, 50); /* ttl 0 and 160 > 100: everything evictable goes */
	CHECK(RES_LOADED == resource_state_of(f.rm, kept) && NULL != resource_get(f.rm, kept), "permanent LOADED survives ttl and budget pressure");
	CHECK(RES_UNLOADED == resource_state_of(f.rm, other), "non-permanent cached entry evicted");
	CHECK(RES_FAILED == resource_state_of(f.rm, failed), "permanent FAILED entry kept at 0 references");
	CHECK(RETURN_SUCCESS == resource_error(f.rm, failed, &info, detail, sizeof(detail)) && RESOURCE_DECODE_EXCEPTION == info.code
		&& NULL != strstr(detail, "y.fake"), "permanent FAILED entry keeps its error info");
	reads = f.files.reads;
	again = resource_request(f.rm, FAKE_TYPE, "y.fake", RES_SYNC);
	CHECK(resource_handle_equal(failed, again) && reads == f.files.reads, "request of the permanent FAILED entry: same handle, no retry");
	resource_release(f.rm, again);
	resource_manager_stats(f.rm, &stats);
	CHECK(2u == stats.permanent && 0u == stats.references, "2 permanent entries hold their slots until shutdown");
	fixture_close(&f, failures);
}

static void test_init_errors(int* failures)
{
	resource_manager_config config;
	resource_manager* rm = NULL;
	test_alloc alloc;
	mem_fs files;
	resource_loader loader;
	CHECK(NULL_POINTER_EXCEPTION == resource_manager_init(NULL, &rm), "init NULL config");
	resource_manager_config_init(&config);
	CHECK(NULL_POINTER_EXCEPTION == resource_manager_init(&config, &rm), "init without fs");
	mem_fs_init(&files);
	config.fs = mem_fs_vtable(&files);
	config.max_resources = 0xFFFFFFFFu;
	CHECK(INVALID_PARAMETER_EXCEPTION == resource_manager_init(&config, &rm), "init huge capacity");
	config.max_resources = 8;
	test_alloc_init(&alloc);
	alloc.fail_after = 1; /* manager block ok, registry fails */
	config.allocator = test_alloc_allocator(&alloc);
	CHECK(MEMORY_ALLOCATION_EXCEPTION == resource_manager_init(&config, &rm) && NULL == rm && 0u == alloc.live,
		"init registry allocation failure frees the block");
	alloc.fail_after = -1;
	CHECK(RETURN_SUCCESS == resource_manager_init(&config, &rm), "init ok");
	memset(&loader, 0, sizeof(loader));
	loader.type = RES_TEXT;
	CHECK(INVALID_PARAMETER_EXCEPTION == resource_manager_register_loader(rm, &loader), "loader without decode refused");
	CHECK(register_core_loaders(rm), "text and data loaders");
	resource_loader_text(&loader);
	CHECK(INVALID_PARAMETER_EXCEPTION == resource_manager_register_loader(rm, &loader), "duplicate type refused");
	resource_manager_shutdown(rm);
	CHECK(0u == alloc.live && 0u == alloc.bad_frees, "allocator balance zero");
}

/* ------------------------------------------------------------------ */
/* Slot table growth, growth failures, maximum, cache oldest / unload  */
/* ------------------------------------------------------------------ */

/** Generated paths "g/N.fake" read one byte (more paths than the 64 in-memory files); others go to mem_fs. */
static AbyssalReturnCode slot_fs_read_all(void* user, const char* path, void** data, size_t* size)
{
	mem_fs* fs = (mem_fs*)user;
	void* copy;
	if(0 != strncmp(path, "g/", 2))
	{
		return mem_fs_read_all(user, path, data, size);
	}
	copy = malloc(2u);
	if(NULL == copy)
	{
		return MEMORY_ALLOCATION_EXCEPTION;
	}
	memcpy(copy, "g", 2u);
	fs->reads++;
	fs->outstanding++;
	*data = copy;
	*size = 1u;
	return RETURN_SUCCESS;
}

/** Use the generated-path reader for the fixture (free_data is the in-memory one, buffers counted in f->files). */
static void use_slot_fs(rm_fixture* f)
{
	f->config.fs = mem_fs_vtable(&f->files);
	f->config.fs.read_all = slot_fs_read_all;
}

static void slot_path(char* path, size_t cap, uint32_t index)
{
	snprintf(path, cap, "g/%u.fake", (unsigned)index);
}

/** Synchronous request of generated path number index (LOADED on return). */
static resource_handle request_slot(resource_manager* rm, uint32_t index)
{
	char path[32];
	slot_path(path, sizeof(path), index);
	return resource_request(rm, FAKE_TYPE, path, RES_SYNC);
}

/** Synchronous requests of paths 0..count-1, handles kept in handles[]. */
static void request_range(resource_manager* rm, resource_handle* handles, uint32_t count)
{
	uint32_t i;
	for(i = 0; i < count; i++)
	{
		handles[i] = request_slot(rm, i);
	}
}

static uint32_t count_loaded(const resource_manager* rm, const resource_handle* handles, uint32_t count)
{
	uint32_t i;
	uint32_t loaded = 0;
	for(i = 0; i < count; i++)
	{
		if(RES_LOADED == resource_state_of(rm, handles[i]))
		{
			loaded++;
		}
	}
	return loaded;
}

/** Releases handles[0..count-1]; returns how many releases succeeded. */
static uint32_t release_range(resource_manager* rm, const resource_handle* handles, uint32_t count)
{
	uint32_t i;
	uint32_t done = 0;
	for(i = 0; i < count; i++)
	{
		if(RETURN_SUCCESS == resource_release(rm, handles[i]))
		{
			done++;
		}
	}
	return done;
}

/**
 * Fresh manager (no maximum): 32 LOADED fill the first chunk; the 33rd request
 * needs a growth (index resize then chunk, 2 allocations) which fails at
 * allocation fail_after + 1; earlier handles survive and the retry succeeds.
 */
static void test_growth_failure(int* failures, long fail_after)
{
	rm_fixture f;
	resource_handle handles[32];
	resource_handle probe;
	AbyssalReturnInfo info;
	fixture_prepare(&f);
	f.config.max_resources = 0;
	use_slot_fs(&f);
	CHECK(fixture_start(&f), "start (growth failure)");
	request_range(f.rm, handles, 32u);
	CHECK(32u == count_loaded(f.rm, handles, 32u), "32 requests fill the first chunk, all LOADED");
	f.alloc.fail_after = fail_after;
	probe = request_slot(f.rm, 32u);
	resource_manager_last_error(f.rm, &info, NULL, 0);
	f.alloc.fail_after = -1;
	CHECK(0 == resource_handle_is_set(probe) && MEMORY_ALLOCATION_EXCEPTION == info.code,
		"growth allocation failure: invalid handle, MEMORY_ALLOCATION_EXCEPTION");
	CHECK(32u == count_loaded(f.rm, handles, 32u), "earlier 32 handles still LOADED after the failure");
	probe = request_slot(f.rm, 32u);
	CHECK(RES_LOADED == resource_state_of(f.rm, probe) && 1u == resource_refcount(f.rm, probe),
		"33rd request succeeds after the failure, refcount 1");
	CHECK(RETURN_SUCCESS == resource_release(f.rm, probe), "release 33rd");
	CHECK(32u == release_range(f.rm, handles, 32u), "release the 32 earlier handles");
	fixture_close(&f, failures);
}

static void test_slot_growth(int* failures)
{
	rm_fixture f;
	resource_handle handles[200];
	resource_handle again;
	AbyssalReturnInfo info;
	resource_handle probe;

	/* a. no maximum: table grows by chunks, handles survive growth */
	fixture_prepare(&f);
	f.config.max_resources = 0;
	use_slot_fs(&f);
	CHECK(fixture_start(&f), "start (no maximum)");
	/* manager + dependency lists, path index, registry + 2 indexes, 3 placeholders: no table sized for a capacity
	   (1024 slots or registry entries would take several hundred KiB) */
	CHECK(f.alloc.live <= 8u && f.alloc.live_bytes < 64u * 1024u, "init and loader registration: no slot or registry table allocated");
	request_range(f.rm, handles, 200u);
	CHECK(200u == count_loaded(f.rm, handles, 200u), "200 distinct requests all LOADED after growth");
	CHECK(200u == f.fake.decode_calls, "one decode per path");
	again = request_slot(f.rm, 0u);
	CHECK(resource_handle_equal(handles[0], again) && 2u == resource_refcount(f.rm, handles[0]),
		"first path requested again: same handle, refcount 2");
	CHECK(RETURN_SUCCESS == resource_release(f.rm, again), "release the extra reference");
	CHECK(200u == release_range(f.rm, handles, 200u), "release the 200 handles");
	fixture_close(&f, failures);

	/* b. growth allocation failures (index resize, then chunk) */
	test_growth_failure(failures, 0);
	test_growth_failure(failures, 1);

	/* c. maximum not a multiple of the chunk size */
	fixture_prepare(&f);
	f.config.max_resources = 40;
	use_slot_fs(&f);
	CHECK(fixture_start(&f), "start (maximum 40)");
	request_range(f.rm, handles, 40u);
	CHECK(40u == count_loaded(f.rm, handles, 40u), "40 requests (maximum) all LOADED");
	probe = request_slot(f.rm, 40u);
	resource_manager_last_error(f.rm, &info, NULL, 0);
	CHECK(0 == resource_handle_is_set(probe) && RESOURCE_TABLE_FULL_EXCEPTION == info.code,
		"41st request: invalid handle, RESOURCE_TABLE_FULL_EXCEPTION");
	CHECK(40u == release_range(f.rm, handles, 40u), "release the 40 handles");
	fixture_close(&f, failures);
}

static void test_cache_oldest_unload(int* failures)
{
	rm_fixture f;
	resource_handle a, b, c, oldest;
	size_t cpu = 0;
	size_t gpu = 0;
	fixture_prepare(&f);
	f.config.cache_ttl_ns = UINT64_MAX / 2u;
	f.fake.cpu_bytes = 4096u;
	f.fake.gpu_bytes = 512u;
	CHECK(fixture_start(&f), "start (cache)");
	a = resource_request(f.rm, FAKE_TYPE, "x.fake", RES_SYNC);
	b = resource_request(f.rm, FAKE_TYPE, "y.fake", RES_SYNC);
	c = resource_request(f.rm, FAKE_TYPE, "z.fake", RES_SYNC);
	CHECK(RETURN_SUCCESS == resource_release(f.rm, b) && RETURN_SUCCESS == resource_release(f.rm, a), "release b then a");
	oldest = resource_cache_oldest(f.rm);
	CHECK(resource_handle_equal(oldest, b), "cache_oldest is b (released first)");
	resource_memory_of(f.rm, b, &cpu, &gpu);
	CHECK(4096u == cpu && 512u == gpu, "memory_of b is the memory the loader reported");
	CHECK(RETURN_SUCCESS == resource_unload(f.rm, b), "unload b (cached)");
	CHECK(RES_UNLOADED == resource_state_of(f.rm, b), "b stale after unload");
	oldest = resource_cache_oldest(f.rm);
	CHECK(resource_handle_equal(oldest, a), "cache_oldest is now a");
	CHECK(INVALID_PARAMETER_EXCEPTION == resource_unload(f.rm, c), "unload of a referenced entry refused");
	CHECK(RESOURCE_INVALID_HANDLE_EXCEPTION == resource_unload(f.rm, b), "unload of the stale handle refused");
	CHECK(NULL_POINTER_EXCEPTION == resource_unload(NULL, a), "unload with a NULL manager refused");
	resource_memory_of(f.rm, b, &cpu, &gpu);
	CHECK(0u == cpu && 0u == gpu, "memory_of of a stale handle is 0 / 0");
	CHECK(RETURN_SUCCESS == resource_unload(f.rm, a), "unload a (cached)");
	oldest = resource_cache_oldest(f.rm);
	CHECK(0 == resource_handle_is_set(oldest), "empty cache: cache_oldest is the invalid handle");
	oldest = resource_cache_oldest(NULL);
	CHECK(0 == resource_handle_is_set(oldest), "cache_oldest of a NULL manager is the invalid handle");
	CHECK(RETURN_SUCCESS == resource_release(f.rm, c), "release c");
	fixture_close(&f, failures);
}

int main(void)
{
	int failures = 0;
	printf("Abyssal Engine resource manager tests (synchronous mode)\n");
	test_load_one(&failures);
	printf("  ok load one resource\n");
	test_same_resource_many_times(&failures);
	printf("  ok same resource requested 6 times: one decode, one handle\n");
	test_retain_release(&failures);
	printf("  ok retain / release\n");
	test_cache_expiry(&failures);
	printf("  ok cache ttl expiry\n");
	test_missing_resource(&failures);
	printf("  ok missing resource\n");
	test_failed_decode(&failures);
	printf("  ok failed decode / finalize\n");
	test_placeholder(&failures);
	printf("  ok placeholders\n");
	test_invalid_handles(&failures);
	printf("  ok invalid handles\n");
	test_double_release(&failures);
	printf("  ok double release\n");
	test_shutdown_with_live_resources(&failures);
	printf("  ok shutdown with live resources\n");
	test_limits_and_policies(&failures);
	printf("  ok table full, types, PROD policy, ids, bounded update, cancel\n");
	test_dependencies(&failures);
	printf("  ok dependencies: order, shared dependency, cascade\n");
	test_dependency_cycles(&failures);
	printf("  ok dependency cycles\n");
	test_dependency_depth(&failures);
	printf("  ok dependency depth limit\n");
	test_failed_dependency(&failures);
	printf("  ok failed dependency (degraded / strict)\n");
	test_manifest_dependencies(&failures);
	printf("  ok manifest dependencies\n");
	test_init_errors(&failures);
	printf("  ok init / loader registration errors\n");
	test_error_path_ownership(&failures);
	printf("  ok decode / finalize error paths free what the loader left\n");
	test_release_clock(&failures);
	printf("  ok release stamped with the last update clock (0 before any update)\n");
	test_wrong_manager_handle(&failures);
	printf("  ok handle of another manager\n");
	test_undeclared_dependency_id(&failures);
	printf("  ok dependency on an undeclared id (degraded / strict)\n");
	test_budget_exceeded_by_in_use(&failures);
	printf("  ok budget exceeded by in-use bytes keeps the cache\n");
	test_permanent_entries(&failures);
	printf("  ok permanent entries (LOADED and FAILED) are never released\n");
	test_slot_growth(&failures);
	printf("  ok slot table growth, growth failures, maximum\n");
	test_cache_oldest_unload(&failures);
	printf("  ok cache oldest, unload, memory_of\n");
	if(0 != failures)
	{
		printf("%d resource manager test check(s) FAILED\n", failures);
		return 1;
	}
	printf("All resource manager tests passed\n");
	return 0;
}
