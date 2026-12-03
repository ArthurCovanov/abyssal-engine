# Mission 0008 - state (dev-leader-opus)

Branches `agent/dev-leader-opus/solid-abi-2`: engine (from `agent/claude/solid-abi-2` 9872435), launcher, apps/00,
apps/01, platform/android (from their `main`: 738175f, 04887fa, a28661c, 3565ecb). Worktrees under
`<workspace>/.worktrees/subagent-sa-0-97144dc1/` with the real layout (engine `abyssal-engine/`, nested
`abyssal-engine/launcher` and `abyssal-engine/platform/android`, `apps/<app>`).

## Step 0 - baseline (before any change)

Branch at 9872435 + the state file only (2bd5205), `GATE_UBSAN=1 GATE_HARDENING=1 GATE_REQUIRE_GPU=1 GATE_LAUNCHER=1`,
probe: validation layer loaded, 2 physical devices. First run: FAIL, `abyssal_launcher_test_unit` (cmake-debug) asserts
on `fopen("tst/out/test_config.ini")`: a fresh launcher worktree has no `tst/out/` (gitignored; the launcher Makefile
creates it, its CMake test path does not). Environment fix only (`mkdir launcher/tst/out`, nothing committed; latent
launcher test bug reported). Second run:

```
  cmake-debug      PASS     49s  build ok, warnings=0; ctest total=62 passed=62 failed=0 skipped=0 (platform-only=0); validation lines unexpected=0 (all=44)
  cmake-release    PASS     53s  build ok, warnings=0; ctest total=62 passed=62 failed=0 skipped=0 (platform-only=0); validation lines unexpected=0 (all=44)
  make-debug       PASS     32s  build ok, warnings=0; unit_tests rc=0, pass lines=42, skipped=0 (platform-only=0); validation lines=0
  make-release     PASS     36s  build ok, warnings=0; unit_tests rc=0, pass lines=42, skipped=0 (platform-only=0); validation lines=0
  checks           PASS     12s  check_glfw_free OK (archive lib/libabyssal_engine.a), check_frame_alloc OK, validation filter self-test OK, msys2_env.sh copies: launcher OK, apps/00_Abyssal_Engine_Demo OK, apps/01_Abysm_Labyrinth_of_Despair OK
  ubsan            PASS     61s  build ok, warnings=0; ctest total=62 passed=62 failed=0 skipped=0 (platform-only=0); validation lines unexpected=0 (all=44)
  cmake-hardening  PASS     62s  build ok, warnings=0; ctest total=62 passed=62 failed=0 skipped=0 (platform-only=0); validation lines unexpected=0 (all=44)
  make-hardening   PASS     35s  build ok, warnings=0; unit_tests rc=0, pass lines=42, skipped=0 (platform-only=0); validation lines=0
  launcher         PASS      6s  build ok, warnings=0; check rc=0: All tests passed
GATE: PASS (9 lanes: cmake-debug cmake-release make-debug make-release checks ubsan cmake-hardening make-hardening launcher)
```

## Step 1 - audit of the table, verified in source (9872435)

Method: every public declaration of `engine/src/api/engine/*.h` with a non-const pointer parameter was listed
(script over the headers, comments stripped), then each write site read.

| Struct (public getter) | Write site at 9872435 | Grew? | Verdict |
|---|---|---|---|
| `abyssal_engine_memory_stats` (`get_memory_stats`) | `engine_memory_control.c:190` memset `sizeof(*stats)` + stores to `:252` | v16: +32 bytes (616 -> 648 on 64-bit), v13: `live[]` 2 -> 5 (mid-struct) | **unsafe now** - fixed |
| `abyssal_engine_memory_failure` (`last_memory_failure`) | `engine_memory_control.c:79` memset | no (48) | unsafe pattern - fixed |
| `abyssal_engine_frame_stats` (`frame_end`, **and `abyssal_engine_frame`**) | `engine_frame.c:411` memset + stores, `engine_transient_frame_stats` | v12 `over_budget_mask`, v13 `transient_*` | unsafe pattern - fixed. The table missed `abyssal_engine_frame` (`frame_loop.h:25`), which fills the same struct through `frame_end`. |
| `abyssal_engine_frame_info` (`frame_begin`) | `engine_frame.c:236` `*info = frame->info` | v13 `transient_status` | unsafe pattern - fixed; the frame is mutated from `:179`, so the size is checked at the public entry before `engine_frame_begin` |
| `abyssal_engine_asset_stats` (`get_asset_stats`) | `engine_assets.c:726` memset | no (64) | unsafe pattern - fixed |
| `abyssal_engine_mesh_asset` (`asset_mesh`) | `engine.c:817` memset BEFORE `entry_check` + `engine_assets.c:669` | no (32) | unsafe pattern - fixed (and the pre-check memset removed: a refused call writes nothing) |
| `abyssal_engine_audio_asset` (`asset_audio`) | `engine.c:830` memset BEFORE `entry_check` + `engine_assets.c:679` | no (24) | unsafe pattern - fixed (same) |
| `abyssal_engine_gpu[]` (`list_gpus`) | `renderer_instance.c:594-596` (and `fake_renderer.c:447`) | no (264) | **same class, included (deviation, see D3)**: `capacity` counts elements, the element itself is unversioned, so a grown element overflows a stale array by `capacity x growth` |
| `abyssal_engine_config` (`config_init`) | `engine.c:70` memset `sizeof(*config)` | no in v16 (208) | latent; size frozen with `_Static_assert` (rule 6), documented; reads gated by `api_version` at create |
| `abyssal_engine_host` | input only | - | no size of its own: documented latent, size frozen (56) |
| `AbyssalReturnInfo` returned **by value** (`last_error`) | `engine.c:113` | no | not in the table: a by-value struct return is written by the callee into caller storage (hidden pointer), so growth would overflow it too. Frozen with `_Static_assert` (= 4 pointers on every ABI) and documented; no negotiation (would need a new signature for a type shared with c_utils-style return codes). |
| handles (`abyssal_engine_buffer`, `_texture`, `_sampler`, `_binding_set`, `_graphics_pipeline`, `_asset`) via `create_*` / `load_asset` / `asset_texture` `out` | `out->id = 0` + id store | no (8) | safe: one `uint64_t id`; frozen with `_Static_assert` |
| `get_device_lost` `uint8_t*`, `unload_unused_assets` `uint32_t*`, `asset_bytes` `const void**`/`uint64_t*`, `frame_acquire` (`acquired_frame**`, enum), `frame_extent`, `cmd_transient_*` | scalars / pointers | - | safe |
| `step_info`, reclaimer `need`, `acquired_frame`, `cmd` | engine-owned, given to the host | - | safe (host reads at most its own, smaller or equal, layout) |
| `config` / `host` / `app` / `*_desc` as inputs | read | - | out of scope (reads). Note in open questions: input descriptors are negotiated only by the host-wide `api_version`. |

Advisor / reviewer claims checked: the reviewer's line numbers are exact; the advisor's list (5 structs) misses
memory_stats' siblings mesh/audio/memory_stats itself; both missed `abyssal_engine_frame` and the by-value
`last_error` return. Historical layouts: `memory_stats` v12 is NOT a prefix of the current layout (`live[]` grew from
2 to 5 at v13, mid-struct), which confirms that only append-only snapshots can be published.

## Step 1 - API specification (written before the implementation)

### Rules (every negotiated getter)

1. Each getter gains a `uint32_t <x>_size` argument placed right after the output pointer it describes; the caller
   passes `sizeof` of its own object (`sizeof(stats)`, `sizeof(*p)`, `sizeof(gpus[0])` for the array element).
2. Accepted sizes: a **published snapshot size** of that struct, or any size `>= sizeof(current struct)`.
   Everything else (0, 1..3, a mid-field size, a size between two fields, a pre-v16 historical size) returns
   `INVALID_PARAMETER_EXCEPTION` and writes nothing. No clamping, never a partial field.
3. Published snapshots: **the list starts at v16** (the version that introduces the argument). In v16 the only
   accepted size is therefore `>= sizeof(v16 struct)`; when a later version appends fields it adds the v16 size
   (an `offsetof` of its first new field) to the snapshot table of that struct. A snapshot size writes exactly that
   prefix of the current layout; a size `> sizeof(current)` writes `sizeof(current)` and leaves the tail untouched.
   Pre-v16 layouts (e.g. v15 `memory_stats`, 616 bytes on 64-bit; v12 `frame_info`, 72 bytes) are deliberately NOT
   published: no pre-v16 caller can pass a size, so accepting them could only produce the "legacy fill" the
   contract forbids (the old-layout test proves the refusal).
4. Order of the checks, all before any store: `entry_check` (NULL engine -> NULL_POINTER_EXCEPTION, destroyed ->
   ENGINE_STATE_EXCEPTION, other thread -> ENGINE_THREAD_EXCEPTION), then the NULL checks of the call, then the size.
   Where a NULL output is legal today (`frame_begin` info, `frame_end` / `frame` stats) a NULL pointer means "no
   output" and its size is ignored (pass 0); it is never read as size 0. `frame_begin`: a bad info size refuses the
   call, the frame is NOT opened. `frame_end`: a bad stats size refuses the call, the frame stays open (call
   `frame_end` again with a valid size). `frame`: the stats size is checked before `frame_begin` (a refused call opens
   no frame). `list_gpus`: the size is checked with the NULL checks, before Vulkan is touched.
5. `asset_mesh` / `asset_audio`: a refused call (engine, NULL, size) writes nothing (they used to zero `*out` before
   `entry_check`); after the checks, an error of the handle or type still zeroes the accepted prefix (documented
   "on error *out is zeroed" kept for those errors).
6. Implementation: one header-only helper `engine/src/core/engine_abi.h` (no new .c file, so no build list changes in
   CMake / Makefile / android CMake): `engine_abi_out_size(size, current, snapshots, count)` returns the byte count to
   write (0 = refused); the getters fill a full local struct (or the engine's own copy) and `memcpy` that prefix.
   The `_Static_assert`s of the frozen layouts live in the same header.
7. Frozen layouts (`_Static_assert`): `ABYSSAL_MEMORY_CATEGORY_COUNT == 4`, `ABYSSAL_RESOURCE_KIND_COUNT == 5`,
   `ABYSSAL_ENGINE_GPU_NAME_SIZE == 256`, every handle `== sizeof(uint64_t)`, `AbyssalReturnInfo == 4 pointers`; and on
   64-bit targets (all shipped ABIs: Windows x64, Linux x86-64, Android arm64-v8a / x86_64) the exact v16 sizes:
   `category_stats` 80, `physical_stats` 40, `memory_stats` 648, `memory_failure` 48, `frame_stats` 104,
   `frame_info` 80, `asset_stats` 64, `mesh_asset` 32, `audio_asset` 24, `gpu` 264, `config` 208, `host` 56.
   A layout change therefore fails the build until a snapshot entry (and, for config/host, a negotiation) is added.
8. API version: **stays 16** (decision 2 kept: v16 is unreleased, nothing pushed). The v16 history line in `core.h`
   and engine-contract.md loses "additive: v15 sources compile unchanged" (the nine getters now take a size).

### Declarations (v16 final)

```c
abyssal_engine_status abyssal_engine_get_memory_stats(const abyssal_engine* engine, abyssal_engine_memory_stats* stats,
                                                      uint32_t stats_size);
abyssal_engine_status abyssal_engine_last_memory_failure(const abyssal_engine* engine,
                                                         abyssal_engine_memory_failure* failure, uint32_t failure_size);
abyssal_engine_status abyssal_engine_frame_begin(abyssal_engine* engine, uint64_t now_ns, const abyssal_engine_event* events,
                                                 uint32_t event_count, abyssal_engine_frame_info* info, uint32_t info_size);
abyssal_engine_status abyssal_engine_frame_end(abyssal_engine* engine, abyssal_engine_frame_stats* stats,
                                               uint32_t stats_size);
abyssal_engine_status abyssal_engine_frame(abyssal_engine* engine, uint64_t now_ns, const abyssal_engine_event* events,
                                           uint32_t event_count, abyssal_engine_frame_stats* stats, uint32_t stats_size);
abyssal_engine_status abyssal_engine_get_asset_stats(const abyssal_engine* engine, abyssal_engine_asset_stats* stats,
                                                     uint32_t stats_size);
abyssal_engine_status abyssal_engine_asset_mesh(const abyssal_engine* engine, abyssal_engine_asset asset,
                                                abyssal_engine_mesh_asset* out, uint32_t out_size);
abyssal_engine_status abyssal_engine_asset_audio(const abyssal_engine* engine, abyssal_engine_asset asset,
                                                 abyssal_engine_audio_asset* out, uint32_t out_size);
abyssal_engine_status abyssal_engine_list_gpus(abyssal_engine_gpu* gpus, uint32_t gpu_size, size_t capacity,
                                               size_t* count);
```

`list_gpus`: element `i` is written at `(char*)gpus + i * gpu_size` (the caller's stride), `min(gpu_size,
sizeof(current))` bytes each, with the same accepted-size rule; `gpus` NULL with `capacity` 0 still only counts (the
size is then ignored).

### Link names (deviation D1, see below)

Each of the nine functions is exported under a new link name, `<name>_v16`, through an object-like macro next to its
declaration (`#define abyssal_engine_get_memory_stats abyssal_engine_get_memory_stats_v16`). Sources keep the
documented names (calls, function pointers, C++ all unchanged); only the symbol differs.

### Deviations from the decisions taken at launch

- **D1 - link names (`_v16`)** (addition, decisions 1-3 kept). Reason: with a size *argument*, an object file compiled
  against the previous header calls the same symbol without the argument; the callee then reads whatever the third /
  sixth argument register holds (often a pointer: a huge value, which rule 2 accepts as ">= sizeof") and overwrites
  the stale caller's struct exactly as today. That is the user's scenario ("a stale object file must not corrupt
  memory"), and no in-band check can detect it. Renaming the symbol turns it into a link error (the reviewer's own
  acceptable outcome). Cost: nine `#define`s, no call-site change. Easy to revert if claude refuses it.
- **D2 - `abyssal_engine_frame` added to the list** (the table missed it: it fills `frame_stats`).
- **D3 - `list_gpus` included** (the table rated it "safe today"): same class (engine-filled caller-owned public
  struct, here an array whose stride is the unversioned element size), only one host call site (platform/glfw).
- **D4 - pre-v16 sizes are not published snapshots** (rule 3 above): the contract's rule 3 and its old-layout test
  are only consistent this way; the "published prefix" test runs on a synthetic snapshot table through the same
  helper the getters use (white box), since v16 has no published prefix smaller than the struct.
- **D5 - precedence**: `get_asset_stats` / `asset_mesh` / `asset_audio` checked their output pointer before
  `entry_check`; they now follow rule 4 (`entry_check` first), like the other getters.

### Call-site migration (mechanical, separate commits)

`sizeof(<object>)` for `&object`, `sizeof(*p)` for a pointer `p`, `0` for a NULL output. Repos: engine (engine
tests, platform/glfw sources + tests), platform/android (`android_bridge.c`: one `abyssal_engine_frame`), apps/00
and apps/01 (none: they use `config_init` and `abyssal_engine_frame` only through platform/glfw; their build is
checked), launcher (none: it does not link the engine API; lane run).

### Tests

New `engine/tst/060_test_abi_sizes.c` + `engine/tst/060_test_abi_sizes_old.c` (separate TU, no engine header,
hand-copied v15 `memory_stats` and v12 `frame_info`, own prototypes on the `_v16` link names), CMake + Makefile:
canary = one allocation, struct at the front, `0xA5` after it; per getter: `sizeof` leaves the canary, size past
`sizeof` leaves the tail, `0` / `1..3` / mid-field / between-field sizes -> INVALID_PARAMETER with the whole buffer
unchanged, NULL pointer, NULL engine and other thread (debug thread check) leave a prefilled buffer unchanged;
synthetic snapshot table for the published-prefix rule; old-layout TU -> INVALID_PARAMETER + intact canary.
Run in every gate lane (UBSan and hardening included).

## Progress

- [x] Step 0 baseline
- [x] Step 1 audit + spec (2bd5205)
- [x] Step 2 engine implementation + static asserts (67b8e11)
- [x] Step 3 call-site migration: engine tests + platform/glfw (21809db, 232 calls by script, 2 function-pointer
      types by hand), platform/android f13726f, apps/00 432aaae, apps/01 ed7523e (one `list_gpus` each); launcher: none
- [x] Step 4 tests 060 (4db99d9)
- [x] Step 5 docs (5f14f86): engine-contract §8.20 + v16 history + §8.19, core.h history, engine README, architecture;
      Doxygen engine scope 67 warnings before (9872435) / 67 after, identical list
- [x] Final full gate: PASS 9 lanes (below)

## Evidence

- Negative control: with `get_memory_stats` temporarily restored to the pre-0008 write (`engine_memory_fill_stats(engine,
  stats)`, not committed), 060 fails: every refused size of get_memory_stats written, and the old-layout TU reports
  "v15 memory_stats size (616) not refused" + "struct or canary written (legacy fill)" (the 32-byte overflow).
- Stale object: a TU with the old two-argument prototype of `abyssal_engine_get_memory_stats` linked against the new
  library: `undefined reference to 'abyssal_engine_get_memory_stats'`; `nm` shows only the nine `_v16` symbols.
- Hosts: apps/00 and apps/01 built (rc=0, 0 warnings) against a staged copy of the worktree headers and libs (no
  install into /usr/local); `main.exe --list-gpus` lists the 2 devices through `abyssal_engine_list_gpus` (new stride
  path). platform/android: source only (no NDK here), one call.

## Final gate (5f14f86)

```
  cmake-debug      PASS     61s  build ok, warnings=0; ctest total=63 passed=63 failed=0 skipped=0 (platform-only=0); validation lines unexpected=0 (all=44)
  cmake-release    PASS     64s  build ok, warnings=0; ctest total=63 passed=63 failed=0 skipped=0 (platform-only=0); validation lines unexpected=0 (all=44)
  make-debug       PASS     35s  build ok, warnings=0; unit_tests rc=0, pass lines=43, skipped=0 (platform-only=0); validation lines=0
  make-release     PASS     37s  build ok, warnings=0; unit_tests rc=0, pass lines=43, skipped=0 (platform-only=0); validation lines=0
  checks           PASS     12s  check_glfw_free OK (archive lib/libabyssal_engine.a), check_frame_alloc OK, validation filter self-test OK, msys2_env.sh copies: launcher OK, apps/00_Abyssal_Engine_Demo OK, apps/01_Abysm_Labyrinth_of_Despair OK
  ubsan            PASS     60s  build ok, warnings=0; ctest total=63 passed=63 failed=0 skipped=0 (platform-only=0); validation lines unexpected=0 (all=44)
  cmake-hardening  PASS     65s  build ok, warnings=0; ctest total=63 passed=63 failed=0 skipped=0 (platform-only=0); validation lines unexpected=0 (all=44)
  make-hardening   PASS     36s  build ok, warnings=0; unit_tests rc=0, pass lines=43, skipped=0 (platform-only=0); validation lines=0
  launcher         PASS      6s  build ok, warnings=0; check rc=0: All tests passed
GATE: PASS (9 lanes: cmake-debug cmake-release make-debug make-release checks ubsan cmake-hardening make-hardening launcher)
```
060 ("All ABI size tests passed") ran in the 7 test lanes (ctest: cmake-debug, cmake-release, ubsan, cmake-hardening; Makefile unit_tests: debug, release, hardening).
