# Graph Report - glfw  (2026-12-11)

## Corpus Check
- 78 files · ~75,006 words
- Verdict: corpus is large enough that graph structure adds value.
- Unclassified: 4 file(s) not represented in the graph (top: (none) 3, .md5 1)

## Summary
- 681 nodes · 1551 edges · 59 communities (21 shown, 38 thin omitted)
- Extraction: 86% EXTRACTED · 14% INFERRED · 0% AMBIGUOUS · INFERRED: 213 edges (avg confidence: 0.85)
- Token cost: 0 input · 0 output

## Graph Freshness
- Built from commit: `77c4c6df`
- Run `git rev-parse HEAD` and compare to check if the graph is stale.
- Run `graphify update .` after code changes (no API cost).

## Community Hubs (Navigation)
- 010_test_config_cli.c
- platform_glfw.c
- 056_test_gpu_sync.c
- glfw_input.c
- platform_glfw.c
- platform_glfw.h
- 055_test_gpu_assets.c
- 030_test_gpu_pipelines.c
- 040_test_gpu_lifecycle.c
- 052_test_gpu_passes.c
- 050_test_gpu_textures.c
- 042_test_gpu_memory_budget.c
- stdlib
- smoke_pc.sh
- build_win.sh
- run_gpu_set.sh
- 041_test_gpu_buffers.c
- platform_glfw.h
- GLFWwindow
- SearchBox
- initResizable
- enableSubmenuScrolling
- abyssal_platform_glfw_window_of
- codefolding.js
- cookie.js

## God Nodes (most connected - your core abstractions)
1. `GLFWwindow` - 28 edges
2. `abyssal_platform_glfw_run_app()` - 24 edges
3. `SearchBox()` - 23 edges
4. `abyssal_platform_glfw_init()` - 21 edges
5. `frame()` - 20 edges
6. `main()` - 20 edges
7. `main()` - 19 edges
8. `abyssal_platform_glfw_run_summary` - 18 edges
9. `main()` - 18 edges
10. `abyssal_platform_glfw_poll_events()` - 17 edges

## Surprising Connections (you probably didn't know these)
- `exercise()` --calls--> `abyssal_platform_glfw_window_of()`  [INFERRED]
  tst/022_test_gpu_window_mode.c → src/api/platform_glfw.c
- `main()` --calls--> `abyssal_platform_glfw_window_of()`  [INFERRED]
  tst/040_test_gpu_lifecycle.c → src/api/platform_glfw.c
- `main()` --calls--> `abyssal_platform_glfw_window_of()`  [INFERRED]
  tst/041_test_gpu_buffers.c → src/api/platform_glfw.c
- `main()` --calls--> `abyssal_platform_glfw_window_of()`  [INFERRED]
  tst/050_test_gpu_textures.c → src/api/platform_glfw.c
- `main()` --calls--> `abyssal_platform_glfw_window_of()`  [INFERRED]
  tst/052_test_gpu_passes.c → src/api/platform_glfw.c

## Import Cycles
- None detected.

## Communities (59 total, 38 thin omitted)

### Community 0 - "010_test_config_cli.c"
Cohesion: 0.08
Nodes (32): abyssal_platform_glfw_free_settings(), abyssal_platform_glfw_load_settings(), abyssal_platform_glfw_print_gpus(), cli_absolute_path(), cli_options_t, cli_parse(), cli_print_usage(), parse_flag() (+24 more)

### Community 1 - "platform_glfw.c"
Cohesion: 0.13
Nodes (14): abyssal_platform_glfw_run_summary, elapsed_ns, events, events_dropped, frames, normal_frame_ns, pipeline_failures, quit_requested (+6 more)

### Community 2 - "056_test_gpu_sync.c"
Cohesion: 0.08
Nodes (33): bind_geometry(), buffer_desc(), check_contents(), count_lines(), create_resources(), create_set(), draw_heavy(), draw_ring() (+25 more)

### Community 3 - "glfw_input.c"
Cohesion: 0.15
Nodes (31): emit(), glfw_event_ring_drain(), glfw_event_ring_init(), glfw_event_ring_push(), glfw_input_attach(), glfw_input_drain(), glfw_input_key_to_hid(), glfw_input_mods() (+23 more)

### Community 4 - "platform_glfw.c"
Cohesion: 0.19
Nodes (14): abyssal_platform_glfw, abyssal_platform_glfw_config_init(), abyssal_platform_glfw_fill_host(), abyssal_platform_glfw_get_drawable_size(), abyssal_platform_glfw_init(), abyssal_platform_glfw_now_ns(), abyssal_platform_glfw_poll_events(), abyssal_platform_glfw_push_event() (+6 more)

### Community 5 - "platform_glfw.h"
Cohesion: 0.09
Nodes (22): abyssal_platform_glfw_audio, abyssal_platform_glfw_audio_config, buffer_count, buffer_frames, max_voices, sample_rate, silent, abyssal_platform_glfw_audio_stats (+14 more)

### Community 6 - "055_test_gpu_assets.c"
Cohesion: 0.11
Nodes (21): asset_paths_init(), asset_stats(), count_lines(), create_set(), fill_checker(), frame(), frames(), gpu_texture() (+13 more)

### Community 7 - "030_test_gpu_pipelines.c"
Cohesion: 0.10
Nodes (13): app_init(), app_render(), app_shutdown(), app_update(), count_validation_messages(), gpu_slot(), main(), run_frames() (+5 more)

### Community 8 - "040_test_gpu_lifecycle.c"
Cohesion: 0.19
Nodes (11): count_validation_messages(), frame(), gpu_slot(), idle_count(), main(), push_event(), record_draw(), scenario_lifecycle() (+3 more)

### Community 9 - "052_test_gpu_passes.c"
Cohesion: 0.11
Nodes (21): bind_geometry(), buffer_desc(), checker_texel(), count_lines(), create_set(), draw_quad(), entry_of(), fill_checker() (+13 more)

### Community 10 - "050_test_gpu_textures.c"
Cohesion: 0.12
Nodes (17): buffer_desc(), checker_texel(), count_lines(), create_set(), fill_checker(), frame(), frames(), gpu_texture() (+9 more)

### Community 11 - "042_test_gpu_memory_budget.c"
Cohesion: 0.11
Nodes (13): buffer_desc(), count_lines(), create_pipeline(), engine_open(), last_failure(), main(), memory_stats(), run_frame() (+5 more)

### Community 12 - "stdlib"
Cohesion: 0.10
Nodes (18): main(), default_speed(), on_press(), scene_init(), scene_render(), scene_shutdown(), scene_update(), triangle_scene_app() (+10 more)

### Community 13 - "smoke_pc.sh"
Cohesion: 0.44
Nodes (9): run_demo(), run_s1(), run_s2(), run_s3(), run_s4(), run_s5(), run_s6(), run_s7() (+1 more)

### Community 16 - "041_test_gpu_buffers.c"
Cohesion: 0.17
Nodes (13): buffer_desc(), count_lines(), frame(), gpu_buffer(), live_buffers(), main(), memory_flags_text(), report_memory() (+5 more)

### Community 17 - "platform_glfw.h"
Cohesion: 0.09
Nodes (24): abyssal_platform_glfw_app_desc, title, abyssal_platform_glfw_run_options, max_frames, print_summary, resize_test, surface_cycle, glfw_surface_create() (+16 more)

### Community 18 - "GLFWwindow"
Cohesion: 0.12
Nodes (36): GLFWwindow, apply_common_hints(), glfw_window_create(), glfw_window_destroy(), glfw_window_mode, glfw_window_mode_apply(), height, toggle_pending (+28 more)

### Community 19 - "SearchBox"
Cohesion: 0.10
Nodes (4): createResults(), SearchBox(), searchResults, SearchResults()

### Community 20 - "initResizable"
Cohesion: 0.16
Nodes (10): initNavTree(), initPageToc(), render(), initResizable(), constrainPanelWidths(), resizeHeight(), resizeWidth(), restoreWidth() (+2 more)

### Community 21 - "enableSubmenuScrolling"
Cohesion: 0.22
Nodes (13): initMenu(), initDropdownMenu(), disableSubmenuScrolling(), enableSubmenuScrolling(), startScrolling(), stopScrolling(), updateScrollArrows(), wheelEvent() (+5 more)

### Community 22 - "abyssal_platform_glfw_window_of"
Cohesion: 0.22
Nodes (9): abyssal_platform_glfw_config, event_capacity, fullscreen, height, resizable, title, width, abyssal_platform_glfw_window_of() (+1 more)

## Knowledge Gaps
- **49 isolated node(s):** `title`, `fullscreen`, `width`, `height`, `resizable` (+44 more)
  These have ≤1 connection - possible missing edges. (Counts symbols only; 219 node(s) total have ≤1 connection when file, concept and rationale nodes are included.)
- **38 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `abyssal_platform_glfw_run_summary` connect `platform_glfw.c` to `platform_glfw.h`, `platform_glfw.c`, `030_test_gpu_pipelines.c`?**
  _High betweenness centrality (0.034) - this node is a cross-community bridge._
- **Are the 17 inferred relationships involving `abyssal_platform_glfw_run_app()` (e.g. with `main()` and `abyssal_platform_glfw_config_init()`) actually correct?**
  _`abyssal_platform_glfw_run_app()` has 17 INFERRED edges - model-reasoned connections that need verification._
- **What connects `title`, `fullscreen`, `width` to the rest of the system?**
  _49 weakly-connected nodes found - possible missing edges._
- **Should `010_test_config_cli.c` be split into smaller, more focused modules?**
  _Cohesion score 0.07644110275689223 - nodes in this community are weakly interconnected._
- **Why does `abyssal_platform_glfw_poll_events()` connect `platform_glfw.c` to `056_test_gpu_sync.c`, `glfw_input.c`, `055_test_gpu_assets.c`, `040_test_gpu_lifecycle.c`, `052_test_gpu_passes.c`, `050_test_gpu_textures.c`, `042_test_gpu_memory_budget.c`, `041_test_gpu_buffers.c`, `platform_glfw.h`, `GLFWwindow`?**
  _High betweenness centrality (0.025) - this node is a cross-community bridge._
- **Are the 15 inferred relationships involving `abyssal_platform_glfw_init()` (e.g. with `glfw_event_ring_init()` and `glfw_event_ring_push()`) actually correct?**
  _`abyssal_platform_glfw_init()` has 15 INFERRED edges - model-reasoned connections that need verification._
- **Should `platform_glfw.c` be split into smaller, more focused modules?**
  _Cohesion score 0.13333333333333333 - nodes in this community are weakly interconnected._