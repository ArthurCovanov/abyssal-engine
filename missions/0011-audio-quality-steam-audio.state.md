
## Windows shim feasibility, measured by claude (2026-12-04, scratch: dev-leader-astra/cache/scratch/sa-win-shim-0011)

- The earlier Windows control crash (0xC0000409) was a probe bug, not an SDK result: **Steam Audio calls the allocate callback with bytes == 0** (backtrace: probe_alloc(bytes=0, alignment=64) from iplSimulatorCreate); the probe aborted on it. Contract fact for X6: the trampoline must accept size 0 and return a valid non-NULL pointer.
- Fixed control on Windows (UCRT64 GCC/G++ 16.2.0, C host + C++ shim, same SDK DLL sha256 ca3dbc01...): five simulation outputs, 122 allocations / 122 frees, exit 0. Steady state shows no growth after the first reflections run (used = 1974152 on runs 2, 3, 4).
- **Exhaustion with the GCC shim on Windows: catch(...) does NOT catch the SDK exception.** Arena cap 1973900 (denial during the first reflections run, alloc 118): the process dies with exit code 0xE06D7363 (MSVC C++ exception), the shim's catch(...) never runs; frame #8 is run_reflections_shim. The DLL is MSVC-built; the MinGW GCC personality does not handle MSVC exceptions.
- Android arm64 (NDK, libc++): catch works (see section above).
- Other denial points are clean: source creation denied returns status 2 and a null handle (cap <= 1970000).
- Consequence: a GCC-compiled C++ shim cannot provide clean exhaustion on Windows. Options for the user are listed in the report to claude. No production code changed.
> Superseded by the relay section below ("Relay to Opus"): production X6/X8 code landed in stages 0-2 (option 1, no shim).
igned requests on its calling thread; observed peak live payload 1,973,016 bytes, not a production budget. No inference about other backends or concurrency. Artifacts: `dev-senior-sol/cache/scratch/sa-simulator-0011/{control.log,deny112.log,deny112-gdb.log}` and `dev-leader-astra/cache/scratch/0011-budget-*.log`. No further fault runs, sizing, alignment stress, or X6 implementation after the stop.
> Superseded by the relay section below ("Relay to Opus"): X6 and the X8 spill were implemented and tested after the stop (`dc1caa0`).

## Handoff and effort (parallel task elapsed times, not additive)

- Stage 0: Gemini, ~27 minutes. Partial pure settings model, public declarations, build entries and test 067 at `agent/dev-junior-gemini/aq-quality` `7474bf0`. Agent reports focused unit coverage; not independently accepted. No engine-instance glue, snapshot or integrated API. Keep branch for review, not for shipping.
- Stage 1: Grok, ~6 minutes. Pre-hook Rule 7 check and fixtures at `agent/dev-junior-grok/aq-rule7` `ad1726e`. Agent ran focused check, no integrated mixer/pose or on-phone test. No production LOW implementation.
- Stage 2: Sol, ~6 minutes, plus leader's independent open checks. Reused the SDK from 0010, took new measurements. Sol stopped without committing on `agent/dev-senior-sol/aq-simulator` at base. Raw diagnostics remain in scratch. No X6, SDK files, fallback patch or HRTF hook landed. No correction cycles. No Android tests, final gate, Doxygen comparison or reviewer pass.
> Superseded by the relay section below ("Relay to Opus"): stage 2 (X6, X8, HRTF hook, 070/071) landed in the relay.
- Consulted engine graph report built at `27991610` for navigation; used actual branch and SDK for checks. No change to graph, contract, main checkout or phone.

## Implementation handoff (not ready for review)

- Spec cycle 2: `4b338ad`, only the spill crossing/audit and generation close/retry corrections. Contract unchanged.
- Stage 0: merged Gemini's preserved `7474bf0` and glue through `121b1eb` (`bc97765`). Focused 067 passed on the junior branch; it tests the model, not an integrated render. Do not accept the snapshot, short-buffer or availability paths based on that result. Inspect correction `d0e4e47` on `agent/dev-junior-gemini/aq-quality` before integration. Worker elapsed 6145 s plus 2183 s correction. Gemini temporarily changed host pkg-config files; both prefixes and include paths were restored to /usr/local.
- Stage 1: Grok reused Rule 7 `ad1726e`, added engine `c234a89`, Android `a0de013` (separate nested repository). Worker elapsed 729 s. Worker reports 068/069 pass, 061 hash dfefc34fae434a47; A065 serial 003036c9 device test and spatial 031 both exit 0. Branch tests, not tests of the combined stages. Merge into leader branch hit conflicts in both builds, API, core audio and tuning. Conflict-resolution tool call was blocked by the approval gateway before execution; merge aborted cleanly, both commits preserved. The real Android checkout currently points at the junior branch; do not overwrite it.
- Stage 2: integrated Sol's new probe commit `5b91955` at `06814ad`, reusing the preserved SDK and earlier fixtures, no production shim. Worker elapsed 518 s. See `engine/tst/probes/steam_audio_sdk.md` for Windows and A065 traces, exact forced-exhaustion tests, alignment and size-zero checks. Control/spill completed, NULL children Windows 0xE06D7363 / Android 134; injected heap failure aborted. Measured 48 kHz/512/16-effect bump peaks 16,471,760 and 16,557,392 B respectively; 18 MiB recommendation only for the measured HRTF subset. No production X6/X8, integrated HRTF, measured tuning entries, overlap/poison mutants, accounting or lifecycle signoff. TSan unavailable. Do not enable unmeasured paths.
- Full final gate (all nine lanes), integrated Android build/run, 062, and Doxygen comparison not run; no new baseline. NO-GO for stages 3–4. Resume from leader branch plus the preserved commits above; do not merge to main.
> Superseded by the relay section below ("Relay to Opus"): stages 0-2 are implemented, integrated and gated; stages 3-4 remain not started (no GO claimed).

## Baseline (one run only)

`engine/tst/run_gate.sh` with all four requested flags, on unmodified engine `852452b`. Fail-fast: Debug 68/68; Release 68/69, `abyssal_launcher_test_unit` terminated with `0xc0000409`. Both builds had zero warnings; zero unexpected Vulkan validation lines. The independent launcher archive (`738175f`) was staged after gate start, so Debug and Release do not have identical launcher coverage. Other seven lanes did not run. Logs: worktree `build-gate/logs`. Do not describe this as a nine-lane pass or attribute the launcher failure to the audio work. No redundant rerun.

**Stages 3–4: NO-GO.** Claude/user decision required on option D. Any replacement must address allocation failure across the C API in addition to passing an allocator user pointer. Alternatively authorize stages 0–1 as an independent delivery while the SDK decision is pending. No new change in scope assumed.
> Superseded by the relay section below ("Relay to Opus"): the SDK decision was taken (option 1); stages 0-2 delivered, stages 3-4 not started.

## Resume: user decision and shim feasibility (no production edits)

The user rejected maintaining a fork and authorized X7 only: one optional C++ translation unit returning C status codes, while retaining X6 and the unmodified prebuilt. Both platform probes must pass before integration.

- Android arm64 (NDK, libc++): catch works for the measured first-reflections path (see the resume record below).

- **Windows x64 (initial attempt only):** The corrected PATH launch was blocked in that turn; the initial control did not establish a result. Claude subsequently ran the fixed control and `probe.exe 1973900` in Astra scratch `sa-win-shim-0011`. `deny-1973900.out` ends at refusal #118. The later GDB replay `shim-denial-gdb.log` records `0xe06d7363` from the DLL with frame #8 `run_reflections_shim`; the process exit code and missed catch are from Claude’s standalone measurement above, not inferred from that final allocation line.

- **Historical hold:** The first attempt blocked implementation, not a conclusion about exception interoperability. The subsequent Windows result above ruled out relying on X7; option 1 below supersedes that proposal.

X7 (the C++ shim) was withdrawn; X8 is the spill row.

## Overflow allocator (option 1)

**Decision for review, superseding A′ exhaustion and X7 on every platform.** Keep one X6 process slot and one owner-thread, budget-admitted AUDIO arena allocation per spatial open. A full arena is a performance/budget event, not an allocation failure to pass into phonon. No engine allocation, logging, engine pointer lookup or policy callback from either SDK trampoline. No C++ shim. This section specifies future implementation, not code already landed.
> Superseded by the relay section below ("Relay to Opus"): this specification is now implemented for the probed HRTF path (stage 2).

### Allocation and ownership

- Before SDK context creation the owner exclusively claims the static slot (CAS), initializes an immutable descriptor (raw reservation, aligned base, usable size, generation) and counters, then release-publishes it. SDK allocate/free acquire-load it. A competing engine takes the existing `SPATIAL_CONTEXT_BUSY` path; no TLS, handover or descriptor reuse while the previous SDK can call back. Verify actual atomics are lock-free on each supported target before enabling the backend.
- Monotonic bump cursor: checked padding from the **actual address**, capacity checks by subtraction, relaxed compare/exchange retry to claim disjoint spans. Arena free ends the allocation lifetime but never rewinds the cursor; no fragmentation/reuse assumption in sizing. No mutex or spinlock. Count the full backing reservation, including base padding, once. `max(bytes,1)` gives simultaneous zero-size requests distinct, aligned, writable addresses until free. For power-of-two alignments from 1 through 4096 honor at least that alignment (including header alignment on spill). Zero alignment means `_Alignof(max_align_t)`; unsupported arena alignment or padding/capacity miss goes directly to spill. For an unusual positive non-power-of-two request, spill with checked common multiple of requested and header alignments, round by remainder (not bit masking). Larger representable alignments likewise spill, never truncate to 4096.
- Windows and Android use the same plain `malloc`/`free` pair. Let payload = max(bytes, 1) and A be the checked common multiple of the requested (or natural) alignment and the header alignment. Check `sizeof(header) + (A - 1) + payload` before malloc; align raw + sizeof(header) upwards to A inside the block. Store magic, owner generation, original base and full charged size in the header immediately before the result. For a published descriptor `free(NULL)` is a no-op; classify valid SDK pointers by integer range (`p >= base && p-base < usable`) before inspecting a spill header. For spill verify magic and matching generation before using the charge or freeing the original base. Invalid ownership/header is a diagnostic fault, never a guessed free. Debug lifetime tracking covers interior/double frees; a magic tag alone cannot safely validate arbitrary pointers. Do not copy the scratch probes: `_aligned_malloc`, `_aligned_free`, `posix_memalign` and `aligned_alloc` are forbidden in production.
- **Recovery means only arena exhaustion while the system heap allocation still succeeds; real OS out of memory is process termination.** Spill malloc failure, size overflow or unrepresentable alignment never returns NULL to phonon: issue one fixed English async-signal-safe diagnostic line (`Steam Audio spill allocation failed.` plus newline, best-effort low-level emergency write to stderr, no formatter, stdio, engine logger or allocation), then abort the process. Do not retry or substitute a dummy block. Before entering the SDK, ordinary refusal to admit the arena still fails spatial open cleanly.

### Accounting and CONTROLLED

- Keep a separate **external AUDIO spill ledger**: lock-free atomics for current charged bytes, high-water mark, cumulative charged bytes, alloc/free counts and a per-generation sticky flag. Charge the exact size requested from the system including our header, padding and minimum one byte, not unknowable heap-internal overhead. Add on allocation, subtract once on free; high-water via CAS-max using the post-add value even if another thread frees first. Publish sticky with release *after* entering the charge; never clear it during a generation. Statistics use atomic RMWs (relaxed suffices for individual totals); acquire flag for notification, not as a coherent snapshot of independently changing counters. Quiescent final reconciliation is exact.
- `abyssal_engine_get_memory_stats` samples live spill once for this owner. AUDIO.current = managed AUDIO current + spill current; total_current = sum of category currents with that same charge exactly once. AUDIO.allocations includes successful spills. For spills, AUDIO.failures increments (via the lock-free failure counter) only on an actual failed malloc, immediately before abort; arena misses, arithmetic faults and budget refusals are not allocator failures. Existing ordinary counters retain their meanings. AUDIO.peak and total_peak track the maximum combined current observed since reset, including ordinary managed updates; never add independently timed managed and spill peaks. The size-negotiated 64-bit tail (`spatial_overflow_current_bytes`, `spatial_overflow_peak_bytes`, `spatial_overflow_total_bytes`, `spatial_overflow_allocations`, `spatial_overflow_frees`) is a breakdown, not a second charge. Carry cumulative totals and peak across closed generations of this engine. Sample on managed changes, frame_begin, memory query, close, and **again at frame_end** for §8.15 `frame_stats.over_budget_mask`.
- `abyssal_engine_reset_memory_peaks` remains legal in any state, without drain or waiting for callbacks: cut a new peak epoch, seed each peak with its current at the cut (including combined AUDIO/total and spill current). An overlapping ledger update must linearize on one side of the cut; tag peak updates so delayed old-epoch CAS-max cannot resurrect a retired peak, and do not lose post-cut highs. Do not reset cumulative counters, current, sticky state or episode history.
- FREE reports the same bytes, no masks or episodes. In CONTROLLED the arena is admitted normally, spill is never vetoed mid-SDK. Later ordinary reservations check combined category/total use plus pending, including non-AUDIO requests against total. Follow `docs/engine-contract.md` §8.15: one episode **per sampled below-or-equal → above crossing per ceiling**, not one per allocation, frame or generation. No new start when that ceiling is already over; end on sampled return to/below budget. Distinct later crossings may start another episode in the same generation. Recompute `get_memory_stats.over_budget_mask` from the exact same category/total sample used for AUDIO.current and total_current; at frame_end copy that sample’s mask to frame_stats. For a spill crossing emit one WARNING at start and one INFO at end, both with cause `spill`, retained per ceiling. Set `last_overrun_infra` to `ABYSSAL_MEMORY_INFRA_NONE`: spill is not infrastructure (memory_types.h:108–114). Track spill as an internal non-enum episode cause, bypassing the NONE display string `none (budget lowered)` in engine_memory_control.c:30,160–174. This does not revise the closed DESIGN-0003 A.1 forced-allocation whitelist (CONVENTIONS.md:441–445). A spike gone before sampling can raise the spill high-water and latch degradation without starting a sampled episode.

Proposed audit addition (documentation and scanner change at implementation, not a blanket audio exemption):
> Superseded by the relay section below ("Relay to Opus"): X8 is now an accepted audit row and `check_frame_alloc.sh` section 8 (`eed6df0`).

| ID | Site | Why outside `engine_memory_alloc` | Confinement / gate |
|---|---|---|---|
| X8 (spill; extends X6) | SDK spill allocate/free helpers only | SDK has no user pointer; returning NULL from reflections is process-fatal on Windows. The owner hook is not callable on SDK threads. | Plain malloc of checked spill blocks and free of their original bases only; owner-charged AUDIO ledger, no render-path allowance. Add an in-place comment and this row to `docs/audit-globals-and-jumps.md` per `docs/CONVENTIONS.md`; as a narrow exception to `engine/tst/check_frame_alloc.sh` rule 1 (otherwise every malloc/free in src/audio/*.c is forbidden), extend the checker to scan the trampoline source, allow-list exactly its file:function pair for each primitive, and fail a negative control moving the call to any other helper. |

### Degrade, drain, then release

- Make the owner’s sticky overflow an availability input to **every** 0010 §3 effective recompute (after setup before enabling render, each `frame_begin`, `set_settings`, `set_quality`). Validate the request first under §4; preserve the valid requested settings. Neither setter clears sticky. While latched, assign the entire resolved §1 LOW preset if software spatial is requested and usable, otherwise the entire resolved OFF preset. Do not mask feature bits in a copy of CUSTOM: features, source cap, rate, rays/bounces (zero), reflection/reverb modes (both NONE), size and reserved fields must match the resolved preset. Thus no REALTIME without reverb; `get_quality` derives exactly LOW or OFF. Publish snapshot and owner-only `SPATIAL_MEMORY_OVERFLOW` reason together; it is neither `BUDGET` nor `SPATIAL_CONTEXT_BUSY`. Another engine can see BUSY, never the owner's overflow bit. Log once per generation: `Steam Audio arena overflow; disabling Steam Audio effects.` Physical SDK retirement does not clear logical degradation. `abyssal_engine_audio_close` is legal after a latched or partial open even if that open did not succeed. Successful close ends the generation after safe drain; a later explicit open starts a fresh generation, so a failed open does not permanently prevent retry. Later frames cannot silently upgrade. Keep v16, all old prefixes and frozen descriptors.
- Close admission before retiring any SDK pointer. Guard render callbacks, host simulate, and every `ipl*` call that may dispatch work via `numThreads` with a generation-aware admit/in-flight gate: entry and count acquisition must be indivisible with respect to closing admission. Keep the token until the call and its use of generation storage are complete. No callback waits for the owner. Stop submissions, obtain device quiescence, drain admitted calls and callbacks to zero, then run owner-exclusive detach/commit and ordered release of effects, sources, meshes, simulator, scene, HRTF and context. Keep the descriptor, trampolines, ledger and arena published through all releases and their callbacks. One-tid traces do not prove SDK workers are joined; enable only configurations whose completion/release contract excludes outstanding work after this boundary. Otherwise quarantine, do not infer quiescence from a zero host count. After returns, zero in-flight, balance and no possible new callback, unpublish, free the arena once, then release the slot. Free called with an unpublished descriptor is a diagnostic lifetime fault: never inspect a header or guess a deallocator. Apply this to partial open, close, suspend and destroy: failed drain even on destroy pins the slot and the generation’s entire reachable storage/accounting; no recycling or dangling engine state. Resume software render only with an SDK-free snapshot.
- System malloc/free need not be real-time safe. **No allocator calls of either kind on the render path** is a separate admission condition, not something the trampoline guarantees. Enable only precreated, measured effect configurations. No simulator, HRTF construction, teardown, locks or logging from render. A newly observed allocating render path blocks that configuration, not a justification for adding a render mutex.

### Measured evidence and exception audit

Pure C hosts, unmodified Steam Audio 4.8.1, same wall mesh and five direct/convolution-reflections iterations; neither host caught an exception. All caps below are diagnostic non-reusing bump capacities, not recommended engine tuning.

| Target / cap | First reflections miss | Spill alloc/free; cumulative payload | Outputs; total alloc/free; final live |
|---|---|---|---|
| UCRT64 GCC 16.2 x64, 1,973,900 B | #118, 256 B (the former fatal point) | 1/1; 256 B | 5; 122/122; 0 B |
| A065 arm64, NDK 30.0.16248370, 1,953,760 B | #101, 48 B, alignment 64 | 10/10; 472 B, 368 B peak live | 5; 110/110; 0 B |

- Windows: built `spill_probe.c` from the fixed control using gcc and the DLL directly, no shim object. Control (4 MiB), forced cap, and 1-byte cap all exited 0; one zero-byte SDK request in each. Forced output each time: occlusion 0, transmission 0.1, non-null IR; all handles cleared. At 1 B, 121 spills/frees (the normalized zero-size allocation fit). Previous Windows NULL case at the same forced cap: `0xE06D7363` even with GCC catch. Logs: Astra scratch `sa-win-shim-0011/spill-{control,forced,all}.log`.
- Android: `bash run.sh` and `python audit.py`, scratch `sa-android-overflow-0011` (Sol). Control 0 spills; 1-byte cap 110/110 spills. All three exited 0; five occlusion/transmission outputs and non-null 4-channel × 12,000 IR, not an IR sample comparison. Device scratch removed; no install. Neither single-calling-thread trace demonstrates concurrency safety.
- Path-by-path: context/simulator/scene/mesh/source creation return status; hosts checked success and handles. Mesh add/scene commit/set-scene/source add/simulator commit and shared/source inputs completed. `RunDirect` completed on all iterations; first `RunReflections` needed spill, later ones completed; `SourceGetOutputs`, detach/commits and reverse releases completed. Void simulator runs provide no error status. Simulation outputs are **not** tests of `iplDirectEffectApply` or `iplReflectionEffectApply`. Creation returns status; `IPLAudioEffectState` from Apply describes the tail, not exception safety.
- Effect audit (4.8.1 pure C, default HRTF): Windows control (16 MiB) versus 4096-byte arena: all 7 direct and 24 binaural Create allocations spilled in the forced run. Eight blocks of each Apply had zero allocator callbacks and the same RMS sums as control (direct 0.239404, binaural 1.11656); 70 spills/frees, 95 total allocations/frees, handles cleared. Android A065 control (64 MiB) versus 1-byte arena: all 95 allocations spilled, including 7 direct and 25 binaural Create allocations. Each Apply processed 400 blocks without allocator callbacks; control/forced PCM fingerprints matched per effect, handles cleared, 95 frees and zero live bytes. This tests Apply with **live heap-backed effect state**, not an allocation denied inside Apply. Artifacts: `dev-junior-grok/cache/scratch/sa-win-effect-spill-0011/{effect_spill_probe.c,run.sh,effect-forced.log,effect-control.log}` and `dev-senior-sol/cache/scratch/sa-android-effects-0011/{effects.c,run.sh,audit.py,audit.log,effect-forced.log}`. Neither probe is a production allocator or proof about unmeasured configurations.
- An escaping MSVC exception **not caused by allocator NULL** still terminates the Windows process uncaught (MinGW `catch (...)` is not a backstop); that risk is accepted only for the probed paths, and every unmeasured `*EffectCreate`/`*EffectApply` configuration (including reflection DSP), pathing, bake, Embree, OpenCL, TAN and custom ray callbacks remain disabled/unsupported until individually probed.

### Required implementation tests (not delivered in this spec-only change)
> Superseded by the relay section below ("Relay to Opus"): tests 1-3 were delivered as 070 (with mutants), 071 and the committed SDK probe; 4 (TSan) is still unavailable.

1. Commit allocator table/self-tests: zero and one byte, simultaneous unique pointers, valid alignments through 4096, misaligned backing, exact fit/one past, unusual alignment routed to spill, checked size arithmetic, non-reuse and correct free family. Commit negative-control variants deliberately breaking zero handling, padding, ownership or peak retention; the test driver must demonstrate the intended assertion fails, not merely a nonzero exit.
2. Multithread harness with barriers (not sleeps): overlapping allocators while another thread frees earlier blocks, owner polls/reconciles; verify actual overlap, disjoint live writable ranges, payload canaries, exact counts, sticky event even after a between-tick spill/free. Exercise open-vs-open and close/reopen with successive generations. Use simultaneous render readers parked on old data, cut admission, poison **retired** storage in instrumented quarantined memory while a different generation's readers run. Assert the parked readers' live payload never changes or gets poisoned until they leave; a committed premature-free mutant poisons a retained test buffer while its reader is parked and the oracle must detect it (barriers avoid a C data race in the oracle). Park an admitted SDK callback on a barrier across drain; attempt destroy and a competing open, then let the callback free through the still-published descriptor before releasing its token. An early-unpublish mutant must trigger the unpublished-descriptor oracle, not merely time out. Test failed drain pins memory/slot and retry balances it. A timing-only loop or mere absence of a crash is not a pass.
3. Commit child-process negative control for NULL at the first reflection allocation and positive overflow case with identical deterministic fixture. Assert Windows exception code vs normal completion, Android pure-C uncaught `ipl::Exception` / SIGABRT (shell 134) after refusal #101 at cap 1,953,760, with no first-reflections return or normal teardown (`sa-android-effects-0011/null-forced.log`; the historical Android **shim** instead caught it, returned 1 and completed four LOW ticks) vs normal completion, real SDK outputs, spill count > 0, no unmatched frees, all handles cleared. Inject spill malloc failure in a child: assert the fixed stderr line and abnormal abort termination, not a NULL return or continued SDK work. Separate arithmetic/alignment fatal cases from malloc failure and ordinary low-memory open refusal. Test FREE/CONTROLLED combined budget samples, transient peak, normal subsequent refusal, short stats buffers, requested/effective/reason, exactly one log/degrade, a later `frame_begin` without reopen and both setters still yield field-identical resolved LOW/OFF and the owner reason, no BUSY-engine inheritance, frame_end mask and sampled crossing counts, any-state peak reset during in-flight spill (no stale peak after the cut), and no residual live bytes. Keep SDK optional; poison/ownership/accounting self-tests must run without it. Preserve 061/062 and Rule 7 hook negative controls.
4. Race detector availability: native UCRT64 GCC `-fsanitize=thread` link of a minimal C executable failed `cannot find -ltsan`; no Valgrind/Helgrind/DRD or Inspector CLI found on PATH; WSL reports subsystem not installed. No runnable native race detector identified, no install and no race-clean claim. Precondition for concurrency sign-off: run the portable threaded harness cleanly and the deliberate racy fixture on a supported host with an installed, runnable libtsan (require expected diagnostic from the mutant); native overlap/poison checks complement, do not replace it.

**Separate launcher baseline:** launcher `main` at `738175f`, `test_ini` asserted because the CMake test working directory did not contain ignored `tst/out`. Same binary passed with the directory present. Grok's separate launcher branch `agent/dev-leader-astra/launcher-test-fix`, `0aa157e` creates it before tests; clean-directory fixed binary and Release Make check passed in that investigation. Subsequently integrated separately by Claude. No nine-lane rerun, no new audio production changes. Stop here for spec review.
> Superseded by the relay section below ("Relay to Opus"): a nine-lane gate passed in the relay and again in correction cycle 1.

## Relay to Opus (dev-leader-opus, 2026-12-04): stages 0-2 implemented and integrated

Branch `agent/dev-leader-opus/audio-quality-2` (engine repo, from Astra's `06814ad`, nothing rewritten); Android repo
`agent/dev-leader-opus/audio-quality-2` from Grok's `a0de013`.

- Reused: Astra `06814ad` lineage (stage 0 `7538f2b`/`121b1eb`, probe `5b91955`, spec `4b338ad`); Gemini `d0e4e47`
  (reviewed, merged `d4fe6f1`); Grok `ad1726e` + `c234a89` (merged `282f5ef`, CMake frame tests lacked
  `audio_quality.c`: fixed in the merge) and Android `a0de013`; Astra's uncommitted state-file lines kept as `ebdc6ef`.
- Redone: test 067 rewritten for the final availability model (its stage-0 types no longer existed after `d0e4e47`).
- New: `dc1caa0` allocator bridge (X6 slot, bump arena, X8 counted spill, admit gate, epoch ledger; 070 with 7
  committed mutants as negative controls); `457a8ec` backend (run-time load, binaural hook, requested/effective,
  sticky LOW/OFF latch, spill accounting tail, 648-byte snapshot); `eed6df0` check_frame_alloc section 8 + audit rows
  X6/X8; `4263576`/`8a48ca1` test 071 (real library); `f752f32`/`85472b1` build/test fixes; `bdf95f1` contract 8.23;
  Android `99fb110` (070/071 on device, optional backend switch).
- Gate (one run, final state `bdf95f1`, GATE_UBSAN/HARDENING/REQUIRE_GPU/LAUNCHER=1,
  ABYSSAL_STEAM_AUDIO_LIBRARY_DIR = SDK 4.8.1 windows-x64): PASS, 9 lanes; CMake lanes 81/81, 0 skips, 0 warnings,
  0 unexpected validation lines; Makefile lanes 52 pass lines; launcher all tests passed. 071 in the gate: library
  4.8.1 loaded, binaural right/left energy 4.22e10/1.38e10, forced 4 KiB arena: 421 spills, 16,448,396 live bytes, all
  freed at close, sticky exactly-LOW, one log line.
- SDK probe `tst/probes/run_steam_audio_sdk.py windows`: PASS (sizes, alignments 16..4096, size 0, NULL child dies
  at callback #112 with 0xE06D7363, spill control completes with 11 spills, malloc-failure child aborts).
- Android: `run_device_tests.sh` BUILD (NDK 30, arm64, API 33) clean, 0 warnings. On-phone run NOT done: adb listed
  no device during the session (A065 003036c9 absent). Command to run: `ABYSSAL_LIBS_DIR=<workspace>/libs
  ABYSSAL_STEAM_AUDIO_LIBRARY_DIR=<sdk>/lib/android-armv8 ANDROID_SERIAL=003036c9 tst/run_device_tests.sh`.
- Not claimed: race freedom (TSan unavailable); Doxygen comparison (documentalist); stages 3-5 untouched.

## Correction cycle 1 (Opus, review of engine `7d494b4` / Android `99fb110`: CHANGES REQUIRED)

Engine commits `c9a9b2a` (gate), `9d67abb` (audio), `2a01291` (docs), then this state file + log excerpts (missions/
only); Android `0579571`. Retained log excerpts: `missions/0011-audio-quality-steam-audio.cycle1-logs.md`.

1. Gate (HIGH) fixed: `engine/tst/gate_rules.sh` + self-test `tst/check_gate_rules.sh` (checks lane, 16 verdicts incl.
   negative cases). 071 skipped with 77 is an allowed optional-SDK skip only when no library dir is configured (env,
   CMake cache or CTest `ABYSSAL_TEST_STEAM_AUDIO_REQUIRED=1`) and 071 printed its `library absent` line; configured +
   skipped = hard failure; summary and PASS line state `Steam Audio SDK lane (071) SKIPPED - SDK absent`. The Makefile
   lanes never build 071 (verified), so only the CMake lanes changed. Stripped environment (Git Bash -> MSYS2 hop,
   which silently ran 5 lanes in the relay's first attempt): refused, exit 2, unless the settings are `NAME=VALUE`
   arguments; the summary prints the received `GATE_*` settings. Documented in the run_gate.sh header,
   docs/CONVENTIONS.md section 5 and contract 8.23.
2. Accepted exceptions are X1-X6 and X8 (X7 withdrawn) in CONVENTIONS 7.4 and audit section 4.
3. **OPEN POINT** (recorded, no code): `engine_audio_sample_spill` is not called on ordinary allocations; a spill made
   on another thread between samples is invisible to `memory_reserve`, so a CONTROLLED admission can succeed against
   a stale AUDIO / total. Latent for the probed HRTF path (all creates, hence all spills, run on the owner thread
   inside audio open, sampled right after); must be solved before any SDK path allocating off the owner thread
   (reflections / simulation, stage 4). Also in contract 8.23.
4. Android 031: failures counted through an `int*`, no file-scope state. (030, from Mission 0010, still has the same
   `static int failures` pattern: not in this review's scope, left for claude to schedule.)
5. Failed SDK create with the library loaded: new reason `ABYSSAL_AUDIO_REASON_SPATIAL_INIT_FAILED` (1u << 8,
   additive), never LIBRARY_MISSING; drain result checked: undrained partial open is pinned (not retired, shown as
   SPATIAL_CONTEXT_BUSY) and released by `abyssal_engine_audio_close`; `retire` now clears the pin so a later open
   can start a new generation. 071 case with stub entry points (runs with or without the SDK); a mutant ignoring the
   drain result fails it (3 checks).
6. Historical NO-GO / no-production-code lines above carry one-line "Superseded" notes.

Measured figures (real SDK 4.8.1 windows-x64, forced 4 KiB arena, same in the 4 CMake lanes of the gate below):
421 spill allocations, 16,448,396 live bytes, all freed at close (current 0, frees == allocations), the second engine
gets SPATIAL_CONTEXT_BUSY with no inherited overflow; binaural energy left 1.38e10 / right 4.22e10. A065: 439 spill
allocations, 16,537,336 live bytes. The arena tunables 18 / 20 / 24 MiB are rounded-up ceilings of the measured peaks
in `engine/tst/probes/steam_audio_sdk.md` (16-effect 48 kHz / 512 peaks 16,471,760 B Windows, 16,557,392 B A065),
not exact measurements.

Tests run: full gate on `2a01291` (GATE_UBSAN/HARDENING/REQUIRE_GPU/LAUNCHER=1, SDK dir exported): **PASS, 9 lanes**,
CMake 81/81 x4 with 071 run with the library, 0 skips, 0 warnings, 0 unexpected validation lines; Makefile 52 pass
lines x3; launcher all passed; checks incl. gate rules self-test. Focused: no-SDK cmake-debug lane PASS with the 071
skip reported as allowed; three stripped-environment hops refused (exit 2). A065 (003036c9, Android 16 / API 36):
030, 031, 070, 071 all exit 0 (071 with libphonon.so 4.8.1: create-failure cases, binaural, forced exhaustion).

## Correction cycle 2 (Opus, re-review of engine `bffd3d7` / Android `0579571`: one MEDIUM)

Engine `4aa1f9f` (fix + tests + contract), then this state section (missions/ only); Android `be62644`.

1. MEDIUM fixed: a close that could not drain lost the only handle on the pinned generation (engine->audio set to
   NULL, mixer block not freed, the public close then refused with ENGINE_STATE_EXCEPTION since the mixer was
   closed, so no retry, destroy left the library pinned and the slot busy). Now: the closed mixer block is kept in
   `engine->audio_pinned` (only the block the generation reads, `holds_generation`); `abyssal_engine_audio_close` is
   accepted while something is pinned and retries the drain; once it drains, the generation is retired and the
   pinned block freed (also when the audio was reopened meanwhile: that open got SPATIAL_CONTEXT_BUSY). Destroy makes
   the same retry; still undrained, the generation is abandoned like a quarantined device (one WARNING, arena +
   mixer block + library kept and reported as live AUDIO memory, slot busy for the rest of the process). Contract
   8.23 and the `abyssal_engine_audio_close` header updated.
2. 071 stub-SDK cases (no SDK needed): (a) undrained close: AUDIO_PLAYING_EXCEPTION, not retired, block reachable,
   retry while held refused; (b) after `steam_alloc_leave` the second close succeeds, unpins, frees, AUDIO back;
   (c) the next open claims the slot (no BUSY); variant with a reopen while pinned; (d) destroy after an undrained
   close: drained -> no host block left, slot free; still held -> one WARNING, slot busy for a later engine, only
   the arena and mixer block kept (freed by the test). Mutation in a scratch copy: bffd3d7 close/destroy/API
   restored -> 25 failed checks across (a)-(d), then the test crashes (SegFault) in the abandoned-destroy case; only
   the old API check restored -> 8 failures; block pointer not kept -> 25 failed checks, then the same crash;
   unmutated copy -> pass.
3. Android 030: failures counted through an `int*` (same pattern as 031).

Tests run: full gate on `4aa1f9f` (GATE_UBSAN/HARDENING/REQUIRE_GPU/LAUNCHER=1 as arguments, SDK dir exported):
**PASS, 9 lanes**, CMake 81/81 x4 with 071 run with the library, 0 skips, 0 warnings, 0 unexpected validation lines;
Makefile 52 pass lines x3; checks; launcher all passed. A065 (003036c9): 030, 031, 070, 071 all exit 0 (071 with
libphonon.so 4.8.1 including the new stub cases); Android build warnings 0 in the audio path (pre-existing elsewhere).
