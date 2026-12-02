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
