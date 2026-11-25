# Abyssal Engine repository — top-level CMake entry point.
#
#   engine/            core engine library (abyssal_engine), no GLFW link
#   platform/glfw/     abyssal_platform_glfw library + demo (bin/main); depends on engine
#   launcher/          independent GTK4 launcher (nested git repository, optional)
#   platform/android/  Android runtime, built by Gradle/NDK (not part of this build)
#
# Usage (MSYS2 UCRT64):
#   cmake -S . -B build -G Ninja
#   cmake --build build
#   ctest --test-dir build

cmake_minimum_required(VERSION 3.20)
project(abyssal_engine_workspace LANGUAGES C CXX)

option(ABYSSAL_BUILD_LAUNCHER "Build the launcher (launcher/) when present" ON)

enable_testing()

add_subdirectory(engine)
add_subdirectory(platform/glfw)

if(ABYSSAL_BUILD_LAUNCHER AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/launcher/CMakeLists.txt")
	add_subdirectory(launcher)
endif()
