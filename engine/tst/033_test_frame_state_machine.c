/**
 * @file    033_test_frame_state_machine.c
 * @brief   Frame primitives on the fake renderer: state machine (invalid
 *          sequences), command encoder rules, skipped frames, deferred
 *          pipeline build failures, thread check, fault injection and the
 *          zero-allocation gate of the rendered frame path in both modes.
 *
 * @details Linked with the engine objects and tst/fixture/fake_renderer.c
 *          INSTEAD of the Vulkan backend: passes and commands are recorded
 *          as a text trace, so every check asserts what reached the backend
 *          (or that nothing did), not only return codes. Linked with
 *          -Wl,--wrap=malloc,calloc,realloc,free for the allocation gate.
 *
 * @par Français
 *          Primitives de frame sur le faux renderer : séquences invalides,
 *          règles de l'encodeur, frames ignorées, échecs de construction
 *          différés, contrôle de thread, injection de fautes et zéro
 *          allocation dans les deux modes.
 *
 * @note    Abyssal Engine
 */

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api/engine.h"
#include "core/engine_core.h" /* white box: retire queue (deferred destruction) */
#include "fixture/fake_renderer.h"
#include "fixture/frame_test_support.h"

#define STEP_NS 16666667ull

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/* ------------------------------------------------------------------ */
/* Allocation interception (ld --wrap)                                 */
/* ------------------------------------------------------------------ */

/* Accepted exception X3 (docs/audit-globals-and-jumps.md): ld --wrap interposers have the libc signature and no user pointer, so the counters must be file-scope. Test-only, never linked into the engine. */
static volatile int g_counting = 0;
static unsigned long g_alloc_calls = 0;
static unsigned long g_free_calls = 0; /* free() while counting, also counted in g_alloc_calls */

void* __real_malloc(size_t size);
void* __real_calloc(size_t count, size_t size);
void* __real_realloc(void* ptr, size_t size);
void __real_free(void* ptr);


/* Prototypes for ld --wrap interposers (must stay external). / Prototypes des interposeurs --wrap */
void* __wrap_malloc(size_t size);
void* __wrap_calloc(size_t count, size_t size);
void* __wrap_realloc(void* ptr, size_t size);
void __wrap_free(void* ptr);
void* __wrap_malloc(size_t size)
{
	if(g_counting)
		g_alloc_calls++;
	return __real_malloc(size);
}

void* __wrap_calloc(size_t count, size_t size)
{
	if(g_counting)
		g_alloc_calls++;
	return __real_calloc(count, size);
}

void* __wrap_realloc(void* ptr, size_t size)
{
	if(g_counting)
		g_alloc_calls++;
	return __real_realloc(ptr, size);
}

void __wrap_free(void* ptr)
{
	if(g_counting)
	{
		g_alloc_calls++;
		g_free_calls++;
	}
	__real_free(ptr);
}

/* ------------------------------------------------------------------ */
/* World: engine on a fake GPU with four pipelines                     */
/* ------------------------------------------------------------------ */

typedef struct counting_allocator
{
	unsigned long calls, releases;
	size_t live_bytes;
	long live_blocks;
} counting_allocator;

typedef struct world
{
	fake_gpu* gpu;
	abyssal_engine* engine;
	counting_allocator allocator;
	frame_test_pipeline plain_desc, push_desc, shared_desc, attr_desc;
	abyssal_engine_graphics_pipeline plain;   /**< No push range. */
	abyssal_engine_graphics_pipeline push;    /**< {V, 0, 8} + {F, 8, 8}. */
	abyssal_engine_graphics_pipeline shared;  /**< {V|F, 0, 16}. */
	abyssal_engine_graphics_pipeline attr;    /**< One vertex attribute. */
	uint64_t now;
} world;

static void world_descs(world* w)
{
	frame_test_pipeline_init(&(w->plain_desc), 0, 0);
	frame_test_pipeline_init(&(w->push_desc), 2, 0);
	w->push_desc.ranges[0].stage_flags = FT_VERTEX_BIT;
	w->push_desc.ranges[0].offset = 0;
	w->push_desc.ranges[0].size = 8;
	w->push_desc.ranges[1].stage_flags = FT_FRAGMENT_BIT;
	w->push_desc.ranges[1].offset = 8;
	w->push_desc.ranges[1].size = 8;
	frame_test_pipeline_init(&(w->shared_desc), 1, 0);
	w->shared_desc.ranges[0].stage_flags = FT_VERTEX_BIT | FT_FRAGMENT_BIT;
	w->shared_desc.ranges[0].offset = 0;
	w->shared_desc.ranges[0].size = 16;
	frame_test_pipeline_init(&(w->attr_desc), 0, 1);
}

/** Surface host engine with a SURFACE_CREATED 800x600 processed and four pipelines built. */
static void world_open(world* w, int* failures)
{
	abyssal_engine_host host;
	abyssal_engine_config config;
	memset(w, 0, sizeof(*w));
	w->gpu = frame_test_gpu_new();
	world_descs(w);
	frame_test_host(&host, w->gpu);
	abyssal_engine_config_init(&config);
	config.sim_step_ns = STEP_NS;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &(w->engine)) && NULL != w->engine, "create on the fake GPU");
	abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 800, 600);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w->engine, &ev, 1), "SURFACE_CREATED outside a frame");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w->engine, &(w->plain_desc.desc), &(w->plain)), "plain pipeline");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w->engine, &(w->push_desc.desc), &(w->push)), "push pipeline");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w->engine, &(w->shared_desc.desc), &(w->shared)), "shared pipeline");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w->engine, &(w->attr_desc.desc), &(w->attr)), "attribute pipeline");
	CHECK(4u == frame_test_count(w->gpu, "build 0x"), "four pipelines built on the existing swapchain");
	w->now = 1000;
	// First frame (no steps) so later frames are regular / première frame, sans pas
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(w->engine, w->now, NULL, 0, NULL, 0), "warm-up frame");
	fake_gpu_clear_trace(w->gpu);
}

static void world_close(world* w)
{
	abyssal_engine_destroy(w->engine);
	free(w->gpu);
	w->engine = NULL;
	w->gpu = NULL;
}

/** frame_begin + frame_acquire; returns the acquired frame (NULL on failure). */
static abyssal_engine_acquired_frame* world_acquire(world* w, int* failures)
{
	abyssal_engine_acquired_frame* frame = NULL;
	abyssal_engine_frame_skip skip = ABYSSAL_FRAME_SKIP_ERROR;
	w->now += STEP_NS;
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_begin(w->engine, w->now, NULL, 0, NULL, 0), "frame_begin");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_acquire(w->engine, &frame, &skip), "frame_acquire");
	CHECK(ABYSSAL_FRAME_RENDERED == skip && NULL != frame, "frame acquired");
	return frame;
}

/** Text of a float as the fake renderer traces it. */
static void float_hex(float value, char out[19])
{
	uint32_t bits = 0;
	int i = 0;
	memcpy(&bits, &value, sizeof(bits));
	out[0] = '0';
	out[1] = 'x';
	for(i = 0; i < 16; i++)
		out[2 + i] = "0123456789abcdef"[((uint64_t)bits >> (60 - 4 * i)) & 0xFu];
	out[18] = '\0';
}

/* ------------------------------------------------------------------ */
/* 1. Invalid sequences                                                */
/* ------------------------------------------------------------------ */

static void test_invalid_sequences(int* failures)
{
	world w;
	abyssal_engine_acquired_frame* frame = (abyssal_engine_acquired_frame*)1;
	abyssal_engine_frame_skip skip = ABYSSAL_FRAME_RENDERED;
	abyssal_engine_frame_stats stats;
	abyssal_engine_cmd* cmd = NULL;
	abyssal_engine_cmd* nested = (abyssal_engine_cmd*)1;
	abyssal_engine_graphics_pipeline created = { 77 };
	world_open(&w, failures);

	/* Outside a frame */
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_frame_acquire(w.engine, &frame, &skip), "acquire without begin refused");
	CHECK(NULL == frame && ABYSSAL_FRAME_SKIP_ERROR == skip, "refused acquire: frame NULL, skip ERROR");
	memset(&stats, 0xAB, sizeof(stats));
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)), "frame_end without begin refused");
	CHECK(0xABu == ((unsigned char*)&stats)[0] && 0xABu == ((unsigned char*)&stats)[sizeof(stats) - 1u], "refused frame_end leaves stats untouched");
	CHECK(0u == w.gpu->trace_length, "refused calls reach no GPU function");
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_last_error(w.engine).code, "refusal recorded as last error");

	/* Inside a frame (UPDATING) */
	w.now += STEP_NS;
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_begin(w.engine, w.now, NULL, 0, NULL, 0), "frame_begin");
	size_t mark = w.gpu->trace_length;
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_frame_begin(w.engine, w.now, NULL, 0, NULL, 0), "frame_begin twice refused");
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_handle_events(w.engine, NULL, 0), "handle_events inside a frame refused");
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_step(w.engine, NULL, 0), "step inside a frame refused");
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_frame(w.engine, w.now, NULL, 0, NULL, 0), "engine-driven frame inside an open frame refused");
	CHECK(mark == w.gpu->trace_length, "refusals inside a frame reach no GPU function");

	/* ACQUIRED */
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_acquire(w.engine, &frame, &skip) && NULL != frame, "acquire");
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_frame_acquire(w.engine, &frame, &skip) && NULL == frame, "second acquire refused");
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_create_graphics_pipeline(w.engine, &(w.plain_desc.desc), &created) && 0u == created.id,
	      "create_graphics_pipeline during an acquired frame refused, out {0}");
	// Deferred destruction (S3): destroy is allowed in every frame state, the handle is stale at once
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, w.plain), "destroy during an acquired frame deferred (allowed)");
	CHECK(GRAPHICS_PIPELINE_HANDLE_EXCEPTION == abyssal_engine_graphics_pipeline_status(w.engine, w.plain)
	      && 1u == w.engine->retire.count && 0u == frame_test_count(w.gpu, "release 0x"), "handle stale, release queued");
	frame = NULL;
	(void)abyssal_engine_frame_acquire(w.engine, &frame, &skip); /* refused, frame stays NULL */
	CHECK(NULL == frame, "refused acquire gives no frame");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_pass_begin(NULL, NULL, &cmd), "pass_begin NULL frame");
	CHECK(NULL_POINTER_EXCEPTION == abyssal_engine_pass_end(NULL), "pass_end NULL encoder");
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)), "frame_end returns the first refusal of the frame");
	CHECK(1u == stats.rendered && 1u == stats.passes, "the frame was still presented (default pass)");
	world_close(&w);

	/* Passes: nested, pass_end twice, command after pass_end, stale frame */
	world_open(&w, failures);
	frame = world_acquire(&w, failures);
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd) && NULL != cmd, "pass_begin");
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_pass_begin(frame, NULL, &nested) && NULL == nested, "nested pass_begin refused, cmd NULL");
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_end(cmd), "pass_end");
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_pass_end(cmd), "pass_end twice refused");
	mark = w.gpu->trace_length;
	abyssal_engine_cmd_bind_pipeline(cmd, w.plain);
	abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
	CHECK(mark == w.gpu->trace_length, "commands after pass_end reach no GPU function");
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)), "frame_end reports the misuse");
	CHECK(1u == frame_test_count(w.gpu, "pass_begin") && 0u == frame_test_count(w.gpu, "draw"), "one pass, no draw recorded");
	CHECK(0u == stats.commands, "stale commands are not counted as commands of a pass");
	mark = w.gpu->trace_length;
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_pass_begin(frame, NULL, &cmd) && NULL == cmd, "pass_begin on an ended frame refused");
	abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0); /* NULL encoder: no effect */
	CHECK(mark == w.gpu->trace_length, "stale frame reaches no GPU function");
	uint32_t width = 9, height = 9;
	abyssal_engine_frame_extent(frame, &width, &height);
	CHECK(0u == width && 0u == height, "extent of an ended frame is 0x0");

	/* The engine stays usable */
	frame = world_acquire(&w, failures);
	abyssal_engine_frame_extent(frame, &width, &height);
	CHECK(800u == width && 600u == height, "extent of the acquired image");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)) && 1u == stats.rendered, "clean frame after the misuses");
	world_close(&w);
	printf("  ok invalid sequences\n");
}

/* ------------------------------------------------------------------ */
/* 2. A valid pass: exact backend trace and statistics                  */
/* ------------------------------------------------------------------ */

static void test_valid_pass_trace(int* failures)
{
	world w;
	abyssal_engine_cmd* cmd = NULL;
	abyssal_engine_frame_stats stats;
	const float push_v[2] = { 1.5f, 2.0f };
	const float push_f[2] = { -1.0f, 0.25f };
	abyssal_engine_color_target target;
	abyssal_engine_pass_desc pass;
	char c[4][19], v[4][19], d[4][19], expected[2048], tag[19];
	world_open(&w, failures);

	memset(&target, 0, sizeof(target));
	target.load = ABYSSAL_LOAD_CLEAR;
	target.store = ABYSSAL_STORE_KEEP;
	target.clear[0] = 0.1f;
	target.clear[1] = 0.2f;
	target.clear[2] = 0.3f;
	target.clear[3] = 1.0f;
	memset(&pass, 0, sizeof(pass));
	pass.colors = &target;
	pass.color_count = 1;

	abyssal_engine_acquired_frame* frame = world_acquire(&w, failures);
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, &pass, &cmd), "pass_begin with a clear colour");
	abyssal_engine_cmd_bind_pipeline(cmd, w.push);
	abyssal_engine_cmd_push_constants(cmd, FT_VERTEX_BIT, 0, 8, push_v);
	abyssal_engine_cmd_push_constants(cmd, FT_FRAGMENT_BIT, 8, 8, push_f);
	abyssal_engine_cmd_set_viewport(cmd, 10.0f, 20.0f, 100.0f, 50.0f);
	abyssal_engine_cmd_set_scissor(cmd, 1, 2, 3, 4);
	abyssal_engine_cmd_draw(cmd, 3, 2, 1, 5);
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_end(cmd), "pass_end: no command error");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)), "frame_end");

	for(int i = 0; i < 4; i++)
		float_hex(target.clear[i], c[i]);
	float_hex(0.0f, d[0]);
	float_hex(0.0f, d[1]);
	float_hex(800.0f, d[2]);
	float_hex(600.0f, d[3]);
	float_hex(10.0f, v[0]);
	float_hex(20.0f, v[1]);
	float_hex(100.0f, v[2]);
	float_hex(50.0f, v[3]);
	snprintf(tag, sizeof(tag), "0x%016llx", (unsigned long long)w.push.id);
	const unsigned char* pv = (const unsigned char*)push_v;
	const unsigned char* pf = (const unsigned char*)push_f;
	char pvx[17], pfx[17];
	for(int i = 0; i < 8; i++)
	{
		snprintf(pvx + 2 * i, 3, "%02x", pv[i]);
		snprintf(pfx + 2 * i, 3, "%02x", pf[i]);
	}
	snprintf(expected, sizeof(expected),
	         "wait\nacquire 800x600\n"
	         "pass_begin %s %s %s %s\nviewport %s %s %s %s\nscissor 0 0 800 600\n"
	         "bind %s\npush %s stages=1 offset=0 size=8 data=%s\npush %s stages=2 offset=8 size=8 data=%s\n"
	         "viewport %s %s %s %s\nscissor 1 2 3 4\ndraw 3 2 1 5\npass_end\nsubmit_present\n",
	         c[0], c[1], c[2], c[3], d[0], d[1], d[2], d[3], tag, tag, pvx, tag, pfx, v[0], v[1], v[2], v[3]);
	CHECK(0 == strcmp(expected, w.gpu->trace), "backend trace of the pass is exactly the commands given");
	if(0 != strcmp(expected, w.gpu->trace))
		fprintf(stderr, "--- expected\n%s--- got\n%s---\n", expected, w.gpu->trace);
	CHECK(1u == stats.rendered && 1u == stats.has_surface && ABYSSAL_FRAME_RENDERED == stats.skip_reason, "stats: rendered, surface, not skipped");
	CHECK(1u == stats.passes && 6u == stats.commands && RETURN_SUCCESS == stats.command_error, "stats: 1 pass, 6 commands, no error");
	CHECK(RETURN_SUCCESS == stats.pipeline_failure && 0u == stats.failed_pipeline.id, "stats: no pipeline failure");
	world_close(&w);
	printf("  ok valid pass trace\n");
}

/* ------------------------------------------------------------------ */
/* 3. Command encoder rules (first error kept, following commands void) */
/* ------------------------------------------------------------------ */

typedef enum { OP_BIND, OP_PUSH, OP_VIEWPORT, OP_SCISSOR, OP_DRAW } op_kind;

typedef struct op
{
	op_kind kind;
	int pipeline;           /**< 0 none {0}, 1 plain, 2 push, 3 shared, 4 attr, 5 stale. */
	uint32_t stages, offset, size;
	int null_data;
	float f[4];
	int32_t i[2];
	uint32_t u[2];
} op;

typedef struct encoder_case
{
	const char* name;
	op ops[4];
	uint32_t op_count;
	abyssal_engine_status expected;
	uint32_t error_index;
} encoder_case;

static abyssal_engine_graphics_pipeline pick(const world* w, int which, abyssal_engine_graphics_pipeline stale)
{
	abyssal_engine_graphics_pipeline none = { 0 };
	switch(which)
	{
	case 1: return w->plain;
	case 2: return w->push;
	case 3: return w->shared;
	case 4: return w->attr;
	case 5: return stale;
	default: return none;
	}
}

static void run_op(const world* w, abyssal_engine_cmd* cmd, const op* o, abyssal_engine_graphics_pipeline stale)
{
	const uint32_t data[32] = { 0 };
	switch(o->kind)
	{
	case OP_BIND: abyssal_engine_cmd_bind_pipeline(cmd, pick(w, o->pipeline, stale)); break;
	case OP_PUSH: abyssal_engine_cmd_push_constants(cmd, o->stages, o->offset, o->size, o->null_data ? NULL : data); break;
	case OP_VIEWPORT: abyssal_engine_cmd_set_viewport(cmd, o->f[0], o->f[1], o->f[2], o->f[3]); break;
	case OP_SCISSOR: abyssal_engine_cmd_set_scissor(cmd, o->i[0], o->i[1], o->u[0], o->u[1]); break;
	case OP_DRAW: abyssal_engine_cmd_draw(cmd, o->u[0], o->u[1], 0, 0); break;
	}
}

#define BIND(p)              { OP_BIND, (p), 0, 0, 0, 0, { 0 }, { 0 }, { 0 } }
#define PUSH(s, o, n)        { OP_PUSH, 0, (s), (o), (n), 0, { 0 }, { 0 }, { 0 } }
#define PUSH_NULL(s, o, n)   { OP_PUSH, 0, (s), (o), (n), 1, { 0 }, { 0 }, { 0 } }
#define VIEWPORT(a, b, c, d) { OP_VIEWPORT, 0, 0, 0, 0, 0, { (a), (b), (c), (d) }, { 0 }, { 0 } }
#define SCISSOR(a, b, c, d)  { OP_SCISSOR, 0, 0, 0, 0, 0, { 0 }, { (a), (b) }, { (c), (d) } }
#define DRAW(v, n)           { OP_DRAW, 0, 0, 0, 0, 0, { 0 }, { 0 }, { (v), (n) } }

static void test_encoder_rules(int* failures)
{
	const uint32_t V = FT_VERTEX_BIT, F = FT_FRAGMENT_BIT;
	const uint32_t COMPUTE = ABYSSAL_SHADER_STAGE_BIT(ABYSSAL_SHADER_STAGE_COMPUTE);
	const encoder_case cases[] = {
		{ "bind {0}",                       { BIND(0), DRAW(3, 1) }, 2, GRAPHICS_PIPELINE_HANDLE_EXCEPTION, 0 },
		{ "bind stale handle",              { BIND(5), DRAW(3, 1) }, 2, GRAPHICS_PIPELINE_HANDLE_EXCEPTION, 0 },
		{ "push without pipeline",          { PUSH(V, 0, 8) }, 1, GRAPHICS_COMMAND_EXCEPTION, 0 },
		{ "draw without pipeline",          { DRAW(3, 1), BIND(1), DRAW(3, 1) }, 3, GRAPHICS_COMMAND_EXCEPTION, 0 },
		{ "draw with attributes, no vertex buffer", { BIND(4), DRAW(3, 1), BIND(1), DRAW(3, 1) }, 4, GRAPHICS_VERTEX_BINDING_EXCEPTION, 1 },
		{ "push byte of another stage",     { BIND(2), PUSH(V, 8, 4), DRAW(3, 1) }, 3, GRAPHICS_COMMAND_EXCEPTION, 1 },
		{ "push stage outside its range",   { BIND(2), PUSH(V | F, 0, 8) }, 2, GRAPHICS_COMMAND_EXCEPTION, 1 },
		{ "push past the layout",           { BIND(2), PUSH(V, 0, 12) }, 2, GRAPHICS_COMMAND_EXCEPTION, 1 },
		{ "push overlapping range unnamed", { BIND(3), PUSH(V, 0, 4) }, 2, GRAPHICS_COMMAND_EXCEPTION, 1 },
		{ "push size 0",                    { BIND(3), PUSH(V | F, 0, 0) }, 2, GRAPHICS_COMMAND_EXCEPTION, 1 },
		{ "push offset not multiple of 4",  { BIND(3), PUSH(V | F, 2, 4) }, 2, GRAPHICS_COMMAND_EXCEPTION, 1 },
		{ "push size not multiple of 4",    { BIND(3), PUSH(V | F, 0, 6) }, 2, GRAPHICS_COMMAND_EXCEPTION, 1 },
		{ "push beyond 128 bytes",          { BIND(3), PUSH(V | F, 124, 8) }, 2, GRAPHICS_COMMAND_EXCEPTION, 1 },
		{ "push stage mask 0",              { BIND(3), PUSH(0, 0, 4) }, 2, GRAPHICS_COMMAND_EXCEPTION, 1 },
		{ "push unsupported stage",         { BIND(3), PUSH(V | F | COMPUTE, 0, 4) }, 2, GRAPHICS_COMMAND_EXCEPTION, 1 },
		{ "push stage bit out of range",    { BIND(3), PUSH(V | F | (1u << 12), 0, 4) }, 2, GRAPHICS_COMMAND_EXCEPTION, 1 },
		{ "push NULL data",                 { BIND(3), PUSH_NULL(V | F, 0, 4) }, 2, GRAPHICS_COMMAND_EXCEPTION, 1 },
		{ "viewport width 0",               { VIEWPORT(0, 0, 0, 10) }, 1, GRAPHICS_COMMAND_EXCEPTION, 0 },
		{ "viewport negative height",       { VIEWPORT(0, 0, 10, -10) }, 1, GRAPHICS_COMMAND_EXCEPTION, 0 },
		{ "viewport NaN",                   { VIEWPORT(NAN, 0, 10, 10) }, 1, GRAPHICS_COMMAND_EXCEPTION, 0 },
		{ "viewport infinite",              { VIEWPORT(0, 0, INFINITY, 10) }, 1, GRAPHICS_COMMAND_EXCEPTION, 0 },
		{ "scissor negative x",             { SCISSOR(-1, 0, 10, 10) }, 1, GRAPHICS_COMMAND_EXCEPTION, 0 },
		{ "scissor negative y",             { SCISSOR(0, -1, 10, 10) }, 1, GRAPHICS_COMMAND_EXCEPTION, 0 },
		{ "scissor x + width overflow",     { SCISSOR(2, 0, 0x7FFFFFFEu, 10) }, 1, GRAPHICS_COMMAND_EXCEPTION, 0 },
		{ "valid: shared push named fully", { BIND(3), PUSH(V | F, 0, 16), DRAW(3, 1) }, 3, RETURN_SUCCESS, 0 },
		{ "valid: draw count 0",            { BIND(1), DRAW(0, 1), DRAW(3, 0) }, 3, RETURN_SUCCESS, 0 },
		{ "valid: scissor at the limit",    { SCISSOR(1, 0, 0x7FFFFFFEu, 10) }, 1, RETURN_SUCCESS, 0 },
	};
	const size_t count = sizeof(cases) / sizeof(cases[0]);
	size_t k = 0;
	world w;
	abyssal_engine_graphics_pipeline stale = { 0 };
	world_open(&w, failures);
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w.engine, &(w.plain_desc.desc), &stale), "stale pipeline created");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, stale), "stale pipeline destroyed");

	for(k = 0; k < count; k++)
	{
		const encoder_case* c = &(cases[k]);
		abyssal_engine_cmd* cmd = NULL;
		abyssal_engine_frame_stats stats;
		char msg[160];
		abyssal_engine_acquired_frame* frame = world_acquire(&w, failures);
		fake_gpu_clear_trace(w.gpu);
		CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd), "pass_begin");
		const size_t after_begin = w.gpu->trace_length;
		uint32_t i = 0;
		for(i = 0; i < c->op_count; i++)
			run_op(&w, cmd, &(c->ops[i]), stale);
		const abyssal_engine_status pass_status = abyssal_engine_pass_end(cmd);
		const abyssal_engine_status frame_status = abyssal_engine_frame_end(w.engine, &stats, sizeof(stats));
		snprintf(msg, sizeof(msg), "%s: pass_end status", c->name);
		CHECK(c->expected == pass_status, msg);
		snprintf(msg, sizeof(msg), "%s: frame_end status", c->name);
		CHECK(c->expected == frame_status, msg);
		snprintf(msg, sizeof(msg), "%s: stats error, index, count", c->name);
		CHECK(c->expected == stats.command_error && c->op_count == stats.commands
		      && (RETURN_SUCCESS == c->expected ? 0u : c->error_index) == stats.command_error_index, msg);
		/* Backend lines between pass_begin (+ default viewport/scissor) and pass_end */
		const char* recorded = w.gpu->trace + after_begin;
		const char* end = strstr(recorded, "pass_end\n");
		size_t lines = 0;
		const char* p = recorded;
		while(NULL != end && p < end && NULL != (p = strchr(p, '\n')) && p < end)
		{
			lines++;
			p++;
		}
		/* Expected recorded commands: the valid ones before the first error (draw of count 0 records nothing) */
		uint32_t expected_lines = 0;
		const uint32_t stop = (RETURN_SUCCESS == c->expected) ? c->op_count : c->error_index;
		for(i = 0; i < stop; i++)
			if(!(OP_DRAW == c->ops[i].kind && (0u == c->ops[i].u[0] || 0u == c->ops[i].u[1])))
				expected_lines++;
		snprintf(msg, sizeof(msg), "%s: only the commands before the first error reach the backend (%zu lines)", c->name, lines);
		CHECK(expected_lines == lines, msg);
		snprintf(msg, sizeof(msg), "%s: frame still presented", c->name);
		CHECK(1u == stats.rendered && 1u == frame_test_count(w.gpu, "submit_present"), msg);
	}

	/* The error of a pass does not leak into the next pass; frame_end keeps the first one */
	{
		abyssal_engine_cmd* cmd = NULL;
		abyssal_engine_frame_stats stats;
		abyssal_engine_acquired_frame* frame = world_acquire(&w, failures);
		CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd), "pass 1");
		abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
		CHECK(GRAPHICS_COMMAND_EXCEPTION == abyssal_engine_pass_end(cmd), "pass 1 fails");
		CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd), "pass 2");
		abyssal_engine_cmd_bind_pipeline(cmd, w.plain);
		abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
		CHECK(RETURN_SUCCESS == abyssal_engine_pass_end(cmd), "pass 2 clean");
		CHECK(GRAPHICS_COMMAND_EXCEPTION == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)), "frame_end: first error of the frame");
		CHECK(2u == stats.passes && 3u == stats.commands && 0u == stats.command_error_index, "two passes, three commands, error at 0");
		CHECK(1u == frame_test_count(w.gpu, "draw 3 1 0 0"), "the draw of pass 2 was recorded");
	}
	world_close(&w);
	printf("  ok command encoder rules (%zu cases)\n", count);
}

/* ------------------------------------------------------------------ */
/* 4. Default pass, pass left open, pass descriptions                  */
/* ------------------------------------------------------------------ */

static void test_passes(int* failures)
{
	world w;
	abyssal_engine_frame_stats stats;
	abyssal_engine_cmd* cmd = NULL;
	world_open(&w, failures);

	(void)world_acquire(&w, failures);
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)), "frame without a pass");
	CHECK(1u == frame_test_count(w.gpu, "pass_begin 0x0000000000000000 0x0000000000000000 0x0000000000000000 0x000000003f800000\n"),
	      "default pass clears to opaque black");
	CHECK(NULL != strstr(w.gpu->trace, "pass_end\nsubmit_present\n") && 1u == stats.passes && 1u == stats.rendered, "default pass ended before submit");

	fake_gpu_clear_trace(w.gpu);
	abyssal_engine_acquired_frame* frame = world_acquire(&w, failures);
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd), "pass_begin");
	abyssal_engine_cmd_bind_pipeline(cmd, w.plain);
	CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)), "pass left open: frame_end reports it");
	CHECK(NULL != strstr(w.gpu->trace, "pass_end\nsubmit_present\n") && 1u == stats.rendered, "pass closed by frame_end, frame presented");
	abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
	CHECK(0u == frame_test_count(w.gpu, "draw"), "encoder closed by frame_end");

	/* Pass descriptions refused by pass_begin (API v14 rules; nothing recorded, frame_end returns it) */
	abyssal_engine_color_target good;
	memset(&good, 0, sizeof(good));
	good.load = ABYSSAL_LOAD_CLEAR;
	good.store = ABYSSAL_STORE_KEEP;
	abyssal_engine_color_target bad[3];
	for(int i = 0; i < 3; i++)
		bad[i] = good;
	bad[0].texture.id = 5;                         /* no such texture */
	bad[1].store = ABYSSAL_STORE_DONT_CARE;        /* the presented image must be stored */
	bad[2].load = (abyssal_engine_load_op)7;       /* unknown operation */
	abyssal_engine_color_target two[2] = { good, good }; /* the swapchain image named twice */
	abyssal_engine_depth_target depth;
	memset(&depth, 0, sizeof(depth));            /* depth { 0 }: the swapchain is never a depth target */
	const abyssal_engine_status expected[7] = { RESOURCE_INVALID_HANDLE_EXCEPTION, GRAPHICS_PASS_EXCEPTION, GRAPHICS_PASS_EXCEPTION,
	                                            GRAPHICS_PASS_EXCEPTION, GRAPHICS_PASS_EXCEPTION, GRAPHICS_PASS_EXCEPTION,
	                                            GRAPHICS_PASS_EXCEPTION };
	abyssal_engine_pass_desc pass;
	for(int i = 0; i < 7; i++)
	{
		memset(&pass, 0, sizeof(pass));
		pass.colors = &good;
		pass.color_count = 1;
		if(i < 3)
			pass.colors = &(bad[i]);
		else if(3 == i)
			pass.colors = NULL;
		else if(4 == i)
		{
			pass.colors = two;
			pass.color_count = 2;
		}
		else if(5 == i)
			pass.depth = &depth;
		else
			pass.color_count = 0; /* no target at all */
		fake_gpu_clear_trace(w.gpu);
		frame = world_acquire(&w, failures);
		cmd = (abyssal_engine_cmd*)1;
		size_t mark = w.gpu->trace_length;
		CHECK(expected[i] == abyssal_engine_pass_begin(frame, &pass, &cmd) && NULL == cmd, "invalid pass description refused with its status");
		CHECK(mark == w.gpu->trace_length, "refused pass records nothing");
		CHECK(expected[i] == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)), "frame_end returns the pass refusal");
		CHECK(1u == stats.passes, "only the default pass was recorded");
	}

	/* KEEP / DONT_CARE on the swapchain image are accepted since API v14 (application pass on the swapchain) */
	for(int i = 0; i < 2; i++)
	{
		abyssal_engine_color_target target = good;
		target.load = (0 == i) ? ABYSSAL_LOAD_KEEP : ABYSSAL_LOAD_DONT_CARE;
		memset(&pass, 0, sizeof(pass));
		pass.colors = &target;
		pass.color_count = 1;
		fake_gpu_clear_trace(w.gpu);
		frame = world_acquire(&w, failures);
		CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, &pass, &cmd) && NULL != cmd, "swapchain pass with KEEP / DONT_CARE accepted");
		CHECK(RETURN_SUCCESS == abyssal_engine_pass_end(cmd), "pass_end");
		CHECK(RETURN_SUCCESS == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)) && 1u == stats.passes && 1u == stats.rendered,
		      "one application pass on the swapchain image, no default pass added");
		CHECK(1u == frame_test_count(w.gpu, "pass_targets 1 ") && 0u == frame_test_count(w.gpu, "pass_begin "),
		      "recorded as an application pass on the swapchain image");
	}
	world_close(&w);
	printf("  ok default pass, pass left open, pass descriptions\n");
}

/* ------------------------------------------------------------------ */
/* 5. Skipped frames                                                   */
/* ------------------------------------------------------------------ */

static abyssal_engine_frame_skip begin_acquire_end(world* w, abyssal_engine_status* end_status, abyssal_engine_status* acquire_status,
                                                   abyssal_engine_frame_stats* stats, const abyssal_engine_event* ev, uint32_t n)
{
	abyssal_engine_acquired_frame* frame = NULL;
	abyssal_engine_frame_skip skip = ABYSSAL_FRAME_RENDERED;
	w->now += STEP_NS;
	(void)abyssal_engine_frame_begin(w->engine, w->now, ev, n, NULL, 0);
	*acquire_status = abyssal_engine_frame_acquire(w->engine, &frame, &skip);
	if(ABYSSAL_FRAME_RENDERED != skip && NULL != frame)
		skip = (abyssal_engine_frame_skip)99; /* a skipped frame must give no frame */
	*end_status = abyssal_engine_frame_end(w->engine, stats, sizeof(*stats));
	return skip;
}

static void test_skipped_frames(int* failures)
{
	world w;
	abyssal_engine_frame_stats stats;
	abyssal_engine_status end = RETURN_ERROR, acq = RETURN_ERROR;
	abyssal_engine_host host;
	abyssal_engine_config config;

	/* Headless host */
	memset(&w, 0, sizeof(w));
	frame_test_host(&host, NULL);
	abyssal_engine_config_init(&config);
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &(w.engine)), "headless create");
	CHECK(ABYSSAL_FRAME_SKIP_HEADLESS == begin_acquire_end(&w, &end, &acq, &stats, NULL, 0) && RETURN_SUCCESS == end && RETURN_SUCCESS == acq,
	      "headless: SKIP_HEADLESS, no error");
	CHECK(ABYSSAL_FRAME_SKIP_HEADLESS == stats.skip_reason && 0u == stats.rendered && 0u == stats.passes, "headless stats");
	abyssal_engine_destroy(w.engine);

	/* Surface host before SURFACE_CREATED */
	memset(&w, 0, sizeof(w));
	w.gpu = frame_test_gpu_new();
	frame_test_host(&host, w.gpu);
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &(w.engine)), "surface host create");
	CHECK(ABYSSAL_FRAME_SKIP_NO_SURFACE == begin_acquire_end(&w, &end, &acq, &stats, NULL, 0) && RETURN_SUCCESS == end,
	      "before SURFACE_CREATED: SKIP_NO_SURFACE");
	CHECK(ABYSSAL_FRAME_SKIP_NO_SURFACE == stats.skip_reason && 0u == stats.has_surface, "no-surface stats");
	world_close(&w);

	world_open(&w, failures);
	abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_RESIZED, 0, 0);
	CHECK(ABYSSAL_FRAME_SKIP_MINIMIZED == begin_acquire_end(&w, &end, &acq, &stats, &ev, 1) && RETURN_SUCCESS == end, "0x0: SKIP_MINIMIZED");
	CHECK(1u == stats.surface_changed && ABYSSAL_FRAME_SKIP_MINIMIZED == stats.skip_reason && 0u == stats.rendered, "minimized stats");
	ev = frame_test_event(ABYSSAL_EV_SURFACE_RESIZED, 640, 480);
	fake_gpu_clear_trace(w.gpu);
	CHECK(ABYSSAL_FRAME_RENDERED == begin_acquire_end(&w, &end, &acq, &stats, &ev, 1) && RETURN_SUCCESS == end, "restored: rendered");
	CHECK(1u == frame_test_count(w.gpu, "acquire 640x480"), "restored size acquired");

	w.gpu->acquire_out_of_date = 1;
	CHECK(ABYSSAL_FRAME_SKIP_SWAPCHAIN_RECREATED == begin_acquire_end(&w, &end, &acq, &stats, NULL, 0) && RETURN_SUCCESS == end,
	      "OUT_OF_DATE: SKIP_SWAPCHAIN_RECREATED, no error");
	CHECK(1u == stats.surface_changed && 0u == stats.rendered && 1u == stats.has_surface, "recreated stats");

	w.gpu->acquire_error = GRAPHICS_SURFACE_EXCEPTION;
	CHECK(ABYSSAL_FRAME_SKIP_ERROR == begin_acquire_end(&w, &end, &acq, &stats, NULL, 0), "acquire error: SKIP_ERROR");
	CHECK(GRAPHICS_SURFACE_EXCEPTION == acq && GRAPHICS_SURFACE_EXCEPTION == end, "acquire error returned by acquire and frame_end");
	CHECK(ABYSSAL_FRAME_SKIP_ERROR == stats.skip_reason && 0u == stats.rendered, "error stats");
	CHECK(0u == stats.has_surface, "surface lost: swapchain and surface destroyed (device kept)");
	CHECK(ABYSSAL_FRAME_SKIP_NO_SURFACE == begin_acquire_end(&w, &end, &acq, &stats, NULL, 0) && RETURN_SUCCESS == end,
	      "after a surface loss: SKIP_NO_SURFACE without error");

	w.gpu->acquire_suboptimal = 1;
	ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 640, 480);
	fake_gpu_clear_trace(w.gpu);
	CHECK(ABYSSAL_FRAME_RENDERED == begin_acquire_end(&w, &end, &acq, &stats, &ev, 1) && RETURN_SUCCESS == end, "SUBOPTIMAL: rendered");
	CHECK(1u == stats.rendered && 1u == stats.surface_changed && 1u == frame_test_count(w.gpu, "recreate_after_present"),
	      "SUBOPTIMAL: presented then recreated");

	w.now += STEP_NS;
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_begin(w.engine, w.now, NULL, 0, NULL, 0), "begin without acquire");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)) && ABYSSAL_FRAME_SKIP_NOT_ACQUIRED == stats.skip_reason
	      && 0u == stats.rendered && 0u == stats.passes, "frame_end without acquire: SKIP_NOT_ACQUIRED");
	world_close(&w);
	printf("  ok skipped frames (headless, no surface, minimized, recreated, error, not acquired)\n");
}

/* ------------------------------------------------------------------ */
/* 6. Pipeline built later that fails: stats, status, unbuilt binding  */
/* ------------------------------------------------------------------ */

static void test_deferred_build_failure(int* failures)
{
	world w;
	abyssal_engine_host host;
	abyssal_engine_config config;
	abyssal_engine_frame_stats stats;
	abyssal_engine_graphics_pipeline good = { 0 }, bad = { 0 }, now_bad = { 7 };
	memset(&w, 0, sizeof(w));
	w.gpu = frame_test_gpu_new();
	world_descs(&w);
	frame_test_host(&host, w.gpu);
	abyssal_engine_config_init(&config);
	config.sim_step_ns = STEP_NS;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &(w.engine)), "create");
	/* Registered without a swapchain: built with the first one; the list builds the newest first */
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w.engine, &(w.plain_desc.desc), &good), "good pipeline before the surface");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w.engine, &(w.plain_desc.desc), &bad), "bad pipeline before the surface");
	w.gpu->fail_builds = 1;
	abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 320, 200);
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(w.engine, 1000, &ev, 1, &stats, sizeof(stats)), "the frame that builds them succeeds");
	CHECK(GRAPHICS_SHADER_EXCEPTION == stats.pipeline_failure && bad.id == stats.failed_pipeline.id, "failure reported in the stats with its handle");
	CHECK(1u == stats.rendered, "frame rendered anyway");
	CHECK(GRAPHICS_SHADER_EXCEPTION == abyssal_engine_last_error(w.engine).code, "failure in last_error");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(w.engine, 2000, NULL, 0, &stats, sizeof(stats)) && RETURN_SUCCESS == stats.pipeline_failure
	      && 0u == stats.failed_pipeline.id, "reported once");
	CHECK(GRAPHICS_SHADER_EXCEPTION == abyssal_engine_graphics_pipeline_status(w.engine, bad), "status of the failed pipeline");
	CHECK(RETURN_SUCCESS == abyssal_engine_graphics_pipeline_status(w.engine, good), "status of the built pipeline");
	CHECK(GRAPHICS_PIPELINE_HANDLE_EXCEPTION == abyssal_engine_graphics_pipeline_status(w.engine, now_bad), "status of an invalid handle");

	w.now = 3000;
	abyssal_engine_cmd* cmd = NULL;
	abyssal_engine_acquired_frame* frame = world_acquire(&w, failures);
	fake_gpu_clear_trace(w.gpu);
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd), "pass");
	abyssal_engine_cmd_bind_pipeline(cmd, bad);
	abyssal_engine_cmd_bind_pipeline(cmd, good);
	CHECK(GRAPHICS_PIPELINE_UNBUILT_EXCEPTION == abyssal_engine_pass_end(cmd), "binding the unbuilt pipeline: UNBUILT");
	CHECK(GRAPHICS_PIPELINE_UNBUILT_EXCEPTION == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)), "returned by frame_end");
	CHECK(0u == frame_test_count(w.gpu, "bind "), "nothing bound");

	/* Build failure while the swapchain exists: create fails, nothing kept */
	w.gpu->fail_builds = 1;
	CHECK(GRAPHICS_SHADER_EXCEPTION == abyssal_engine_create_graphics_pipeline(w.engine, &(w.plain_desc.desc), &now_bad) && 0u == now_bad.id,
	      "immediate build failure: create fails, out {0}");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, bad), "failed pipeline destroyable");
	CHECK(GRAPHICS_PIPELINE_HANDLE_EXCEPTION == abyssal_engine_graphics_pipeline_status(w.engine, bad), "destroyed handle is stale");
	world_close(&w);
	printf("  ok deferred pipeline build failure\n");
}

/* ------------------------------------------------------------------ */
/* 7. Thread contract (debug check through host.thread_id)              */
/* ------------------------------------------------------------------ */

/** Thread context stored right after the fake_gpu in one block (host.user is the fake_gpu). */
typedef struct thread_ctx
{
	uint64_t current;   /**< Identifier the "calling thread" reports. */
	unsigned calls;     /**< thread_id calls. */
} thread_ctx;

static uint64_t ctx_thread_id(void* user)
{
	/* host.user is the fake_gpu; the thread context follows it in the same block */
	thread_ctx* ctx = (thread_ctx*)((fake_gpu*)user + 1);
	ctx->calls++;
	return ctx->current;
}

static void test_thread_check(int* failures)
{
	for(int debug = 0; debug < 2; debug++)
	{
		abyssal_engine_host host;
		abyssal_engine_config config;
		abyssal_engine* engine = NULL;
		abyssal_engine_frame_stats stats;
		abyssal_engine_graphics_pipeline p = { 0 };
		frame_test_pipeline desc;
		/* One block: fake_gpu followed by the thread context */
		void* block = calloc(1u, sizeof(fake_gpu) + sizeof(thread_ctx));
		thread_ctx* ctx = (thread_ctx*)((fake_gpu*)block + 1);
		ctx->current = 11;
		frame_test_host(&host, (fake_gpu*)block);
		host.thread_id = ctx_thread_id;
		abyssal_engine_config_init(&config);
		config.settings.debug = debug;
		frame_test_pipeline_init(&desc, 0, 0);
		CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &engine), "create");
		abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 64);
		CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(engine, &ev, 1), "surface on the engine thread");
		CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(engine, &(desc.desc), &p), "pipeline on the engine thread");
		ctx->current = 22; /* another thread */
		const abyssal_engine_status expected = debug ? ENGINE_THREAD_EXCEPTION : RETURN_SUCCESS;
		abyssal_engine_graphics_pipeline q = { 0 };
		CHECK(expected == abyssal_engine_create_graphics_pipeline(engine, &(desc.desc), &q), "create_graphics_pipeline from another thread");
		CHECK(expected == abyssal_engine_handle_events(engine, NULL, 0), "handle_events from another thread");
		CHECK(expected == abyssal_engine_frame(engine, 1000, NULL, 0, &stats, sizeof(stats)), "frame from another thread");
		uint8_t lost = 7u;
		CHECK(expected == abyssal_engine_get_device_lost(engine, &lost) && (debug ? 7u : 0u) == lost,
		      "get_device_lost from another thread (API v16)");
		if(debug)
		{
			/* A command from another thread inside a pass */
			abyssal_engine_acquired_frame* frame = NULL;
			abyssal_engine_frame_skip skip;
			abyssal_engine_cmd* cmd = NULL;
			ctx->current = 11;
			CHECK(RETURN_SUCCESS == abyssal_engine_frame_begin(engine, 2000, NULL, 0, NULL, 0), "begin");
			CHECK(RETURN_SUCCESS == abyssal_engine_frame_acquire(engine, &frame, &skip), "acquire");
			CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd), "pass");
			ctx->current = 22;
			abyssal_engine_cmd_bind_pipeline(cmd, p);
			CHECK(ENGINE_THREAD_EXCEPTION == abyssal_engine_pass_end(cmd), "pass_end from another thread refused");
			ctx->current = 11;
			CHECK(ENGINE_THREAD_EXCEPTION == abyssal_engine_pass_end(cmd), "the command from another thread is the pass error");
			CHECK(ENGINE_THREAD_EXCEPTION == abyssal_engine_frame_end(engine, &stats, sizeof(stats)) && 0u == frame_test_count((fake_gpu*)block, "bind "),
			      "frame_end returns it, nothing bound");
			CHECK(0u < ctx->calls, "thread_id called in debug");
		}
		else
			CHECK(0u == ctx->calls, "thread_id never called without settings.debug");
		ctx->current = 11;
		abyssal_engine_destroy(engine);
		free(block);
	}
	printf("  ok thread contract (debug check, no cost without debug)\n");
}

/* ------------------------------------------------------------------ */
/* 8. Fault injection: fence, present, renderer init, app init          */
/* ------------------------------------------------------------------ */

typedef struct app_ctx
{
	frame_test_pipeline desc;
	abyssal_engine_graphics_pipeline pipeline;
	abyssal_engine_status init_result;
	unsigned init_calls, shutdown_calls;
} app_ctx;

static abyssal_engine_status app_init_pipeline_then(void* user, abyssal_engine* engine)
{
	app_ctx* app = (app_ctx*)user;
	app->init_calls++;
	if(RETURN_SUCCESS != abyssal_engine_create_graphics_pipeline(engine, &(app->desc.desc), &(app->pipeline)))
		return RETURN_ERROR;
	return app->init_result;
}

static void app_shutdown(void* user, abyssal_engine* engine)
{
	app_ctx* app = (app_ctx*)user;
	app->shutdown_calls++;
	(void)abyssal_engine_destroy_graphics_pipeline(engine, app->pipeline);
}

static void* fault_allocate(void* user, size_t size, size_t alignment)
{
	counting_allocator* a = (counting_allocator*)user;
	a->calls++;
	void* p = __real_malloc(size + alignment + sizeof(void*));
	if(NULL == p)
		return NULL;
	a->live_bytes += size;
	a->live_blocks++;
	/* Keep the raw pointer just before the aligned one */
	uintptr_t raw = (uintptr_t)p;
	uintptr_t aligned = (raw + sizeof(void*) + alignment - 1u) & ~(uintptr_t)(alignment - 1u);
	((void**)aligned)[-1] = p;
	return (void*)aligned;
}

static void fault_release(void* user, void* pointer, size_t size, size_t alignment)
{
	counting_allocator* a = (counting_allocator*)user;
	(void)alignment;
	a->releases++;
	a->live_bytes -= size;
	a->live_blocks--;
	__real_free(((void**)pointer)[-1]);
}

static void test_fault_injection(int* failures)
{
	world w;
	abyssal_engine_frame_stats stats;
	world_open(&w, failures);
	uint8_t lost = 7u;
	CHECK(RETURN_SUCCESS == abyssal_engine_get_device_lost(w.engine, &lost) && 0u == lost, "get_device_lost: healthy renderer (API v16)");

	w.gpu->fence_error = GRAPHICS_DEVICE_LOST_EXCEPTION;
	w.now += STEP_NS;
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_begin(w.engine, w.now, NULL, 0, NULL, 0), "fence error: the frame still opens");
	CHECK(GRAPHICS_DEVICE_LOST_EXCEPTION == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)), "fence error returned by frame_end");
	CHECK(RETURN_SUCCESS == abyssal_engine_get_device_lost(w.engine, &lost) && 1u == lost, "get_device_lost: LOST renderer reported");
	w.gpu->device_lost = 0; // the fake keeps rendering: back to a healthy renderer for the next cases

	w.gpu->present_error = GRAPHICS_RENDER_EXCEPTION;
	w.now += STEP_NS;
	CHECK(GRAPHICS_RENDER_EXCEPTION == abyssal_engine_frame(w.engine, w.now, NULL, 0, &stats, sizeof(stats)) && 1u == stats.rendered,
	      "present error returned, the frame was submitted");
	w.now += STEP_NS;
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(w.engine, w.now, NULL, 0, &stats, sizeof(stats)) && 1u == stats.rendered, "next frame clean");
	world_close(&w);

	/* Renderer init failure on SURFACE_CREATED, then a retry */
	{
		abyssal_engine_host host;
		abyssal_engine_config config;
		abyssal_engine* engine = NULL;
		fake_gpu* gpu = frame_test_gpu_new();
		frame_test_host(&host, gpu);
		abyssal_engine_config_init(&config);
		CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &engine), "create");
		gpu->fail_init = 1;
		abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 100, 100);
		CHECK(GRAPHICS_INIT_EXCEPTION == abyssal_engine_frame(engine, 1000, &ev, 1, &stats, sizeof(stats)), "init failure returned by the frame");
		CHECK(ABYSSAL_FRAME_SKIP_NO_SURFACE == stats.skip_reason && 0u == stats.has_surface, "no surface after the failure");
		CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 2000, &ev, 1, &stats, sizeof(stats)) && 1u == stats.rendered, "retry succeeds");
		abyssal_engine_destroy(engine);
		free(gpu);
	}

	/* Application init failure: create fails, the pipeline it made is destroyed, nothing leaks */
	{
		abyssal_engine_host host;
		abyssal_engine_config config;
		abyssal_engine* engine = (abyssal_engine*)1;
		counting_allocator allocator;
		app_ctx ctx;
		abyssal_engine_app app;
		memset(&allocator, 0, sizeof(allocator));
		memset(&ctx, 0, sizeof(ctx));
		memset(&app, 0, sizeof(app));
		frame_test_pipeline_init(&(ctx.desc), 0, 0);
		ctx.init_result = INVALID_PARAMETER_EXCEPTION;
		app.user = &ctx;
		app.init = app_init_pipeline_then;
		app.shutdown = app_shutdown;
		frame_test_host(&host, NULL);
		abyssal_engine_config_init(&config);
		config.app = &app;
		config.allocator.user = &allocator;
		config.allocator.allocate = fault_allocate;
		config.allocator.release = fault_release;
		CHECK(INVALID_PARAMETER_EXCEPTION == abyssal_engine_create(&host, &config, &engine) && NULL == engine, "app init failure fails create");
		CHECK(1u == ctx.init_calls && 0u == ctx.shutdown_calls, "init called once, shutdown not called");
		CHECK(0 == allocator.live_blocks && 0u == allocator.live_bytes && 2u < allocator.calls, "nothing leaks (central state, pool, copy)");

		/* Same app succeeding: shutdown at destroy, balance 0 */
		ctx.init_result = RETURN_SUCCESS;
		memset(&allocator, 0, sizeof(allocator));
		CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &engine) && NULL != engine, "app init success");
		CHECK(RETURN_SUCCESS == abyssal_engine_graphics_pipeline_status(engine, ctx.pipeline), "pipeline made by init");
		abyssal_engine_destroy(engine);
		CHECK(2u == ctx.init_calls && 1u == ctx.shutdown_calls, "shutdown called once at destroy");
		CHECK(0 == allocator.live_blocks && 0u == allocator.live_bytes, "balance 0 after destroy");
	}
	printf("  ok fault injection (fence, present, renderer init, app init)\n");
}

/* ------------------------------------------------------------------ */
/* Asset layer (S8): in-memory file source of one engine raw texture   */
/* ------------------------------------------------------------------ */

/** "test.atex": 4x4 RGBA8_UNORM engine raw texture (malloc'd copy, given back through test_file_release). */
static abyssal_engine_status test_file_read(void* user, const char* path, void** data, size_t* size)
{
	(void)user;
	if(0 != strcmp(path, "test.atex"))
		return FILE_NOT_FOUND_EXCEPTION;
	size_t file_size = sizeof(abyssal_engine_texture_file_header) + 64;
	void* buf = malloc(file_size);
	if(NULL == buf)
		return MEMORY_ALLOCATION_EXCEPTION;
	abyssal_engine_texture_file_header* hdr = (abyssal_engine_texture_file_header*)buf;
	hdr->magic = ABYSSAL_ASSET_TEXTURE_MAGIC;
	hdr->version = ABYSSAL_ASSET_FILE_VERSION;
	hdr->format = ABYSSAL_FORMAT_RGBA8_UNORM;
	hdr->width = 4;
	hdr->height = 4;
	hdr->mip_levels = 1;
	hdr->reserved[0] = 0;
	hdr->reserved[1] = 0;
	unsigned char* texels = (unsigned char*)(hdr + 1);
	for(int i = 0; i < 64; i++)
		texels[i] = (unsigned char)(i * 3);
	*data = buf;
	*size = file_size;
	return RETURN_SUCCESS;
}

static void test_file_release(void* user, void* data, size_t size)
{
	(void)user;
	(void)size;
	free(data);
}

/* ------------------------------------------------------------------ */
/* 9. Steps, quit request, zero allocation in both modes                */
/* ------------------------------------------------------------------ */

typedef struct draw_app
{
	abyssal_engine* engine;
	abyssal_engine_asset asset;
	uint64_t first_tex_id;
	int* failures;
	abyssal_engine_graphics_pipeline pipeline;
	uint64_t updates, last_index, inputs;
	uint64_t renders;
	int quit_at;
	abyssal_engine_binding_set set; /**< S6: set 0 {ring UBO dynamic, texture + sampler}; id 0 = no S6 commands. */
	uint32_t transient_bytes;       /**< S6: bytes of the per-frame transient uniform. */
	uint32_t last_offset;           /**< S6: dynamic offset of the last transient uniform. */
	abyssal_engine_texture target;  /**< S7: RGBA8 render target drawn by an offscreen pass first; id 0 = no offscreen pass. */
	abyssal_engine_graphics_pipeline offscreen_pipeline; /**< S7: pipeline of the offscreen pass (RGBA8 attachment). */
	abyssal_engine_binding_set target_set; /**< S7: set 0 {ring UBO dynamic, the render target + sampler}, bound in the swapchain pass. */
} draw_app;

static void draw_update(void* user, abyssal_engine* engine, const abyssal_engine_step_info* step)
{
	draw_app* app = (draw_app*)user;
	app->updates++;
	app->last_index = step->index;
	app->inputs += step->input_count;
	if(0 < app->quit_at && (uint64_t)app->quit_at == app->updates)
		abyssal_engine_request_quit(engine);
}

static void draw_frame(draw_app* app, abyssal_engine_acquired_frame* frame)
{
	int* failures = app->failures;
	abyssal_engine_cmd* cmd = NULL;
	const float push[2] = { 0.5f, 1.25f };
	if(app->engine != NULL && app->asset.id != 0 && app->failures != NULL)
	{
		abyssal_engine_texture tex = { 0 };
		CHECK(RETURN_SUCCESS == abyssal_engine_asset_texture(app->engine, app->asset, &tex) && tex.id != 0, "asset_texture inside frame");
		if(0 == app->first_tex_id)
			app->first_tex_id = tex.id;
		else
			CHECK(app->first_tex_id == tex.id, "asset_texture returns same texture id each time");

		abyssal_engine_asset_stats astats;
		memset(&astats, 0, sizeof(astats));
		CHECK(RETURN_SUCCESS == abyssal_engine_get_asset_stats(app->engine, &astats, sizeof(astats)), "get_asset_stats inside frame");

		CHECK(RETURN_SUCCESS == abyssal_engine_retain_asset(app->engine, app->asset), "retain asset inside frame");
		CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(app->engine, app->asset), "release asset inside frame");

		abyssal_engine_asset dummy = { 0 };
		CHECK(ENGINE_STATE_EXCEPTION == abyssal_engine_load_asset(app->engine, ABYSSAL_ASSET_TEXTURE, "test.atex", &dummy), "load_asset inside acquired frame refused");
		CHECK(0 == dummy.id, "refused load_asset returns null handle");
	}
	if(0u != app->target.id)
	{
		/* S7 frame path: an offscreen pass on the render target, sampled by the swapchain pass below */
		abyssal_engine_color_target target;
		memset(&target, 0, sizeof(target));
		target.texture = app->target;
		target.load = ABYSSAL_LOAD_CLEAR;
		target.store = ABYSSAL_STORE_KEEP;
		target.clear[3] = 1.0f;
		const abyssal_engine_pass_desc offscreen = { &target, 1, NULL };
		if(RETURN_SUCCESS != abyssal_engine_pass_begin(frame, &offscreen, &cmd))
			return;
		abyssal_engine_cmd_bind_pipeline(cmd, app->offscreen_pipeline);
		abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
		(void)abyssal_engine_pass_end(cmd);
	}
	if(RETURN_SUCCESS != abyssal_engine_pass_begin(frame, NULL, &cmd))
		return;
	abyssal_engine_cmd_bind_pipeline(cmd, app->pipeline);
	abyssal_engine_cmd_push_constants(cmd, FT_VERTEX_BIT, 0, 8, push);
	if(0u != app->set.id)
	{
		/* S6 frame-path commands: transient uniform then bind with its dynamic offset */
		static const float uniform[16] = { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f };
		app->last_offset = UINT32_MAX;
		abyssal_engine_cmd_transient_uniform(cmd, app->transient_bytes, uniform, &(app->last_offset));
		abyssal_engine_cmd_bind_binding_set(cmd, 0, app->set, 1, &(app->last_offset));
		if(0u != app->target_set.id)
			abyssal_engine_cmd_bind_binding_set(cmd, 0, app->target_set, 1, &(app->last_offset));
	}
	abyssal_engine_cmd_set_viewport(cmd, 0.0f, 0.0f, 64.0f, 64.0f);
	abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
	(void)abyssal_engine_pass_end(cmd);
}

static void draw_render(void* user, abyssal_engine* engine, abyssal_engine_acquired_frame* frame, float alpha)
{
	draw_app* app = (draw_app*)user;
	(void)engine;
	(void)alpha;
	app->renders++;
	draw_frame(app, frame);
}

static void test_steps_and_quit(int* failures)
{
	abyssal_engine_host host;
	abyssal_engine_config config;
	abyssal_engine* engine = NULL;
	abyssal_engine_app app;
	draw_app ctx;
	abyssal_engine_frame_stats stats;
	memset(&ctx, 0, sizeof(ctx));
	memset(&app, 0, sizeof(app));
	app.user = &ctx;
	app.update = draw_update;
	app.render = draw_render;
	frame_test_host(&host, NULL);
	abyssal_engine_config_init(&config);
	config.sim_step_ns = STEP_NS;
	config.app = &app;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &engine), "create with callbacks");
	abyssal_engine_event key = frame_test_event(ABYSSAL_EV_KEY_DOWN, ABYSSAL_KEY_A, 0);
	CHECK(RETURN_SUCCESS == abyssal_engine_step(engine, &key, 1) && 1u == ctx.updates && 0u == ctx.last_index && 1u == ctx.inputs,
	      "step: one update, index 0, with the input");
	CHECK(RETURN_SUCCESS == abyssal_engine_step(engine, NULL, 0) && 2u == ctx.updates && 1u == ctx.last_index && 1u == ctx.inputs,
	      "step: inputs released after their step");
	/* Frames: first frame 0 steps, then 3 steps; indices continue after the steps */
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 0, &key, 1, &stats, sizeof(stats)) && 0u == stats.steps && 2u == ctx.updates, "frame 0: no step");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 3 * STEP_NS, NULL, 0, &stats, sizeof(stats)) && 3u == stats.steps && 5u == ctx.updates
	      && 4u == ctx.last_index && 2u == ctx.inputs, "frame 1: 3 updates, indices 2..4, the kept input on the first one");
	CHECK(0u == ctx.renders && ABYSSAL_FRAME_SKIP_HEADLESS == stats.skip_reason, "headless: render never called");
	ctx.quit_at = 6;
	CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 4 * STEP_NS, NULL, 0, &stats, sizeof(stats)) && 1u == stats.quit_requested,
	      "request_quit from update: quit_requested in the same frame's stats");
	abyssal_engine_frame_info info;
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_begin(engine, 5 * STEP_NS, NULL, 0, &info, sizeof(info)) && 1u == info.quit_requested, "quit is sticky");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_end(engine, NULL, 0), "frame_end with NULL stats");
	abyssal_engine_destroy(engine);
	printf("  ok steps, step indices, quit request\n");
}

/** S6 pipeline description: frame_test_pipeline plus set 0 {b0 UBO dynamic VERTEX, b1 combined image sampler FRAGMENT}. */
typedef struct s6_pipeline
{
	frame_test_pipeline base;
	abyssal_engine_descriptor_binding bindings[2];
	abyssal_engine_descriptor_set_layout_desc set_layout;
} s6_pipeline;

static void s6_pipeline_init(s6_pipeline* p, uint32_t range_count)
{
	frame_test_pipeline_init(&(p->base), range_count, 0);
	memset(p->bindings, 0, sizeof(p->bindings));
	p->bindings[0].binding = 0;
	p->bindings[0].type = ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER_DYNAMIC;
	p->bindings[0].count = 1;
	p->bindings[0].stage_flags = FT_VERTEX_BIT;
	p->bindings[1].binding = 1;
	p->bindings[1].type = ABYSSAL_DESCRIPTOR_COMBINED_IMAGE_SAMPLER;
	p->bindings[1].count = 1;
	p->bindings[1].stage_flags = FT_FRAGMENT_BIT;
	p->set_layout.bindings = p->bindings;
	p->set_layout.binding_count = 2;
	p->base.desc.layout.set_layouts = &(p->set_layout);
	p->base.desc.layout.set_layout_count = 1;
}

/** S6 resources of a draw_app (creation path): a 4x4 texture, a sampler and a binding set naming the ring (range 64). */
typedef struct s6_resources
{
	abyssal_engine_texture texture;
	abyssal_engine_sampler sampler;
	unsigned char texels[4 * 4 * 4];
} s6_resources;

static void s6_resources_create(abyssal_engine* engine, draw_app* app, s6_resources* r, int* failures)
{
	abyssal_engine_texture_desc td;
	abyssal_engine_sampler_desc sd;
	abyssal_engine_binding_set_entry entries[2];
	abyssal_engine_binding_set_desc bsd;
	memset(r, 0, sizeof(*r));
	for(uint32_t i = 0; i < sizeof(r->texels); i++)
		r->texels[i] = (unsigned char)(i * 13u);
	memset(&td, 0, sizeof(td));
	td.format = ABYSSAL_FORMAT_RGBA8_UNORM;
	td.width = 4;
	td.height = 4;
	td.mip_levels = 1;
	td.usage = ABYSSAL_TEXTURE_USAGE_SAMPLED;
	td.initial_data = r->texels;
	td.debug_name = "s6 texture";
	memset(&sd, 0, sizeof(sd));
	sd.debug_name = "s6 sampler";
	CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(engine, &td, &(r->texture)), "S6 texture");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_sampler(engine, &sd, &(r->sampler)), "S6 sampler");
	memset(entries, 0, sizeof(entries));
	entries[0].binding = 0;
	entries[0].range = 64; /* buffer { 0 } = the transient ring */
	entries[1].binding = 1;
	entries[1].texture = r->texture;
	entries[1].sampler = r->sampler;
	memset(&bsd, 0, sizeof(bsd));
	bsd.pipeline = app->pipeline;
	bsd.set_index = 0;
	bsd.entries = entries;
	bsd.entry_count = 2;
	bsd.debug_name = "s6 set";
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(engine, &bsd, &(app->set)), "S6 binding set");
	app->transient_bytes = 64;
}

/** S7 resources of a draw_app (creation path): a 32x32 RGBA8 render target (sampled), its offscreen pipeline and a
 *  second binding set of the S6 layout naming it (needs s6_resources_create first for the sampler). */
static void s7_resources_create(abyssal_engine* engine, draw_app* app, const s6_resources* r, int* failures)
{
	abyssal_engine_texture_desc td;
	abyssal_engine_binding_set_entry entries[2];
	abyssal_engine_binding_set_desc bsd;
	frame_test_pipeline offscreen;
	static const abyssal_engine_format rgba8 = ABYSSAL_FORMAT_RGBA8_UNORM;
	memset(&td, 0, sizeof(td));
	td.format = ABYSSAL_FORMAT_RGBA8_UNORM;
	td.width = 32;
	td.height = 32;
	td.mip_levels = 1;
	td.usage = ABYSSAL_TEXTURE_USAGE_RENDER_TARGET | ABYSSAL_TEXTURE_USAGE_SAMPLED;
	td.debug_name = "s7 target";
	CHECK(RETURN_SUCCESS == abyssal_engine_create_texture(engine, &td, &(app->target)), "S7 render target");
	frame_test_pipeline_init(&offscreen, 0, 0);
	offscreen.desc.attachments.color_formats = &rgba8;
	offscreen.desc.attachments.color_attachment_count = 1;
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(engine, &(offscreen.desc), &(app->offscreen_pipeline)), "S7 offscreen pipeline");
	memset(entries, 0, sizeof(entries));
	entries[0].binding = 0;
	entries[0].range = 64;
	entries[1].binding = 1;
	entries[1].texture = app->target;
	entries[1].sampler = r->sampler;
	memset(&bsd, 0, sizeof(bsd));
	bsd.pipeline = app->pipeline;
	bsd.set_index = 0;
	bsd.entries = entries;
	bsd.entry_count = 2;
	bsd.debug_name = "s7 set";
	CHECK(RETURN_SUCCESS == abyssal_engine_create_binding_set(engine, &bsd, &(app->target_set)), "S7 binding set naming the target");
}

/** 1000 rendered frames with an offscreen pass on a render target (S7), then a swapchain pass with binds, push
 *  constants, a transient uniform, two binding set binds with their dynamic offset (the second one samples the
 *  render target) and draws, plus a texture update queued (outside the counted window) every 100 frames and
 *  recorded at the next frame head: 0 libc and 0 hook allocations (the pass cache entry of the offscreen
 *  combination is created by the warm-up frame). */
static void test_zero_allocation(int* failures)
{
	for(int mode = 0; mode < 2; mode++)
	{
		abyssal_engine_host host;
		abyssal_engine_config config;
		abyssal_engine* engine = NULL;
		abyssal_engine_app app;
		draw_app ctx;
		counting_allocator allocator;
		s6_pipeline desc;
		s6_resources res;
		fake_gpu* gpu = frame_test_gpu_new();
		memset(&ctx, 0, sizeof(ctx));
		memset(&app, 0, sizeof(app));
		memset(&allocator, 0, sizeof(allocator));
		app.user = &ctx;
		app.update = draw_update;
		app.render = draw_render;
		s6_pipeline_init(&desc, 1);
		desc.base.ranges[0].stage_flags = FT_VERTEX_BIT;
		desc.base.ranges[0].size = 8;
		frame_test_host(&host, gpu);
		abyssal_engine_config_init(&config);
		config.sim_step_ns = STEP_NS;
		config.app = (0 == mode) ? &app : NULL;
		config.allocator.user = &allocator;
		config.allocator.allocate = fault_allocate;
		config.allocator.release = fault_release;
		config.assets.source.user = NULL;
		config.assets.source.read = test_file_read;
		config.assets.source.release = test_file_release;
		CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &engine), "create");
		abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 64);
		CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(engine, &ev, 1), "surface");
		CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(engine, &(desc.base.desc), &(ctx.pipeline)), "pipeline");
		s6_resources_create(engine, &ctx, &res, failures);
		s7_resources_create(engine, &ctx, &res, failures);

		abyssal_engine_asset asset = { 0 };
		CHECK(RETURN_SUCCESS == abyssal_engine_load_asset(engine, ABYSSAL_ASSET_TEXTURE, "test.atex", &asset), "load texture asset before counting");
		ctx.engine = engine;
		ctx.asset = asset;
		ctx.failures = failures;
		if(0 == mode)
			CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, 0, NULL, 0, NULL, 0), "warm-up frame");
		else
		{
			/* Warm-up with the same passes as the counted frames (the app callbacks are not wired in this mode) */
			abyssal_engine_acquired_frame* warm = NULL;
			abyssal_engine_frame_skip warm_skip;
			(void)abyssal_engine_frame_begin(engine, 0, NULL, 0, NULL, 0);
			if(RETURN_SUCCESS == abyssal_engine_frame_acquire(engine, &warm, &warm_skip) && ABYSSAL_FRAME_RENDERED == warm_skip)
				draw_frame(&ctx, warm);
			CHECK(RETURN_SUCCESS == abyssal_engine_frame_end(engine, NULL, 0), "warm-up frame");
		}
		CHECK(1u == gpu->pass_combinations && 1u == gpu->target_passes, "warm-up frame recorded the offscreen pass (cache entry created)");
		const uint32_t target_passes_before = gpu->target_passes;
		const unsigned long hook_before = allocator.calls;
		const uint32_t draws_before = gpu->draws;
		const uint32_t binds_before = gpu->binding_set_binds;
		const uint32_t uploads_before = gpu->texture_uploads;
		unsigned long hook_outside = 0; /* engine allocator calls of the uncounted update_texture calls */
		uint32_t updates = 0;
		uint32_t bad_offsets = 0;
		const abyssal_engine_texture_region region = { 0, 1, 1, 2, 2 };
		abyssal_engine_status failed = RETURN_SUCCESS;
		uint64_t rendered = 0, steps = 0;
		g_alloc_calls = 0;
		g_free_calls = 0;
		g_counting = 1;
		for(uint32_t i = 1; i <= 1000u; i++)
		{
			abyssal_engine_event input = frame_test_event((i & 1u) ? ABYSSAL_EV_KEY_DOWN : ABYSSAL_EV_KEY_UP, ABYSSAL_KEY_SPACE, 0);
			abyssal_engine_frame_stats stats;
			abyssal_engine_status status = RETURN_SUCCESS;
			if(0u == i % 100u)
			{
				/* Creation-path call (copies the texels): outside the counted window */
				const unsigned long hook_mark = allocator.calls;
				g_counting = 0;
				if(RETURN_SUCCESS == abyssal_engine_update_texture(engine, res.texture, &region, res.texels))
					updates++;
				hook_outside += allocator.calls - hook_mark;
				g_counting = 1;
			}
			if(0 == mode)
				status = abyssal_engine_frame(engine, (uint64_t)i * STEP_NS, &input, 1, &stats, sizeof(stats));
			else
			{
				abyssal_engine_frame_info info;
				abyssal_engine_acquired_frame* frame = NULL;
				abyssal_engine_frame_skip skip;
				(void)abyssal_engine_frame_begin(engine, (uint64_t)i * STEP_NS, &input, 1, &info, sizeof(info));
				if(RETURN_SUCCESS == abyssal_engine_frame_acquire(engine, &frame, &skip) && ABYSSAL_FRAME_RENDERED == skip)
					draw_frame(&ctx, frame);
				status = abyssal_engine_frame_end(engine, &stats, sizeof(stats));
			}
			if(RETURN_SUCCESS != status && RETURN_SUCCESS == failed)
				failed = status;
			rendered += stats.rendered;
			steps += stats.steps;
			if(1u != gpu->last_dynamic_offset_count || ctx.last_offset != gpu->last_dynamic_offsets[0] || 0u != ctx.last_offset % 256u)
				bad_offsets++;
		}
		g_counting = 0;
		const char* name = (0 == mode) ? "engine-driven" : "application-driven";
		printf("  %s: rendered %llu, steps %llu, libc allocations %lu, hook allocations %lu\n", name, (unsigned long long)rendered,
		       (unsigned long long)steps, g_alloc_calls, allocator.calls - hook_before);
		CHECK(RETURN_SUCCESS == failed, "1000 frames succeed");
		CHECK(1000u == rendered && 1000u == steps, "every frame rendered with one step");
		CHECK(2000u == gpu->draws - draws_before, "two draws recorded per frame (offscreen + swapchain)");
		CHECK(1000u == gpu->target_passes - target_passes_before && 1u == gpu->pass_combinations, "one offscreen pass per frame, one cached combination");
		/* The only libc calls are the fake renderer's free() of each retired upload staging buffer (test double
		 * storage; the Vulkan backend destroys the buffer and gives its range back to the GPU allocator): one per
		 * texture update, plus the initial upload of the asset texture (S8) retired during the counted frames */
		CHECK(updates + 1u == g_free_calls && g_free_calls == g_alloc_calls,
		      "0 libc allocation in 1000 rendered frames (only the fake's staging frees: 10 updates + the asset upload)");
		CHECK(hook_before + hook_outside == allocator.calls, "0 engine allocator call in 1000 rendered frames");
		CHECK(2000u == gpu->binding_set_binds - binds_before, "two binding set binds per frame (S6 set + the set sampling the target)");
		CHECK(0u == bad_offsets, "every bind carries the frame's ring offset (aligned to 256)");
		CHECK(10u == updates && 10u == gpu->texture_uploads - uploads_before, "10 texture updates recorded at the frame head");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(engine, ctx.set), "destroy S6 set");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(engine, ctx.target_set), "destroy S7 set");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(engine, ctx.target), "destroy S7 render target");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(engine, res.sampler), "destroy S6 sampler");
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(engine, res.texture), "destroy S6 texture");
		CHECK(0u != ctx.first_tex_id, "the asset accessors ran inside the rendered frames");
		CHECK(RETURN_SUCCESS == abyssal_engine_release_asset(engine, ctx.asset), "release asset before destroy");
		abyssal_engine_destroy(engine);
		CHECK(0 == allocator.live_blocks, "balance 0");
		free(gpu);
	}
	printf("  ok zero allocation on the rendered frame path, both modes\n");
}

/** Allocation counts of one measured interval. */
typedef struct alloc_marks
{
	unsigned long libc_allocs; /**< malloc / calloc / realloc. */
	unsigned long libc_frees;
	unsigned long hook;        /**< Engine allocator calls. */
} alloc_marks;

static alloc_marks marks_now(const counting_allocator* allocator)
{
	alloc_marks m;
	m.libc_allocs = g_alloc_calls - g_free_calls;
	m.libc_frees = g_free_calls;
	m.hook = allocator->calls;
	return m;
}

static alloc_marks marks_since(const counting_allocator* allocator, alloc_marks before)
{
	alloc_marks now = marks_now(allocator);
	now.libc_allocs -= before.libc_allocs;
	now.libc_frees -= before.libc_frees;
	now.hook -= before.hook;
	return now;
}

/**
 * DESIGN-0003 A.3: the ring growth is the only frame-path allocation, on the frame AFTER an overflow, inside
 * frame_begin. Frame N (overflow): status kept, 0 allocation. Frame N+1: grew once, allocations in frame_begin
 * only, 0 in the rest of the frame. Following frames: 0 allocation; the old ring is retired once its serial
 * has passed (the fake's single free of its storage), and the fake holds one ring buffer again.
 */
static void test_ring_growth_allocation(int* failures)
{
	abyssal_engine_host host;
	abyssal_engine_config config;
	abyssal_engine* engine = NULL;
	counting_allocator allocator;
	s6_pipeline desc;
	s6_resources res;
	draw_app ctx;
	abyssal_engine_memory_stats mem;
	abyssal_engine_frame_info info;
	abyssal_engine_frame_stats stats;
	abyssal_engine_acquired_frame* frame = NULL;
	abyssal_engine_frame_skip skip;
	abyssal_engine_cmd* cmd = NULL;
	fake_gpu* gpu = frame_test_gpu_new();
	uint64_t now = 0;
	memset(&ctx, 0, sizeof(ctx));
	memset(&allocator, 0, sizeof(allocator));
	s6_pipeline_init(&desc, 0);
	frame_test_host(&host, gpu);
	abyssal_engine_config_init(&config);
	config.sim_step_ns = STEP_NS;
	config.transient_ring_bytes = 256;
	config.allocator.user = &allocator;
	config.allocator.allocate = fault_allocate;
	config.allocator.release = fault_release;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &engine), "create (ring segment 256)");
	abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 64, 64);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(engine, &ev, 1), "surface");
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(engine, &(desc.base.desc), &(ctx.pipeline)), "pipeline");
	s6_resources_create(engine, &ctx, &res, failures);
	for(int i = 0; i < 4; i++)
		CHECK(RETURN_SUCCESS == abyssal_engine_frame(engine, now += STEP_NS, NULL, 0, NULL, 0), "warm-up frames");
	const uint32_t buffers_steady = gpu->buffers_live;
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(engine, &mem, sizeof(mem)) && 0u == mem.transient_grow_count
	      && 256u == mem.transient_segment_bytes, "ring of 256 bytes, never grown");
	CHECK(0u == mem.transient_high_water, "high water 0: the warm-up frames used no ring byte");

	/* Frame N: a request larger than the segment is refused whole, without any allocation */
	g_alloc_calls = 0;
	g_free_calls = 0;
	g_counting = 1;
	alloc_marks start = marks_now(&allocator);
	void* data = &ctx;
	uint32_t offset = 0;
	(void)abyssal_engine_frame_begin(engine, now += STEP_NS, NULL, 0, &info, sizeof(info));
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_acquire(engine, &frame, &skip) && ABYSSAL_FRAME_RENDERED == skip, "frame N acquired");
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd), "frame N pass");
	abyssal_engine_cmd_transient_alloc(cmd, 1024, &data, &offset);
	CHECK(NULL == data, "frame N: overflow refused whole (data NULL)");
	CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == abyssal_engine_pass_end(cmd), "frame N: pass_end reports the refusal");
	CHECK(TRANSIENT_RING_EXHAUSTED_EXCEPTION == abyssal_engine_frame_end(engine, &stats, sizeof(stats)), "frame N: frame_end reports the refusal");
	CHECK(1024u == stats.transient_refused && 0u == stats.transient_grew, "frame N: refused bytes counted, no growth yet");
	alloc_marks n = marks_since(&allocator, start);
	CHECK(0u == n.libc_allocs && 0u == n.libc_frees && 0u == n.hook, "frame N: 0 allocation");

	/* Frame N+1: growth inside frame_begin only */
	start = marks_now(&allocator);
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_begin(engine, now += STEP_NS, NULL, 0, &info, sizeof(info)), "frame N+1 begin");
	alloc_marks begin = marks_since(&allocator, start);
	start = marks_now(&allocator);
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_acquire(engine, &frame, &skip) && ABYSSAL_FRAME_RENDERED == skip, "frame N+1 acquired");
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd), "frame N+1 pass");
	data = NULL;
	abyssal_engine_cmd_transient_alloc(cmd, 1024, &data, &offset);
	CHECK(NULL != data && 0u == offset % 256u, "frame N+1: the same request fits the grown ring");
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_end(cmd), "frame N+1 pass_end");
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_end(engine, &stats, sizeof(stats)), "frame N+1 frame_end");
	alloc_marks rest = marks_since(&allocator, start);
	CHECK(1u == stats.transient_grew, "frame N+1: the ring grew at frame_begin");
	CHECK(0u < begin.libc_allocs + begin.hook, "frame N+1: the growth allocated (fake buffer storage / GPU allocator)");
	CHECK(0u == begin.libc_frees, "frame N+1: the old ring is not freed while a frame may read it");
	CHECK(0u == rest.libc_allocs && 0u == rest.libc_frees && 0u == rest.hook, "frame N+1: 0 allocation after frame_begin");
	CHECK(RETURN_SUCCESS == abyssal_engine_get_memory_stats(engine, &mem, sizeof(mem)) && 1u == mem.transient_grow_count
	      && 1024u <= mem.transient_segment_bytes, "one growth, segment holds the request");
	CHECK(1024u == mem.transient_high_water, "high water: the 1024 bytes of frame N+1 (a refused request never counts)");
	CHECK(buffers_steady + 1u == gpu->buffers_live, "old and new rings coexist until the old one retires");

	/* Following frames: 0 allocation, the old ring retired (one fake free) */
	start = marks_now(&allocator);
	for(int i = 0; i < 8; i++)
	{
		CHECK(RETURN_SUCCESS == abyssal_engine_frame_begin(engine, now += STEP_NS, NULL, 0, &info, sizeof(info)), "later frame begin");
		if(RETURN_SUCCESS == abyssal_engine_frame_acquire(engine, &frame, &skip) && ABYSSAL_FRAME_RENDERED == skip
		   && RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd))
		{
			abyssal_engine_cmd_transient_alloc(cmd, 1024, &data, &offset);
			(void)abyssal_engine_pass_end(cmd);
		}
		CHECK(RETURN_SUCCESS == abyssal_engine_frame_end(engine, &stats, sizeof(stats)) && 0u == stats.transient_grew, "later frame, no growth");
	}
	g_counting = 0;
	alloc_marks later = marks_since(&allocator, start);
	printf("  ring growth: frame N+1 frame_begin libc %lu hook %lu; later frames libc allocs %lu frees %lu hook %lu\n",
	       begin.libc_allocs, begin.hook, later.libc_allocs, later.libc_frees, later.hook);
	CHECK(0u == later.libc_allocs && 0u == later.hook, "later frames: 0 allocation");
	CHECK(1u == later.libc_frees, "later frames: only the fake's free of the retired old ring");
	CHECK(buffers_steady == gpu->buffers_live, "old ring released once its serial passed");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_binding_set(engine, ctx.set), "destroy S6 set");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_sampler(engine, res.sampler), "destroy S6 sampler");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_texture(engine, res.texture), "destroy S6 texture");
	abyssal_engine_destroy(engine);
	CHECK(0 == allocator.live_blocks, "balance 0");
	free(gpu);
	printf("  ok ring growth: the only frame-path allocation, in frame_begin of the frame after the overflow\n");
}

int main(void)
{
	int failure_count = 0;
	int* failures = &failure_count;
	printf("Abyssal Engine frame state machine tests (fake renderer)\n");
	test_invalid_sequences(failures);
	test_valid_pass_trace(failures);
	test_encoder_rules(failures);
	test_passes(failures);
	test_skipped_frames(failures);
	test_deferred_build_failure(failures);
	test_thread_check(failures);
	test_fault_injection(failures);
	test_steps_and_quit(failures);
	test_zero_allocation(failures);
	test_ring_growth_allocation(failures);
	if(0 != failure_count)
	{
		printf("%d failure(s)\n", failure_count);
		return 1;
	}
	printf("All frame state machine tests passed\n");
	return 0;
}
