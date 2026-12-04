# Graph Report - engine  (2026-12-04)

## Corpus Check
- 276 files · ~386,368 words
- Verdict: corpus is large enough that graph structure adds value.
- Unclassified: 7 file(s) not represented in the graph (top: (none) 3, .ini 1, .bat 1)

## Summary
- 4364 nodes · 15316 edges · 166 communities (153 shown, 13 thin omitted)
- Extraction: 75% EXTRACTED · 25% INFERRED · 0% AMBIGUOUS · INFERRED: 3857 edges (avg confidence: 0.85)
- Token cost: 0 input · 0 output

## Graph Freshness
- Built from commit: `b27e4916`
- Run `git rev-parse HEAD` and compare to check if the graph is stale.
- Run `graphify update .` after code changes (no API cost).

## Community Hubs (Navigation)
- 062_test_audio.c
- 059_test_vulkan_faults.c
- audio_mixer.c
- 013_test_core.c
- AbyssalReturnCode
- 045_test_transient_ring.c
- memory_accounting.c
- resource_manager
- test_binding_slots
- abyssal_engine_destroy
- engine_audio.c
- 048_test_s6_resources.c
- engine_bindings.c
- stdint
- Command & index buffers
- resource_loader
- abyssal_engine_binding_set_desc
- abyssal_engine_config
- 018_test_resource_manager.c
- 054_test_assets.c
- return_codes.h
- 047_test_s6_stores.c
- begin_targets
- abyssal_engine_destroy
- AbyssalReturnInfo
- 021_test_shader_description.c
- resource_pool_is_live
- Mesh & texture decode/destroy
- GPU alloc test & tuning
- fake_renderer.c
- gpu_alloc.c
- engine_core.c
- engine_textures.c
- renderer_device.c
- Graphics pipeline create/destroy
- abyssal_engine_graphics_pipeline
- vulkan_texture.c
- command_encoder.c
- trace_text
- set_layout_key
- renderer_commands.c
- pipeline_state_description.c
- 037_test_gpu_alloc.c
- engine_memory_carve
- abyssal_engine_sampler_desc
- renderer_swapchain.c
- renderer_instance.c
- engine_buffers.c
- abyssal_engine_vertex_input_desc
- 024_test_vulkan_vertex_input.c
- abyssal_engine_frame_stats
- vulkan_gpu_memory.c
- lost_teardown
- vulkan_pipeline_state
- engine_assets.c
- 043_test_texture_sampler_description.c
- abyssal_engine_audio_stats
- binding_set_store_refs_alive
- retire_queue
- buffer_store.c
- abyssal_engine_memory_stats
- string
- abyssal_engine
- abyssal_engine_format
- abyssal_engine_event_type
- 063_test_audio_device.c
- abyssal_engine_texture_desc
- abyssal_engine_frame_info
- abyssal_engine_vertex_format
- engine_core_release
- transient_ring.c
- resource_stats
- abyssal_engine_destroy_graphics_pipeline
- 004_test_cario_freetype.cpp
- vulkan_pipeline_layout.c
- asset_registry.c
- run_gate.sh
- engine_memory_alloc
- transient_ring
- renderer_pipelines.c
- engine_memory_free
- 022_test_pipeline_layout_description.c
- 070_test_steam_alloc.c
- resource_placeholder_table
- 031_test_vulkan_version.c
- gpu_selection.c
- abyssal_engine_descriptor_type
- renderer_frame_acquire
- abyssal_engine_event
- abyssal_engine_index_type
- abyssal_engine_graphics_pipeline_desc
- abyssal_engine_memory_category_stats
- engine_tuning_defaults
- pipeline_types.h
- vulkan_buffer.c
- abyssal_engine_audio_open
- 039_test_memory_budget.c
- abyssal_engine_mesh_file_header
- 016_test_frame_alloc.c
- sim_find
- abyssal_engine_audio_device_info
- abyssal_engine_play_desc
- 051_test_s7_passes.c
- abyssal_engine_memory_physical_stats
- abyssal_engine_texture_region
- abyssal_engine_memory_infra
- spirv_module.h
- 033_test_frame_state_machine.c
- abyssal_engine_voice_state
- 020_test_posix_file_system.c
- resource_test_helpers.h
- check_helper_copy.sh
- check_plan
- abyssal_engine_audio_settings
- resource_loader.h
- check_frame_alloc.sh
- build_win.sh
- abyssal_engine_blend_factor
- abyssal_engine_pass_begin
- launch.sh
- abyssal_engine_color_target
- engine_memory_free
- 071_test_steam_audio.c
- check_glfw_free.sh
- engine_textures.c
- engine_transient.c
- 057_test_submit_serials.c
- 015_test_headless.c
- resource_loader_ctx
- engine_memory_try_reclaim
- vulkan_binding.c
- AbyssalThreadsDatas
- run_steam_audio_sdk.py
- audio_spatial_render.c
- audio_spatial.c
- loader_image.c
- asset_mesh_file
- abyssal_engine_frame_skip
- frame_test_event
- 014_test_determinism.c
- resource_audio_pcm
- loader_audio.c
- abyssal_engine_compare_op
- transient_ring_growth
- return_codes.h
- check_audio_render.sh
- loader_font.c
- audio_steam_none.c
- audio_steam.c
- retire_link
- frame_test_pipeline_init
- abyssal_engine_asset_stats
- abyssal_engine_asset_type
- texture_device_caps
- abyssal_engine_texture_file_header
- abyssal_engine_audio_capabilities
- abyssal_engine_resource_kind
- abyssal_engine_graphics_pipeline_desc
- window_proc
- asset_codecs_none.c
- abyssal_engine_log_level
- device_data

## God Nodes (most connected - your core abstractions)
1. `abyssal_engine` - 287 edges
2. `abyssal_engine_status` - 251 edges
3. `AbyssalReturnCode` - 83 edges
4. `resource_manager` - 67 edges
5. `AbyssalReturnInfo` - 65 edges
6. `abyssal_engine_destroy()` - 60 edges
7. `entry_check()` - 59 edges
8. `resource_loader_ctx` - 54 edges
9. `abyssal_engine_pass_begin()` - 51 edges
10. `abyssal_engine_create()` - 49 edges

## Surprising Connections (you probably didn't know these)
- `command_begin()` --calls--> `command_encoder_count()`  [INFERRED]
  abyssal-engine/engine/src/api/engine.c → engine/src/rendering/cmd/command_encoder.c
- `renderer_thread_main()` --calls--> `abyssal_engine_audio_render()`  [INFERRED]
  engine/tst/064_test_audio_stress.c → abyssal-engine/engine/src/audio/audio_mixer.c
- `test_snapshot_rule()` --calls--> `engine_abi_out_size()`  [INFERRED]
  engine/tst/060_test_abi_sizes.c → abyssal-engine/engine/src/core/engine_abi.h
- `engine_core_init()` --calls--> `renderer_pipeline_size()`  [INFERRED]
  abyssal-engine/engine/src/core/engine_core.c → engine/src/rendering/vulkan/vulkan_renderer.c
- `abyssal_engine_status_string()` --calls--> `abyssalReturnCodeToString()`  [INFERRED]
  abyssal-engine/engine/src/api/engine.c → engine/src/core/return_codes.c

## Import Cycles
- None detected.

## Communities (166 total, 13 thin omitted)

### Community 0 - "062_test_audio.c"
Cohesion: 0.14
Nodes (31): abyssal_engine_audio_play(), abyssal_engine_audio_set_pan(), abyssal_engine_audio_stop(), abyssal_engine_audio_voice_state(), abyssal_engine_audio_render(), audio_bytes(), desc_of(), left_equals() (+23 more)

### Community 1 - "059_test_vulkan_faults.c"
Cohesion: 0.11
Nodes (9): __wrap_vkDestroyDevice(), __wrap_vkDestroyInstance(), __wrap_vkDestroyPipelineCache(), __wrap_vkDestroySurfaceKHR(), __wrap_vkDeviceWaitIdle(), __wrap_vkFreeCommandBuffers(), __wrap_vkFreeDescriptorSets(), __wrap_vkGetInstanceProcAddr() (+1 more)

### Community 2 - "audio_mixer.c"
Cohesion: 0.13
Nodes (41): abyssal_engine_audio_stream, align64(), apply_gain(), audio_mixer_done(), audio_mixer_gains(), audio_mixer_init(), audio_mixer_publish_play(), audio_mixer_publish_stop() (+33 more)

### Community 3 - "013_test_core.c"
Cohesion: 0.20
Nodes (19): engine_timing_init(), engine_update_timing(), distance_to_turn_zero(), frame(), main(), test_angle_interpolation(), test_angle_wrap_short_way(), test_event_is_input() (+11 more)

### Community 4 - "AbyssalReturnCode"
Cohesion: 0.14
Nodes (25): bridge_read(), mesh_finalize(), texture_finalize(), AbyssalReturnCode, loader_data_build(), loader_data_decode(), loader_data_placeholder(), loader_text_build() (+17 more)

### Community 5 - "045_test_transient_ring.c"
Cohesion: 0.26
Nodes (21): transient_ring_alloc(), transient_ring_init(), main(), test_begin_frame(), test_clear_storage(), test_exact_fill(), test_grown(), test_growth_failed() (+13 more)

### Community 6 - "memory_accounting.c"
Cohesion: 0.15
Nodes (39): engine_create_gpu_buffer(), create_image(), commit_bytes(), fits(), memory_accounting_init(), memory_budget_limits(), memory_cancel(), memory_commit() (+31 more)

### Community 7 - "resource_manager"
Cohesion: 0.10
Nodes (50): bytes_for(), engine_assets_reclaim(), cache_dimension_evictable(), cache_lru_add(), cache_over_budget(), resource_cache_bytes(), resource_cache_entry_destroy(), resource_cache_evict() (+42 more)

### Community 8 - "test_binding_slots"
Cohesion: 0.12
Nodes (41): engine_bindings_commit_ring_users(), engine_bindings_materialize_pending(), engine_bindings_teardown(), engine_core_binding_set_status(), engine_core_create_binding_set(), engine_core_destroy_binding_set(), engine_core_update_binding_set(), materialize_set() (+33 more)

### Community 9 - "abyssal_engine_destroy"
Cohesion: 0.10
Nodes (49): abyssal_engine_config_init(), abyssal_engine_create(), abyssal_engine_destroy(), abyssal_engine_frame(), abyssal_engine_frame_acquire(), abyssal_engine_frame_begin(), abyssal_engine_frame_end(), abyssal_engine_frame_extent() (+41 more)

### Community 10 - "engine_audio.c"
Cohesion: 0.11
Nodes (55): abyssal_engine_voice, id, audio_mixer_set_gains(), audio_mixer_set_spatial(), acquire_effect(), align64(), check_play_desc(), close_spatial() (+47 more)

### Community 11 - "048_test_s6_resources.c"
Cohesion: 0.14
Nodes (40): abyssal_engine_create_binding_set(), abyssal_engine_create_sampler(), abyssal_engine_create_texture(), abyssal_engine_destroy_binding_set(), abyssal_engine_destroy_sampler(), abyssal_engine_destroy_texture(), texture_store_backend(), account() (+32 more)

### Community 12 - "engine_bindings.c"
Cohesion: 0.14
Nodes (29): allocate_set(), destroy_pool(), engine_bindings_prepare_ring_users(), free_set(), need_of(), pool_backend(), pool_give(), pool_take() (+21 more)

### Community 14 - "Command & index buffers"
Cohesion: 0.09
Nodes (48): resource_register_builtin_loaders(), resource_image, channels, height, is_placeholder, pixels, size, width (+40 more)

### Community 15 - "resource_loader"
Cohesion: 0.12
Nodes (30): asset_codec_audio(), asset_codec_image(), builtin_loader_at(), resource_loader_font(), resource_loader_data(), resource_loader_text(), resource_loader_audio(), resource_loader_image() (+22 more)

### Community 16 - "abyssal_engine_binding_set_desc"
Cohesion: 0.25
Nodes (8): abyssal_engine_binding_set_desc, debug_name, entries, entry_count, layout, pipeline, set_index, updatable

### Community 17 - "abyssal_engine_config"
Cohesion: 0.06
Nodes (33): abyssal_engine_app, user, abyssal_engine_config, allocator, api_version, app, assets, max_pending_events (+25 more)

### Community 18 - "018_test_resource_manager.c"
Cohesion: 0.21
Nodes (54): engine_assets_load(), public_handle(), resource_unload_unused(), manager_copy_error(), resource_error(), resource_handle, resource_handle_equal(), generation (+46 more)

### Community 19 - "054_test_assets.c"
Cohesion: 0.13
Nodes (37): abyssal_engine_asset_texture(), abyssal_engine_load_asset(), abyssal_engine_release_asset(), account(), add_atex(), allocator_sweep(), asset_stats(), begin_frame() (+29 more)

### Community 20 - "return_codes.h"
Cohesion: 0.09
Nodes (13): abyssal_engine_audio_asset, channels, frames, sample_rate, samples, abyssal_engine_asset_config, cache_max_bytes, source (+5 more)

### Community 21 - "047_test_s6_stores.c"
Cohesion: 0.18
Nodes (18): release_layout(), align_size(), set_layout_cache_acquire(), set_layout_cache_add_ref(), set_layout_cache_backend(), set_layout_cache_destroy(), set_layout_cache_entry_of_link(), set_layout_cache_init() (+10 more)

### Community 22 - "begin_targets"
Cohesion: 0.12
Nodes (36): abyssal_engine_pass_desc, color_count, colors, depth, load_valid(), pass_desc_check(), pass_desc_is_default(), pass_signature_default() (+28 more)

### Community 23 - "abyssal_engine_destroy"
Cohesion: 0.12
Nodes (43): abyssal_engine_status_string(), abyssal_engine_version(), graphics_pipeline_desc_copy_size(), create_headless(), desc_with_shaders(), expect_layout_rejected(), expect_pipeline_accepted(), expect_pipeline_rejected() (+35 more)

### Community 24 - "AbyssalReturnInfo"
Cohesion: 0.18
Nodes (21): renderer_upload_submit(), acquireTimeout(), failAcquiredFrame(), fenceSignalled(), frameWaitTimeout(), mapFenceWaitResult(), rebuildSwapchainOnIdleDevice(), recreateImageAvailableSemaphore() (+13 more)

### Community 25 - "021_test_shader_description.c"
Cohesion: 0.12
Nodes (33): abyssal_engine_shader_desc, code, entry_point, size_bytes, stage, abyssal_engine_shader_stage, ABYSSAL_SHADER_STAGE_COMPUTE, ABYSSAL_SHADER_STAGE_COUNT (+25 more)

### Community 26 - "resource_pool_is_live"
Cohesion: 0.15
Nodes (34): engine_bindings_rewrite_render_targets(), engine_textures_follow_swapchain(), set_layout_cache_for_each(), free_list_append(), grow(), resource_pool_acquire(), resource_pool_defer(), resource_pool_destroy() (+26 more)

### Community 27 - "Mesh & texture decode/destroy"
Cohesion: 0.19
Nodes (26): aligned_head(), audio_decode(), mesh_decode(), texture_decode(), asset_is_ogg(), asset_is_png(), asset_is_raw_texture(), asset_parse_mesh_file() (+18 more)

### Community 28 - "GPU alloc test & tuning"
Cohesion: 0.10
Nodes (18): create_pass(), get_framebuffer(), get_pass(), grow(), has_stencil(), last_use_of(), load_of(), store_of() (+10 more)

### Community 29 - "fake_renderer.c"
Cohesion: 0.07
Nodes (35): clear_byte(), clear_color_target(), fake_binding_set_writes(), fake_gpu_create_surface(), open_target(), public_texture_desc(), renderer_binding_set_allocate(), renderer_binding_set_write() (+27 more)

### Community 30 - "gpu_alloc.c"
Cohesion: 0.15
Nodes (28): align_up(), allocate_dedicated(), allocate_in_type(), bar_allows(), carve(), create_block(), destroy_block(), fit_existing() (+20 more)

### Community 31 - "engine_core.c"
Cohesion: 0.07
Nodes (38): abyssal_engine_host, user, vk_instance_extension_count, vk_instance_extensions, engine_buffers_init(), engine_check_thread(), engine_core_create(), engine_core_destroy() (+30 more)

### Community 32 - "engine_textures.c"
Cohesion: 0.10
Nodes (39): bridge_release(), engine_assets_own_texture(), texture_bytes(), resources_ready(), storage_names_render_target(), write_descriptors(), engine_core_destroy_texture(), engine_memory_free() (+31 more)

### Community 33 - "renderer_device.c"
Cohesion: 0.12
Nodes (28): allocateFrameSlotCommandBuffers(), checkDeviceExtensionSupport(), createCommandPool(), createDeviceSyncObjects(), createLogicalDeviceWithQueues(), createPipelineCache(), createRequiredDeviceQueueCreateInfoArray(), createVkDeviceCreateInfo() (+20 more)

### Community 34 - "Graphics pipeline create/destroy"
Cohesion: 0.17
Nodes (28): abyssal_engine_sampler, id, create_sampler_object(), engine_core_create_sampler(), engine_core_destroy_sampler(), engine_core_sampler_status(), engine_textures_materialize_pending(), engine_textures_teardown() (+20 more)

### Community 35 - "abyssal_engine_graphics_pipeline"
Cohesion: 0.12
Nodes (27): abyssal_engine_graphics_pipeline, id, engine_bindings_acquire_pipeline_layouts(), engine_bindings_release_pipeline_layouts(), destroy_live_pipelines(), engine_core_create_pipeline(), engine_core_destroy_pipeline(), pipeline_backend() (+19 more)

### Community 36 - "vulkan_texture.c"
Cohesion: 0.14
Nodes (14): engine_textures_record_uploads(), texture_level_extent(), vulkan_destroy_device(), image_barrier(), image_barrier_aspect(), layout_scope(), level_extent(), read_level() (+6 more)

### Community 37 - "command_encoder.c"
Cohesion: 0.10
Nodes (27): binding_sets_ok(), clear_buffer_bindings(), command_encoder_bind_binding_set(), command_encoder_bind_index_buffer(), command_encoder_bind_vertex_buffers(), command_encoder_count(), command_encoder_draw(), command_encoder_draw_indexed() (+19 more)

### Community 38 - "trace_text"
Cohesion: 0.18
Nodes (27): run_pipeline_frames(), build_pipeline(), renderer_add_pipeline(), renderer_buffer_copy_offset(), renderer_buffer_mapped(), renderer_buffer_prepare(), renderer_cmd_bind_binding_set(), renderer_cmd_bind_index_buffer() (+19 more)

### Community 39 - "set_layout_key"
Cohesion: 0.08
Nodes (43): abyssal_engine_binding_set_entry, array_element, binding, buffer, offset, range, sampler, texture (+35 more)

### Community 40 - "renderer_commands.c"
Cohesion: 0.12
Nodes (26): engine_buffers_submit_uploads(), engine_buffers_sync_dynamic(), renderer_buffer_bind_memory(), renderer_buffer_mapped(), renderer_buffer_prepare(), renderer_cmd_bind_index_buffer(), renderer_cmd_bind_pipeline(), renderer_cmd_bind_vertex_buffers() (+18 more)

### Community 41 - "pipeline_state_description.c"
Cohesion: 0.26
Nodes (16): blend_attachment_check(), blend_factor_valid(), blend_op_valid(), color_blend_check(), depth_check(), flag_valid(), multisample_check(), pipeline_state_check (+8 more)

### Community 42 - "037_test_gpu_alloc.c"
Cohesion: 0.19
Nodes (26): add_heap(), add_type(), chosen(), fingerprint(), fixture_balanced_free(), fixture_free(), fixture_new(), fnv() (+18 more)

### Community 43 - "engine_memory_carve"
Cohesion: 0.23
Nodes (16): engine_memory_carve(), pending_capacity_of(), align_up(), engine_arena_copy(), engine_arena_init(), engine_arena_push(), engine_arena_string(), engine_arena_used() (+8 more)

### Community 44 - "abyssal_engine_sampler_desc"
Cohesion: 0.06
Nodes (33): abyssal_engine_address_mode, ABYSSAL_ADDRESS_MODE_CLAMP_TO_EDGE, ABYSSAL_ADDRESS_MODE_COUNT, ABYSSAL_ADDRESS_MODE_MIRRORED_REPEAT, ABYSSAL_ADDRESS_MODE_REPEAT, abyssal_engine_filter, ABYSSAL_FILTER_COUNT, ABYSSAL_FILTER_LINEAR (+25 more)

### Community 45 - "renderer_swapchain.c"
Cohesion: 0.13
Nodes (17): accountSwapchainImages(), chooseSwapExtent(), chooseSwapPresentMode(), chooseSwapSurfaceFormat(), createFramebuffers(), createImageViews(), createSwapChain(), createSwapchainSyncObjects() (+9 more)

### Community 46 - "renderer_instance.c"
Cohesion: 0.12
Nodes (25): abyssal_engine_gpu, device_id, name, vendor_id, checkValidationLayerSupport(), createVkApplicationInfo(), createVkDebugReportCallbackCreateInfoEXT(), createVkInstanceCreateInfo() (+17 more)

### Community 47 - "engine_buffers.c"
Cohesion: 0.19
Nodes (24): abyssal_engine_buffer, id, buffer_bytes(), engine_assets_own_buffer(), mark_buffer_owned(), accounting_of(), engine_buffers_materialize_pending(), engine_buffers_teardown() (+16 more)

### Community 48 - "abyssal_engine_vertex_input_desc"
Cohesion: 0.12
Nodes (31): abyssal_engine_vertex_input_desc, attribute_count, attributes, binding_count, bindings, graphics_pipeline_attachments_validate(), graphics_pipeline_color_attachment_count(), graphics_pipeline_desc_validate() (+23 more)

### Community 49 - "024_test_vulkan_vertex_input.c"
Cohesion: 0.11
Nodes (22): vertex_input_limits, max_attribute_offset, max_attributes, max_binding_stride, max_bindings, vulkan_vertex_format(), vulkan_vertex_input, attribute_count (+14 more)

### Community 50 - "abyssal_engine_frame_stats"
Cohesion: 0.08
Nodes (24): abyssal_engine_frame_stats, alpha, command_error, command_error_index, commands, events_dropped, events_received, failed_pipeline (+16 more)

### Community 51 - "vulkan_gpu_memory.c"
Cohesion: 0.09
Nodes (14): gpu_alloc_destroy(), gpu_alloc_init(), backend_allocate(), backend_free(), backend_map(), buffer_of(), image_of(), memory_of() (+6 more)

### Community 52 - "lost_teardown"
Cohesion: 0.12
Nodes (29): count_validation_messages(), create_surface(), fail_now(), frame_faults(), harness_setup(), harness_teardown(), lost_teardown(), main() (+21 more)

### Community 53 - "vulkan_pipeline_state"
Cohesion: 0.12
Nodes (17): blend_attachment_translate(), vulkan_pipeline_color_blend_state(), vulkan_pipeline_state, color_blend_attachment_count, color_blend_attachments, depth_stencil, input_assembly, multisample (+9 more)

### Community 54 - "engine_assets.c"
Cohesion: 0.19
Nodes (22): abyssal_engine_asset, id, assets_of(), bridge_log(), engine_assets_audio(), engine_assets_bytes(), engine_assets_count_failure(), engine_assets_create() (+14 more)

### Community 55 - "043_test_texture_sampler_description.c"
Cohesion: 0.21
Nodes (25): sampler_desc_validate(), caps_make(), main(), rt_ok(), samp_ok(), test_bytes(), test_check_device(), test_depth() (+17 more)

### Community 56 - "abyssal_engine_audio_stats"
Cohesion: 0.15
Nodes (13): abyssal_engine_audio_stats, active_voices, clipped_samples, frames_rendered, max_voices, pending_voices, plays_refused, render_calls (+5 more)

### Community 58 - "retire_queue"
Cohesion: 0.08
Nodes (45): complete_without_work(), frame_serial_begin(), frame_serial_destroy_serial(), frame_serial_device_idle(), frame_serial_end(), frame_serial_fences(), frame_serial_init(), frame_serial_submitted() (+37 more)

### Community 59 - "buffer_store.c"
Cohesion: 0.13
Nodes (26): engine_buffers_record_uploads(), queue_upload(), record_chain(), release_upload(), align_size(), buffer_store_add(), buffer_store_alloc_shadow(), buffer_store_backend() (+18 more)

### Community 60 - "abyssal_engine_memory_stats"
Cohesion: 0.06
Nodes (31): abyssal_engine_memory_stats, category, descriptor_pools, descriptor_sets, device_memory_allocation_limit, device_memory_allocations, last_overrun_infra, live (+23 more)

### Community 61 - "string"
Cohesion: 0.08
Nodes (9): vkr_takeFault(), main(), script_build(), script_faults(), test_modes_equivalent(), old_intact(), test_abi_old_layouts(), mem_read() (+1 more)

### Community 62 - "abyssal_engine"
Cohesion: 0.10
Nodes (65): abyssal_engine_add_memory_reclaimer(), abyssal_engine_asset_audio(), abyssal_engine_asset_bytes(), abyssal_engine_asset_mesh(), abyssal_engine_audio_device_resume(), abyssal_engine_audio_device_suspend(), abyssal_engine_audio_get_device_info(), abyssal_engine_audio_get_preset() (+57 more)

### Community 63 - "abyssal_engine_format"
Cohesion: 0.08
Nodes (27): abyssal_engine_format, ABYSSAL_FORMAT_BGRA8_SRGB, ABYSSAL_FORMAT_BGRA8_UNORM, ABYSSAL_FORMAT_COUNT, ABYSSAL_FORMAT_D16_UNORM, ABYSSAL_FORMAT_D24_UNORM_S8_UINT, ABYSSAL_FORMAT_D32_FLOAT, ABYSSAL_FORMAT_R32_FLOAT (+19 more)

### Community 64 - "abyssal_engine_event_type"
Cohesion: 0.12
Nodes (17): abyssal_engine_event_type, ABYSSAL_EV_GAMEPAD_AXIS, ABYSSAL_EV_GAMEPAD_BUTTON_DOWN, ABYSSAL_EV_GAMEPAD_BUTTON_UP, ABYSSAL_EV_GAMEPAD_CONNECTED, ABYSSAL_EV_GAMEPAD_DISCONNECTED, ABYSSAL_EV_KEY_DOWN, ABYSSAL_EV_KEY_UP (+9 more)

### Community 65 - "063_test_audio_device.c"
Cohesion: 0.28
Nodes (3): deadline(), main(), test_drain()

### Community 66 - "abyssal_engine_texture_desc"
Cohesion: 0.15
Nodes (19): abyssal_engine_texture_desc, debug_name, format, generate_mips, height, initial_data, mip_levels, size_mode (+11 more)

### Community 67 - "abyssal_engine_frame_info"
Cohesion: 0.13
Nodes (15): abyssal_engine_frame_info, alpha, events_dropped, events_received, first_step_index, frame_dt_ns, frame_index, input_count (+7 more)

### Community 68 - "abyssal_engine_vertex_format"
Cohesion: 0.10
Nodes (20): abyssal_engine_vertex_attribute_desc, binding, format, location, offset, abyssal_engine_vertex_format, ABYSSAL_VERTEX_FORMAT_COUNT, ABYSSAL_VERTEX_FORMAT_FLOAT32 (+12 more)

### Community 69 - "engine_core_release"
Cohesion: 0.26
Nodes (15): vkr_destroyDeviceLevelObjects(), vkr_settleLostDevice(), vkr_waitDeviceIdle(), vkr_destroySurfaceObject(), renderer_create_resources(), renderer_destroy_resources(), renderer_fail_resources(), renderer_has_surface() (+7 more)

### Community 70 - "transient_ring.c"
Cohesion: 0.21
Nodes (19): add_saturated(), align_up(), note_refusal(), power_of_two_at_least(), transient_ring_begin_frame(), transient_ring_clear_storage(), transient_ring_growth_failed(), transient_ring_plan_growth() (+11 more)

### Community 71 - "resource_stats"
Cohesion: 0.10
Nodes (20): resource_stats, cpu_bytes, degraded, failed, gpu_bytes, loaded, loading, loads_completed (+12 more)

### Community 72 - "abyssal_engine_destroy_graphics_pipeline"
Cohesion: 0.37
Nodes (14): abyssal_engine_destroy_graphics_pipeline(), main(), released(), test_device_waits(), test_failed_submit(), test_in_flight(), test_inside_pass(), test_minimized() (+6 more)

### Community 73 - "004_test_cario_freetype.cpp"
Cohesion: 0.10
Nodes (8): "000.000: All test cases reside in other .cpp files (empty)", "001.000: Factorials of 1 and higher are computed (pass)", Factorial(), "003.001: Read PNG file (pass)", "004.001: String array are computed (pass)", "004.002: Harfbuzz test", "004.003: Harfbuzz resize", "005.001: Read PNG file (pass)"

### Community 74 - "vulkan_pipeline_layout.c"
Cohesion: 0.11
Nodes (21): abyssal_engine_descriptor_set_layout_desc, binding_count, bindings, abyssal_engine_pipeline_layout_desc, push_constant_range_count, push_constant_ranges, set_layout_count, set_layouts (+13 more)

### Community 75 - "asset_registry.c"
Cohesion: 0.10
Nodes (64): declare_path(), file_system, user, resource_manager_registry(), asset_id_from_path(), asset_info, dep_count, deps (+56 more)

### Community 76 - "run_gate.sh"
Cohesion: 0.16
Nodes (26): ctest_071(), check_gate_rules.sh script, steam(), stripped(), verdict(), capture(), ctest_log(), check_validation_filter.sh script (+18 more)

### Community 77 - "engine_memory_alloc"
Cohesion: 0.32
Nodes (7): bridge_alloc(), allocate_reserved(), engine_memory_account_infra(), engine_memory_alloc(), engine_memory_alloc_infra(), engine_memory_free_infra(), engine_memory_unaccount_infra()

### Community 78 - "transient_ring"
Cohesion: 0.11
Nodes (19): transient_ring, alignment, frame_refused, frame_wanted_extra, grow_count, transient_ring_grown(), growth_enabled, high_water (+11 more)

### Community 79 - "renderer_pipelines.c"
Cohesion: 0.29
Nodes (12): buildPipeline(), linkPipeline(), renderer_add_pipeline(), renderer_pipeline_is_built(), renderer_pipeline_status(), renderer_release_pipeline(), renderer_take_pipeline_failure(), renderer_unregister_pipeline() (+4 more)

### Community 80 - "engine_memory_free"
Cohesion: 0.10
Nodes (26): arena_alloc(), arena_release(), audio_device_close(), audio_device_driver(), audio_device_events(), audio_device_name(), audio_device_open(), audio_device_start() (+18 more)

### Community 81 - "022_test_pipeline_layout_description.c"
Cohesion: 0.16
Nodes (31): binding_check(), descriptor_groups_within(), pipeline_layout_check, pipeline_layout_check_limits(), pipeline_layout_desc_check(), pipeline_layout_limits, max_per_layout_descriptors, max_per_stage_descriptors (+23 more)

### Community 82 - "070_test_steam_alloc.c"
Cohesion: 0.06
Nodes (60): epoch_newer(), epoch_of(), gcd_size(), header_bytes(), ledger_charge(), ledger_uncharge(), peak_update(), spill() (+52 more)

### Community 83 - "resource_placeholder_table"
Cohesion: 0.21
Nodes (13): resource_placeholder, cpu_bytes, gpu_bytes, payload, resource_placeholder_table, count, items, type (+5 more)

### Community 84 - "031_test_vulkan_version.c"
Cohesion: 0.22
Nodes (14): major_minor(), vulkan_extensions_missing(), vulkan_version_effective(), vulkan_version_instance_request(), vulkan_version_supported(), decide(), extension(), main() (+6 more)

### Community 85 - "gpu_selection.c"
Cohesion: 0.26
Nodes (9): GpuDescription, GpuSelection, gpuSelectionFind(), gpuSelectionInstanceOf(), gpuSelectionIsRequested(), gpuSelectionParseId(), parseHexField(), main() (+1 more)

### Community 86 - "abyssal_engine_descriptor_type"
Cohesion: 0.14
Nodes (14): abyssal_engine_descriptor_binding, binding, count, stage_flags, type, abyssal_engine_descriptor_type, ABYSSAL_DESCRIPTOR_COMBINED_IMAGE_SAMPLER, ABYSSAL_DESCRIPTOR_SAMPLED_IMAGE (+6 more)

### Community 87 - "renderer_frame_acquire"
Cohesion: 0.24
Nodes (10): build_swapchain(), drop_swapchain_bytes(), renderer_destroy_resources(), renderer_frame_acquire(), renderer_frame_end(), renderer_pass_end(), renderer_resize(), renderer_shutdown() (+2 more)

### Community 88 - "abyssal_engine_event"
Cohesion: 0.10
Nodes (32): abyssal_engine_step_info, index, input_count, inputs, step_ns, abyssal_engine_event, data, device (+24 more)

### Community 89 - "abyssal_engine_index_type"
Cohesion: 0.18
Nodes (11): abyssal_engine_mesh_asset, index_buffer, index_count, index_type, vertex_buffer, vertex_count, vertex_stride, abyssal_engine_index_type (+3 more)

### Community 90 - "abyssal_engine_graphics_pipeline_desc"
Cohesion: 0.13
Nodes (10): limits_check(), pipeline_object_create(), vulkan_graphics_pipeline, vulkan_graphics_pipeline_create(), vulkan_graphics_pipeline_destroy(), layout, pipeline, vulkan_pipeline_layout_limits() (+2 more)

### Community 91 - "abyssal_engine_memory_category_stats"
Cohesion: 0.18
Nodes (11): abyssal_engine_memory_category_stats, allocations, budget, current, failures, infra_current, infra_peak, overrun_episodes (+3 more)

### Community 93 - "pipeline_types.h"
Cohesion: 0.04
Nodes (49): abyssal_engine_color_format, abyssal_engine_cull_mode, ABYSSAL_CULL_MODE_BACK, ABYSSAL_CULL_MODE_COUNT, ABYSSAL_CULL_MODE_FRONT, ABYSSAL_CULL_MODE_FRONT_AND_BACK, ABYSSAL_CULL_MODE_NONE, abyssal_engine_front_face (+41 more)

### Community 94 - "vulkan_buffer.c"
Cohesion: 0.27
Nodes (5): usage_flags(), vulkan_buffer_bind(), vulkan_buffer_mapped(), vulkan_buffer_prepare(), vulkan_buffer_release()

### Community 95 - "abyssal_engine_audio_open"
Cohesion: 0.10
Nodes (46): abyssal_engine_audio_close(), abyssal_engine_audio_get_capabilities(), abyssal_engine_audio_get_quality(), abyssal_engine_audio_get_settings(), abyssal_engine_audio_open(), abyssal_engine_audio_pose_init(), abyssal_engine_audio_set_listener(), abyssal_engine_audio_set_quality() (+38 more)

### Community 96 - "039_test_memory_budget.c"
Cohesion: 0.05
Nodes (109): abyssal_engine_buffer_status(), abyssal_engine_cmd_bind_vertex_buffers(), abyssal_engine_create_buffer(), abyssal_engine_destroy_buffer(), abyssal_engine_set_memory_budget(), abyssal_engine_buffer_desc, debug_name, initial_data (+101 more)

### Community 97 - "abyssal_engine_mesh_file_header"
Cohesion: 0.25
Nodes (8): abyssal_engine_mesh_file_header, index_count, index_type, magic, reserved, version, vertex_count, vertex_stride

### Community 98 - "016_test_frame_alloc.c"
Cohesion: 0.25
Nodes (3): fa_read(), main(), test_counter_sanity()

### Community 100 - "sim_find"
Cohesion: 0.25
Nodes (4): sim_allocate(), sim_find(), sim_free(), sim_map()

### Community 101 - "abyssal_engine_audio_device_info"
Cohesion: 0.25
Nodes (8): abyssal_engine_audio_device_info, backend, backend_mask, driver, events, has_device, name, sample_rate

### Community 102 - "abyssal_engine_play_desc"
Cohesion: 0.15
Nodes (12): abyssal_engine_audio_desc, max_voices, reserved, sample_rate, abyssal_engine_play_desc, loop, pan, paused (+4 more)

### Community 103 - "051_test_s7_passes.c"
Cohesion: 0.13
Nodes (41): abyssal_engine_texture, id, abyssal_engine_texture_size_mode, ABYSSAL_TEXTURE_SIZE_COUNT, ABYSSAL_TEXTURE_SIZE_FIXED, ABYSSAL_TEXTURE_SIZE_SWAPCHAIN, account(), backend_of() (+33 more)

### Community 104 - "abyssal_engine_memory_physical_stats"
Cohesion: 0.29
Nodes (7): abyssal_engine_memory_physical_stats, block_count, committed, committed_peak, dedicated_count, used, used_peak

### Community 105 - "abyssal_engine_texture_region"
Cohesion: 0.24
Nodes (10): abyssal_engine_texture_region, height, mip_level, width, x, y, texture_region_resolve(), reg() (+2 more)

### Community 106 - "abyssal_engine_memory_infra"
Cohesion: 0.33
Nodes (6): abyssal_engine_memory_infra, ABYSSAL_MEMORY_INFRA_CORE_STATE, ABYSSAL_MEMORY_INFRA_FRAME_CONTEXT, ABYSSAL_MEMORY_INFRA_NONE, ABYSSAL_MEMORY_INFRA_SWAPCHAIN, ABYSSAL_MEMORY_INFRA_SWAPCHAIN_PASS

### Community 107 - "spirv_module.h"
Cohesion: 0.60
Nodes (4): spirv_module_check(), spirv_module_copy(), spirv_module_order, spirv_swap32()

### Community 108 - "033_test_frame_state_machine.c"
Cohesion: 0.10
Nodes (31): abyssal_engine_cmd_bind_index_buffer(), abyssal_engine_cmd_bind_pipeline(), abyssal_engine_cmd_draw(), abyssal_engine_cmd_draw_indexed(), abyssal_engine_cmd_push_constants(), abyssal_engine_cmd_set_scissor(), abyssal_engine_cmd_set_viewport(), abyssal_engine_cmd_transient_uniform() (+23 more)

### Community 109 - "abyssal_engine_voice_state"
Cohesion: 0.50
Nodes (4): abyssal_engine_voice_state, ABYSSAL_VOICE_PAUSED, ABYSSAL_VOICE_PLAYING, ABYSSAL_VOICE_STOPPED

### Community 110 - "020_test_posix_file_system.c"
Cohesion: 0.08
Nodes (37): posix_file_system, posix_file_system_init(), outstanding, root, posix_file_system_vtable(), posix_fs_join(), posix_fs_list(), posix_fs_path_safe() (+29 more)

### Community 111 - "resource_test_helpers.h"
Cohesion: 0.07
Nodes (29): file_system_visit_fn, resource_manager_config, allocator, cache_max_cpu_bytes, cache_max_gpu_bytes, cache_ttl_ns, dependency_failure_fails_parent, fs (+21 more)

### Community 112 - "check_helper_copy.sh"
Cohesion: 1.00
Nodes (3): bytes(), check_copy(), check_helper_copy.sh script

### Community 113 - "check_plan"
Cohesion: 0.67
Nodes (3): check_plan(), expected_pow2(), expected_target()

### Community 114 - "abyssal_engine_audio_settings"
Cohesion: 0.14
Nodes (29): abyssal_engine_audio_settings, features, max_simulated_sources, reflection_bounces, reflection_mode, reflection_rays, reserved, reverb_mode (+21 more)

### Community 115 - "resource_loader.h"
Cohesion: 0.09
Nodes (21): resource_data, bytes, size, resource_font, bytes, family_name, is_placeholder, is_scalable (+13 more)

### Community 116 - "check_frame_alloc.sh"
Cohesion: 0.52
Nodes (6): alloc_pairs(), check_audio_callback(), check_body(), check_hook_free(), code_lines(), check_frame_alloc.sh script

### Community 118 - "abyssal_engine_blend_factor"
Cohesion: 0.07
Nodes (29): abyssal_engine_blend_factor, ABYSSAL_BLEND_FACTOR_COUNT, ABYSSAL_BLEND_FACTOR_DST_ALPHA, ABYSSAL_BLEND_FACTOR_DST_COLOR, ABYSSAL_BLEND_FACTOR_ONE, ABYSSAL_BLEND_FACTOR_ONE_MINUS_DST_ALPHA, ABYSSAL_BLEND_FACTOR_ONE_MINUS_DST_COLOR, ABYSSAL_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA (+21 more)

### Community 119 - "abyssal_engine_pass_begin"
Cohesion: 0.26
Nodes (23): abyssal_engine_binding_set_status(), abyssal_engine_cmd_bind_binding_set(), abyssal_engine_cmd_transient_alloc(), abyssal_engine_pass_begin(), abyssal_engine_pass_end(), abyssal_engine_binding_set, id, bind_frame() (+15 more)

### Community 121 - "abyssal_engine_color_target"
Cohesion: 0.08
Nodes (21): abyssal_engine_color_target, clear, load, store, texture, abyssal_engine_depth_target, clear_depth, clear_stencil (+13 more)

### Community 122 - "engine_memory_free"
Cohesion: 0.24
Nodes (8): account_is(), accounting_is_zero(), bytes_are(), default_block_round_trip(), main(), test_alloc_free_counted(), test_default_allocator(), test_memory_init()

### Community 123 - "071_test_steam_audio.c"
Cohesion: 0.13
Nodes (12): count_log(), file_read(), stub_context_create(), stub_context_release(), stub_effect_create_ok(), stub_effect_release(), stub_hrtf_create_fail(), stub_hrtf_create_fail_in_flight() (+4 more)

### Community 125 - "engine_textures.c"
Cohesion: 0.16
Nodes (18): accounting_of(), engine_core_create_texture(), engine_core_update_texture(), engine_textures_pending_uploads(), note_device_failure(), public_desc_of(), queue_copy(), queue_cpu_copy() (+10 more)

### Community 126 - "engine_transient.c"
Cohesion: 0.25
Nodes (13): accounting_of(), backend_of(), create_buffer(), engine_core_reserve_transient(), engine_transient_frame_begin(), engine_transient_grow(), engine_transient_materialize(), engine_transient_teardown() (+5 more)

### Community 127 - "057_test_submit_serials.c"
Cohesion: 0.33
Nodes (17): submit_serials_device_idle(), submit_serials_image_wait(), submit_serials_init(), submit_serials_is_complete(), submit_serials_pending(), submit_serials_slot_signalled(), submit_serials_submit(), main() (+9 more)

### Community 128 - "015_test_headless.c"
Cohesion: 0.29
Nodes (19): create_headless(), destroy_headless(), headless_config(), headless_host(), hl_app_init(), key_event(), main(), run_frame() (+11 more)

### Community 129 - "resource_loader_ctx"
Cohesion: 0.14
Nodes (22): audio_destroy(), mesh_destroy(), mesh_destroy_cpu(), texture_destroy(), texture_destroy_cpu(), loader_font_destroy(), loader_data_destroy(), loader_text_destroy() (+14 more)

### Community 130 - "engine_memory_try_reclaim"
Cohesion: 0.22
Nodes (19): abyssal_engine_memory_reclaimer, accounting_const(), accounting_of(), call_reclaimers(), engine_memory_add_reclaimer(), engine_memory_apply_config(), engine_memory_check_config(), engine_memory_check_teardown() (+11 more)

### Community 131 - "vulkan_binding.c"
Cohesion: 0.17
Nodes (15): engine_bindings_init(), renderer_binding_set_allocate(), renderer_binding_set_size(), renderer_binding_set_write(), renderer_cmd_bind_binding_set(), renderer_descriptor_pool_create(), renderer_descriptor_pool_size(), renderer_get_device_caps() (+7 more)

### Community 132 - "AbyssalThreadsDatas"
Cohesion: 0.17
Nodes (17): AbyssalReturnInfo, AbyssalThreadsDatas, threadsManager, AbyssalThreadsManager, clean, initialize, run, shutdown (+9 more)

### Community 133 - "run_steam_audio_sdk.py"
Cohesion: 0.25
Nodes (11): audit(), capture(), exercise(), fields(), line(), main(), adb(), run() (+3 more)

### Community 134 - "audio_spatial_render.c"
Cohesion: 0.17
Nodes (11): acc_sample(), audio_spatial_render(), audio_spatial_render_begin(), audio_spatial_render_end(), audio_spatial_word(), component(), lerp16(), q15_of() (+3 more)

### Community 135 - "audio_spatial.c"
Cohesion: 0.27
Nodes (15): audio_spatial_distance_atten(), audio_spatial_gains(), audio_spatial_pan(), audio_spatial_pose_init(), audio_spatial_pose_valid(), cross3(), dot3(), finite3() (+7 more)

### Community 136 - "loader_image.c"
Cohesion: 0.23
Nodes (10): loader_image_alloc(), loader_image_decode(), loader_image_max_bytes(), loader_image_max_dimension(), loader_image_placeholder(), png_decode_run(), png_decode_set_transforms(), png_memory_error() (+2 more)

### Community 137 - "asset_mesh_file"
Cohesion: 0.22
Nodes (9): asset_mesh_file, index_bytes, index_count, index_type, indices, vertex_bytes, vertex_count, vertex_stride (+1 more)

### Community 138 - "abyssal_engine_frame_skip"
Cohesion: 0.25
Nodes (8): abyssal_engine_frame_skip, ABYSSAL_FRAME_RENDERED, ABYSSAL_FRAME_SKIP_ERROR, ABYSSAL_FRAME_SKIP_HEADLESS, ABYSSAL_FRAME_SKIP_MINIMIZED, ABYSSAL_FRAME_SKIP_NO_SURFACE, ABYSSAL_FRAME_SKIP_NOT_ACQUIRED, ABYSSAL_FRAME_SKIP_SWAPCHAIN_RECREATED

### Community 139 - "frame_test_event"
Cohesion: 0.22
Nodes (15): abyssal_engine_get_memory_stats(), abyssal_engine_transient_growth, ABYSSAL_TRANSIENT_GROWTH_AUTO, ABYSSAL_TRANSIENT_GROWTH_COUNT, ABYSSAL_TRANSIENT_GROWTH_NONE, live_binding_set_stat(), staging_refusals(), test_transient_ring() (+7 more)

### Community 140 - "014_test_determinism.c"
Cohesion: 0.36
Nodes (11): build_log(), det_hash(), det_open(), main(), random_event(), rng_next(), rng_u32(), rng_unit() (+3 more)

### Community 141 - "resource_audio_pcm"
Cohesion: 0.29
Nodes (7): resource_audio_pcm, channels, frames, is_placeholder, sample_rate, samples, size

### Community 142 - "loader_audio.c"
Cohesion: 0.21
Nodes (7): loader_audio_decode(), loader_audio_host_big_endian(), loader_audio_max_bytes(), loader_audio_reserve_cap(), ogg_decode_stream(), ogg_memory_seek(), ogg_pcm_reserve()

### Community 143 - "abyssal_engine_compare_op"
Cohesion: 0.14
Nodes (14): abyssal_engine_compare_op, ABYSSAL_COMPARE_OP_ALWAYS, ABYSSAL_COMPARE_OP_COUNT, ABYSSAL_COMPARE_OP_EQUAL, ABYSSAL_COMPARE_OP_GREATER, ABYSSAL_COMPARE_OP_GREATER_OR_EQUAL, ABYSSAL_COMPARE_OP_LESS, ABYSSAL_COMPARE_OP_LESS_OR_EQUAL (+6 more)

### Community 144 - "transient_ring_growth"
Cohesion: 0.50
Nodes (4): transient_ring_growth, TRANSIENT_RING_GROWTH_CEILING, TRANSIENT_RING_GROWTH_NONE, TRANSIENT_RING_GROWTH_OK

### Community 146 - "check_audio_render.sh"
Cohesion: 0.62
Nodes (6): check(), check_closure(), expect_fail(), expect_ok(), require_defined(), check_audio_render.sh script

### Community 147 - "loader_font.c"
Cohesion: 0.29
Nodes (9): font_be32(), font_copy_name(), font_read_face(), font_sfnt_tables_inside(), font_structure_ok(), font_validate(), loader_font_build(), loader_font_decode() (+1 more)

### Community 148 - "audio_steam_none.c"
Cohesion: 0.26
Nodes (5): audio_steam_arena_bytes(), audio_steam_close(), audio_steam_open(), audio_steam_probe(), audio_steam_unload()

### Community 149 - "audio_steam.c"
Cohesion: 0.27
Nodes (6): audio_steam_probe(), audio_steam_unload(), library_close(), library_open(), library_symbol(), resolve()

### Community 150 - "retire_link"
Cohesion: 0.22
Nodes (11): retire_upload(), buffer_store_upload_of_link(), retire_link, bytes, category, kind, next, queued (+3 more)

### Community 151 - "frame_test_pipeline_init"
Cohesion: 0.22
Nodes (5): s6_resources_create(), s7_resources_create(), s6_pipeline_init(), two_set_pipeline_init(), frame_test_pipeline_init()

### Community 152 - "abyssal_engine_asset_stats"
Cohesion: 0.20
Nodes (10): abyssal_engine_asset_stats, budget_evictions, cache_max_bytes, cached, cached_bytes, evictions, failures, loads (+2 more)

### Community 153 - "abyssal_engine_asset_type"
Cohesion: 0.22
Nodes (9): abyssal_engine_asset_type, ABYSSAL_ASSET_AUDIO, ABYSSAL_ASSET_DATA, ABYSSAL_ASSET_MESH, ABYSSAL_ASSET_NONE, ABYSSAL_ASSET_SHADER, ABYSSAL_ASSET_TEXTURE, ABYSSAL_ASSET_TYPE_COUNT (+1 more)

### Community 154 - "texture_device_caps"
Cohesion: 0.22
Nodes (6): texture_device_caps, format_features, max_dimension_2d, feature_bits(), vulkan_texture_device_caps(), vulkan_texture_format()

### Community 155 - "abyssal_engine_texture_file_header"
Cohesion: 0.25
Nodes (8): abyssal_engine_texture_file_header, format, height, magic, mip_levels, reserved, version, width

### Community 156 - "abyssal_engine_audio_capabilities"
Cohesion: 0.29
Nodes (7): abyssal_engine_audio_capabilities, features_available, max_simulated_sources_limit, reasons, reserved, size, steam_audio_version

### Community 157 - "abyssal_engine_resource_kind"
Cohesion: 0.29
Nodes (7): abyssal_engine_resource_kind, ABYSSAL_RESOURCE_BINDING_SET, ABYSSAL_RESOURCE_BUFFER, ABYSSAL_RESOURCE_GRAPHICS_PIPELINE, ABYSSAL_RESOURCE_KIND_COUNT, ABYSSAL_RESOURCE_SAMPLER, ABYSSAL_RESOURCE_TEXTURE

### Community 158 - "abyssal_engine_graphics_pipeline_desc"
Cohesion: 0.29
Nodes (7): abyssal_engine_graphics_pipeline_desc, attachments, layout, shader_count, shaders, state, vertex_input

### Community 160 - "asset_codecs_none.c"
Cohesion: 0.47
Nodes (5): asset_codec_audio(), asset_codec_image(), codec_none(), codec_none_decode(), codec_none_destroy()

### Community 161 - "abyssal_engine_log_level"
Cohesion: 0.67
Nodes (4): abyssal_engine_log_level, count_log(), world_log(), fake_gpu_log()

## Knowledge Gaps
- **716 isolated node(s):** `id`, `sample_rate`, `max_voices`, `reserved`, `volume` (+711 more)
  These have ≤1 connection - possible missing edges. (Counts symbols only; 1217 node(s) total have ≤1 connection when file, concept and rationale nodes are included.)
- **13 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `abyssal_engine` connect `abyssal_engine` to `062_test_audio.c`, `015_test_headless.c`, `engine_memory_try_reclaim`, `vulkan_binding.c`, `memory_accounting.c`, `resource_manager`, `test_binding_slots`, `abyssal_engine_destroy`, `engine_audio.c`, `048_test_s6_resources.c`, `frame_test_event`, `engine_bindings.c`, `018_test_resource_manager.c`, `054_test_assets.c`, `return_codes.h`, `047_test_s6_stores.c`, `abyssal_engine_destroy`, `frame_test_pipeline_init`, `resource_pool_is_live`, `engine_core.c`, `engine_textures.c`, `Graphics pipeline create/destroy`, `abyssal_engine_graphics_pipeline`, `vulkan_texture.c`, `command_encoder.c`, `set_layout_key`, `renderer_commands.c`, `engine_memory_carve`, `engine_buffers.c`, `abyssal_engine_frame_stats`, `engine_assets.c`, `buffer_store.c`, `abyssal_engine_destroy_graphics_pipeline`, `engine_memory_free`, `abyssal_engine_event`, `abyssal_engine_audio_open`, `039_test_memory_budget.c`, `033_test_frame_state_machine.c`, `abyssal_engine_pass_begin`, `engine_textures.c`, `engine_transient.c`?**
  _High betweenness centrality (0.078) - this node is a cross-community bridge._
- **What connects `id`, `sample_rate`, `max_voices` to the rest of the system?**
  _716 weakly-connected nodes found - possible missing edges._
- **Should `062_test_audio.c` be split into smaller, more focused modules?**
  _Cohesion score 0.13636363636363635 - nodes in this community are weakly interconnected._
- **Why does `abyssal_engine_status` connect `abyssal_engine` to `062_test_audio.c`, `015_test_headless.c`, `engine_memory_try_reclaim`, `memory_accounting.c`, `test_binding_slots`, `abyssal_engine_destroy`, `engine_audio.c`, `048_test_s6_resources.c`, `frame_test_event`, `engine_bindings.c`, `018_test_resource_manager.c`, `054_test_assets.c`, `return_codes.h`, `047_test_s6_stores.c`, `begin_targets`, `abyssal_engine_destroy`, `021_test_shader_description.c`, `resource_pool_is_live`, `Mesh & texture decode/destroy`, `fake_renderer.c`, `engine_core.c`, `engine_textures.c`, `Graphics pipeline create/destroy`, `abyssal_engine_graphics_pipeline`, `command_encoder.c`, `set_layout_key`, `pipeline_state_description.c`, `abyssal_engine_sampler_desc`, `engine_buffers.c`, `abyssal_engine_vertex_input_desc`, `abyssal_engine_frame_stats`, `lost_teardown`, `engine_assets.c`, `043_test_texture_sampler_description.c`, `buffer_store.c`, `string`, `abyssal_engine_texture_desc`, `abyssal_engine_frame_info`, `abyssal_engine_destroy_graphics_pipeline`, `asset_registry.c`, `engine_memory_free`, `abyssal_engine_audio_open`, `039_test_memory_budget.c`, `016_test_frame_alloc.c`, `051_test_s7_passes.c`, `abyssal_engine_texture_region`, `033_test_frame_state_machine.c`, `abyssal_engine_pass_begin`, `engine_textures.c`, `engine_transient.c`?**
  _High betweenness centrality (0.077) - this node is a cross-community bridge._
- **Should `059_test_vulkan_faults.c` be split into smaller, more focused modules?**
  _Cohesion score 0.10822510822510822 - nodes in this community are weakly interconnected._
- **Why does `abyssal_engine_memory_stats` connect `abyssal_engine_memory_stats` to `039_test_memory_budget.c`, `engine_memory_try_reclaim`, `abyssal_engine_memory_physical_stats`, `abyssal_engine_memory_infra`, `frame_test_event`, `return_codes.h`, `abyssal_engine_memory_category_stats`, `abyssal_engine_audio_open`?**
  _High betweenness centrality (0.029) - this node is a cross-community bridge._
- **Should `audio_mixer.c` be split into smaller, more focused modules?**
  _Cohesion score 0.12858464384828863 - nodes in this community are weakly interconnected._