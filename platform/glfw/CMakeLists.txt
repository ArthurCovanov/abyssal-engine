# platform/glfw/CMakeLists.txt — PC runtime (GLFW + Vulkan surface).
#
# Targets:
#   abyssal_platform_glfw              static library (window, input, config, main helpers)
#   abyssal_glfw_demo                  demo executable (OUTPUT_NAME main)
#   abyssal_platform_glfw_config_tests / abyssal_platform_glfw_input_tests (if sources exist)
#   abyssal_platform_glfw_gpu_pipeline_tests (window + Vulkan GPU, skipped otherwise)
#
# Depends on abyssal_engine (add_subdirectory(engine) first).

if(NOT TARGET abyssal_engine)
	message(FATAL_ERROR "platform/glfw needs the abyssal_engine target: add_subdirectory(engine) first")
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(ABYSSAL_GLFW REQUIRED IMPORTED_TARGET GLOBAL glfw3)

find_package(Threads REQUIRED)

set(ABYSSAL_PLATFORM_GLFW_SOURCES
	src/api/platform_glfw.c
	src/runtime/audio_session.c
	src/window/glfw_window.c
	src/window/glfw_surface.c
	src/runtime/glfw_main.c
	src/input/glfw_input.c
	src/config/config.c
	src/config/cli.c
	src/resources/file_loader.c)

add_library(abyssal_platform_glfw STATIC ${ABYSSAL_PLATFORM_GLFW_SOURCES})
target_compile_options(abyssal_platform_glfw PRIVATE -Wall -fmessage-length=0
	$<$<CONFIG:Debug>:-O0 -DDEBUG -fno-omit-frame-pointer>)
target_include_directories(abyssal_platform_glfw
	PUBLIC
		"${CMAKE_CURRENT_SOURCE_DIR}/src"
		"${CMAKE_CURRENT_SOURCE_DIR}/src/api")
# engine/src and engine/src/api come from abyssal_engine (PUBLIC include dirs)
target_link_libraries(abyssal_platform_glfw
	PUBLIC abyssal_engine PkgConfig::ABYSSAL_GLFW abyssal::inih Threads::Threads)
if(WIN32)
	target_link_libraries(abyssal_platform_glfw PUBLIC gdi32)
endif()

# Demo executable (bin/main)
add_executable(abyssal_glfw_demo demo/main.c demo/triangle_scene.c)
set_target_properties(abyssal_glfw_demo PROPERTIES
	OUTPUT_NAME main
	LINKER_LANGUAGE CXX
	RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bin")
target_compile_options(abyssal_glfw_demo PRIVATE -Wall -fmessage-length=0
	$<$<CONFIG:Debug>:-O0 -DDEBUG -fno-omit-frame-pointer>)
target_link_libraries(abyssal_glfw_demo PRIVATE abyssal_platform_glfw)
if(WIN32)
	target_link_libraries(abyssal_glfw_demo PRIVATE gdi32)
endif()

# Demo shaders (the demo owns its shader code, not the engine):
# demo/shaders/<name> -> <build>/platform/glfw/res/shaders/<name>.spv, next to bin/
find_program(ABYSSAL_GLSLANG glslangValidator)
if(ABYSSAL_GLSLANG)
	set(_demo_spv_outputs)
	foreach(shader triangle.vert quad.vert base.frag textured.vert textured.frag)
		set(_spv "${CMAKE_CURRENT_BINARY_DIR}/res/shaders/${shader}.spv")
		add_custom_command(OUTPUT "${_spv}"
			COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/res/shaders"
			COMMAND "${ABYSSAL_GLSLANG}" -V "${CMAKE_CURRENT_SOURCE_DIR}/demo/shaders/${shader}" -o "${_spv}"
			DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/demo/shaders/${shader}"
			VERBATIM)
		list(APPEND _demo_spv_outputs "${_spv}")
	endforeach()
	add_custom_target(abyssal_glfw_demo_shaders ALL DEPENDS ${_demo_spv_outputs})
	add_dependencies(abyssal_glfw_demo abyssal_glfw_demo_shaders)
else()
	message(STATUS "glslangValidator not found: demo shaders not built (bin/main will exit 1)")
endif()

# Tests (sources land in parallel; configure succeeds if absent)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/010_test_config_cli.c")
	add_executable(abyssal_platform_glfw_config_tests
		tst/010_test_config_cli.c
		src/config/config.c
		src/config/cli.c)
	target_include_directories(abyssal_platform_glfw_config_tests PRIVATE
		"${CMAKE_CURRENT_SOURCE_DIR}/src"
		"${CMAKE_CURRENT_SOURCE_DIR}/src/api")
	target_link_libraries(abyssal_platform_glfw_config_tests PRIVATE abyssal_engine abyssal::inih)
	target_compile_options(abyssal_platform_glfw_config_tests PRIVATE -Wall -fmessage-length=0)
	add_test(NAME abyssal_platform_glfw_config_tests
		COMMAND abyssal_platform_glfw_config_tests
		WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/020_test_glfw_input.c")
	add_executable(abyssal_platform_glfw_input_tests
		tst/020_test_glfw_input.c
		src/input/glfw_input.c)
	target_include_directories(abyssal_platform_glfw_input_tests PRIVATE
		"${CMAKE_CURRENT_SOURCE_DIR}/src"
		"${CMAKE_CURRENT_SOURCE_DIR}/src/api")
	target_link_libraries(abyssal_platform_glfw_input_tests PRIVATE abyssal_engine PkgConfig::ABYSSAL_GLFW)
	if(WIN32)
		target_link_libraries(abyssal_platform_glfw_input_tests PRIVATE gdi32)
	endif()
	target_compile_options(abyssal_platform_glfw_input_tests PRIVATE -Wall -fmessage-length=0)
	add_test(NAME abyssal_platform_glfw_input_tests COMMAND abyssal_platform_glfw_input_tests)
endif()

# Window-mode transition policy, with stubbed GLFW calls (no desktop/GPU).
add_executable(abyssal_platform_glfw_window_mode_tests tst/021_test_window_mode.c src/window/glfw_window.c)
target_include_directories(abyssal_platform_glfw_window_mode_tests PRIVATE src ${ABYSSAL_GLFW_INCLUDE_DIRS})
target_compile_options(abyssal_platform_glfw_window_mode_tests PRIVATE -Wall -fmessage-length=0)
add_test(NAME abyssal_platform_glfw_window_mode_tests COMMAND abyssal_platform_glfw_window_mode_tests)

# Live monitor transitions and Vulkan rendering; run serially (takes focus).
add_executable(abyssal_platform_glfw_gpu_window_mode_tests tst/022_test_gpu_window_mode.c)
set_target_properties(abyssal_platform_glfw_gpu_window_mode_tests PROPERTIES
	LINKER_LANGUAGE CXX RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bin")
target_compile_options(abyssal_platform_glfw_gpu_window_mode_tests PRIVATE -Wall -fmessage-length=0)
target_link_libraries(abyssal_platform_glfw_gpu_window_mode_tests PRIVATE abyssal_platform_glfw)
add_test(NAME abyssal_platform_glfw_gpu_window_mode_tests COMMAND abyssal_platform_glfw_gpu_window_mode_tests)
set_tests_properties(abyssal_platform_glfw_gpu_window_mode_tests PROPERTIES
	SKIP_RETURN_CODE 77 RUN_SERIAL TRUE TIMEOUT 120 FAIL_REGULAR_EXPRESSION "validation layer:")

# GPU test of the run-time graphics pipelines (window + Vulkan GPU): run next to the
# demo shaders; return code 77 (no window system / GPU / shaders / validation layer)
# = skipped, not failed. The second run is the validation negative control.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/030_test_gpu_pipelines.c")
	add_executable(abyssal_platform_glfw_gpu_pipeline_tests tst/030_test_gpu_pipelines.c)
	set_target_properties(abyssal_platform_glfw_gpu_pipeline_tests PROPERTIES
		LINKER_LANGUAGE CXX
		RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bin")
	target_compile_options(abyssal_platform_glfw_gpu_pipeline_tests PRIVATE -Wall -fmessage-length=0)
	target_link_libraries(abyssal_platform_glfw_gpu_pipeline_tests PRIVATE abyssal_platform_glfw)
	if(TARGET abyssal_glfw_demo_shaders)
		add_dependencies(abyssal_platform_glfw_gpu_pipeline_tests abyssal_glfw_demo_shaders)
	endif()
	add_test(NAME abyssal_platform_glfw_gpu_pipeline_tests
		COMMAND abyssal_platform_glfw_gpu_pipeline_tests --log 030_test_gpu_pipelines_normal.log
		WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
	add_test(NAME abyssal_platform_glfw_gpu_pipeline_negative_control
		COMMAND abyssal_platform_glfw_gpu_pipeline_tests --negative-control --log 030_test_gpu_pipelines_negative.log
		WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
	set_tests_properties(abyssal_platform_glfw_gpu_pipeline_tests abyssal_platform_glfw_gpu_pipeline_negative_control
		PROPERTIES SKIP_RETURN_CODE 77 RUN_SERIAL TRUE TIMEOUT 120)
endif()

# GPU test of the robust frame lifecycle (S3): deferred destruction in flight, minimized,
# surface cycle, format change, teardown; plus its validation negative control.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/040_test_gpu_lifecycle.c")
	add_executable(abyssal_platform_glfw_gpu_lifecycle_tests tst/040_test_gpu_lifecycle.c)
	set_target_properties(abyssal_platform_glfw_gpu_lifecycle_tests PROPERTIES
		LINKER_LANGUAGE CXX
		RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bin")
	target_compile_options(abyssal_platform_glfw_gpu_lifecycle_tests PRIVATE -Wall -fmessage-length=0)
	target_link_libraries(abyssal_platform_glfw_gpu_lifecycle_tests PRIVATE abyssal_platform_glfw)
	if(TARGET abyssal_glfw_demo_shaders)
		add_dependencies(abyssal_platform_glfw_gpu_lifecycle_tests abyssal_glfw_demo_shaders)
	endif()
	add_test(NAME abyssal_platform_glfw_gpu_lifecycle_tests
		COMMAND abyssal_platform_glfw_gpu_lifecycle_tests --log 040_test_gpu_lifecycle_normal.log
		WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
	add_test(NAME abyssal_platform_glfw_gpu_lifecycle_negative_control
		COMMAND abyssal_platform_glfw_gpu_lifecycle_tests --negative-control --log 040_test_gpu_lifecycle_negative.log
		WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
	set_tests_properties(abyssal_platform_glfw_gpu_lifecycle_tests abyssal_platform_glfw_gpu_lifecycle_negative_control
		PROPERTIES SKIP_RETURN_CODE 77 RUN_SERIAL TRUE TIMEOUT 120)
endif()

# GPU test of the buffers and the engine GPU allocator (S4): indexed instanced quad with
# vertex attributes, uploads, steady-state allocation counter, injected device OOM,
# destroy in flight, leak report; plus its validation negative control.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/041_test_gpu_buffers.c")
	add_executable(abyssal_platform_glfw_gpu_buffer_tests tst/041_test_gpu_buffers.c)
	set_target_properties(abyssal_platform_glfw_gpu_buffer_tests PROPERTIES
		LINKER_LANGUAGE CXX
		RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bin")
	target_compile_options(abyssal_platform_glfw_gpu_buffer_tests PRIVATE -Wall -fmessage-length=0)
	target_link_libraries(abyssal_platform_glfw_gpu_buffer_tests PRIVATE abyssal_platform_glfw)
	if(TARGET abyssal_glfw_demo_shaders)
		add_dependencies(abyssal_platform_glfw_gpu_buffer_tests abyssal_glfw_demo_shaders)
	endif()
	add_test(NAME abyssal_platform_glfw_gpu_buffer_tests
		COMMAND abyssal_platform_glfw_gpu_buffer_tests --log 041_test_gpu_buffers_normal.log
		WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
	add_test(NAME abyssal_platform_glfw_gpu_buffer_negative_control
		COMMAND abyssal_platform_glfw_gpu_buffer_tests --negative-control --log 041_test_gpu_buffers_negative.log
		WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
	set_tests_properties(abyssal_platform_glfw_gpu_buffer_tests abyssal_platform_glfw_gpu_buffer_negative_control
		PROPERTIES SKIP_RETURN_CODE 77 RUN_SERIAL TRUE TIMEOUT 120)
endif()

# GPU test of the controlled memory mode (S5): per-category budgets, refusal with detail
# (no device memory taken), infrastructure overrun with a 1-byte budget, release drained.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/042_test_gpu_memory_budget.c")
	add_executable(abyssal_platform_glfw_gpu_memory_budget_tests tst/042_test_gpu_memory_budget.c)
	set_target_properties(abyssal_platform_glfw_gpu_memory_budget_tests PROPERTIES
		LINKER_LANGUAGE CXX
		RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bin")
	target_compile_options(abyssal_platform_glfw_gpu_memory_budget_tests PRIVATE -Wall -fmessage-length=0)
	target_link_libraries(abyssal_platform_glfw_gpu_memory_budget_tests PRIVATE abyssal_platform_glfw)
	if(TARGET abyssal_glfw_demo_shaders)
		add_dependencies(abyssal_platform_glfw_gpu_memory_budget_tests abyssal_glfw_demo_shaders)
	endif()
	add_test(NAME abyssal_platform_glfw_gpu_memory_budget_tests
		COMMAND abyssal_platform_glfw_gpu_memory_budget_tests --log 042_test_gpu_memory_budget.log
		WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
	set_tests_properties(abyssal_platform_glfw_gpu_memory_budget_tests
		PROPERTIES SKIP_RETURN_CODE 77 RUN_SERIAL TRUE TIMEOUT 120)
endif()

# GPU test of textures, samplers, binding sets and the transient uniform ring (S6): textured
# quad with read-back, ring growth (overflow, budget), texture budget refusal, destroy in
# flight, leak report; plus its validation negative control.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/050_test_gpu_textures.c")
	add_executable(abyssal_platform_glfw_gpu_texture_tests tst/050_test_gpu_textures.c)
	set_target_properties(abyssal_platform_glfw_gpu_texture_tests PROPERTIES
		LINKER_LANGUAGE CXX
		RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bin")
	target_compile_options(abyssal_platform_glfw_gpu_texture_tests PRIVATE -Wall -fmessage-length=0)
	target_link_libraries(abyssal_platform_glfw_gpu_texture_tests PRIVATE abyssal_platform_glfw)
	if(TARGET abyssal_glfw_demo_shaders)
		add_dependencies(abyssal_platform_glfw_gpu_texture_tests abyssal_glfw_demo_shaders)
	endif()
	add_test(NAME abyssal_platform_glfw_gpu_texture_tests
		COMMAND abyssal_platform_glfw_gpu_texture_tests --log 050_test_gpu_textures_normal.log
		WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
	add_test(NAME abyssal_platform_glfw_gpu_texture_negative_control
		COMMAND abyssal_platform_glfw_gpu_texture_tests --negative-control --log 050_test_gpu_textures_negative.log
		WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
	set_tests_properties(abyssal_platform_glfw_gpu_texture_tests abyssal_platform_glfw_gpu_texture_negative_control
		PROPERTIES SKIP_RETURN_CODE 77 RUN_SERIAL TRUE TIMEOUT 120)
endif()

# GPU test of render targets and application passes (S7): render to texture then sampled,
# depth, several colour targets, pipeline / pass mismatch, steady state, swapchain-sized
# targets following a resize, budget refusal, destroy in flight; plus its negative control.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/052_test_gpu_passes.c")
	add_executable(abyssal_platform_glfw_gpu_pass_tests tst/052_test_gpu_passes.c)
	set_target_properties(abyssal_platform_glfw_gpu_pass_tests PROPERTIES
		LINKER_LANGUAGE CXX
		RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bin")
	target_compile_options(abyssal_platform_glfw_gpu_pass_tests PRIVATE -Wall -fmessage-length=0)
	target_link_libraries(abyssal_platform_glfw_gpu_pass_tests PRIVATE abyssal_platform_glfw)
	if(TARGET abyssal_glfw_demo_shaders)
		add_dependencies(abyssal_platform_glfw_gpu_pass_tests abyssal_glfw_demo_shaders)
	endif()
	add_test(NAME abyssal_platform_glfw_gpu_pass_tests
		COMMAND abyssal_platform_glfw_gpu_pass_tests --log 052_test_gpu_passes_normal.log
		WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
	add_test(NAME abyssal_platform_glfw_gpu_pass_negative_control
		COMMAND abyssal_platform_glfw_gpu_pass_tests --negative-control --log 052_test_gpu_passes_negative.log
		WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
	set_tests_properties(abyssal_platform_glfw_gpu_pass_tests abyssal_platform_glfw_gpu_pass_negative_control
		PROPERTIES SKIP_RETURN_CODE 77 RUN_SERIAL TRUE TIMEOUT 120)
endif()

# GPU test of the asset layer (S8): shaders, mesh and textures loaded by path through the
# platform file source, drawn and read back, budget eviction, destroy in flight, leak listing;
# plus its negative control. Writes its asset files in the working directory.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/055_test_gpu_assets.c")
	add_executable(abyssal_platform_glfw_gpu_asset_tests tst/055_test_gpu_assets.c)
	set_target_properties(abyssal_platform_glfw_gpu_asset_tests PROPERTIES
		LINKER_LANGUAGE CXX
		RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bin")
	target_compile_options(abyssal_platform_glfw_gpu_asset_tests PRIVATE -Wall -fmessage-length=0)
	target_link_libraries(abyssal_platform_glfw_gpu_asset_tests PRIVATE abyssal_platform_glfw)
	if(TARGET abyssal_glfw_demo_shaders)
		add_dependencies(abyssal_platform_glfw_gpu_asset_tests abyssal_glfw_demo_shaders)
	endif()
	add_test(NAME abyssal_platform_glfw_gpu_asset_tests
		COMMAND abyssal_platform_glfw_gpu_asset_tests --log 055_test_gpu_assets_normal.log
		WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
	add_test(NAME abyssal_platform_glfw_gpu_asset_negative_control
		COMMAND abyssal_platform_glfw_gpu_asset_tests --negative-control --log 055_test_gpu_assets_negative.log
		WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
	set_tests_properties(abyssal_platform_glfw_gpu_asset_tests abyssal_platform_glfw_gpu_asset_negative_control
		PROPERTIES SKIP_RETURN_CODE 77 RUN_SERIAL TRUE TIMEOUT 120)
endif()

# GPU test of the cross-frame synchronization (review follow-up): render target rendered and
# sampled every frame, ping-pong targets (sampled then attachment), STATIC buffers and a
# texture rewritten every frame, swapchain-sized target across a resize, all under the
# synchronization validation of the layer; negative control (SYNC-HAZARD expected) and the
# same hazard without the opt-in (none expected).
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/056_test_gpu_sync.c")
	add_executable(abyssal_platform_glfw_gpu_sync_tests tst/056_test_gpu_sync.c)
	set_target_properties(abyssal_platform_glfw_gpu_sync_tests PROPERTIES
		LINKER_LANGUAGE CXX
		RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bin")
	target_compile_options(abyssal_platform_glfw_gpu_sync_tests PRIVATE -Wall -fmessage-length=0)
	target_link_libraries(abyssal_platform_glfw_gpu_sync_tests PRIVATE abyssal_platform_glfw)
	if(TARGET abyssal_glfw_demo_shaders)
		add_dependencies(abyssal_platform_glfw_gpu_sync_tests abyssal_glfw_demo_shaders)
	endif()
	add_test(NAME abyssal_platform_glfw_gpu_sync_tests
		COMMAND abyssal_platform_glfw_gpu_sync_tests --log 056_test_gpu_sync_normal.log
		WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
	add_test(NAME abyssal_platform_glfw_gpu_sync_negative_control
		COMMAND abyssal_platform_glfw_gpu_sync_tests --negative-control --log 056_test_gpu_sync_negative.log
		WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
	add_test(NAME abyssal_platform_glfw_gpu_sync_without_opt_in
		COMMAND abyssal_platform_glfw_gpu_sync_tests --negative-control --no-sync --log 056_test_gpu_sync_nosync.log
		WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
	set_tests_properties(abyssal_platform_glfw_gpu_sync_tests abyssal_platform_glfw_gpu_sync_negative_control
		abyssal_platform_glfw_gpu_sync_without_opt_in
		PROPERTIES SKIP_RETURN_CODE 77 RUN_SERIAL TRUE TIMEOUT 300)
endif()

# Frame overlap: a calibrated GPU-bound load keeps two frames in flight (renderer
# counters: overlapped submits, no blocking swapchain image wait), 0 validation message.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst/058_test_gpu_frame_overlap.c")
	add_executable(abyssal_platform_glfw_gpu_overlap_tests tst/058_test_gpu_frame_overlap.c)
	set_target_properties(abyssal_platform_glfw_gpu_overlap_tests PROPERTIES
		LINKER_LANGUAGE CXX
		RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bin")
	target_compile_options(abyssal_platform_glfw_gpu_overlap_tests PRIVATE -Wall -fmessage-length=0)
	target_link_libraries(abyssal_platform_glfw_gpu_overlap_tests PRIVATE abyssal_platform_glfw)
	if(TARGET abyssal_glfw_demo_shaders)
		add_dependencies(abyssal_platform_glfw_gpu_overlap_tests abyssal_glfw_demo_shaders)
	endif()
	add_test(NAME abyssal_platform_glfw_gpu_overlap_tests
		COMMAND abyssal_platform_glfw_gpu_overlap_tests --log 058_test_gpu_frame_overlap.log
		WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
	set_tests_properties(abyssal_platform_glfw_gpu_overlap_tests
		PROPERTIES SKIP_RETURN_CODE 77 RUN_SERIAL TRUE TIMEOUT 300)
endif()


# Opt-in PC smoke test (needs a display and a GPU): tst/smoke_pc.sh on the demo.
option(ABYSSAL_PLATFORM_GLFW_SMOKE "Register the PC smoke ctest (window + GPU required)" OFF)
if(ABYSSAL_PLATFORM_GLFW_SMOKE)
	find_program(ABYSSAL_SMOKE_BASH bash REQUIRED)
	add_test(NAME abyssal_platform_glfw_smoke
		COMMAND "${ABYSSAL_SMOKE_BASH}" "${CMAKE_CURRENT_SOURCE_DIR}/tst/smoke_pc.sh" "$<TARGET_FILE:abyssal_glfw_demo>"
		WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
endif()