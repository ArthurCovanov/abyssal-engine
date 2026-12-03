# Graph Report - glfw  (2026-12-03)

## Corpus Check
- 35 files · ~54,088 words
- Verdict: corpus is large enough that graph structure adds value.
- Unclassified: 3 file(s) not represented in the graph (top: (none) 3)

## Summary
- 309 nodes · 675 edges · 14 communities (12 shown, 2 thin omitted)
- Extraction: 87% EXTRACTED · 13% INFERRED · 0% AMBIGUOUS · INFERRED: 86 edges (avg confidence: 0.85)
- Token cost: 0 input · 0 output

## Graph Freshness
- Built from commit: `4e798fe6`
- Run `git rev-parse HEAD` and compare to check if the graph is stale.
- Run `graphify update .` after code changes (no API cost).

## Community Hubs (Navigation)
- 010_test_config_cli.c
- platform_glfw.c
- abyssal_platform_glfw_audio_stats
- glfw_input.c
- platform_glfw.c
- abyssal_platform_glfw_run_app
- 061_test_glfw_audio.c
- 030_test_gpu_pipelines.c
- triangle_scene.c
- stdlib
- smoke_pc.sh
- build_win.sh
- run_gpu_set.sh
- glfw_window.c

## God Nodes (most connected - your core abstractions)
1. `abyssal_platform_glfw_run_app()` - 24 edges
2. `abyssal_platform_glfw_run_summary` - 18 edges
3. `GLFWwindow` - 17 edges
4. `abyssal_platform_glfw_run()` - 14 edges
5. `main()` - 13 edges
6. `abyssal_platform_glfw_init()` - 12 edges
7. `load_settings()` - 12 edges
8. `emit()` - 12 edges
9. `test_silent_mode()` - 11 edges
10. `test_device_mode()` - 11 edges

## Surprising Connections (you probably didn't know these)
- `main()` --calls--> `abyssal_platform_glfw_run_app()`  [INFERRED]
  demo/main.c → src/runtime/glfw_main.c
- `create_headless_engine()` --calls--> `abyssal_platform_glfw_file_source()`  [INFERRED]
  tst/061_test_glfw_audio.c → src/resources/file_loader.c
- `main()` --calls--> `abyssal_platform_glfw_config_init()`  [INFERRED]
  tst/030_test_gpu_pipelines.c → src/api/platform_glfw.c
- `main()` --calls--> `abyssal_platform_glfw_init()`  [INFERRED]
  tst/030_test_gpu_pipelines.c → src/api/platform_glfw.c
- `run_frames()` --calls--> `abyssal_platform_glfw_run()`  [INFERRED]
  tst/030_test_gpu_pipelines.c → src/api/platform_glfw.c

## Import Cycles
- None detected.

## Communities (14 total, 2 thin omitted)

### Community 0 - "010_test_config_cli.c"
Cohesion: 0.21
Nodes (17): cli_options_t, apply_cli_options(), check_config(), free_config(), handler(), init_config(), load_settings(), replace_string() (+9 more)

### Community 1 - "platform_glfw.c"
Cohesion: 0.07
Nodes (25): abyssal_platform_glfw_get_drawable_size(), abyssal_platform_glfw_now_ns(), abyssal_platform_glfw_poll_events(), abyssal_platform_glfw_push_event(), abyssal_platform_glfw_run(), abyssal_platform_glfw_run_options, max_frames, print_summary (+17 more)

### Community 2 - "abyssal_platform_glfw_audio_stats"
Cohesion: 0.25
Nodes (8): abyssal_platform_glfw_audio_stats, buffers_processed, buffers_queued, device_name, device_open, frames_rendered, sample_rate, underruns

### Community 3 - "glfw_input.c"
Cohesion: 0.15
Nodes (32): emit(), glfw_event_ring_drain(), glfw_event_ring_init(), glfw_event_ring_push(), glfw_input_attach(), glfw_input_drain(), glfw_input_key_to_hid(), glfw_input_mods() (+24 more)

### Community 4 - "platform_glfw.c"
Cohesion: 0.10
Nodes (7): abyssal_platform_glfw_window_of(), chdir_to_game_root(), executable_directory(), extract_platform_options(), parse_u64(), strip_config_argv(), glfw_surface_create()

### Community 5 - "abyssal_platform_glfw_run_app"
Cohesion: 0.09
Nodes (21): abyssal_platform_glfw_app_desc, title, abyssal_platform_glfw_config, event_capacity, fullscreen, height, abyssal_platform_glfw_config_init(), resizable (+13 more)

### Community 6 - "061_test_glfw_audio.c"
Cohesion: 0.11
Nodes (27): abyssal_platform_glfw_audio, abyssal_platform_glfw_audio_config, buffer_count, buffer_frames, max_voices, sample_rate, silent, abyssal_platform_glfw_audio_config_init() (+19 more)

### Community 7 - "030_test_gpu_pipelines.c"
Cohesion: 0.07
Nodes (19): abyssal_platform_glfw, abyssal_platform_glfw_fill_host(), abyssal_platform_glfw_shutdown(), glfw_surface_instance_extensions(), app_init(), app_render(), app_shutdown(), app_update() (+11 more)

### Community 9 - "triangle_scene.c"
Cohesion: 0.22
Nodes (8): main(), default_speed(), on_press(), scene_render(), scene_shutdown(), scene_update(), triangle_scene_app(), triangle_scene_hash()

### Community 12 - "stdlib"
Cohesion: 0.15
Nodes (10): scene_init(), abyssal_platform_glfw_shader_file, entry_point, path, stage, abyssal_platform_glfw_file_source(), abyssal_platform_glfw_free_shaders(), abyssal_platform_glfw_load_shaders() (+2 more)

### Community 13 - "smoke_pc.sh"
Cohesion: 0.44
Nodes (9): run_demo(), run_s1(), run_s2(), run_s3(), run_s4(), run_s5(), run_s6(), run_s7() (+1 more)

### Community 16 - "glfw_window.c"
Cohesion: 0.20
Nodes (13): apply_common_hints(), glfw_window_create(), glfw_window_destroy(), glfw_window_params, fullscreen, height, resizable, title (+5 more)

## Knowledge Gaps
- **44 isolated node(s):** `title`, `fullscreen`, `width`, `height`, `resizable` (+39 more)
  These have ≤1 connection - possible missing edges. (Counts symbols only; 96 node(s) total have ≤1 connection when file, concept and rationale nodes are included.)
- **2 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `abyssal_platform_glfw_run_summary` connect `platform_glfw.c` to `platform_glfw.c`, `030_test_gpu_pipelines.c`?**
  _High betweenness centrality (0.086) - this node is a cross-community bridge._
- **Are the 17 inferred relationships involving `abyssal_platform_glfw_run_app()` (e.g. with `main()` and `abyssal_platform_glfw_config_init()`) actually correct?**
  _`abyssal_platform_glfw_run_app()` has 17 INFERRED edges - model-reasoned connections that need verification._
- **What connects `title`, `fullscreen`, `width` to the rest of the system?**
  _44 weakly-connected nodes found - possible missing edges._
- **Should `platform_glfw.c` be split into smaller, more focused modules?**
  _Cohesion score 0.07389162561576355 - nodes in this community are weakly interconnected._
- **Why does `abyssal_platform_glfw_run_app()` connect `abyssal_platform_glfw_run_app` to `platform_glfw.c`, `platform_glfw.c`, `061_test_glfw_audio.c`, `030_test_gpu_pipelines.c`, `triangle_scene.c`, `stdlib`?**
  _High betweenness centrality (0.079) - this node is a cross-community bridge._
- **Are the 3 inferred relationships involving `abyssal_platform_glfw_run()` (e.g. with `logGlfwWindowState()` and `abyssal_platform_glfw_run_app()`) actually correct?**
  _`abyssal_platform_glfw_run()` has 3 INFERRED edges - model-reasoned connections that need verification._
- **Should `glfw_input.c` be split into smaller, more focused modules?**
  _Cohesion score 0.14743589743589744 - nodes in this community are weakly interconnected._