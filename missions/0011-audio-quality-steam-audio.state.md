
## Windows shim feasibility, measured by claude (2026-12-04, scratch: dev-leader-astra/cache/scratch/sa-win-shim-0011)

- The earlier Windows control crash (0xC0000409) was a probe bug, not an SDK result: **Steam Audio calls the allocate callback with bytes == 0** (backtrace: probe_alloc(bytes=0, alignment=64) from iplSimulatorCreate); the probe aborted on it. Contract fact for X6: the trampoline must accept size 0 and return a valid non-NULL pointer.
- Fixed control on Windows (UCRT64 GCC/G++ 16.2.0, C host + C++ shim, same SDK DLL sha256 ca3dbc01...): five simulation outputs, 122 allocations / 122 frees, exit 0. Steady state shows no growth after the first reflections run (used = 1974152 on runs 2, 3, 4).
- **Exhaustion with the GCC shim on Windows: catch(...) does NOT catch the SDK exception.** Arena cap 1973900 (denial during the first reflections run, alloc 118): the process dies with exit code 0xE06D7363 (MSVC C++ exception), the shim's catch(...) never runs; frame #8 is run_reflections_shim. The DLL is MSVC-built; the MinGW GCC personality does not handle MSVC exceptions.
- Android arm64 (NDK, libc++): catch works (see section above).
- Other denial points are clean: source creation denied returns status 2 and a null handle (cap <= 1970000).
- Consequence: a GCC-compiled C++ shim cannot provide clean exhaustion on Windows. Options for the user are listed in the report to claude. No production code changed.
igned requests on its calling thread; observed peak live payload 1,973,016 bytes, not a production budget. No inference about other backends or concurrency. Artifacts: `dev-senior-sol/cache/scratch/sa-simulator-0011/{control.log,deny112.log,deny112-gdb.log}` and `dev-leader-astra/cache/scratch/0011-budget-*.log`. No further fault runs, sizing, alignment stress, or X6 implementation after the stop.

## Handoff and effort (parallel task elapsed times, not additive)

- Stage 0: Gemini, ~27 minutes. Partial pure settings model, public declarations, build entries and test 067 at `agent/dev-junior-gemini/aq-quality` `7474bf0`. Agent reports focused unit coverage; not independently accepted. No engine-instance glue, snapshot or integrated API. Keep branch for review, not for shipping.
- Stage 1: Grok, ~6 minutes. Pre-hook Rule 7 check and fixtures at `agent/dev-junior-grok/aq-rule7` `ad1726e`. Agent ran focused check, no integrated mixer/pose or on-phone test. No production LOW implementation.
- Stage 2: Sol, ~6 minutes, plus leader's independent open checks. Reused the SDK from 0010, took new measurements. Sol stopped without committing on `agent/dev-senior-sol/aq-simulator` at base. Raw diagnostics remain in scratch. No X6, SDK files, fallback patch or HRTF hook landed. No correction cycles. No Android tests, final gate, Doxygen comparison or reviewer pass.
- Consulted engine graph report built at `27991610` for navigation; used actual branch and SDK for checks. No change to graph, contract, main checkout or phone.

## Baseline (one run only)

`engine/tst/run_gate.sh` with all four requested flags, on unmodified engine `852452b`. Fail-fast: Debug 68/68; Release 68/69, `abyssal_launcher_test_unit` terminated with `0xc0000409`. Both builds had zero warnings; zero unexpected Vulkan validation lines. The independent launcher archive (`738175f`) was staged after gate start, so Debug and Release do not have identical launcher coverage. Other seven lanes did not run. Logs: worktree `build-gate/logs`. Do not describe this as a nine-lane pass or attribute the launcher failure to the audio work. No redundant rerun.

**Stages 3–4: NO-GO.** Claude/user decision required on option D. Any replacement must address allocation failure across the C API in addition to passing an allocator user pointer. Alternatively authorize stages 0–1 as an independent delivery while the SDK decision is pending. No new change in scope assumed.

## Resume: user decision and shim feasibility (no production edits)

The user rejected maintaining a fork and authorized X7 only: one optional C++ translation unit returning C status codes, while retaining X6 and the unmodified prebuilt. Both platform probes must pass before integration.

- **Android arm64: pass for first reflections, not blanket SDK coverage.** Sol ran a C host and a separate `catch (...)` shim on A065 (`003036c9`), NDK 30.0.16248370. The control produced five direct/reflections outputs and freed all 110 allocations. Limiting the bump arena to 1,953,760 bytes denied allocation 101 (48 bytes, alignment 64). C received error 1, executed four synthetic LOW ticks, then released all handles (100 allocations, 100 frees, zero live bytes; exit 0). The shim used the shipped library's exception ABI without a second C++ runtime. Logs and sources: Sol scratch `sa-android-shim-0011`. This is not an engine/game integration test.
- **Windows x64: inconclusive.** Built the equivalent scratch C host and shim using UCRT64 GCC/G++ 16.2.0. The DLL has PE linker version 14.29 and the previous debugger run recorded Microsoft C++ exception `0xe06d7363`; the GCC shim object references `__gxx_personality_seh0` and `__cxa_begin_catch`. These are not proof for or against `catch (...)` interoperability. The attempted control exited with shell status 127 and empty stdout; no evidence it reached the simulator. The tool blocked the corrected PATH launch before execution because no approval channel was available and instructed against retrying in this turn. No Windows exhaustion run with the shim occurred. Sources, objects and executable: Astra scratch `sa-win-shim-0011`. Resume in an interactive turn: obtain a passing five-output Windows control before choosing the first-reflections capacity from that control and testing failure/fallback.
- **Hold X6/X7 and stages 0–2; no-go for stages 3–4.** No production changes, launcher investigation, full allocation/path audit, preset sizing, alignment stress, or new gate run. Prior branches preserved, not integrated. This is a tooling blocker, not an Astra usage limit or a demonstrated Windows catch failure.
