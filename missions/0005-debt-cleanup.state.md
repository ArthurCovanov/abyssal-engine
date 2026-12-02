# Mission 0005 — state (Dev Leader: dev-leader-opus)

Branch: `agent/dev-leader-opus/debt-cleanup-1` (from `agent/claude/debt-cleanup-1` @ 00cb193).
Worktree: `<workspace>/.worktrees/opus-0005` (engine repo).

## Step 0 — environment and baseline (2026-12-02)

Environment fixes (machine setup, no repo change):
- Builds must run inside MSYS2's own bash (`/c/msys64/usr/bin/bash -lc`, `MSYSTEM=UCRT64`): from git-bash,
  `make` recipes fail ("Cannot create temporary file in C:\WINDOWS\") because a POSIX `TMPDIR=/tmp`
  is not a valid native path for gcc/ld.
- `/usr/local` was empty after the toolchain reinstall: installed `third_party/{catch2,inih-r61,sqlite-amalgamation-3510200}`
  and `libs/{c_utils,vulkan_utils}` with `make install` (workspace root `make third-party` + libs).
- Vulkan validation layer is installed (`/ucrt64/bin/VkLayer_khronos_validation.json`) but not registered with
  the loader: GPU tests need `VK_ADD_LAYER_PATH=$(cygpath -w /ucrt64/bin)`; without it the 8 negative-control
  GPU tests are skipped and validation is "not checked".
- GPU: Intel(R) Graphics (Vulkan instance 1.4.321 loader). Real GPU tests run.

Baseline (clean tree, HEAD 00cb193, gcc 16.2.0, cmake 4.5.1, ninja 1.13.2):
- CMake configure/build: OK, 0 warnings (`-Wall`).
- ctest (no layer path): 60/60 passed, 8 skipped (GPU negative controls: validation layer not found).
- ctest GPU subset with `VK_ADD_LAYER_PATH`: 18/18 passed, 0 skipped, "no validation message".
- Makefile `build_win.sh` + `unit_tests`: OK, 0 warnings; all suites print "passed"; `check_glfw_free` OK; `check_frame_alloc` OK.
- `nm -g --defined-only lib/libabyssal_engine.a`: 658 defined global symbols (saved as reference for the split).

## Plan / ownership

| Item | Owner | Branch |
|---|---|---|
| 1 hard-coded paths | dev-junior-gemini | agent/dev-junior-gemini/0005-paths |
| 2a split vulkan_renderer.c | dev-leader-opus | (this branch) |
| 2b split engine.h | dev-senior-sol | agent/dev-senior-sol/0005-engine-h-split |
| 3/4/5 Vulkan allocations, version, error path | dev-leader-opus (+ advisor) | (this branch) |
| 6 memory_release underflow | dev-junior-grok | agent/dev-junior-grok/0005-memory-release |
| 7 warnings | dev-leader-opus + juniors after the split | |
| 8 sanitizers doc | dev-junior-nemotron (+ advisor) | agent/dev-junior-nemotron/0005-sanitizers |

## Progress

- [x] Step 0 baseline
