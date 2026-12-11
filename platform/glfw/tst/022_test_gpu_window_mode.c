/* Scripted GLFW/Vulkan window test. Exit 77 if no window system or GPU. */
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <vulkan/vulkan.h>

#include <stdio.h>
#include <string.h>

#include "platform_glfw.h"
#include "window/glfw_surface.h"
#include "gpu_test_select.h"

#define CHECK(expr) do { if(!(expr)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); goto cleanup; } } while(0)

static unsigned surface_creates;

static abyssal_engine_status count_surface_create(void* user, void* instance, uint64_t* surface)
{
	++surface_creates;
	return glfw_surface_create(user, instance, surface);
}

static int validation_available(void)
{
	VkLayerProperties layers[64];
	uint32_t count = (uint32_t)(sizeof(layers) / sizeof(layers[0]));
	VkResult rc = vkEnumerateInstanceLayerProperties(&count, layers);
	if(rc != VK_SUCCESS && rc != VK_INCOMPLETE)
		return 0;
	for(uint32_t i = 0; i < count; ++i)
		if(strcmp(layers[i].layerName, "VK_LAYER_KHRONOS_validation") == 0)
			return 1;
	return 0;
}

static int frame(abyssal_platform_glfw* platform, abyssal_engine* engine,
                 abyssal_engine_frame_stats* stats, unsigned* resizes)
{
	abyssal_engine_event events[256];
	uint32_t count;
	abyssal_platform_glfw_poll_events(platform, events, 256, &count);
	for(uint32_t i = 0; i < count; ++i)
		if(events[i].type == ABYSSAL_EV_SURFACE_RESIZED)
			++*resizes;
	return abyssal_engine_frame(engine, abyssal_platform_glfw_now_ns(), events, count,
	                            stats, sizeof(*stats)) == RETURN_SUCCESS;
}

static int exercise(int start_fullscreen, int validation)
{
	abyssal_platform_glfw_config pcfg;
	abyssal_engine_config cfg;
	abyssal_engine_host host;
	abyssal_platform_glfw* platform = NULL;
	abyssal_engine* engine = NULL;
	abyssal_engine_frame_stats stats;
	GLFWwindow* window;
	int result = 1, fullscreen = start_fullscreen;
	int saved_x = 0, saved_y = 0, saved_w = 0, saved_h = 0;
	unsigned resizes = 0;

	abyssal_platform_glfw_config_init(&pcfg);
	pcfg.title = "Window-mode GPU test";
	pcfg.fullscreen = start_fullscreen;
	pcfg.resizable = 1;
	pcfg.width = 640;
	pcfg.height = 480;
	if(abyssal_platform_glfw_init(&pcfg, &platform) != RETURN_SUCCESS)
	{
		fprintf(stderr, "SKIP: could not initialize GLFW window\n");
		return 77;
	}
	window = abyssal_platform_glfw_window_of(platform);
	CHECK(window != NULL && (glfwGetWindowMonitor(window) != NULL) == fullscreen);
	abyssal_platform_glfw_fill_host(platform, &host);
	host.vk_create_surface = count_surface_create;
	surface_creates = 0;
	abyssal_engine_config_init(&cfg);
	cfg.settings.debug = validation;
	(void)gpu_test_select(&cfg.settings);
	CHECK(abyssal_engine_create(&host, &cfg, &engine) == RETURN_SUCCESS);
	CHECK(frame(platform, engine, &stats, &resizes));

	for(int i = 0; i < 4; ++i)
	{
		if(!fullscreen)
		{
			glfwGetWindowPos(window, &saved_x, &saved_y);
			glfwGetWindowSize(window, &saved_w, &saved_h);
		}
		/* Exercise a queued toggle while windowed and minimized. */
		const int minimized = i == (start_fullscreen ? 1 : 0);
		if(minimized)
			glfwIconifyWindow(window);
		else
			glfwFocusWindow(window);
		abyssal_platform_glfw_request_fullscreen_toggle(platform);
		abyssal_platform_glfw_request_fullscreen_toggle(platform);
		CHECK((glfwGetWindowMonitor(window) != NULL) == fullscreen);
		if(minimized)
		{
			for(int j = 0; j < 60; ++j)
			{
				CHECK(frame(platform, engine, &stats, &resizes));
				if(stats.skip_reason == ABYSSAL_FRAME_SKIP_MINIMIZED)
					break;
				glfwWaitEventsTimeout(0.01);
			}
			CHECK(glfwGetWindowAttrib(window, GLFW_ICONIFIED));
			CHECK(stats.skip_reason == ABYSSAL_FRAME_SKIP_MINIMIZED);
			CHECK(glfwGetWindowMonitor(window) == NULL);
			glfwRestoreWindow(window);
			glfwFocusWindow(window);
		}
		fullscreen = !fullscreen;
		const unsigned before = resizes;
		for(int j = 0; j < 60; ++j)
		{
			CHECK(frame(platform, engine, &stats, &resizes));
			if((glfwGetWindowMonitor(window) != NULL) == fullscreen && stats.rendered && resizes > before)
				break;
			glfwWaitEventsTimeout(0.01);
		}
		CHECK((glfwGetWindowMonitor(window) != NULL) == fullscreen);
		CHECK(stats.rendered && resizes > before);
		CHECK(frame(platform, engine, &stats, &resizes) && stats.rendered);
		CHECK((glfwGetWindowMonitor(window) != NULL) == fullscreen);
		if(!fullscreen)
		{
			int x, y, w, h;
			glfwGetWindowPos(window, &x, &y);
			glfwGetWindowSize(window, &w, &h);
			CHECK(glfwGetWindowAttrib(window, GLFW_RESIZABLE));
			if(saved_w != 0)
				CHECK(x == saved_x && y == saved_y && w == saved_w && h == saved_h);
			else
				CHECK(w == 640 && h == 480);
		}
	}
	CHECK(surface_creates == 1);
	printf("PASS: %s start, 4 toggles, %u resize events, 1 Vulkan surface, rendered after each toggle\n",
	       start_fullscreen ? "fullscreen" : "windowed", resizes);
	result = 0;
cleanup:
	if(engine != NULL)
		(void)abyssal_engine_destroy(engine);
	abyssal_platform_glfw_shutdown(platform);
	return result;
}

int main(void)
{
	abyssal_engine_gpu gpu;
	size_t count = 0;
	if(abyssal_engine_list_gpus(&gpu, sizeof(gpu), 1, &count) != RETURN_SUCCESS || count == 0)
	{
		fprintf(stderr, "SKIP: no Vulkan GPU\n");
		return 77;
	}
	const int validation = validation_available();
	printf("VK_LAYER_KHRONOS_validation: %s\n", validation ? "requested" : "not available");
	int status = exercise(1, validation);
	return status ? status : exercise(0, validation);
}
