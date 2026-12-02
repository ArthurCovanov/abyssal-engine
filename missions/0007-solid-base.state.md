# Mission 0007 - state (dev-leader-opus)

Branches `agent/dev-leader-opus/base-solid-1`: engine (from `agent/claude/base-solid-1` fb8a629), launcher,
apps/00, apps/01 (from their `main`). Worktrees under `<workspace>/.worktrees/` (engine `opus-0007`, launcher nested
`opus-0007/launcher`, apps `apps/<app>` so that `<engine repo>/../apps` resolves like the real layout).

## Step 0 - baseline (before any change)

Detached checkout of fb8a629 (`.worktrees/opus-0007-base`), `GATE_UBSAN=1 GATE_HARDENING=1 GATE_REQUIRE_GPU=1`,
probe: validation layer loaded, 2 physical devices.

1. With the launcher nested (`launcher/` main d0e1f4c): **GATE: FAIL - cmake-debug: cmake build failed**. gtk4 is now
   installed, so the root CMake build includes the launcher (`ABYSSAL_BUILD_LAUNCHER` ON when present), and its CMake
   link misses fontconfig on Windows (`theme.c:326: undefined reference to FcConfigAppFontAddFile`; the launcher
   Makefile links it). Fixed in the launcher repo (item 6).
2. Without the nested launcher (same as Mission 0006): **GATE: PASS (8 lanes)**:

```
  cmake-debug      PASS     54s  build ok, warnings=0; ctest total=61 passed=61 failed=0 skipped=0 (platform-only=0); validation lines unexpected=0 (all=42)
  cmake-release    PASS     53s  build ok, warnings=0; ctest total=61 passed=61 failed=0 skipped=0 (platform-only=0); validation lines unexpected=0 (all=44)
  make-debug       PASS     39s  build ok, warnings=0; unit_tests rc=0, pass lines=42, skipped=0 (platform-only=0); validation lines=0
  make-release     PASS     40s  build ok, warnings=0; unit_tests rc=0, pass lines=42, skipped=0 (platform-only=0); validation lines=0
  checks           PASS     15s  check_glfw_free OK (archive lib/libabyssal_engine.a), check_frame_alloc OK, msys2_env.sh launcher copy SKIP
  ubsan            PASS     62s  build ok, warnings=0; ctest total=61 passed=61 failed=0 skipped=0 (platform-only=0); validation lines unexpected=0 (all=44)
  cmake-hardening  PASS     64s  build ok, warnings=0; ctest total=61 passed=61 failed=0 skipped=0 (platform-only=0); validation lines unexpected=0 (all=44)
  make-hardening   PASS     36s  build ok, warnings=0; unit_tests rc=0, pass lines=42, skipped=0 (platform-only=0); validation lines=0
GATE: PASS (8 lanes: cmake-debug cmake-release make-debug make-release checks ubsan cmake-hardening make-hardening)
```

## API v16 specification (written before the implementation, item 2)

Rules applied (engine.h `core.h` history, engine-contract.md section 8): additive only, v15 sources compile
unchanged; `ABYSSAL_ENGINE_API_VERSION` 15 -> **16** (`config.api_version` must match, hosts that use the macro
through `abyssal_engine_config_init` need no change); the static library is rebuilt with its host (no binary
compatibility promise, as for every previous version); new struct fields are appended at the END of the struct;
the deprecated v13 aliases (`abyssal_engine_color_format`, `ABYSSAL_COLOR_FORMAT_SWAPCHAIN`) are untouched; no
config knob is added (frame wait bound 2 s, 3 consecutive frame failures, 15 consecutive acquire timeouts stay
internal defaults of `engine_tuning`, documented).

1. **LOST getter** (`api/engine/lifecycle.h`, next to `abyssal_engine_last_error`):

   ```c
   abyssal_engine_status abyssal_engine_get_device_lost(const abyssal_engine* engine, uint8_t* lost);
   ```

   `[engine thread, any state]` (same entry checks as `abyssal_engine_get_memory_stats`). `*lost` = 1 once the
   renderer is LOST, 0 otherwise (no device yet, headless host, healthy renderer). LOST is sticky until
   `abyssal_engine_destroy`: `VK_ERROR_DEVICE_LOST`, a bounded GPU wait that timed out (hung GPU, bound 2 s),
   3 consecutive frame failures or 15 consecutive acquires without an image. While LOST every frame call returns
   `GRAPHICS_DEVICE_LOST_EXCEPTION` at once; the only recovery is destroy + create. Never allocates (frame path
   allowed). Errors: `NULL_POINTER_EXCEPTION` (engine or lost NULL; `*lost` untouched), `ENGINE_STATE_EXCEPTION`
   (destroyed instance), `ENGINE_THREAD_EXCEPTION`.

2. **Over-release counters** appended to `abyssal_engine_memory_stats` (`api/engine/memory_types.h`):

   ```c
   uint64_t over_release_count;          /* API v16: logical releases that subtracted more than the category held */
   uint64_t over_release_bytes;          /* API v16: sum of the excess bytes (the counter saturates at 0) */
   uint64_t retire_underflow_count;      /* API v16: retire-queue pending_release subtractions above the pending bytes */
   uint64_t retire_underflow_bytes;      /* API v16: sum of their excess bytes */
   ```

   Sources: `memory_accounting.over_release_count/bytes` and `retire_queue.pending_underflow_count/bytes`
   (Mission 0005 item 6). Always 0 in a correct engine; non-zero = an engine accounting bug to report. Filled by
   `abyssal_engine_get_memory_stats` (`engine_memory_fill_stats`), never reset (not affected by
   `reset_memory_peaks`).

3. Tests: headless (`011`/`015`: getter errors and value 0 without device, stats fields 0) and fake renderer
   (`033`: getter follows `renderer_is_lost`), real device fault test `059` for the LOST state. Docs: README API
   table, engine-contract.md section 8 (version, history, getter), architecture.md, frame-error-policy.md.

## Items (status, commits)

Engine branch `agent/dev-leader-opus/base-solid-1` (from fb8a629); launcher, apps/00, apps/01 same-named branches
from their `main`.

1. **LOST teardown without vkDestroy*** - DONE. `575bd22` fix (vkr_settleLostDevice: one bounded idle at the first
   teardown step; idle -> normal teardown, timeout / DEVICE_LOST -> device abandoned: no Vulkan destroy / free /
   wait call, host memory released), `74f9ab4` test (059: --wrap counters; hung GPU: 0 destroy/free, 0 waits,
   < 0.5 s, malloc balance 0, engine accounting 0; LOST with an idle device: destroyed normally), `c6d6753` fix
   (create_resources refuses a LOST renderer). Docs `86debbf` (frame-error-policy.md, engine-contract.md).
   Finding: on this machine (Intel 8086:7d67) a process ending with an abandoned device + swapchain alive
   sometimes stalled in termination for minutes (exit code 127 once); destroying the swapchain or the window
   before exit avoided it. 059 releases the abandoned objects itself after its checks (documented).
2. **API v16** - DONE. Spec above (written first, `9cbf6de`). `e900a91` feat (getter, 4 stats fields,
   renderer_is_lost in renderer.h, fake renderer LOST state), `6eb7d4d` test (015, 033, 039), docs `86debbf`,
   `4d74495`. apps/00 and apps/01 compile and link unchanged against a staged v16 install (engine, platform/glfw,
   launcher installed into a scratch prefix, apps built with ABYSSAL_LOCAL_PREFIX): 0 warnings, both main.exe linked.
3. **Gate filter on full messages + byte-exact helper check** - DONE. `4779734` (tst/gate_validation_scan.awk,
   tst/check_validation_filter.sh fixture self-test in the checks lane), `6651a47` (check_helper_copy.sh byte
   compare with od, launcher + both apps). Demonstration on the final cmake-debug logs: real captures 0
   unexpected / 42; the 030 capture with its VUID changed to VUID-VkGraphicsPipelineCreateInfo-layout-00756 (same
   summary line): new scanner 1 unexpected (lane FAIL), the fb8a629 scanner 0 (would pass). Missing final newline
   and CRLF copies detected (exit 1, first differing byte reported).
4. **App build_win.sh paths** - DONE. apps/00 `acfb220` + `04887fa`, apps/01 `023ec15` + `a28661c`
   (dev-junior-grok: verbatim bld/msys2_env.sh, build_win.sh through msys2_enter, ABYSSAL_LOCAL_PREFIX; Opus:
   Makefile header comment). `git grep msys64` on tracked build files: none left. Remaining machine paths outside
   scope: apps README.md lines (00: 185, 201; 01: 178, 197, 223) and apps/01 docs/doxygen/Doxyfile:10 (documentalist).
5. **VkPipelineCache** - DONE. `5dc2c45` feat (one in-memory cache per device, creation failure -> no cache,
   stderr line + pipelineCacheFailures), `ef7be30` test (059 builds and draws a real pipeline with and without the
   cache, cache destroyed once at teardown). Persistence documented as an additive follow-up.
6. **Launcher lane** - DONE. `4779734` (GATE_LAUNCHER=1: launcher Makefile clean/build/check lane, and the
   launcher in the CMake lanes). Launcher repo: `f47f3d8` (CMake links fontconfig on Windows: the baseline
   failure), `738175f` (test_unit keeps its assert() checks in Release with -UNDEBUG: -DNDEBUG compiled out the
   tested calls, 15 warnings + SegFault in cmake-release; first final gate run).
7. **Documented only** - DONE (`86debbf`): point A in frame-error-policy.md (follow-up
   VK_EXT_swapchain_maintenance1 + fallback, Android 13+); vkr_* hiding dropped, recorded in architecture.md.

## Final gate

`GATE_UBSAN=1 GATE_HARDENING=1 GATE_REQUIRE_GPU=1 GATE_LAUNCHER=1 engine/tst/run_gate.sh` on 4d74495 (+ launcher
738175f nested, apps on their branches next to it):

```
  cmake-debug      PASS     56s  build ok, warnings=0; ctest total=62 passed=62 failed=0 skipped=0 (platform-only=0); validation lines unexpected=0 (all=42)
  cmake-release    PASS     67s  build ok, warnings=0; ctest total=62 passed=62 failed=0 skipped=0 (platform-only=0); validation lines unexpected=0 (all=42)
  make-debug       PASS     37s  build ok, warnings=0; unit_tests rc=0, pass lines=42, skipped=0 (platform-only=0); validation lines=0
  make-release     PASS     39s  build ok, warnings=0; unit_tests rc=0, pass lines=42, skipped=0 (platform-only=0); validation lines=0
  checks           PASS     15s  check_glfw_free OK (archive lib/libabyssal_engine.a), check_frame_alloc OK, validation filter self-test OK, msys2_env.sh copies: launcher OK, apps/00_Abyssal_Engine_Demo OK, apps/01_Abysm_Labyrinth_of_Despair OK
  ubsan            PASS     63s  build ok, warnings=0; ctest total=62 passed=62 failed=0 skipped=0 (platform-only=0); validation lines unexpected=0 (all=44)
  cmake-hardening  PASS     62s  build ok, warnings=0; ctest total=62 passed=62 failed=0 skipped=0 (platform-only=0); validation lines unexpected=0 (all=42)
  make-hardening   PASS     40s  build ok, warnings=0; unit_tests rc=0, pass lines=42, skipped=0 (platform-only=0); validation lines=0
  launcher         PASS      5s  build ok, warnings=0; check rc=0: All tests passed
GATE: PASS (9 lanes: cmake-debug cmake-release make-debug make-release checks ubsan cmake-hardening make-hardening launcher)
```

CTest 62 = 61 engine/platform tests + launcher test_unit. Doxygen (engine Doxyfile, doxygen 1.18.0): 73 warnings
before and after, identical set (no new warning from the new API).

## Follow-ups

- Point A: optional present-fence path (VK_EXT_swapchain_maintenance1 / VK_KHR_present_wait) + fallback.
- Pipeline cache persistence: additive host API (get blob after builds, give it back at create).
- Abandoned device and process exit: decide whether hosts (platform/glfw runtime, apps) should destroy their
  window and terminate right after a LOST engine destroy (observed exit stall on Intel).
- Android: no new .c file, CMake source list unchanged; LOST teardown applies there too (not built here).
- Root/app README machine paths, apps/01 Doxyfile PATH line (documentalist).
