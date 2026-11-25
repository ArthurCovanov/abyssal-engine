# platform/glfw/CMakeLists.txt — PC runtime (GLFW + Vulkan surface).
#
# Phase A content:
#   demo/main.c                         entry point of the generic demo (bin/main in the
#                                       Makefile build); uses only the public engine API
#   src/window/window_layer.{c,h}       GLFW window layer (window + Vulkan surface)
#   src/configuration/configuration_layer.c  configuration layer stub (not built)
#
# TRANSITIONAL: window_layer.c is still compiled INTO the abyssal_engine library
# (see ../../engine/CMakeLists.txt) because the engine calls it; phase B turns this
# directory into the abyssal_platform_glfw library that depends on the engine.
# This directory therefore needs the abyssal_engine target (add it after engine/).

if(NOT TARGET abyssal_engine)
	message(FATAL_ERROR "platform/glfw needs the abyssal_engine target: add_subdirectory(engine) first")
endif()

# Demo executable (bin/main): the platform host links GLFW, the engine library does not.
add_executable(abyssal_glfw_demo demo/main.c)
set_target_properties(abyssal_glfw_demo PROPERTIES
	OUTPUT_NAME main
	LINKER_LANGUAGE CXX
	RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bin")
target_compile_options(abyssal_glfw_demo PRIVATE -Wall -fmessage-length=0
	$<$<CONFIG:Debug>:-O0 -DDEBUG -fno-omit-frame-pointer>)
target_link_libraries(abyssal_glfw_demo PRIVATE abyssal_engine PkgConfig::ABYSSAL_GLFW)
if(WIN32)
	target_link_libraries(abyssal_glfw_demo PRIVATE gdi32)
endif()
