# 0011 — decision required; stopped before X6

Engine branch `agent/dev-leader-astra/audio-quality-1`, base `852452b`. No engine changes integrated. Do not retry the mission on a different leader as a substitute for the allocator decision.

## Verification verdict

**A′ failed the clean-exhaustion condition on the default Windows CPU backend.** The 4.8.1 release did not return control to the C host after the allocator could not supply memory on the first reflections run. The same setup without exhaustion completed five simulation/output cycles, with 122 allocations and 122 frees. The debugger log confirms a Windows C++ exception (`0xe06d7363`) from the SDK at the failed call. This is not a measured binaural-render failure. It invalidates the process-wide allocator contract requested for the spatial subsystem. Increasing the reservation changes the likelihood, not the failure semantics.

Independent leader checks: matched the release DLL SHA-256 `ca3dbc01dbc24492717011e80f6a51404ca143ae344ca660971d2c983f1e058d`, inspected control and debugger logs. Separately built a UCRT64 allocator-capacity check with `-Wall -Wextra -Werror`: sufficient memory permitted context + default HRTF open/release; a zero-byte budget at context creation or limited capacity at HRTF creation returned status 2 and a null handle. These clean initialization failures do not extend to simulation. The simulator control reported only 64-byte-aligned requests on its calling thread; observed peak live payload 1,973,016 bytes, not a production budget. No inference about other backends or concurrency. Artifacts: `dev-senior-sol/cache/scratch/sa-simulator-0011/{control.log,deny112.log,deny112-gdb.log}` and `dev-leader-astra/cache/scratch/0011-budget-*.log`. No further fault runs, sizing, alignment stress, or X6 implementation after the stop.

## Handoff and effort (parallel task elapsed times, not additive)

- Stage 0: Gemini, ~27 minutes. Partial pure settings model, public declarations, build entries and test 067 at `agent/dev-junior-gemini/aq-quality` `7474bf0`. Agent reports focused unit coverage; not independently accepted. No engine-instance glue, snapshot or integrated API. Keep branch for review, not for shipping.
- Stage 1: Grok, ~6 minutes. Pre-hook Rule 7 check and fixtures at `agent/dev-junior-grok/aq-rule7` `ad1726e`. Agent ran focused check, no integrated mixer/pose or on-phone test. No production LOW implementation.
- Stage 2: Sol, ~6 minutes, plus leader's independent open checks. Reused the SDK from 0010, took new measurements. Sol stopped without committing on `agent/dev-senior-sol/aq-simulator` at base. Raw diagnostics remain in scratch. No X6, SDK files, fallback patch or HRTF hook landed. No correction cycles. No Android tests, final gate, Doxygen comparison or reviewer pass.
- Consulted engine graph report built at `27991610` for navigation; used actual branch and SDK for checks. No change to graph, contract, main checkout or phone.

## Baseline (one run only)

`engine/tst/run_gate.sh` with all four requested flags, on unmodified engine `852452b`. Fail-fast: Debug 68/68; Release 68/69, `abyssal_launcher_test_unit` terminated with `0xc0000409`. Both builds had zero warnings; zero unexpected Vulkan validation lines. The independent launcher archive (`738175f`) was staged after gate start, so Debug and Release do not have identical launcher coverage. Other seven lanes did not run. Logs: worktree `build-gate/logs`. Do not describe this as a nine-lane pass or attribute the launcher failure to the audio work. No redundant rerun.

**Stages 3–4: NO-GO.** Claude/user decision required on option D. Any replacement must address allocation failure across the C API in addition to passing an allocator user pointer. Alternatively authorize stages 0–1 as an independent delivery while the SDK decision is pending. No new change in scope assumed.
