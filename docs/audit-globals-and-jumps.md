# Audit: `goto` and mutable global state (2026-11-25)

Scope: our own C/C++ sources in `abyssal-engine/engine`, `abyssal-engine/platform/glfw`,
`abyssal-engine/platform/android`, `abyssal-engine/launcher`, `apps/00_Abyssal_Engine_Demo`,
`apps/01_Abysm_Labyrinth_of_Despair`, `libs/c_utils`, `libs/vulkan_utils` (`.c`, `.h`, `.cpp`, `.hpp`,
production code AND tests).
Excluded: `third_party/`, `tools/archive/`, generated files (`launcher/src/resources/launcher_resource.c`,
produced by `glib-compile-resources`), design drafts (`docs/design/**/draft`), build trees.

Rules applied (user standing rules, skill `c-dev-best-practices`):
- no `goto`: early return + status codes (`return_codes` vocabulary), one helper per owned
  resource, cleanup functions safe on zero/partially initialised structs,
  `if (status != OK) { cleanup(&ctx); return status; }`;
- no mutable global / file-scope `static` / non-const `static` local. Allowed: `static const`
  tables, X-macro tables, `#define`, `static` functions. Callbacks needing data take a `void*`
  user parameter. A global forced by a platform/third-party API (C callback without user pointer)
  stays in the platform layer, is commented in place and listed below as an accepted exception.

Method: `grep -rnw goto`; a comment/string-aware scanner listing every file-scope declaration
that is not a function, type or `const` object, and every non-const `static` local; plus a grep
for `G_DEFINE_*`, `extern` objects, `_Thread_local`/`__thread`, and hidden-state libc calls
(`strtok`, `rand`, `localtime`, `setlocale`, ...). 139 files scanned.

## 1. `goto` (29 occurrences, all removed)

| # | file:line | what | proposed fix | owner |
|---|-----------|------|--------------|-------|
| G1 | engine/src/rendering/vulkan/vulkan_renderer.c:2317, 2336 | `goto failure` in surface/device bring-up | sequential status checks; the shared failure path becomes one `static` helper called before each `return` | devS |
| G2 | launcher/src/api/launcher_api.c:314-501 (12 sites, label `out:` 520) | single exit to restore locale and free state in `abyssal_launcher_run` | split the body into a helper returning a status; the caller does the `out:` cleanup once (restore locale, free state) | dev1 |
| G3 | launcher/src/core/launcher_state.c:311-328 (7 sites) | `goto fail` in `launcher_state_save` (INI set/save) | helper `write_state_to_ini()` returning 0/-1; caller frees the INI on every path | dev3 |
| G4 | apps/00_Abyssal_Engine_Demo/src/main.c:347-435 (8 sites, label `end:` 453) | single exit freeing root/config, launcher result, shaders | `main` = parse + helper `run_app(ctx)`; resources in an app context zero-initialised, one `app_context_cleanup()` safe on partial init | dev2 |
| G5 | apps/01_Abysm_Labyrinth_of_Despair/src/main.c (same 8 sites) | older copy of G4 | same change, kept textually consistent with 00 (only names/strings differ) | dev2 |

## 2. Mutable global / static state

### 2.1 Production code

| # | file:line | what | kind | proposed fix | owner |
|---|-----------|------|------|--------------|-------|
| A1 | launcher/src/api/launcher_api.c:56 | `static int registered` | once-flag (static local) | ask GLib instead of mirroring its state: register the GResource only if `g_resources_get_info("/abyssal/launcher/main_window.ui")` fails | dev1 |
| A2 | launcher/src/ui/app.c:45 | `static int done` | once-per-process flag (static local) | keep the flag on the object that owns the state: `g_object_get_data/set_data` on the default `PangoFontMap` (process-wide, outlives the GtkApplication restarts) | devL |
| A3 | launcher/src/ui/main_window.c:35 | `static GParamSpec *obj_properties[]` | file-scope array written in `class_init` | only used to install the property: local `GParamSpec*` in `class_init` | devL |
| A4 | platform/android/src/android_bridge.c:430 | `static android_bridge bridge` | static local (big struct off the glue-thread stack) | `calloc` in `android_main`, freed before return; failure -> log + `GameActivity_finish` | devL |
| A5 | platform/android/src/android_bridge.c:346 | `static char version[]` | static buffer | local array: `abyssal_engine_create` copies config strings into its arena (engine_core.c:142) | devL |
| A6 | platform/android/src/android_stdio.c:24 | `static int stdio_pipe[2]` | file-scope fds read by the logcat thread | read end passed through `pthread_create`'s `void*` argument | devL |
| A7 | platform/android/src/android_stdio.c:25 | `static int stdio_started` | once-per-process flag | the redirected state is the process's fd 1 itself: skip when `fstat(STDOUT_FILENO)` is already a FIFO | devL |

engine/src, platform/glfw/src, libs/c_utils, libs/vulkan_utils (`.c` and `.cpp`): no mutable global
found (scanner + manual cross-check of the libs, see section 4). platform/glfw installs no GLFW
error callback, so no forced global there.

### 2.2 Tests

Uniform pattern: the failure counter lives in `main` and is passed as `int* failures` to every
test function (CHECK macros increment `(*failures)`); callback counters go through the existing
user pointer of the callback (`host.user`, ...). Output and exit codes unchanged.

| # | file:line | what | proposed fix | owner |
|---|-----------|------|--------------|-------|
| T1 | engine/tst/011_test_api.c:34, 273, 333 | `failures`, `present_calls`, `surface_calls` | counter pointer; call counters via `host.user` | devS |
| T2 | engine/tst/013_test_core.c:36, 285 | `failures`, `static union arena_block` (1 KiB) | counter pointer; block = local of the test function | devS |
| T3 | engine/tst/014_test_determinism.c:39, 347 | `failures`, `static event_log log` in `main` | counter pointer; log `malloc`ed in `main` (too big for the stack), freed | devS |
| T4 | engine/tst/015_test_headless.c:36-39 | `failures`, `g_presents`, `g_rendered_frames`, `g_surface_frames` | counter pointer; counters in a struct reached through `host.user` / passed to the frame helper | devS |
| T5 | engine/tst/016_test_frame_alloc.c:34 | `failures` | counter pointer (wrap counters: exception X3) | devS |
| T6 | platform/glfw/tst/020_test_glfw_input.c:23, 193 | `failures`, `static uint32_t code[512]` | counter pointer; local array | dev3 |
| T7 | launcher/tst/test_unit.c:41 | `g_failures` | counter pointer | dev2 |
| T8 | platform/android/tst/010_test_android_input.c:24-25 | `g_checks`, `g_failures` | struct of counters passed by pointer | devL |

## 3. Accepted exceptions (documented in place)

| # | where | why it cannot go | confinement |
|---|-------|------------------|-------------|
| X1 | launcher/src/ui/{about_window,app,configuration_window,main_window}.c `G_DEFINE_TYPE` | the GObject macro emits `static <type>_parent_class`, `static <Type>_private_offset` and the type-id once-guard of `<type>_get_type()`; the GLib type system is process-wide and `class_init`/`get_type` take no user pointer | launcher UI layer (GTK) only |
| X2 | launcher/src/resources/launcher_resource.c:898 `static GStaticResource` | generated by `glib-compile-resources` (out of scope, listed for completeness) | launcher resources |
| X3 | engine/tst/016_test_frame_alloc.c:42-46 `g_counting`, `g_*_calls` | `ld --wrap=malloc` interposes libc's `malloc/calloc/realloc/free` signatures: no user pointer exists; this is the frame-allocation gate itself | test executable only, never linked into the engine |
| X4 | `*.cpp` Catch2 tests (engine/tst 000-006, libs/*/tst) | `TEST_CASE` expands to static auto-registration objects (third-party framework) | test executables only |
| X5 | process state owned by the C runtime / OS / libraries, not by a variable of ours: C locale (`setlocale`, launcher saves and restores it), process fds 1/2 (android_stdio), GLib resource registry (A1), default Pango font map (A2) | process-wide by definition | we only query/update them, no mirror global |
| X6 | engine/src/audio/steam/audio_steam_alloc.c `static steam_process_slot g_steam_slot` (Mission 0011) | the Steam Audio allocate/free callbacks (`IPLContextSettings`) take no user pointer, and the SDK may call them on its own threads: the only way back to the arena of the open spatial generation is one process-wide slot (claim flag, published arena descriptor, unpublished-pointer fault counter), all C11 lock-free atomics | one spatial generation per process (a second engine gets `SPATIAL_CONTEXT_BUSY`); written by the owner thread only (claim / publish / unpublish / release); the trampolines read it and never call the engine |
| X8 | engine/src/audio/steam/audio_steam_alloc.c `spill_system_alloc` (`malloc`) / `spill_system_free` (`free`) (Mission 0011; X7, a C++ shim, was withdrawn) | returning NULL from an SDK allocation is process-fatal (Windows `0xE06D7363`, Android SIGABRT); the owner's allocator hook is not callable on SDK threads. A full arena therefore spills to plain malloc with a header; a real OOM writes one fixed line and aborts | exactly these two file:function pairs (`engine/tst/check_frame_alloc.sh` section 8, with a negative control moving the call to another helper); charged to the owner's AUDIO ledger by sampling, never on the render path; first spill latches the sticky LOW/OFF degrade (`SPATIAL_MEMORY_OVERFLOW`) |

## 4. Status (2026-11-26, branch `agent/devl/no-goto-globals` in every repo)

All items G1-G5, A1-A7 and T1-T8 are fixed and integrated; only the accepted exceptions remain: X1-X5, plus X6 and
X8 added by Mission 0011 (X7, a C++ shim, was withdrawn before implementation).

| item | fix | commit (repo) |
|------|-----|---------------|
| G1 | `renderer_fail_resources()` helper, called before each `return` | ab6f235 (engine) |
| G2, A1 | `launcher_prepare_state()` + `launcher_run_ui()`; caller restores locale / frees state once; GResource probe via `g_resources_get_info` | a234722, 9df25c2 (launcher) |
| G3 | `write_state_to_ini()` helper, caller frees the INI | 0b70fdd, 240bb27 (launcher) |
| G4, G5 | `app_run` context zeroed in `main`, `app_run_start()` + `app_run_cleanup()` (safe on partial init) | 3fc82a3/864b3d2 (app 00), 204f548/0e81a5d (app 01) |
| A2, A3 | Pango font-map object data; local `GParamSpec*` | 5a05494 (launcher) |
| A4-A7, T8 | bridge `calloc`ed in `android_main`; local version buffer; pipe fd in the thread argument; redirect detected from fd 1 (FIFO); test counters struct | 7c7be6c (android) |
| T1-T5 | counters by pointer / through `host.user`; 014 log `malloc`ed | 4f981a7 (engine) |
| T6 | counter by pointer, local array | d880049 + 675b369 (engine) |
| T7 | counter by pointer | 38f90a1 (launcher) |

Gates: `grep -rnwE goto` over the 138 scanned files is empty; the scanner reports only X3
(016_test_frame_alloc.c) plus a false positive on the `return_codes.h` X-macro table.
Exported symbols of `libabyssal_engine.a` unchanged (73).
