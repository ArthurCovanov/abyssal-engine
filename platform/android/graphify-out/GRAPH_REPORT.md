# Graph Report - android  (2026-12-04)

## Corpus Check
- 25 files · ~19,364 words
- Verdict: corpus is large enough that graph structure adds value.
- Unclassified: 19 file(s) not represented in the graph (top: .xml 9, (none) 4, .properties 2)

## Summary
- 167 nodes · 308 edges · 17 communities (8 shown, 9 thin omitted)
- Extraction: 94% EXTRACTED · 6% INFERRED · 0% AMBIGUOUS · INFERRED: 20 edges (avg confidence: 0.85)
- Token cost: 0 input · 0 output

## Graph Freshness
- Built from commit: `be626443`
- Run `git rev-parse HEAD` and compare to check if the graph is stale.
- Run `graphify update .` after code changes (no API cost).

## Community Hubs (Navigation)
- 030_test_android_audio_device.c
- android_assets.c
- android_input.c
- android_surface.c
- 010_test_android_input.c
- CompileAbyssalShadersTask.kt
- 031_test_android_audio_spatial.c
- ExampleInstrumentedTest.kt
- ExampleUnitTest.kt
- run_host_tests.sh
- GameActivity
- run_device_tests.sh

## God Nodes (most connected - your core abstractions)
1. `android_input_map_key()` - 12 edges
2. `main()` - 12 edges
3. `CompileAbyssalShadersTask` - 11 edges
4. `android_input_map_motion()` - 10 edges
5. `android_input_init()` - 10 edges
6. `android_input_state` - 8 edges
7. `android_assets_load_shaders()` - 8 edges
8. `test_map_motion_gesture()` - 8 edges
9. `android_input_pointer` - 7 edges
10. `test_map_motion_filters()` - 7 edges

## Surprising Connections (you probably didn't know these)
- `test_keycode_to_hid()` --calls--> `android_input_keycode_to_hid()`  [INFERRED]
  tst/010_test_android_input.c → src/android_input.c
- `test_keycode_to_pad_button()` --calls--> `android_input_keycode_to_pad_button()`  [INFERRED]
  tst/010_test_android_input.c → src/android_input.c
- `test_map_key_back()` --calls--> `android_input_map_key()`  [INFERRED]
  tst/010_test_android_input.c → src/android_input.c
- `test_map_key_gamepad()` --calls--> `android_input_map_key()`  [INFERRED]
  tst/010_test_android_input.c → src/android_input.c
- `test_map_key_keyboard()` --calls--> `android_input_map_key()`  [INFERRED]
  tst/010_test_android_input.c → src/android_input.c

## Import Cycles
- None detected.

## Communities (17 total, 9 thin omitted)

### Community 0 - "030_test_android_audio_device.c"
Cohesion: 0.42
Nodes (8): audio_bytes(), frames_rendered(), main(), measure(), now_s(), run_checks(), sleep_ms(), test_backend()

### Community 1 - "android_assets.c"
Cohesion: 0.12
Nodes (11): abyssal_android_app(), demo_init(), demo_render(), demo_shutdown(), demo_update(), android_assets_file_source(), android_assets_free_shaders(), android_assets_load_shaders() (+3 more)

### Community 2 - "android_input.c"
Cohesion: 0.15
Nodes (19): android_input_keycode_to_hid(), android_input_keycode_to_pad_button(), android_input_map_key(), android_input_map_motion(), android_input_meta_to_mods(), android_input_pointer, id, x (+11 more)

### Community 3 - "android_surface.c"
Cohesion: 0.09
Nodes (9): android_shader_asset, entry_point, path, stage, android_stdio_redirect(), stdio_already_redirected(), android_surface, android_surface_size() (+1 more)

### Community 4 - "010_test_android_input.c"
Cohesion: 0.33
Nodes (16): android_input_init(), check_button(), check_move(), main(), ptr(), test_init(), test_keycode_to_hid(), test_keycode_to_pad_button() (+8 more)

### Community 6 - "031_test_android_audio_spatial.c"
Cohesion: 0.32
Nodes (3): approx(), main(), run_checks()

### Community 10 - "run_host_tests.sh"
Cohesion: 0.83
Nodes (3): die(), native(), run_host_tests.sh script

### Community 16 - "run_device_tests.sh"
Cohesion: 0.60
Nodes (5): die(), exe(), highest(), native(), run_device_tests.sh script

## Knowledge Gaps
- **11 isolated node(s):** `entry_point`, `path`, `stage`, `id`, `x` (+6 more)
  These have ≤1 connection - possible missing edges. (Counts symbols only; 39 node(s) total have ≤1 connection when file, concept and rationale nodes are included.)
- **9 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `android_input_state` connect `android_input.c` to `android_surface.c`, `010_test_android_input.c`?**
  _High betweenness centrality (0.034) - this node is a cross-community bridge._
- **Are the 4 inferred relationships involving `android_input_map_key()` (e.g. with `test_map_key_back()` and `test_map_key_gamepad()`) actually correct?**
  _`android_input_map_key()` has 4 INFERRED edges - model-reasoned connections that need verification._
- **What connects `entry_point`, `path`, `stage` to the rest of the system?**
  _11 weakly-connected nodes found - possible missing edges._
- **Should `android_assets.c` be split into smaller, more focused modules?**
  _Cohesion score 0.1168091168091168 - nodes in this community are weakly interconnected._
- **Why does `android_shader_asset` connect `android_surface.c` to `android_assets.c`?**
  _High betweenness centrality (0.034) - this node is a cross-community bridge._
- **Are the 3 inferred relationships involving `android_input_map_motion()` (e.g. with `test_map_motion_filters()` and `test_map_motion_gesture()`) actually correct?**
  _`android_input_map_motion()` has 3 INFERRED edges - model-reasoned connections that need verification._
- **Should `android_surface.c` be split into smaller, more focused modules?**
  _Cohesion score 0.08735632183908046 - nodes in this community are weakly interconnected._