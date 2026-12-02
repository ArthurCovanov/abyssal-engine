/**
 * @file    059_test_vulkan_faults.c
 * @brief   Vulkan backend error paths on a real device (Mission 0005):
 *          host allocation failures of the setup (every allocation of
 *          renderer_init + renderer_create_resources fails once, full
 *          rollback, no leak) and the frame-path error policy driven by
 *          renderer_test_inject_fault (bounded waits, acquired image
 *          released, sticky LOST state, no hang), with the Khronos
 *          validation layer counting the messages when it is installed.
 *
 * @details Windows only (a bare Win32 window gives the surface: the engine
 *          library stays GLFW-free); exit code 77 (skipped) elsewhere or
 *          when no Vulkan device / surface is usable. Linked with
 *          -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free: the
 *          wrappers fail the Nth allocation of the statically linked code
 *          (engine, vulkan_utils) and count the live blocks.
 *          Usage: 059_test_vulkan_faults [--log <file>] (stdout of the
 *          engine, validation messages included, goes to the log).
 *
 * @par Français
 *          Chemins d'erreur du backend Vulkan sur un vrai GPU : échecs
 *          d'allocation hôte de la mise en place (repli complet, sans fuite)
 *          et politique d'erreur du chemin de frame par injection de fautes.
 *
 * @note    Abyssal Engine
 */
#if defined(_WIN32)
#define VK_USE_PLATFORM_WIN32_KHR
#include <windows.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "rendering/vulkan/vulkan_renderer.h"
#include "core/engine_tuning.h"
#include "memory/allocator.h"

#define SKIP_CODE 77

static int g_failures = 0;
#define CHECK(cond, msg) do { if(cond) { fprintf(stderr, "  ok   %s\n", msg); } else { fprintf(stderr, "  FAIL %s (line %d)\n", msg, __LINE__); g_failures++; } } while(0)

/* ------------------------------------------------------------------ */
/* Allocation wrappers (test-only globals)                             */
/* ------------------------------------------------------------------ */

static int g_tracking = 0;           /* count and fail only inside a sweep run */
static unsigned long g_calls = 0;    /* wrapped allocations of the run */
static unsigned long g_fail_at = 0;  /* 1-based allocation that fails (0: none) */
static long g_live = 0;              /* blocks allocated - freed during the run */

void* __real_malloc(size_t size);
void* __real_calloc(size_t count, size_t size);
void* __real_realloc(void* ptr, size_t size);
void __real_free(void* ptr);

static int fail_now(void)
{
	if(!g_tracking)
		return 0;
	g_calls++;
	return g_calls == g_fail_at;
}


/* Prototypes for ld --wrap interposers (must stay external). / Prototypes des interposeurs --wrap */
void* __wrap_malloc(size_t size);
void* __wrap_calloc(size_t count, size_t size);
void* __wrap_realloc(void* ptr, size_t size);
void __wrap_free(void* ptr);
void* __wrap_malloc(size_t size)
{
	if(fail_now())
		return NULL;
	void* p = __real_malloc(size);
	if(g_tracking && NULL != p)
		g_live++;
	return p;
}

void* __wrap_calloc(size_t count, size_t size)
{
	if(fail_now())
		return NULL;
	void* p = __real_calloc(count, size);
	if(g_tracking && NULL != p)
		g_live++;
	return p;
}

void* __wrap_realloc(void* ptr, size_t size)
{
	if(fail_now())
		return NULL;
	void* p = __real_realloc(ptr, size);
	if(g_tracking && NULL == ptr && NULL != p)
		g_live++;
	return p;
}

void __wrap_free(void* ptr)
{
	if(g_tracking && NULL != ptr)
		g_live--;
	__real_free(ptr);
}

#if defined(_WIN32)

/* ------------------------------------------------------------------ */
/* Win32 window + surface                                              */
/* ------------------------------------------------------------------ */

typedef struct test_window
{
	HWND hwnd;
	HINSTANCE instance;
} test_window;

static const char* const k_extensions[2] = { VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME };

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
	return DefWindowProcA(hwnd, msg, wparam, lparam);
}

static int window_open(test_window* window)
{
	WNDCLASSA wc;
	memset(&wc, 0, sizeof(wc));
	window->instance = GetModuleHandleA(NULL);
	wc.lpfnWndProc = window_proc;
	wc.hInstance = window->instance;
	wc.lpszClassName = "abyssal_059_faults";
	RegisterClassA(&wc);
	window->hwnd = CreateWindowExA(0, wc.lpszClassName, "059 Vulkan faults", WS_OVERLAPPEDWINDOW, 0, 0, 320, 240,
	                               NULL, NULL, window->instance, NULL);
	if(NULL == window->hwnd)
		return 0;
	ShowWindow(window->hwnd, SW_SHOWNOACTIVATE);
	return 1;
}

static void window_pump(void)
{
	MSG msg;
	while(PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE))
	{
		TranslateMessage(&msg);
		DispatchMessageA(&msg);
	}
}

static abyssal_engine_status create_surface(void* user, void* vk_instance, uint64_t* vk_surface)
{
	test_window* window = (test_window*)user;
	VkWin32SurfaceCreateInfoKHR info;
	VkSurfaceKHR surface = VK_NULL_HANDLE;
	memset(&info, 0, sizeof(info));
	info.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
	info.hinstance = window->instance;
	info.hwnd = window->hwnd;
	if(VK_SUCCESS != vkCreateWin32SurfaceKHR((VkInstance)vk_instance, &info, NULL, &surface))
		return GRAPHICS_SURFACE_EXCEPTION;
	*vk_surface = (uint64_t)surface;
	return RETURN_SUCCESS;
}

/* ------------------------------------------------------------------ */
/* Renderer harness                                                    */
/* ------------------------------------------------------------------ */

typedef struct harness
{
	renderer* r;
	engine_memory memory;
	engine_tuning tuning;
	abyssal_engine_host host;
} harness;

static void harness_setup(harness* h, test_window* window, int debug)
{
	renderer_desc desc;
	memset(&desc, 0, sizeof(desc));
	engine_tuning_defaults(&(h->tuning));
	h->tuning.frame_wait_timeout_ns = 500000000ull; // 0.5 s: a hang would show as a slow test
	h->tuning.acquire_timeout_ns = 500000000ull;
	(void)engine_memory_init(&(h->memory), NULL);
	memset(&(h->host), 0, sizeof(h->host));
	h->host.user = window;
	h->host.vk_instance_extensions = k_extensions;
	h->host.vk_instance_extension_count = 2u;
	h->host.vk_create_surface = create_surface;
	desc.host = &(h->host);
	desc.memory = &(h->memory);
	desc.tuning = &(h->tuning);
	desc.debug = debug;
	h->r = (renderer*)__real_calloc(1, renderer_state_size());
	renderer_setup(h->r, &desc);
}

static void harness_teardown(harness* h)
{
	renderer_shutdown(h->r);
	__real_free(h->r);
	h->r = NULL;
}

static double now_seconds(void)
{
	return (double)clock() / (double)CLOCKS_PER_SEC;
}

/** One frame: wait, acquire, a clear pass, end. Returns the first non-success status (0 = all OK). */
static abyssal_engine_status run_frame(harness* h, renderer_acquire_result* acquired, renderer_frame_result* ended)
{
	uint32_t signalled = 0;
	const float clear[4] = { 0.1f, 0.2f, 0.3f, 1.0f };
	abyssal_engine_status first = RETURN_SUCCESS;
	window_pump();
	memset(ended, 0, sizeof(*ended));
	AbyssalReturnInfo info = renderer_frame_wait(h->r, &signalled);
	if(RETURN_SUCCESS != info.code)
		first = info.code;
	info = renderer_frame_acquire(h->r, acquired);
	if(RETURN_SUCCESS != info.code && RETURN_SUCCESS == first)
		first = info.code;
	if(RENDERER_ACQUIRED == acquired->status)
	{
		renderer_pass_begin(h->r, clear);
		renderer_pass_end(h->r);
		info = renderer_frame_end(h->r, ended);
		if(RETURN_SUCCESS != info.code && RETURN_SUCCESS == first)
			first = info.code;
	}
	return first;
}

static int run_clean_frames(harness* h, int count)
{
	renderer_acquire_result acquired;
	renderer_frame_result ended;
	int i = 0;
	int ok = 1;
	for(i = 0; i < count; i++)
		ok &= (RETURN_SUCCESS == run_frame(h, &acquired, &ended) && RENDERER_ACQUIRED == acquired.status && ended.rendered);
	return ok;
}

/* ------------------------------------------------------------------ */
/* Part A: host allocation failures of the setup                       */
/* ------------------------------------------------------------------ */

static int sweep_setup(test_window* window, int debug, int with_surface, const char* label)
{
	harness h;
	unsigned long total = 0;
	unsigned long n = 0;
	int leaks = 0;
	int crashes_avoided = 0;
	int failures_reported = 0;
	char message[256];

	// Reference run: count the allocations / exécution de référence
	harness_setup(&h, window, debug);
	g_tracking = 1; g_calls = 0; g_fail_at = 0; g_live = 0;
	AbyssalReturnInfo info = renderer_init(h.r);
	if(RETURN_SUCCESS == info.code && with_surface)
		info = renderer_create_resources(h.r, 320u, 240u);
	renderer_shutdown(h.r);
	total = g_calls;
	g_tracking = 0;
	__real_free(h.r);
	if(RETURN_SUCCESS != info.code)
		return -1;
	snprintf(message, sizeof(message), "%s: reference run succeeds, %lu host allocation(s), balance %ld", label, total, g_live);
	CHECK(0 == g_live, message);

	for(n = 1; n <= total; n++)
	{
		harness_setup(&h, window, debug);
		g_tracking = 1; g_calls = 0; g_fail_at = n; g_live = 0;
		info = renderer_init(h.r);
		if(RETURN_SUCCESS == info.code && with_surface)
			info = renderer_create_resources(h.r, 320u, 240u);
		failures_reported += (RETURN_SUCCESS != info.code);
		renderer_shutdown(h.r);
		g_tracking = 0;
		g_fail_at = 0;
		__real_free(h.r);
		if(0 != g_live)
		{
			leaks++;
			fprintf(stderr, "    leak: failing allocation %lu/%lu leaves %ld block(s) (status %d)\n", n, total, g_live, (int)info.code);
		}
		crashes_avoided++;
	}
	snprintf(message, sizeof(message), "%s: %d failing run(s) rolled back without crash (%d reported a failure), no leak",
	         label, crashes_avoided, failures_reported);
	CHECK(0 == leaks, message);
	return 0;
}

/* ------------------------------------------------------------------ */
/* Part B: frame-path fault injection                                  */
/* ------------------------------------------------------------------ */

static void frame_faults(test_window* window, int debug)
{
	harness h;
	renderer_acquire_result acquired;
	renderer_frame_result ended;
	abyssal_engine_status status;
	int i = 0;

	harness_setup(&h, window, debug);
	if(RETURN_SUCCESS != renderer_init(h.r).code || RETURN_SUCCESS != renderer_create_resources(h.r, 320u, 240u).code)
	{
		fprintf(stderr, "  FAIL renderer setup for the frame faults\n");
		g_failures++;
		harness_teardown(&h);
		return;
	}
	CHECK(run_clean_frames(&h, 3), "3 clean frames");

	// Record / submit / present failures after a successful acquire: image released, next frame clean
	static const struct { renderer_test_fault fault; const char* name; } k_released[] = {
		{ RENDERER_FAULT_BEGIN, "begin failure: frame skipped with an error, image released (swapchain recreated), next frames clean" },
		{ RENDERER_FAULT_END, "end failure: frame skipped with an error, image released (swapchain recreated), next frames clean" },
		{ RENDERER_FAULT_SUBMIT, "submit failure: frame skipped with an error, image released (swapchain recreated), next frames clean" },
		{ RENDERER_FAULT_PRESENT, "present not queued after a real submit: error reported, image released and present semaphores rebuilt (swapchain recreated), next frames clean" },
		{ RENDERER_FAULT_IMAGE_FENCE_TIMEOUT, "image fence timeout after acquire: frame skipped, image released within the bound (swapchain recreated), next frames clean" },
	};
	for(i = 0; i < (int)(sizeof(k_released) / sizeof(k_released[0])); i++)
	{
		renderer_test_inject_fault(h.r, k_released[i].fault, 1u);
		status = run_frame(&h, &acquired, &ended);
		const int released_ok = (GRAPHICS_RENDER_EXCEPTION == status)
		                        && (acquired.swapchain_recreated || ended.swapchain_recreated)
		                        && (RENDERER_FAULT_PRESENT == k_released[i].fault ? ended.rendered : !ended.submitted);
		CHECK(released_ok && !renderer_is_lost(h.r) && run_clean_frames(&h, 3), k_released[i].name);
	}

	// Swapchain recreation failures while releasing an image: old swapchain destroyed (image released),
	// no swapchain, the next acquire retries the recreation, then clean frames
	static const struct { renderer_test_fault fault; const char* name; } k_recreate[] = {
		{ RENDERER_FAULT_SWAPCHAIN_CREATE, "swapchain create failure during an image release: error, no swapchain, next acquire recreates it, next frames clean" },
		{ RENDERER_FAULT_SWAPCHAIN_IMAGES, "swapchain image enumeration failure during an image release: new swapchain destroyed, next acquire recreates it, next frames clean" },
	};
	for(i = 0; i < (int)(sizeof(k_recreate) / sizeof(k_recreate[0])); i++)
	{
		renderer_test_inject_fault(h.r, RENDERER_FAULT_BEGIN, 1u);
		renderer_test_inject_fault(h.r, k_recreate[i].fault, 1u);
		status = run_frame(&h, &acquired, &ended);
		const int failed_ok = (RETURN_SUCCESS != status) && !renderer_is_lost(h.r) && acquired.swapchain_recreated;
		status = run_frame(&h, &acquired, &ended);
		const int retried_ok = (RETURN_SUCCESS == status) && (RENDERER_SKIP_RECREATED == acquired.status) && acquired.swapchain_recreated;
		CHECK(failed_ok && retried_ok && run_clean_frames(&h, 3), k_recreate[i].name);
	}

	// Slot fence timeout: the frame is skipped (nothing acquired, the slot command buffer untouched)
	renderer_test_inject_fault(h.r, RENDERER_FAULT_FENCE_TIMEOUT, 1u);
	status = run_frame(&h, &acquired, &ended);
	CHECK(GRAPHICS_RENDER_EXCEPTION == status && RENDERER_SKIP_ERROR == acquired.status && !ended.submitted
	      && run_clean_frames(&h, 3), "slot fence timeout: frame skipped, nothing acquired, next frames clean");

	// Acquire timeouts are not GPU failures: never LOST
	renderer_test_inject_fault(h.r, RENDERER_FAULT_ACQUIRE_TIMEOUT, 5u);
	for(i = 0; i < 5; i++)
		status = run_frame(&h, &acquired, &ended);
	CHECK(GRAPHICS_RENDER_EXCEPTION == status && !renderer_is_lost(h.r) && run_clean_frames(&h, 2),
	      "5 acquire timeouts in a row: frames skipped, renderer not lost");

	// renderer_lost_failures (3) consecutive failures: sticky LOST, every later call returns at once
	renderer_test_inject_fault(h.r, RENDERER_FAULT_SUBMIT, 3u);
	for(i = 0; i < 3; i++)
		status = run_frame(&h, &acquired, &ended);
	CHECK(GRAPHICS_DEVICE_LOST_EXCEPTION == status && renderer_is_lost(h.r), "3 consecutive submit failures: renderer LOST");
	const double start = now_seconds();
	int lost_frames = 0;
	for(i = 0; i < 20; i++)
		lost_frames += (GRAPHICS_DEVICE_LOST_EXCEPTION == run_frame(&h, &acquired, &ended) && RENDERER_SKIP_ERROR == acquired.status);
	CHECK(20 == lost_frames && (now_seconds() - start) < 0.5, "LOST is sticky: 20 later frames return DEVICE_LOST at once (no wait)");
	harness_teardown(&h);
	CHECK(1, "shutdown of a LOST renderer returns");

	// Hung GPU: an acquired image that cannot be released within the bound makes the renderer LOST at once,
	// without any unbounded wait; later frames return at once; shutdown returns
	static const struct { renderer_test_fault fault; const char* name; } k_hung[] = {
		{ RENDERER_FAULT_IMAGE_FENCE_TIMEOUT, "image fence timeout + idle timeout (hung GPU): LOST at once, no unbounded wait, later frames return at once" },
		{ RENDERER_FAULT_BEGIN, "record failure + idle timeout (hung GPU): LOST at once, no unbounded wait, later frames return at once" },
		{ RENDERER_FAULT_PRESENT, "present not queued + idle timeout (hung GPU): LOST at once, no unbounded wait, later frames return at once" },
	};
	for(i = 0; i < (int)(sizeof(k_hung) / sizeof(k_hung[0])); i++)
	{
		harness_setup(&h, window, debug);
		if(RETURN_SUCCESS == renderer_init(h.r).code && RETURN_SUCCESS == renderer_create_resources(h.r, 320u, 240u).code
		   && run_clean_frames(&h, 2))
		{
			const uint64_t idle = renderer_idle_count(h.r);
			renderer_test_inject_fault(h.r, k_hung[i].fault, 1u);
			renderer_test_inject_fault(h.r, RENDERER_FAULT_IDLE_TIMEOUT, 1u);
			const double hung_start = now_seconds();
			status = run_frame(&h, &acquired, &ended);
			int later = 0;
			int k = 0;
			for(k = 0; k < 5; k++)
				later += (GRAPHICS_DEVICE_LOST_EXCEPTION == run_frame(&h, &acquired, &ended));
			CHECK(GRAPHICS_DEVICE_LOST_EXCEPTION == status && renderer_is_lost(h.r) && 5 == later
			      && idle == renderer_idle_count(h.r) && (now_seconds() - hung_start) < 0.5, k_hung[i].name);
		}
		else
		{
			fprintf(stderr, "  FAIL renderer setup for the hung-GPU case %d\n", i);
			g_failures++;
		}
		harness_teardown(&h);
	}

	// A swapchain recreation that keeps failing ends in LOST after renderer_lost_failures (3) frames
	harness_setup(&h, window, debug);
	if(RETURN_SUCCESS == renderer_init(h.r).code && RETURN_SUCCESS == renderer_create_resources(h.r, 320u, 240u).code)
	{
		renderer_test_inject_fault(h.r, RENDERER_FAULT_BEGIN, 1u);
		renderer_test_inject_fault(h.r, RENDERER_FAULT_SWAPCHAIN_CREATE, 3u);
		int lost_after = 0;
		for(i = 1; i <= 4 && 0 == lost_after; i++)
		{
			status = run_frame(&h, &acquired, &ended);
			lost_after = renderer_is_lost(h.r) ? i : 0;
		}
		CHECK(3 == lost_after && GRAPHICS_DEVICE_LOST_EXCEPTION == status,
		      "swapchain recreation failing on every retry: counted each frame, LOST on the 3rd (no silent skip loop)");
	}
	harness_teardown(&h);

	// Acquire timeouts: renderer_lost_acquire_timeouts in a row make the renderer LOST (no silent skip loop)
	harness_setup(&h, window, debug);
	h.tuning.renderer_lost_acquire_timeouts = 4u;
	if(RETURN_SUCCESS == renderer_init(h.r).code && RETURN_SUCCESS == renderer_create_resources(h.r, 320u, 240u).code)
	{
		renderer_test_inject_fault(h.r, RENDERER_FAULT_ACQUIRE_TIMEOUT, 3u);
		for(i = 0; i < 3; i++)
			status = run_frame(&h, &acquired, &ended);
		const int not_yet = (GRAPHICS_RENDER_EXCEPTION == status) && !renderer_is_lost(h.r);
		CHECK(not_yet && run_clean_frames(&h, 1), "3 acquire timeouts (limit 4) then an image: counter reset, not lost");
		renderer_test_inject_fault(h.r, RENDERER_FAULT_ACQUIRE_TIMEOUT, 4u);
		for(i = 0; i < 4; i++)
			status = run_frame(&h, &acquired, &ended);
		CHECK(GRAPHICS_DEVICE_LOST_EXCEPTION == status && renderer_is_lost(h.r), "4 acquire timeouts in a row (limit 4): renderer LOST");
	}
	harness_teardown(&h);

	// DEVICE_LOST from the submit: LOST at once
	harness_setup(&h, window, debug);
	if(RETURN_SUCCESS == renderer_init(h.r).code && RETURN_SUCCESS == renderer_create_resources(h.r, 320u, 240u).code)
	{
		renderer_test_inject_fault(h.r, RENDERER_FAULT_SUBMIT_DEVICE_LOST, 1u);
		status = run_frame(&h, &acquired, &ended);
		CHECK(GRAPHICS_DEVICE_LOST_EXCEPTION == status && renderer_is_lost(h.r), "submit DEVICE_LOST: renderer LOST at once");
	}
	harness_teardown(&h);

	// DEVICE_LOST from the device wait: completion not advanced, LOST
	harness_setup(&h, window, debug);
	if(RETURN_SUCCESS == renderer_init(h.r).code && RETURN_SUCCESS == renderer_create_resources(h.r, 320u, 240u).code)
	{
		const uint64_t idle = renderer_idle_count(h.r);
		renderer_test_inject_fault(h.r, RENDERER_FAULT_IDLE_DEVICE_LOST, 1u);
		renderer_wait_idle(h.r);
		CHECK(idle == renderer_idle_count(h.r) && renderer_is_lost(h.r),
		      "device wait DEVICE_LOST: idle count unchanged (no completion), renderer LOST");
	}
	harness_teardown(&h);
}

/** Validation messages written by the engine debug callback in the captured stdout. */
static int count_validation_messages(const char* path)
{
	char line[1024];
	int count = 0;
	FILE* file = fopen(path, "r");
	if(NULL == file)
		return -1;
	while(NULL != fgets(line, sizeof(line), file))
	{
		if(NULL != strstr(line, "validation layer:"))
		{
			count++;
			if(count <= 5)
				fprintf(stderr, "    %s", line);
		}
	}
	fclose(file);
	return count;
}

int main(int argc, char** argv)
{
	test_window window;
	const char* log_path = "059_test_vulkan_faults.log";
	int i = 0;
	for(i = 1; i + 1 < argc; i++)
	{
		if(0 == strcmp(argv[i], "--log"))
			log_path = argv[i + 1];
	}
	fprintf(stderr, "Abyssal Engine Vulkan fault tests (setup OOM sweep + frame-path error policy)\n");
	if(!window_open(&window))
	{
		fprintf(stderr, "SKIP: no Win32 window\n");
		return SKIP_CODE;
	}
	// Engine output (validation messages included) to the log; results on stderr
	// Sortie du moteur (messages de validation compris) dans le journal ; résultats sur stderr
	if(NULL == freopen(log_path, "w", stdout))
	{
		fprintf(stderr, "SKIP: cannot open %s\n", log_path);
		return SKIP_CODE;
	}
	setvbuf(stdout, NULL, _IONBF, 0);

	if(0 != sweep_setup(&window, 0, 1, "renderer_init + create_resources (debug 0)"))
	{
		fclose(stdout);
		fprintf(stderr, "SKIP: no usable Vulkan device / surface\n");
		return SKIP_CODE;
	}
	(void)sweep_setup(&window, 2, 0, "renderer_init with synchronization validation (debug 2)");
	frame_faults(&window, 1);
	fflush(stdout);
	(void)freopen("NUL", "w", stdout);

	// The validation layer must stay silent on every error path / la couche reste silencieuse
	FILE* log = fopen(log_path, "r");
	int layer_used = 0;
	if(NULL != log)
	{
		char line[1024];
		while(NULL != fgets(line, sizeof(line), log))
			layer_used |= (NULL == strstr(line, "VK_LAYER_KHRONOS_validation is not installed")) ? 0 : 2;
		fclose(log);
	}
	if(2 == layer_used)
		fprintf(stderr, "  note: VK_LAYER_KHRONOS_validation not installed, validation not checked\n");
	else
	{
		const int messages = count_validation_messages(log_path);
		if(0 == messages)
			fprintf(stderr, "  ok   no validation message on any error path\n");
		else
		{
			fprintf(stderr, "  FAIL %d validation message(s), see %s\n", messages, log_path);
			g_failures++;
		}
	}
	fprintf(stderr, (0 == g_failures) ? "All Vulkan fault tests passed\n" : "%d Vulkan fault test(s) FAILED\n", g_failures);
	return (0 == g_failures) ? 0 : 1;
}

#else

int main(void)
{
	fprintf(stderr, "SKIP: the Vulkan fault test needs a Win32 surface (Windows only)\n");
	return SKIP_CODE;
}

#endif
