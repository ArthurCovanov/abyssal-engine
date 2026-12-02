# Sanitizers, hardening and static analysis (MSYS2 UCRT64 on Windows)

Status: verified on this machine, 2026-12-02. Mission 0005, item 8.
Every "VERIFIED" entry below was run; every "NOT AVAILABLE" entry was run and failed (or was checked and absent).

Toolchain used: MSYS2 UCRT64 gcc 16.2.0 (`x86_64-w64-mingw32`), cmake 4.5.1, ninja, cppcheck 2.22.0, gdb.
Extra packages installed for this study (see "Packages"): `mingw-w64-clang-x86_64-clang` (clang 23.1.6), `mingw-w64-clang-x86_64-compiler-rt`, `mingw-w64-ucrt-x86_64-cppcheck`.

## 1. Options matrix

| Tool | Environment | Status here | Evidence (real output) |
|---|---|---|---|
| UBSan, normal runtime | UCRT64 gcc | NOT AVAILABLE | `gcc -fsanitize=undefined p.c` → `ld.exe: cannot find -lubsan` (link fails) |
| UBSan, trap mode | UCRT64 gcc | VERIFIED | link OK; probes trap with SIGILL (rc 132) at the faulting line (see section 2) |
| ASan | UCRT64 gcc | NOT AVAILABLE | `gcc -fsanitize=address p.c` → `ld.exe: cannot find -lasan`; no `libasan*` under `/ucrt64` |
| ASan + UBSan (runtime) | clang64 clang 23.1.6 | VERIFIED on a probe only | `heap-buffer-overflow ... p_asan.c:2:62` plus `libclang_rt.asan_dynamic-x86_64.dll` frames |
| UBSan (runtime) | clang64 clang | VERIFIED on a probe only | `p_ub.c:3:80: runtime error: signed integer overflow: 2147483647 + 1 ...` |
| ASan on the engine | clang64 | NOT VERIFIED | Engine deps are not installed for CLANG64 (see section 5) |
| `-D_FORTIFY_SOURCE=2/3` | UCRT64 gcc | VERIFIED | compiles and links; runtime abort `*** buffer overflow detected ***` (probe) |
| `-fstack-protector-strong` | UCRT64 gcc | VERIFIED | links without `-lssp`; `__stack_chk*` symbols present |
| `-fcf-protection` | UCRT64 gcc | VERIFIED | compiles and links with the engine |
| `-fanalyzer` | UCRT64 gcc | VERIFIED | 78 files, 13.1 s, 14 unique findings (section 4) |
| cppcheck | UCRT64 package | VERIFIED | 0.7 s, 2 findings (warning/performance/portability) |
| Valgrind | MSYS2 | NOT AVAILABLE | `pacman -Ss valgrind` returns nothing; Valgrind is a Linux tool |
| Dr. Memory | MSYS2 | NOT AVAILABLE | `pacman -Ss drmemory` returns nothing |
| WSL (for Linux CI-like runs) | Windows | NOT AVAILABLE | `wsl.exe -l -v` reports the Windows Subsystem for Linux is not installed (no distro installed; not installed by this study) |
| Linux ASan+UBSan | Linux/WSL CI | NOT VERIFIED | No Linux environment on this machine |

Reference: `-fsanitize=address` with UCRT64 gcc:
```
ld.exe: cannot find -lasan: No such file or directory
collect2.exe: error: ld returned 1 exit status
```

## 2. UBSan trap mode (the workable sanitizer on this machine)

Flags (verified):
- compile: `-fsanitize=undefined -fsanitize-trap=all -fno-sanitize-recover=all`
- link: `-fsanitize=undefined -fsanitize-trap=all` (no runtime library is linked)

Probes (`gcc -O0 -g <flags>`, then run and `gdb -batch -ex run -ex bt`):

| Probe | Result |
|---|---|
| signed overflow `INT_MAX + c` | `Illegal instruction`, rc 132, `#0 main ... p_ov.c:3` |
| out-of-bounds array index | `Illegal instruction`, rc 132, `#0 main ... p_oob.c:3` |
| misaligned `int*` store | `Illegal instruction`, rc 132, `#0 main ... p_mis.c:3` |

Trap mode reports no message and no symbol: the only signal is SIGILL at the faulting site. Use gdb to locate it.

Engine run (CMake, Debug, flags above on C and C++, linker flags above; output in `/tmp/san/build-ubsan`):
- Build: ninja, 54 executables, 0 `FAILED:`.
- `ctest -E gpu --timeout 300`: **43/43 passed** (17.9 s). No trap, so no UB was reached by the pure suite.
- `ctest -R gpu` with `VK_ADD_LAYER_PATH=$(cygpath -w /ucrt64/bin)`: **18/18 passed**, and the Khronos validation layer was active (no "validation not checked" note, no SKIP).
- Findings from the UBSan run: **none** (no trap). Coverage limit: only code paths exercised by the tests are checked.

## 3. Hardening

Flags (verified):
- compile: `-O2 -D_FORTIFY_SOURCE=2 -fstack-protector-strong -fcf-protection`
- link: none extra

Evidence:
- Advisor claim "_FORTIFY_SOURCE on mingw needs libssp" is **refuted**: `gcc -O2 -D_FORTIFY_SOURCE=2 p.c -o fort2` links with rc 0 and no `-lssp`. Same for `-fstack-protector-strong -fcf-protection`. `-lssp` (`libssp.a` exists under `/ucrt64/lib`) is not needed.
- `-D_FORTIFY_SOURCE=2` detects an overflow at runtime: `*** buffer overflow detected ***: terminated`.
- `-D_FORTIFY_SOURCE=3` compiles and runs (probe only; not built for the engine).
- Engine, Release-type build with the flags: builds (0 FAILED), `ctest -E gpu`: **42/43**. The one failure is `abyssal_engine_frame_alloc_tests` (see section 6). The same failure occurs without the hardening flags (Release only), so it is not caused by hardening.
- Engine GPU tests with the hardening flags: **18/18** (with validation layer).
- Important: `CMakeLists.txt` appends its own `-O0 -DDEBUG` in Debug-like configs, and Release appends `-O3 -DNDEBUG`. Use the Release build type for hardening. In a `-O0` build, `_FORTIFY_SOURCE` is a no-op.

## 4. Static analysis

`gcc -fanalyzer` (UCRT64 gcc 16.2.0), all `engine/src/*.c` from the compile database:
- 78 files analysed, 13.1 s total. `engine/src/api/engine.c` was not analysed (my script's quoting of a `-D` value; to fix in a later run).
- 14 unique findings (duplicates from headers removed):

| Id | Count | Locations (file:line) |
|---|---|---|
| analyzer-out-of-bounds | 4 | `rendering/vulkan/renderer/renderer_device.c:573`; `rendering/vulkan/vulkan_pipeline_layout.c:92,93,94` |
| analyzer-malloc-leak | 5 | `audio/audio_engine.c:92,98,109`; `memory/allocator.c:43`; `rendering/vulkan/renderer/renderer_instance.c:122` |
| analyzer-double-free | 2 | `audio/audio_engine.c:95,105` |
| analyzer-null-dereference | 2 | `core/engine_core.c:314`; `rendering/vulkan/renderer/renderer_instance.c:589` |
| analyzer-use-of-uninitialized-value | 1 | `rendering/vulkan/renderer/renderer_device.c:435` |

These are analyzer reports, not confirmed bugs. Each needs manual triage before any fix; none was reviewed in this study.

`cppcheck 2.22.0` on `engine/src` (78 files, 0.7 s):
- `--enable=warning,performance,portability`: **2** findings: `memleakOnRealloc` at `audio/audio_engine.c:95`; `uninitvar` at `rendering/description/pass_description.c:158`.
- Adding `--enable=style`: 60 findings in total (unreadVariable 18, variableScope 14, constParameterPointer 12, constVariablePointer 8, constParameterCallback 5, others 3). Style is noise for triage; do not gate on it.

## 5. clang64 (ASan + UBSan) feasibility

- `pacman -S mingw-w64-clang-x86_64-clang mingw-w64-clang-x86_64-compiler-rt` installed (about 300 MB installed).
- Probe: `clang -O0 -g -fsanitize=address,undefined p_asan.c` links and reports the heap overflow. It must run with the CLANG64 environment (`MSYSTEM=CLANG64`, `/usr/bin/bash.exe -lc`): running from UCRT64 bash fails with `api-ms-win-crt-*.dll: cannot open` (environment mismatch, not a sanitizer failure).
- Engine: NOT built with clang64. It needs clang64 builds of vulkan, openal, cairo, freetype, libpng, zlib, glfw, inih, sqlite and c_utils. The existing deps under `/usr/local` (`/usr/local/lib`: `c_utils`, `vulkan_utils`, `sqlite`, `inih`, `catch2`) were built with UCRT64 gcc. Mixing gcc-built static `.a` into a clang link is plausible (both UCRT) but **not verified**. Estimated cost: one full dependency set for CLANG64 before any engine run.

## 6. Existing engine mechanisms (keep; they complement sanitizers)

- Allocator accounting: `engine/src/memory/memory_accounting.c`, `allocator.c`.
- Failure injection: `-Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free` in `engine/CMakeLists.txt` (lines ~341-583) for tests 016, 033, 038, 039, 048, 051, 054, 059.
- `engine/tst/check_frame_alloc.sh`: static gate for zero allocation in the frame path (runs as test `abyssal_engine_frame_alloc_check`, passes).
- Vulkan validation layer for GPU tests: `VkLayer_khronos_validation.json` is in `/ucrt64/bin`; set `VK_ADD_LAYER_PATH=$(cygpath -w /ucrt64/bin)`.

Resolved finding: `tst/016_test_frame_alloc.c` ("sanity: malloc while counting is counted") failed in a Release build (`-O3 -DNDEBUG`, also Makefile `-O2`), with and without hardening flags; Debug (`-O0`) passed. Root cause in the test build, not in the engine: the test source called `malloc` as a GCC builtin, which GCC assumes does not read or write program globals, so it loaded `g_malloc_calls` before the call and folded `g_malloc_calls == before + 1` to false (the call itself was emitted; the frame counts were 0 in both modes). Fix: the test sources defining `__wrap_*` interposers are compiled with `-fno-builtin-malloc -fno-builtin-calloc -fno-builtin-realloc -fno-builtin-free` (rule in `CONVENTIONS.md`, section 5), and the 016 sanity check now covers all four functions. Release is part of the Quality Gate (`CONVENTIONS.md`, section 5).

## 7. Cost / benefit

| Option | Cost | Benefit | Decision |
|---|---|---|---|
| UBSan trap | Near zero (no runtime; SIGILL at fault) | Catches signed overflow, OOB index, misalignment, etc. | Stage 1 |
| Hardening flags | Near zero compile time; Release-only | Stack smashing and buffer overflow abort at runtime | Stage 1, after 016 is fixed or excluded |
| gcc -fanalyzer | About 13 s, opt-in report | Static findings, many false positives | Stage 1, periodic report, not a gate |
| cppcheck | Under 1 s | Few, precise findings (warning/performance/portability) | Stage 1, periodic report |
| clang64 ASan | Deps build for CLANG64 (large) | Real heap/stack/use-after-free detection | Stage 3 (not verified for the engine) |
| Linux ASan+UBSan CI | Linux or WSL setup + CI job | Best coverage and tooling | Stage 2 (not verified here: no WSL) |

## 8. Staged plan

1. **Stage 1, this machine (now):**
   - Opt-in `SANITIZE=ubsan` (trap mode, flags in section 2) for a Debug build.
   - Opt-in `SANITIZE=hardening` (flags in section 3) for a Release build, after the 016 issue is resolved.
   - Periodic `-fanalyzer` and cppcheck reports (not gates); triage the 14 + 2 findings above.
2. **Stage 2, Linux/WSL CI:** ASan + UBSan (`-fsanitize=address,undefined -fno-sanitize-recover=all`), Valgrind where available. Not verified here: needs a Linux environment.
3. **Stage 3, optional:** clang64 ASan on Windows for the engine, once CLANG64 deps are built. Only after stage 1 is green.

## 9. Opt-in switch: exact flag sets

`SANITIZE=ubsan` (trap mode; verified: builds, 43/43 pure, 18/18 GPU):
- compile (C and C++): `-fsanitize=undefined -fsanitize-trap=all -fno-sanitize-recover=all`
- link: `-fsanitize=undefined -fsanitize-trap=all`
- CMake: `-DCMAKE_C_FLAGS=... -DCMAKE_CXX_FLAGS=... -DCMAKE_EXE_LINKER_FLAGS=...` (Debug build)

`SANITIZE=hardening` (verified: builds; pure 42/43 with the 016 issue above, GPU 18/18):
- compile (C and C++): `-D_FORTIFY_SOURCE=2 -fstack-protector-strong -fcf-protection` (use a Release build type, so that the optimisation level is set by CMake)
- link: none extra (`-lssp` not needed)

**Wired (Dev Leader, Mission 0005):** `engine/Makefile` `SANITIZE=ubsan|hardening` (any other value
stops the build), `engine/CMakeLists.txt` `-DABYSSAL_SANITIZE=ubsan|hardening` (applies to every target of
`engine/`). Verified after wiring: CMake `-DABYSSAL_SANITIZE=ubsan -DABYSSAL_WERROR=ON`: build OK, ctest
61/61 (GPU tests and 059 included, validation layer active); Makefile `./build_win.sh SANITIZE=ubsan WERROR=1`
then `unit_tests`: both rc 0. `hardening` checked with `make -n` only (flags present); run it with `MODE=release`.

`SANITIZE=asan`: **not wired**. Not available on UCRT64 gcc. On clang64 it works on a probe only; the engine is not verified.

## 10. Advisor claims: verdicts

1. "UCRT64 gcc 16 has libasan": **refuted** (`cannot find -lasan`).
2. "`-fsanitize=undefined -fsanitize-trap=all -fno-sanitize-recover=all` needs no runtime": **confirmed** (links; traps with SIGILL; engine suite passes).
3. "`_FORTIFY_SOURCE` on mingw needs libssp": **refuted** (links without `-lssp`; runtime abort works).
4. "clang64 ASan+UBSan is the better Windows option": **partly confirmed** (ASan works on a probe); not verified for the engine.
5. "Linux/WSL CI is the gold standard": **not verified here** (WSL not installed); general recommendation only.

## Packages installed by this study

- `mingw-w64-clang-x86_64-clang` 23.1.6 (plus its dependencies: libunwind, libc++, lld, llvm-tools, crt, headers, winpthreads, etc.)
- `mingw-w64-clang-x86_64-compiler-rt`
- `mingw-w64-ucrt-x86_64-cppcheck` 2.22.0 (plus `pcre`)
- Already present, not changed: `mingw-w64-ucrt-x86_64-vulkan-validation-layers` 1.4.363.0-1
