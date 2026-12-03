/**
 * @file    036_test_deferred_destruction.c
 * @brief   Deferred destruction of the engine on the fake renderer (no GPU):
 *          serials, retire queue, per-frame bound, device waits, teardown,
 *          skip reasons and the debug thread check of destroy.
 *
 * @details The fake renderer (tst/fixture/fake_renderer.c) simulates frame
 *          slots and fences: a submit stays pending on its slot until that
 *          slot is waited, and fake_gpu.hold_fences keeps the other slots
 *          busy. It counts the full device waits (renderer_idle_count) and
 *          the Vulkan-object releases (renderer_release_pipeline). Covers:
 *          destroy while frames are in flight (released only once the fence
 *          of its serial is waited, no device wait, no allocation, copy kept
 *          until then), destroy inside a pass (later commands refused,
 *          release after the frame), retire_per_frame bound (the rest stays
 *          queued, order kept, nothing dropped), minimized frames with
 *          destroys (queue drains, no device wait), surface cycle and
 *          swapchain recreation (device wait -> unbounded release), surface
 *          lost (skip ERROR then NO_SURFACE), failed submit (its serial is
 *          consumed, retirement progresses), teardown with queued and live
 *          pipelines (device wait first, everything released, allocator
 *          balance 0), debug thread check of abyssal_engine_destroy.
 *
 * @par Français
 *          Destruction différée sur le faux renderer : en vol, dans une
 *          passe, borne par frame, minimisé, cycle de surface, perte de
 *          surface, échec de soumission, démontage, contrôle de thread.
 *
 * @note    Abyssal Engine
 */

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api/engine.h"
#include "core/engine_core.h" /* white box: retire queue, serials, tuning */
#include "fixture/fake_renderer.h"
#include "fixture/frame_test_support.h"

#define STEP_NS 16666667ull
#define PIPELINES 8u

#define CHECK(cond, msg) do { if(!(cond)) { fprintf(stderr, "  FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); (*failures)++; } } while(0)

/** Counting host allocator (config.allocator). */
typedef struct counting_allocator
{
	unsigned long calls;
	size_t live_bytes;
	long live_blocks;
} counting_allocator;

static void* counting_allocate(void* user, size_t size, size_t alignment)
{
	counting_allocator* allocator = (counting_allocator*)user;
	(void)alignment;
	allocator->calls++;
	void* pointer = malloc(size);
	if(NULL != pointer)
	{
		allocator->live_blocks++;
		allocator->live_bytes += size;
	}
	return pointer;
}

static void counting_release(void* user, void* pointer, size_t size, size_t alignment)
{
	counting_allocator* allocator = (counting_allocator*)user;
	(void)alignment;
	allocator->live_blocks--;
	allocator->live_bytes -= size;
	free(pointer);
}

/** host.thread_id for the fake GPU host: the value stored in thread_value. */
typedef struct thread_host
{
	fake_gpu gpu;          /**< First member: host.user is also the fake GPU. */
	uint64_t thread_value;
} thread_host;

static uint64_t test_thread_id(void* user)
{
	return ((thread_host*)user)->thread_value;
}

typedef struct world
{
	thread_host* host_data;
	fake_gpu* gpu;
	abyssal_engine* engine;
	counting_allocator allocator;
	frame_test_pipeline desc;
	abyssal_engine_graphics_pipeline pipelines[PIPELINES];
	uint64_t now;
} world;

/** Engine on the fake GPU, surface 800x600, PIPELINES pipelines, one rendered frame. */
static void world_open(world* w, int debug_thread, int* failures)
{
	abyssal_engine_host host;
	abyssal_engine_config config;
	uint32_t i = 0;
	memset(w, 0, sizeof(*w));
	w->host_data = (thread_host*)calloc(1u, sizeof(thread_host));
	if(NULL == w->host_data)
		return;
	w->gpu = &(w->host_data->gpu);
	w->host_data->thread_value = 7u;
	frame_test_pipeline_init(&(w->desc), 0, 0);
	frame_test_host(&host, w->gpu);
	if(debug_thread)
		host.thread_id = test_thread_id;
	abyssal_engine_config_init(&config);
	config.sim_step_ns = STEP_NS;
	config.settings.debug = debug_thread;
	config.allocator.user = &(w->allocator);
	config.allocator.allocate = counting_allocate;
	config.allocator.release = counting_release;
	CHECK(RETURN_SUCCESS == abyssal_engine_create(&host, &config, &(w->engine)) && NULL != w->engine, "create on the fake GPU");
	abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 800, 600);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w->engine, &ev, 1), "SURFACE_CREATED");
	for(i = 0; i < PIPELINES; i++)
		CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w->engine, &(w->desc.desc), &(w->pipelines[i])), "pipeline created");
	w->now = 1000;
}

/** One application-driven frame; bind + draw `bound` when it is not 0. Returns frame_end's status. */
static abyssal_engine_status world_frame(world* w, abyssal_engine_graphics_pipeline bound, abyssal_engine_frame_stats* stats)
{
	abyssal_engine_acquired_frame* frame = NULL;
	abyssal_engine_frame_skip skip = ABYSSAL_FRAME_SKIP_ERROR;
	abyssal_engine_cmd* cmd = NULL;
	w->now += STEP_NS;
	(void)abyssal_engine_frame_begin(w->engine, w->now, NULL, 0, NULL, 0);
	(void)abyssal_engine_frame_acquire(w->engine, &frame, &skip);
	if(ABYSSAL_FRAME_RENDERED == skip && 0u != bound.id && RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd))
	{
		abyssal_engine_cmd_bind_pipeline(cmd, bound);
		abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
		(void)abyssal_engine_pass_end(cmd);
	}
	return abyssal_engine_frame_end(w->engine, stats, sizeof(*stats));
}

static void world_close(world* w, int* failures)
{
	if(NULL != w->engine)
		abyssal_engine_destroy(w->engine);
	w->engine = NULL;
	CHECK(0 == w->allocator.live_blocks && 0u == w->allocator.live_bytes, "allocator balance 0 after destroy");
	free(w->host_data);
}

/** "release 0x<id>" lines of the trace for handle. */
static unsigned released(const world* w, abyssal_engine_graphics_pipeline handle)
{
	char needle[40];
	snprintf(needle, sizeof(needle), "release 0x%016" PRIx64 "\n", handle.id);
	return frame_test_count(w->gpu, needle);
}

static void test_in_flight(int* failures)
{
	world w;
	abyssal_engine_frame_stats stats;
	world_open(&w, 0, failures);
	if(NULL == w.engine)
		return;
	const abyssal_engine_graphics_pipeline p = w.pipelines[0];
	CHECK(RETURN_SUCCESS == world_frame(&w, p, &stats) && 1u == stats.rendered, "frame 1 draws with the pipeline (slot 0)");
	w.gpu->hold_fences = 1u;
	const uint64_t idle = w.gpu->idle_waits;
	const unsigned long calls = w.allocator.calls;
	const size_t bytes = w.allocator.live_bytes;
	const uint64_t serial = w.engine->serials.recording;
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, p), "destroy while frame 1 is in flight");
	CHECK(calls == w.allocator.calls && bytes == w.allocator.live_bytes, "destroy allocates and releases nothing");
	CHECK(1u == w.engine->retire.count && serial == w.engine->retire.head->serial, "queued with the serial of frame 1");
	CHECK(0u == w.gpu->releases && GRAPHICS_PIPELINE_HANDLE_EXCEPTION == abyssal_engine_graphics_pipeline_status(w.engine, p),
	      "Vulkan objects kept, handle stale at once");

	CHECK(RETURN_SUCCESS == world_frame(&w, w.pipelines[1], &stats) && 1u == stats.rendered, "frame 2 (slot 1 waited, slot 0 busy)");
	CHECK(0u == w.gpu->releases && 1u == w.engine->retire.count, "frame 1 not finished: not released");
	CHECK(RETURN_SUCCESS == world_frame(&w, w.pipelines[1], &stats), "frame 3 waits slot 0 (frame 1)");
	CHECK(1u == w.gpu->releases && 1u == released(&w, p) && 0u == w.engine->retire.count, "released once its frame finished");
	CHECK(calls == w.allocator.calls && bytes > w.allocator.live_bytes, "copy released, still no allocation");
	CHECK(idle == w.gpu->idle_waits, "no device wait from destroy to release");
	world_close(&w, failures);
}

static void test_inside_pass(int* failures)
{
	world w;
	abyssal_engine_frame_stats stats;
	abyssal_engine_acquired_frame* frame = NULL;
	abyssal_engine_frame_skip skip = ABYSSAL_FRAME_SKIP_ERROR;
	abyssal_engine_cmd* cmd = NULL;
	world_open(&w, 0, failures);
	if(NULL == w.engine)
		return;
	const abyssal_engine_graphics_pipeline p = w.pipelines[2];
	const uint64_t idle = w.gpu->idle_waits;
	w.now += STEP_NS;
	(void)abyssal_engine_frame_begin(w.engine, w.now, NULL, 0, NULL, 0);
	CHECK(RETURN_SUCCESS == abyssal_engine_frame_acquire(w.engine, &frame, &skip) && ABYSSAL_FRAME_RENDERED == skip, "acquired");
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd), "pass open");
	abyssal_engine_cmd_bind_pipeline(cmd, p);
	abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, p), "destroy inside the pass is allowed (deferred)");
	abyssal_engine_cmd_draw(cmd, 3, 1, 0, 0);
	CHECK(GRAPHICS_PIPELINE_HANDLE_EXCEPTION == abyssal_engine_pass_end(cmd), "draw after destroy: GRAPHICS_PIPELINE_HANDLE_EXCEPTION");
	CHECK(1u == frame_test_count(w.gpu, "draw 3 1 0 0"), "only the draw before the destroy was recorded");
	CHECK(GRAPHICS_PIPELINE_HANDLE_EXCEPTION == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)) && 1u == stats.rendered, "frame submitted");
	CHECK(0u == w.gpu->releases && 1u == w.engine->retire.count, "not released by its own frame");
	CHECK(RETURN_SUCCESS == world_frame(&w, w.pipelines[0], &stats), "next frame");
	CHECK(RETURN_SUCCESS == world_frame(&w, w.pipelines[0], &stats), "frame after");
	CHECK(1u == released(&w, p) && 0u == w.engine->retire.count && idle == w.gpu->idle_waits, "released later, no device wait");
	world_close(&w, failures);
}

static void test_per_frame_bound(int* failures)
{
	world w;
	abyssal_engine_frame_stats stats;
	uint32_t i = 0;
	world_open(&w, 0, failures);
	if(NULL == w.engine)
		return;
	w.engine->tuning.retire_per_frame = 3u;
	for(i = 0; i < PIPELINES; i++)
		CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, w.pipelines[i]), "destroy");
	CHECK(PIPELINES == w.engine->retire.count, "8 queued");
	CHECK(RETURN_SUCCESS == world_frame(&w, (abyssal_engine_graphics_pipeline){ 0 }, &stats) && 3u == w.gpu->releases,
	      "frame 1: 3 released (bound)");
	CHECK(5u == w.engine->retire.count, "5 stay queued");
	(void)world_frame(&w, (abyssal_engine_graphics_pipeline){ 0 }, &stats);
	CHECK(6u == w.gpu->releases && 2u == w.engine->retire.count, "frame 2: 3 more");
	(void)world_frame(&w, (abyssal_engine_graphics_pipeline){ 0 }, &stats);
	CHECK(PIPELINES == w.gpu->releases && 0u == w.engine->retire.count, "frame 3: the last 2, nothing dropped");
	int ordered = 1;
	const char* previous = w.gpu->trace;
	for(i = 0; i < PIPELINES; i++)
	{
		char needle[40];
		snprintf(needle, sizeof(needle), "release 0x%016" PRIx64 "\n", w.pipelines[i].id);
		const char* at = strstr(w.gpu->trace, needle);
		if(NULL == at || at < previous)
			ordered = 0;
		else
			previous = at;
	}
	CHECK(ordered, "released in destroy order");
	world_close(&w, failures);
}

static void test_minimized(int* failures)
{
	world w;
	abyssal_engine_frame_stats stats;
	uint32_t i = 0;
	world_open(&w, 0, failures);
	if(NULL == w.engine)
		return;
	(void)world_frame(&w, w.pipelines[0], &stats);
	abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_RESIZED, 0, 0);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &ev, 1), "minimized");
	const uint64_t idle = w.gpu->idle_waits;
	int all_minimized = 1, queue_bounded = 1;
	for(i = 0; i < 100u; i++)
	{
		if(i < PIPELINES)
			(void)abyssal_engine_destroy_graphics_pipeline(w.engine, w.pipelines[i]);
		(void)world_frame(&w, w.pipelines[PIPELINES - 1u], &stats);
		if(ABYSSAL_FRAME_SKIP_MINIMIZED != stats.skip_reason || 0u != stats.rendered)
			all_minimized = 0;
		if(1u < w.engine->retire.count)
			queue_bounded = 0;
	}
	CHECK(all_minimized, "100 frames skipped as MINIMIZED");
	CHECK(queue_bounded && 0u == w.engine->retire.count && PIPELINES == w.gpu->releases, "destroys retired while minimized");
	CHECK(idle == w.gpu->idle_waits, "no device wait while minimized");

	// Destroyed between two frames after a skipped one, then the restore waits for the device:
	// the closed frame has no GPU work, so its serial is complete and the entry goes at once
	// Détruit entre deux frames après une frame ignorée : la restauration attend le device
	abyssal_engine_graphics_pipeline late = { 0 };
	CHECK(RETURN_SUCCESS == abyssal_engine_create_graphics_pipeline(w.engine, &(w.desc.desc), &late), "pipeline created while minimized");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, late), "destroy between frames");
	CHECK(1u == w.engine->retire.count && w.engine->serials.recording == w.engine->retire.head->serial
	      && w.engine->serials.submitted < w.engine->serials.recording, "queued with the skipped frame's serial");
	ev = frame_test_event(ABYSSAL_EV_SURFACE_RESIZED, 640, 480);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &ev, 1), "restored");
	CHECK(idle < w.gpu->idle_waits && 0u == w.engine->retire.count && PIPELINES + 1u == w.gpu->releases,
	      "the restore waited for the device: the closed skipped frame is complete, released at once");
	world_close(&w, failures);
}

static void test_device_waits(int* failures)
{
	world w;
	abyssal_engine_frame_stats stats;
	world_open(&w, 0, failures);
	if(NULL == w.engine)
		return;
	(void)world_frame(&w, w.pipelines[0], &stats);
	w.gpu->hold_fences = 1u;
	(void)world_frame(&w, w.pipelines[0], &stats);

	// Surface cycle: SURFACE_DESTROYED waits for the device -> every ready entry released at once
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, w.pipelines[0]), "destroy in flight");
	uint64_t idle = w.gpu->idle_waits;
	abyssal_engine_event ev = frame_test_event(ABYSSAL_EV_SURFACE_DESTROYED, 0, 0);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &ev, 1), "SURFACE_DESTROYED");
	CHECK(idle + 1u == w.gpu->idle_waits && 1u == released(&w, w.pipelines[0]) && 0u == w.engine->retire.count,
	      "surface loss: one device wait, released at once");
	CHECK(RETURN_SUCCESS == world_frame(&w, w.pipelines[1], &stats) && ABYSSAL_FRAME_SKIP_NO_SURFACE == stats.skip_reason,
	      "skip NO_SURFACE");
	ev = frame_test_event(ABYSSAL_EV_SURFACE_CREATED, 640, 480);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &ev, 1), "SURFACE_CREATED again");
	CHECK(RETURN_SUCCESS == world_frame(&w, w.pipelines[1], &stats) && 1u == stats.rendered, "renders after the cycle");

	// Swapchain recreation in the frame (OUT_OF_DATE): released inside that frame
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, w.pipelines[1]), "destroy in flight (2)");
	w.gpu->acquire_out_of_date = 1u;
	idle = w.gpu->idle_waits;
	CHECK(RETURN_SUCCESS == world_frame(&w, w.pipelines[2], &stats) && ABYSSAL_FRAME_SKIP_SWAPCHAIN_RECREATED == stats.skip_reason,
	      "skip SWAPCHAIN_RECREATED");
	CHECK(idle < w.gpu->idle_waits && 1u == released(&w, w.pipelines[1]), "recreation waited for the device and released it");

	// Resize (swapchain recreated by the event): same
	CHECK(RETURN_SUCCESS == world_frame(&w, w.pipelines[2], &stats) && 1u == stats.rendered, "rendered");
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, w.pipelines[2]), "destroy in flight (3)");
	ev = frame_test_event(ABYSSAL_EV_SURFACE_RESIZED, 320, 200);
	CHECK(RETURN_SUCCESS == abyssal_engine_handle_events(w.engine, &ev, 1) && 1u == released(&w, w.pipelines[2]),
	      "resize waited for the device and released it");

	// Surface lost at acquire: skip ERROR + GRAPHICS_SURFACE_EXCEPTION, then NO_SURFACE
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, w.pipelines[3]), "destroy in flight (4)");
	w.gpu->acquire_error = GRAPHICS_SURFACE_EXCEPTION;
	CHECK(GRAPHICS_SURFACE_EXCEPTION == world_frame(&w, w.pipelines[4], &stats) && ABYSSAL_FRAME_SKIP_ERROR == stats.skip_reason
	      && 0u == stats.has_surface, "surface lost: skip ERROR, surface gone");
	CHECK(1u == released(&w, w.pipelines[3]), "surface loss waited for the device and released it");
	CHECK(RETURN_SUCCESS == world_frame(&w, w.pipelines[4], &stats) && ABYSSAL_FRAME_SKIP_NO_SURFACE == stats.skip_reason,
	      "then skip NO_SURFACE (no error loop)");
	world_close(&w, failures);
}

static void test_failed_submit(int* failures)
{
	world w;
	abyssal_engine_frame_stats stats;
	world_open(&w, 0, failures);
	if(NULL == w.engine)
		return;
	(void)world_frame(&w, w.pipelines[0], &stats);
	const uint64_t submitted = w.engine->serials.submitted;
	const uint64_t idle = w.gpu->idle_waits;
	w.gpu->submit_error = GRAPHICS_RENDER_EXCEPTION;
	w.now += STEP_NS;
	abyssal_engine_acquired_frame* frame = NULL;
	abyssal_engine_frame_skip skip = ABYSSAL_FRAME_SKIP_ERROR;
	abyssal_engine_cmd* cmd = NULL;
	(void)abyssal_engine_frame_begin(w.engine, w.now, NULL, 0, NULL, 0);
	(void)abyssal_engine_frame_acquire(w.engine, &frame, &skip);
	CHECK(RETURN_SUCCESS == abyssal_engine_pass_begin(frame, NULL, &cmd), "pass");
	abyssal_engine_cmd_bind_pipeline(cmd, w.pipelines[1]);
	(void)abyssal_engine_pass_end(cmd);
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, w.pipelines[1]), "destroy in the failing frame");
	const uint64_t serial = w.engine->serials.recording;
	CHECK(GRAPHICS_RENDER_EXCEPTION == abyssal_engine_frame_end(w.engine, &stats, sizeof(stats)) && 0u == stats.rendered, "submit failed");
	CHECK(submitted == w.engine->serials.submitted && 1u == w.engine->retire.count, "nothing submitted, entry queued");
	CHECK(RETURN_SUCCESS == world_frame(&w, w.pipelines[0], &stats), "next frame");
	CHECK(serial <= w.engine->serials.completed && 1u == released(&w, w.pipelines[1]), "failed frame's serial consumed: released");
	CHECK(idle == w.gpu->idle_waits, "no device wait");
	world_close(&w, failures);
}

static void test_teardown(int* failures)
{
	world w;
	abyssal_engine_frame_stats stats;
	world_open(&w, 0, failures);
	if(NULL == w.engine)
		return;
	(void)world_frame(&w, w.pipelines[0], &stats);
	w.gpu->hold_fences = 1u;
	(void)world_frame(&w, w.pipelines[1], &stats);
	(void)abyssal_engine_destroy_graphics_pipeline(w.engine, w.pipelines[0]);
	(void)abyssal_engine_destroy_graphics_pipeline(w.engine, w.pipelines[1]);
	(void)abyssal_engine_destroy_graphics_pipeline(w.engine, w.pipelines[2]);
	CHECK(3u == w.engine->retire.count && 0u == w.gpu->releases, "3 queued in flight");
	fake_gpu_clear_trace(w.gpu);
	const uint64_t idle = w.gpu->idle_waits;
	fake_gpu* gpu = w.gpu;
	abyssal_engine_destroy(w.engine);
	w.engine = NULL;
	CHECK(PIPELINES == gpu->releases, "teardown released the 3 queued and the 5 live pipelines");
	const char* wait = strstr(gpu->trace, "wait_idle\n");
	const char* first = strstr(gpu->trace, "release 0x");
	CHECK(NULL != wait && NULL != first && wait < first && idle < gpu->idle_waits, "device waited before the first release");
	world_close(&w, failures);
}

static void test_thread_check(int* failures)
{
	world w;
	world_open(&w, 1, failures);
	if(NULL == w.engine)
		return;
	w.host_data->thread_value = 8u;
	abyssal_engine_destroy(w.engine);
	CHECK(ENGINE_THREAD_EXCEPTION == abyssal_engine_last_error(w.engine).code, "destroy from another thread refused (debug)");
	CHECK(ENGINE_THREAD_EXCEPTION == abyssal_engine_destroy_graphics_pipeline(w.engine, w.pipelines[0]), "pipeline destroy refused too");
	w.host_data->thread_value = 7u;
	CHECK(RETURN_SUCCESS == abyssal_engine_destroy_graphics_pipeline(w.engine, w.pipelines[0]), "engine thread accepted");
	world_close(&w, failures);
}

int main(void)
{
	int failures = 0;
	test_in_flight(&failures);
	test_inside_pass(&failures);
	test_per_frame_bound(&failures);
	test_minimized(&failures);
	test_device_waits(&failures);
	test_failed_submit(&failures);
	test_teardown(&failures);
	test_thread_check(&failures);
	if(0 != failures)
	{
		fprintf(stderr, "036_test_deferred_destruction: %d failure(s)\n", failures);
		return 1;
	}
	printf("036_test_deferred_destruction: OK\n");
	return 0;
}
