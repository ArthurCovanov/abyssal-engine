# Graph Report - engine  (2026-12-02)

## Corpus Check
- 235 files · ~325,049 words
- Verdict: corpus is large enough that graph structure adds value.
- Unclassified: 5 file(s) not represented in the graph (top: (none) 2, .ini 1, .bat 1)

## Summary
- 3605 nodes · 12103 edges · 120 communities (112 shown, 8 thin omitted)
- Extraction: 74% EXTRACTED · 26% INFERRED · 0% AMBIGUOUS · INFERRED: 3193 edges (avg confidence: 0.85)
- Token cost: 0 input · 0 output

## Graph Freshness
- Built from commit: `c2b1f310`
- Run `git rev-parse HEAD` and compare to check if the graph is stale.
- Run `graphify update .` after code changes (no API cost).

## Community Hubs (Navigation)
- Engine core & buffer tests
- Engine core & asset API
- Buffer objects & descriptors
- Resource cache & LRU eviction
- S6 pipeline & binding sets
- S6 pipeline & test apps
- memory_accounting.c
- Transient ring buffer
- Memory infra & allocation
- Asset registry & dependencies
- 015_test_headless.c
- abyssal_engine_memory_stats
- Resource manager core
- Command & index buffers
- resource_loader
- 027_test_graphics_pipeline_description.c
- abyssal_engine_config
- S7 pipeline & textures
- test_swapchain_sized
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
- abyssal_engine_shader_desc
- Frame serial & retire queue
- renderer_swapchain.c
- Graphics pipeline create/destroy
- abyssal_engine_graphics_pipeline
- engine.h
- command_encoder.c
- engine.c
- set_layout_key
- fake_renderer.c
- abyssal_engine_binding_set_entry
- engine_frame.c
- color_target
- abyssal_engine_sampler_desc
- 020_test_posix_file_system.c
- 037_test_gpu_alloc.c
- engine_buffers.c
- abyssal_engine_vertex_input_desc
- 024_test_vulkan_vertex_input.c
- abyssal_engine_frame_stats
- engine_process_events
- 057_test_submit_serials.c
- vulkan_pipeline_state
- AbyssalReturnInfo
- 043_test_texture_sampler_description.c
- trace_text
- vulkan_gpu_memory.c
- retire_queue
- descriptor_pool_counts
- 059_test_vulkan_faults.c
- renderer
- abyssal_engine_status
- abyssal_engine_format
- abyssal_engine_event_type
- abyssal_engine_texture_desc
- loader_image.c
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
- 051_test_s7_passes.c
- renderer_pipelines.c
- abyssal_engine_compare_op
- AbyssalThreadsDatas
- 022_test_pipeline_layout_description.c
- gpu_selection.c
- abyssal_engine_blend_factor
- renderer_binding_set_allocate
- run_gate.sh
- abyssal_engine_binding_set_desc
- abyssal_engine_mesh_asset
- vulkan_buffer.c
- abyssal_engine_asset_stats
- abyssal_engine_graphics_pipeline_desc
- abyssal_engine_vertex_input_desc
- abyssal_engine_color_blend_attachment_state
- abyssal_engine_rasterization_state
- abyssal_engine_pipeline_state_desc
- abyssal_engine_pipeline_layout_desc
- 016_test_frame_alloc.c
- abyssal_engine_mesh_file_header
- abyssal_engine_texture_file_header
- sim_find
- abyssal_engine_frame_skip
- abyssal_engine_vertex_binding_desc
- abyssal_engine_resource_kind
- abyssal_engine_blend_op
- abyssal_engine_primitive_topology
- window_proc
- abyssal_engine_cull_mode
- world
- abyssal_engine_polygon_mode
- abyssal_engine_host
- abyssal_engine_log_level
- engine_tuning_defaults
- check_helper_copy.sh
- check_frame_alloc.sh
- build_win.sh
- 034_test_frame_modes.c
- launch.sh
- retire_link
- check_glfw_free.sh

## God Nodes (most connected - your core abstractions)
1. `abyssal_engine` - 127 edges
2. `abyssal_engine_status` - 117 edges
3. `AbyssalReturnCode` - 81 edges
4. `AbyssalReturnInfo` - 69 edges
5. `resource_manager` - 67 edges
6. `resource_loader_ctx` - 50 edges
7. `abyssal_engine_destroy()` - 49 edges
8. `abyssal_engine_pass_begin()` - 47 edges
9. `entry_check()` - 45 edges
10. `abyssal_engine_create_graphics_pipeline()` - 45 edges

## Surprising Connections (you probably didn't know these)
- `test_status_strings()` --calls--> `abyssal_engine_version()`  [INFERRED]
  tst/011_test_api.c → src/api/engine.c
- `fa_read()` --references--> `abyssal_engine_status`  [EXTRACTED]
  tst/016_test_frame_alloc.c → src/api/engine/core.h
- `create_surface()` --references--> `abyssal_engine_status`  [EXTRACTED]
  tst/059_test_vulkan_faults.c → src/api/engine/core.h
- `fixture_new()` --calls--> `engine_tuning_defaults()`  [INFERRED]
  tst/037_test_gpu_alloc.c → src/core/engine_tuning.c
- `small_tuning()` --calls--> `engine_tuning_defaults()`  [INFERRED]
  tst/037_test_gpu_alloc.c → src/core/engine_tuning.c

## Import Cycles
- None detected.

## Communities (120 total, 8 thin omitted)

### Community 0 - "Engine core & buffer tests"
Cohesion: 0.09
Nodes (68): declare_path(), AbyssalReturnCode, abyssalReturnCodeToString(), file_system, user, resource_loader_add_dependency(), asset_id_from_path(), asset_info (+60 more)

### Community 1 - "Engine core & asset API"
Cohesion: 0.14
Nodes (37): abyssal_engine_asset_texture(), abyssal_engine_load_asset(), abyssal_engine_release_asset(), abyssal_engine_unload_unused_assets(), account(), add_atex(), allocator_sweep(), asset_stats() (+29 more)

### Community 2 - "Buffer objects & descriptors"
Cohesion: 0.12
Nodes (71): abyssal_engine_binding_set_status(), abyssal_engine_cmd_bind_binding_set(), abyssal_engine_cmd_transient_alloc(), abyssal_engine_create_binding_set(), abyssal_engine_create_sampler(), abyssal_engine_create_texture(), abyssal_engine_destroy_binding_set(), abyssal_engine_destroy_sampler() (+63 more)

### Community 3 - "Resource cache & LRU eviction"
Cohesion: 0.05
Nodes (78): abyssal_engine_request_quit(), abyssal_engine_step_info, index, input_count, inputs, step_ns, engine_memory_carve(), pending_capacity_of() (+70 more)

### Community 4 - "S6 pipeline & binding sets"
Cohesion: 0.05
Nodes (75): aligned_head(), assets_of(), audio_decode(), audio_destroy(), bridge_alloc(), bridge_read(), bridge_release(), engine_assets_audio() (+67 more)

### Community 5 - "S6 pipeline & test apps"
Cohesion: 0.08
Nodes (66): add_saturated(), align_up(), note_refusal(), power_of_two_at_least(), transient_ring, alignment, transient_ring_alloc(), transient_ring_begin_frame() (+58 more)

### Community 6 - "memory_accounting.c"
Cohesion: 0.05
Nodes (81): engine_core_create(), engine_core_destroy(), engine_core_release(), release_state(), accounting_const(), call_reclaimers(), engine_memory_add_reclaimer(), engine_memory_apply_config() (+73 more)

### Community 7 - "Transient ring buffer"
Cohesion: 0.09
Nodes (55): engine_assets_create(), engine_assets_reclaim(), engine_assets_unload_unused(), register_loaders(), trim_cache(), resource_loader_data(), resource_loader_text(), cache_dimension_evictable() (+47 more)

### Community 8 - "Memory infra & allocation"
Cohesion: 0.12
Nodes (47): engine_bindings_commit_ring_users(), engine_bindings_materialize_pending(), engine_bindings_prepare_ring_users(), engine_bindings_rewrite_render_targets(), engine_bindings_teardown(), engine_core_binding_set_status(), engine_core_create_binding_set(), engine_core_destroy_binding_set() (+39 more)

### Community 9 - "Asset registry & dependencies"
Cohesion: 0.10
Nodes (46): abyssal_engine_config_init(), abyssal_engine_create(), abyssal_engine_frame(), abyssal_engine_frame_acquire(), abyssal_engine_frame_begin(), abyssal_engine_frame_end(), abyssal_engine_handle_events(), abyssal_engine_event (+38 more)

### Community 10 - "015_test_headless.c"
Cohesion: 0.29
Nodes (18): create_headless(), destroy_headless(), headless_config(), headless_host(), hl_app_init(), key_event(), main(), run_frame() (+10 more)

### Community 11 - "abyssal_engine_memory_stats"
Cohesion: 0.04
Nodes (46): abyssal_engine_memory_category_stats, allocations, budget, current, failures, infra_current, infra_peak, overrun_episodes (+38 more)

### Community 12 - "Resource manager core"
Cohesion: 0.12
Nodes (48): abyssal_engine_create_graphics_pipeline(), abyssal_engine_destroy(), abyssal_engine_graphics_pipeline_status(), abyssal_engine_last_error(), abyssal_engine_status_string(), abyssal_engine_graphics_pipeline, id, graphics_pipeline_desc_copy_size() (+40 more)

### Community 14 - "Command & index buffers"
Cohesion: 0.08
Nodes (50): resource_audio_pcm, channels, frames, is_placeholder, sample_rate, samples, size, resource_image (+42 more)

### Community 15 - "resource_loader"
Cohesion: 0.11
Nodes (24): asset_codec_audio(), asset_codec_image(), asset_codec_audio(), asset_codec_image(), codec_none(), codec_none_decode(), codec_none_destroy(), builtin_loader_at() (+16 more)

### Community 16 - "027_test_graphics_pipeline_description.c"
Cohesion: 0.08
Nodes (16): graphics_pipeline_color_attachment_count(), limits_check(), pipeline_object_create(), vulkan_graphics_pipeline, vulkan_graphics_pipeline_create(), vulkan_graphics_pipeline_destroy(), layout, pipeline (+8 more)

### Community 17 - "abyssal_engine_config"
Cohesion: 0.05
Nodes (42): abyssal_engine_app, user, abyssal_engine_asset_config, cache_max_bytes, source, abyssal_engine_config, allocator, api_version (+34 more)

### Community 18 - "S7 pipeline & textures"
Cohesion: 0.15
Nodes (73): bytes_for(), engine_assets_bytes(), engine_assets_load(), engine_assets_release(), engine_assets_retain(), manager_handle(), public_handle(), referenced() (+65 more)

### Community 19 - "test_swapchain_sized"
Cohesion: 0.24
Nodes (22): abyssal_engine_texture_status(), abyssal_engine_texture, id, backend_of(), begin_frame(), empty_frames(), entry_of(), main() (+14 more)

### Community 20 - "039_test_memory_budget.c"
Cohesion: 0.05
Nodes (114): abyssal_engine_buffer_status(), abyssal_engine_cmd_bind_vertex_buffers(), abyssal_engine_create_buffer(), abyssal_engine_destroy_buffer(), abyssal_engine_set_memory_budget(), abyssal_engine_set_memory_total_budget(), abyssal_engine_update_buffer(), abyssal_engine_buffer (+106 more)

### Community 21 - "renderer_commands.c"
Cohesion: 0.10
Nodes (25): renderer_buffer_bind_memory(), renderer_buffer_mapped(), renderer_buffer_prepare(), renderer_cmd_bind_index_buffer(), renderer_cmd_bind_pipeline(), renderer_cmd_bind_vertex_buffers(), renderer_cmd_draw(), renderer_cmd_draw_indexed() (+17 more)

### Community 22 - "Texture staging & upload"
Cohesion: 0.06
Nodes (39): abyssal_engine_descriptor_binding, binding, count, stage_flags, type, release_layout_object(), align_size(), set_layout_cache_acquire() (+31 more)

### Community 23 - "abyssal_engine"
Cohesion: 0.14
Nodes (37): abyssal_engine, abyssal_engine_texture_region, height, mip_level, width, x, y, engine_fail() (+29 more)

### Community 24 - "renderer_frame.c"
Cohesion: 0.19
Nodes (22): vkr_waitDeviceIdle(), acquireTimeout(), failAcquiredFrame(), fenceSignalled(), frameWaitTimeout(), mapFenceWaitResult(), rebuildSwapchainOnIdleDevice(), recreateImageAvailableSemaphore() (+14 more)

### Community 25 - "string"
Cohesion: 0.08
Nodes (10): vkr_takeFault(), address_of(), filter_of(), vulkan_sampler_info(), "005.001: Do Re Mi Fa Sol La Si", list_audio_devices(), list_audio_devices(), main() (+2 more)

### Community 26 - "Vulkan rendering & pass targets"
Cohesion: 0.14
Nodes (36): engine_buffers_teardown(), binding_set_store_add(), set_layout_cache_for_each(), buffer_store_destroy(), buffer_store_remove(), free_list_append(), grow(), resource_pool_acquire() (+28 more)

### Community 27 - "Mesh & texture decode/destroy"
Cohesion: 0.10
Nodes (38): asset_is_ogg(), asset_is_png(), asset_is_raw_texture(), asset_mesh_file, index_bytes, index_count, index_type, indices (+30 more)

### Community 28 - "GPU alloc test & tuning"
Cohesion: 0.10
Nodes (18): create_pass(), get_framebuffer(), get_pass(), grow(), has_stencil(), last_use_of(), load_of(), store_of() (+10 more)

### Community 29 - "resource_test_helpers.h"
Cohesion: 0.04
Nodes (53): bridge_log(), file_system_visit_fn, resource_data, bytes, size, resource_font, bytes, family_name (+45 more)

### Community 30 - "Graphics pipeline & bindings"
Cohesion: 0.15
Nodes (29): engine_memory_free(), align_up(), allocate_dedicated(), allocate_in_type(), bar_allows(), carve(), create_block(), destroy_block() (+21 more)

### Community 31 - "abyssal_engine_shader_desc"
Cohesion: 0.15
Nodes (14): abyssal_engine_shader_desc, code, entry_point, size_bytes, stage, abyssal_engine_shader_stage, ABYSSAL_SHADER_STAGE_COMPUTE, ABYSSAL_SHADER_STAGE_COUNT (+6 more)

### Community 32 - "Frame serial & retire queue"
Cohesion: 0.14
Nodes (31): engine_assets_own_texture(), texture_bytes(), engine_core_destroy_texture(), engine_core_texture_status(), resolve_target(), align_size(), release_entry(), texture_store_add() (+23 more)

### Community 33 - "renderer_swapchain.c"
Cohesion: 0.13
Nodes (17): accountSwapchainImages(), chooseSwapExtent(), chooseSwapPresentMode(), chooseSwapSurfaceFormat(), createFramebuffers(), createImageViews(), createSwapChain(), createSwapchainSyncObjects() (+9 more)

### Community 34 - "Graphics pipeline create/destroy"
Cohesion: 0.17
Nodes (24): abyssal_engine_sampler, id, engine_core_destroy_sampler(), engine_core_sampler_status(), engine_textures_teardown(), release_destroyed_sampler(), retire_sampler(), align_size() (+16 more)

### Community 35 - "abyssal_engine_graphics_pipeline"
Cohesion: 0.16
Nodes (24): engine_bindings_acquire_pipeline_layouts(), engine_bindings_release_pipeline_layouts(), destroy_live_pipelines(), engine_core_create_pipeline(), engine_core_destroy_pipeline(), engine_core_pipeline_status(), pipeline_backend(), release_destroyed_pipeline() (+16 more)

### Community 36 - "engine.h"
Cohesion: 0.12
Nodes (12): abyssal_engine_audio_asset, channels, frames, sample_rate, samples, abyssal_engine_pad_axis, abyssal_engine_pad_button, abyssal_engine_color_format (+4 more)

### Community 37 - "command_encoder.c"
Cohesion: 0.09
Nodes (28): binding_set_store_refs_alive(), binding_sets_ok(), clear_buffer_bindings(), command_encoder_bind_binding_set(), command_encoder_bind_index_buffer(), command_encoder_bind_vertex_buffers(), command_encoder_count(), command_encoder_draw() (+20 more)

### Community 38 - "engine.c"
Cohesion: 0.21
Nodes (24): abyssal_engine_cmd_bind_index_buffer(), abyssal_engine_cmd_bind_pipeline(), abyssal_engine_cmd_draw(), abyssal_engine_cmd_draw_indexed(), abyssal_engine_cmd_push_constants(), abyssal_engine_cmd_set_scissor(), abyssal_engine_cmd_set_viewport(), abyssal_engine_cmd_transient_uniform() (+16 more)

### Community 39 - "set_layout_key"
Cohesion: 0.24
Nodes (19): binding_dynamic_offset_check(), binding_entries_check(), binding_layouts_compatible(), fnv1a_update_u32(), set_layout_key_build(), set_layout_key_descriptor_index(), set_layout_key_dynamic_index(), set_layout_key_find() (+11 more)

### Community 40 - "fake_renderer.c"
Cohesion: 0.07
Nodes (18): clear_byte(), clear_color_target(), open_target(), public_texture_desc(), renderer_buffer_copy_offset(), renderer_buffer_mapped(), renderer_cmd_texture_initialize(), renderer_cmd_texture_upload() (+10 more)

### Community 41 - "abyssal_engine_binding_set_entry"
Cohesion: 0.09
Nodes (26): abyssal_engine_binding_set_entry, array_element, binding, buffer, offset, range, sampler, texture (+18 more)

### Community 42 - "engine_frame.c"
Cohesion: 0.07
Nodes (59): engine_retire_after_idle(), engine_retire_collect(), begin_targets(), engine_frame_abandon(), engine_frame_acquire(), engine_frame_allows_resources(), engine_frame_begin(), engine_frame_end() (+51 more)

### Community 43 - "color_target"
Cohesion: 0.09
Nodes (25): abyssal_engine_color_target, clear, load, store, texture, abyssal_engine_depth_target, clear_depth, clear_stencil (+17 more)

### Community 44 - "abyssal_engine_sampler_desc"
Cohesion: 0.08
Nodes (25): abyssal_engine_address_mode, ABYSSAL_ADDRESS_MODE_CLAMP_TO_EDGE, ABYSSAL_ADDRESS_MODE_COUNT, ABYSSAL_ADDRESS_MODE_MIRRORED_REPEAT, ABYSSAL_ADDRESS_MODE_REPEAT, abyssal_engine_filter, ABYSSAL_FILTER_COUNT, ABYSSAL_FILTER_LINEAR (+17 more)

### Community 45 - "020_test_posix_file_system.c"
Cohesion: 0.13
Nodes (20): posix_file_system, posix_file_system_init(), outstanding, root, posix_file_system_vtable(), posix_fs_join(), posix_fs_list(), posix_fs_path_safe() (+12 more)

### Community 46 - "037_test_gpu_alloc.c"
Cohesion: 0.19
Nodes (27): gpu_alloc_free(), add_heap(), add_type(), chosen(), fingerprint(), fixture_balanced_free(), fixture_free(), fixture_new() (+19 more)

### Community 47 - "engine_buffers.c"
Cohesion: 0.08
Nodes (51): buffer_bytes(), engine_assets_own_buffer(), mark_buffer_owned(), accounting_of(), engine_buffers_materialize_pending(), engine_buffers_record_uploads(), engine_buffers_submit_uploads(), engine_buffers_sync_dynamic() (+43 more)

### Community 48 - "abyssal_engine_vertex_input_desc"
Cohesion: 0.18
Nodes (19): attributes_check(), binding_find(), bindings_check(), vertex_format_size(), vertex_input_check, vertex_input_check_limits(), vertex_input_desc_check(), vertex_input_limits (+11 more)

### Community 49 - "024_test_vulkan_vertex_input.c"
Cohesion: 0.14
Nodes (17): vulkan_vertex_format(), vulkan_vertex_input, attribute_count, attributes, binding_count, bindings, vulkan_vertex_input_limits(), vulkan_vertex_input_state() (+9 more)

### Community 50 - "abyssal_engine_frame_stats"
Cohesion: 0.09
Nodes (23): abyssal_engine_frame_stats, alpha, command_error, command_error_index, commands, events_dropped, events_received, failed_pipeline (+15 more)

### Community 51 - "engine_process_events"
Cohesion: 0.19
Nodes (14): engine_process_events(), on_surface_created(), vkr_DestroyDebugReportCallbackEXT(), vkr_destroySurfaceObject(), renderer_create_resources(), renderer_destroy_resources(), renderer_fail_resources(), renderer_has_surface() (+6 more)

### Community 52 - "057_test_submit_serials.c"
Cohesion: 0.33
Nodes (17): submit_serials_device_idle(), submit_serials_image_wait(), submit_serials_init(), submit_serials_is_complete(), submit_serials_pending(), submit_serials_slot_signalled(), submit_serials_submit(), main() (+9 more)

### Community 53 - "vulkan_pipeline_state"
Cohesion: 0.11
Nodes (17): blend_attachment_translate(), vulkan_pipeline_color_blend_state(), vulkan_pipeline_state, color_blend_attachment_count, color_blend_attachments, depth_stencil, input_assembly, multisample (+9 more)

### Community 54 - "AbyssalReturnInfo"
Cohesion: 0.16
Nodes (15): AbyssalAudioDatas, audioEngine, AbyssalAudioEngine, clean, initialize, run, shutdown, abyssalAudioEngineClean() (+7 more)

### Community 55 - "043_test_texture_sampler_description.c"
Cohesion: 0.06
Nodes (61): sampler_desc_check_device(), sampler_desc_validate(), sampler_device_caps, anisotropy, max_anisotropy, sampler_effective_anisotropy(), texture_desc_check_device(), texture_desc_validate() (+53 more)

### Community 56 - "trace_text"
Cohesion: 0.18
Nodes (27): build_pipeline(), renderer_add_pipeline(), renderer_buffer_bind_memory(), renderer_buffer_prepare(), renderer_cmd_bind_binding_set(), renderer_cmd_bind_index_buffer(), renderer_cmd_bind_pipeline(), renderer_cmd_bind_vertex_buffers() (+19 more)

### Community 57 - "vulkan_gpu_memory.c"
Cohesion: 0.10
Nodes (12): gpu_alloc_init(), backend_allocate(), backend_free(), backend_map(), buffer_of(), image_of(), memory_of(), vulkan_gpu_memory_init() (+4 more)

### Community 58 - "retire_queue"
Cohesion: 0.08
Nodes (43): engine_bindings_init(), engine_buffers_init(), engine_core_init(), engine_textures_init(), engine_transient_init(), renderer_buffer_size(), renderer_pipeline_size(), release_head() (+35 more)

### Community 59 - "descriptor_pool_counts"
Cohesion: 0.17
Nodes (23): allocate_set(), destroy_pool(), free_set(), need_of(), pool_backend(), pool_give(), pool_take(), descriptor_pool_counts (+15 more)

### Community 60 - "059_test_vulkan_faults.c"
Cohesion: 0.18
Nodes (16): renderer_state_size(), count_validation_messages(), create_surface(), fail_now(), frame_faults(), harness_setup(), harness_teardown(), main() (+8 more)

### Community 61 - "renderer"
Cohesion: 0.14
Nodes (21): build_swapchain(), drop_swapchain_bytes(), renderer_cmd_upload_finish(), renderer_create_resources(), renderer_destroy_resources(), renderer_frame_acquire(), renderer_frame_end(), renderer_frame_slot() (+13 more)

### Community 62 - "abyssal_engine_status"
Cohesion: 0.13
Nodes (36): abyssal_engine_add_memory_reclaimer(), abyssal_engine_asset_audio(), abyssal_engine_asset_bytes(), abyssal_engine_asset_mesh(), abyssal_engine_get_asset_stats(), abyssal_engine_last_memory_failure(), abyssal_engine_list_gpus(), abyssal_engine_remove_memory_reclaimer() (+28 more)

### Community 63 - "abyssal_engine_format"
Cohesion: 0.12
Nodes (16): abyssal_engine_format, ABYSSAL_FORMAT_BGRA8_SRGB, ABYSSAL_FORMAT_BGRA8_UNORM, ABYSSAL_FORMAT_COUNT, ABYSSAL_FORMAT_D16_UNORM, ABYSSAL_FORMAT_D24_UNORM_S8_UINT, ABYSSAL_FORMAT_D32_FLOAT, ABYSSAL_FORMAT_R32_FLOAT (+8 more)

### Community 64 - "abyssal_engine_event_type"
Cohesion: 0.12
Nodes (17): abyssal_engine_event_type, ABYSSAL_EV_GAMEPAD_AXIS, ABYSSAL_EV_GAMEPAD_BUTTON_DOWN, ABYSSAL_EV_GAMEPAD_BUTTON_UP, ABYSSAL_EV_GAMEPAD_CONNECTED, ABYSSAL_EV_GAMEPAD_DISCONNECTED, ABYSSAL_EV_KEY_DOWN, ABYSSAL_EV_KEY_UP (+9 more)

### Community 65 - "abyssal_engine_texture_desc"
Cohesion: 0.14
Nodes (16): abyssal_engine_texture_desc, debug_name, format, generate_mips, height, initial_data, mip_levels, size_mode (+8 more)

### Community 66 - "loader_image.c"
Cohesion: 0.23
Nodes (8): loader_image_decode(), loader_image_max_bytes(), loader_image_max_dimension(), png_decode_run(), png_decode_set_transforms(), png_memory_error(), png_memory_read(), png_memory_warning()

### Community 67 - "abyssal_engine_frame_info"
Cohesion: 0.13
Nodes (15): abyssal_engine_frame_info, alpha, events_dropped, events_received, first_step_index, frame_dt_ns, frame_index, input_count (+7 more)

### Community 68 - "abyssal_engine_vertex_format"
Cohesion: 0.13
Nodes (15): abyssal_engine_vertex_format, ABYSSAL_VERTEX_FORMAT_COUNT, ABYSSAL_VERTEX_FORMAT_FLOAT32, ABYSSAL_VERTEX_FORMAT_FLOAT32X2, ABYSSAL_VERTEX_FORMAT_FLOAT32X3, ABYSSAL_VERTEX_FORMAT_FLOAT32X4, ABYSSAL_VERTEX_FORMAT_SINT32, ABYSSAL_VERTEX_FORMAT_SINT32X2 (+7 more)

### Community 69 - "resource_stats"
Cohesion: 0.10
Nodes (20): resource_stats, cpu_bytes, degraded, failed, gpu_bytes, loaded, loading, loads_completed (+12 more)

### Community 70 - "abyssal_engine_destroy_graphics_pipeline"
Cohesion: 0.34
Nodes (15): abyssal_engine_destroy_graphics_pipeline(), app_shutdown(), main(), released(), test_device_waits(), test_failed_submit(), test_in_flight(), test_inside_pass() (+7 more)

### Community 71 - "vulkan_binding.c"
Cohesion: 0.17
Nodes (11): renderer_binding_set_allocate(), renderer_binding_set_write(), renderer_cmd_bind_binding_set(), renderer_descriptor_pool_create(), renderer_get_device_caps(), renderer_release_binding_set(), renderer_release_descriptor_pool(), renderer_release_set_layout() (+3 more)

### Community 72 - "renderer_device.c"
Cohesion: 0.08
Nodes (42): allocateFrameSlotCommandBuffers(), checkDeviceExtensionSupport(), createCommandPool(), createDeviceSyncObjects(), createLogicalDeviceWithQueues(), createRequiredDeviceQueueCreateInfoArray(), createVkDeviceCreateInfo(), destroyDeviceQueueCreateInfoArray() (+34 more)

### Community 73 - "004_test_cario_freetype.cpp"
Cohesion: 0.10
Nodes (8): "000.000: All test cases reside in other .cpp files (empty)", "001.000: Factorials of 1 and higher are computed (pass)", Factorial(), "003.001: Read PNG file (pass)", "004.001: String array are computed (pass)", "004.002: Harfbuzz test", "004.003: Harfbuzz resize", "005.001: Read PNG file (pass)"

### Community 74 - "vulkan_pipeline_layout.c"
Cohesion: 0.14
Nodes (14): vulkan_set_layout_handle(), pipeline_layout_object_create(), set_layout_create(), vulkan_descriptor_type(), vulkan_pipeline_layout, vulkan_pipeline_layout_create(), vulkan_pipeline_layout_create_shared(), vulkan_pipeline_layout_destroy() (+6 more)

### Community 75 - "resource_placeholder_table"
Cohesion: 0.21
Nodes (13): resource_placeholder, cpu_bytes, gpu_bytes, payload, resource_placeholder_table, count, items, type (+5 more)

### Community 76 - "renderer_instance.c"
Cohesion: 0.19
Nodes (20): checkValidationLayerSupport(), createVkApplicationInfo(), createVkDebugReportCallbackCreateInfoEXT(), createVkInstanceCreateInfo(), freeStringArray(), _initVkApplicationInfo(), initVkDebugReportCallbackCreateInfoEXT(), _initVkInstanceCreateInfo() (+12 more)

### Community 77 - "051_test_s7_passes.c"
Cohesion: 0.27
Nodes (8): create_inject_rt(), test_backend_pass_refusal(), test_backend_texture_refusal(), test_failure_injection(), test_host_alloc_pass_cache(), test_host_alloc_sweep_rt_create(), world_close(), world_open()

### Community 78 - "renderer_pipelines.c"
Cohesion: 0.26
Nodes (13): graphics_pipeline_color_format(), buildPipeline(), linkPipeline(), renderer_add_pipeline(), renderer_pipeline_is_built(), renderer_pipeline_status(), renderer_release_pipeline(), renderer_take_pipeline_failure() (+5 more)

### Community 79 - "abyssal_engine_compare_op"
Cohesion: 0.14
Nodes (14): abyssal_engine_compare_op, ABYSSAL_COMPARE_OP_ALWAYS, ABYSSAL_COMPARE_OP_COUNT, ABYSSAL_COMPARE_OP_EQUAL, ABYSSAL_COMPARE_OP_GREATER, ABYSSAL_COMPARE_OP_GREATER_OR_EQUAL, ABYSSAL_COMPARE_OP_LESS, ABYSSAL_COMPARE_OP_LESS_OR_EQUAL (+6 more)

### Community 80 - "AbyssalThreadsDatas"
Cohesion: 0.15
Nodes (19): AbyssalReturnInfo, AbyssalThreadsDatas, threadsManager, AbyssalThreadsManager, clean, initialize, run, shutdown (+11 more)

### Community 81 - "022_test_pipeline_layout_description.c"
Cohesion: 0.07
Nodes (72): graphics_pipeline_attachments_validate(), graphics_pipeline_desc_validate(), binding_check(), descriptor_groups_within(), pipeline_layout_check, pipeline_layout_check_limits(), pipeline_layout_check_status(), pipeline_layout_desc_check() (+64 more)

### Community 82 - "gpu_selection.c"
Cohesion: 0.26
Nodes (9): GpuDescription, GpuSelection, gpuSelectionFind(), gpuSelectionInstanceOf(), gpuSelectionIsRequested(), gpuSelectionParseId(), parseHexField(), main() (+1 more)

### Community 83 - "abyssal_engine_blend_factor"
Cohesion: 0.15
Nodes (13): abyssal_engine_blend_factor, ABYSSAL_BLEND_FACTOR_COUNT, ABYSSAL_BLEND_FACTOR_DST_ALPHA, ABYSSAL_BLEND_FACTOR_DST_COLOR, ABYSSAL_BLEND_FACTOR_ONE, ABYSSAL_BLEND_FACTOR_ONE_MINUS_DST_ALPHA, ABYSSAL_BLEND_FACTOR_ONE_MINUS_DST_COLOR, ABYSSAL_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA (+5 more)

### Community 84 - "renderer_binding_set_allocate"
Cohesion: 0.17
Nodes (9): fake_binding_set_writes(), renderer_binding_set_allocate(), renderer_binding_set_write(), renderer_descriptor_pool_create(), renderer_release_binding_set(), renderer_release_descriptor_pool(), renderer_release_set_layout(), renderer_set_layout_ensure() (+1 more)

### Community 85 - "run_gate.sh"
Cohesion: 0.46
Nodes (12): cmake_log_counts(), count(), fail(), gpu_preflight(), lane_checks(), lane_cmake(), lane_make(), lane_result() (+4 more)

### Community 86 - "abyssal_engine_binding_set_desc"
Cohesion: 0.17
Nodes (12): abyssal_engine_binding_set_desc, debug_name, entries, entry_count, layout, pipeline, set_index, updatable (+4 more)

### Community 87 - "abyssal_engine_mesh_asset"
Cohesion: 0.18
Nodes (11): abyssal_engine_mesh_asset, index_buffer, index_count, index_type, vertex_buffer, vertex_count, vertex_stride, abyssal_engine_index_type (+3 more)

### Community 88 - "vulkan_buffer.c"
Cohesion: 0.27
Nodes (5): usage_flags(), vulkan_buffer_bind(), vulkan_buffer_mapped(), vulkan_buffer_prepare(), vulkan_buffer_release()

### Community 89 - "abyssal_engine_asset_stats"
Cohesion: 0.07
Nodes (18): abyssal_engine_asset_stats, budget_evictions, cache_max_bytes, cached, cached_bytes, evictions, failures, loads (+10 more)

### Community 90 - "abyssal_engine_graphics_pipeline_desc"
Cohesion: 0.18
Nodes (11): abyssal_engine_graphics_pipeline_desc, attachments, layout, shader_count, shaders, state, vertex_input, abyssal_engine_pipeline_attachments_desc (+3 more)

### Community 91 - "abyssal_engine_vertex_input_desc"
Cohesion: 0.20
Nodes (10): abyssal_engine_vertex_attribute_desc, binding, format, location, offset, abyssal_engine_vertex_input_desc, attribute_count, attributes (+2 more)

### Community 92 - "abyssal_engine_color_blend_attachment_state"
Cohesion: 0.22
Nodes (9): abyssal_engine_color_blend_attachment_state, alpha_op, blend_enable, color_op, color_write_mask, dst_alpha_factor, dst_color_factor, src_alpha_factor (+1 more)

### Community 93 - "abyssal_engine_rasterization_state"
Cohesion: 0.22
Nodes (9): abyssal_engine_front_face, ABYSSAL_FRONT_FACE_CLOCKWISE, ABYSSAL_FRONT_FACE_COUNT, ABYSSAL_FRONT_FACE_COUNTER_CLOCKWISE, abyssal_engine_rasterization_state, cull_mode, front_face, polygon_mode (+1 more)

### Community 94 - "abyssal_engine_pipeline_state_desc"
Cohesion: 0.22
Nodes (9): abyssal_engine_multisample_state, sample_count, abyssal_engine_pipeline_state_desc, color_blend_attachment_count, color_blend_attachments, depth, multisample, rasterization (+1 more)

### Community 95 - "abyssal_engine_pipeline_layout_desc"
Cohesion: 0.22
Nodes (9): abyssal_engine_pipeline_layout_desc, push_constant_range_count, push_constant_ranges, set_layout_count, set_layouts, abyssal_engine_push_constant_range, offset, size (+1 more)

### Community 96 - "016_test_frame_alloc.c"
Cohesion: 0.25
Nodes (3): fa_read(), main(), test_counter_sanity()

### Community 97 - "abyssal_engine_mesh_file_header"
Cohesion: 0.25
Nodes (8): abyssal_engine_mesh_file_header, index_count, index_type, magic, reserved, version, vertex_count, vertex_stride

### Community 98 - "abyssal_engine_texture_file_header"
Cohesion: 0.25
Nodes (8): abyssal_engine_texture_file_header, format, height, magic, mip_levels, reserved, version, width

### Community 99 - "sim_find"
Cohesion: 0.25
Nodes (4): sim_allocate(), sim_find(), sim_free(), sim_map()

### Community 100 - "abyssal_engine_frame_skip"
Cohesion: 0.25
Nodes (8): abyssal_engine_frame_skip, ABYSSAL_FRAME_RENDERED, ABYSSAL_FRAME_SKIP_ERROR, ABYSSAL_FRAME_SKIP_HEADLESS, ABYSSAL_FRAME_SKIP_MINIMIZED, ABYSSAL_FRAME_SKIP_NO_SURFACE, ABYSSAL_FRAME_SKIP_NOT_ACQUIRED, ABYSSAL_FRAME_SKIP_SWAPCHAIN_RECREATED

### Community 101 - "abyssal_engine_vertex_binding_desc"
Cohesion: 0.25
Nodes (8): abyssal_engine_vertex_binding_desc, binding, input_rate, stride, abyssal_engine_vertex_input_rate, ABYSSAL_VERTEX_INPUT_RATE_COUNT, ABYSSAL_VERTEX_INPUT_RATE_INSTANCE, ABYSSAL_VERTEX_INPUT_RATE_VERTEX

### Community 102 - "abyssal_engine_resource_kind"
Cohesion: 0.29
Nodes (7): abyssal_engine_resource_kind, ABYSSAL_RESOURCE_BINDING_SET, ABYSSAL_RESOURCE_BUFFER, ABYSSAL_RESOURCE_GRAPHICS_PIPELINE, ABYSSAL_RESOURCE_KIND_COUNT, ABYSSAL_RESOURCE_SAMPLER, ABYSSAL_RESOURCE_TEXTURE

### Community 103 - "abyssal_engine_blend_op"
Cohesion: 0.29
Nodes (7): abyssal_engine_blend_op, ABYSSAL_BLEND_OP_ADD, ABYSSAL_BLEND_OP_COUNT, ABYSSAL_BLEND_OP_MAX, ABYSSAL_BLEND_OP_MIN, ABYSSAL_BLEND_OP_REVERSE_SUBTRACT, ABYSSAL_BLEND_OP_SUBTRACT

### Community 104 - "abyssal_engine_primitive_topology"
Cohesion: 0.29
Nodes (7): abyssal_engine_primitive_topology, ABYSSAL_PRIMITIVE_TOPOLOGY_COUNT, ABYSSAL_PRIMITIVE_TOPOLOGY_LINE_LIST, ABYSSAL_PRIMITIVE_TOPOLOGY_LINE_STRIP, ABYSSAL_PRIMITIVE_TOPOLOGY_POINT_LIST, ABYSSAL_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, ABYSSAL_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP

### Community 106 - "abyssal_engine_cull_mode"
Cohesion: 0.33
Nodes (6): abyssal_engine_cull_mode, ABYSSAL_CULL_MODE_BACK, ABYSSAL_CULL_MODE_COUNT, ABYSSAL_CULL_MODE_FRONT, ABYSSAL_CULL_MODE_FRONT_AND_BACK, ABYSSAL_CULL_MODE_NONE

### Community 107 - "world"
Cohesion: 0.47
Nodes (3): account(), gpu_resources(), gpu_total()

### Community 108 - "abyssal_engine_polygon_mode"
Cohesion: 0.40
Nodes (5): abyssal_engine_polygon_mode, ABYSSAL_POLYGON_MODE_COUNT, ABYSSAL_POLYGON_MODE_FILL, ABYSSAL_POLYGON_MODE_LINE, ABYSSAL_POLYGON_MODE_POINT

### Community 109 - "abyssal_engine_host"
Cohesion: 0.50
Nodes (4): abyssal_engine_host, user, vk_instance_extension_count, vk_instance_extensions

### Community 110 - "abyssal_engine_log_level"
Cohesion: 0.50
Nodes (4): abyssal_engine_log_level, count_log(), world_log(), fake_gpu_log()

### Community 116 - "check_frame_alloc.sh"
Cohesion: 0.70
Nodes (4): check_body(), check_hook_free(), code_lines(), check_frame_alloc.sh script

### Community 118 - "034_test_frame_modes.c"
Cohesion: 0.32
Nodes (4): main(), script_build(), script_faults(), test_modes_equivalent()

### Community 122 - "retire_link"
Cohesion: 0.25
Nodes (9): retire_link, bytes, category, kind, next, queued, serial, free_release() (+1 more)

## Knowledge Gaps
- **661 isolated node(s):** `id`, `ABYSSAL_ASSET_NONE`, `ABYSSAL_ASSET_TEXTURE`, `ABYSSAL_ASSET_MESH`, `ABYSSAL_ASSET_SHADER` (+656 more)
  These have ≤1 connection - possible missing edges. (Counts symbols only; 1043 node(s) total have ≤1 connection when file, concept and rationale nodes are included.)
- **8 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `AbyssalReturnInfo` connect `AbyssalThreadsDatas` to `Engine core & buffer tests`, `Transient ring buffer`, `Resource manager core`, `S7 pipeline & textures`, `renderer_commands.c`, `abyssal_engine`, `renderer_frame.c`, `fake_renderer.c`, `engine_buffers.c`, `engine_process_events`, `AbyssalReturnInfo`, `043_test_texture_sampler_description.c`, `trace_text`, `vulkan_gpu_memory.c`, `renderer`, `vulkan_binding.c`, `renderer_instance.c`, `renderer_pipelines.c`, `renderer_binding_set_allocate`, `return_codes.h`?**
  _High betweenness centrality (0.042) - this node is a cross-community bridge._
- **What connects `id`, `ABYSSAL_ASSET_NONE`, `ABYSSAL_ASSET_TEXTURE` to the rest of the system?**
  _661 weakly-connected nodes found - possible missing edges._
- **Should `Engine core & buffer tests` be split into smaller, more focused modules?**
  _Cohesion score 0.09333333333333334 - nodes in this community are weakly interconnected._
- **Why does `abyssal_engine_status` connect `abyssal_engine_status` to `Engine core & asset API`, `Buffer objects & descriptors`, `Memory infra & allocation`, `Asset registry & dependencies`, `Resource manager core`, `test_swapchain_sized`, `039_test_memory_budget.c`, `Texture staging & upload`, `abyssal_engine`, `renderer_frame.c`, `Vulkan rendering & pass targets`, `Frame serial & retire queue`, `Graphics pipeline create/destroy`, `abyssal_engine_graphics_pipeline`, `engine.h`, `engine.c`, `abyssal_engine_binding_set_entry`, `engine_buffers.c`, `abyssal_engine_frame_stats`, `descriptor_pool_counts`, `059_test_vulkan_faults.c`, `abyssal_engine_frame_info`, `abyssal_engine_destroy_graphics_pipeline`, `051_test_s7_passes.c`, `abyssal_engine_binding_set_desc`, `016_test_frame_alloc.c`?**
  _High betweenness centrality (0.032) - this node is a cross-community bridge._
- **Should `Engine core & asset API` be split into smaller, more focused modules?**
  _Cohesion score 0.14404223227752638 - nodes in this community are weakly interconnected._
- **Why does `abyssal_engine` connect `abyssal_engine` to `Engine core & asset API`, `Buffer objects & descriptors`, `Resource cache & LRU eviction`, `Memory infra & allocation`, `Asset registry & dependencies`, `Resource manager core`, `test_swapchain_sized`, `039_test_memory_budget.c`, `Frame serial & retire queue`, `Graphics pipeline create/destroy`, `abyssal_engine_graphics_pipeline`, `engine.h`, `engine.c`, `abyssal_engine_binding_set_entry`, `engine_buffers.c`, `retire_queue`, `descriptor_pool_counts`, `abyssal_engine_status`, `abyssal_engine_destroy_graphics_pipeline`, `abyssal_engine_binding_set_desc`?**
  _High betweenness centrality (0.027) - this node is a cross-community bridge._
- **Should `Buffer objects & descriptors` be split into smaller, more focused modules?**
  _Cohesion score 0.11833855799373041 - nodes in this community are weakly interconnected._