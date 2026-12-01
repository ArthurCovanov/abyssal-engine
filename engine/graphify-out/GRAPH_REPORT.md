# Graph Report - engine  (2026-12-01)

## Corpus Check
- cluster-only mode — file stats not available

## Summary
- 3492 nodes · 12305 edges · 131 communities (123 shown, 8 thin omitted)
- Extraction: 74% EXTRACTED · 26% INFERRED · 0% AMBIGUOUS · INFERRED: 3193 edges (avg confidence: 0.85)
- Token cost: 0 input · 0 output

## Graph Freshness
- Built from commit: `e6df7eef`
- Run `git rev-parse HEAD` and compare to check if the graph is stale.
- Run `graphify update .` after code changes (no API cost).

## Community Hubs (Navigation)
- Engine core & buffer tests
- Engine core & asset API
- Buffer objects & descriptors
- Resource cache & LRU eviction
- S6 pipeline & binding sets
- S6 pipeline & test apps
- Event queue & timing
- Transient ring buffer
- Memory infra & allocation
- Asset registry & dependencies
- Render pass & targets
- abyssal_engine_color_target
- Resource manager core
- Asset load & release
- Command & index buffers
- Engine API & bindings headers
- 027_test_graphics_pipeline_description.c
- Asset engine & types
- S7 pipeline & textures
- Exceptions
- Vertex input & Vulkan pipeline
- Memory category stats
- Texture staging & upload
- Binding set materialize
- Resource pool
- GPU memory allocation
- Vulkan rendering & pass targets
- Mesh & texture decode/destroy
- GPU alloc test & tuning
- resource_handle
- Graphics pipeline & bindings
- Renderer binding set
- Frame serial & retire queue
- Binding set entries
- Graphics pipeline create/destroy
- abyssal_engine_graphics_pipeline
- abyssal_engine_pass_begin
- command_encoder.c
- engine.c
- set_layout_key
- fake_renderer.c
- abyssal_engine_binding_set_entry
- abyssal_engine
- vulkan_texture.c
- abyssal_engine_sampler_desc
- 020_test_posix_file_system.c
- 037_test_gpu_alloc.c
- engine_buffers.c
- abyssal_engine_vertex_input_desc
- 024_test_vulkan_vertex_input.c
- graphics_pipeline_desc_validate
- VulkanDatas
- 057_test_submit_serials.c
- vulkan_pipeline_state
- AbyssalReturnInfo
- 043_test_texture_sampler_description.c
- trace_text
- vulkan_gpu_memory.c
- engine_core_init
- descriptor_pool_counts
- abyssal_engine_frame_stats
- renderer
- abyssal_engine_status
- engine_memory_free
- engine_log
- abyssal_engine_texture_desc
- abyssal_engine_memory_failure
- abyssal_engine_vertex_format
- DestroyDebugReportCallbackEXT
- resource_stats
- abyssal_engine_destroy_graphics_pipeline
- vulkan_binding.c
- 031_test_vulkan_version.c
- 004_test_cario_freetype.cpp
- vulkan_pipeline_layout.c
- abyssal_engine_event_type
- _initVulkanDatas
- abyssal_engine_rasterization_state
- abyssal_engine_format
- renderer_init
- AbyssalThreadsDatas
- 022_test_pipeline_layout_description.c
- gpu_selection.c
- abyssal_engine_compare_op
- begin_targets
- abyssal_engine_blend_factor
- 021_test_shader_description.c
- abyssal_engine_address_mode
- vulkan_buffer.c
- frame_serial_destroy_serial
- abyssal_engine_frame_info
- pipeline_state_description.c
- abyssal_engine_buffer_desc
- resource_font
- abyssal_engine_color_blend_attachment_state
- abyssal_engine_pipeline_state_desc
- abyssal_engine_texture_region
- texture_device_caps
- sim_find
- abyssal_engine_frame_skip
- abyssal_engine_memory_config
- abyssal_engine_mesh_file_header
- abyssal_engine_texture_file_header
- command_encoder_init
- abyssal_engine_blend_op
- abyssal_engine_primitive_topology
- abyssal_engine_resource_kind
- 025_test_pipeline_state_description.c
- renderer_cmd_texture_upload
- 049_test_pass_description.c
- spirv_module.h
- abyssal_engine_asset_config
- abyssal_engine_polygon_mode
- pass_target_info
- check_frame_alloc.sh
- build_win.sh
- 034_test_frame_modes.c
- abyssal_engine_descriptor_type
- launch.sh
- asset_texture_file
- free_release
- pipeline_layout_limits
- check_glfw_free.sh
- abyssal_engine_audio_asset
- renderer_texture_prepare
- marks_now
- abyssal_engine_host
- abyssal_engine_texture_size_mode
- c_utils (link)

## God Nodes (most connected - your core abstractions)
1. `abyssal_engine` - 237 edges
2. `abyssal_engine_status` - 201 edges
3. `AbyssalReturnCode` - 80 edges
4. `resource_manager` - 67 edges
5. `AbyssalReturnInfo` - 63 edges
6. `resource_loader_ctx` - 50 edges
7. `abyssal_engine_destroy()` - 49 edges
8. `abyssal_engine_pass_begin()` - 47 edges
9. `abyssal_engine_create_graphics_pipeline()` - 45 edges
10. `abyssal_engine_pass_end()` - 45 edges

## Surprising Connections (you probably didn't know these)
- `test_limits_and_policies()` --calls--> `asset_id_from_path()`  [INFERRED]
  tst/018_test_resource_manager.c → src/resources/registry/asset_registry.c
- `test_limits_and_policies()` --calls--> `asset_registry_declare()`  [INFERRED]
  tst/018_test_resource_manager.c → src/resources/registry/asset_registry.c
- `test_undeclared_dependency_id()` --calls--> `asset_registry_declare()`  [INFERRED]
  tst/018_test_resource_manager.c → src/resources/registry/asset_registry.c
- `test_scan_and_load()` --calls--> `asset_registry_find_path()`  [INFERRED]
  tst/020_test_posix_file_system.c → src/resources/registry/asset_registry.c
- `test_manifest_dependencies()` --calls--> `asset_registry_parse_manifest()`  [INFERRED]
  tst/018_test_resource_manager.c → src/resources/registry/asset_registry.c

## Import Cycles
- None detected.

## Communities (131 total, 8 thin omitted)

### Community 0 - "Engine core & buffer tests"
Cohesion: 0.05
Nodes (97): file_system, user, resource_manager_config, allocator, cache_max_cpu_bytes, cache_max_gpu_bytes, cache_ttl_ns, dependency_failure_fails_parent (+89 more)

### Community 1 - "Engine core & asset API"
Cohesion: 0.08
Nodes (61): abyssal_engine_asset_stats, budget_evictions, cache_max_bytes, cached, cached_bytes, evictions, failures, loads (+53 more)

### Community 2 - "Buffer objects & descriptors"
Cohesion: 0.12
Nodes (49): abyssal_engine_create_binding_set(), abyssal_engine_create_texture(), abyssal_engine_destroy_binding_set(), abyssal_engine_destroy_sampler(), abyssal_engine_destroy_texture(), abyssal_engine_get_memory_stats(), account(), aniso_equal() (+41 more)

### Community 3 - "Resource cache & LRU eviction"
Cohesion: 0.05
Nodes (76): abyssal_engine_request_quit(), abyssal_engine_step_info, index, input_count, inputs, step_ns, engine_memory_carve(), engine_timing_init() (+68 more)

### Community 4 - "S6 pipeline & binding sets"
Cohesion: 0.05
Nodes (72): aligned_head(), audio_decode(), audio_destroy(), bridge_log(), bridge_read(), mesh_decode(), mesh_destroy(), mesh_destroy_cpu() (+64 more)

### Community 5 - "S6 pipeline & test apps"
Cohesion: 0.08
Nodes (66): add_saturated(), align_up(), note_refusal(), power_of_two_at_least(), transient_ring, alignment, transient_ring_alloc(), transient_ring_begin_frame() (+58 more)

### Community 6 - "Event queue & timing"
Cohesion: 0.17
Nodes (34): engine_memory_set_budget(), commit_bytes(), fits(), memory_accounting_init(), memory_budget_limits(), memory_cancel(), memory_commit(), memory_commit_forced() (+26 more)

### Community 7 - "Transient ring buffer"
Cohesion: 0.11
Nodes (42): engine_assets_reclaim(), engine_assets_unload_unused(), cache_dimension_evictable(), cache_lru_add(), cache_over_budget(), resource_cache_bytes(), resource_cache_entry_destroy(), resource_cache_evict() (+34 more)

### Community 8 - "Memory infra & allocation"
Cohesion: 0.11
Nodes (48): allocate_set(), engine_bindings_commit_ring_users(), engine_bindings_materialize_pending(), engine_bindings_prepare_ring_users(), engine_bindings_rewrite_render_targets(), engine_bindings_teardown(), engine_core_binding_set_status(), engine_core_create_binding_set() (+40 more)

### Community 9 - "Asset registry & dependencies"
Cohesion: 0.09
Nodes (53): abyssal_engine_config_init(), abyssal_engine_create(), abyssal_engine_event, data, device, timestamp_ns, abyssal_engine_frame(), abyssal_engine_frame_acquire() (+45 more)

### Community 10 - "Render pass & targets"
Cohesion: 0.06
Nodes (56): abyssal_engine_allocator, user, abyssal_engine_app, user, abyssal_engine_config, allocator, api_version, app (+48 more)

### Community 11 - "abyssal_engine_color_target"
Cohesion: 0.09
Nodes (21): abyssal_engine_color_target, clear, load, store, texture, abyssal_engine_depth_target, clear_depth, clear_stencil (+13 more)

### Community 12 - "Resource manager core"
Cohesion: 0.11
Nodes (53): abyssal_engine_create_graphics_pipeline(), abyssal_engine_destroy(), abyssal_engine_graphics_pipeline_desc, attachments, layout, shader_count, shaders, state (+45 more)

### Community 13 - "Asset load & release"
Cohesion: 0.14
Nodes (3): abyssal_engine_color_format, abyssal_engine_pad_axis, abyssal_engine_pad_button

### Community 14 - "Command & index buffers"
Cohesion: 0.08
Nodes (51): resource_audio_pcm, channels, frames, is_placeholder, sample_rate, samples, size, resource_image (+43 more)

### Community 15 - "Engine API & bindings headers"
Cohesion: 0.07
Nodes (44): engine_assets_create(), register_loaders(), asset_codec_audio(), asset_codec_image(), asset_codec_audio(), asset_codec_image(), codec_none(), codec_none_destroy() (+36 more)

### Community 16 - "027_test_graphics_pipeline_description.c"
Cohesion: 0.08
Nodes (15): graphics_pipeline_color_attachment_count(), limits_check(), pipeline_object_create(), vulkan_graphics_pipeline, vulkan_graphics_pipeline_create(), vulkan_graphics_pipeline_destroy(), layout, pipeline (+7 more)

### Community 17 - "Asset engine & types"
Cohesion: 0.11
Nodes (27): abyssal_engine_descriptor_binding, binding, count, stage_flags, type, abyssal_engine_descriptor_set_layout_desc, binding_count, bindings (+19 more)

### Community 18 - "S7 pipeline & textures"
Cohesion: 0.22
Nodes (51): engine_assets_load(), resource_unload_unused(), manager_copy_error(), resource_error(), resource_handle_equal(), resource_handle_is_set(), resource_is_degraded(), resource_is_ready() (+43 more)

### Community 19 - "Exceptions"
Cohesion: 0.13
Nodes (42): abyssal_engine_texture, id, abyssal_engine_texture_status(), engine_assets_own_texture(), texture_bytes(), engine_core_texture_status(), resolve_target(), texture_store_find() (+34 more)

### Community 20 - "Vertex input & Vulkan pipeline"
Cohesion: 0.20
Nodes (40): abyssal_engine_create_buffer(), abyssal_engine_destroy_buffer(), abyssal_engine_set_memory_budget(), abyssal_engine_set_memory_total_budget(), buffer_desc(), capture_ring(), check_rollback(), empty_frames() (+32 more)

### Community 21 - "Memory category stats"
Cohesion: 0.07
Nodes (30): vulkan_buffer_copy_offset(), linkPipeline(), renderer_add_pipeline(), renderer_buffer_bind_memory(), renderer_buffer_prepare(), renderer_cmd_bind_index_buffer(), renderer_cmd_bind_pipeline(), renderer_cmd_bind_vertex_buffers() (+22 more)

### Community 22 - "Texture staging & upload"
Cohesion: 0.11
Nodes (30): release_layout(), align_size(), set_layout_cache_acquire(), set_layout_cache_add_ref(), set_layout_cache_backend(), set_layout_cache_destroy(), set_layout_cache_entry_of_link(), set_layout_cache_init() (+22 more)

### Community 23 - "Binding set materialize"
Cohesion: 0.17
Nodes (33): abyssal_engine_buffer_status(), abyssal_engine_update_buffer(), account(), backend_of(), buffer_desc(), capture_ring(), empty_frames(), frame_acquire() (+25 more)

### Community 24 - "Resource pool"
Cohesion: 0.04
Nodes (46): abyssal_engine_memory_category_stats, allocations, budget, current, failures, infra_current, infra_peak, overrun_episodes (+38 more)

### Community 25 - "GPU memory allocation"
Cohesion: 0.08
Nodes (12): load_ogg(), playSword(), "005.001: Read PNG file (pass)", "005.001: Do Re Mi Fa Sol La Si", list_audio_devices(), fa_read(), main(), test_counter_sanity() (+4 more)

### Community 26 - "Vulkan rendering & pass targets"
Cohesion: 0.16
Nodes (32): set_layout_cache_for_each(), free_list_append(), grow(), resource_pool_acquire(), resource_pool_defer(), resource_pool_destroy(), resource_pool_handle(), resource_pool_init() (+24 more)

### Community 27 - "Mesh & texture decode/destroy"
Cohesion: 0.09
Nodes (42): abyssal_engine_index_type, ABYSSAL_INDEX_TYPE_COUNT, ABYSSAL_INDEX_TYPE_UINT16, ABYSSAL_INDEX_TYPE_UINT32, abyssal_engine_mesh_asset, index_buffer, index_count, index_type (+34 more)

### Community 28 - "GPU alloc test & tuning"
Cohesion: 0.10
Nodes (19): renderer_pass_end(), create_pass(), get_framebuffer(), get_pass(), grow(), has_stencil(), last_use_of(), load_of() (+11 more)

### Community 29 - "resource_handle"
Cohesion: 0.07
Nodes (47): abyssal_engine_asset, abyssal_engine_asset_bytes(), id, abyssal_engine_retain_asset(), assets_of(), bytes_for(), declare_path(), engine_assets_audio() (+39 more)

### Community 30 - "Graphics pipeline & bindings"
Cohesion: 0.15
Nodes (26): align_up(), allocate_dedicated(), allocate_in_type(), bar_allows(), carve(), create_block(), destroy_block(), fit_existing() (+18 more)

### Community 31 - "Renderer binding set"
Cohesion: 0.14
Nodes (20): abyssal_engine_shader_desc, code, entry_point, size_bytes, stage, abyssal_engine_shader_stage, ABYSSAL_SHADER_STAGE_COMPUTE, ABYSSAL_SHADER_STAGE_COUNT (+12 more)

### Community 32 - "Frame serial & retire queue"
Cohesion: 0.10
Nodes (49): accounting_of(), create_image(), engine_core_create_texture(), engine_core_destroy_texture(), engine_core_update_texture(), engine_textures_materialize_pending(), engine_textures_record_uploads(), name_of() (+41 more)

### Community 33 - "Binding set entries"
Cohesion: 0.09
Nodes (20): checkDeviceExtensionSupport(), chooseSwapExtent(), chooseSwapPresentMode(), chooseSwapSurfaceFormat(), createSwapChain(), createVkSwapchainCreateInfoKHR(), destroySwapChainSupportDetails(), findRequiredQueueFamilyIndicesFromDevice() (+12 more)

### Community 34 - "Graphics pipeline create/destroy"
Cohesion: 0.14
Nodes (25): check_resources(), create_sampler_object(), engine_core_create_sampler(), engine_core_destroy_sampler(), engine_textures_teardown(), release_destroyed_sampler(), retire_sampler(), binding_set_store_refs_alive() (+17 more)

### Community 35 - "abyssal_engine_graphics_pipeline"
Cohesion: 0.13
Nodes (28): abyssal_engine_graphics_pipeline, id, engine_bindings_acquire_pipeline_layouts(), engine_bindings_release_pipeline_layouts(), destroy_live_pipelines(), engine_core_create_pipeline(), engine_core_destroy_pipeline(), engine_core_pipeline_status() (+20 more)

### Community 36 - "abyssal_engine_pass_begin"
Cohesion: 0.29
Nodes (25): abyssal_engine_binding_set, id, abyssal_engine_binding_set_status(), abyssal_engine_cmd_bind_binding_set(), abyssal_engine_cmd_transient_alloc(), abyssal_engine_pass_begin(), abyssal_engine_pass_end(), bind_frame() (+17 more)

### Community 37 - "command_encoder.c"
Cohesion: 0.15
Nodes (23): binding_sets_ok(), command_encoder_bind_binding_set(), command_encoder_bind_index_buffer(), command_encoder_bind_vertex_buffers(), command_encoder_count(), command_encoder_draw(), command_encoder_draw_indexed(), command_encoder_fail() (+15 more)

### Community 38 - "engine.c"
Cohesion: 0.22
Nodes (20): abyssal_engine_acquired_frame, abyssal_engine_cmd, abyssal_engine_cmd_bind_index_buffer(), abyssal_engine_cmd_bind_pipeline(), abyssal_engine_cmd_bind_vertex_buffers(), abyssal_engine_cmd_draw(), abyssal_engine_cmd_draw_indexed(), abyssal_engine_cmd_push_constants() (+12 more)

### Community 39 - "set_layout_key"
Cohesion: 0.11
Nodes (33): range_limits(), binding_buffer_range_check(), binding_device_limits, max_storage_range, max_uniform_range, min_storage_offset_alignment, min_uniform_offset_alignment, binding_dynamic_offset_check() (+25 more)

### Community 40 - "fake_renderer.c"
Cohesion: 0.08
Nodes (17): fake_binding_set_writes(), fake_gpu_create_surface(), renderer_binding_set_allocate(), renderer_binding_set_write(), renderer_buffer_copy_offset(), renderer_buffer_mapped(), renderer_descriptor_pool_create(), renderer_get_gpu_memory_counters() (+9 more)

### Community 41 - "abyssal_engine_binding_set_entry"
Cohesion: 0.12
Nodes (16): abyssal_engine_binding_set_desc, debug_name, entries, entry_count, layout, pipeline, set_index, updatable (+8 more)

### Community 42 - "abyssal_engine"
Cohesion: 0.14
Nodes (38): abyssal_engine, abyssal_engine_memory_reclaimer, engine_core_create(), engine_core_destroy(), engine_core_release(), engine_fail(), engine_log(), engine_process_events() (+30 more)

### Community 43 - "vulkan_texture.c"
Cohesion: 0.18
Nodes (12): image_barrier(), image_barrier_aspect(), layout_scope(), level_extent(), read_level(), renderer_cmd_texture_initialize(), renderer_cmd_texture_upload(), renderer_release_sampler() (+4 more)

### Community 44 - "abyssal_engine_sampler_desc"
Cohesion: 0.10
Nodes (21): abyssal_engine_mipmap_mode, ABYSSAL_MIPMAP_MODE_COUNT, ABYSSAL_MIPMAP_MODE_LINEAR, ABYSSAL_MIPMAP_MODE_NEAREST, abyssal_engine_sampler_desc, address_u, address_v, address_w (+13 more)

### Community 45 - "020_test_posix_file_system.c"
Cohesion: 0.12
Nodes (22): file_system_visit_fn, posix_file_system, posix_file_system_init(), outstanding, root, posix_file_system_vtable(), posix_fs_join(), posix_fs_list() (+14 more)

### Community 46 - "037_test_gpu_alloc.c"
Cohesion: 0.17
Nodes (27): engine_tuning_defaults(), gpu_alloc_destroy(), add_heap(), add_type(), chosen(), fingerprint(), fixture_balanced_free(), fixture_free() (+19 more)

### Community 47 - "engine_buffers.c"
Cohesion: 0.08
Nodes (57): abyssal_engine_buffer, id, buffer_bytes(), engine_assets_own_buffer(), mark_buffer_owned(), check_buffer_entry(), accounting_of(), engine_buffers_materialize_pending() (+49 more)

### Community 48 - "abyssal_engine_vertex_input_desc"
Cohesion: 0.12
Nodes (27): abyssal_engine_vertex_binding_desc, binding, input_rate, stride, abyssal_engine_vertex_input_desc, attribute_count, attributes, binding_count (+19 more)

### Community 49 - "024_test_vulkan_vertex_input.c"
Cohesion: 0.11
Nodes (22): vertex_input_limits, max_attribute_offset, max_attributes, max_binding_stride, max_bindings, vulkan_vertex_format(), vulkan_vertex_input, attribute_count (+14 more)

### Community 50 - "graphics_pipeline_desc_validate"
Cohesion: 0.48
Nodes (7): graphics_pipeline_attachments_validate(), graphics_pipeline_desc_validate(), pipeline_layout_check_status(), shader_check, shader_check_status(), vertex_input_check_status(), test_desc_validate()

### Community 51 - "VulkanDatas"
Cohesion: 0.11
Nodes (44): accountSwapchainImages(), allocateFrameSlotCommandBuffers(), buildPipeline(), createCommandPool(), createDeviceLevelObjects(), createDeviceSyncObjects(), createFramebuffers(), createImageViews() (+36 more)

### Community 52 - "057_test_submit_serials.c"
Cohesion: 0.26
Nodes (20): submit_serials_device_idle(), submit_serials_image_wait(), submit_serials_init(), submit_serials_is_complete(), submit_serials_pending(), submit_serials_slot_signalled(), submit_serials_submit(), recreateInFlightFenceSignaled() (+12 more)

### Community 53 - "vulkan_pipeline_state"
Cohesion: 0.11
Nodes (17): blend_attachment_translate(), vulkan_pipeline_color_blend_state(), vulkan_pipeline_state, color_blend_attachment_count, color_blend_attachments, depth_stencil, input_assembly, multisample (+9 more)

### Community 54 - "AbyssalReturnInfo"
Cohesion: 0.11
Nodes (23): abyssal_engine_gpu, device_id, name, vendor_id, AbyssalAudioDatas, audioEngine, AbyssalAudioEngine, clean (+15 more)

### Community 55 - "043_test_texture_sampler_description.c"
Cohesion: 0.24
Nodes (21): sampler_desc_validate(), main(), samp_ok(), test_bytes(), test_depth(), test_full_mip_count(), test_level_extent(), test_mip_count() (+13 more)

### Community 56 - "trace_text"
Cohesion: 0.18
Nodes (27): build_pipeline(), renderer_add_pipeline(), renderer_buffer_bind_memory(), renderer_buffer_prepare(), renderer_cmd_bind_binding_set(), renderer_cmd_bind_index_buffer(), renderer_cmd_bind_pipeline(), renderer_cmd_bind_vertex_buffers() (+19 more)

### Community 57 - "vulkan_gpu_memory.c"
Cohesion: 0.10
Nodes (10): gpu_alloc_init(), backend_allocate(), backend_free(), backend_map(), buffer_of(), image_of(), memory_of(), vulkan_gpu_memory_init() (+2 more)

### Community 58 - "engine_core_init"
Cohesion: 0.21
Nodes (17): engine_buffers_init(), engine_core_init(), engine_textures_init(), engine_transient_init(), renderer_buffer_size(), renderer_pipeline_size(), release_head(), retire_queue_collect() (+9 more)

### Community 59 - "descriptor_pool_counts"
Cohesion: 0.19
Nodes (20): destroy_pool(), pool_backend(), pool_give(), pool_take(), descriptor_pool_counts, descriptors, sets, descriptor_pool_fits() (+12 more)

### Community 60 - "abyssal_engine_frame_stats"
Cohesion: 0.09
Nodes (23): abyssal_engine_frame_stats, alpha, command_error, command_error_index, commands, events_dropped, events_received, failed_pipeline (+15 more)

### Community 61 - "renderer"
Cohesion: 0.14
Nodes (21): build_swapchain(), drop_swapchain_bytes(), renderer_cmd_upload_finish(), renderer_create_resources(), renderer_destroy_resources(), renderer_frame_acquire(), renderer_frame_end(), renderer_frame_slot() (+13 more)

### Community 62 - "abyssal_engine_status"
Cohesion: 0.22
Nodes (25): abyssal_engine_add_memory_reclaimer(), abyssal_engine_asset_audio(), abyssal_engine_asset_mesh(), abyssal_engine_create_sampler(), abyssal_engine_get_asset_stats(), abyssal_engine_last_memory_failure(), abyssal_engine_list_gpus(), abyssal_engine_remove_memory_reclaimer() (+17 more)

### Community 63 - "engine_memory_free"
Cohesion: 0.14
Nodes (18): bridge_alloc(), bridge_release(), allocate_reserved(), engine_memory_account_infra(), engine_memory_alloc(), engine_memory_alloc_infra(), engine_memory_free(), engine_memory_free_infra() (+10 more)

### Community 64 - "engine_log"
Cohesion: 0.16
Nodes (20): engine_buffers_sync_dynamic(), accounting_of(), backend_of(), create_buffer(), engine_core_reserve_transient(), engine_transient_budget_changed(), engine_transient_frame_begin(), engine_transient_frame_stats() (+12 more)

### Community 65 - "abyssal_engine_texture_desc"
Cohesion: 0.15
Nodes (22): abyssal_engine_texture_desc, debug_name, format, generate_mips, height, initial_data, mip_levels, size_mode (+14 more)

### Community 66 - "abyssal_engine_memory_failure"
Cohesion: 0.09
Nodes (22): abyssal_engine_memory_category, ABYSSAL_MEMORY_AUDIO, ABYSSAL_MEMORY_CATEGORY_COUNT, ABYSSAL_MEMORY_GPU, ABYSSAL_MEMORY_HOST, ABYSSAL_MEMORY_STAGING, abyssal_engine_memory_failure, budget (+14 more)

### Community 67 - "abyssal_engine_vertex_format"
Cohesion: 0.10
Nodes (20): abyssal_engine_vertex_attribute_desc, binding, format, location, offset, abyssal_engine_vertex_format, ABYSSAL_VERTEX_FORMAT_COUNT, ABYSSAL_VERTEX_FORMAT_FLOAT32 (+12 more)

### Community 69 - "resource_stats"
Cohesion: 0.10
Nodes (20): resource_stats, cpu_bytes, degraded, failed, gpu_bytes, loaded, loading, loads_completed (+12 more)

### Community 70 - "abyssal_engine_destroy_graphics_pipeline"
Cohesion: 0.37
Nodes (14): abyssal_engine_destroy_graphics_pipeline(), main(), released(), test_device_waits(), test_failed_submit(), test_in_flight(), test_inside_pass(), test_minimized() (+6 more)

### Community 71 - "vulkan_binding.c"
Cohesion: 0.15
Nodes (16): engine_bindings_init(), renderer_binding_set_allocate(), renderer_binding_set_size(), renderer_binding_set_write(), renderer_buffer_copy_offset(), renderer_cmd_bind_binding_set(), renderer_descriptor_pool_create(), renderer_descriptor_pool_size() (+8 more)

### Community 72 - "031_test_vulkan_version.c"
Cohesion: 0.22
Nodes (14): major_minor(), vulkan_extensions_missing(), vulkan_version_effective(), vulkan_version_instance_request(), vulkan_version_supported(), decide(), extension(), main() (+6 more)

### Community 73 - "004_test_cario_freetype.cpp"
Cohesion: 0.12
Nodes (7): "000.000: All test cases reside in other .cpp files (empty)", "001.000: Factorials of 1 and higher are computed (pass)", Factorial(), "003.001: Read PNG file (pass)", "004.001: String array are computed (pass)", "004.002: Harfbuzz test", "004.003: Harfbuzz resize"

### Community 74 - "vulkan_pipeline_layout.c"
Cohesion: 0.16
Nodes (13): vulkan_set_layout_handle(), pipeline_layout_object_create(), set_layout_create(), vulkan_descriptor_type(), vulkan_pipeline_layout, vulkan_pipeline_layout_create(), vulkan_pipeline_layout_create_shared(), vulkan_pipeline_layout_destroy() (+5 more)

### Community 75 - "abyssal_engine_event_type"
Cohesion: 0.12
Nodes (17): abyssal_engine_event_type, ABYSSAL_EV_GAMEPAD_AXIS, ABYSSAL_EV_GAMEPAD_BUTTON_DOWN, ABYSSAL_EV_GAMEPAD_BUTTON_UP, ABYSSAL_EV_GAMEPAD_CONNECTED, ABYSSAL_EV_GAMEPAD_DISCONNECTED, ABYSSAL_EV_KEY_DOWN, ABYSSAL_EV_KEY_UP (+9 more)

### Community 76 - "_initVulkanDatas"
Cohesion: 0.13
Nodes (19): debugCallback, vkuGetInstanceLayerProperties, checkValidationLayerSupport(), createVkApplicationInfo(), createVkDebugReportCallbackCreateInfoEXT(), createVkInstanceCreateInfo(), freeRequiredStringArray(), freeStringArray() (+11 more)

### Community 77 - "abyssal_engine_rasterization_state"
Cohesion: 0.13
Nodes (15): abyssal_engine_cull_mode, ABYSSAL_CULL_MODE_BACK, ABYSSAL_CULL_MODE_COUNT, ABYSSAL_CULL_MODE_FRONT, ABYSSAL_CULL_MODE_FRONT_AND_BACK, ABYSSAL_CULL_MODE_NONE, abyssal_engine_front_face, ABYSSAL_FRONT_FACE_CLOCKWISE (+7 more)

### Community 78 - "abyssal_engine_format"
Cohesion: 0.11
Nodes (20): abyssal_engine_format, ABYSSAL_FORMAT_BGRA8_SRGB, ABYSSAL_FORMAT_BGRA8_UNORM, ABYSSAL_FORMAT_COUNT, ABYSSAL_FORMAT_D16_UNORM, ABYSSAL_FORMAT_D24_UNORM_S8_UINT, ABYSSAL_FORMAT_D32_FLOAT, ABYSSAL_FORMAT_R32_FLOAT (+12 more)

### Community 79 - "renderer_init"
Cohesion: 0.25
Nodes (8): CreateDebugReportCallbackEXT, vkuGetResultSignification, on_surface_created(), createInstance(), negotiateInstanceVersion(), renderer_init(), renderer_is_initialized(), setupDebugCallback()

### Community 80 - "AbyssalThreadsDatas"
Cohesion: 0.21
Nodes (13): AbyssalThreadsDatas, threadsManager, AbyssalThreadsManager, clean, initialize, run, shutdown, abyssalThreadsManagerClean() (+5 more)

### Community 81 - "022_test_pipeline_layout_description.c"
Cohesion: 0.31
Nodes (18): pipeline_layout_desc_check(), bind(), limits_generous(), main(), stage_bit(), test_bad_ranges(), test_bad_stages(), test_bindings_and_types() (+10 more)

### Community 82 - "gpu_selection.c"
Cohesion: 0.23
Nodes (11): vkuGetPhysicalDevices, GpuDescription, GpuSelection, gpuSelectionFind(), gpuSelectionInstanceOf(), gpuSelectionIsRequested(), gpuSelectionParseId(), parseHexField() (+3 more)

### Community 83 - "abyssal_engine_compare_op"
Cohesion: 0.14
Nodes (14): abyssal_engine_compare_op, ABYSSAL_COMPARE_OP_ALWAYS, ABYSSAL_COMPARE_OP_COUNT, ABYSSAL_COMPARE_OP_EQUAL, ABYSSAL_COMPARE_OP_GREATER, ABYSSAL_COMPARE_OP_GREATER_OR_EQUAL, ABYSSAL_COMPARE_OP_LESS, ABYSSAL_COMPARE_OP_LESS_OR_EQUAL (+6 more)

### Community 84 - "begin_targets"
Cohesion: 0.23
Nodes (16): abyssal_engine_pass_desc, color_count, colors, depth, begin_targets(), load_valid(), pass_desc_check(), pass_signature_default() (+8 more)

### Community 85 - "abyssal_engine_blend_factor"
Cohesion: 0.15
Nodes (13): abyssal_engine_blend_factor, ABYSSAL_BLEND_FACTOR_COUNT, ABYSSAL_BLEND_FACTOR_DST_ALPHA, ABYSSAL_BLEND_FACTOR_DST_COLOR, ABYSSAL_BLEND_FACTOR_ONE, ABYSSAL_BLEND_FACTOR_ONE_MINUS_DST_ALPHA, ABYSSAL_BLEND_FACTOR_ONE_MINUS_DST_COLOR, ABYSSAL_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA (+5 more)

### Community 86 - "021_test_shader_description.c"
Cohesion: 0.36
Nodes (12): shader_set_check(), desc_of(), main(), test_bad_code(), test_counts_and_pairs(), test_entry_point_lookup(), test_entry_points(), test_stages() (+4 more)

### Community 87 - "abyssal_engine_address_mode"
Cohesion: 0.13
Nodes (12): abyssal_engine_address_mode, ABYSSAL_ADDRESS_MODE_CLAMP_TO_EDGE, ABYSSAL_ADDRESS_MODE_COUNT, ABYSSAL_ADDRESS_MODE_MIRRORED_REPEAT, ABYSSAL_ADDRESS_MODE_REPEAT, abyssal_engine_filter, ABYSSAL_FILTER_COUNT, ABYSSAL_FILTER_LINEAR (+4 more)

### Community 88 - "vulkan_buffer.c"
Cohesion: 0.18
Nodes (10): gpu_alloc_allocate(), gpu_alloc_free(), usage_flags(), vulkan_buffer_bind(), vulkan_buffer_mapped(), vulkan_buffer_prepare(), vulkan_buffer_release(), vulkan_handle_to_u64() (+2 more)

### Community 90 - "frame_serial_destroy_serial"
Cohesion: 0.45
Nodes (9): complete_without_work(), frame_serial_begin(), frame_serial_destroy_serial(), frame_serial_device_idle(), frame_serial_end(), frame_serial_fences(), frame_serial_init(), frame_serial_submitted() (+1 more)

### Community 91 - "abyssal_engine_frame_info"
Cohesion: 0.13
Nodes (15): abyssal_engine_frame_info, alpha, events_dropped, events_received, first_step_index, frame_dt_ns, frame_index, input_count (+7 more)

### Community 92 - "pipeline_state_description.c"
Cohesion: 0.45
Nodes (10): blend_attachment_check(), blend_factor_valid(), blend_op_valid(), color_blend_check(), depth_check(), flag_valid(), multisample_check(), pipeline_state_check (+2 more)

### Community 93 - "abyssal_engine_buffer_desc"
Cohesion: 0.20
Nodes (10): abyssal_engine_buffer_desc, debug_name, initial_data, size, update_rate, usage, abyssal_engine_update_rate, ABYSSAL_UPDATE_DYNAMIC (+2 more)

### Community 94 - "resource_font"
Cohesion: 0.20
Nodes (10): resource_font, bytes, family_name, is_placeholder, is_scalable, num_faces, num_glyphs, size (+2 more)

### Community 95 - "abyssal_engine_color_blend_attachment_state"
Cohesion: 0.22
Nodes (9): abyssal_engine_color_blend_attachment_state, alpha_op, blend_enable, color_op, color_write_mask, dst_alpha_factor, dst_color_factor, src_alpha_factor (+1 more)

### Community 96 - "abyssal_engine_pipeline_state_desc"
Cohesion: 0.22
Nodes (9): abyssal_engine_multisample_state, sample_count, abyssal_engine_pipeline_state_desc, color_blend_attachment_count, color_blend_attachments, depth, multisample, rasterization (+1 more)

### Community 97 - "abyssal_engine_texture_region"
Cohesion: 0.25
Nodes (9): abyssal_engine_texture_region, height, mip_level, width, x, y, reg(), region_equals() (+1 more)

### Community 98 - "texture_device_caps"
Cohesion: 0.22
Nodes (6): texture_device_caps, format_features, max_dimension_2d, feature_bits(), vulkan_texture_device_caps(), vulkan_texture_format()

### Community 99 - "sim_find"
Cohesion: 0.25
Nodes (4): sim_allocate(), sim_find(), sim_free(), sim_map()

### Community 100 - "abyssal_engine_frame_skip"
Cohesion: 0.25
Nodes (8): abyssal_engine_frame_skip, ABYSSAL_FRAME_RENDERED, ABYSSAL_FRAME_SKIP_ERROR, ABYSSAL_FRAME_SKIP_HEADLESS, ABYSSAL_FRAME_SKIP_MINIMIZED, ABYSSAL_FRAME_SKIP_NO_SURFACE, ABYSSAL_FRAME_SKIP_NOT_ACQUIRED, ABYSSAL_FRAME_SKIP_SWAPCHAIN_RECREATED

### Community 101 - "abyssal_engine_memory_config"
Cohesion: 0.29
Nodes (7): abyssal_engine_memory_config, budget, policy, total_budget, abyssal_engine_memory_policy, ABYSSAL_MEMORY_POLICY_CONTROLLED, ABYSSAL_MEMORY_POLICY_FREE

### Community 102 - "abyssal_engine_mesh_file_header"
Cohesion: 0.25
Nodes (8): abyssal_engine_mesh_file_header, index_count, index_type, magic, reserved, version, vertex_count, vertex_stride

### Community 103 - "abyssal_engine_texture_file_header"
Cohesion: 0.25
Nodes (8): abyssal_engine_texture_file_header, format, height, magic, mip_levels, reserved, version, width

### Community 104 - "command_encoder_init"
Cohesion: 0.29
Nodes (3): clear_buffer_bindings(), command_encoder_init(), command_encoder_open()

### Community 105 - "abyssal_engine_blend_op"
Cohesion: 0.29
Nodes (7): abyssal_engine_blend_op, ABYSSAL_BLEND_OP_ADD, ABYSSAL_BLEND_OP_COUNT, ABYSSAL_BLEND_OP_MAX, ABYSSAL_BLEND_OP_MIN, ABYSSAL_BLEND_OP_REVERSE_SUBTRACT, ABYSSAL_BLEND_OP_SUBTRACT

### Community 106 - "abyssal_engine_primitive_topology"
Cohesion: 0.29
Nodes (7): abyssal_engine_primitive_topology, ABYSSAL_PRIMITIVE_TOPOLOGY_COUNT, ABYSSAL_PRIMITIVE_TOPOLOGY_LINE_LIST, ABYSSAL_PRIMITIVE_TOPOLOGY_LINE_STRIP, ABYSSAL_PRIMITIVE_TOPOLOGY_POINT_LIST, ABYSSAL_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, ABYSSAL_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP

### Community 107 - "abyssal_engine_resource_kind"
Cohesion: 0.29
Nodes (7): abyssal_engine_resource_kind, ABYSSAL_RESOURCE_BINDING_SET, ABYSSAL_RESOURCE_BUFFER, ABYSSAL_RESOURCE_GRAPHICS_PIPELINE, ABYSSAL_RESOURCE_KIND_COUNT, ABYSSAL_RESOURCE_SAMPLER, ABYSSAL_RESOURCE_TEXTURE

### Community 108 - "025_test_pipeline_state_description.c"
Cohesion: 0.48
Nodes (6): pipeline_state_check_status(), main(), test_checking_order(), test_invalid_inputs(), test_status_mapping(), test_valid_inputs()

### Community 109 - "renderer_cmd_texture_upload"
Cohesion: 0.18
Nodes (11): texture_format_texel_size(), texture_region_bytes(), renderer_texture_prepare(), clear_byte(), clear_color_target(), open_target(), renderer_cmd_texture_initialize(), renderer_cmd_texture_upload() (+3 more)

### Community 110 - "049_test_pass_description.c"
Cohesion: 0.44
Nodes (11): pass_desc_is_default(), color_on(), depth_on(), info_swapchain(), info_texture(), main(), test_shape_accepts(), test_shape_refusals() (+3 more)

### Community 111 - "spirv_module.h"
Cohesion: 0.53
Nodes (4): spirv_module_check(), spirv_module_copy(), spirv_module_order, spirv_swap32()

### Community 113 - "abyssal_engine_asset_config"
Cohesion: 0.40
Nodes (5): abyssal_engine_asset_config, cache_max_bytes, source, abyssal_engine_file_source, user

### Community 114 - "abyssal_engine_polygon_mode"
Cohesion: 0.40
Nodes (5): abyssal_engine_polygon_mode, ABYSSAL_POLYGON_MODE_COUNT, ABYSSAL_POLYGON_MODE_FILL, ABYSSAL_POLYGON_MODE_LINE, ABYSSAL_POLYGON_MODE_POINT

### Community 115 - "pass_target_info"
Cohesion: 0.20
Nodes (10): pass_target_info, format, found, height, id, ready, swapchain, unready_status (+2 more)

### Community 116 - "check_frame_alloc.sh"
Cohesion: 0.70
Nodes (4): check_body(), check_hook_free(), code_lines(), check_frame_alloc.sh script

### Community 117 - "build_win.sh"
Cohesion: 0.50
Nodes (3): MSYSTEM, PATH, build_win.sh script

### Community 118 - "034_test_frame_modes.c"
Cohesion: 0.31
Nodes (6): app_update(), hash_bytes(), main(), script_build(), script_faults(), test_modes_equivalent()

### Community 119 - "abyssal_engine_descriptor_type"
Cohesion: 0.22
Nodes (9): abyssal_engine_descriptor_type, ABYSSAL_DESCRIPTOR_COMBINED_IMAGE_SAMPLER, ABYSSAL_DESCRIPTOR_SAMPLED_IMAGE, ABYSSAL_DESCRIPTOR_SAMPLER, ABYSSAL_DESCRIPTOR_STORAGE_BUFFER, ABYSSAL_DESCRIPTOR_STORAGE_IMAGE, ABYSSAL_DESCRIPTOR_TYPE_COUNT, ABYSSAL_DESCRIPTOR_UNIFORM_BUFFER (+1 more)

### Community 121 - "asset_texture_file"
Cohesion: 0.29
Nodes (7): asset_texture_file, format, height, mip_levels, texel_bytes, texels, width

### Community 123 - "pipeline_layout_limits"
Cohesion: 0.33
Nodes (5): pipeline_layout_limits, max_per_layout_descriptors, max_per_stage_descriptors, max_per_stage_resources, vulkan_pipeline_layout_limits()

### Community 125 - "abyssal_engine_audio_asset"
Cohesion: 0.40
Nodes (5): abyssal_engine_audio_asset, channels, frames, sample_rate, samples

### Community 126 - "renderer_texture_prepare"
Cohesion: 0.50
Nodes (3): public_texture_desc(), renderer_get_device_caps(), renderer_texture_prepare()

### Community 128 - "abyssal_engine_host"
Cohesion: 0.50
Nodes (4): abyssal_engine_host, user, vk_instance_extension_count, vk_instance_extensions

### Community 129 - "abyssal_engine_texture_size_mode"
Cohesion: 0.50
Nodes (4): abyssal_engine_texture_size_mode, ABYSSAL_TEXTURE_SIZE_COUNT, ABYSSAL_TEXTURE_SIZE_FIXED, ABYSSAL_TEXTURE_SIZE_SWAPCHAIN

## Knowledge Gaps
- **642 isolated node(s):** `user`, `allocator`, `cache_max_cpu_bytes`, `cache_max_gpu_bytes`, `cache_ttl_ns` (+637 more)
  These have ≤1 connection - possible missing edges. (Counts symbols only; 999 node(s) total have ≤1 connection when file, concept and rationale nodes are included.)
- **8 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `abyssal_engine_status` connect `abyssal_engine_status` to `Engine core & asset API`, `Buffer objects & descriptors`, `Memory infra & allocation`, `Asset registry & dependencies`, `Render pass & targets`, `Resource manager core`, `Asset load & release`, `Engine API & bindings headers`, `S7 pipeline & textures`, `Exceptions`, `Vertex input & Vulkan pipeline`, `Texture staging & upload`, `Binding set materialize`, `GPU memory allocation`, `Vulkan rendering & pass targets`, `Mesh & texture decode/destroy`, `resource_handle`, `Frame serial & retire queue`, `Graphics pipeline create/destroy`, `abyssal_engine_graphics_pipeline`, `abyssal_engine_pass_begin`, `command_encoder.c`, `set_layout_key`, `fake_renderer.c`, `abyssal_engine`, `abyssal_engine_sampler_desc`, `engine_buffers.c`, `graphics_pipeline_desc_validate`, `043_test_texture_sampler_description.c`, `engine_core_init`, `abyssal_engine_frame_stats`, `engine_memory_free`, `engine_log`, `abyssal_engine_texture_desc`, `abyssal_engine_destroy_graphics_pipeline`, `renderer_init`, `begin_targets`, `abyssal_engine_frame_info`, `025_test_pipeline_state_description.c`, `pass_target_info`?**
  _High betweenness centrality (0.087) - this node is a cross-community bridge._
- **What connects `user`, `allocator`, `cache_max_cpu_bytes` to the rest of the system?**
  _642 weakly-connected nodes found - possible missing edges._
- **Should `Engine core & buffer tests` be split into smaller, more focused modules?**
  _Cohesion score 0.05105572862582208 - nodes in this community are weakly interconnected._
- **Why does `abyssal_engine` connect `abyssal_engine` to `Engine core & asset API`, `Buffer objects & descriptors`, `Resource cache & LRU eviction`, `Event queue & timing`, `Transient ring buffer`, `Memory infra & allocation`, `Asset registry & dependencies`, `Render pass & targets`, `Resource manager core`, `Asset load & release`, `Engine API & bindings headers`, `S7 pipeline & textures`, `Exceptions`, `Vertex input & Vulkan pipeline`, `Texture staging & upload`, `Binding set materialize`, `resource_handle`, `Frame serial & retire queue`, `Graphics pipeline create/destroy`, `abyssal_engine_graphics_pipeline`, `abyssal_engine_pass_begin`, `engine.c`, `set_layout_key`, `engine_buffers.c`, `engine_core_init`, `descriptor_pool_counts`, `abyssal_engine_status`, `engine_log`, `abyssal_engine_memory_failure`, `abyssal_engine_destroy_graphics_pipeline`, `vulkan_binding.c`, `renderer_init`, `begin_targets`, `command_encoder_init`, `034_test_frame_modes.c`?**
  _High betweenness centrality (0.075) - this node is a cross-community bridge._
- **Should `Engine core & asset API` be split into smaller, more focused modules?**
  _Cohesion score 0.07747747747747748 - nodes in this community are weakly interconnected._
- **Why does `AbyssalReturnCode` connect `S6 pipeline & binding sets` to `engine_log`, `Engine core & buffer tests`, `Transient ring buffer`, `020_test_posix_file_system.c`, `Command & index buffers`, `Engine API & bindings headers`, `return_codes.h`, `S7 pipeline & textures`, `VulkanDatas`, `AbyssalReturnInfo`, `vulkan_buffer.c`, `trace_text`, `GPU alloc test & tuning`, `resource_handle`?**
  _High betweenness centrality (0.026) - this node is a cross-community bridge._
- **Should `Buffer objects & descriptors` be split into smaller, more focused modules?**
  _Cohesion score 0.12307692307692308 - nodes in this community are weakly interconnected._