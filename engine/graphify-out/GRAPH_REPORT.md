# Graph Report - engine  (2026-12-03)

## Corpus Check
- 241 files · ~335,375 words
- Verdict: corpus is large enough that graph structure adds value.
- Unclassified: 6 file(s) not represented in the graph (top: (none) 2, .ini 1, .bat 1)

## Summary
- 3879 nodes · 12895 edges · 138 communities (125 shown, 13 thin omitted)
- Extraction: 74% EXTRACTED · 26% INFERRED · 0% AMBIGUOUS · INFERRED: 3303 edges (avg confidence: 0.85)
- Token cost: 0 input · 0 output

## Graph Freshness
- Built from commit: `81e7ac7f`
- Run `git rev-parse HEAD` and compare to check if the graph is stale.
- Run `graphify update .` after code changes (no API cost).

## Community Hubs (Navigation)
- Engine core & buffer tests
- Engine core & asset API
- Buffer objects & descriptors
- 013_test_core.c
- S6 pipeline & binding sets
- S6 pipeline & test apps
- memory_accounting.c
- Transient ring buffer
- Memory infra & allocation
- Asset registry & dependencies
- 015_test_headless.c
- abyssal_engine_memory_stats
- Resource manager core
- Asset load & release
- Command & index buffers
- resource_loader
- pipeline_object_create
- abyssal_engine_config
- S7 pipeline & textures
- 051_test_s7_passes.c
- 039_test_memory_budget.c
- renderer_commands.c
- Texture staging & upload
- abyssal_engine
- renderer_frame.c
- string
- Vulkan rendering & pass targets
- Mesh & texture decode/destroy
- GPU alloc test & tuning
- resource_test_helpers.h
- Graphics pipeline & bindings
- engine_frame.c
- Frame serial & retire queue
- vulkan_texture.c
- Graphics pipeline create/destroy
- abyssal_engine_graphics_pipeline
- engine.h
- command_encoder.c
- abyssal_engine_pass_begin
- set_layout_key
- AbyssalReturnInfo
- buffer_store.c
- engine_frame.c
- abyssal_engine_sampler_desc
- 020_test_posix_file_system.c
- 037_test_gpu_alloc.c
- engine_buffers.c
- abyssal_engine_vertex_input_desc
- 024_test_vulkan_vertex_input.c
- abyssal_engine_frame_stats
- frame_faults
- 057_test_submit_serials.c
- vulkan_pipeline_state
- engine_assets.c
- 043_test_texture_sampler_description.c
- fake_renderer.c
- vulkan_gpu_memory.c
- retire_queue
- descriptor_pool_counts
- 059_test_vulkan_faults.c
- 060_test_abi_sizes.c
- abyssal_engine_status
- abyssal_engine_format
- abyssal_engine_event_type
- memory_types.h
- engine_memory_carve
- abyssal_engine_frame_info
- abyssal_engine_vertex_format
- resource_stats
- abyssal_engine_destroy_graphics_pipeline
- vulkan_binding.c
- renderer_device.c
- 004_test_cario_freetype.cpp
- vulkan_pipeline_layout.c
- resource_placeholder_table
- renderer_instance.c
- vkr_initSwapChainSupportDetails
- renderer_pipelines.c
- abyssal_engine_compare_op
- AbyssalThreadsDatas
- 022_test_pipeline_layout_description.c
- gpu_selection.c
- abyssal_engine_blend_factor
- 031_test_vulkan_version.c
- run_gate.sh
- abyssal_engine_binding_set_desc
- 014_test_determinism.c
- vulkan_buffer.c
- abyssal_engine_asset_stats
- abyssal_engine_graphics_pipeline_desc
- test_simulation.c
- abyssal_engine_color_blend_attachment_state
- abyssal_engine_rasterization_state
- abyssal_engine_pipeline_state_desc
- texture_description.c
- abyssal_engine_memory_failure
- abyssal_engine_mesh_file_header
- abyssal_engine_texture_file_header
- sim_find
- buffer_store_find
- abyssal_engine_step_info
- abyssal_engine_resource_kind
- abyssal_engine_blend_op
- abyssal_engine_primitive_topology
- image_barrier
- abyssal_engine_cull_mode
- abyssal_engine_memory_category_stats
- abyssal_engine_polygon_mode
- abyssal_engine_create
- abyssal_engine_log_level
- test_failure_injection
- texture_device_caps
- check_helper_copy.sh
- abyssal_engine_settings
- resource_font
- check_frame_alloc.sh
- build_win.sh
- abyssal_engine_create_graphics_pipeline
- launch.sh
- event_queue.c
- retire_link
- command_encoder_init
- check_glfw_free.sh
- abyssal_engine_memory_category
- abyssal_engine_memory_infra
- sampler_description.c
- vkr_DestroyDebugReportCallbackEXT
- spirv_module.h
- gpu_alloc_init
- aniso_slot_header
- vulkan_shader_stages_create
- marks_now
- binding_set_store_refs_alive
- abyssal_engine_transient_growth
- abyssal_engine_gpu
- tweak_cache_limit_12345

## God Nodes (most connected - your core abstractions)
1. `abyssal_engine` - 172 edges
2. `abyssal_engine_status` - 155 edges
3. `AbyssalReturnCode` - 81 edges
4. `AbyssalReturnInfo` - 69 edges
5. `resource_manager` - 67 edges
6. `abyssal_engine_destroy()` - 52 edges
7. `resource_loader_ctx` - 50 edges
8. `entry_check()` - 47 edges
9. `abyssal_engine_create_graphics_pipeline()` - 47 edges
10. `abyssal_engine_pass_begin()` - 47 edges

## Surprising Connections (you probably didn't know these)
- `command_begin()` --calls--> `command_encoder_count()`  [INFERRED]
  abyssal-engine/engine/src/api/engine.c → src/rendering/cmd/command_encoder.c
- `engine_frame_end()` --calls--> `engine_transient_frame_stats()`  [INFERRED]
  abyssal-engine/engine/src/core/frame/engine_frame.c → src/core/engine_transient.c
- `engine_textures_init()` --calls--> `renderer_buffer_size()`  [INFERRED]
  src/core/engine_textures.c → abyssal-engine/engine/src/rendering/vulkan/renderer/renderer_commands.c
- `entry_check()` --calls--> `engine_check_thread()`  [INFERRED]
  abyssal-engine/engine/src/api/engine.c → src/core/engine_core.c
- `abyssal_engine_status_string()` --calls--> `abyssalReturnCodeToString()`  [INFERRED]
  abyssal-engine/engine/src/api/engine.c → src/core/return_codes.c

## Import Cycles
- None detected.

## Communities (138 total, 13 thin omitted)

### Community 0 - "Engine core & buffer tests"
Cohesion: 0.08
Nodes (67): AbyssalReturnCode, file_system, user, asset_id_from_path(), asset_info, dep_count, deps, flags (+59 more)

### Community 1 - "Engine core & asset API"
Cohesion: 0.10
Nodes (45): abyssal_engine_asset_texture(), abyssal_engine_load_asset(), abyssal_engine_release_asset(), abyssal_engine_unload_unused_assets(), abyssal_engine_asset_type, ABYSSAL_ASSET_AUDIO, ABYSSAL_ASSET_DATA, ABYSSAL_ASSET_MESH (+37 more)

### Community 2 - "Buffer objects & descriptors"
Cohesion: 0.11
Nodes (47): abyssal_engine_create_binding_set(), abyssal_engine_create_texture(), abyssal_engine_destroy_sampler(), abyssal_engine_destroy_texture(), abyssal_engine_get_memory_stats(), abyssal_engine_handle_events(), account(), aniso_equal() (+39 more)

### Community 3 - "013_test_core.c"
Cohesion: 0.17
Nodes (23): engine_timing_init(), engine_update_timing(), distance_to_turn_zero(), frame(), key_event(), main(), test_angle_interpolation(), test_angle_wrap_short_way() (+15 more)

### Community 4 - "S6 pipeline & binding sets"
Cohesion: 0.05
Nodes (60): audio_destroy(), mesh_destroy(), mesh_destroy_cpu(), texture_destroy(), texture_destroy_cpu(), font_be32(), font_copy_name(), font_read_face() (+52 more)

### Community 5 - "S6 pipeline & test apps"
Cohesion: 0.08
Nodes (66): add_saturated(), align_up(), note_refusal(), power_of_two_at_least(), transient_ring, alignment, transient_ring_alloc(), transient_ring_begin_frame() (+58 more)

### Community 6 - "memory_accounting.c"
Cohesion: 0.05
Nodes (84): abyssal_engine_memory_reclaimer, bridge_alloc(), engine_core_create(), engine_core_destroy(), engine_core_release(), release_state(), accounting_const(), accounting_of() (+76 more)

### Community 7 - "Transient ring buffer"
Cohesion: 0.08
Nodes (55): bridge_log(), bytes_for(), engine_assets_reclaim(), cache_dimension_evictable(), cache_lru_add(), cache_over_budget(), resource_cache_bytes(), resource_cache_entry_destroy() (+47 more)

### Community 8 - "Memory infra & allocation"
Cohesion: 0.11
Nodes (49): allocate_set(), destroy_pool(), engine_bindings_commit_ring_users(), engine_bindings_materialize_pending(), engine_bindings_prepare_ring_users(), engine_bindings_rewrite_render_targets(), engine_bindings_teardown(), engine_core_binding_set_status() (+41 more)

### Community 9 - "Asset registry & dependencies"
Cohesion: 0.11
Nodes (38): abyssal_engine_frame(), abyssal_engine_frame_acquire(), abyssal_engine_frame_begin(), abyssal_engine_frame_end(), abyssal_engine_step(), test_frame_path_no_allocation(), app_shutdown(), float_hex() (+30 more)

### Community 10 - "015_test_headless.c"
Cohesion: 0.21
Nodes (19): create_headless(), destroy_headless(), headless_config(), headless_host(), hl_app_init(), key_event(), main(), run_frame() (+11 more)

### Community 11 - "abyssal_engine_memory_stats"
Cohesion: 0.08
Nodes (26): abyssal_engine_memory_stats, category, descriptor_pools, descriptor_sets, device_memory_allocation_limit, device_memory_allocations, last_overrun_infra, live (+18 more)

### Community 12 - "Resource manager core"
Cohesion: 0.11
Nodes (35): abyssal_engine_destroy(), abyssal_engine_graphics_pipeline_status(), abyssal_engine_status_string(), abyssal_engine_version(), graphics_pipeline_desc_copy_size(), create_headless(), desc_with_shaders(), expect_layout_rejected() (+27 more)

### Community 14 - "Command & index buffers"
Cohesion: 0.09
Nodes (47): resource_register_builtin_loaders(), resource_image, channels, height, is_placeholder, pixels, size, width (+39 more)

### Community 15 - "resource_loader"
Cohesion: 0.09
Nodes (38): engine_assets_create(), register_loaders(), asset_codec_audio(), asset_codec_image(), asset_codec_audio(), asset_codec_image(), codec_none(), codec_none_decode() (+30 more)

### Community 16 - "pipeline_object_create"
Cohesion: 0.13
Nodes (8): limits_check(), pipeline_object_create(), vulkan_graphics_pipeline, vulkan_graphics_pipeline_create(), vulkan_graphics_pipeline_destroy(), layout, pipeline, vulkan_pipeline_layout_limits()

### Community 17 - "abyssal_engine_config"
Cohesion: 0.10
Nodes (19): abyssal_engine_app, user, abyssal_engine_config, allocator, api_version, app, assets, max_pending_events (+11 more)

### Community 18 - "S7 pipeline & textures"
Cohesion: 0.21
Nodes (51): engine_assets_load(), resource_unload_unused(), manager_copy_error(), resource_error(), resource_handle_equal(), resource_handle_is_set(), resource_is_degraded(), resource_is_ready() (+43 more)

### Community 19 - "051_test_s7_passes.c"
Cohesion: 0.13
Nodes (37): abyssal_engine_texture, id, account(), backend_of(), begin_frame(), bind_in_pass(), color_target(), create_inject_rt() (+29 more)

### Community 20 - "039_test_memory_budget.c"
Cohesion: 0.05
Nodes (102): abyssal_engine_buffer_status(), abyssal_engine_cmd_bind_index_buffer(), abyssal_engine_cmd_bind_vertex_buffers(), abyssal_engine_create_buffer(), abyssal_engine_destroy_buffer(), abyssal_engine_set_memory_budget(), abyssal_engine_set_memory_total_budget(), abyssal_engine_update_buffer() (+94 more)

### Community 21 - "renderer_commands.c"
Cohesion: 0.12
Nodes (20): renderer_buffer_bind_memory(), renderer_buffer_mapped(), renderer_buffer_prepare(), renderer_buffer_size(), renderer_cmd_bind_index_buffer(), renderer_cmd_bind_pipeline(), renderer_cmd_bind_vertex_buffers(), renderer_cmd_draw() (+12 more)

### Community 22 - "Texture staging & upload"
Cohesion: 0.06
Nodes (55): abyssal_engine_binding_set_entry, array_element, binding, buffer, offset, range, sampler, texture (+47 more)

### Community 23 - "abyssal_engine"
Cohesion: 0.09
Nodes (53): abyssal_engine, abyssal_engine_texture_region, height, mip_level, width, x, y, texture_bytes() (+45 more)

### Community 24 - "renderer_frame.c"
Cohesion: 0.18
Nodes (25): AbyssalReturnInfo, renderer_cmd_set_scissor(), renderer_cmd_set_viewport(), renderer_upload_submit(), acquireTimeout(), failAcquiredFrame(), fenceSignalled(), frameWaitTimeout() (+17 more)

### Community 25 - "string"
Cohesion: 0.06
Nodes (25): AbyssalAudioDatas, audioEngine, AbyssalAudioEngine, clean, initialize, run, shutdown, abyssalAudioEngineClean() (+17 more)

### Community 26 - "Vulkan rendering & pass targets"
Cohesion: 0.16
Nodes (32): set_layout_cache_for_each(), free_list_append(), grow(), resource_pool_acquire(), resource_pool_defer(), resource_pool_destroy(), resource_pool_handle(), resource_pool_init() (+24 more)

### Community 27 - "Mesh & texture decode/destroy"
Cohesion: 0.09
Nodes (42): aligned_head(), audio_decode(), mesh_decode(), texture_decode(), asset_is_ogg(), asset_is_png(), asset_is_raw_texture(), asset_mesh_file (+34 more)

### Community 28 - "GPU alloc test & tuning"
Cohesion: 0.05
Nodes (36): vkr_takeFault(), accountSwapchainImages(), chooseSwapExtent(), chooseSwapPresentMode(), chooseSwapSurfaceFormat(), createFramebuffers(), createImageViews(), createSwapChain() (+28 more)

### Community 29 - "resource_test_helpers.h"
Cohesion: 0.05
Nodes (42): resource_audio_pcm, channels, frames, is_placeholder, sample_rate, samples, size, resource_data (+34 more)

### Community 30 - "Graphics pipeline & bindings"
Cohesion: 0.15
Nodes (26): align_up(), allocate_dedicated(), allocate_in_type(), bar_allows(), carve(), create_block(), destroy_block(), fit_existing() (+18 more)

### Community 31 - "engine_frame.c"
Cohesion: 0.14
Nodes (24): engine_process_events(), engine_retire_after_idle(), engine_retire_collect(), engine_frame_abandon(), engine_frame_acquire(), engine_frame_begin(), engine_frame_end(), engine_frame_handle_events() (+16 more)

### Community 32 - "Frame serial & retire queue"
Cohesion: 0.14
Nodes (28): bridge_release(), engine_assets_own_texture(), engine_memory_free(), align_size(), release_entry(), texture_store_add(), texture_store_backend(), texture_store_defer() (+20 more)

### Community 33 - "vulkan_texture.c"
Cohesion: 0.12
Nodes (13): address_of(), filter_of(), level_extent(), read_level(), renderer_cmd_texture_initialize(), renderer_cmd_texture_upload(), renderer_release_sampler(), renderer_release_texture() (+5 more)

### Community 34 - "Graphics pipeline create/destroy"
Cohesion: 0.25
Nodes (15): align_size(), release_entry(), sampler_store_add(), sampler_store_backend(), sampler_store_defer(), sampler_store_destroy(), sampler_store_entry_of_link(), sampler_store_find() (+7 more)

### Community 35 - "abyssal_engine_graphics_pipeline"
Cohesion: 0.16
Nodes (24): engine_bindings_acquire_pipeline_layouts(), engine_bindings_release_pipeline_layouts(), destroy_live_pipelines(), engine_core_create_pipeline(), engine_core_destroy_pipeline(), engine_core_pipeline_status(), pipeline_backend(), release_destroyed_pipeline() (+16 more)

### Community 36 - "engine.h"
Cohesion: 0.07
Nodes (24): abyssal_engine_audio_asset, channels, frames, sample_rate, samples, abyssal_engine_asset_config, cache_max_bytes, source (+16 more)

### Community 37 - "command_encoder.c"
Cohesion: 0.14
Nodes (24): binding_sets_ok(), command_encoder_bind_binding_set(), command_encoder_bind_index_buffer(), command_encoder_bind_vertex_buffers(), command_encoder_count(), command_encoder_draw(), command_encoder_draw_indexed(), command_encoder_fail() (+16 more)

### Community 38 - "abyssal_engine_pass_begin"
Cohesion: 0.17
Nodes (41): abyssal_engine_binding_set_status(), abyssal_engine_cmd_bind_binding_set(), abyssal_engine_cmd_bind_pipeline(), abyssal_engine_cmd_draw(), abyssal_engine_cmd_draw_indexed(), abyssal_engine_cmd_push_constants(), abyssal_engine_cmd_set_scissor(), abyssal_engine_cmd_set_viewport() (+33 more)

### Community 39 - "set_layout_key"
Cohesion: 0.11
Nodes (22): binding_buffer_range_check(), binding_device_limits, max_storage_range, max_uniform_range, min_storage_offset_alignment, min_uniform_offset_alignment, binding_dynamic_offset_check(), binding_layouts_compatible() (+14 more)

### Community 40 - "AbyssalReturnInfo"
Cohesion: 0.09
Nodes (17): public_texture_desc(), renderer_binding_set_allocate(), renderer_descriptor_pool_create(), renderer_get_device_caps(), renderer_list_gpus(), renderer_release_descriptor_pool(), renderer_release_sampler(), renderer_release_set_layout() (+9 more)

### Community 41 - "buffer_store.c"
Cohesion: 0.17
Nodes (23): engine_buffers_init(), engine_buffers_teardown(), align_size(), buffer_store_alloc_shadow(), buffer_store_defer(), buffer_store_destroy(), buffer_store_entry_of_link(), buffer_store_free_shadow() (+15 more)

### Community 42 - "engine_frame.c"
Cohesion: 0.06
Nodes (57): abyssal_engine_color_target, clear, load, store, texture, abyssal_engine_depth_target, clear_depth, clear_stencil (+49 more)

### Community 44 - "abyssal_engine_sampler_desc"
Cohesion: 0.08
Nodes (25): abyssal_engine_address_mode, ABYSSAL_ADDRESS_MODE_CLAMP_TO_EDGE, ABYSSAL_ADDRESS_MODE_COUNT, ABYSSAL_ADDRESS_MODE_MIRRORED_REPEAT, ABYSSAL_ADDRESS_MODE_REPEAT, abyssal_engine_filter, ABYSSAL_FILTER_COUNT, ABYSSAL_FILTER_LINEAR (+17 more)

### Community 45 - "020_test_posix_file_system.c"
Cohesion: 0.12
Nodes (21): file_system_visit_fn, posix_file_system, posix_file_system_init(), outstanding, root, posix_file_system_vtable(), posix_fs_join(), posix_fs_list() (+13 more)

### Community 46 - "037_test_gpu_alloc.c"
Cohesion: 0.23
Nodes (20): gpu_alloc_allocate(), gpu_alloc_free(), chosen(), fingerprint(), fixture_balanced_free(), fixture_new(), fnv(), growth_with() (+12 more)

### Community 47 - "engine_buffers.c"
Cohesion: 0.14
Nodes (19): accounting_of(), engine_buffers_materialize_pending(), engine_buffers_record_uploads(), engine_buffers_submit_uploads(), engine_buffers_sync_dynamic(), engine_create_gpu_buffer(), engine_release_gpu_buffer(), materialize() (+11 more)

### Community 48 - "abyssal_engine_vertex_input_desc"
Cohesion: 0.18
Nodes (19): attributes_check(), binding_find(), bindings_check(), vertex_format_size(), vertex_input_check, vertex_input_check_limits(), vertex_input_desc_check(), vertex_input_limits (+11 more)

### Community 49 - "024_test_vulkan_vertex_input.c"
Cohesion: 0.14
Nodes (17): vulkan_vertex_format(), vulkan_vertex_input, attribute_count, attributes, binding_count, bindings, vulkan_vertex_input_limits(), vulkan_vertex_input_state() (+9 more)

### Community 50 - "abyssal_engine_frame_stats"
Cohesion: 0.05
Nodes (37): abyssal_engine_event, data, device, timestamp_ns, abyssal_engine_frame_skip, ABYSSAL_FRAME_RENDERED, ABYSSAL_FRAME_SKIP_ERROR, ABYSSAL_FRAME_SKIP_HEADLESS (+29 more)

### Community 51 - "frame_faults"
Cohesion: 0.12
Nodes (31): on_surface_created(), renderer_test_inject_fault(), vkr_destroyDeviceLevelObjects(), vkr_settleLostDevice(), vkr_waitDeviceIdle(), vkr_destroySurfaceObject(), renderer_create_resources(), renderer_destroy_resources() (+23 more)

### Community 52 - "057_test_submit_serials.c"
Cohesion: 0.33
Nodes (17): submit_serials_device_idle(), submit_serials_image_wait(), submit_serials_init(), submit_serials_is_complete(), submit_serials_pending(), submit_serials_slot_signalled(), submit_serials_submit(), main() (+9 more)

### Community 53 - "vulkan_pipeline_state"
Cohesion: 0.11
Nodes (17): blend_attachment_translate(), vulkan_pipeline_color_blend_state(), vulkan_pipeline_state, color_blend_attachment_count, color_blend_attachments, depth_stencil, input_assembly, multisample (+9 more)

### Community 54 - "engine_assets.c"
Cohesion: 0.18
Nodes (20): assets_of(), bridge_read(), declare_path(), engine_assets_audio(), engine_assets_bytes(), engine_assets_count_failure(), engine_assets_destroy(), engine_assets_have_cache() (+12 more)

### Community 55 - "043_test_texture_sampler_description.c"
Cohesion: 0.20
Nodes (25): sampler_desc_validate(), main(), reg(), region_equals(), samp_ok(), test_bytes(), test_check_device(), test_depth() (+17 more)

### Community 56 - "fake_renderer.c"
Cohesion: 0.07
Nodes (63): build_pipeline(), build_swapchain(), clear_byte(), clear_color_target(), drop_swapchain_bytes(), fake_binding_set_writes(), fake_gpu_create_surface(), open_target() (+55 more)

### Community 57 - "vulkan_gpu_memory.c"
Cohesion: 0.11
Nodes (10): backend_allocate(), backend_free(), backend_map(), buffer_of(), image_of(), memory_of(), vulkan_gpu_memory_abandon(), vulkan_gpu_memory_init() (+2 more)

### Community 58 - "retire_queue"
Cohesion: 0.09
Nodes (39): engine_core_init(), engine_transient_init(), renderer_pipeline_size(), release_head(), retire_handler, retire_kind, RETIRE_KIND_BINDING_SET, RETIRE_KIND_BINDING_SET_RETIREE (+31 more)

### Community 59 - "descriptor_pool_counts"
Cohesion: 0.25
Nodes (17): pool_take(), descriptor_pool_counts, descriptors, sets, descriptor_pool_fits(), descriptor_pool_give(), descriptor_pool_is_empty(), descriptor_pool_need() (+9 more)

### Community 60 - "059_test_vulkan_faults.c"
Cohesion: 0.06
Nodes (21): count_validation_messages(), create_surface(), fail_now(), run_clean_frames(), run_frame(), run_pipeline_frames(), window_proc(), window_pump() (+13 more)

### Community 61 - "060_test_abi_sizes.c"
Cohesion: 0.18
Nodes (13): engine_abi_out_size(), call_frame(), canary_block(), check_getter(), create_engine(), intact(), main(), old_intact() (+5 more)

### Community 62 - "abyssal_engine_status"
Cohesion: 0.11
Nodes (37): abyssal_engine_add_memory_reclaimer(), abyssal_engine_asset_audio(), abyssal_engine_asset_bytes(), abyssal_engine_asset_mesh(), abyssal_engine_create_sampler(), abyssal_engine_get_asset_stats(), abyssal_engine_get_device_lost(), abyssal_engine_last_memory_failure() (+29 more)

### Community 63 - "abyssal_engine_format"
Cohesion: 0.06
Nodes (33): abyssal_engine_format, ABYSSAL_FORMAT_BGRA8_SRGB, ABYSSAL_FORMAT_BGRA8_UNORM, ABYSSAL_FORMAT_COUNT, ABYSSAL_FORMAT_D16_UNORM, ABYSSAL_FORMAT_D24_UNORM_S8_UINT, ABYSSAL_FORMAT_D32_FLOAT, ABYSSAL_FORMAT_R32_FLOAT (+25 more)

### Community 64 - "abyssal_engine_event_type"
Cohesion: 0.12
Nodes (17): abyssal_engine_event_type, ABYSSAL_EV_GAMEPAD_AXIS, ABYSSAL_EV_GAMEPAD_BUTTON_DOWN, ABYSSAL_EV_GAMEPAD_BUTTON_UP, ABYSSAL_EV_GAMEPAD_CONNECTED, ABYSSAL_EV_GAMEPAD_DISCONNECTED, ABYSSAL_EV_KEY_DOWN, ABYSSAL_EV_KEY_UP (+9 more)

### Community 65 - "memory_types.h"
Cohesion: 0.11
Nodes (17): abyssal_engine_allocator, user, abyssal_engine_memory_config, budget, policy, total_budget, abyssal_engine_memory_physical_stats, block_count (+9 more)

### Community 66 - "engine_memory_carve"
Cohesion: 0.26
Nodes (15): engine_memory_carve(), pending_capacity_of(), align_up(), engine_arena_copy(), engine_arena_init(), engine_arena_push(), engine_arena_string(), engine_arena_used() (+7 more)

### Community 67 - "abyssal_engine_frame_info"
Cohesion: 0.13
Nodes (15): abyssal_engine_frame_info, alpha, events_dropped, events_received, first_step_index, frame_dt_ns, frame_index, input_count (+7 more)

### Community 68 - "abyssal_engine_vertex_format"
Cohesion: 0.10
Nodes (20): abyssal_engine_vertex_attribute_desc, binding, format, location, offset, abyssal_engine_vertex_format, ABYSSAL_VERTEX_FORMAT_COUNT, ABYSSAL_VERTEX_FORMAT_FLOAT32 (+12 more)

### Community 69 - "resource_stats"
Cohesion: 0.10
Nodes (20): resource_stats, cpu_bytes, degraded, failed, gpu_bytes, loaded, loading, loads_completed (+12 more)

### Community 70 - "abyssal_engine_destroy_graphics_pipeline"
Cohesion: 0.27
Nodes (15): abyssal_engine_destroy_graphics_pipeline(), abyssal_engine_last_error(), main(), released(), test_device_waits(), test_failed_submit(), test_in_flight(), test_inside_pass() (+7 more)

### Community 71 - "vulkan_binding.c"
Cohesion: 0.12
Nodes (13): renderer_binding_set_allocate(), renderer_binding_set_write(), renderer_buffer_copy_offset(), renderer_cmd_bind_binding_set(), renderer_descriptor_pool_create(), renderer_get_device_caps(), renderer_release_binding_set(), renderer_release_descriptor_pool() (+5 more)

### Community 72 - "renderer_device.c"
Cohesion: 0.20
Nodes (19): allocateFrameSlotCommandBuffers(), createCommandPool(), createDeviceSyncObjects(), createLogicalDeviceWithQueues(), createPipelineCache(), createRequiredDeviceQueueCreateInfoArray(), createVkDeviceCreateInfo(), destroyDeviceQueueCreateInfoArray() (+11 more)

### Community 73 - "004_test_cario_freetype.cpp"
Cohesion: 0.12
Nodes (7): "000.000: All test cases reside in other .cpp files (empty)", "001.000: Factorials of 1 and higher are computed (pass)", Factorial(), "003.001: Read PNG file (pass)", "004.001: String array are computed (pass)", "004.002: Harfbuzz test", "004.003: Harfbuzz resize"

### Community 74 - "vulkan_pipeline_layout.c"
Cohesion: 0.16
Nodes (13): vulkan_set_layout_handle(), pipeline_layout_object_create(), set_layout_create(), vulkan_descriptor_type(), vulkan_pipeline_layout, vulkan_pipeline_layout_create(), vulkan_pipeline_layout_create_shared(), vulkan_pipeline_layout_destroy() (+5 more)

### Community 75 - "resource_placeholder_table"
Cohesion: 0.19
Nodes (15): resource_type_for(), resource_placeholder, cpu_bytes, gpu_bytes, payload, resource_placeholder_table, count, items (+7 more)

### Community 76 - "renderer_instance.c"
Cohesion: 0.17
Nodes (19): checkValidationLayerSupport(), createVkApplicationInfo(), createVkDebugReportCallbackCreateInfoEXT(), createVkInstanceCreateInfo(), freeStringArray(), _initVkApplicationInfo(), initVkDebugReportCallbackCreateInfoEXT(), _initVkInstanceCreateInfo() (+11 more)

### Community 77 - "vkr_initSwapChainSupportDetails"
Cohesion: 0.19
Nodes (8): checkDeviceExtensionSupport(), vkr_destroySwapChainSupportDetails(), vkr_initSwapChainSupportDetails(), vkuEnumerateDeviceExtensionProperties(), vkuEnumeratePhysicalDeviceSurfaceFormatsKHR(), vkuEnumeratePhysicalDeviceSurfacePresentModesKHR(), vkuGetPhysicalDeviceQueueFamilyProperties(), vulkan_extensions_missing()

### Community 78 - "renderer_pipelines.c"
Cohesion: 0.21
Nodes (13): graphics_pipeline_color_format(), buildPipeline(), linkPipeline(), renderer_add_pipeline(), renderer_pipeline_is_built(), renderer_pipeline_status(), renderer_release_pipeline(), renderer_take_pipeline_failure() (+5 more)

### Community 79 - "abyssal_engine_compare_op"
Cohesion: 0.14
Nodes (14): abyssal_engine_compare_op, ABYSSAL_COMPARE_OP_ALWAYS, ABYSSAL_COMPARE_OP_COUNT, ABYSSAL_COMPARE_OP_EQUAL, ABYSSAL_COMPARE_OP_GREATER, ABYSSAL_COMPARE_OP_GREATER_OR_EQUAL, ABYSSAL_COMPARE_OP_LESS, ABYSSAL_COMPARE_OP_LESS_OR_EQUAL (+6 more)

### Community 80 - "AbyssalThreadsDatas"
Cohesion: 0.21
Nodes (13): AbyssalThreadsDatas, threadsManager, AbyssalThreadsManager, clean, initialize, run, shutdown, abyssalThreadsManagerClean() (+5 more)

### Community 81 - "022_test_pipeline_layout_description.c"
Cohesion: 0.05
Nodes (87): abyssal_engine_shader_stage, ABYSSAL_SHADER_STAGE_COMPUTE, ABYSSAL_SHADER_STAGE_COUNT, ABYSSAL_SHADER_STAGE_FRAGMENT, ABYSSAL_SHADER_STAGE_GEOMETRY, ABYSSAL_SHADER_STAGE_TESSELLATION_CONTROL, ABYSSAL_SHADER_STAGE_TESSELLATION_EVALUATION, ABYSSAL_SHADER_STAGE_VERTEX (+79 more)

### Community 82 - "gpu_selection.c"
Cohesion: 0.26
Nodes (9): GpuDescription, GpuSelection, gpuSelectionFind(), gpuSelectionInstanceOf(), gpuSelectionIsRequested(), gpuSelectionParseId(), parseHexField(), main() (+1 more)

### Community 83 - "abyssal_engine_blend_factor"
Cohesion: 0.15
Nodes (13): abyssal_engine_blend_factor, ABYSSAL_BLEND_FACTOR_COUNT, ABYSSAL_BLEND_FACTOR_DST_ALPHA, ABYSSAL_BLEND_FACTOR_DST_COLOR, ABYSSAL_BLEND_FACTOR_ONE, ABYSSAL_BLEND_FACTOR_ONE_MINUS_DST_ALPHA, ABYSSAL_BLEND_FACTOR_ONE_MINUS_DST_COLOR, ABYSSAL_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA (+5 more)

### Community 84 - "031_test_vulkan_version.c"
Cohesion: 0.24
Nodes (15): isDeviceSuitable(), pickPhysicalDevice(), major_minor(), vulkan_version_effective(), vulkan_version_instance_request(), vulkan_version_supported(), decide(), extension() (+7 more)

### Community 85 - "run_gate.sh"
Cohesion: 0.29
Nodes (17): capture(), ctest_log(), check_validation_filter.sh script, verdict(), cmake_log_counts(), count(), fail(), gpu_preflight() (+9 more)

### Community 86 - "abyssal_engine_binding_set_desc"
Cohesion: 0.05
Nodes (35): abyssal_engine_binding_set_desc, debug_name, entries, entry_count, layout, pipeline, set_index, updatable (+27 more)

### Community 87 - "014_test_determinism.c"
Cohesion: 0.29
Nodes (11): build_log(), det_hash(), det_open(), main(), random_event(), rng_next(), rng_u32(), rng_unit() (+3 more)

### Community 88 - "vulkan_buffer.c"
Cohesion: 0.23
Nodes (6): usage_flags(), vulkan_buffer_bind(), vulkan_buffer_mapped(), vulkan_buffer_prepare(), vulkan_buffer_release(), vulkan_handle_to_u64()

### Community 89 - "abyssal_engine_asset_stats"
Cohesion: 0.20
Nodes (10): abyssal_engine_asset_stats, budget_evictions, cache_max_bytes, cached, cached_bytes, evictions, failures, loads (+2 more)

### Community 90 - "abyssal_engine_graphics_pipeline_desc"
Cohesion: 0.12
Nodes (17): abyssal_engine_graphics_pipeline_desc, attachments, layout, shader_count, shaders, state, vertex_input, abyssal_engine_shader_desc (+9 more)

### Community 91 - "test_simulation.c"
Cohesion: 0.21
Nodes (13): test_clear_color(), det_update(), app_update(), hash_bytes(), apply_event(), default_speed(), fixture_sim_clear_color(), fixture_sim_hash() (+5 more)

### Community 92 - "abyssal_engine_color_blend_attachment_state"
Cohesion: 0.22
Nodes (9): abyssal_engine_color_blend_attachment_state, alpha_op, blend_enable, color_op, color_write_mask, dst_alpha_factor, dst_color_factor, src_alpha_factor (+1 more)

### Community 93 - "abyssal_engine_rasterization_state"
Cohesion: 0.22
Nodes (9): abyssal_engine_front_face, ABYSSAL_FRONT_FACE_CLOCKWISE, ABYSSAL_FRONT_FACE_COUNT, ABYSSAL_FRONT_FACE_COUNTER_CLOCKWISE, abyssal_engine_rasterization_state, cull_mode, front_face, polygon_mode (+1 more)

### Community 94 - "abyssal_engine_pipeline_state_desc"
Cohesion: 0.22
Nodes (9): abyssal_engine_multisample_state, sample_count, abyssal_engine_pipeline_state_desc, color_blend_attachment_count, color_blend_attachments, depth, multisample, rasterization (+1 more)

### Community 95 - "texture_description.c"
Cohesion: 0.27
Nodes (12): texture_desc_check_device(), texture_desc_validate(), texture_estimate_bytes(), texture_format_is_depth(), texture_format_texel_size(), texture_full_mip_count(), texture_level_extent(), texture_mip_count() (+4 more)

### Community 96 - "abyssal_engine_memory_failure"
Cohesion: 0.13
Nodes (15): abyssal_engine_memory_failure, budget, category, infra_over_budget, abyssal_engine_memory_failure_reason, ABYSSAL_MEMORY_FAILURE_BUDGET, ABYSSAL_MEMORY_FAILURE_GPU_DRIVER, ABYSSAL_MEMORY_FAILURE_HOST_ALLOCATOR (+7 more)

### Community 97 - "abyssal_engine_mesh_file_header"
Cohesion: 0.25
Nodes (8): abyssal_engine_mesh_file_header, index_count, index_type, magic, reserved, version, vertex_count, vertex_stride

### Community 98 - "abyssal_engine_texture_file_header"
Cohesion: 0.25
Nodes (8): abyssal_engine_texture_file_header, format, height, magic, mip_levels, reserved, version, width

### Community 99 - "sim_find"
Cohesion: 0.25
Nodes (4): sim_allocate(), sim_find(), sim_free(), sim_map()

### Community 100 - "buffer_store_find"
Cohesion: 0.25
Nodes (13): buffer_bytes(), engine_assets_own_buffer(), mark_buffer_owned(), mesh_finalize(), engine_core_buffer_status(), engine_core_create_buffer(), engine_core_destroy_buffer(), engine_core_update_buffer() (+5 more)

### Community 101 - "abyssal_engine_step_info"
Cohesion: 0.18
Nodes (10): abyssal_engine_request_quit(), abyssal_engine_step_info, index, input_count, inputs, step_ns, hl_update(), fa_update() (+2 more)

### Community 102 - "abyssal_engine_resource_kind"
Cohesion: 0.29
Nodes (7): abyssal_engine_resource_kind, ABYSSAL_RESOURCE_BINDING_SET, ABYSSAL_RESOURCE_BUFFER, ABYSSAL_RESOURCE_GRAPHICS_PIPELINE, ABYSSAL_RESOURCE_KIND_COUNT, ABYSSAL_RESOURCE_SAMPLER, ABYSSAL_RESOURCE_TEXTURE

### Community 103 - "abyssal_engine_blend_op"
Cohesion: 0.29
Nodes (7): abyssal_engine_blend_op, ABYSSAL_BLEND_OP_ADD, ABYSSAL_BLEND_OP_COUNT, ABYSSAL_BLEND_OP_MAX, ABYSSAL_BLEND_OP_MIN, ABYSSAL_BLEND_OP_REVERSE_SUBTRACT, ABYSSAL_BLEND_OP_SUBTRACT

### Community 104 - "abyssal_engine_primitive_topology"
Cohesion: 0.29
Nodes (7): abyssal_engine_primitive_topology, ABYSSAL_PRIMITIVE_TOPOLOGY_COUNT, ABYSSAL_PRIMITIVE_TOPOLOGY_LINE_LIST, ABYSSAL_PRIMITIVE_TOPOLOGY_LINE_STRIP, ABYSSAL_PRIMITIVE_TOPOLOGY_POINT_LIST, ABYSSAL_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, ABYSSAL_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP

### Community 105 - "image_barrier"
Cohesion: 0.36
Nodes (3): image_barrier(), image_barrier_aspect(), layout_scope()

### Community 106 - "abyssal_engine_cull_mode"
Cohesion: 0.33
Nodes (6): abyssal_engine_cull_mode, ABYSSAL_CULL_MODE_BACK, ABYSSAL_CULL_MODE_COUNT, ABYSSAL_CULL_MODE_FRONT, ABYSSAL_CULL_MODE_FRONT_AND_BACK, ABYSSAL_CULL_MODE_NONE

### Community 107 - "abyssal_engine_memory_category_stats"
Cohesion: 0.18
Nodes (11): abyssal_engine_memory_category_stats, allocations, budget, current, failures, infra_current, infra_peak, overrun_episodes (+3 more)

### Community 108 - "abyssal_engine_polygon_mode"
Cohesion: 0.40
Nodes (5): abyssal_engine_polygon_mode, ABYSSAL_POLYGON_MODE_COUNT, ABYSSAL_POLYGON_MODE_FILL, ABYSSAL_POLYGON_MODE_LINE, ABYSSAL_POLYGON_MODE_POINT

### Community 109 - "abyssal_engine_create"
Cohesion: 0.14
Nodes (21): abyssal_engine_config_init(), abyssal_engine_create(), abyssal_engine_host, user, vk_instance_extension_count, vk_instance_extensions, main(), state_query() (+13 more)

### Community 110 - "abyssal_engine_log_level"
Cohesion: 0.29
Nodes (4): abyssal_engine_log_level, count_log(), world_log(), fake_gpu_log()

### Community 111 - "test_failure_injection"
Cohesion: 0.33
Nodes (10): engine_tuning_defaults(), gpu_alloc_destroy(), add_heap(), add_type(), fixture_free(), props_discrete(), props_rebar(), props_uma() (+2 more)

### Community 112 - "texture_device_caps"
Cohesion: 0.18
Nodes (7): texture_device_caps, format_features, max_dimension_2d, feature_bits(), vulkan_texture_device_caps(), vulkan_texture_format(), caps_make()

### Community 113 - "check_helper_copy.sh"
Cohesion: 1.00
Nodes (3): bytes(), check_copy(), check_helper_copy.sh script

### Community 114 - "abyssal_engine_settings"
Cohesion: 0.20
Nodes (10): abyssal_engine_settings, available_gpu_calculation, debug, gpu, gpu_calculation, gpu_device_id, gpu_instance, gpu_vendor_id (+2 more)

### Community 115 - "resource_font"
Cohesion: 0.20
Nodes (10): resource_font, bytes, family_name, is_placeholder, is_scalable, num_faces, num_glyphs, size (+2 more)

### Community 116 - "check_frame_alloc.sh"
Cohesion: 0.70
Nodes (4): check_body(), check_hook_free(), code_lines(), check_frame_alloc.sh script

### Community 118 - "abyssal_engine_create_graphics_pipeline"
Cohesion: 0.14
Nodes (9): abyssal_engine_create_graphics_pipeline(), abyssal_engine_graphics_pipeline, id, app_init_pipeline_then(), pick(), run_op(), app_init(), run() (+1 more)

### Community 121 - "event_queue.c"
Cohesion: 0.43
Nodes (6): engine_event_is_input(), engine_event_queue_clear(), engine_event_queue_init(), engine_event_queue_push(), test_event_queue_capacity_and_fifo(), test_event_queue_zero_capacity()

### Community 122 - "retire_link"
Cohesion: 0.29
Nodes (7): retire_link, bytes, category, kind, next, queued, serial

### Community 123 - "command_encoder_init"
Cohesion: 0.29
Nodes (3): clear_buffer_bindings(), command_encoder_init(), command_encoder_open()

### Community 125 - "abyssal_engine_memory_category"
Cohesion: 0.33
Nodes (6): abyssal_engine_memory_category, ABYSSAL_MEMORY_AUDIO, ABYSSAL_MEMORY_CATEGORY_COUNT, ABYSSAL_MEMORY_GPU, ABYSSAL_MEMORY_HOST, ABYSSAL_MEMORY_STAGING

### Community 126 - "abyssal_engine_memory_infra"
Cohesion: 0.33
Nodes (6): abyssal_engine_memory_infra, ABYSSAL_MEMORY_INFRA_CORE_STATE, ABYSSAL_MEMORY_INFRA_FRAME_CONTEXT, ABYSSAL_MEMORY_INFRA_NONE, ABYSSAL_MEMORY_INFRA_SWAPCHAIN, ABYSSAL_MEMORY_INFRA_SWAPCHAIN_PASS

### Community 127 - "sampler_description.c"
Cohesion: 0.40
Nodes (5): sampler_desc_check_device(), sampler_device_caps, anisotropy, max_anisotropy, sampler_effective_anisotropy()

### Community 129 - "spirv_module.h"
Cohesion: 0.53
Nodes (4): spirv_module_check(), spirv_module_copy(), spirv_module_order, spirv_swap32()

### Community 135 - "abyssal_engine_transient_growth"
Cohesion: 0.50
Nodes (4): abyssal_engine_transient_growth, ABYSSAL_TRANSIENT_GROWTH_AUTO, ABYSSAL_TRANSIENT_GROWTH_COUNT, ABYSSAL_TRANSIENT_GROWTH_NONE

### Community 136 - "abyssal_engine_gpu"
Cohesion: 0.50
Nodes (4): abyssal_engine_gpu, device_id, name, vendor_id

## Knowledge Gaps
- **665 isolated node(s):** `id`, `ABYSSAL_ASSET_NONE`, `ABYSSAL_ASSET_TEXTURE`, `ABYSSAL_ASSET_MESH`, `ABYSSAL_ASSET_SHADER` (+660 more)
  These have ≤1 connection - possible missing edges. (Counts symbols only; 1170 node(s) total have ≤1 connection when file, concept and rationale nodes are included.)
- **13 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `abyssal_engine_status` connect `abyssal_engine_status` to `Engine core & asset API`, `Buffer objects & descriptors`, `memory_accounting.c`, `Memory infra & allocation`, `Asset registry & dependencies`, `015_test_headless.c`, `Resource manager core`, `051_test_s7_passes.c`, `039_test_memory_budget.c`, `Texture staging & upload`, `abyssal_engine`, `string`, `Vulkan rendering & pass targets`, `engine_frame.c`, `Frame serial & retire queue`, `Graphics pipeline create/destroy`, `abyssal_engine_graphics_pipeline`, `engine.h`, `abyssal_engine_pass_begin`, `buffer_store.c`, `engine_frame.c`, `abyssal_engine_frame_stats`, `fake_renderer.c`, `059_test_vulkan_faults.c`, `060_test_abi_sizes.c`, `memory_types.h`, `abyssal_engine_frame_info`, `abyssal_engine_destroy_graphics_pipeline`, `texture_description.c`, `buffer_store_find`, `abyssal_engine_create`, `abyssal_engine_create_graphics_pipeline`?**
  _High betweenness centrality (0.059) - this node is a cross-community bridge._
- **What connects `id`, `ABYSSAL_ASSET_NONE`, `ABYSSAL_ASSET_TEXTURE` to the rest of the system?**
  _665 weakly-connected nodes found - possible missing edges._
- **Should `Engine core & buffer tests` be split into smaller, more focused modules?**
  _Cohesion score 0.0772520716385993 - nodes in this community are weakly interconnected._
- **Why does `AbyssalReturnInfo` connect `renderer_frame.c` to `Engine core & buffer tests`, `vulkan_texture.c`, `abyssal_engine_destroy_graphics_pipeline`, `set_layout_key`, `vulkan_binding.c`, `AbyssalReturnInfo`, `renderer_instance.c`, `renderer_pipelines.c`, `engine_buffers.c`, `AbyssalThreadsDatas`, `S7 pipeline & textures`, `frame_faults`, `renderer_commands.c`, `abyssal_engine`, `fake_renderer.c`, `string`, `059_test_vulkan_faults.c`?**
  _High betweenness centrality (0.042) - this node is a cross-community bridge._
- **Should `Engine core & asset API` be split into smaller, more focused modules?**
  _Cohesion score 0.10317460317460317 - nodes in this community are weakly interconnected._
- **Why does `abyssal_engine` connect `abyssal_engine` to `Engine core & asset API`, `Buffer objects & descriptors`, `memory_accounting.c`, `Memory infra & allocation`, `Asset registry & dependencies`, `015_test_headless.c`, `Resource manager core`, `039_test_memory_budget.c`, `Texture staging & upload`, `engine_frame.c`, `abyssal_engine_graphics_pipeline`, `engine.h`, `abyssal_engine_pass_begin`, `abyssal_engine_frame_stats`, `descriptor_pool_counts`, `060_test_abi_sizes.c`, `abyssal_engine_status`, `abyssal_engine_destroy_graphics_pipeline`, `test_simulation.c`, `abyssal_engine_memory_failure`, `abyssal_engine_step_info`, `abyssal_engine_create`, `abyssal_engine_create_graphics_pipeline`?**
  _High betweenness centrality (0.039) - this node is a cross-community bridge._
- **Should `Buffer objects & descriptors` be split into smaller, more focused modules?**
  _Cohesion score 0.10890269151138716 - nodes in this community are weakly interconnected._