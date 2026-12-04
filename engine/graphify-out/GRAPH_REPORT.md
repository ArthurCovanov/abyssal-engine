# Graph Report - engine  (2026-12-04)

## Corpus Check
- 252 files · ~353,800 words
- Verdict: corpus is large enough that graph structure adds value.
- Unclassified: 7 file(s) not represented in the graph (top: (none) 3, .ini 1, .bat 1)

## Summary
- 3908 nodes · 13715 edges · 128 communities (122 shown, 6 thin omitted)
- Extraction: 74% EXTRACTED · 26% INFERRED · 0% AMBIGUOUS · INFERRED: 3599 edges (avg confidence: 0.85)
- Token cost: 0 input · 0 output

## Graph Freshness
- Built from commit: `27991610`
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
- 033_test_frame_state_machine.c
- engine_audio.c
- 048_test_s6_resources.c
- engine_bindings.c
- stdint
- Command & index buffers
- resource_loader
- abyssal_engine_binding_set_entry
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
- abyssal_engine
- engine_textures.c
- renderer_device.c
- Graphics pipeline create/destroy
- abyssal_engine_graphics_pipeline
- vulkan_texture.c
- command_encoder.c
- trace_text
- 044_test_binding_set_description.c
- renderer_commands.c
- pipeline_state_description.c
- 037_test_gpu_alloc.c
- graphics_pipeline_desc_validate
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
- texture_store_find
- retire_queue
- buffer_store.c
- abyssal_engine_memory_stats
- string
- abyssal_engine_status
- abyssal_engine_format
- abyssal_engine_event_type
- 066_test_audio_device_faults.c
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
- abyssal_engine_buffer
- resource_placeholder_table
- 031_test_vulkan_version.c
- gpu_selection.c
- abyssal_engine_descriptor_type
- run_frame
- abyssal_engine_step_info
- abyssal_engine_index_type
- abyssal_engine_graphics_pipeline_desc
- abyssal_engine_memory_category_stats
- test_failure_injection
- pipeline_types.h
- vulkan_buffer.c
- abyssal_engine_audio_render
- 039_test_memory_budget.c
- assets.h
- 016_test_frame_alloc.c
- sim_find
- abyssal_engine_audio_device_info
- abyssal_engine_play_desc
- 034_test_frame_modes.c
- abyssal_engine_memory_physical_stats
- abyssal_engine_texture_region
- abyssal_engine_memory_infra
- spirv_module.h
- resource_shader
- abyssal_engine_voice_state
- 020_test_posix_file_system.c
- abyssal_engine_host
- check_helper_copy.sh
- check_plan
- resource_font
- check_frame_alloc.sh
- build_win.sh
- launch.sh
- engine_memory_free
- check_glfw_free.sh
- engine_transient.c
- 057_test_submit_serials.c
- AbyssalThreadsDatas
- asset_mesh_file
- abyssal_engine_frame_skip
- resource_audio_pcm
- transient_ring_growth
- check_audio_render.sh

## God Nodes (most connected - your core abstractions)
1. `abyssal_engine` - 287 edges
2. `abyssal_engine_status` - 251 edges
3. `AbyssalReturnCode` - 83 edges
4. `resource_manager` - 67 edges
5. `AbyssalReturnInfo` - 65 edges
6. `abyssal_engine_destroy()` - 56 edges
7. `resource_loader_ctx` - 54 edges
8. `entry_check()` - 50 edges
9. `abyssal_engine_pass_begin()` - 47 edges
10. `abyssal_engine_frame_end()` - 46 edges

## Surprising Connections (you probably didn't know these)
- `command_begin()` --calls--> `command_encoder_count()`  [INFERRED]
  engine/src/api/engine.c → engine/src/rendering/cmd/command_encoder.c
- `renderer_thread_main()` --calls--> `abyssal_engine_audio_render()`  [INFERRED]
  engine/tst/064_test_audio_stress.c → engine/src/audio/audio_mixer.c
- `test_snapshot_rule()` --calls--> `engine_abi_out_size()`  [INFERRED]
  engine/tst/060_test_abi_sizes.c → engine/src/core/engine_abi.h
- `engine_core_update_buffer()` --calls--> `buffer_range_valid()`  [INFERRED]
  engine/src/core/engine_buffers.c → engine/src/rendering/description/buffer_description.c
- `renderer_buffer_mapped()` --calls--> `vulkan_buffer_mapped()`  [INFERRED]
  engine/src/rendering/vulkan/renderer/renderer_commands.c → engine/src/rendering/vulkan/vulkan_buffer.c

## Import Cycles
- None detected.

## Communities (128 total, 6 thin omitted)

### Community 0 - "062_test_audio.c"
Cohesion: 0.14
Nodes (39): abyssal_engine_audio_open(), abyssal_engine_audio_pause(), abyssal_engine_audio_play(), abyssal_engine_audio_resume(), abyssal_engine_audio_set_master_volume(), abyssal_engine_audio_set_pan(), abyssal_engine_audio_set_pitch(), abyssal_engine_audio_set_volume() (+31 more)

### Community 1 - "059_test_vulkan_faults.c"
Cohesion: 0.08
Nodes (15): create_surface(), fail_now(), window_proc(), __wrap_calloc(), __wrap_malloc(), __wrap_realloc(), __wrap_vkDestroyDevice(), __wrap_vkDestroyInstance() (+7 more)

### Community 2 - "audio_mixer.c"
Cohesion: 0.13
Nodes (41): abyssal_engine_audio_desc, max_voices, reserved, sample_rate, abyssal_engine_audio_stream, align64(), audio_mixer_done(), audio_mixer_gains() (+33 more)

### Community 3 - "013_test_core.c"
Cohesion: 0.07
Nodes (61): engine_memory_carve(), engine_timing_init(), engine_update_timing(), engine_event_queue_clear(), engine_event_queue_init(), engine_event_queue_push(), align_up(), engine_arena_copy() (+53 more)

### Community 4 - "AbyssalReturnCode"
Cohesion: 0.05
Nodes (79): mesh_decode(), mesh_destroy(), mesh_destroy_cpu(), mesh_finalize(), texture_destroy(), texture_destroy_cpu(), texture_finalize(), AbyssalReturnCode (+71 more)

### Community 5 - "045_test_transient_ring.c"
Cohesion: 0.25
Nodes (22): transient_ring_alloc(), transient_ring_init(), transient_ring_should_attempt(), main(), test_begin_frame(), test_clear_storage(), test_exact_fill(), test_grown() (+14 more)

### Community 6 - "memory_accounting.c"
Cohesion: 0.17
Nodes (35): engine_memory_report_overruns(), engine_memory_set_budget(), commit_bytes(), fits(), memory_budget_limits(), memory_cancel(), memory_commit(), memory_commit_forced() (+27 more)

### Community 7 - "resource_manager"
Cohesion: 0.10
Nodes (54): abyssalReturnCodeToString(), cache_dimension_evictable(), cache_lru_add(), cache_over_budget(), resource_cache_bytes(), resource_cache_entry_destroy(), resource_cache_evict(), resource_cache_lru_remove() (+46 more)

### Community 8 - "test_binding_slots"
Cohesion: 0.13
Nodes (39): engine_bindings_commit_ring_users(), engine_bindings_materialize_pending(), engine_bindings_prepare_ring_users(), engine_bindings_teardown(), engine_core_binding_set_status(), engine_core_create_binding_set(), engine_core_destroy_binding_set(), engine_core_update_binding_set() (+31 more)

### Community 9 - "033_test_frame_state_machine.c"
Cohesion: 0.08
Nodes (48): abyssal_engine_audio_close(), abyssal_engine_config_init(), abyssal_engine_create(), abyssal_engine_handle_events(), abyssal_engine_last_error(), abyssal_engine_play_desc_init(), test_create_errors(), app_init_pipeline_then() (+40 more)

### Community 10 - "engine_audio.c"
Cohesion: 0.20
Nodes (23): audio_mixer_set_gains(), check_play_desc(), engine_audio_collect(), engine_audio_is_open(), engine_audio_play(), engine_audio_set_master_volume(), engine_audio_set_pan(), engine_audio_set_paused() (+15 more)

### Community 11 - "048_test_s6_resources.c"
Cohesion: 0.06
Nodes (138): abyssal_engine_binding_set_status(), abyssal_engine_cmd_bind_binding_set(), abyssal_engine_cmd_bind_index_buffer(), abyssal_engine_cmd_bind_pipeline(), abyssal_engine_cmd_bind_vertex_buffers(), abyssal_engine_cmd_draw(), abyssal_engine_cmd_draw_indexed(), abyssal_engine_cmd_push_constants() (+130 more)

### Community 12 - "engine_bindings.c"
Cohesion: 0.08
Nodes (41): allocate_set(), destroy_pool(), engine_bindings_init(), free_set(), need_of(), pool_backend(), pool_give(), pool_take() (+33 more)

### Community 14 - "Command & index buffers"
Cohesion: 0.10
Nodes (43): resource_image, channels, height, is_placeholder, pixels, size, width, resource_get_image() (+35 more)

### Community 15 - "resource_loader"
Cohesion: 0.11
Nodes (24): asset_codec_audio(), asset_codec_image(), asset_codec_audio(), asset_codec_image(), codec_none(), codec_none_destroy(), builtin_loader_at(), resource_register_builtin_loaders() (+16 more)

### Community 16 - "abyssal_engine_binding_set_entry"
Cohesion: 0.12
Nodes (16): abyssal_engine_binding_set_desc, debug_name, entries, entry_count, layout, pipeline, set_index, updatable (+8 more)

### Community 17 - "abyssal_engine_config"
Cohesion: 0.06
Nodes (57): abyssal_engine_app, user, abyssal_engine_config, allocator, api_version, app, assets, max_pending_events (+49 more)

### Community 18 - "018_test_resource_manager.c"
Cohesion: 0.23
Nodes (49): resource_unload_unused(), manager_copy_error(), resource_error(), resource_handle_equal(), resource_is_degraded(), resource_is_ready(), resource_manager_last_error(), resource_manager_registry() (+41 more)

### Community 19 - "054_test_assets.c"
Cohesion: 0.08
Nodes (60): abyssal_engine_asset_texture(), abyssal_engine_load_asset(), abyssal_engine_release_asset(), abyssal_engine_unload_unused_assets(), abyssal_engine_asset_stats, budget_evictions, cache_max_bytes, cached (+52 more)

### Community 20 - "return_codes.h"
Cohesion: 0.06
Nodes (14): abyssal_engine_asset_config, cache_max_bytes, source, abyssal_engine_file_source, user, abyssal_engine_pad_axis, abyssal_engine_pad_button, abyssal_engine_resource_kind (+6 more)

### Community 21 - "047_test_s6_stores.c"
Cohesion: 0.11
Nodes (29): release_layout(), align_size(), set_layout_cache_acquire(), set_layout_cache_add_ref(), set_layout_cache_backend(), set_layout_cache_destroy(), set_layout_cache_entry_of_link(), set_layout_cache_init() (+21 more)

### Community 22 - "begin_targets"
Cohesion: 0.06
Nodes (59): abyssal_engine_color_target, clear, load, store, texture, abyssal_engine_depth_target, clear_depth, clear_stencil (+51 more)

### Community 23 - "abyssal_engine_destroy"
Cohesion: 0.13
Nodes (46): abyssal_engine_create_graphics_pipeline(), abyssal_engine_destroy(), abyssal_engine_graphics_pipeline_status(), abyssal_engine_status_string(), abyssal_engine_version(), graphics_pipeline_desc_copy_size(), create_headless(), desc_with_shaders() (+38 more)

### Community 24 - "AbyssalReturnInfo"
Cohesion: 0.19
Nodes (21): acquireTimeout(), failAcquiredFrame(), fenceSignalled(), frameWaitTimeout(), mapFenceWaitResult(), rebuildSwapchainOnIdleDevice(), recreateImageAvailableSemaphore(), recreateSwapchainInFrame() (+13 more)

### Community 25 - "021_test_shader_description.c"
Cohesion: 0.12
Nodes (32): abyssal_engine_shader_desc, code, entry_point, size_bytes, stage, abyssal_engine_shader_stage, ABYSSAL_SHADER_STAGE_COMPUTE, ABYSSAL_SHADER_STAGE_COUNT (+24 more)

### Community 26 - "resource_pool_is_live"
Cohesion: 0.16
Nodes (32): set_layout_cache_for_each(), free_list_append(), grow(), resource_pool_acquire(), resource_pool_defer(), resource_pool_destroy(), resource_pool_handle(), resource_pool_init() (+24 more)

### Community 27 - "Mesh & texture decode/destroy"
Cohesion: 0.20
Nodes (24): aligned_head(), audio_decode(), texture_decode(), asset_is_ogg(), asset_is_png(), asset_is_raw_texture(), asset_parse_mesh_file(), read_u32() (+16 more)

### Community 28 - "GPU alloc test & tuning"
Cohesion: 0.10
Nodes (18): create_pass(), get_framebuffer(), get_pass(), grow(), has_stencil(), last_use_of(), load_of(), store_of() (+10 more)

### Community 29 - "fake_renderer.c"
Cohesion: 0.07
Nodes (33): clear_byte(), clear_color_target(), fake_binding_set_writes(), fake_gpu_create_surface(), open_target(), public_texture_desc(), renderer_binding_set_allocate(), renderer_binding_set_write() (+25 more)

### Community 30 - "gpu_alloc.c"
Cohesion: 0.15
Nodes (26): align_up(), allocate_dedicated(), allocate_in_type(), bar_allows(), carve(), create_block(), destroy_block(), fit_existing() (+18 more)

### Community 31 - "abyssal_engine"
Cohesion: 0.10
Nodes (53): abyssal_engine_add_memory_reclaimer(), abyssal_engine_audio_device_resume(), abyssal_engine_audio_device_suspend(), abyssal_engine_audio_open_device(), abyssal_engine_remove_memory_reclaimer(), abyssal_engine_reserve_transient(), abyssal_engine_step(), abyssal_engine_update_binding_set() (+45 more)

### Community 32 - "engine_textures.c"
Cohesion: 0.11
Nodes (51): engine_fail(), engine_log(), accounting_of(), create_image(), engine_core_create_texture(), engine_core_destroy_texture(), engine_core_update_texture(), engine_textures_materialize_pending() (+43 more)

### Community 33 - "renderer_device.c"
Cohesion: 0.12
Nodes (31): allocateFrameSlotCommandBuffers(), checkDeviceExtensionSupport(), createCommandPool(), createDeviceSyncObjects(), createLogicalDeviceWithQueues(), createPipelineCache(), createRequiredDeviceQueueCreateInfoArray(), createVkDeviceCreateInfo() (+23 more)

### Community 34 - "Graphics pipeline create/destroy"
Cohesion: 0.18
Nodes (25): abyssal_engine_sampler, id, create_sampler_object(), engine_core_create_sampler(), engine_core_destroy_sampler(), engine_core_sampler_status(), release_destroyed_sampler(), retire_sampler() (+17 more)

### Community 35 - "abyssal_engine_graphics_pipeline"
Cohesion: 0.14
Nodes (28): abyssal_engine_graphics_pipeline, id, engine_bindings_acquire_pipeline_layouts(), engine_bindings_release_pipeline_layouts(), destroy_live_pipelines(), engine_core_create_pipeline(), engine_core_destroy_pipeline(), engine_core_pipeline_status() (+20 more)

### Community 36 - "vulkan_texture.c"
Cohesion: 0.10
Nodes (21): texture_level_extent(), vulkan_destroy_device(), address_of(), feature_bits(), filter_of(), image_barrier(), image_barrier_aspect(), layout_scope() (+13 more)

### Community 37 - "command_encoder.c"
Cohesion: 0.10
Nodes (26): binding_sets_ok(), clear_buffer_bindings(), command_encoder_bind_binding_set(), command_encoder_bind_index_buffer(), command_encoder_count(), command_encoder_draw(), command_encoder_draw_indexed(), command_encoder_fail() (+18 more)

### Community 38 - "trace_text"
Cohesion: 0.16
Nodes (30): build_pipeline(), renderer_add_pipeline(), renderer_buffer_bind_memory(), renderer_buffer_copy_offset(), renderer_buffer_mapped(), renderer_buffer_prepare(), renderer_cmd_bind_binding_set(), renderer_cmd_bind_index_buffer() (+22 more)

### Community 39 - "044_test_binding_set_description.c"
Cohesion: 0.25
Nodes (15): binding_dynamic_offset_check(), binding_layouts_compatible(), fnv1a_update_u32(), set_layout_key_build(), main(), stage_bit(), test_binding_buffer_range_check(), test_binding_dynamic_offset_check() (+7 more)

### Community 40 - "renderer_commands.c"
Cohesion: 0.12
Nodes (26): engine_buffers_submit_uploads(), engine_buffers_sync_dynamic(), engine_textures_pending_uploads(), renderer_buffer_bind_memory(), renderer_buffer_mapped(), renderer_buffer_prepare(), renderer_cmd_bind_index_buffer(), renderer_cmd_bind_pipeline() (+18 more)

### Community 41 - "pipeline_state_description.c"
Cohesion: 0.25
Nodes (16): blend_attachment_check(), blend_factor_valid(), blend_op_valid(), color_blend_check(), depth_check(), flag_valid(), multisample_check(), pipeline_state_check (+8 more)

### Community 42 - "037_test_gpu_alloc.c"
Cohesion: 0.22
Nodes (21): gpu_alloc_allocate(), gpu_alloc_free(), chosen(), fingerprint(), fixture_balanced_free(), fixture_free(), fixture_new(), fnv() (+13 more)

### Community 43 - "graphics_pipeline_desc_validate"
Cohesion: 0.15
Nodes (21): abyssal_engine_pipeline_attachments_desc, color_attachment_count, color_formats, depth_format, copy_layout(), copy_shaders(), graphics_pipeline_attachments_validate(), graphics_pipeline_color_attachment_count() (+13 more)

### Community 44 - "abyssal_engine_sampler_desc"
Cohesion: 0.07
Nodes (30): abyssal_engine_address_mode, ABYSSAL_ADDRESS_MODE_CLAMP_TO_EDGE, ABYSSAL_ADDRESS_MODE_COUNT, ABYSSAL_ADDRESS_MODE_MIRRORED_REPEAT, ABYSSAL_ADDRESS_MODE_REPEAT, abyssal_engine_filter, ABYSSAL_FILTER_COUNT, ABYSSAL_FILTER_LINEAR (+22 more)

### Community 45 - "renderer_swapchain.c"
Cohesion: 0.13
Nodes (17): accountSwapchainImages(), chooseSwapExtent(), chooseSwapPresentMode(), chooseSwapSurfaceFormat(), createFramebuffers(), createImageViews(), createSwapChain(), createSwapchainSyncObjects() (+9 more)

### Community 46 - "renderer_instance.c"
Cohesion: 0.15
Nodes (24): abyssal_engine_gpu, device_id, name, vendor_id, checkValidationLayerSupport(), createVkApplicationInfo(), createVkDebugReportCallbackCreateInfoEXT(), createVkInstanceCreateInfo() (+16 more)

### Community 47 - "engine_buffers.c"
Cohesion: 0.15
Nodes (19): accounting_of(), engine_buffers_materialize_pending(), engine_buffers_record_uploads(), engine_core_create_buffer(), engine_create_gpu_buffer(), engine_release_gpu_buffer(), materialize(), queue_upload() (+11 more)

### Community 48 - "abyssal_engine_vertex_input_desc"
Cohesion: 0.14
Nodes (24): abyssal_engine_vertex_input_desc, attribute_count, attributes, binding_count, bindings, attributes_check(), binding_find(), bindings_check() (+16 more)

### Community 49 - "024_test_vulkan_vertex_input.c"
Cohesion: 0.14
Nodes (17): vulkan_vertex_format(), vulkan_vertex_input, attribute_count, attributes, binding_count, bindings, vulkan_vertex_input_limits(), vulkan_vertex_input_state() (+9 more)

### Community 50 - "abyssal_engine_frame_stats"
Cohesion: 0.09
Nodes (23): abyssal_engine_frame_stats, alpha, command_error, command_error_index, commands, events_dropped, events_received, failed_pipeline (+15 more)

### Community 51 - "vulkan_gpu_memory.c"
Cohesion: 0.09
Nodes (13): gpu_alloc_destroy(), gpu_alloc_init(), backend_allocate(), backend_free(), backend_map(), buffer_of(), image_of(), memory_of() (+5 more)

### Community 52 - "lost_teardown"
Cohesion: 0.14
Nodes (26): renderer_test_inject_fault(), count_validation_messages(), frame_faults(), harness_setup(), harness_teardown(), lost_teardown(), main(), now_seconds() (+18 more)

### Community 53 - "vulkan_pipeline_state"
Cohesion: 0.12
Nodes (17): blend_attachment_translate(), vulkan_pipeline_color_blend_state(), vulkan_pipeline_state, color_blend_attachment_count, color_blend_attachments, depth_stencil, input_assembly, multisample (+9 more)

### Community 54 - "engine_assets.c"
Cohesion: 0.14
Nodes (32): abyssal_engine_asset, id, assets_of(), audio_destroy(), bridge_log(), bridge_read(), bytes_for(), declare_path() (+24 more)

### Community 55 - "043_test_texture_sampler_description.c"
Cohesion: 0.18
Nodes (28): sampler_desc_validate(), caps_make(), main(), reg(), region_equals(), rt_ok(), samp_ok(), test_bytes() (+20 more)

### Community 56 - "abyssal_engine_audio_stats"
Cohesion: 0.15
Nodes (13): abyssal_engine_audio_stats, active_voices, clipped_samples, frames_rendered, max_voices, pending_voices, plays_refused, render_calls (+5 more)

### Community 57 - "texture_store_find"
Cohesion: 0.10
Nodes (21): check_resources(), engine_bindings_rewrite_render_targets(), range_limits(), resources_ready(), storage_names_render_target(), write_descriptors(), resolve_target(), binding_set_store_refs_alive() (+13 more)

### Community 58 - "retire_queue"
Cohesion: 0.05
Nodes (62): engine_buffers_init(), engine_core_init(), engine_textures_init(), engine_transient_init(), complete_without_work(), frame_serial_begin(), frame_serial_destroy_serial(), frame_serial_device_idle() (+54 more)

### Community 59 - "buffer_store.c"
Cohesion: 0.18
Nodes (22): engine_buffers_teardown(), align_size(), buffer_store_add(), buffer_store_alloc_shadow(), buffer_store_defer(), buffer_store_destroy(), buffer_store_entry_of_link(), buffer_store_free_shadow() (+14 more)

### Community 60 - "abyssal_engine_memory_stats"
Cohesion: 0.08
Nodes (26): abyssal_engine_memory_stats, category, descriptor_pools, descriptor_sets, device_memory_allocation_limit, device_memory_allocations, last_overrun_infra, live (+18 more)

### Community 61 - "string"
Cohesion: 0.08
Nodes (8): vkr_takeFault(), vulkan_shader_modules_destroy(), vulkan_shader_stages_create(), "005.001: Read PNG file (pass)", old_intact(), test_abi_old_layouts(), mem_read(), renderer_thread_main()

### Community 62 - "abyssal_engine_status"
Cohesion: 0.11
Nodes (48): abyssal_engine_asset_audio(), abyssal_engine_asset_bytes(), abyssal_engine_asset_mesh(), abyssal_engine_audio_get_device_info(), abyssal_engine_audio_get_stats(), abyssal_engine_frame(), abyssal_engine_frame_acquire(), abyssal_engine_frame_begin() (+40 more)

### Community 63 - "abyssal_engine_format"
Cohesion: 0.09
Nodes (22): abyssal_engine_format, ABYSSAL_FORMAT_BGRA8_SRGB, ABYSSAL_FORMAT_BGRA8_UNORM, ABYSSAL_FORMAT_COUNT, ABYSSAL_FORMAT_D16_UNORM, ABYSSAL_FORMAT_D24_UNORM_S8_UINT, ABYSSAL_FORMAT_D32_FLOAT, ABYSSAL_FORMAT_R32_FLOAT (+14 more)

### Community 64 - "abyssal_engine_event_type"
Cohesion: 0.12
Nodes (17): abyssal_engine_event_type, ABYSSAL_EV_GAMEPAD_AXIS, ABYSSAL_EV_GAMEPAD_BUTTON_DOWN, ABYSSAL_EV_GAMEPAD_BUTTON_UP, ABYSSAL_EV_GAMEPAD_CONNECTED, ABYSSAL_EV_GAMEPAD_DISCONNECTED, ABYSSAL_EV_KEY_DOWN, ABYSSAL_EV_KEY_UP (+9 more)

### Community 65 - "066_test_audio_device_faults.c"
Cohesion: 0.12
Nodes (8): deadline(), device_owner(), main(), test_drain(), main(), start_device(), test_confirmed(), test_fail_after_stopping()

### Community 66 - "abyssal_engine_texture_desc"
Cohesion: 0.13
Nodes (22): abyssal_engine_texture_desc, debug_name, format, generate_mips, height, initial_data, mip_levels, size_mode (+14 more)

### Community 67 - "abyssal_engine_frame_info"
Cohesion: 0.13
Nodes (15): abyssal_engine_frame_info, alpha, events_dropped, events_received, first_step_index, frame_dt_ns, frame_index, input_count (+7 more)

### Community 68 - "abyssal_engine_vertex_format"
Cohesion: 0.10
Nodes (20): abyssal_engine_vertex_attribute_desc, binding, format, location, offset, abyssal_engine_vertex_format, ABYSSAL_VERTEX_FORMAT_COUNT, ABYSSAL_VERTEX_FORMAT_FLOAT32 (+12 more)

### Community 69 - "engine_core_release"
Cohesion: 0.17
Nodes (15): engine_core_release(), release_state(), engine_memory_release_reclaimers(), vkr_DestroyDebugReportCallbackEXT(), vkr_destroySurfaceObject(), renderer_create_resources(), renderer_destroy_resources(), renderer_fail_resources() (+7 more)

### Community 70 - "transient_ring.c"
Cohesion: 0.19
Nodes (20): engine_transient_budget_changed(), add_saturated(), align_up(), note_refusal(), power_of_two_at_least(), transient_ring_begin_frame(), transient_ring_clear_storage(), transient_ring_grown() (+12 more)

### Community 71 - "resource_stats"
Cohesion: 0.10
Nodes (20): resource_stats, cpu_bytes, degraded, failed, gpu_bytes, loaded, loading, loads_completed (+12 more)

### Community 72 - "abyssal_engine_destroy_graphics_pipeline"
Cohesion: 0.37
Nodes (14): abyssal_engine_destroy_graphics_pipeline(), main(), released(), test_device_waits(), test_failed_submit(), test_in_flight(), test_inside_pass(), test_minimized() (+6 more)

### Community 73 - "004_test_cario_freetype.cpp"
Cohesion: 0.12
Nodes (7): "000.000: All test cases reside in other .cpp files (empty)", "001.000: Factorials of 1 and higher are computed (pass)", Factorial(), "003.001: Read PNG file (pass)", "004.001: String array are computed (pass)", "004.002: Harfbuzz test", "004.003: Harfbuzz resize"

### Community 74 - "vulkan_pipeline_layout.c"
Cohesion: 0.09
Nodes (25): abyssal_engine_descriptor_set_layout_desc, binding_count, bindings, abyssal_engine_pipeline_layout_desc, push_constant_range_count, push_constant_ranges, set_layout_count, set_layouts (+17 more)

### Community 75 - "asset_registry.c"
Cohesion: 0.05
Nodes (101): file_system, user, resource_loader_data(), resource_loader_text(), manager_align(), resource_manager_config, allocator, cache_max_cpu_bytes (+93 more)

### Community 76 - "run_gate.sh"
Cohesion: 0.29
Nodes (17): capture(), ctest_log(), check_validation_filter.sh script, verdict(), cmake_log_counts(), count(), fail(), gpu_preflight() (+9 more)

### Community 77 - "engine_memory_alloc"
Cohesion: 0.20
Nodes (11): bridge_alloc(), engine_assets_create(), engine_core_create(), engine_memory_apply_config(), engine_transient_reserve_initial(), allocate_reserved(), engine_memory_account_infra(), engine_memory_alloc() (+3 more)

### Community 78 - "transient_ring"
Cohesion: 0.11
Nodes (18): transient_ring, alignment, frame_refused, frame_wanted_extra, grow_count, growth_enabled, high_water, initial_segment_bytes (+10 more)

### Community 79 - "renderer_pipelines.c"
Cohesion: 0.29
Nodes (12): buildPipeline(), linkPipeline(), renderer_add_pipeline(), renderer_pipeline_is_built(), renderer_pipeline_status(), renderer_release_pipeline(), renderer_take_pipeline_failure(), renderer_unregister_pipeline() (+4 more)

### Community 80 - "engine_memory_free"
Cohesion: 0.12
Nodes (25): arena_alloc(), arena_release(), audio_device_close(), audio_device_driver(), audio_device_events(), audio_device_name(), audio_device_open(), audio_device_start() (+17 more)

### Community 81 - "022_test_pipeline_layout_description.c"
Cohesion: 0.13
Nodes (36): abyssal_engine_descriptor_binding, binding, count, stage_flags, type, binding_check(), descriptor_groups_within(), pipeline_layout_check (+28 more)

### Community 82 - "abyssal_engine_buffer"
Cohesion: 0.28
Nodes (13): abyssal_engine_buffer, id, buffer_bytes(), engine_assets_own_buffer(), mark_buffer_owned(), engine_core_buffer_status(), engine_core_destroy_buffer(), engine_core_update_buffer() (+5 more)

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
Nodes (16): abyssal_engine_descriptor_type, ABYSSAL_DESCRIPTOR_COMBINED_IMAGE_SAMPLER, ABYSSAL_DESCRIPTOR_SAMPLED_IMAGE, ABYSSAL_DESCRIPTOR_SAMPLER, ABYSSAL_DESCRIPTOR_STORAGE_BUFFER, ABYSSAL_DESCRIPTOR_STORAGE_IMAGE, ABYSSAL_DESCRIPTOR_TYPE_COUNT, ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER (+8 more)

### Community 87 - "run_frame"
Cohesion: 0.23
Nodes (8): run_clean_frames(), run_frame(), run_pipeline_frames(), window_pump(), renderer_frame_end(), renderer_frame_wait(), renderer_pass_end(), renderer_upload_submit()

### Community 88 - "abyssal_engine_step_info"
Cohesion: 0.19
Nodes (13): abyssal_engine_request_quit(), abyssal_engine_step_info, index, input_count, inputs, step_ns, det_update(), hl_update() (+5 more)

### Community 89 - "abyssal_engine_index_type"
Cohesion: 0.18
Nodes (11): abyssal_engine_mesh_asset, index_buffer, index_count, index_type, vertex_buffer, vertex_count, vertex_stride, abyssal_engine_index_type (+3 more)

### Community 90 - "abyssal_engine_graphics_pipeline_desc"
Cohesion: 0.11
Nodes (15): abyssal_engine_graphics_pipeline_desc, attachments, layout, shader_count, shaders, state, vertex_input, limits_check() (+7 more)

### Community 91 - "abyssal_engine_memory_category_stats"
Cohesion: 0.18
Nodes (11): abyssal_engine_memory_category_stats, allocations, budget, current, failures, infra_current, infra_peak, overrun_episodes (+3 more)

### Community 92 - "test_failure_injection"
Cohesion: 0.36
Nodes (8): engine_tuning_defaults(), add_heap(), add_type(), props_discrete(), props_rebar(), props_uma(), test_failure_injection(), test_type_choice()

### Community 93 - "pipeline_types.h"
Cohesion: 0.03
Nodes (88): abyssal_engine_blend_factor, ABYSSAL_BLEND_FACTOR_COUNT, ABYSSAL_BLEND_FACTOR_DST_ALPHA, ABYSSAL_BLEND_FACTOR_DST_COLOR, ABYSSAL_BLEND_FACTOR_ONE, ABYSSAL_BLEND_FACTOR_ONE_MINUS_DST_ALPHA, ABYSSAL_BLEND_FACTOR_ONE_MINUS_DST_COLOR, ABYSSAL_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA (+80 more)

### Community 94 - "vulkan_buffer.c"
Cohesion: 0.27
Nodes (5): usage_flags(), vulkan_buffer_bind(), vulkan_buffer_mapped(), vulkan_buffer_prepare(), vulkan_buffer_release()

### Community 95 - "abyssal_engine_audio_render"
Cohesion: 0.22
Nodes (8): abyssal_engine_audio_render(), apply_gain(), lerp16(), mix_voice(), read_mailboxes(), write_chunk(), device_pull(), renderer_main()

### Community 96 - "039_test_memory_budget.c"
Cohesion: 0.06
Nodes (110): abyssal_engine_buffer_status(), abyssal_engine_create_buffer(), abyssal_engine_destroy_buffer(), abyssal_engine_set_memory_budget(), abyssal_engine_update_buffer(), abyssal_engine_buffer_desc, debug_name, initial_data (+102 more)

### Community 97 - "assets.h"
Cohesion: 0.09
Nodes (21): abyssal_engine_audio_asset, channels, frames, sample_rate, samples, abyssal_engine_mesh_file_header, index_count, index_type (+13 more)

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
Cohesion: 0.25
Nodes (8): abyssal_engine_play_desc, loop, pan, paused, pitch, priority, reserved, volume

### Community 103 - "034_test_frame_modes.c"
Cohesion: 0.38
Nodes (4): main(), script_build(), script_faults(), test_modes_equivalent()

### Community 104 - "abyssal_engine_memory_physical_stats"
Cohesion: 0.29
Nodes (7): abyssal_engine_memory_physical_stats, block_count, committed, committed_peak, dedicated_count, used, used_peak

### Community 105 - "abyssal_engine_texture_region"
Cohesion: 0.29
Nodes (7): abyssal_engine_texture_region, height, mip_level, width, x, y, texture_region_resolve()

### Community 106 - "abyssal_engine_memory_infra"
Cohesion: 0.33
Nodes (6): abyssal_engine_memory_infra, ABYSSAL_MEMORY_INFRA_CORE_STATE, ABYSSAL_MEMORY_INFRA_FRAME_CONTEXT, ABYSSAL_MEMORY_INFRA_NONE, ABYSSAL_MEMORY_INFRA_SWAPCHAIN, ABYSSAL_MEMORY_INFRA_SWAPCHAIN_PASS

### Community 107 - "spirv_module.h"
Cohesion: 0.53
Nodes (4): spirv_module_check(), spirv_module_copy(), spirv_module_order, spirv_swap32()

### Community 108 - "resource_shader"
Cohesion: 0.40
Nodes (5): resource_shader, is_placeholder, size_bytes, word_count, words

### Community 109 - "abyssal_engine_voice_state"
Cohesion: 0.50
Nodes (4): abyssal_engine_voice_state, ABYSSAL_VOICE_PAUSED, ABYSSAL_VOICE_PLAYING, ABYSSAL_VOICE_STOPPED

### Community 110 - "020_test_posix_file_system.c"
Cohesion: 0.11
Nodes (22): file_system_visit_fn, posix_file_system, posix_file_system_init(), outstanding, root, posix_file_system_vtable(), posix_fs_join(), posix_fs_list() (+14 more)

### Community 111 - "abyssal_engine_host"
Cohesion: 0.50
Nodes (4): abyssal_engine_host, user, vk_instance_extension_count, vk_instance_extensions

### Community 112 - "check_helper_copy.sh"
Cohesion: 1.00
Nodes (3): bytes(), check_copy(), check_helper_copy.sh script

### Community 113 - "check_plan"
Cohesion: 0.67
Nodes (3): check_plan(), expected_pow2(), expected_target()

### Community 115 - "resource_font"
Cohesion: 0.20
Nodes (10): resource_font, bytes, family_name, is_placeholder, is_scalable, num_faces, num_glyphs, size (+2 more)

### Community 116 - "check_frame_alloc.sh"
Cohesion: 0.60
Nodes (5): check_audio_callback(), check_body(), check_hook_free(), code_lines(), check_frame_alloc.sh script

### Community 122 - "engine_memory_free"
Cohesion: 0.23
Nodes (11): engine_memory_init(), memory_accounting_init(), account_is(), accounting_is_zero(), bytes_are(), default_block_round_trip(), main(), test_accounting_counters() (+3 more)

### Community 126 - "engine_transient.c"
Cohesion: 0.29
Nodes (12): accounting_of(), backend_of(), create_buffer(), engine_core_reserve_transient(), engine_transient_frame_begin(), engine_transient_grow(), engine_transient_materialize(), engine_transient_teardown() (+4 more)

### Community 127 - "057_test_submit_serials.c"
Cohesion: 0.33
Nodes (17): submit_serials_device_idle(), submit_serials_image_wait(), submit_serials_init(), submit_serials_is_complete(), submit_serials_pending(), submit_serials_slot_signalled(), submit_serials_submit(), main() (+9 more)

### Community 132 - "AbyssalThreadsDatas"
Cohesion: 0.17
Nodes (17): AbyssalReturnInfo, AbyssalThreadsDatas, threadsManager, AbyssalThreadsManager, clean, initialize, run, shutdown (+9 more)

### Community 137 - "asset_mesh_file"
Cohesion: 0.22
Nodes (9): asset_mesh_file, index_bytes, index_count, index_type, indices, vertex_bytes, vertex_count, vertex_stride (+1 more)

### Community 138 - "abyssal_engine_frame_skip"
Cohesion: 0.25
Nodes (8): abyssal_engine_frame_skip, ABYSSAL_FRAME_RENDERED, ABYSSAL_FRAME_SKIP_ERROR, ABYSSAL_FRAME_SKIP_HEADLESS, ABYSSAL_FRAME_SKIP_MINIMIZED, ABYSSAL_FRAME_SKIP_NO_SURFACE, ABYSSAL_FRAME_SKIP_NOT_ACQUIRED, ABYSSAL_FRAME_SKIP_SWAPCHAIN_RECREATED

### Community 141 - "resource_audio_pcm"
Cohesion: 0.29
Nodes (7): resource_audio_pcm, channels, frames, is_placeholder, sample_rate, samples, size

### Community 144 - "transient_ring_growth"
Cohesion: 0.40
Nodes (4): transient_ring_growth, TRANSIENT_RING_GROWTH_CEILING, TRANSIENT_RING_GROWTH_NONE, TRANSIENT_RING_GROWTH_OK

## Knowledge Gaps
- **693 isolated node(s):** `PATH`, `id`, `ABYSSAL_ASSET_NONE`, `ABYSSAL_ASSET_TEXTURE`, `ABYSSAL_ASSET_MESH` (+688 more)
  These have ≤1 connection - possible missing edges. (Counts symbols only; 1098 node(s) total have ≤1 connection when file, concept and rationale nodes are included.)
- **6 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `abyssal_engine_status` connect `abyssal_engine_status` to `062_test_audio.c`, `059_test_vulkan_faults.c`, `audio_mixer.c`, `test_binding_slots`, `033_test_frame_state_machine.c`, `engine_audio.c`, `048_test_s6_resources.c`, `engine_bindings.c`, `abyssal_engine_config`, `054_test_assets.c`, `return_codes.h`, `047_test_s6_stores.c`, `begin_targets`, `abyssal_engine_destroy`, `resource_pool_is_live`, `Mesh & texture decode/destroy`, `fake_renderer.c`, `abyssal_engine`, `engine_textures.c`, `Graphics pipeline create/destroy`, `abyssal_engine_graphics_pipeline`, `command_encoder.c`, `044_test_binding_set_description.c`, `pipeline_state_description.c`, `graphics_pipeline_desc_validate`, `abyssal_engine_sampler_desc`, `engine_buffers.c`, `abyssal_engine_frame_stats`, `engine_assets.c`, `043_test_texture_sampler_description.c`, `texture_store_find`, `retire_queue`, `buffer_store.c`, `string`, `abyssal_engine_texture_desc`, `abyssal_engine_frame_info`, `abyssal_engine_destroy_graphics_pipeline`, `engine_memory_alloc`, `engine_memory_free`, `abyssal_engine_buffer`, `abyssal_engine_descriptor_type`, `run_frame`, `abyssal_engine_audio_render`, `039_test_memory_budget.c`, `016_test_frame_alloc.c`, `abyssal_engine_texture_region`, `engine_memory_free`, `engine_transient.c`?**
  _High betweenness centrality (0.126) - this node is a cross-community bridge._
- **What connects `PATH`, `id`, `ABYSSAL_ASSET_NONE` to the rest of the system?**
  _693 weakly-connected nodes found - possible missing edges._
- **Should `062_test_audio.c` be split into smaller, more focused modules?**
  _Cohesion score 0.13551020408163264 - nodes in this community are weakly interconnected._
- **Why does `abyssal_engine` connect `abyssal_engine` to `062_test_audio.c`, `audio_mixer.c`, `013_test_core.c`, `memory_accounting.c`, `test_binding_slots`, `033_test_frame_state_machine.c`, `engine_audio.c`, `048_test_s6_resources.c`, `engine_bindings.c`, `abyssal_engine_config`, `054_test_assets.c`, `return_codes.h`, `047_test_s6_stores.c`, `begin_targets`, `abyssal_engine_destroy`, `engine_textures.c`, `Graphics pipeline create/destroy`, `abyssal_engine_graphics_pipeline`, `command_encoder.c`, `renderer_commands.c`, `engine_buffers.c`, `engine_assets.c`, `texture_store_find`, `retire_queue`, `buffer_store.c`, `abyssal_engine_status`, `engine_core_release`, `transient_ring.c`, `abyssal_engine_destroy_graphics_pipeline`, `engine_memory_alloc`, `engine_memory_free`, `abyssal_engine_buffer`, `abyssal_engine_descriptor_type`, `abyssal_engine_step_info`, `039_test_memory_budget.c`, `engine_transient.c`?**
  _High betweenness centrality (0.104) - this node is a cross-community bridge._
- **Should `059_test_vulkan_faults.c` be split into smaller, more focused modules?**
  _Cohesion score 0.07936507936507936 - nodes in this community are weakly interconnected._
- **Why does `AbyssalReturnCode` connect `AbyssalReturnCode` to `AbyssalThreadsDatas`, `trace_text`, `resource_manager`, `asset_registry.c`, `020_test_posix_file_system.c`, `renderer_pipelines.c`, `resource_loader`, `Command & index buffers`, `018_test_resource_manager.c`, `resource_placeholder_table`, `return_codes.h`, `engine_assets.c`, `AbyssalReturnInfo`, `Mesh & texture decode/destroy`, `GPU alloc test & tuning`, `vulkan_buffer.c`?**
  _High betweenness centrality (0.025) - this node is a cross-community bridge._
- **Should `audio_mixer.c` be split into smaller, more focused modules?**
  _Cohesion score 0.1276595744680851 - nodes in this community are weakly interconnected._