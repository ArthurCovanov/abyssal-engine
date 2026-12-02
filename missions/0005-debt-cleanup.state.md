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

## Plan / ownership (final)

| Item | Owner | Commits on this branch |
|---|---|---|
| 1 hard-coded paths | dev-junior-gemini, fixed by Dev Leader | 44e13f7, 43efc10 (merge a573dab); launcher af920c4, 17f9a8f; android a50cb26 |
| 2a split vulkan_renderer.c | dev-leader-opus | 374c8ff; android a27cbf3 |
| 2b split engine.h | dev-senior-sol | b09b273 (merge 772131b) |
| 3/4/5 Vulkan allocations, version, error path | dev-leader-opus (+ advisor) | 46b627e, 34c192e, ab5b002, 758fcec, 1e9947d |
| 6 memory_release over-release | dev-junior-grok | beab035, 7c46625, e922a19 (merge f67c40c) |
| 7 warnings | dev-junior-grok (code), dev-leader-opus (build) | 398504f, db60a51, 4423411 (merge 8cf2b5b), d57e76b, 0a81b60; android c0430f3 |
| 8 sanitizers doc | dev-junior-claude (+ advisor, claims verified) | 423e275 (merge d842ea9), dbf68c5, e5872f1 |
| docs follow-ups | dev-leader-opus | e975569 |

## Split plan (item 2) — as executed

vulkan_renderer.c (3275 lines) cut by concern, pure move by script (line ranges, byte-for-byte), in a dedicated
`rendering/vulkan/renderer/` directory (the renderer pieces share one private state and one internal header):

| File | Lines (tip) | Content |
|---|---|---|
| `vulkan_renderer.c` | 255 | state + lifecycle entry points (setup, init, create/resize/destroy resources, shutdown) |
| `renderer/renderer_instance.c` | ~600 | string lists, layers, version negotiation, instance, debug report, GPU list |
| `renderer/renderer_device.c` | ~940 | GPU choice (queue families, extensions, swapchain support, 1.1 check), device, queues, pool, fences, device wait |
| `renderer/renderer_swapchain.c` | ~620 | swapchain, views, framebuffers, per-image sync, memory estimate |
| `renderer/renderer_pipelines.c` | 256 | pipeline registration / build |
| `renderer/renderer_frame.c` | ~610 | frame path + error policy |
| `renderer/renderer_commands.c` | 278 | command recording, buffers, uploads, test hooks |
| `renderer/renderer_internal.h` | 102 | step codes, shared types, `vkr_` prototypes |

Cross-file helpers became external with the `vkr_` prefix; file-local ones stay `static`. `nm` at the move commit:
all 658 baseline symbols unchanged, +20 `vkr_*`. Build lists updated together (Makefile_engine, CMakeLists.txt, Android
CMakeLists.txt, check_frame_alloc.sh). engine.h (2697 lines, dev-senior-sol): umbrella `engine.h` (112 lines) + 16
self-contained domain headers in `api/engine/`; `gcc -E -P` / `g++ -E -P` output identical, `nm` identical, each
sub-header compiles alone (C11, C++17), installed-tree C and C++ consumers build; install copies `engine/`.

## Decisions

- **Error path (item 5)**: `docs/design/frame-error-policy.md`. Acquired image that cannot be submitted: empty batch
  that only waits the acquire semaphore + swapchain recreation (nothing presented); bounded waits (2 s fences, 2 s
  acquire); sticky LOST on DEVICE_LOST or 3 consecutive frame failures (acquire timeouts not counted); completion only
  on VK_SUCCESS. No API change. Advisor agreed except it proposed presenting after the empty submit (rejected: needs a
  layout transition the failed command buffer cannot do, and would present a non-frame).
- **memory_release (item 6)**: saturate at 0 + anomaly counters + DEBUG stderr line (no abort, no API churn), also for
  release_forced / cancel / commit and retire-queue pending bytes. Public counters = API v16 follow-up.
- **Allocations (item 3)**: renderer setup allocations stay C library allocations (recorded deviation) but every one is
  checked with full rollback; routing them through the engine allocator would make them budget-refusable (behaviour change).
- **Step codes**: `RENDERER_VULKAN_VERSION_FAILURE` was 26 = `VULKAN_PIPELINE_ATTACHMENT_LIMIT_FAILURE`: now unique.
- **Warnings (item 7)**: set on by default, `-Werror` opt-in (`WERROR=1`, `-DABYSSAL_WERROR=ON`) and on in the gate;
  installed libs as `-isystem`; Android: engine target only.

## Per-item result

1. Paths: engine CMake prefix and build_win.sh (engine, launcher) derived (env / `cygpath` / `MSYSTEM_PREFIX` / compiler
   location), `check_glfw_free.sh` derives `nm`, docs updated, android `.idea/deploymentTargetSelector.xml` untracked.
   Left (out of scope): `platform/glfw/{build_win.sh,Makefile,tst/run_gpu_set.sh}`, root `README.md`, launcher vault/graph
   notes, android README/notes. Kept on purpose: test inputs `"C:/x"`, `C:/Windows/...` (tst 017/019/020).
2. Split: done (above).
3. Allocations: every setup allocation checked (instance lists, layer enumeration — A5, debug callback, queue families,
   formats/present modes, queue create infos — `pushBackSet` removed, image views with partial rollback, swapchain images,
   physical devices: `vkuGetPhysicalDevices` returned success with a NULL array on OOM, a crash found by the new sweep).
   059 sweep: every allocation of init + create_resources failed in turn, no crash, 0 leaked block.
4. Version: already compliant (instance min(loader, 1.1), device version checked, 1.1 core only, Android manifest
   `0x00401000`); the SOA "1.3 hard-coded" claim was wrong. Docs completed.
5. Error path: implemented + test 059 (real GPU, validation layer, 0 messages).
6. memory_release: done, tests in 028.
7. Warnings: 96 unique warnings with the new set -> 0. 9 undeclared, unreferenced globals of the dead audio/threads
   modules became `static` (`abyssalAudioEngine*`, `abyssalThreadsManager*`, `load_ogg`; no header declares them).
8. Sanitizers: `docs/design/sanitizers.md`: UBSan trap mode works on UCRT64 gcc; ASan / UBSan runtime do not link there;
   fortify needs no libssp; clang64 ASan works on a probe only; no WSL / Valgrind / Dr. Memory here. Switch wired.

## Final Quality Gate (tip, gate with WERROR on)

CMake `-DABYSSAL_WERROR=ON`: build OK, 0 warnings; ctest **61/61 passed, 0 skipped** (60 baseline + 059; validation
layer active). Makefile `WERROR=1` build + `unit_tests` OK, 0 warnings ("All Vulkan fault tests passed"). check_glfw_free
OK, check_frame_alloc OK. `ABYSSAL_SANITIZE=ubsan`: ctest 61/61; Makefile `SANITIZE=ubsan WERROR=1`: lib + unit_tests rc 0.
`nm` vs baseline: no declared public symbol removed; + `renderer_test_inject_fault`, `renderer_is_lost`, 24 `vkr_*`;
- the 9 dead undeclared symbols above.

## Follow-ups / open questions

- Expose LOST state, failure limit / timeouts and over-release counters in the public API (v16)?
- `platform/glfw` hard-coded paths; a GPU copy of 059 there.
- Android build not verified here (no NDK); shared source manifest; untrack all of `.idea/`.
- libs/vulkan_utils getters do not check malloc; stale objects in `libs/*/obj` from another machine.
- tst 016 fails in Release (-O3) ("malloc while counting is counted"): pre-existing, found by the sanitizer study.
- Commit 34c192e does not build alone (its header change landed in ab5b002); the branch tip is green.

## Review correction cycle 1 (reviewer: CHANGES REQUIRED on e71717a)

Branch `agent/dev-leader-opus/review-fixes-1` from e71717a (worktree `.worktrees/opus-fixes1`); launcher repo branch
`agent/dev-leader-opus/review-fixes-1` from 17f9a8f (worktree `.worktrees/opus-fixes1-launcher`). Scope kept off tst/016*
(parallel Opus run on `agent/dev-leader-opus/test016-fix`). Every reviewer claim was confirmed in the source before fixing.

| Fix | Result | Commits |
|---|---|---|
| 1 [High] unbounded idle after a timeout | `vkr_waitDeviceIdle` is bounded (fence wait of every slot + release fence, then `vkDeviceWaitIdle` only on confirmed completion); timeout = hung GPU = LOST; every frame-path idle checked (OUT_OF_DATE acquire, recreate, surface loss, resize); release of an acquired image not confirmed in time = LOST, nothing destroyed; fault points IMAGE_FENCE_TIMEOUT and IDLE_TIMEOUT | 59d2c56 |
| 2 [High] old swapchain leak / undefined handle | new handle in a local, stored only on success; old swapchain destroyed after any create attempt (retired even on failure); new swapchain destroyed on enumeration failure; failed recreation leaves no swapchain and is retried at the next acquire, counted (LOST on 3rd); acquire timeouts limited (`renderer_lost_acquire_timeouts`, 15); fault points SWAPCHAIN_CREATE / SWAPCHAIN_IMAGES | 59d2c56 |
| 3 [Medium] present errors not queued | OUT_OF_DATE/SUBOPTIMAL/SURFACE_LOST treated as queued; other errors: bounded idle then swapchain + per-image semaphores rebuilt (or LOST); submit bookkeeping completed before present; the PRESENT fault now skips the real call | 59d2c56 |
| 4 [Low] injector in production | injector and fault checks only with `ABYSSAL_TEST_HOOKS` (059 links the 4 renderer sources rebuilt with it, CMake object library + Makefile rule); production `nm`: `renderer_test_inject_fault` and `vkr_takeFault` gone, + `vkr_frameWaitTimeout`. `vkr_*` not hidden: impossible across TUs of a static archive without a partial link (ld -r + objcopy), not cheap | 59d2c56 |
| 5 [Low] cygpath without check | `native_path` helper (cygpath when available, POSIX path otherwise) in engine and launcher build_win.sh | c5e8189; launcher 8c4c1da |
| 6 [Low] retire queue silent saturation | `pending_underflow_count/bytes` + DEBUG line, test in 035, contract sentence (dev-junior-grok; dev-junior-gemini did not respond: rate limit) | dfa4afc, 4038e7d, 6c29c4c (merge 4925432) |
| tests | 059: 13 new scenarios, see `docs/design/frame-error-policy.md` § Tests | bdf4b5c |

Negative check (real run): with the pre-R1 present handling restored temporarily, 059 failed the hung-GPU present
case and the layer reported 5 messages (in-use framebuffer, semaphore, swapchain destroyed); restored afterwards.

Gate (gate script, WERROR on, VK_ADD_LAYER_PATH set): CMake build 0 warnings; ctest **61/61 passed, 0 skipped**
(059 4.64 s, 26 checks ok, 0 validation messages); Makefile `WERROR=1` build + `unit_tests` OK, 0 warnings ("All
Vulkan fault tests passed", "035_test_retire_queue: OK"); check_glfw_free OK; check_frame_alloc OK; UBSan
(`-DABYSSAL_SANITIZE=ubsan -DABYSSAL_WERROR=ON`) build OK, ctest 61/61.

Advisor (Vulkan) on fixes 1-3: 2, 3, 4, 5, 6 valid. Residual risks accepted and documented in the policy note:
`vkDeviceWaitIdle` after fence confirmation is unbounded for the presentation engine itself (no 1.1 core
alternative; follow-up `VK_EXT_swapchain_maintenance1`); shutdown of a timeout-LOST renderer destroys objects
that may still be in use (follow-up: leak device + instance instead).

## Gate script + integration check (dev-leader-opus, branch agent/dev-leader-opus/gate-script from 2b0f668)

- `engine/tst/run_gate.sh` (`make -C engine gate`): lanes cmake-debug, cmake-release, make-debug, make-release,
  checks; optional ubsan (`GATE_UBSAN=1`) and cmake-hardening + make-hardening (`GATE_HARDENING=1`); asserts 0
  warnings, 0 unexpected validation messages (negative controls excepted), lists skips, `GATE_REQUIRE_GPU=1`
  fails on any skip. Out-of-tree `build-gate/` (gitignored by `build-*/`). Documented in CONVENTIONS section 5.
- Git Bash trap: `engine/bld/msys2_env.sh` (copy in launcher `bld/`), sourced by engine/launcher `build_win.sh` and
  the gate: genuine MSYS2 UCRT64 check (MSYSTEM, MSYSTEM_PREFIX, /usr/bin/pacman, gcc + pkg-config from the
  prefix), else re-exec in `<msys2>/usr/bin/bash.exe -lc` (root derived: MSYS2_ROOT, own root, pacman/gcc/where.exe,
  parent chain of script/cwd), else exit 2 with the fix. Found while testing: the two msys runtimes do not share
  the environment (cwd and GATE_*/ABYSSAL_*/VK_*/VULKAN_*/MSYS2_ROOT forwarded as arguments) and the caller's
  `MSYS2_ARG_CONV_EXCL=*` must not be forwarded (the gate also gives cmake native paths).
- Merged tree 2b0f668 (+ gate commits, no source change), full gate from Git Bash (re-exec) and from MSYS2 UCRT64,
  `GATE_UBSAN=1 GATE_HARDENING=1 GATE_REQUIRE_GPU=1`: **PASS, 8 lanes**, 373 s. CMake Debug / Release / UBSan /
  hardening: 0 warnings, ctest 61/61, 0 skipped, 0 unexpected validation messages (20-22 from negative controls);
  Makefile debug / release / hardening `WERROR=1`: 0 warnings, unit_tests rc 0 (016 and 059 passed), 0 skips;
  check_glfw_free + check_frame_alloc OK. Hardening needs no libssp: the UCRT64 CRT provides `__stack_chk_fail`
  and `__memcpy_chk` (both referenced by the archive). Negative check: layer path broken + `GATE_REQUIRE_GPU=1`:
  FAIL, 8 skipped.
- Remaining: `platform/glfw/build_win.sh` still hard-codes `/c/msys64` (out of this scope); launcher not buildable on
  this machine (gtk4 not installed, same in genuine MSYS2); Linux path of the scripts only checked by simulating
  `uname` (no Linux / WSL here).
