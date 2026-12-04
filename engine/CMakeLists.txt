# engine/CMakeLists.txt — Abyssal Engine core module (CMake build, alongside the Makefile).
#
# Targets:
#   abyssal_engine        static library (same sources and per-file flags as bld/Makefile_engine)
#   abyssal_engine_unit_tests, abyssal_engine_api_tests, ..._resource_*_tests  (ctest)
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
# by their Makefiles (make install). Same prefix as build_win.sh. Never a
# machine-specific literal: -DABYSSAL_LOCAL_PREFIX=<dir> or the environment
# variable ABYSSAL_LOCAL_PREFIX override it; otherwise it is derived from the
# MSYS2 environment (`cygpath -m /usr/local`, or <msys root>/usr/local next to
# the compiler <msys root>/<env>/bin/gcc), else the toolchain's
# CMAKE_INSTALL_PREFIX (Linux: /usr/local).
set(_abyssal_default_prefix "")
if(DEFINED ENV{ABYSSAL_LOCAL_PREFIX})
	set(_abyssal_default_prefix "$ENV{ABYSSAL_LOCAL_PREFIX}")
elseif(WIN32)
	find_program(ABYSSAL_CYGPATH_EXECUTABLE NAMES cygpath)
	if(ABYSSAL_CYGPATH_EXECUTABLE)
		execute_process(COMMAND "${ABYSSAL_CYGPATH_EXECUTABLE}" -m /usr/local
			OUTPUT_VARIABLE _abyssal_cygpath_local
			OUTPUT_STRIP_TRAILING_WHITESPACE
			ERROR_QUIET)
		if(_abyssal_cygpath_local AND EXISTS "${_abyssal_cygpath_local}")
			set(_abyssal_default_prefix "${_abyssal_cygpath_local}")
		endif()
	endif()
	if(NOT _abyssal_default_prefix)
		get_filename_component(_abyssal_compiler_bin "${CMAKE_C_COMPILER}" DIRECTORY)
		get_filename_component(_abyssal_msys_root "${_abyssal_compiler_bin}/../.." ABSOLUTE)
		if(EXISTS "${_abyssal_msys_root}/usr/local")
			set(_abyssal_default_prefix "${_abyssal_msys_root}/usr/local")
		endif()
	endif()
endif()
if(NOT _abyssal_default_prefix)
	set(_abyssal_default_prefix "${CMAKE_INSTALL_PREFIX}")
endif()
set(ABYSSAL_LOCAL_PREFIX "${_abyssal_default_prefix}" CACHE PATH
	"Install prefix of c_utils, vulkan_utils, inih and sqlite")

# ---------------------------------------------------------------------------
# Dependencies
# ---------------------------------------------------------------------------
find_package(PkgConfig REQUIRED)
pkg_check_modules(ABYSSAL_VULKAN REQUIRED IMPORTED_TARGET GLOBAL vulkan)
# Audio CODEC (Ogg Vorbis decode of AUDIO assets). No audio device library to link: the engine-owned
# device (src/audio/device, Mission 0010) uses the vendored miniaudio, which loads the OS audio API at run time.
pkg_check_modules(ABYSSAL_AUDIO  REQUIRED IMPORTED_TARGET GLOBAL vorbisfile vorbis ogg)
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
set_property(TARGET abyssal::vulkan_utils APPEND PROPERTY INTERFACE_LINK_LIBRARIES abyssal::c_utils stdc++ PkgConfig::ABYSSAL_VULKAN)

# ---------------------------------------------------------------------------
# Common compile flags (mirror CFLAGS_COMMON / CFLAGS_DEBUG / CFLAGS_RELEASE)
# ---------------------------------------------------------------------------
# Warning set (Mission 0005, same list as the Makefile WARN_COMMON / WARN_C): engine code and tests
# build with 0 warnings. -DABYSSAL_WERROR=ON turns them into errors (on in the Quality Gate).
option(ABYSSAL_WERROR "Treat engine warnings as errors" OFF)
# Mission 0011 stage 2: optional Steam Audio backend (HRTF). OFF = audio/steam/audio_steam_none.c (NOT_COMPILED).
# ON compiles audio/steam/audio_steam.c, which LOADS phonon.dll / libphonon.so at run time (nothing is linked; only
# the Apache-2.0 headers are vendored in src/audio/steam/vendor). Goldens 061/062 never touch it either way.
option(ABYSSAL_AUDIO_STEAM "Build the optional Steam Audio (HRTF) backend, loaded at run time" OFF)
if(ABYSSAL_AUDIO_STEAM)
	set(ABYSSAL_AUDIO_STEAM_SOURCE src/audio/steam/audio_steam.c)
else()
	set(ABYSSAL_AUDIO_STEAM_SOURCE src/audio/steam/audio_steam_none.c)
endif()
# Vendored Steam Audio headers: system headers (the engine warning set applies to our code only)
include_directories(SYSTEM "${CMAKE_CURRENT_SOURCE_DIR}/src/audio/steam/vendor")
set(ABYSSAL_ENGINE_WARNINGS -Wall -Wextra -Wshadow -Wconversion -Wsign-conversion -Wformat=2 -Wundef -Wvla
	-Wpointer-arith -Wcast-qual -Wwrite-strings
	$<$<COMPILE_LANGUAGE:C>:-Wstrict-prototypes> $<$<COMPILE_LANGUAGE:C>:-Wmissing-prototypes>)
if(ABYSSAL_WERROR)
	list(APPEND ABYSSAL_ENGINE_WARNINGS -Werror)
endif()
set(ABYSSAL_ENGINE_C_FLAGS ${ABYSSAL_ENGINE_WARNINGS} -fmessage-length=0
	$<$<CONFIG:Debug>:-O0 -DDEBUG -fno-omit-frame-pointer>)

# Allocation-counting tests (016, 033, 038, 039, 048, 051, 054, 059): ld --wrap routes every
# malloc/calloc/realloc/free of the link to the __wrap_* interposers defined in the test source.
# That source must be compiled with -fno-builtin-*: as builtins, GCC assumes these calls do not touch
# the test's counters, and at -O2/-O3 folds "counter == before + 1" after a malloc to false (016
# sanity check). Only the test source gets the flags: the engine code under test keeps its
# production code generation. Same flags as bld/Makefile_tests (B3_WRAP_CFLAGS / B3_WRAP_LDFLAGS).
function(abyssal_engine_wrap_allocator target test_source)
	target_link_options(${target} PRIVATE "-Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free")
	set_source_files_properties(${test_source} PROPERTIES COMPILE_OPTIONS
		"-fno-builtin-malloc;-fno-builtin-calloc;-fno-builtin-realloc;-fno-builtin-free")
endfunction()

# Opt-in sanitizers / hardening, only the configurations verified on MSYS2 UCRT64
# (docs/design/sanitizers.md): ubsan (trap mode, no runtime library, Debug) or hardening
# (use a Release build: _FORTIFY_SOURCE needs optimisation). Applies to every target of engine/.
set(ABYSSAL_SANITIZE "" CACHE STRING "Opt-in instrumentation: '' | ubsan | hardening")
if(ABYSSAL_SANITIZE STREQUAL "ubsan")
	add_compile_options(-fsanitize=undefined -fsanitize-trap=all -fno-sanitize-recover=all)
	add_link_options(-fsanitize=undefined -fsanitize-trap=all)
elseif(ABYSSAL_SANITIZE STREQUAL "hardening")
	add_compile_options(-D_FORTIFY_SOURCE=2 -fstack-protector-strong -fcf-protection)
elseif(NOT ABYSSAL_SANITIZE STREQUAL "")
	message(FATAL_ERROR "ABYSSAL_SANITIZE=${ABYSSAL_SANITIZE} is not a verified configuration (ubsan | hardening)")
endif()

# ---------------------------------------------------------------------------
# Resource manager sources (RESOURCES_CORE_OBJS / RESOURCES_LOADER_OBJS of bld/Makefile_engine).
# Core: portable, no external library. Loaders: FreeType, libpng, vorbisfile. FS: tests only.
# ---------------------------------------------------------------------------
set(ABYSSAL_RESOURCE_CORE_SOURCES
	src/resources/registry/asset_registry.c
	src/resources/manager/resource_manager.c
	src/resources/manager/resource_cache.c
	src/resources/manager/resource_deps.c
	src/resources/placeholder/resource_placeholders.c
	src/resources/loader/loader_text.c
	src/resources/loader/loader_data.c
	src/resources/loader/shader/loader_shader.c
	src/resources/loader/shader/spirv_module.c)
# Reference stdio file system: tests only, not in the library (the engine does no file IO).
set(ABYSSAL_RESOURCE_FS_SOURCES
	src/resources/fs/posix_file_system.c)
set(ABYSSAL_RESOURCE_LOADER_SOURCES
	src/resources/loader/font/loader_font.c
	src/resources/loader/png/loader_image.c
	src/resources/loader/ogg/loader_audio.c
	src/resources/loader/builtin/resource_builtin_loaders.c
	src/resources/assets/asset_codecs.c)

# ---------------------------------------------------------------------------
# abyssal_engine (static library): LIB_OBJS of the Makefile
# ---------------------------------------------------------------------------
set(ABYSSAL_ENGINE_SOURCES
	src/core/return_codes.c
	src/core/engine_core.c
	src/core/engine_tuning.c
	src/core/timing.c
	src/core/frame/engine_frame.c
	src/core/frame/frame_serial.c
	src/core/engine_buffers.c
	src/core/engine_memory_control.c
	src/core/engine_textures.c
	src/core/engine_bindings.c
	src/core/engine_transient.c
	src/core/engine_assets.c
	src/core/engine_audio.c
	src/audio/audio_mixer.c
	src/audio/audio_quality.c
	src/audio/audio_spatial.c
	src/audio/audio_spatial_render.c
	src/audio/steam/audio_steam_alloc.c
	${ABYSSAL_AUDIO_STEAM_SOURCE}
	src/audio/device/audio_device.c
	src/events/event_queue.c
	src/memory/arena.c
	src/memory/memory_accounting.c
	src/memory/allocator.c
	src/resources/core/resource_pool.c
	src/resources/core/retire_queue.c
	src/resources/assets/asset_formats.c
	src/api/engine.c
	src/core/threads_manager.c
	${ABYSSAL_RESOURCE_CORE_SOURCES}
	${ABYSSAL_RESOURCE_LOADER_SOURCES}
	src/rendering/vulkan/vulkan_renderer.c
	src/rendering/vulkan/renderer/renderer_instance.c
	src/rendering/vulkan/renderer/renderer_device.c
	src/rendering/vulkan/renderer/renderer_swapchain.c
	src/rendering/vulkan/renderer/renderer_pipelines.c
	src/rendering/vulkan/renderer/renderer_frame.c
	src/rendering/vulkan/renderer/renderer_commands.c
	src/rendering/vulkan/vulkan_shader.c
	src/rendering/vulkan/vulkan_pipeline_layout.c
	src/rendering/vulkan/vulkan_vertex_input.c
	src/rendering/vulkan/vulkan_pipeline_state.c
	src/rendering/vulkan/vulkan_graphics_pipeline.c
	src/rendering/vulkan/vulkan_version.c
	src/rendering/vulkan/vulkan_gpu_memory.c
	src/rendering/vulkan/vulkan_buffer.c
	src/rendering/vulkan/vulkan_texture.c
	src/rendering/vulkan/vulkan_binding.c
	src/rendering/vulkan/vulkan_rendering.c
	src/rendering/description/shader_description.c
	src/rendering/description/pipeline_layout_description.c
	src/rendering/description/vertex_input_description.c
	src/rendering/description/pipeline_state_description.c
	src/rendering/description/graphics_pipeline_description.c
	src/rendering/description/buffer_description.c
	src/rendering/description/texture_description.c
	src/rendering/description/pass_description.c
	src/rendering/description/sampler_description.c
	src/rendering/description/binding_set_description.c
	src/rendering/gpu_memory/gpu_alloc.c
	src/rendering/pipeline/pipeline_store.c
	src/rendering/buffer/buffer_store.c
	src/rendering/binding/transient_ring.c
	src/rendering/binding/descriptor_pool_plan.c
	src/rendering/texture/texture_store.c
	src/rendering/texture/sampler_store.c
	src/rendering/binding/set_layout_cache.c
	src/rendering/binding/binding_set_store.c
	src/rendering/cmd/command_encoder.c
	src/rendering/sync/submit_serials.c
	src/rendering/gpu/gpu_selection.c)

add_library(abyssal_engine STATIC ${ABYSSAL_ENGINE_SOURCES})
if(ABYSSAL_AUDIO_STEAM)
	target_link_libraries(abyssal_engine PUBLIC ${CMAKE_DL_LIBS}) # dlopen of libphonon.so (Linux / Android)
endif()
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

# No shaders here: the application supplies its shader descriptions (stage,
# SPIR-V, entry point) through abyssal_engine_config.shaders (engine.h).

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
	src/api/engine/core.h
	src/api/engine/pipeline_types.h
	src/api/engine/memory_types.h
	src/api/engine/events.h
	src/api/engine/config.h
	src/api/engine/frame_types.h
	src/api/engine/lifecycle.h
	src/api/engine/pipelines.h
	src/api/engine/buffers.h
	src/api/engine/textures.h
	src/api/engine/binding_sets.h
	src/api/engine/memory.h
	src/api/engine/frame_commands.h
	src/api/engine/assets.h
	src/api/engine/audio.h
	src/api/engine/frame_loop.h
	src/api/engine/utilities.h
	DESTINATION include/abyssal_engine/engine)
install(FILES
	src/core/return_codes.h
	DESTINATION include/abyssal_engine/core)
install(FILES
	src/core/exceptions/managers_exceptions.h
	src/core/exceptions/layers_exceptions.h
	src/core/exceptions/audio_exceptions.h
	src/core/exceptions/graphic_exceptions.h
	src/core/exceptions/engine_exceptions.h
	src/core/exceptions/resources_exceptions.h
	src/core/exceptions/graphics_description_exceptions.h
	src/core/exceptions/frame_exceptions.h
	src/core/exceptions/gpu_resource_exceptions.h
	DESTINATION include/abyssal_engine/core/exceptions)
# Drop the obsolete public header name and the old share/ shader tree if a
# previous install left them behind.
install(CODE "file(REMOVE \"\${CMAKE_INSTALL_PREFIX}/include/abyssal_engine/abyssal_engine_api.h\")")
install(CODE "file(REMOVE_RECURSE \"\${CMAKE_INSTALL_PREFIX}/share/abyssal_engine\")")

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

	# Core blocks unit test (timing, event queue, arena, fixture simulation step and angle interpolation; no libm)
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/013_test_core.c")
		add_executable(abyssal_engine_core_tests
			tst/013_test_core.c
			src/core/timing.c
			src/events/event_queue.c
			src/memory/arena.c
			tst/fixture/test_simulation.c)
		target_include_directories(abyssal_engine_core_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src"
			"${CMAKE_CURRENT_SOURCE_DIR}/src/api"
			"${CMAKE_CURRENT_SOURCE_DIR}/tst")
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

	# Size negotiation of the output structs (060, Mission 0008): public API + an old-layout TU (no engine header)
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/060_test_abi_sizes.c")
		add_executable(abyssal_engine_abi_sizes_tests tst/060_test_abi_sizes.c tst/060_test_abi_sizes_old.c)
		target_include_directories(abyssal_engine_abi_sizes_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src"
			"${CMAKE_CURRENT_SOURCE_DIR}/src/api"
			"${CMAKE_CURRENT_SOURCE_DIR}/tst")
		target_link_libraries(abyssal_engine_abi_sizes_tests PRIVATE abyssal_engine)
		set_target_properties(abyssal_engine_abi_sizes_tests PROPERTIES LINKER_LANGUAGE CXX)
		target_compile_options(abyssal_engine_abi_sizes_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_abi_sizes_tests COMMAND abyssal_engine_abi_sizes_tests)
	endif()

	# C++ consumer of the public headers (extern "C" guards): compiled as C++, linked to the library
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/032_test_cxx_headers.cpp")
		add_executable(abyssal_engine_cxx_headers_tests tst/032_test_cxx_headers.cpp)
		target_include_directories(abyssal_engine_cxx_headers_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
		target_link_libraries(abyssal_engine_cxx_headers_tests PRIVATE abyssal_engine)
		set_target_properties(abyssal_engine_cxx_headers_tests PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
		target_compile_options(abyssal_engine_cxx_headers_tests PRIVATE -Wall -Wextra -pedantic)
		add_test(NAME abyssal_engine_cxx_headers_tests COMMAND abyssal_engine_cxx_headers_tests)
	endif()

	# --- B3 replay / headless / zero-allocation tests (014-016) ---
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/014_test_determinism.c")
		add_executable(abyssal_engine_determinism_tests tst/014_test_determinism.c tst/fixture/test_simulation.c)
		target_include_directories(abyssal_engine_determinism_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src"
			"${CMAKE_CURRENT_SOURCE_DIR}/src/api"
			"${CMAKE_CURRENT_SOURCE_DIR}/tst")
		target_link_libraries(abyssal_engine_determinism_tests PRIVATE abyssal_engine)
		set_target_properties(abyssal_engine_determinism_tests PROPERTIES LINKER_LANGUAGE CXX)
		target_compile_options(abyssal_engine_determinism_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_determinism_tests COMMAND abyssal_engine_determinism_tests)
	endif()

	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/015_test_headless.c")
		add_executable(abyssal_engine_headless_tests tst/015_test_headless.c tst/fixture/test_simulation.c)
		target_include_directories(abyssal_engine_headless_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src"
			"${CMAKE_CURRENT_SOURCE_DIR}/src/api"
			"${CMAKE_CURRENT_SOURCE_DIR}/tst")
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
		abyssal_engine_wrap_allocator(abyssal_engine_frame_alloc_tests tst/016_test_frame_alloc.c)
		set_target_properties(abyssal_engine_frame_alloc_tests PROPERTIES LINKER_LANGUAGE CXX)
		target_compile_options(abyssal_engine_frame_alloc_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_frame_alloc_tests COMMAND abyssal_engine_frame_alloc_tests)
	endif()
	# Vulkan backend error paths on a real device (059, Mission 0005): setup OOM sweep (same malloc
	# wrappers as 016) + frame-path fault injection; Win32 surface, skipped (77) without a device
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/059_test_vulkan_faults.c")
		# The renderer sources that hold the fault points, rebuilt with ABYSSAL_TEST_HOOKS for this test only:
		# linked before libabyssal_engine.a, they replace its renderer members (production: no injector)
		add_library(abyssal_engine_renderer_test_hooks OBJECT
			src/rendering/vulkan/renderer/renderer_device.c
			src/rendering/vulkan/renderer/renderer_swapchain.c
			src/rendering/vulkan/renderer/renderer_frame.c
			src/rendering/vulkan/renderer/renderer_commands.c)
		target_compile_definitions(abyssal_engine_renderer_test_hooks PRIVATE ABYSSAL_TEST_HOOKS)
		target_compile_options(abyssal_engine_renderer_test_hooks PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		target_link_libraries(abyssal_engine_renderer_test_hooks PRIVATE abyssal_engine)
		add_executable(abyssal_engine_vulkan_faults_tests tst/059_test_vulkan_faults.c
			$<TARGET_OBJECTS:abyssal_engine_renderer_test_hooks>)
		target_compile_definitions(abyssal_engine_vulkan_faults_tests PRIVATE ABYSSAL_TEST_HOOKS)
		target_include_directories(abyssal_engine_vulkan_faults_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}/src/api")
		target_link_libraries(abyssal_engine_vulkan_faults_tests PRIVATE abyssal_engine PkgConfig::ABYSSAL_VULKAN)
		abyssal_engine_wrap_allocator(abyssal_engine_vulkan_faults_tests tst/059_test_vulkan_faults.c)
		# Counts the Vulkan destroy / free / wait calls (teardown of a LOST renderer, Mission 0007)
		target_link_options(abyssal_engine_vulkan_faults_tests PRIVATE
			"-Wl,--wrap=vkDestroyInstance,--wrap=vkDestroyDevice,--wrap=vkDestroySurfaceKHR,--wrap=vkDestroySwapchainKHR,--wrap=vkDestroyImageView,--wrap=vkDestroyImage,--wrap=vkDestroyFramebuffer,--wrap=vkDestroyRenderPass,--wrap=vkDestroySemaphore,--wrap=vkDestroyFence,--wrap=vkDestroyCommandPool,--wrap=vkDestroyPipeline,--wrap=vkDestroyPipelineLayout,--wrap=vkDestroyPipelineCache,--wrap=vkDestroyBuffer,--wrap=vkDestroyShaderModule,--wrap=vkDestroyDescriptorSetLayout,--wrap=vkDestroyDescriptorPool,--wrap=vkDestroySampler,--wrap=vkFreeMemory,--wrap=vkFreeDescriptorSets,--wrap=vkFreeCommandBuffers,--wrap=vkWaitForFences,--wrap=vkDeviceWaitIdle,--wrap=vkGetInstanceProcAddr")
		set_target_properties(abyssal_engine_vulkan_faults_tests PROPERTIES LINKER_LANGUAGE CXX)
		target_compile_options(abyssal_engine_vulkan_faults_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_vulkan_faults_tests COMMAND abyssal_engine_vulkan_faults_tests
			--log "${CMAKE_CURRENT_BINARY_DIR}/059_test_vulkan_faults.log")
		set_tests_properties(abyssal_engine_vulkan_faults_tests PROPERTIES
			SKIP_RETURN_CODE 77 RUN_SERIAL TRUE TIMEOUT 600)
	endif()
	# --- end B3 block ---

	# --- Resource manager (synchronous): registry 017, manager 018, loaders 019, posix fs 020 ---
	# 017/018/020: portable core only; 019 adds the library-backed loaders.
	set(ABYSSAL_RESOURCE_TEST_SOURCES
		src/core/return_codes.c
		${ABYSSAL_RESOURCE_CORE_SOURCES}
		${ABYSSAL_RESOURCE_FS_SOURCES})
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/017_test_resource_registry.c")
		add_executable(abyssal_engine_resource_registry_tests
			tst/017_test_resource_registry.c ${ABYSSAL_RESOURCE_TEST_SOURCES})
		target_include_directories(abyssal_engine_resource_registry_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}/tst")
		target_compile_options(abyssal_engine_resource_registry_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_resource_registry_tests COMMAND abyssal_engine_resource_registry_tests)
	endif()
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/018_test_resource_manager.c")
		add_executable(abyssal_engine_resource_manager_tests
			tst/018_test_resource_manager.c ${ABYSSAL_RESOURCE_TEST_SOURCES})
		target_include_directories(abyssal_engine_resource_manager_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}/tst")
		target_compile_options(abyssal_engine_resource_manager_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_resource_manager_tests COMMAND abyssal_engine_resource_manager_tests)
	endif()
	# 019/020 read fixtures relative to engine/: run them there (same as make unit_tests)
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/019_test_resource_loaders.c")
		add_executable(abyssal_engine_resource_loaders_tests
			tst/019_test_resource_loaders.c ${ABYSSAL_RESOURCE_TEST_SOURCES} ${ABYSSAL_RESOURCE_LOADER_SOURCES})
		target_include_directories(abyssal_engine_resource_loaders_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}/tst")
		target_link_libraries(abyssal_engine_resource_loaders_tests PRIVATE PkgConfig::ABYSSAL_AUDIO PkgConfig::ABYSSAL_IMAGE)
		target_compile_options(abyssal_engine_resource_loaders_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_resource_loaders_tests COMMAND abyssal_engine_resource_loaders_tests .
			WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
	endif()
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/020_test_posix_file_system.c")
		add_executable(abyssal_engine_resource_posix_fs_tests
			tst/020_test_posix_file_system.c ${ABYSSAL_RESOURCE_TEST_SOURCES})
		target_include_directories(abyssal_engine_resource_posix_fs_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}/tst")
		target_compile_options(abyssal_engine_resource_posix_fs_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_resource_posix_fs_tests COMMAND abyssal_engine_resource_posix_fs_tests .
			WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
	endif()

	# --- Graphics descriptions: shader descriptions 021 (pure validator, no Vulkan) ---
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/021_test_shader_description.c")
		add_executable(abyssal_engine_shader_description_tests
			tst/021_test_shader_description.c
			src/rendering/description/shader_description.c)
		target_include_directories(abyssal_engine_shader_description_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src")
		target_compile_options(abyssal_engine_shader_description_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_shader_description_tests COMMAND abyssal_engine_shader_description_tests)
	endif()

	# --- Graphics descriptions: pipeline layout descriptions 022 (pure validator, no Vulkan) ---
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/022_test_pipeline_layout_description.c")
		add_executable(abyssal_engine_pipeline_layout_description_tests
			tst/022_test_pipeline_layout_description.c
			src/rendering/description/pipeline_layout_description.c
			src/rendering/description/shader_description.c)
		target_include_directories(abyssal_engine_pipeline_layout_description_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src")
		target_compile_options(abyssal_engine_pipeline_layout_description_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_pipeline_layout_description_tests COMMAND abyssal_engine_pipeline_layout_description_tests)
	endif()

	# --- Graphics descriptions: vertex input descriptions 023 (pure validator, no Vulkan) ---
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/023_test_vertex_input_description.c")
		add_executable(abyssal_engine_vertex_input_description_tests
			tst/023_test_vertex_input_description.c
			src/rendering/description/vertex_input_description.c)
		target_include_directories(abyssal_engine_vertex_input_description_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src")
		target_compile_options(abyssal_engine_vertex_input_description_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_vertex_input_description_tests COMMAND abyssal_engine_vertex_input_description_tests)
	endif()

	# --- Graphics descriptions: Vulkan vertex input translation 024 (Vulkan headers only, no GPU) ---
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/024_test_vulkan_vertex_input.c")
		add_executable(abyssal_engine_vulkan_vertex_input_tests
			tst/024_test_vulkan_vertex_input.c
			src/rendering/vulkan/vulkan_vertex_input.c
			src/rendering/description/vertex_input_description.c)
		target_include_directories(abyssal_engine_vulkan_vertex_input_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src" ${ABYSSAL_VULKAN_INCLUDE_DIRS})
		target_compile_options(abyssal_engine_vulkan_vertex_input_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_vulkan_vertex_input_tests COMMAND abyssal_engine_vulkan_vertex_input_tests)
	endif()

	# --- Graphics descriptions: pipeline state descriptions 025 (pure validator, no Vulkan) ---
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/025_test_pipeline_state_description.c")
		add_executable(abyssal_engine_pipeline_state_description_tests
			tst/025_test_pipeline_state_description.c
			src/rendering/description/pipeline_state_description.c)
		target_include_directories(abyssal_engine_pipeline_state_description_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src")
		target_compile_options(abyssal_engine_pipeline_state_description_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_pipeline_state_description_tests COMMAND abyssal_engine_pipeline_state_description_tests)
	endif()

	# --- Graphics descriptions: Vulkan pipeline state translation 026 (Vulkan headers only, no GPU) ---
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/026_test_vulkan_pipeline_state.c")
		add_executable(abyssal_engine_vulkan_pipeline_state_tests
			tst/026_test_vulkan_pipeline_state.c
			src/rendering/vulkan/vulkan_pipeline_state.c)
		target_include_directories(abyssal_engine_vulkan_pipeline_state_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src" ${ABYSSAL_VULKAN_INCLUDE_DIRS})
		target_compile_options(abyssal_engine_vulkan_pipeline_state_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_vulkan_pipeline_state_tests COMMAND abyssal_engine_vulkan_pipeline_state_tests)
	endif()

	# --- Graphics pipelines: graphics pipeline description and pipeline store 027 (pure, no Vulkan) ---
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/027_test_graphics_pipeline_description.c")
		add_executable(abyssal_engine_graphics_pipeline_description_tests
			tst/027_test_graphics_pipeline_description.c
			src/rendering/description/graphics_pipeline_description.c
			src/rendering/description/texture_description.c
			src/rendering/description/shader_description.c
			src/rendering/description/pipeline_layout_description.c
			src/rendering/description/vertex_input_description.c
			src/rendering/description/pipeline_state_description.c
			src/rendering/pipeline/pipeline_store.c
			src/resources/core/resource_pool.c
			src/memory/arena.c
			src/memory/memory_accounting.c
			src/memory/allocator.c
			src/core/return_codes.c)
		target_include_directories(abyssal_engine_graphics_pipeline_description_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src")
		target_compile_options(abyssal_engine_graphics_pipeline_description_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_graphics_pipeline_description_tests COMMAND abyssal_engine_graphics_pipeline_description_tests)
	endif()

	# --- Frame primitives on the fake renderer (033 state machine + allocation gate, 034 mode equivalence) ---
	# Engine sources WITHOUT the Vulkan backend + tst/fixture/fake_renderer.c (FRAME_CORE_OBJS of bld/Makefile_tests)
	add_library(abyssal_device_test_object OBJECT src/audio/device/audio_device.c)
	target_include_directories(abyssal_device_test_object PRIVATE src)
	target_compile_options(abyssal_device_test_object PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
	set(ABYSSAL_ENGINE_FRAME_TEST_SOURCES
		src/core/return_codes.c
		src/core/engine_core.c
		src/core/engine_tuning.c
		src/core/timing.c
		src/core/frame/engine_frame.c
		src/core/frame/frame_serial.c
		src/core/engine_buffers.c
		src/core/engine_memory_control.c
		src/core/engine_textures.c
		src/core/engine_bindings.c
		src/core/engine_transient.c
		src/core/engine_assets.c
		src/core/engine_audio.c
		src/audio/audio_mixer.c
		src/audio/audio_quality.c
		src/audio/audio_spatial.c
		src/audio/audio_spatial_render.c
		src/audio/steam/audio_steam_alloc.c
		${ABYSSAL_AUDIO_STEAM_SOURCE}
		$<TARGET_OBJECTS:abyssal_device_test_object>
		${ABYSSAL_RESOURCE_CORE_SOURCES}
		src/resources/assets/asset_formats.c
		src/resources/assets/asset_codecs_none.c
		src/events/event_queue.c
		src/memory/arena.c
		src/memory/memory_accounting.c
		src/memory/allocator.c
		src/resources/core/resource_pool.c
		src/resources/core/retire_queue.c
		src/rendering/pipeline/pipeline_store.c
		src/rendering/buffer/buffer_store.c
		src/rendering/texture/texture_store.c
		src/rendering/texture/sampler_store.c
		src/rendering/binding/set_layout_cache.c
		src/rendering/binding/binding_set_store.c
		src/rendering/binding/transient_ring.c
		src/rendering/binding/descriptor_pool_plan.c
		src/rendering/cmd/command_encoder.c
		src/rendering/description/shader_description.c
		src/rendering/description/pipeline_layout_description.c
		src/rendering/description/vertex_input_description.c
		src/rendering/description/pipeline_state_description.c
		src/rendering/description/graphics_pipeline_description.c
		src/rendering/description/buffer_description.c
		src/rendering/description/texture_description.c
		src/rendering/description/pass_description.c
		src/rendering/description/sampler_description.c
		src/rendering/description/binding_set_description.c
		src/api/engine.c
		tst/fixture/fake_renderer.c
		tst/fixture/test_simulation.c)
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/033_test_frame_state_machine.c")
		add_executable(abyssal_engine_frame_state_machine_tests
			tst/033_test_frame_state_machine.c ${ABYSSAL_ENGINE_FRAME_TEST_SOURCES})
		target_include_directories(abyssal_engine_frame_state_machine_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src"
			"${CMAKE_CURRENT_SOURCE_DIR}/tst")
		abyssal_engine_wrap_allocator(abyssal_engine_frame_state_machine_tests tst/033_test_frame_state_machine.c)
		target_compile_options(abyssal_engine_frame_state_machine_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_frame_state_machine_tests COMMAND abyssal_engine_frame_state_machine_tests)
	endif()
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/034_test_frame_modes.c")
		add_executable(abyssal_engine_frame_modes_tests
			tst/034_test_frame_modes.c ${ABYSSAL_ENGINE_FRAME_TEST_SOURCES})
		target_include_directories(abyssal_engine_frame_modes_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src"
			"${CMAKE_CURRENT_SOURCE_DIR}/tst")
		target_compile_options(abyssal_engine_frame_modes_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_frame_modes_tests COMMAND abyssal_engine_frame_modes_tests)
	endif()

	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/038_test_buffers.c")
		add_executable(abyssal_engine_buffers_tests
			tst/038_test_buffers.c ${ABYSSAL_ENGINE_FRAME_TEST_SOURCES})
		target_include_directories(abyssal_engine_buffers_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src"
			"${CMAKE_CURRENT_SOURCE_DIR}/tst")
		abyssal_engine_wrap_allocator(abyssal_engine_buffers_tests tst/038_test_buffers.c)
		target_compile_options(abyssal_engine_buffers_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_buffers_tests COMMAND abyssal_engine_buffers_tests)
	endif()

	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/048_test_s6_resources.c")
		add_executable(abyssal_engine_s6_resources_tests
			tst/048_test_s6_resources.c ${ABYSSAL_ENGINE_FRAME_TEST_SOURCES})
		target_include_directories(abyssal_engine_s6_resources_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src"
			"${CMAKE_CURRENT_SOURCE_DIR}/tst")
		abyssal_engine_wrap_allocator(abyssal_engine_s6_resources_tests tst/048_test_s6_resources.c)
		target_compile_options(abyssal_engine_s6_resources_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_s6_resources_tests COMMAND abyssal_engine_s6_resources_tests)
	endif()

	# --- S7 render targets and passes 051 (fake renderer, --wrap for the zero-allocation run) ---
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/051_test_s7_passes.c")
		add_executable(abyssal_engine_s7_passes_tests
			tst/051_test_s7_passes.c ${ABYSSAL_ENGINE_FRAME_TEST_SOURCES})
		target_include_directories(abyssal_engine_s7_passes_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src"
			"${CMAKE_CURRENT_SOURCE_DIR}/tst")
		abyssal_engine_wrap_allocator(abyssal_engine_s7_passes_tests tst/051_test_s7_passes.c)
		target_compile_options(abyssal_engine_s7_passes_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_s7_passes_tests COMMAND abyssal_engine_s7_passes_tests)
	endif()

	# --- S8 asset layer 054 (fake renderer with the real PNG / Ogg codecs, --wrap; run from engine/) ---
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/054_test_assets.c")
		set(ABYSSAL_ASSETS_TEST_SOURCES ${ABYSSAL_ENGINE_FRAME_TEST_SOURCES})
		list(REMOVE_ITEM ABYSSAL_ASSETS_TEST_SOURCES src/resources/assets/asset_codecs_none.c)
		list(APPEND ABYSSAL_ASSETS_TEST_SOURCES src/resources/assets/asset_codecs.c
			src/resources/loader/png/loader_image.c src/resources/loader/ogg/loader_audio.c)
		add_executable(abyssal_engine_assets_tests tst/054_test_assets.c ${ABYSSAL_ASSETS_TEST_SOURCES})
		target_include_directories(abyssal_engine_assets_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src"
			"${CMAKE_CURRENT_SOURCE_DIR}/tst")
		target_link_libraries(abyssal_engine_assets_tests PRIVATE PkgConfig::ABYSSAL_AUDIO PkgConfig::ABYSSAL_IMAGE)
		abyssal_engine_wrap_allocator(abyssal_engine_assets_tests tst/054_test_assets.c)
		target_compile_options(abyssal_engine_assets_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_assets_tests COMMAND abyssal_engine_assets_tests
			WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
	endif()

	# --- Audio mixer (Mission 0009): 061 render side alone (pure, golden PCM); 062 engine audio API on the fake
	#     renderer with the raw PCM test codec instead of asset_codecs_none.c, --wrap, threaded stress (pthread) ---
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/061_test_audio_mixer.c")
		add_executable(abyssal_engine_audio_mixer_tests
			tst/061_test_audio_mixer.c
			src/audio/audio_mixer.c
			src/audio/audio_spatial_render.c
			src/core/return_codes.c)
		target_include_directories(abyssal_engine_audio_mixer_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src")
		target_compile_options(abyssal_engine_audio_mixer_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_audio_mixer_tests COMMAND abyssal_engine_audio_mixer_tests)
	endif()
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/067_test_audio_quality.c")
		add_executable(abyssal_engine_audio_quality_tests
			tst/067_test_audio_quality.c
			src/audio/audio_quality.c
			src/core/engine_tuning.c
			src/core/return_codes.c)
		target_include_directories(abyssal_engine_audio_quality_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src")
		target_compile_options(abyssal_engine_audio_quality_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_audio_quality_tests COMMAND abyssal_engine_audio_quality_tests)
	endif()
	# Mission 0011 stage 1: pure LOW spatial math + mixer render proof (owner floats, integer mix)
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/068_test_audio_spatial.c")
		add_executable(abyssal_engine_audio_spatial_tests
			tst/068_test_audio_spatial.c
			src/audio/audio_spatial.c
			src/audio/audio_mixer.c
			src/audio/audio_spatial_render.c
			src/core/return_codes.c)
		target_include_directories(abyssal_engine_audio_spatial_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src")
		target_compile_options(abyssal_engine_audio_spatial_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		target_link_libraries(abyssal_engine_audio_spatial_tests PRIVATE m)
		add_test(NAME abyssal_engine_audio_spatial_tests COMMAND abyssal_engine_audio_spatial_tests)
	endif()
	# Mission 0011 stage 2: Steam Audio allocator bridge (X6 / X8) without the SDK, plus its committed
	# negative-control mutants (one executable per mutant; each passes only if its targeted check fails)
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/070_test_steam_alloc.c")
		find_package(Threads REQUIRED)
		set(ABYSSAL_STEAM_ALLOC_CASES
			"0|none|"
			"1|zero|simultaneous zero-size requests get distinct pointers"
			"2|align|alignment honoured from the actual address"
			"3|ownership|foreign-generation block not freed"
			"4|peak|does not resurrect the retired peak"
			"5|gate|closed admission refuses entry"
			"6|drain|callback freed through the published descriptor"
			"7|drain|parked reader's storage never poisoned")
		foreach(entry IN LISTS ABYSSAL_STEAM_ALLOC_CASES)
			string(REPLACE "|" ";" parts "${entry}")
			list(GET parts 0 mutant)
			list(GET parts 1 expect)
			list(LENGTH parts nparts)
			set(message "")
			if(nparts GREATER 2)
				list(GET parts 2 message)
			endif()
			if(mutant STREQUAL "0")
				set(target abyssal_engine_steam_alloc_tests)
			else()
				set(target abyssal_engine_steam_alloc_mutant${mutant}_tests)
			endif()
			add_executable(${target} tst/070_test_steam_alloc.c)
			target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
			target_compile_definitions(${target} PRIVATE STEAM_ALLOC_TEST_MUTANT=${mutant} EXPECT_FAIL="${expect}"
				EXPECT_MSG="${message}")
			target_compile_options(${target} PRIVATE ${ABYSSAL_ENGINE_C_FLAGS} -fno-builtin-malloc -fno-builtin-free)
			target_link_options(${target} PRIVATE "-Wl,--wrap=malloc,--wrap=free")
			target_link_libraries(${target} PRIVATE Threads::Threads)
			add_test(NAME ${target} COMMAND ${target})
			set_tests_properties(${target} PROPERTIES TIMEOUT 60)
		endforeach()
	endif()
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/062_test_audio.c")
		find_package(Threads REQUIRED)
		set(ABYSSAL_AUDIO_TEST_SOURCES ${ABYSSAL_ENGINE_FRAME_TEST_SOURCES})
		list(REMOVE_ITEM ABYSSAL_AUDIO_TEST_SOURCES src/resources/assets/asset_codecs_none.c)
		list(APPEND ABYSSAL_AUDIO_TEST_SOURCES tst/fixture/raw_audio_codec.c)
		add_executable(abyssal_engine_audio_tests tst/062_test_audio.c ${ABYSSAL_AUDIO_TEST_SOURCES})
		target_include_directories(abyssal_engine_audio_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src"
			"${CMAKE_CURRENT_SOURCE_DIR}/tst")
		target_link_libraries(abyssal_engine_audio_tests PRIVATE Threads::Threads)
		abyssal_engine_wrap_allocator(abyssal_engine_audio_tests tst/062_test_audio.c)
		target_compile_options(abyssal_engine_audio_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		# Mission 0011 stage 1: public play_spatial / poses on fake renderer
		if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/069_test_audio_spatial_api.c")
			add_executable(abyssal_engine_audio_spatial_api_tests
				tst/069_test_audio_spatial_api.c ${ABYSSAL_AUDIO_TEST_SOURCES})
			target_include_directories(abyssal_engine_audio_spatial_api_tests PRIVATE
				"${CMAKE_CURRENT_SOURCE_DIR}/src"
				"${CMAKE_CURRENT_SOURCE_DIR}/tst")
			target_link_libraries(abyssal_engine_audio_spatial_api_tests PRIVATE Threads::Threads m)
			target_compile_options(abyssal_engine_audio_spatial_api_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
			add_test(NAME abyssal_engine_audio_spatial_api_tests COMMAND abyssal_engine_audio_spatial_api_tests)
		endif()
		# Mission 0011 stage 2: the optional Steam Audio backend with the REAL library, loaded at run time. Built with
		# audio_steam.c whatever ABYSSAL_AUDIO_STEAM says (nothing is linked). The library directory is given only at
		# configure time (no path in the repo): without it the test is skipped (77) unless the library is on the
		# default search path; with it the library is required.
		set(ABYSSAL_STEAM_AUDIO_LIBRARY_DIR "" CACHE PATH "Directory of phonon.dll / libphonon.so for test 071 (optional)")
		if(NOT ABYSSAL_STEAM_AUDIO_LIBRARY_DIR AND DEFINED ENV{ABYSSAL_STEAM_AUDIO_LIBRARY_DIR})
			set(ABYSSAL_STEAM_AUDIO_LIBRARY_DIR "$ENV{ABYSSAL_STEAM_AUDIO_LIBRARY_DIR}") # e.g. exported for run_gate.sh
		endif()
		if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/071_test_steam_audio.c")
			set(ABYSSAL_STEAM_TEST_SOURCES ${ABYSSAL_AUDIO_TEST_SOURCES})
			list(REMOVE_ITEM ABYSSAL_STEAM_TEST_SOURCES src/audio/steam/audio_steam_none.c src/audio/steam/audio_steam.c)
			list(APPEND ABYSSAL_STEAM_TEST_SOURCES src/audio/steam/audio_steam.c)
			add_executable(abyssal_engine_steam_audio_tests tst/071_test_steam_audio.c ${ABYSSAL_STEAM_TEST_SOURCES})
			target_include_directories(abyssal_engine_steam_audio_tests PRIVATE
				"${CMAKE_CURRENT_SOURCE_DIR}/src"
				"${CMAKE_CURRENT_SOURCE_DIR}/tst")
			target_link_libraries(abyssal_engine_steam_audio_tests PRIVATE Threads::Threads m ${CMAKE_DL_LIBS})
			target_compile_options(abyssal_engine_steam_audio_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
			add_test(NAME abyssal_engine_steam_audio_tests COMMAND abyssal_engine_steam_audio_tests)
			set_tests_properties(abyssal_engine_steam_audio_tests PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
			if(ABYSSAL_STEAM_AUDIO_LIBRARY_DIR)
				file(TO_NATIVE_PATH "${ABYSSAL_STEAM_AUDIO_LIBRARY_DIR}" steam_native_dir)
				if(WIN32)
					set(steam_env "PATH=path_list_prepend:${steam_native_dir}")
				else()
					set(steam_env "LD_LIBRARY_PATH=path_list_prepend:${ABYSSAL_STEAM_AUDIO_LIBRARY_DIR}")
				endif()
				set_tests_properties(abyssal_engine_steam_audio_tests PROPERTIES
					ENVIRONMENT "ABYSSAL_TEST_STEAM_AUDIO_REQUIRED=1"
					ENVIRONMENT_MODIFICATION "${steam_env}")
			endif()
		endif()
		# Mission 0010: device adapter (063, private seam, clocked null backend), threaded PCM release
		# stress (064), engine-owned device through the public API (065)
		foreach(case IN ITEMS device:063_test_audio_device stress:064_test_audio_stress owned:065_test_audio_owned)
			string(REPLACE ":" ";" pair "${case}")
			list(GET pair 0 tag)
			list(GET pair 1 source)
			set(target abyssal_engine_audio_${tag}_tests)
			add_executable(${target} tst/${source}.c ${ABYSSAL_AUDIO_TEST_SOURCES})
			target_include_directories(${target} PRIVATE src tst)
			target_compile_options(${target} PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
			target_link_libraries(${target} PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
			add_test(NAME ${target} COMMAND ${target})
			set_tests_properties(${target} PROPERTIES TIMEOUT 20)
		endforeach()
		# 066: unconfirmed backend stop (quarantine). The test #includes audio_device.c with its stop seam
		# replaced, so it links the frame sources WITHOUT the device object.
		set(ABYSSAL_AUDIO_FAULT_TEST_SOURCES ${ABYSSAL_AUDIO_TEST_SOURCES})
		list(REMOVE_ITEM ABYSSAL_AUDIO_FAULT_TEST_SOURCES $<TARGET_OBJECTS:abyssal_device_test_object>)
		add_executable(abyssal_engine_audio_device_faults_tests tst/066_test_audio_device_faults.c
			${ABYSSAL_AUDIO_FAULT_TEST_SOURCES})
		target_include_directories(abyssal_engine_audio_device_faults_tests PRIVATE src tst)
		target_compile_options(abyssal_engine_audio_device_faults_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		target_link_libraries(abyssal_engine_audio_device_faults_tests PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
		add_test(NAME abyssal_engine_audio_device_faults_tests COMMAND abyssal_engine_audio_device_faults_tests)
		set_tests_properties(abyssal_engine_audio_device_faults_tests PROPERTIES TIMEOUT 30)
		add_test(NAME abyssal_engine_audio_tests COMMAND abyssal_engine_audio_tests)
	endif()

	# --- Controlled memory mode 039 (fake renderer, --wrap for the zero-allocation run) ---
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/039_test_memory_budget.c")
		add_executable(abyssal_engine_memory_budget_tests
			tst/039_test_memory_budget.c ${ABYSSAL_ENGINE_FRAME_TEST_SOURCES})
		target_include_directories(abyssal_engine_memory_budget_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src"
			"${CMAKE_CURRENT_SOURCE_DIR}/tst")
		abyssal_engine_wrap_allocator(abyssal_engine_memory_budget_tests tst/039_test_memory_budget.c)
		target_compile_options(abyssal_engine_memory_budget_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_memory_budget_tests COMMAND abyssal_engine_memory_budget_tests)
	endif()

	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/036_test_deferred_destruction.c")
		add_executable(abyssal_engine_deferred_destruction_tests
			tst/036_test_deferred_destruction.c ${ABYSSAL_ENGINE_FRAME_TEST_SOURCES})
		target_include_directories(abyssal_engine_deferred_destruction_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src"
			"${CMAKE_CURRENT_SOURCE_DIR}/tst")
		target_compile_options(abyssal_engine_deferred_destruction_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_deferred_destruction_tests COMMAND abyssal_engine_deferred_destruction_tests)
	endif()

	# --- Deferred destruction core 035: retire queue, frame serials, deferred pool slots (pure) ---
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/035_test_retire_queue.c")
		add_executable(abyssal_engine_retire_queue_tests
			tst/035_test_retire_queue.c
			src/resources/core/retire_queue.c
			src/resources/core/resource_pool.c
			src/core/frame/frame_serial.c
			src/memory/memory_accounting.c
			src/memory/allocator.c
			src/core/return_codes.c)
		target_include_directories(abyssal_engine_retire_queue_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src")
		target_compile_options(abyssal_engine_retire_queue_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_retire_queue_tests COMMAND abyssal_engine_retire_queue_tests)
	endif()

	# --- Submit serials 057: per-image swapchain wait decision (pure) ---
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/057_test_submit_serials.c")
		add_executable(abyssal_engine_submit_serials_tests
			tst/057_test_submit_serials.c
			src/rendering/sync/submit_serials.c)
		target_include_directories(abyssal_engine_submit_serials_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src")
		target_compile_options(abyssal_engine_submit_serials_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_submit_serials_tests COMMAND abyssal_engine_submit_serials_tests)
	endif()

	# --- GPU memory allocator 037: pure logic on a simulated backend (no Vulkan, no GPU) ---
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/037_test_gpu_alloc.c")
		add_executable(abyssal_engine_gpu_alloc_tests
			tst/037_test_gpu_alloc.c
			src/rendering/gpu_memory/gpu_alloc.c
			src/core/engine_tuning.c
			src/memory/memory_accounting.c
			src/memory/allocator.c
			src/core/return_codes.c)
		target_include_directories(abyssal_engine_gpu_alloc_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src")
		target_compile_options(abyssal_engine_gpu_alloc_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_gpu_alloc_tests COMMAND abyssal_engine_gpu_alloc_tests)
	endif()

	# --- Step S6 pure suites (no Vulkan, no GPU): 043 texture + sampler descriptions, 044 binding set
	#     rules, 045 transient ring arithmetic, 046 descriptor pool capacities ---
	foreach(s6_test
			"043_test_texture_sampler_description:texture_sampler_description"
			"044_test_binding_set_description:binding_set_description")
		string(REPLACE ":" ";" s6_parts "${s6_test}")
		list(GET s6_parts 0 s6_file)
		list(GET s6_parts 1 s6_name)
		if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/${s6_file}.c")
			add_executable(abyssal_engine_${s6_name}_tests
				tst/${s6_file}.c
				src/rendering/description/shader_description.c
				src/rendering/description/pipeline_layout_description.c
				src/rendering/description/texture_description.c
				src/rendering/description/pass_description.c
				src/rendering/description/sampler_description.c
				src/rendering/description/binding_set_description.c
				src/memory/memory_accounting.c
				src/memory/allocator.c
				src/core/return_codes.c)
			target_include_directories(abyssal_engine_${s6_name}_tests PRIVATE
				"${CMAKE_CURRENT_SOURCE_DIR}/src")
			target_compile_options(abyssal_engine_${s6_name}_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
			add_test(NAME abyssal_engine_${s6_name}_tests COMMAND abyssal_engine_${s6_name}_tests)
		endif()
	endforeach()
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/045_test_transient_ring.c")
		add_executable(abyssal_engine_transient_ring_tests
			tst/045_test_transient_ring.c
			src/rendering/binding/transient_ring.c)
		target_include_directories(abyssal_engine_transient_ring_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src")
		target_compile_options(abyssal_engine_transient_ring_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_transient_ring_tests COMMAND abyssal_engine_transient_ring_tests)
	endif()
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/046_test_descriptor_pool_plan.c")
		add_executable(abyssal_engine_descriptor_pool_plan_tests
			tst/046_test_descriptor_pool_plan.c
			src/rendering/binding/descriptor_pool_plan.c)
		target_include_directories(abyssal_engine_descriptor_pool_plan_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src")
		target_compile_options(abyssal_engine_descriptor_pool_plan_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_descriptor_pool_plan_tests COMMAND abyssal_engine_descriptor_pool_plan_tests)
	endif()
	# --- S7 pure suite (049): pass descriptions, resolved pass targets, pass / pipeline signatures ---
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/049_test_pass_description.c")
		add_executable(abyssal_engine_pass_description_tests
			tst/049_test_pass_description.c
			src/rendering/description/pass_description.c
			src/rendering/description/texture_description.c
			src/core/return_codes.c)
		target_include_directories(abyssal_engine_pass_description_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src")
		target_compile_options(abyssal_engine_pass_description_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_pass_description_tests COMMAND abyssal_engine_pass_description_tests)
	endif()
	# --- S8 pure suite (053): engine raw texture / mesh files, content sniffing ---
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/053_test_asset_formats.c")
		add_executable(abyssal_engine_asset_formats_tests
			tst/053_test_asset_formats.c
			src/resources/assets/asset_formats.c
			src/rendering/description/texture_description.c
			src/core/return_codes.c)
		target_include_directories(abyssal_engine_asset_formats_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src")
		target_compile_options(abyssal_engine_asset_formats_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_asset_formats_tests COMMAND abyssal_engine_asset_formats_tests)
	endif()
	# --- S6 CPU stores (047): set layout cache, binding set store, texture/sampler stores, uploads (pure) ---
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/047_test_s6_stores.c")
		add_executable(abyssal_engine_s6_stores_tests
			tst/047_test_s6_stores.c
			src/rendering/binding/set_layout_cache.c
			src/rendering/binding/binding_set_store.c
			src/rendering/buffer/buffer_store.c
			src/rendering/texture/texture_store.c
			src/rendering/texture/sampler_store.c
			src/resources/core/resource_pool.c
			src/resources/core/retire_queue.c
			src/rendering/description/shader_description.c
			src/rendering/description/pipeline_layout_description.c
			src/rendering/description/vertex_input_description.c
			src/rendering/description/pipeline_state_description.c
			src/rendering/description/graphics_pipeline_description.c
			src/rendering/description/buffer_description.c
			src/rendering/description/texture_description.c
			src/rendering/description/pass_description.c
			src/rendering/description/sampler_description.c
			src/rendering/description/binding_set_description.c
			src/memory/arena.c
			src/memory/memory_accounting.c
			src/memory/allocator.c
			src/core/return_codes.c)
		target_include_directories(abyssal_engine_s6_stores_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src")
		target_compile_options(abyssal_engine_s6_stores_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_s6_stores_tests COMMAND abyssal_engine_s6_stores_tests)
	endif()

	# --- Memory system 028: accounting, host allocator hook, default aligned allocator (pure) ---
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/028_test_memory.c")
		add_executable(abyssal_engine_memory_tests
			tst/028_test_memory.c
			src/memory/memory_accounting.c
			src/memory/allocator.c
			src/core/return_codes.c)
		target_include_directories(abyssal_engine_memory_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src")
		target_compile_options(abyssal_engine_memory_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_memory_tests COMMAND abyssal_engine_memory_tests)
	endif()

	# --- Generic resource pool 029 (pure) ---
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/029_test_resource_pool.c")
		add_executable(abyssal_engine_resource_pool_tests
			tst/029_test_resource_pool.c
			src/resources/core/resource_pool.c
			src/memory/memory_accounting.c
			src/memory/allocator.c
			src/core/return_codes.c)
		target_include_directories(abyssal_engine_resource_pool_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src")
		target_compile_options(abyssal_engine_resource_pool_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_resource_pool_tests COMMAND abyssal_engine_resource_pool_tests)
	endif()

	# --- Vulkan version negotiation 031 (Vulkan headers only, no GPU, no loader) ---
	if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/031_test_vulkan_version.c")
		add_executable(abyssal_engine_vulkan_version_tests
			tst/031_test_vulkan_version.c
			src/rendering/vulkan/vulkan_version.c)
		target_include_directories(abyssal_engine_vulkan_version_tests PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src" ${ABYSSAL_VULKAN_INCLUDE_DIRS})
		target_compile_options(abyssal_engine_vulkan_version_tests PRIVATE ${ABYSSAL_ENGINE_C_FLAGS})
		add_test(NAME abyssal_engine_vulkan_version_tests COMMAND abyssal_engine_vulkan_version_tests)
	endif()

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
