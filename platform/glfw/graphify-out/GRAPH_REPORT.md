# Graph Report - glfw  (2026-12-03)

## Corpus Check
- 32 files · ~49,940 words
- Verdict: corpus is large enough that graph structure adds value.
- Unclassified: 3 file(s) not represented in the graph (top: (none) 3)

## Summary
- 522 nodes · 1307 edges · 17 communities (15 shown, 2 thin omitted)
- Extraction: 87% EXTRACTED · 13% INFERRED · 0% AMBIGUOUS · INFERRED: 176 edges (avg confidence: 0.85)
- Token cost: 0 input · 0 output

## Graph Freshness
- Built from commit: `81e7ac7f`
- Run `git rev-parse HEAD` and compare to check if the graph is stale.
- Run `graphify update .` after code changes (no API cost).

## Community Hubs (Navigation)
- abyssal_platform_glfw_run_app
- platform_glfw.c
- 056_test_gpu_sync.c
- glfw_input.c
- 052_test_gpu_passes.c
- 042_test_gpu_memory_budget.c
- 055_test_gpu_assets.c
- 030_test_gpu_pipelines.c
- 050_test_gpu_textures.c
- platform_glfw.h
- 041_test_gpu_buffers.c
- 040_test_gpu_lifecycle.c
- stdlib
- smoke_pc.sh
- build_win.sh
- run_gpu_set.sh
- glfw_window.c

## God Nodes (most connected - your core abstractions)
1. `frame()` - 21 edges
2. `abyssal_platform_glfw_init()` - 20 edges
3. `abyssal_platform_glfw_now_ns()` - 20 edges
4. `main()` - 20 edges
5. `abyssal_platform_glfw_run_app()` - 20 edges
6. `main()` - 19 edges
7. `main()` - 18 edges
8. `abyssal_platform_glfw_run_summary` - 18 edges
9. `scenario_passes()` - 17 edges
10. `main()` - 17 edges

## Surprising Connections (you probably didn't know these)
- `abyssal_platform_glfw_run_app()` --calls--> `abyssal_platform_glfw_config_init()`  [INFERRED]
  src/runtime/glfw_main.c → abyssal-engine/platform/glfw/src/api/platform_glfw.c
- `main()` --calls--> `abyssal_platform_glfw_config_init()`  [INFERRED]
  tst/030_test_gpu_pipelines.c → abyssal-engine/platform/glfw/src/api/platform_glfw.c
- `abyssal_platform_glfw_init()` --calls--> `glfw_event_ring_init()`  [INFERRED]
  abyssal-engine/platform/glfw/src/api/platform_glfw.c → src/input/glfw_input.c
- `abyssal_platform_glfw_init()` --calls--> `glfw_event_ring_push()`  [INFERRED]
  abyssal-engine/platform/glfw/src/api/platform_glfw.c → src/input/glfw_input.c
- `abyssal_platform_glfw_init()` --calls--> `glfw_input_attach()`  [INFERRED]
  abyssal-engine/platform/glfw/src/api/platform_glfw.c → src/input/glfw_input.c

## Import Cycles
- None detected.

## Communities (17 total, 2 thin omitted)

### Community 0 - "abyssal_platform_glfw_run_app"
Cohesion: 0.07
Nodes (32): abyssal_platform_glfw_free_settings(), abyssal_platform_glfw_load_settings(), abyssal_platform_glfw_print_gpus(), cli_absolute_path(), cli_options_t, cli_parse(), cli_print_usage(), parse_flag() (+24 more)

### Community 1 - "platform_glfw.c"
Cohesion: 0.07
Nodes (23): abyssal_platform_glfw, abyssal_platform_glfw_fill_host(), abyssal_platform_glfw_get_drawable_size(), abyssal_platform_glfw_poll_events(), abyssal_platform_glfw_push_event(), abyssal_platform_glfw_run(), abyssal_platform_glfw_run_summary, elapsed_ns (+15 more)

### Community 2 - "056_test_gpu_sync.c"
Cohesion: 0.08
Nodes (33): bind_geometry(), buffer_desc(), check_contents(), count_lines(), create_resources(), create_set(), draw_heavy(), draw_ring() (+25 more)

### Community 3 - "glfw_input.c"
Cohesion: 0.15
Nodes (32): emit(), glfw_event_ring_drain(), glfw_event_ring_init(), glfw_event_ring_push(), glfw_input_attach(), glfw_input_drain(), glfw_input_key_to_hid(), glfw_input_mods() (+24 more)

### Community 4 - "052_test_gpu_passes.c"
Cohesion: 0.10
Nodes (23): abyssal_platform_glfw_window_of(), glfw_surface_create(), bind_geometry(), buffer_desc(), checker_texel(), count_lines(), create_set(), draw_quad() (+15 more)

### Community 5 - "042_test_gpu_memory_budget.c"
Cohesion: 0.07
Nodes (28): abyssal_platform_glfw_config, event_capacity, fullscreen, height, abyssal_platform_glfw_config_init(), resizable, title, width (+20 more)

### Community 6 - "055_test_gpu_assets.c"
Cohesion: 0.11
Nodes (21): asset_paths_init(), asset_stats(), count_lines(), create_set(), fill_checker(), frame(), frames(), gpu_texture() (+13 more)

### Community 7 - "030_test_gpu_pipelines.c"
Cohesion: 0.09
Nodes (14): abyssal_platform_glfw_shutdown(), glfw_window_destroy(), app_init(), app_render(), app_shutdown(), app_update(), count_validation_messages(), gpu_slot() (+6 more)

### Community 8 - "050_test_gpu_textures.c"
Cohesion: 0.12
Nodes (17): buffer_desc(), checker_texel(), count_lines(), create_set(), fill_checker(), frame(), frames(), gpu_texture() (+9 more)

### Community 9 - "platform_glfw.h"
Cohesion: 0.08
Nodes (23): main(), default_speed(), on_press(), scene_render(), scene_shutdown(), scene_update(), triangle_scene_app(), triangle_scene_hash() (+15 more)

### Community 10 - "041_test_gpu_buffers.c"
Cohesion: 0.17
Nodes (13): buffer_desc(), count_lines(), frame(), gpu_buffer(), live_buffers(), main(), memory_flags_text(), report_memory() (+5 more)

### Community 11 - "040_test_gpu_lifecycle.c"
Cohesion: 0.18
Nodes (11): count_validation_messages(), frame(), gpu_slot(), idle_count(), main(), push_event(), record_draw(), scenario_lifecycle() (+3 more)

### Community 12 - "stdlib"
Cohesion: 0.15
Nodes (10): scene_init(), abyssal_platform_glfw_shader_file, entry_point, path, stage, abyssal_platform_glfw_file_source(), abyssal_platform_glfw_free_shaders(), abyssal_platform_glfw_load_shaders() (+2 more)

### Community 13 - "smoke_pc.sh"
Cohesion: 0.44
Nodes (9): run_demo(), run_s1(), run_s2(), run_s3(), run_s4(), run_s5(), run_s6(), run_s7() (+1 more)

### Community 16 - "glfw_window.c"
Cohesion: 0.21
Nodes (12): apply_common_hints(), glfw_window_create(), glfw_window_params, fullscreen, height, resizable, title, width (+4 more)

## Knowledge Gaps
- **32 isolated node(s):** `title`, `fullscreen`, `width`, `height`, `resizable` (+27 more)
  These have ≤1 connection - possible missing edges. (Counts symbols only; 151 node(s) total have ≤1 connection when file, concept and rationale nodes are included.)
- **2 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `abyssal_platform_glfw_run_summary` connect `platform_glfw.c` to `platform_glfw.h`?**
  _High betweenness centrality (0.052) - this node is a cross-community bridge._
- **Are the 3 inferred relationships involving `frame()` (e.g. with `abyssal_platform_glfw_now_ns()` and `abyssal_platform_glfw_poll_events()`) actually correct?**
  _`frame()` has 3 INFERRED edges - model-reasoned connections that need verification._
- **What connects `title`, `fullscreen`, `width` to the rest of the system?**
  _32 weakly-connected nodes found - possible missing edges._
- **Should `abyssal_platform_glfw_run_app` be split into smaller, more focused modules?**
  _Cohesion score 0.07259528130671507 - nodes in this community are weakly interconnected._
- **Why does `abyssal_platform_glfw_init()` connect `042_test_gpu_memory_budget.c` to `abyssal_platform_glfw_run_app`, `platform_glfw.c`, `056_test_gpu_sync.c`, `glfw_input.c`, `052_test_gpu_passes.c`, `055_test_gpu_assets.c`, `030_test_gpu_pipelines.c`, `050_test_gpu_textures.c`, `platform_glfw.h`, `041_test_gpu_buffers.c`, `040_test_gpu_lifecycle.c`, `glfw_window.c`?**
  _High betweenness centrality (0.038) - this node is a cross-community bridge._
- **Are the 14 inferred relationships involving `abyssal_platform_glfw_init()` (e.g. with `glfw_event_ring_init()` and `glfw_event_ring_push()`) actually correct?**
  _`abyssal_platform_glfw_init()` has 14 INFERRED edges - model-reasoned connections that need verification._
- **Should `platform_glfw.c` be split into smaller, more focused modules?**
  _Cohesion score 0.07357357357357357 - nodes in this community are weakly interconnected._