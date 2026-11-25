# engine/CMakeLists.txt — Abyssal Engine core module (CMake build, alongside the Makefile).
#
# Targets:
#   abyssal_engine        static library (same sources and per-file flags as bld/Makefile_engine)
#   abyssal_engine_shaders  res/shaders/*.spv, generated in the build tree
#   abyssal_engine_unit_tests, abyssal_engine_api_tests  (ctest)
# The demo executable (bin/main) is defined by ../platform/glfw/CMakeLists.txt.
#
# The library is platform independent: no GLFW header, flag or link. The PC
# runtime (window, loop, INI/CLI, bin/main) is ../platform/glfw (abyssal_platform_glfw).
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
pkg_check_modules(ABYSSAL_VULKAN REQUIRED IMPORTED_TARGET GLOBAL vulkan)
pkg_check_modules(ABYSSAL_AUDIO  REQUIRED IMPORTED_TARGET GLOBAL openal vorbisfile vorbis ogg)
pkg_check_modules(ABYSSAL_IMAGE  REQUIRED IMPORTED_TARGET GLOBAL cairo freetype2 libpng zlib)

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
	src/core/engine_core.c
	src/core/timing.c
	src/events/event_queue.c
	src/memory/arena.c
	src/simulation/sim_state.c
	src/simulation/render_extract.c
	src/api/engine.c
	src/core/threads_manager.c
	src/resources/resources_manager.c
	src/audio/audio_engine.c
	src/rendering/vulkan/vulkan_renderer.c
	src/rendering/gpu/gpu_selection.c)

add_library(abyssal_engine STATIC ${ABYSSAL_ENGINE_SOURCES})
target_compile_options(abyssal_engine PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
target_include_directories(abyssal_engine PUBLIC
	"${CMAKE_CURRENT_SOURCE_DIR}/src"       # headers live next to their sources
	"${CMAKE_CURRENT_SOURCE_DIR}/src/api")  # public header reachable as "engine.h" (installed layout)
target_link_libraries(abyssal_engine PUBLIC
	abyssal::vulkan_utils abyssal::c_utils abyssal::sqlite abyssal::inih
	PkgConfig::ABYSSAL_VULKAN PkgConfig::ABYSSAL_AUDIO PkgConfig::ABYSSAL_IMAGE)

# Per-file flags copied from bld/Makefile_engine and Makefile (-D...)
set_source_files_properties(src/api/engine.c
	PROPERTIES COMPILE_DEFINITIONS "ABYSSAL_ENGINE_VERSION=\"${PROJECT_VERSION}\"")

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
			COMMAND "${ABYSSAL_GLSLANG}" -V "${CMAKE_CURRENT_SOURCE_DIR}/src/rendering/shaders/${shader}" -o "${_spv}"
			DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/rendering/shaders/${shader}"
			VERBATIM)
		list(APPEND _spv_outputs "${_spv}")
	endforeach()
	add_custom_target(abyssal_engine_shaders ALL DEPENDS ${_spv_outputs})
else()
	message(STATUS "glslangValidator not found: abyssal_engine_shaders target disabled")
endif()

# ---------------------------------------------------------------------------
# Install (mirrors engine/Makefile install rules)
# ---------------------------------------------------------------------------
install(TARGETS abyssal_engine
	ARCHIVE DESTINATION lib
	LIBRARY DESTINATION lib
	RUNTIME DESTINATION lib)
install(FILES src/api/engine.h
	DESTINATION include/abyssal_engine)
install(FILES
	src/core/return_codes.h
	src/core/managers_exceptions.h
	src/core/layers_exceptions.h
	src/core/audio_exceptions.h
	src/core/graphic_exceptions.h
	src/core/engine_exceptions.h
	DESTINATION include/abyssal_engine/core)
# Drop the obsolete public header name if a previous install left it behind.
install(CODE "file(REMOVE \"\${CMAKE_INSTALL_PREFIX}/include/abyssal_engine/abyssal_engine_api.h\")")
if(ABYSSAL_GLSLANG)
	install(DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/res/shaders/"
		DESTINATION share/abyssal_engine/res/shaders
		OPTIONAL
		FILES_MATCHING PATTERN "*.spv")
endif()

# ---------------------------------------------------------------------------
# Tests (bld/Makefile_tests: unit_tests). The Catch2 'test' target is not
# ported (Makefile only; needs third_party/catch2 installed).
# ---------------------------------------------------------------------------
if(ABYSSAL_ENGINE_BUILD_TESTS)
	enable_testing()

	# GPU selection unit test (source lands in parallel with stubs during wiring)
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/012_test_gpu_selection.c")
		add_executable(abyssal_engine_unit_tests
			tst/012_test_gpu_selection.c
			src/rendering/gpu/gpu_selection.c)
		target_include_directories(abyssal_engine_unit_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src")
		target_compile_options(abyssal_engine_unit_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_unit_tests COMMAND abyssal_engine_unit_tests)
	endif()

	# Core blocks unit test (timing, event queue, arena, sim step, extract interpolation; no libm)
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/013_test_core.c")
		add_executable(abyssal_engine_core_tests
			tst/013_test_core.c
			src/core/timing.c
			src/events/event_queue.c
			src/memory/arena.c
			src/simulation/sim_state.c
			src/simulation/render_extract.c)
		target_include_directories(abyssal_engine_core_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src"
			"${CMAKE_CURRENT_SOURCE_DIR}/src/api")
		target_compile_options(abyssal_engine_core_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_core_tests COMMAND abyssal_engine_core_tests)
	endif()

	# Public API tests (link abyssal_engine only, no GLFW; g++ link like the Makefile)
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/011_test_api.c")
		add_executable(abyssal_engine_api_tests tst/011_test_api.c)
		target_include_directories(abyssal_engine_api_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src"
			"${CMAKE_CURRENT_SOURCE_DIR}/src/api")
		target_link_libraries(abyssal_engine_api_tests PRIVATE abyssal_engine)
		set_target_properties(abyssal_engine_api_tests PROPERTIES LINKER_LANGUAGE CXX)
		target_compile_options(abyssal_engine_api_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_api_tests COMMAND abyssal_engine_api_tests)
	endif()

	# --- B3 replay / headless / zero-allocation tests (014-016) ---
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/014_test_determinism.c")
		add_executable(abyssal_engine_determinism_tests tst/014_test_determinism.c)
		target_include_directories(abyssal_engine_determinism_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src/api")
		target_link_libraries(abyssal_engine_determinism_tests PRIVATE abyssal_engine)
		set_target_properties(abyssal_engine_determinism_tests PROPERTIES LINKER_LANGUAGE CXX)
		target_compile_options(abyssal_engine_determinism_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_determinism_tests COMMAND abyssal_engine_determinism_tests)
	endif()

	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/015_test_headless.c")
		add_executable(abyssal_engine_headless_tests tst/015_test_headless.c)
		target_include_directories(abyssal_engine_headless_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src/api")
		target_link_libraries(abyssal_engine_headless_tests PRIVATE abyssal_engine)
		set_target_properties(abyssal_engine_headless_tests PROPERTIES LINKER_LANGUAGE CXX)
		target_compile_options(abyssal_engine_headless_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_headless_tests COMMAND abyssal_engine_headless_tests)
	endif()

	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/016_test_frame_alloc.c")
		add_executable(abyssal_engine_frame_alloc_tests tst/016_test_frame_alloc.c)
		target_include_directories(abyssal_engine_frame_alloc_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src/api")
		target_link_libraries(abyssal_engine_frame_alloc_tests PRIVATE abyssal_engine)
		# Same interception as bld/Makefile_tests (B3_WRAP_LDFLAGS): counts malloc/calloc/realloc
		target_link_options(abyssal_engine_frame_alloc_tests PRIVATE
			"-Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free")
		set_target_properties(abyssal_engine_frame_alloc_tests PROPERTIES LINKER_LANGUAGE CXX)
		target_compile_options(abyssal_engine_frame_alloc_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_frame_alloc_tests COMMAND abyssal_engine_frame_alloc_tests)
	endif()
	# --- end B3 block ---

	# GLFW-free gate (sources + build files + static archive symbols)
	find_program(ABYSSAL_BASH bash)
	if(ABYSSAL_BASH AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/check_glfw_free.sh")
		add_test(NAME abyssal_engine_glfw_free
			COMMAND "${ABYSSAL_BASH}"
				"${CMAKE_CURRENT_SOURCE_DIR}/tst/check_glfw_free.sh"
				"${CMAKE_CURRENT_SOURCE_DIR}"
				"$<TARGET_FILE:abyssal_engine>")
	else()
		message(STATUS "bash or check_glfw_free.sh not found: abyssal_engine_glfw_free test skipped")
	endif()

	# Frame-path allocation gate (static grep; runtime twin: abyssal_engine_frame_alloc_tests)
	if(ABYSSAL_BASH AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/check_frame_alloc.sh")
		add_test(NAME abyssal_engine_frame_alloc_check
			COMMAND "${ABYSSAL_BASH}" "${CMAKE_CURRENT_SOURCE_DIR}/tst/check_frame_alloc.sh" "${CMAKE_CURRENT_SOURCE_DIR}")
	endif()
endif()
