# platform/android/CMakeLists.txt — Android runtime (NDK) of the Abyssal Engine.
#
# Builds ONE shared library, libabyssal_android.so, loaded by GameActivity
# (AndroidManifest meta-data android.app.lib_name = abyssal_android):
#   abyssal_engine_android  static: the engine core compiled UNMODIFIED from
#                           <workspace>/abyssal-engine/engine/src with the NDK,
#                           plus three libs/vulkan_utils files the Vulkan
#                           renderer calls (debug report, getters, significations)
#   abyssal_android         shared: src/android_*.c (platform layer) + the
#                           GameActivity native glue (prefab game-activity_static)
#                           + the application (demo/android_demo_app.c: provides
#                           abyssal_android_app, its engine callbacks, android_app.h)
#
# Engine sources NOT built for Android (never reached from engine.h, they need
# desktop-only libraries): core/threads_manager.c, the library-backed loaders resources/loader/{png,ogg,font},
# resources/loader/builtin and resources/assets/asset_codecs.c (libpng, vorbisfile,
# FreeType: asset_codecs_none.c stands in for asset_codecs.c).
# Keep ABYSSAL_ENGINE_ANDROID_SOURCES in sync with engine/CMakeLists.txt
# ABYSSAL_ENGINE_SOURCES minus those files.
#
# Driven by Gradle (app/build.gradle.kts, externalNativeBuild). The workspace
# root defaults to ../../.. (this repo lives in abyssal-engine/platform/android);
# override with -DABYSSAL_WORKSPACE_DIR=... (Gradle property abyssal.workspaceDir).

cmake_minimum_required(VERSION 3.22.1)

project(abyssal_android VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

get_filename_component(_abyssal_default_workspace "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
set(ABYSSAL_WORKSPACE_DIR "${_abyssal_default_workspace}" CACHE PATH
	"AbyssalEngine workspace root (contains abyssal-engine/ and libs/)")
set(ABYSSAL_ENGINE_DIR "${ABYSSAL_WORKSPACE_DIR}/abyssal-engine/engine" CACHE PATH
	"Engine module (engine/src is the include root)")
set(ABYSSAL_LIBS_DIR "${ABYSSAL_WORKSPACE_DIR}/libs" CACHE PATH
	"Workspace libs/ (vulkan_utils)")

foreach(_abyssal_required
		"${ABYSSAL_ENGINE_DIR}/src/api/engine.h"
		"${ABYSSAL_LIBS_DIR}/vulkan_utils/inc/vulkan_utils.h")
	if(NOT EXISTS "${_abyssal_required}")
		message(FATAL_ERROR "Missing ${_abyssal_required}: set ABYSSAL_WORKSPACE_DIR "
			"(Gradle property abyssal.workspaceDir) to the AbyssalEngine workspace root")
	endif()
endforeach()

set(ABYSSAL_WARNING_FLAGS -Wall)
# Engine warning set (Mission 0005, same list as engine/Makefile and engine/CMakeLists.txt): applied to
# the engine target only; the Android platform code keeps -Wall until it is cleaned.
set(ABYSSAL_ENGINE_WARNING_FLAGS -Wall -Wextra -Wshadow -Wconversion -Wsign-conversion -Wformat=2 -Wundef -Wvla
	-Wpointer-arith -Wcast-qual -Wwrite-strings
	$<$<COMPILE_LANGUAGE:C>:-Wstrict-prototypes> $<$<COMPILE_LANGUAGE:C>:-Wmissing-prototypes>)

# Optional Steam Audio backend (Mission 0011, same switch as engine/CMakeLists.txt): ON compiles
# audio/steam/audio_steam.c, which dlopen()s libphonon.so at run time (never linked; the app must ship it).
option(ABYSSAL_AUDIO_STEAM "Build the optional Steam Audio (HRTF) backend, loaded at run time" OFF)
if(ABYSSAL_AUDIO_STEAM)
	set(ABYSSAL_AUDIO_STEAM_SOURCE ${ABYSSAL_ENGINE_DIR}/src/audio/steam/audio_steam.c)
else()
	set(ABYSSAL_AUDIO_STEAM_SOURCE ${ABYSSAL_ENGINE_DIR}/src/audio/steam/audio_steam_none.c)
endif()

# ---------------------------------------------------------------------------
# Engine core + libs used by the Vulkan renderer (static)
# ---------------------------------------------------------------------------
set(ABYSSAL_ENGINE_ANDROID_SOURCES
	${ABYSSAL_ENGINE_DIR}/src/core/return_codes.c
	${ABYSSAL_ENGINE_DIR}/src/core/engine_core.c
	${ABYSSAL_ENGINE_DIR}/src/core/engine_tuning.c
	${ABYSSAL_ENGINE_DIR}/src/core/timing.c
	${ABYSSAL_ENGINE_DIR}/src/core/frame/engine_frame.c
	${ABYSSAL_ENGINE_DIR}/src/core/frame/frame_serial.c
	${ABYSSAL_ENGINE_DIR}/src/core/engine_buffers.c
	${ABYSSAL_ENGINE_DIR}/src/core/engine_memory_control.c
	${ABYSSAL_ENGINE_DIR}/src/core/engine_textures.c
	${ABYSSAL_ENGINE_DIR}/src/core/engine_bindings.c
	${ABYSSAL_ENGINE_DIR}/src/core/engine_transient.c
	${ABYSSAL_ENGINE_DIR}/src/events/event_queue.c
	${ABYSSAL_ENGINE_DIR}/src/memory/arena.c
	${ABYSSAL_ENGINE_DIR}/src/memory/memory_accounting.c
	${ABYSSAL_ENGINE_DIR}/src/memory/allocator.c
	${ABYSSAL_ENGINE_DIR}/src/resources/core/resource_pool.c
	${ABYSSAL_ENGINE_DIR}/src/resources/core/retire_queue.c
	${ABYSSAL_ENGINE_DIR}/src/core/engine_assets.c
	${ABYSSAL_ENGINE_DIR}/src/core/engine_audio.c
	${ABYSSAL_ENGINE_DIR}/src/audio/audio_mixer.c
	${ABYSSAL_ENGINE_DIR}/src/audio/audio_quality.c
	${ABYSSAL_ENGINE_DIR}/src/audio/audio_spatial.c
	# Mission 0011 stage 2: binaural render hook, Steam Audio allocator bridge (X6 / X8), optional backend
	${ABYSSAL_ENGINE_DIR}/src/audio/audio_spatial_render.c
	${ABYSSAL_ENGINE_DIR}/src/audio/steam/audio_steam_alloc.c
	${ABYSSAL_AUDIO_STEAM_SOURCE}
	# Engine-owned playback (miniaudio loads AAudio/OpenSL ES dynamically).
	${ABYSSAL_ENGINE_DIR}/src/audio/device/audio_device.c
	${ABYSSAL_ENGINE_DIR}/src/resources/assets/asset_formats.c
	# No libpng / vorbisfile on Android: PNG and Ogg assets return ASSET_UNSUPPORTED_EXCEPTION
	${ABYSSAL_ENGINE_DIR}/src/resources/assets/asset_codecs_none.c
	# Asset layer (S8): the portable resource manager core, no codec library
	${ABYSSAL_ENGINE_DIR}/src/resources/registry/asset_registry.c
	${ABYSSAL_ENGINE_DIR}/src/resources/manager/resource_manager.c
	${ABYSSAL_ENGINE_DIR}/src/resources/manager/resource_cache.c
	${ABYSSAL_ENGINE_DIR}/src/resources/manager/resource_deps.c
	${ABYSSAL_ENGINE_DIR}/src/resources/placeholder/resource_placeholders.c
	${ABYSSAL_ENGINE_DIR}/src/resources/loader/loader_text.c
	${ABYSSAL_ENGINE_DIR}/src/resources/loader/loader_data.c
	${ABYSSAL_ENGINE_DIR}/src/resources/loader/shader/loader_shader.c
	${ABYSSAL_ENGINE_DIR}/src/resources/loader/shader/spirv_module.c
	${ABYSSAL_ENGINE_DIR}/src/api/engine.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/vulkan/vulkan_renderer.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/vulkan/renderer/renderer_instance.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/vulkan/renderer/renderer_device.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/vulkan/renderer/renderer_swapchain.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/vulkan/renderer/renderer_pipelines.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/vulkan/renderer/renderer_frame.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/vulkan/renderer/renderer_commands.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/vulkan/vulkan_shader.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/vulkan/vulkan_pipeline_layout.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/vulkan/vulkan_vertex_input.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/vulkan/vulkan_pipeline_state.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/vulkan/vulkan_graphics_pipeline.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/vulkan/vulkan_version.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/vulkan/vulkan_gpu_memory.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/vulkan/vulkan_buffer.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/vulkan/vulkan_texture.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/vulkan/vulkan_binding.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/vulkan/vulkan_rendering.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/description/shader_description.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/description/pipeline_layout_description.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/description/vertex_input_description.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/description/pipeline_state_description.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/description/graphics_pipeline_description.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/description/buffer_description.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/description/texture_description.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/description/sampler_description.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/description/binding_set_description.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/description/pass_description.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/gpu_memory/gpu_alloc.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/pipeline/pipeline_store.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/buffer/buffer_store.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/texture/texture_store.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/texture/sampler_store.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/binding/set_layout_cache.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/binding/binding_set_store.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/binding/transient_ring.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/binding/descriptor_pool_plan.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/cmd/command_encoder.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/sync/submit_serials.c
	${ABYSSAL_ENGINE_DIR}/src/rendering/gpu/gpu_selection.c)

# The renderer only calls CreateDebugReportCallbackEXT / debugCallback
# (vulkan_utils.c), vkuGetPhysicalDevices, vkuGetInstanceLayerProperties
# (getters) and vkuGetResultSignification (significations); the rest of
# vulkan_utils (descriptions, allocator...) and libs/c_utils are not needed.
set(ABYSSAL_VULKAN_UTILS_SOURCES
	${ABYSSAL_LIBS_DIR}/vulkan_utils/src/vulkan_utils/vulkan_utils.c
	${ABYSSAL_LIBS_DIR}/vulkan_utils/src/vulkan_utils/vulkan_utils_getters.c
	${ABYSSAL_LIBS_DIR}/vulkan_utils/src/vulkan_utils/vulkan_utils_significations.c)
# vulkan_utils_significations.c was written against pre-1.1 Vulkan headers: it
# names enum values removed since (*_RANGE_SIZE, *_KHX). The NDK headers are
# newer, so give those names their historical values (the values the old
# headers had; they only label switch cases, no Vulkan call uses them).
set_source_files_properties(${ABYSSAL_LIBS_DIR}/vulkan_utils/src/vulkan_utils/vulkan_utils_significations.c
	PROPERTIES COMPILE_DEFINITIONS
	"VK_PHYSICAL_DEVICE_TYPE_RANGE_SIZE=5;VK_SYSTEM_ALLOCATION_SCOPE_RANGE_SIZE=5;VK_INTERNAL_ALLOCATION_TYPE_RANGE_SIZE=1;VK_MEMORY_HEAP_MULTI_INSTANCE_BIT_KHX=0x00000002")

add_library(abyssal_engine_android STATIC
	${ABYSSAL_ENGINE_ANDROID_SOURCES}
	${ABYSSAL_VULKAN_UTILS_SOURCES})
target_include_directories(abyssal_engine_android
	PUBLIC
		"${ABYSSAL_ENGINE_DIR}/src"          # headers next to their sources
		"${ABYSSAL_ENGINE_DIR}/src/api"      # public header as "engine.h"
	PRIVATE
		"${ABYSSAL_LIBS_DIR}/vulkan_utils/inc")
# Vendored Steam Audio headers (Apache-2.0): system headers, outside the warning set
target_include_directories(abyssal_engine_android SYSTEM PUBLIC "${ABYSSAL_ENGINE_DIR}/src/audio/steam/vendor")
target_compile_options(abyssal_engine_android PRIVATE ${ABYSSAL_ENGINE_WARNING_FLAGS})
set_source_files_properties(${ABYSSAL_ENGINE_DIR}/src/api/engine.c
	PROPERTIES COMPILE_DEFINITIONS "ABYSSAL_ENGINE_VERSION=\"${PROJECT_VERSION}\"")
# NDK sysroot Vulkan headers; libvulkan.so is the system loader
target_link_libraries(abyssal_engine_android PUBLIC vulkan m ${CMAKE_DL_LIBS})

# ---------------------------------------------------------------------------
# On-device native tests (Mission 0010): plain executables run with adb shell,
# no APK, no GameActivity (tst/run_device_tests.sh configures this mode with the
# NDK toolchain file; SDK/NDK paths come from the environment, never from here).
# ---------------------------------------------------------------------------
option(ABYSSAL_ANDROID_DEVICE_TESTS "Build the adb-run native tests instead of libabyssal_android.so" OFF)
if(ABYSSAL_ANDROID_DEVICE_TESTS)
	add_executable(abyssal_android_audio_device_test tst/030_test_android_audio_device.c)
	target_compile_options(abyssal_android_audio_device_test PRIVATE ${ABYSSAL_ENGINE_WARNING_FLAGS})
	target_link_libraries(abyssal_android_audio_device_test PRIVATE abyssal_engine_android log)
	# Mission 0011 stage 1: pure LOW spatial math on device (no Steam, no APK)
	add_executable(abyssal_android_audio_spatial_test tst/031_test_android_audio_spatial.c)
	target_compile_options(abyssal_android_audio_spatial_test PRIVATE ${ABYSSAL_ENGINE_WARNING_FLAGS})
	target_link_libraries(abyssal_android_audio_spatial_test PRIVATE abyssal_engine_android log m)
	# Mission 0011 stage 2 on device:
	# - 070: the Steam Audio allocator bridge alone (SDK-free; --wrap=malloc,free, threads, child processes);
	# - 071: the engine headless (fake renderer, no Vulkan) with the backend compiled in, the REAL libphonon.so
	#        loaded at run time when pushed next to it (run_device_tests.sh, ABYSSAL_STEAM_AUDIO_LIBRARY_DIR).
	find_package(Threads REQUIRED)
	add_executable(abyssal_android_steam_alloc_test ${ABYSSAL_ENGINE_DIR}/tst/070_test_steam_alloc.c)
	target_include_directories(abyssal_android_steam_alloc_test PRIVATE "${ABYSSAL_ENGINE_DIR}/src")
	target_compile_options(abyssal_android_steam_alloc_test PRIVATE ${ABYSSAL_ENGINE_WARNING_FLAGS}
		-fno-builtin-malloc -fno-builtin-free)
	target_link_options(abyssal_android_steam_alloc_test PRIVATE "-Wl,--wrap=malloc,--wrap=free")
	target_link_libraries(abyssal_android_steam_alloc_test PRIVATE Threads::Threads)
	set(ABYSSAL_ANDROID_HEADLESS_SOURCES ${ABYSSAL_ENGINE_ANDROID_SOURCES})
	list(FILTER ABYSSAL_ANDROID_HEADLESS_SOURCES EXCLUDE REGEX
		"/rendering/vulkan/|/rendering/gpu/|/rendering/gpu_memory/|/rendering/sync/|asset_codecs_none[.]c|/audio/steam/audio_steam(_none)?[.]c")
	add_executable(abyssal_android_steam_audio_test
		${ABYSSAL_ENGINE_DIR}/tst/071_test_steam_audio.c
		${ABYSSAL_ANDROID_HEADLESS_SOURCES}
		${ABYSSAL_ENGINE_DIR}/src/audio/steam/audio_steam.c
		${ABYSSAL_ENGINE_DIR}/tst/fixture/fake_renderer.c
		${ABYSSAL_ENGINE_DIR}/tst/fixture/test_simulation.c
		${ABYSSAL_ENGINE_DIR}/tst/fixture/raw_audio_codec.c)
	target_include_directories(abyssal_android_steam_audio_test PRIVATE
		"${ABYSSAL_ENGINE_DIR}/src" "${ABYSSAL_ENGINE_DIR}/src/api" "${ABYSSAL_ENGINE_DIR}/tst")
	target_include_directories(abyssal_android_steam_audio_test SYSTEM PRIVATE "${ABYSSAL_ENGINE_DIR}/src/audio/steam/vendor")
	target_compile_options(abyssal_android_steam_audio_test PRIVATE ${ABYSSAL_ENGINE_WARNING_FLAGS})
	target_link_libraries(abyssal_android_steam_audio_test PRIVATE Threads::Threads log m ${CMAKE_DL_LIBS})
	return()
endif()

# ---------------------------------------------------------------------------
# Android platform layer + GameActivity glue -> libabyssal_android.so
# ---------------------------------------------------------------------------
find_package(game-activity REQUIRED CONFIG)

add_library(abyssal_android SHARED
	src/android_bridge.c
	src/android_input.c
	src/android_surface.c
	src/android_assets.c
	src/android_stdio.c
	demo/android_demo_app.c)
target_include_directories(abyssal_android PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_options(abyssal_android PRIVATE ${ABYSSAL_WARNING_FLAGS})
# Debug builds forward the renderer's printf diagnostics to logcat
target_compile_definitions(abyssal_android PRIVATE
	$<$<CONFIG:Debug>:ABYSSAL_ANDROID_STDIO_TO_LOGCAT>)
target_link_libraries(abyssal_android PRIVATE
	abyssal_engine_android
	game-activity::game-activity_static
	android
	log)
# The Java GameActivity finds GameActivity_onCreate with dlsym: keep it when
# linking the static glue.
target_link_options(abyssal_android PRIVATE "-Wl,-u,GameActivity_onCreate")
# The GameActivity glue is C++: link with the C++ driver (libc++, ANDROID_STL)
set_target_properties(abyssal_android PROPERTIES LINKER_LANGUAGE CXX)
