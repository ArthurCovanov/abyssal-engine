/***************************************/
/* Name        : main.cpp              */
/* Author      : Arthur Covanov        */
/* Version     : 0.1                   */
/* Copyright   : GPL                   */
/* Description : GLFW with Vulkan test */
/***************************************/

#include <vulkan/vulkan.h>
#include <GLFW/glfw3.h>
#include <iostream>
#include <cstdio>
#include <cstdlib>

#include <stdexcept>
#include <functional>

class HelloTriangleApplication
{
	public:
		void run()
		{
			initWindow();
			initVulkan();
			mainLoop();
			cleanup();
		}
		const int WIDTH = 800;
		const int HEIGHT = 600;
	private:
		GLFWwindow* window;
		VkInstance instance;
		void initWindow()
		{
			glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
			window = glfwCreateWindow(WIDTH, HEIGHT, "Window Title", NULL, NULL);
		}
		void createInstance()
		{
			VkApplicationInfo appInfo = { };
			appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
			appInfo.pApplicationName = "Hello Triangle";
			appInfo.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
			appInfo.pEngineName = "No Engine";
			appInfo.engineVersion = VK_MAKE_VERSION(1, 0, 0);
			appInfo.apiVersion = VK_API_VERSION_1_0;

			VkInstanceCreateInfo createInfo = { };
			createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
			createInfo.pApplicationInfo = &appInfo;

			unsigned int glfwExtensionCount = 0;
			const char** glfwExtensions;

			glfwExtensions = glfwGetRequiredInstanceExtensions(&glfwExtensionCount);

			createInfo.enabledExtensionCount = glfwExtensionCount;
			createInfo.ppEnabledExtensionNames = glfwExtensions;
			createInfo.enabledLayerCount = 0;
			VkResult result = vkCreateInstance(&createInfo, nullptr, &instance);
			if (vkCreateInstance(&createInfo, nullptr, &instance) != VK_SUCCESS) {
			    throw std::runtime_error("failed to create instance!");
			}
		}

		void initVulkan()
		{
			createInstance();
		}

		void mainLoop()
		{
			while (!glfwWindowShouldClose(window))
			{
				glfwPollEvents();
			}
		}

		void cleanup()
		{
			vkDestroyInstance(instance, nullptr);

			glfwDestroyWindow(window);

			glfwTerminate();
		}
};

int main()
{
	HelloTriangleApplication app;

	try
	{
		app.run();
	}
	catch(const std::runtime_error& e)
	{
		std::cerr << e.what() << std::endl;
		return EXIT_FAILURE;
	}
	printf("Success");
	return EXIT_SUCCESS;
}
