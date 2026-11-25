# engine/CMakeLists.txt — Abyssal Engine core module (CMake build, alongside the Makefile).
#
# Targets:
#   abyssal_engine        static library (same sources and per-file flags as bld/Makefile_engine)
#   abyssal_engine_demo   generic demo executable (bin/main.exe in the Makefile build)
#   abyssal_engine_shaders  res/shaders/*.spv, generated in the build tree
#   abyssal_engine_unit_tests, abyssal_engine_api_tests  (ctest)
#
# GLFW: the library compiles against the GLFW headers but does NOT link GLFW.
# The executable that hosts the engine links it (today the demo; the
# platform/glfw module in the next phase).
#
# Works standalone (cmake -S engine) or through add_subdirectory().

cmake_minimum_required(VERSION 3.20)
project(abyssal_engine VERSION 1.0.0 LANGUAGES C CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
	set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type (Makefile default: MODE=debug)" FORCE)
endif()

option(ABYSSAL_ENGINE_BUILD_TESTS "Build the engine unit/API tests" ON)

# Prefix where libs/c_utils, libs/vulkan_utils, inih and sqlite are installed
# by their Makefiles (make install). Same paths as build_win.sh.
if(WIN32)
	set(_abyssal_default_prefix "C:/msys64/usr/local")
else()
	set(_abyssal_default_prefix "/usr/local")
endif()
set(ABYSSAL_LOCAL_PREFIX "${_abyssal_default_prefix}" CACHE PATH
	"Install prefix of c_utils, vulkan_utils, inih and sqlite")

# ---------------------------------------------------------------------------
# Dependencies
# ---------------------------------------------------------------------------
find_package(PkgConfig REQUIRED)
pkg_check_modules(ABYSSAL_GLFW   REQUIRED IMPORTED_TARGET glfw3)
pkg_check_modules(ABYSSAL_VULKAN REQUIRED IMPORTED_TARGET vulkan)
pkg_check_modules(ABYSSAL_AUDIO  REQUIRED IMPORTED_TARGET openal vorbisfile vorbis ogg)
pkg_check_modules(ABYSSAL_IMAGE  REQUIRED IMPORTED_TARGET cairo freetype2 libpng zlib)

# Locally installed static libraries (no usable .pc on Windows: build_win.sh
# also bypasses pkg-config for them).
function(abyssal_import_local_lib name include_subdir)
	if(TARGET abyssal::${name})
		return()
	endif()
	find_library(ABYSSAL_${name}_LIBRARY
		NAMES lib${name}.a ${name}
		PATHS "${ABYSSAL_LOCAL_PREFIX}/lib"
		NO_DEFAULT_PATH)
	if(NOT ABYSSAL_${name}_LIBRARY)
		message(FATAL_ERROR "${name} not found under ${ABYSSAL_LOCAL_PREFIX}/lib "
			"(build and install it first, or set ABYSSAL_LOCAL_PREFIX)")
	endif()
	add_library(abyssal::${name} STATIC IMPORTED GLOBAL)
	set_target_properties(abyssal::${name} PROPERTIES
		IMPORTED_LOCATION "${ABYSSAL_${name}_LIBRARY}"
		INTERFACE_INCLUDE_DIRECTORIES "${ABYSSAL_LOCAL_PREFIX}/include/${include_subdir};${ABYSSAL_LOCAL_PREFIX}/include")
endfunction()

abyssal_import_local_lib(c_utils      c_utils)
abyssal_import_local_lib(vulkan_utils vulkan_utils)
abyssal_import_local_lib(sqlite       sqlite)
abyssal_import_local_lib(inih         inih)
# vulkan_utils needs c_utils and the C++ runtime (it contains C++ code)
set_property(TARGET abyssal::vulkan_utils APPEND PROPERTY INTERFACE_LINK_LIBRARIES abyssal::c_utils stdc++)

# Vendored headers (enc/GLFW, enc/vulkan, ...) kept at the repository root for now
set(ABYSSAL_ENGINE_ENC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../enc")

# ---------------------------------------------------------------------------
# Common compile flags (mirror CFLAGS_COMMON / CFLAGS_DEBUG / CFLAGS_RELEASE)
# ---------------------------------------------------------------------------
set(ABYSSAL_ENGINE_C_FLAGS -Wall -fmessage-length=0
	$<$<CONFIG:Debug>:-O0 -DDEBUG -fno-omit-frame-pointer>)

# ---------------------------------------------------------------------------
# abyssal_engine (static library): LIB_OBJS of the Makefile
# ---------------------------------------------------------------------------
set(ABYSSAL_ENGINE_SOURCES
	src/core/return_codes.c
	src/core/abyssal_engine.c
	src/core/abyssal_engine_api.c
	src/core/threads_manager.c
	src/resources/resources_manager.c
	src/window/window_layer.c
	src/audio/abyssal_audio_engine.c
	src/rendering/abyssal_graphic_engine.c
	src/rendering/gpu_selection.c
	src/config/config.c
	src/config/cli.c)

add_library(abyssal_engine STATIC ${ABYSSAL_ENGINE_SOURCES})
target_compile_options(abyssal_engine PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
target_include_directories(abyssal_engine PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
# GLFW: compile-time headers only, no link dependency
target_include_directories(abyssal_engine PRIVATE ${ABYSSAL_GLFW_INCLUDE_DIRS})
target_link_libraries(abyssal_engine PUBLIC
	abyssal::vulkan_utils abyssal::c_utils abyssal::sqlite abyssal::inih
	PkgConfig::ABYSSAL_VULKAN PkgConfig::ABYSSAL_AUDIO PkgConfig::ABYSSAL_IMAGE)

# Per-file flags copied from bld/Makefile_engine and Makefile (-I enc, -D...)
set_source_files_properties(
	src/core/abyssal_engine.c
	src/core/abyssal_engine_api.c
	src/rendering/abyssal_graphic_engine.c
	src/config/config.c
	PROPERTIES INCLUDE_DIRECTORIES "${ABYSSAL_ENGINE_ENC_DIR}")
set_source_files_properties(src/window/window_layer.c
	PROPERTIES COMPILE_DEFINITIONS NEED_G_DEFINITION)
set_source_files_properties(src/rendering/abyssal_graphic_engine.c
	PROPERTIES COMPILE_DEFINITIONS NEED_L_DEFINITION)
set_source_files_properties(src/core/abyssal_engine_api.c
	PROPERTIES COMPILE_DEFINITIONS "ABYSSAL_ENGINE_VERSION=\"${PROJECT_VERSION}\"")

# ---------------------------------------------------------------------------
# Demo executable (bin/main.exe): the host links GLFW, not the library
# ---------------------------------------------------------------------------
add_executable(abyssal_engine_demo src/main.c)
set_target_properties(abyssal_engine_demo PROPERTIES
	OUTPUT_NAME main
	LINKER_LANGUAGE CXX
	RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bin")
target_compile_options(abyssal_engine_demo PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
target_include_directories(abyssal_engine_demo PRIVATE "${ABYSSAL_ENGINE_ENC_DIR}")
target_link_libraries(abyssal_engine_demo PRIVATE abyssal_engine PkgConfig::ABYSSAL_GLFW)
if(WIN32)
	target_link_libraries(abyssal_engine_demo PRIVATE gdi32)
endif()

# ---------------------------------------------------------------------------
# Shaders (bld/Makefile_shaders), generated into <build>/engine/res/shaders
# ---------------------------------------------------------------------------
find_program(ABYSSAL_GLSLANG glslangValidator)
if(ABYSSAL_GLSLANG)
	set(_spv_outputs)
	foreach(shader base.frag triangle.vert)
		set(_spv "${CMAKE_CURRENT_BINARY_DIR}/res/shaders/${shader}.spv")
		add_custom_command(OUTPUT "${_spv}"
			COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/res/shaders"
			COMMAND "${ABYSSAL_GLSLANG}" -V "${CMAKE_CURRENT_SOURCE_DIR}/src/shaders/${shader}" -o "${_spv}"
			DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/shaders/${shader}"
			VERBATIM)
		list(APPEND _spv_outputs "${_spv}")
	endforeach()
	add_custom_target(abyssal_engine_shaders ALL DEPENDS ${_spv_outputs})
else()
	message(STATUS "glslangValidator not found: abyssal_engine_shaders target disabled")
endif()

# ---------------------------------------------------------------------------
# Tests (bld/Makefile_tests: unit_tests). The Catch2 'test' target is not
# ported: it needs a catch2 install that is not available.
# ---------------------------------------------------------------------------
if(ABYSSAL_ENGINE_BUILD_TESTS)
	enable_testing()

	# config / CLI / GPU selection, no GPU or window
	add_executable(abyssal_engine_unit_tests
		tst/010_test_config_cli.c
		src/config/config.c
		src/config/cli.c
		src/rendering/gpu_selection.c)
	target_compile_options(abyssal_engine_unit_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
	target_include_directories(abyssal_engine_unit_tests PRIVATE
		"${CMAKE_CURRENT_SOURCE_DIR}/include" ${ABYSSAL_GLFW_INCLUDE_DIRS})
	target_link_libraries(abyssal_engine_unit_tests PRIVATE
		abyssal::vulkan_utils abyssal::c_utils abyssal::sqlite abyssal::inih PkgConfig::ABYSSAL_VULKAN)
	# The test writes its scratch INI files under tst/out (relative to the module dir)
	add_test(NAME abyssal_engine_unit_tests COMMAND abyssal_engine_unit_tests
		WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

	# public API, links the static library, no window opened
	add_executable(abyssal_engine_api_tests tst/011_test_api.c)
	set_target_properties(abyssal_engine_api_tests PROPERTIES LINKER_LANGUAGE CXX)
	target_compile_options(abyssal_engine_api_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
	target_link_libraries(abyssal_engine_api_tests PRIVATE abyssal_engine PkgConfig::ABYSSAL_GLFW)
	if(WIN32)
		target_link_libraries(abyssal_engine_api_tests PRIVATE gdi32)
	endif()
	add_test(NAME abyssal_engine_api_tests COMMAND abyssal_engine_api_tests)
endif()
