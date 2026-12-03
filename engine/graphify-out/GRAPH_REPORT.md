# Graph Report - engine  (2026-12-03)

## Corpus Check
- 245 files · ~346,774 words
- Verdict: corpus is large enough that graph structure adds value.
- Unclassified: 6 file(s) not represented in the graph (top: (none) 2, .ini 1, .bat 1)

## Summary
- 2574 nodes · 7174 edges · 102 communities (95 shown, 7 thin omitted)
- Extraction: 80% EXTRACTED · 20% INFERRED · 0% AMBIGUOUS · INFERRED: 1402 edges (avg confidence: 0.85)
- Token cost: 0 input · 0 output

## Graph Freshness
- Built from commit: `4e798fe6`
- Run `git rev-parse HEAD` and compare to check if the graph is stale.
- Run `graphify update .` after code changes (no API cost).

## Community Hubs (Navigation)
- 062_test_audio.c
- abyssal_engine_asset_type
- audio_mixer.c
- 013_test_core.c
- AbyssalReturnCode
- S6 pipeline & test apps
- memory_accounting.c
- resource_cache.c
- test_binding_slots
- 028_test_memory.c
- engine_audio.c
- abyssal_engine_memory_stats
- engine_bindings.c
- Command & index buffers
- resource_loader
- abyssal_engine_binding_set_entry
- abyssal_engine_config
- 018_test_resource_manager.c
- texture_store_find
- abyssal_engine_buffer_desc
- scenario_binding_sets
- set_layout_key
- engine_textures.c
- AbyssalReturnInfo
- 021_test_shader_description.c
- 029_test_resource_pool.c
- Mesh & texture decode/destroy
- GPU alloc test & tuning
- resource_shader
- 037_test_gpu_alloc.c
- engine_core.c
- texture_store.c
- test_texture_uploads
- Graphics pipeline create/destroy
- abyssal_engine_graphics_pipeline
- config.h
- command_encoder.c
- loader_image.c
- set_layout_key
- abyssal_engine_vertex_input_desc
- pipeline_state_description.c
- renderer_target
- 027_test_graphics_pipeline_description.c
- abyssal_engine_sampler_desc
- loader_audio.c
- pipeline_types.h
- engine_buffers.c
- abyssal_engine_vertex_input_desc
- 024_test_vulkan_vertex_input.c
- abyssal_engine_frame_stats
- abyssal_engine_shader_stage
- abyssal_engine_texture_desc
- vulkan_pipeline_state
- engine_assets.c
- 043_test_texture_sampler_description.c
- abyssal_engine_audio_stats
- raw_audio_codec.c
- retire_queue
- descriptor_pool_counts
- loader_font.c
- 060_test_abi_sizes.c
- abyssal_engine
- abyssal_engine_format
- abyssal_engine_event_type
- abyssal_engine_memory_config
- memory_with
- abyssal_engine_frame_info
- abyssal_engine_vertex_format
- shader_description.c
- abyssal_engine_memory_physical_stats
- pipeline_layout_description.c
- vertex_input_limits
- 004_test_cario_freetype.cpp
- vulkan_pipeline_layout.c
- resource_placeholder_table
- renderer_set_layout_init
- set_layout_entry
- abyssal_engine_compare_op
- 022_test_pipeline_layout_description.c
- gpu_selection.c
- abyssal_engine_blend_factor
- 031_test_vulkan_version.c
- abyssal_engine_descriptor_type
- abyssal_engine_asset_stats
- abyssal_engine_graphics_pipeline_desc
- abyssal_engine_color_blend_attachment_state
- abyssal_engine_rasterization_state
- abyssal_engine_pipeline_state_desc
- memory_types.h
- assets.h
- abyssal_engine_texture_file_header
- abyssal_engine_memory_category_stats
- abyssal_engine_settings
- resource_font
- check_frame_alloc.sh
- build_win.sh
- launch.sh
- check_glfw_free.sh
- abyssal_engine_memory_infra
- spirv_module.h
- abyssal_engine_transient_growth

## God Nodes (most connected - your core abstractions)
1. `abyssal_engine` - 180 edges
2. `abyssal_engine_status` - 145 edges
3. `AbyssalReturnCode` - 54 edges
4. `entry_check()` - 49 edges
5. `resource_loader_ctx` - 49 edges
6. `transient_ring` - 33 edges
7. `fixture_prepare()` - 33 edges
8. `engine_fail()` - 32 edges
9. `engine_memory_free()` - 32 edges
10. `abyssal_engine_memory_stats` - 31 edges

## Surprising Connections (you probably didn't know these)
- `create_engine()` --calls--> `abyssal_engine_config_init()`  [INFERRED]
  tst/060_test_abi_sizes.c → src/api/engine.c
- `world_open()` --calls--> `abyssal_engine_config_init()`  [INFERRED]
  tst/062_test_audio.c → src/api/engine.c
- `world_open()` --calls--> `abyssal_engine_create()`  [INFERRED]
  tst/062_test_audio.c → src/api/engine.c
- `test_frame_state_after_refusal()` --calls--> `abyssal_engine_destroy()`  [INFERRED]
  tst/060_test_abi_sizes.c → src/api/engine.c
- `test_getters()` --calls--> `abyssal_engine_destroy()`  [INFERRED]
  tst/060_test_abi_sizes.c → src/api/engine.c

## Import Cycles
- None detected.

## Communities (102 total, 7 thin omitted)

### Community 0 - "062_test_audio.c"
Cohesion: 0.12
Nodes (42): abyssal_engine_audio_close(), abyssal_engine_audio_get_stats(), abyssal_engine_audio_open(), abyssal_engine_audio_pause(), abyssal_engine_audio_play(), abyssal_engine_audio_resume(), abyssal_engine_audio_set_master_volume(), abyssal_engine_audio_set_pan() (+34 more)

### Community 1 - "abyssal_engine_asset_type"
Cohesion: 0.25
Nodes (8): abyssal_engine_asset_type, ABYSSAL_ASSET_AUDIO, ABYSSAL_ASSET_DATA, ABYSSAL_ASSET_MESH, ABYSSAL_ASSET_NONE, ABYSSAL_ASSET_SHADER, ABYSSAL_ASSET_TEXTURE, ABYSSAL_ASSET_TYPE_COUNT

### Community 2 - "audio_mixer.c"
Cohesion: 0.10
Nodes (47): abyssal_engine_audio_desc, max_voices, reserved, sample_rate, abyssal_engine_audio_stream, align64(), apply_gain(), audio_mixer_done() (+39 more)

### Community 3 - "013_test_core.c"
Cohesion: 0.08
Nodes (56): engine_memory_carve(), engine_timing_init(), engine_update_timing(), engine_event_is_input(), engine_event_queue_clear(), engine_event_queue_init(), engine_event_queue_push(), align_up() (+48 more)

### Community 4 - "AbyssalReturnCode"
Cohesion: 0.11
Nodes (33): audio_decode(), AbyssalReturnCode, asset_is_ogg(), loader_font_build(), loader_font_decode(), loader_font_placeholder(), loader_data_build(), loader_data_decode() (+25 more)

### Community 5 - "S6 pipeline & test apps"
Cohesion: 0.08
Nodes (66): add_saturated(), align_up(), note_refusal(), power_of_two_at_least(), transient_ring, alignment, transient_ring_alloc(), transient_ring_begin_frame() (+58 more)

### Community 6 - "memory_accounting.c"
Cohesion: 0.07
Nodes (63): bridge_alloc(), bridge_release(), engine_assets_create(), accounting_of(), backend_of(), create_buffer(), engine_core_reserve_transient(), engine_transient_budget_changed() (+55 more)

### Community 7 - "resource_cache.c"
Cohesion: 0.21
Nodes (14): cache_dimension_evictable(), cache_lru_add(), cache_over_budget(), resource_cache_entry_destroy(), resource_cache_evict(), resource_cache_lru_remove(), resource_cache_ref_dropped(), resource_list_push_back() (+6 more)

### Community 8 - "test_binding_slots"
Cohesion: 0.18
Nodes (27): engine_bindings_materialize_pending(), engine_bindings_teardown(), engine_core_destroy_binding_set(), name_of(), release_destroyed_set(), retire_binding_set(), align_size(), binding_set_store_defer() (+19 more)

### Community 9 - "028_test_memory.c"
Cohesion: 0.20
Nodes (4): frame_test_count(), frame_test_gpu_new(), frame_test_host(), frame_test_pipeline_init()

### Community 10 - "engine_audio.c"
Cohesion: 0.11
Nodes (35): abyssal_engine_play_desc_init(), abyssal_engine_play_desc, loop, pan, paused, pitch, priority, reserved (+27 more)

### Community 11 - "abyssal_engine_memory_stats"
Cohesion: 0.08
Nodes (26): abyssal_engine_memory_stats, category, descriptor_pools, descriptor_sets, device_memory_allocation_limit, device_memory_allocations, last_overrun_infra, live (+18 more)

### Community 12 - "engine_bindings.c"
Cohesion: 0.19
Nodes (19): allocate_set(), destroy_pool(), engine_bindings_commit_ring_users(), engine_bindings_prepare_ring_users(), engine_bindings_rewrite_render_targets(), engine_core_update_binding_set(), free_set(), materialize_set() (+11 more)

### Community 14 - "Command & index buffers"
Cohesion: 0.08
Nodes (52): resource_audio_pcm, channels, frames, is_placeholder, sample_rate, samples, size, resource_image (+44 more)

### Community 15 - "resource_loader"
Cohesion: 0.12
Nodes (22): asset_codec_audio(), asset_codec_image(), codec_none(), codec_none_decode(), codec_none_destroy(), builtin_loader_at(), resource_register_builtin_loaders(), resource_loader_font() (+14 more)

### Community 16 - "abyssal_engine_binding_set_entry"
Cohesion: 0.09
Nodes (24): abyssal_engine_binding_set_desc, debug_name, entries, entry_count, layout, pipeline, set_index, updatable (+16 more)

### Community 17 - "abyssal_engine_config"
Cohesion: 0.11
Nodes (19): abyssal_engine_config_init(), abyssal_engine_app, user, abyssal_engine_config, allocator, api_version, app, assets (+11 more)

### Community 18 - "018_test_resource_manager.c"
Cohesion: 0.05
Nodes (91): file_system, user, file_system_visit_fn, posix_file_system, posix_file_system_init(), outstanding, root, posix_file_system_vtable() (+83 more)

### Community 19 - "texture_store_find"
Cohesion: 0.15
Nodes (17): abyssal_engine_destroy_texture(), abyssal_engine_texture_status(), abyssal_engine_update_texture(), abyssal_engine_texture, id, abyssal_engine_texture_region, height, mip_level (+9 more)

### Community 20 - "abyssal_engine_buffer_desc"
Cohesion: 0.18
Nodes (10): abyssal_engine_buffer_desc, debug_name, initial_data, size, update_rate, usage, abyssal_engine_update_rate, ABYSSAL_UPDATE_DYNAMIC (+2 more)

### Community 21 - "scenario_binding_sets"
Cohesion: 0.22
Nodes (16): release_layout(), align_size(), set_layout_cache_acquire(), set_layout_cache_add_ref(), set_layout_cache_backend(), set_layout_cache_destroy(), set_layout_cache_entry_of_link(), set_layout_cache_for_each() (+8 more)

### Community 22 - "set_layout_key"
Cohesion: 0.11
Nodes (25): check_resources(), engine_core_create_binding_set(), resolve_layout(), binding_set_store_add(), binding_set_store_build_storage(), binding_entries_check(), set_layout_key, binding_count (+17 more)

### Community 23 - "engine_textures.c"
Cohesion: 0.26
Nodes (15): accounting_of(), create_image(), engine_core_destroy_texture(), engine_textures_materialize_pending(), name_of(), note_device_failure(), public_desc_of(), release_destroyed_texture() (+7 more)

### Community 24 - "AbyssalReturnInfo"
Cohesion: 0.09
Nodes (52): AbyssalReturnInfo, AbyssalThreadsDatas, threadsManager, AbyssalThreadsManager, clean, initialize, run, shutdown (+44 more)

### Community 25 - "021_test_shader_description.c"
Cohesion: 0.36
Nodes (12): shader_set_check(), desc_of(), main(), test_bad_code(), test_counts_and_pairs(), test_entry_point_lookup(), test_entry_points(), test_stages() (+4 more)

### Community 26 - "029_test_resource_pool.c"
Cohesion: 0.20
Nodes (13): bytes_are(), growth_with(), header_of(), main(), memory_with(), same_state(), state_of(), test_allocation_failures() (+5 more)

### Community 27 - "Mesh & texture decode/destroy"
Cohesion: 0.11
Nodes (38): texture_decode(), asset_is_png(), asset_is_raw_texture(), asset_mesh_file, index_bytes, index_count, index_type, indices (+30 more)

### Community 28 - "GPU alloc test & tuning"
Cohesion: 0.10
Nodes (18): create_pass(), get_framebuffer(), get_pass(), grow(), has_stencil(), last_use_of(), load_of(), store_of() (+10 more)

### Community 29 - "resource_shader"
Cohesion: 0.40
Nodes (5): resource_shader, is_placeholder, size_bytes, word_count, words

### Community 30 - "037_test_gpu_alloc.c"
Cohesion: 0.07
Nodes (61): engine_tuning_defaults(), align_up(), allocate_dedicated(), allocate_in_type(), bar_allows(), carve(), create_block(), destroy_block() (+53 more)

### Community 31 - "engine_core.c"
Cohesion: 0.10
Nodes (35): abyssal_engine_destroy(), abyssal_engine_frame_extent(), abyssal_engine_pass_begin(), abyssal_engine_acquired_frame, abyssal_engine_event, data, device, timestamp_ns (+27 more)

### Community 32 - "texture_store.c"
Cohesion: 0.22
Nodes (18): texture_bytes(), texture_finalize(), engine_core_create_texture(), align_size(), release_entry(), texture_store_add(), texture_store_defer(), texture_store_destroy() (+10 more)

### Community 33 - "test_texture_uploads"
Cohesion: 0.21
Nodes (15): engine_textures_record_uploads(), queue_copy(), queue_initialize(), stage_bytes(), stage_pending_copies(), texture_store_free_upload(), texture_store_free_upload_cpu(), texture_store_new_upload() (+7 more)

### Community 34 - "Graphics pipeline create/destroy"
Cohesion: 0.18
Nodes (23): create_sampler_object(), engine_core_create_sampler(), engine_core_destroy_sampler(), engine_textures_teardown(), release_destroyed_sampler(), retire_sampler(), align_size(), release_entry() (+15 more)

### Community 35 - "abyssal_engine_graphics_pipeline"
Cohesion: 0.14
Nodes (25): engine_bindings_acquire_pipeline_layouts(), engine_bindings_release_pipeline_layouts(), destroy_live_pipelines(), engine_core_create_pipeline(), engine_core_destroy_pipeline(), pipeline_backend(), release_destroyed_pipeline(), retire_pipeline() (+17 more)

### Community 36 - "config.h"
Cohesion: 0.13
Nodes (13): abyssal_engine_asset_config, cache_max_bytes, source, abyssal_engine_file_source, user, abyssal_engine_log_level, abyssal_engine_step_info, index (+5 more)

### Community 37 - "command_encoder.c"
Cohesion: 0.08
Nodes (40): abyssal_engine_cmd_bind_binding_set(), abyssal_engine_cmd_bind_index_buffer(), abyssal_engine_cmd_bind_pipeline(), abyssal_engine_cmd_bind_vertex_buffers(), abyssal_engine_cmd_draw(), abyssal_engine_cmd_draw_indexed(), abyssal_engine_cmd_push_constants(), abyssal_engine_cmd_set_scissor() (+32 more)

### Community 38 - "loader_image.c"
Cohesion: 0.19
Nodes (11): loader_image_alloc(), loader_image_decode(), loader_image_destroy(), loader_image_max_bytes(), loader_image_max_dimension(), loader_image_placeholder(), png_decode_run(), png_decode_set_transforms() (+3 more)

### Community 39 - "set_layout_key"
Cohesion: 0.11
Nodes (26): binding_dynamic_offset_check(), binding_layouts_compatible(), fnv1a_update_u32(), set_layout_key_build(), main(), stage_bit(), test_binding_buffer_range_check(), test_binding_dynamic_offset_check() (+18 more)

### Community 40 - "abyssal_engine_vertex_input_desc"
Cohesion: 0.11
Nodes (18): abyssal_engine_vertex_attribute_desc, binding, format, location, offset, abyssal_engine_vertex_binding_desc, binding, input_rate (+10 more)

### Community 41 - "pipeline_state_description.c"
Cohesion: 0.26
Nodes (16): blend_attachment_check(), blend_factor_valid(), blend_op_valid(), color_blend_check(), depth_check(), flag_valid(), multisample_check(), pipeline_state_check (+8 more)

### Community 43 - "027_test_graphics_pipeline_description.c"
Cohesion: 0.13
Nodes (4): graphics_pipeline_color_attachment_count(), main(), test_attachments_validate(), test_color_attachment_count()

### Community 44 - "abyssal_engine_sampler_desc"
Cohesion: 0.08
Nodes (25): abyssal_engine_address_mode, ABYSSAL_ADDRESS_MODE_CLAMP_TO_EDGE, ABYSSAL_ADDRESS_MODE_COUNT, ABYSSAL_ADDRESS_MODE_MIRRORED_REPEAT, ABYSSAL_ADDRESS_MODE_REPEAT, abyssal_engine_filter, ABYSSAL_FILTER_COUNT, ABYSSAL_FILTER_LINEAR (+17 more)

### Community 45 - "loader_audio.c"
Cohesion: 0.16
Nodes (9): loader_audio_decode(), loader_audio_destroy(), loader_audio_host_big_endian(), loader_audio_max_bytes(), loader_audio_placeholder(), loader_audio_reserve_cap(), ogg_decode_stream(), ogg_memory_seek() (+1 more)

### Community 46 - "pipeline_types.h"
Cohesion: 0.15
Nodes (13): abyssal_engine_color_format, abyssal_engine_descriptor_set_layout_desc, binding_count, bindings, abyssal_engine_pipeline_layout_desc, push_constant_range_count, push_constant_ranges, set_layout_count (+5 more)

### Community 47 - "engine_buffers.c"
Cohesion: 0.08
Nodes (55): buffer_bytes(), engine_assets_own_buffer(), mark_buffer_owned(), mesh_finalize(), accounting_of(), engine_buffers_materialize_pending(), engine_buffers_record_uploads(), engine_buffers_submit_uploads() (+47 more)

### Community 48 - "abyssal_engine_vertex_input_desc"
Cohesion: 0.20
Nodes (20): graphics_pipeline_attachments_validate(), graphics_pipeline_desc_validate(), pipeline_layout_check_status(), shader_check_status(), attributes_check(), binding_find(), bindings_check(), vertex_format_size() (+12 more)

### Community 49 - "024_test_vulkan_vertex_input.c"
Cohesion: 0.14
Nodes (17): vulkan_vertex_format(), vulkan_vertex_input, attribute_count, attributes, binding_count, bindings, vulkan_vertex_input_limits(), vulkan_vertex_input_state() (+9 more)

### Community 50 - "abyssal_engine_frame_stats"
Cohesion: 0.06
Nodes (31): abyssal_engine_frame_skip, ABYSSAL_FRAME_RENDERED, ABYSSAL_FRAME_SKIP_ERROR, ABYSSAL_FRAME_SKIP_HEADLESS, ABYSSAL_FRAME_SKIP_MINIMIZED, ABYSSAL_FRAME_SKIP_NO_SURFACE, ABYSSAL_FRAME_SKIP_NOT_ACQUIRED, ABYSSAL_FRAME_SKIP_SWAPCHAIN_RECREATED (+23 more)

### Community 51 - "abyssal_engine_shader_stage"
Cohesion: 0.15
Nodes (14): abyssal_engine_shader_desc, code, entry_point, size_bytes, stage, abyssal_engine_shader_stage, ABYSSAL_SHADER_STAGE_COMPUTE, ABYSSAL_SHADER_STAGE_COUNT (+6 more)

### Community 52 - "abyssal_engine_texture_desc"
Cohesion: 0.14
Nodes (14): abyssal_engine_texture_desc, debug_name, format, generate_mips, height, initial_data, mip_levels, size_mode (+6 more)

### Community 53 - "vulkan_pipeline_state"
Cohesion: 0.12
Nodes (17): blend_attachment_translate(), vulkan_pipeline_color_blend_state(), vulkan_pipeline_state, color_blend_attachment_count, color_blend_attachments, depth_stencil, input_assembly, multisample (+9 more)

### Community 54 - "engine_assets.c"
Cohesion: 0.10
Nodes (35): aligned_head(), assets_of(), audio_destroy(), bridge_read(), bytes_for(), declare_path(), engine_assets_audio(), engine_assets_bytes() (+27 more)

### Community 55 - "043_test_texture_sampler_description.c"
Cohesion: 0.13
Nodes (33): sampler_desc_check_device(), sampler_desc_validate(), sampler_device_caps, anisotropy, max_anisotropy, sampler_effective_anisotropy(), caps_make(), main() (+25 more)

### Community 56 - "abyssal_engine_audio_stats"
Cohesion: 0.15
Nodes (13): abyssal_engine_audio_stats, active_voices, clipped_samples, frames_rendered, max_voices, pending_voices, plays_refused, render_calls (+5 more)

### Community 57 - "raw_audio_codec.c"
Cohesion: 0.22
Nodes (8): asset_codec_audio(), asset_codec_image(), none_decode(), none_destroy(), raw_audio_file(), raw_decode(), raw_destroy(), read_u32()

### Community 58 - "retire_queue"
Cohesion: 0.06
Nodes (60): engine_bindings_init(), engine_buffers_init(), engine_core_init(), engine_textures_init(), engine_transient_init(), complete_without_work(), frame_serial_begin(), frame_serial_destroy_serial() (+52 more)

### Community 59 - "descriptor_pool_counts"
Cohesion: 0.23
Nodes (17): pool_take(), descriptor_pool_counts, descriptors, sets, descriptor_pool_fits(), descriptor_pool_give(), descriptor_pool_is_empty(), descriptor_pool_need() (+9 more)

### Community 60 - "loader_font.c"
Cohesion: 0.36
Nodes (7): font_be32(), font_copy_name(), font_read_face(), font_sfnt_tables_inside(), font_structure_ok(), font_validate(), loader_font_destroy()

### Community 61 - "060_test_abi_sizes.c"
Cohesion: 0.14
Nodes (19): abyssal_engine_create(), abyssal_engine_list_gpus(), abyssal_engine_host, user, vk_instance_extension_count, vk_instance_extensions, engine_abi_copy_out(), engine_abi_out_size() (+11 more)

### Community 62 - "abyssal_engine"
Cohesion: 0.09
Nodes (72): abyssal_engine_add_memory_reclaimer(), abyssal_engine_asset_audio(), abyssal_engine_asset_bytes(), abyssal_engine_asset_mesh(), abyssal_engine_asset_texture(), abyssal_engine_binding_set_status(), abyssal_engine_buffer_status(), abyssal_engine_create_binding_set() (+64 more)

### Community 63 - "abyssal_engine_format"
Cohesion: 0.13
Nodes (15): abyssal_engine_format, ABYSSAL_FORMAT_BGRA8_SRGB, ABYSSAL_FORMAT_BGRA8_UNORM, ABYSSAL_FORMAT_COUNT, ABYSSAL_FORMAT_D16_UNORM, ABYSSAL_FORMAT_D24_UNORM_S8_UINT, ABYSSAL_FORMAT_D32_FLOAT, ABYSSAL_FORMAT_R32_FLOAT (+7 more)

### Community 64 - "abyssal_engine_event_type"
Cohesion: 0.12
Nodes (17): abyssal_engine_event_type, ABYSSAL_EV_GAMEPAD_AXIS, ABYSSAL_EV_GAMEPAD_BUTTON_DOWN, ABYSSAL_EV_GAMEPAD_BUTTON_UP, ABYSSAL_EV_GAMEPAD_CONNECTED, ABYSSAL_EV_GAMEPAD_DISCONNECTED, ABYSSAL_EV_KEY_DOWN, ABYSSAL_EV_KEY_UP (+9 more)

### Community 65 - "abyssal_engine_memory_config"
Cohesion: 0.29
Nodes (7): abyssal_engine_memory_config, budget, policy, total_budget, abyssal_engine_memory_policy, ABYSSAL_MEMORY_POLICY_CONTROLLED, ABYSSAL_MEMORY_POLICY_FREE

### Community 66 - "memory_with"
Cohesion: 0.29
Nodes (5): check_balanced(), main(), memory_with(), sweep(), test_injection()

### Community 67 - "abyssal_engine_frame_info"
Cohesion: 0.13
Nodes (15): abyssal_engine_frame_info, alpha, events_dropped, events_received, first_step_index, frame_dt_ns, frame_index, input_count (+7 more)

### Community 68 - "abyssal_engine_vertex_format"
Cohesion: 0.13
Nodes (15): abyssal_engine_vertex_format, ABYSSAL_VERTEX_FORMAT_COUNT, ABYSSAL_VERTEX_FORMAT_FLOAT32, ABYSSAL_VERTEX_FORMAT_FLOAT32X2, ABYSSAL_VERTEX_FORMAT_FLOAT32X3, ABYSSAL_VERTEX_FORMAT_FLOAT32X4, ABYSSAL_VERTEX_FORMAT_SINT32, ABYSSAL_VERTEX_FORMAT_SINT32X2 (+7 more)

### Community 69 - "shader_description.c"
Cohesion: 0.43
Nodes (7): shader_check, shader_code_valid(), shader_desc_check(), shader_entry_point_declared(), shader_entry_point_valid(), shader_stage_supported(), spirv_literal_equals()

### Community 70 - "abyssal_engine_memory_physical_stats"
Cohesion: 0.29
Nodes (7): abyssal_engine_memory_physical_stats, block_count, committed, committed_peak, dedicated_count, used, used_peak

### Community 71 - "pipeline_layout_description.c"
Cohesion: 0.67
Nodes (6): binding_check(), pipeline_layout_check, push_range_check(), push_ranges_check(), set_layout_check(), stage_mask_check()

### Community 72 - "vertex_input_limits"
Cohesion: 0.40
Nodes (5): vertex_input_limits, max_attribute_offset, max_attributes, max_binding_stride, max_bindings

### Community 73 - "004_test_cario_freetype.cpp"
Cohesion: 0.10
Nodes (8): "000.000: All test cases reside in other .cpp files (empty)", "001.000: Factorials of 1 and higher are computed (pass)", Factorial(), "003.001: Read PNG file (pass)", "004.001: String array are computed (pass)", "004.002: Harfbuzz test", "004.003: Harfbuzz resize", "005.001: Read PNG file (pass)"

### Community 74 - "vulkan_pipeline_layout.c"
Cohesion: 0.13
Nodes (15): pipeline_layout_object_create(), set_layout_create(), vulkan_descriptor_type(), vulkan_pipeline_layout, vulkan_pipeline_layout_create(), vulkan_pipeline_layout_create_shared(), vulkan_pipeline_layout_destroy(), layout (+7 more)

### Community 75 - "resource_placeholder_table"
Cohesion: 0.12
Nodes (20): bridge_log(), resource_placeholder, cpu_bytes, gpu_bytes, payload, resource_placeholder_table, count, items (+12 more)

### Community 79 - "abyssal_engine_compare_op"
Cohesion: 0.14
Nodes (14): abyssal_engine_compare_op, ABYSSAL_COMPARE_OP_ALWAYS, ABYSSAL_COMPARE_OP_COUNT, ABYSSAL_COMPARE_OP_EQUAL, ABYSSAL_COMPARE_OP_GREATER, ABYSSAL_COMPARE_OP_GREATER_OR_EQUAL, ABYSSAL_COMPARE_OP_LESS, ABYSSAL_COMPARE_OP_LESS_OR_EQUAL (+6 more)

### Community 81 - "022_test_pipeline_layout_description.c"
Cohesion: 0.20
Nodes (25): descriptor_groups_within(), pipeline_layout_check_limits(), pipeline_layout_desc_check(), pipeline_layout_limits, max_per_layout_descriptors, max_per_stage_descriptors, max_per_stage_resources, bind() (+17 more)

### Community 82 - "gpu_selection.c"
Cohesion: 0.26
Nodes (9): GpuDescription, GpuSelection, gpuSelectionFind(), gpuSelectionInstanceOf(), gpuSelectionIsRequested(), gpuSelectionParseId(), parseHexField(), main() (+1 more)

### Community 83 - "abyssal_engine_blend_factor"
Cohesion: 0.15
Nodes (13): abyssal_engine_blend_factor, ABYSSAL_BLEND_FACTOR_COUNT, ABYSSAL_BLEND_FACTOR_DST_ALPHA, ABYSSAL_BLEND_FACTOR_DST_COLOR, ABYSSAL_BLEND_FACTOR_ONE, ABYSSAL_BLEND_FACTOR_ONE_MINUS_DST_ALPHA, ABYSSAL_BLEND_FACTOR_ONE_MINUS_DST_COLOR, ABYSSAL_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA (+5 more)

### Community 84 - "031_test_vulkan_version.c"
Cohesion: 0.21
Nodes (14): major_minor(), vulkan_extensions_missing(), vulkan_version_effective(), vulkan_version_instance_request(), vulkan_version_supported(), decide(), extension(), main() (+6 more)

### Community 86 - "abyssal_engine_descriptor_type"
Cohesion: 0.14
Nodes (14): abyssal_engine_descriptor_binding, binding, count, stage_flags, type, abyssal_engine_descriptor_type, ABYSSAL_DESCRIPTOR_COMBINED_IMAGE_SAMPLER, ABYSSAL_DESCRIPTOR_SAMPLED_IMAGE (+6 more)

### Community 89 - "abyssal_engine_asset_stats"
Cohesion: 0.20
Nodes (10): abyssal_engine_asset_stats, budget_evictions, cache_max_bytes, cached, cached_bytes, evictions, failures, loads (+2 more)

### Community 90 - "abyssal_engine_graphics_pipeline_desc"
Cohesion: 0.18
Nodes (11): abyssal_engine_graphics_pipeline_desc, attachments, layout, shader_count, shaders, state, vertex_input, abyssal_engine_pipeline_attachments_desc (+3 more)

### Community 92 - "abyssal_engine_color_blend_attachment_state"
Cohesion: 0.12
Nodes (16): abyssal_engine_blend_op, ABYSSAL_BLEND_OP_ADD, ABYSSAL_BLEND_OP_COUNT, ABYSSAL_BLEND_OP_MAX, ABYSSAL_BLEND_OP_MIN, ABYSSAL_BLEND_OP_REVERSE_SUBTRACT, ABYSSAL_BLEND_OP_SUBTRACT, abyssal_engine_color_blend_attachment_state (+8 more)

### Community 93 - "abyssal_engine_rasterization_state"
Cohesion: 0.10
Nodes (20): abyssal_engine_cull_mode, ABYSSAL_CULL_MODE_BACK, ABYSSAL_CULL_MODE_COUNT, ABYSSAL_CULL_MODE_FRONT, ABYSSAL_CULL_MODE_FRONT_AND_BACK, ABYSSAL_CULL_MODE_NONE, abyssal_engine_front_face, ABYSSAL_FRONT_FACE_CLOCKWISE (+12 more)

### Community 94 - "abyssal_engine_pipeline_state_desc"
Cohesion: 0.12
Nodes (16): abyssal_engine_multisample_state, sample_count, abyssal_engine_pipeline_state_desc, color_blend_attachment_count, color_blend_attachments, depth, multisample, rasterization (+8 more)

### Community 96 - "memory_types.h"
Cohesion: 0.08
Nodes (26): abyssal_engine_memory_category, ABYSSAL_MEMORY_AUDIO, ABYSSAL_MEMORY_CATEGORY_COUNT, ABYSSAL_MEMORY_GPU, ABYSSAL_MEMORY_HOST, ABYSSAL_MEMORY_STAGING, abyssal_engine_memory_failure, budget (+18 more)

### Community 97 - "assets.h"
Cohesion: 0.08
Nodes (20): abyssal_engine_audio_asset, channels, frames, sample_rate, samples, abyssal_engine_mesh_asset, index_buffer, index_count (+12 more)

### Community 98 - "abyssal_engine_texture_file_header"
Cohesion: 0.25
Nodes (8): abyssal_engine_texture_file_header, format, height, magic, mip_levels, reserved, version, width

### Community 107 - "abyssal_engine_memory_category_stats"
Cohesion: 0.18
Nodes (11): abyssal_engine_memory_category_stats, allocations, budget, current, failures, infra_current, infra_peak, overrun_episodes (+3 more)

### Community 114 - "abyssal_engine_settings"
Cohesion: 0.20
Nodes (10): abyssal_engine_settings, available_gpu_calculation, debug, gpu, gpu_calculation, gpu_device_id, gpu_instance, gpu_vendor_id (+2 more)

### Community 115 - "resource_font"
Cohesion: 0.20
Nodes (10): resource_font, bytes, family_name, is_placeholder, is_scalable, num_faces, num_glyphs, size (+2 more)

### Community 116 - "check_frame_alloc.sh"
Cohesion: 0.70
Nodes (4): check_body(), check_hook_free(), code_lines(), check_frame_alloc.sh script

### Community 126 - "abyssal_engine_memory_infra"
Cohesion: 0.33
Nodes (6): abyssal_engine_memory_infra, ABYSSAL_MEMORY_INFRA_CORE_STATE, ABYSSAL_MEMORY_INFRA_FRAME_CONTEXT, ABYSSAL_MEMORY_INFRA_NONE, ABYSSAL_MEMORY_INFRA_SWAPCHAIN, ABYSSAL_MEMORY_INFRA_SWAPCHAIN_PASS

### Community 129 - "spirv_module.h"
Cohesion: 0.60
Nodes (4): spirv_module_check(), spirv_module_copy(), spirv_module_order, spirv_swap32()

### Community 135 - "abyssal_engine_transient_growth"
Cohesion: 0.50
Nodes (4): abyssal_engine_transient_growth, ABYSSAL_TRANSIENT_GROWTH_AUTO, ABYSSAL_TRANSIENT_GROWTH_COUNT, ABYSSAL_TRANSIENT_GROWTH_NONE

## Knowledge Gaps
- **603 isolated node(s):** `id`, `ABYSSAL_ASSET_NONE`, `ABYSSAL_ASSET_TEXTURE`, `ABYSSAL_ASSET_MESH`, `ABYSSAL_ASSET_SHADER` (+598 more)
  These have ≤1 connection - possible missing edges. (Counts symbols only; 814 node(s) total have ≤1 connection when file, concept and rationale nodes are included.)
- **7 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `abyssal_engine` connect `abyssal_engine` to `062_test_audio.c`, `audio_mixer.c`, `013_test_core.c`, `test_binding_slots`, `engine_audio.c`, `engine_bindings.c`, `abyssal_engine_binding_set_entry`, `texture_store_find`, `scenario_binding_sets`, `set_layout_key`, `engine_textures.c`, `engine_core.c`, `texture_store.c`, `test_texture_uploads`, `Graphics pipeline create/destroy`, `abyssal_engine_graphics_pipeline`, `engine_buffers.c`, `retire_queue`, `descriptor_pool_counts`, `060_test_abi_sizes.c`, `memory_types.h`?**
  _High betweenness centrality (0.078) - this node is a cross-community bridge._
- **What connects `id`, `ABYSSAL_ASSET_NONE`, `ABYSSAL_ASSET_TEXTURE` to the rest of the system?**
  _603 weakly-connected nodes found - possible missing edges._
- **Should `062_test_audio.c` be split into smaller, more focused modules?**
  _Cohesion score 0.12323232323232323 - nodes in this community are weakly interconnected._
- **Why does `abyssal_engine_status` connect `abyssal_engine` to `062_test_audio.c`, `audio_mixer.c`, `test_binding_slots`, `engine_audio.c`, `engine_bindings.c`, `abyssal_engine_binding_set_entry`, `texture_store_find`, `scenario_binding_sets`, `set_layout_key`, `engine_textures.c`, `engine_core.c`, `texture_store.c`, `test_texture_uploads`, `Graphics pipeline create/destroy`, `abyssal_engine_graphics_pipeline`, `engine_buffers.c`, `abyssal_engine_frame_stats`, `retire_queue`, `060_test_abi_sizes.c`, `abyssal_engine_frame_info`, `memory_types.h`?**
  _High betweenness centrality (0.067) - this node is a cross-community bridge._
- **Should `audio_mixer.c` be split into smaller, more focused modules?**
  _Cohesion score 0.10412299091544375 - nodes in this community are weakly interconnected._
- **Why does `AbyssalReturnCode` connect `AbyssalReturnCode` to `texture_store.c`, `memory_accounting.c`, `set_layout_key`, `loader_image.c`, `resource_cache.c`, `resource_placeholder_table`, `loader_audio.c`, `loader_font.c`, `engine_buffers.c`, `resource_loader`, `Command & index buffers`, `018_test_resource_manager.c`, `engine_assets.c`, `AbyssalReturnInfo`, `raw_audio_codec.c`, `Mesh & texture decode/destroy`, `GPU alloc test & tuning`?**
  _High betweenness centrality (0.041) - this node is a cross-community bridge._
- **Should `013_test_core.c` be split into smaller, more focused modules?**
  _Cohesion score 0.07502131287297528 - nodes in this community are weakly interconnected._