# Graph Report - glfw  (2026-12-01)

## Corpus Check
- cluster-only mode — file stats not available

## Summary
- 510 nodes · 1269 edges · 16 communities (15 shown, 1 thin omitted)
- Extraction: 87% EXTRACTED · 13% INFERRED · 0% AMBIGUOUS · INFERRED: 161 edges (avg confidence: 0.85)
- Token cost: 0 input · 0 output

## Graph Freshness
- Built from commit: `445aa19f`
- Run `git rev-parse HEAD` and compare to check if the graph is stale.
- Run `graphify update .` after code changes (no API cost).

## Community Hubs (Navigation)
- Community 0
- Community 1
- Community 2
- Community 3
- Community 4
- Community 5
- Community 6
- Community 7
- Community 8
- Community 9
- Community 10
- Community 11
- Community 12
- Community 13
- Community 14
- Community 15

## God Nodes (most connected - your core abstractions)
1. `abyssal_platform_glfw_run_app()` - 20 edges
2. `frame()` - 20 edges
3. `abyssal_platform_glfw_init()` - 20 edges
4. `main()` - 20 edges
5. `main()` - 19 edges
6. `abyssal_platform_glfw_run_summary` - 18 edges
7. `main()` - 18 edges
8. `GLFWwindow` - 17 edges
9. `main()` - 17 edges
10. `abyssal_platform_glfw_now_ns()` - 16 edges

## Surprising Connections (you probably didn't know these)
- `main()` --calls--> `abyssal_platform_glfw_shutdown()`  [INFERRED]
  tst/030_test_gpu_pipelines.c → src/api/platform_glfw.c
- `main()` --calls--> `abyssal_platform_glfw_shutdown()`  [INFERRED]
  tst/040_test_gpu_lifecycle.c → src/api/platform_glfw.c
- `main()` --calls--> `abyssal_platform_glfw_shutdown()`  [INFERRED]
  tst/041_test_gpu_buffers.c → src/api/platform_glfw.c
- `main()` --calls--> `abyssal_platform_glfw_shutdown()`  [INFERRED]
  tst/042_test_gpu_memory_budget.c → src/api/platform_glfw.c
- `main()` --calls--> `abyssal_platform_glfw_shutdown()`  [INFERRED]
  tst/050_test_gpu_textures.c → src/api/platform_glfw.c

## Import Cycles
- None detected.

## Communities (16 total, 1 thin omitted)

### Community 0 - "Community 0"
Cohesion: 0.07
Nodes (36): abyssal_platform_glfw_app_desc, title, abyssal_platform_glfw_free_settings(), abyssal_platform_glfw_load_settings(), abyssal_platform_glfw_print_gpus(), abyssal_platform_glfw_shutdown(), cli_absolute_path(), cli_options_t (+28 more)

### Community 1 - "Community 1"
Cohesion: 0.05
Nodes (35): abyssal_platform_glfw, abyssal_platform_glfw_fill_host(), abyssal_platform_glfw_get_drawable_size(), abyssal_platform_glfw_poll_events(), abyssal_platform_glfw_push_event(), abyssal_platform_glfw_run(), abyssal_platform_glfw_run_options, max_frames (+27 more)

### Community 2 - "Community 2"
Cohesion: 0.08
Nodes (33): bind_geometry(), buffer_desc(), check_contents(), count_lines(), create_resources(), create_set(), draw_heavy(), draw_ring() (+25 more)

### Community 3 - "Community 3"
Cohesion: 0.12
Nodes (39): abyssal_platform_glfw_now_ns(), emit(), glfw_event_ring_drain(), glfw_event_ring_init(), glfw_event_ring_push(), glfw_input_attach(), glfw_input_drain(), glfw_input_key_to_hid() (+31 more)

### Community 4 - "Community 4"
Cohesion: 0.10
Nodes (21): bind_geometry(), buffer_desc(), checker_texel(), count_lines(), create_set(), draw_quad(), entry_of(), fill_checker() (+13 more)

### Community 5 - "Community 5"
Cohesion: 0.09
Nodes (23): abyssal_platform_glfw_config, event_capacity, fullscreen, height, abyssal_platform_glfw_config_init(), resizable, title, width (+15 more)

### Community 6 - "Community 6"
Cohesion: 0.12
Nodes (21): asset_paths_init(), asset_stats(), count_lines(), create_set(), fill_checker(), frame(), frames(), gpu_texture() (+13 more)

### Community 7 - "Community 7"
Cohesion: 0.09
Nodes (15): app_init(), app_render(), app_shutdown(), app_update(), count_validation_messages(), gpu_slot(), main(), run_frames() (+7 more)

### Community 8 - "Community 8"
Cohesion: 0.12
Nodes (17): buffer_desc(), checker_texel(), count_lines(), create_set(), fill_checker(), frame(), frames(), gpu_texture() (+9 more)

### Community 9 - "Community 9"
Cohesion: 0.10
Nodes (18): main(), default_speed(), on_press(), scene_init(), scene_render(), scene_shutdown(), scene_update(), triangle_scene_app() (+10 more)

### Community 10 - "Community 10"
Cohesion: 0.15
Nodes (13): buffer_desc(), count_lines(), frame(), gpu_buffer(), live_buffers(), main(), memory_flags_text(), report_memory() (+5 more)

### Community 11 - "Community 11"
Cohesion: 0.19
Nodes (11): count_validation_messages(), frame(), gpu_slot(), idle_count(), main(), push_event(), record_draw(), scenario_lifecycle() (+3 more)

### Community 12 - "Community 12"
Cohesion: 0.29
Nodes (10): abyssal_platform_glfw_now_ns(), buffer_desc(), count_lines(), frame(), main(), scenario_overlap(), time_frames(), validation_features_available() (+2 more)

### Community 13 - "Community 13"
Cohesion: 0.44
Nodes (9): run_demo(), run_s1(), run_s2(), run_s3(), run_s4(), run_s5(), run_s6(), run_s7() (+1 more)

### Community 14 - "Community 14"
Cohesion: 0.50
Nodes (3): MSYSTEM, PATH, build_win.sh script

## Knowledge Gaps
- **34 isolated node(s):** `title`, `max_frames`, `print_summary`, `resize_test`, `surface_cycle` (+29 more)
  These have ≤1 connection - possible missing edges. (Counts symbols only; 144 node(s) total have ≤1 connection when file, concept and rationale nodes are included.)
- **1 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `abyssal_platform_glfw_run_summary` connect `Community 1` to `Community 7`?**
  _High betweenness centrality (0.053) - this node is a cross-community bridge._
- **Are the 13 inferred relationships involving `abyssal_platform_glfw_run_app()` (e.g. with `main()` and `abyssal_platform_glfw_config_init()`) actually correct?**
  _`abyssal_platform_glfw_run_app()` has 13 INFERRED edges - model-reasoned connections that need verification._
- **What connects `title`, `max_frames`, `print_summary` to the rest of the system?**
  _34 weakly-connected nodes found - possible missing edges._
- **Should `Community 0` be split into smaller, more focused modules?**
  _Cohesion score 0.06838106370543542 - nodes in this community are weakly interconnected._
- **Why does `abyssal_platform_glfw_init()` connect `Community 5` to `Community 0`, `Community 1`, `Community 2`, `Community 3`, `Community 4`, `Community 6`, `Community 7`, `Community 8`, `Community 10`, `Community 11`, `Community 12`?**
  _High betweenness centrality (0.036) - this node is a cross-community bridge._
- **Are the 2 inferred relationships involving `frame()` (e.g. with `abyssal_platform_glfw_poll_events()` and `abyssal_platform_glfw_now_ns()`) actually correct?**
  _`frame()` has 2 INFERRED edges - model-reasoned connections that need verification._
- **Should `Community 1` be split into smaller, more focused modules?**
  _Cohesion score 0.05384150030248034 - nodes in this community are weakly interconnected._