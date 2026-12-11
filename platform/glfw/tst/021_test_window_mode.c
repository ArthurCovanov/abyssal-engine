/* Headless window-mode tests: supply a fake desktop at the GLFW boundary. */
#define GLFW_INCLUDE_NONE
#include "window/glfw_window.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(expr) do { if(!(expr)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); return 1; } } while(0)

static char window_token, monitor_token;
#define WINDOW ((GLFWwindow*)(void*)&window_token)
#define MONITOR ((GLFWmonitor*)(void*)&monitor_token)

static GLFWmonitor* attached;
static int x = -40, y = 31, w = 640, h = 480;
static int focused = 1, iconified, has_monitor = 1, switches, refresh_rate;
static const GLFWvidmode video_mode = {1920, 1080, 8, 8, 8, 60};

int glfwGetWindowAttrib(GLFWwindow* window, int attrib)
{
	if(window != WINDOW)
		abort();
	return attrib == GLFW_FOCUSED ? focused : attrib == GLFW_ICONIFIED ? iconified : 0;
}

GLFWmonitor* glfwGetWindowMonitor(GLFWwindow* window)
{
	if(window != WINDOW)
		abort();
	return attached;
}

GLFWmonitor* glfwGetPrimaryMonitor(void) { return has_monitor ? MONITOR : NULL; }
const GLFWvidmode* glfwGetVideoMode(GLFWmonitor* monitor) { return monitor == MONITOR ? &video_mode : NULL; }

void glfwGetMonitorWorkarea(GLFWmonitor* monitor, int* ox, int* oy, int* ow, int* oh)
{
	if(monitor != MONITOR)
		abort();
	*ox = -100;
	*oy = 20;
	*ow = 1000;
	*oh = 800;
}

void glfwGetWindowPos(GLFWwindow* window, int* ox, int* oy)
{
	if(window != WINDOW)
		abort();
	*ox = x;
	*oy = y;
}

void glfwGetWindowSize(GLFWwindow* window, int* ow, int* oh)
{
	if(window != WINDOW)
		abort();
	*ow = w;
	*oh = h;
}

void glfwSetWindowMonitor(GLFWwindow* window, GLFWmonitor* monitor, int nx, int ny, int nw, int nh, int hz)
{
	if(window != WINDOW)
		abort();
	attached = monitor;
	x = nx;
	y = ny;
	w = nw;
	h = nh;
	refresh_rate = hz;
	++switches;
}

/* Unused creation/diagnostic calls must not escape to a real GLFW backend. */
void glfwWindowHint(int hint, int value) { (void)hint; (void)value; abort(); }
GLFWwindow* glfwCreateWindow(int width, int height, const char* title, GLFWmonitor* monitor, GLFWwindow* share)
{
	(void)width; (void)height; (void)title; (void)monitor; (void)share;
	abort();
}
void glfwShowWindow(GLFWwindow* window) { (void)window; abort(); }
void glfwFocusWindow(GLFWwindow* window) { (void)window; abort(); }
void glfwRequestWindowAttention(GLFWwindow* window) { (void)window; abort(); }
void glfwSetWindowPos(GLFWwindow* window, int xpos, int ypos) { (void)window; (void)xpos; (void)ypos; abort(); }
void glfwDestroyWindow(GLFWwindow* window) { (void)window; abort(); }

int main(void)
{
	glfw_window_mode state = {0};
	glfw_window_mode_apply(WINDOW, &state, 0, 0);
	CHECK(switches == 0);

	state.toggle_pending = 1;
	state.toggle_pending = 1; /* Two requests before the poll coalesce. */
	iconified = 1;
	glfw_window_mode_apply(WINDOW, &state, 0, 0);
	CHECK(state.toggle_pending && switches == 0);
	iconified = 0;
	focused = 0;
	glfw_window_mode_apply(WINDOW, &state, 0, 0);
	CHECK(state.toggle_pending && switches == 0);
	focused = 1;
	glfw_window_mode_apply(WINDOW, &state, 0, 0);
	CHECK(!state.toggle_pending && switches == 1 && attached == MONITOR);
	CHECK(w == 1920 && h == 1080 && refresh_rate == 60);
	glfw_window_mode_apply(WINDOW, &state, 0, 0);
	CHECK(switches == 1);

	state.toggle_pending = 1;
	glfw_window_mode_apply(WINDOW, &state, 0, 0);
	CHECK(attached == NULL && switches == 2);
	CHECK(x == -40 && y == 31 && w == 640 && h == 480);

	has_monitor = 0;
	state.toggle_pending = 1;
	glfw_window_mode_apply(WINDOW, &state, 0, 0);
	CHECK(!state.toggle_pending && attached == NULL && switches == 2);

	/* Fullscreen launch: no saved geometry. Fit the default to the work area. */
	attached = MONITOR;
	state = (glfw_window_mode){0};
	state.toggle_pending = 1;
	glfw_window_mode_apply(WINDOW, &state, 0, 0);
	CHECK(attached == NULL && switches == 3);
	CHECK(x == -100 && y == 60 && w == 1000 && h == 720);

	puts("Window-mode tests passed");
	return 0;
}
