# Mission 0011 - Audio quality API + Steam Audio (stages 0 to 2)

Owner: claude. Routing: **dev-leader-astra first** (usage limit reset expected 2026-12-04 12:52), dev-leader-opus only as relay via `mission-resume` (once). Unless the user inverts it explicitly for this mission.
Base: engine repo `abyssal-engine/` `main` (contains this contract and mission 0010, integrated at 52e87dd). Branch for the Dev Leader: `agent/dev-leader-<astra|opus>/audio-quality-1`; same-named branches from `main` in other repos only if touched. claude creates the branch and worktree in the engine repo BEFORE delegating and sets `delegation.worktree_isolation: false` for the run (nested repo). All work in own git worktrees under `.worktrees/`; never switch the real checkouts. Progress goes in `missions/0011-audio-quality-steam-audio.state.md`; do not edit this contract. No token budget; max 2 correction cycles per task. No push. Do not run commands needing user approval (no `rm -rf` of directories you did not create, no `branch -D` of unmerged branches, no `worktree remove --force`).

## Sources to read first (graphify-first, AGENTS.md section 4)
- `missions/0010-audio-device-layer.md` and its `.state.md`: **the Quality API spec (sections 1-10 of the state file) is the design to implement**; Part B spike report (Steam Audio 4.8.1 facts, measurements, probe sources paths); device seam rules in `docs/engine-contract.md` 8.22.
- `docs/CONVENTIONS.md` (no goto, no mutable globals except documented audit exceptions, single allocation point, English logs, passive engine, `engine_tuning` for measured values), `docs/engine-contract.md` 8.21-8.22, `docs/architecture.md` audio sections, `engine/graphify-out/GRAPH_REPORT.md`.
- User example document: `state-of-art/Abyssal_Engine_Architecture_Audio_v2.pdf` (an example only; the reviewed spec wins where they differ).

## Decisions already taken by the user (2026-12-04)
- OpenAL is gone; miniaudio is the engine-owned device layer (0010, integrated). Our integer software mixer stays; `OFF` is the bit-exact default and the golden path (tests 061/062 stay on it and never link Steam Audio).
- Selectable audio quality, defined in the ENGINE (named presets over ONE validated settings struct, Custom = same struct edited field by field, no per-toggle setters, every call takes `abyssal_engine*`, no global setter, additive size-negotiated API, v16 unchanged unless a bump is argued and approved by the user). The APPLICATION chooses; the engine never reads the INI.
- Steam Audio library size (about 50 MB Windows, 21 MB Android arm64) is accepted as an OPTIONAL component.
- **Allocator bridge: option A' accepted** (reviewer, advisor and user agree), as written in spec section 8: audit exception **X6**, exactly one spatial context per process, a static trampoline that allocates ONLY from a bounded AUDIO arena reserved once on the owner thread at spatial open (never `engine_memory_alloc`), arena exhaustion fails the Steam Audio call/open cleanly, second engine gets `effective < requested` with reason `SPATIAL_CONTEXT_BUSY`. Rejected: own heap, thread-local engine pointer. **Condition (advisor, accepted by claude): the verification phase below must pass before X6 code lands. If it fails, STOP and report to claude: the fallback is patching Steam Audio to add a user pointer (option D), which needs a new user decision.**
- Ultra must not depend on Radeon Rays/TAN (Windows/AMD only).

## Stages in scope (each stage behind the full gate; stage 5 and stages 3-4 are NOT in this mission)
**Stage 0 - settings/preset/capabilities API (no Steam Audio).** Implement spec sections 1-7 and 10: settings struct, presets `OFF/LOW/MEDIUM/HIGH/ULTRA` as `static const` bundles, `get_quality` derived from EFFECTIVE settings with 0 resolved to the tuning default, `set_settings` with the validation matrix and validation order, requested vs effective with reason bits (including `SPATIAL_CONTEXT_BUSY`, `LIBRARY_MISSING`), `get_capabilities`, budgets in `engine_tuning`, hot-change rules (open-time vs next-render snapshot via release/acquire). Tests: validation matrix, derivation, invalid combos change nothing, ABI static asserts, accounting back to 0.
**Stage 1 - LOW in our mixer.** Listener/voice pose API, distance attenuation, pose to pan in Q16, `play_spatial`-class additive API. Rule 7 stays valid on the render path (extend the allow-list/check BEFORE the spatial hook lands, with a committed negative control). Non-spatial voices stay bit-exact: 061/062 unchanged and green. Decide and document determinism for spatialized voices.
**Stage 2 - optional Steam Audio build + HRTF.** Build option (default OFF) that links the prebuilt/own-built phonon; runtime probe (library missing => `LIBRARY_MISSING`, effective LOW); binaural hook before the voice sum; allocator bridge X6; rule 7 extension; audit row X6 in `audit-globals-and-jumps.md` (next to X1-X5); no SDK files vendored without license notices (Apache-2.0 notice inventory is in the Part B report). Windows MSYS2 UCRT64 (the spike linked with our gcc; re-verify) and Android arm64 cross-build (NDK 30.0.16248370 under `%LOCALAPPDATA%/Android/Sdk`, phone A065 authorised: see 0010 state file and `platform/android/tst/run_device_tests.sh`; no hard-coded paths, SDK/NDK from env).

### Mandatory verification phase BEFORE X6 code (first task of stage 2, results in the state file)
Measure, do not assume (advisor listed these as UNVERIFIED; the spike only proved binaural steady-state = 0 allocations/locks):
1. Which threads call the allocate/free callbacks (main, simulator, reflections, Embree/OpenCL): instrument with thread id, size, alignment, ptr, for context creation, simulator creation, scene commit, simulate, binaural apply, release.
2. Allocator contract: alignments requested, free patterns, frees during simulation, concurrent calls (decides bump arena vs free-list arena vs atomic/lock-free structure; a mutex is NOT acceptable if any callback can run on the audio thread).
3. NULL-return behaviour: force exhaustion at init, first simulate, steady state; Steam Audio must return an error code, not crash.
4. Arena sizing per level from real peaks (IR buffers, meshes, sources); store in `engine_tuning`.
5. Alignment stress (16 to 4096).
If any answer breaks A' (e.g. continuous allocation from its own threads with no NULL tolerance), stop and report.

## Out of scope (later missions)
Stage 3 (direct simulation: occlusion, air absorption, scene/material bytes, host-pumped simulate), stage 4 (transmission, reverb, baked reflections), stage 5 (real-time reflections, pathing); launcher/app UI and INI `[audio]` keys (spec section 9 is the contract for that later mission); the `apps/00` Makefile openal leftover; Linux link line (`-lpthread -ldl -lm`) unless trivially fixed in the engine CMake/.pc (then do it, say so); the two reviewer LOW leftovers of 0010 may be fixed here if touched (suspend retry on a quarantined device must call `stop_and_drain` again and propagate failure; AAudio reroute: treat `pendingReroutes != 0` as unconfirmed or always settle on AAudio).

## Acceptance criteria
- Spec-conformant API for stages 0-2, v16 unchanged (or a user-approved bump), no `ma_*`/`IPL*` type in public headers, frozen 16-byte descriptors untouched.
- Baseline gate recorded first (once), full gate once on the final integrated state (9 lanes, with `GATE_UBSAN=1 GATE_HARDENING=1 GATE_REQUIRE_GPU=1 GATE_LAUNCHER=1`); 061/062 green and not linked to phonon; 0 new warnings; Doxygen warnings not above main (43 at 52e87dd).
- Rule 7 covers the new render path code with a committed negative control; real-time path proven allocation/lock/syscall free (hook-based probe like the spike's, committed as a test if a phonon-free way exists, otherwise documented and run in the spike harness).
- Verification phase results recorded and X6 documented; second-engine behaviour tested.
- On-phone test (Android arm64) of the stage 1 path at least; Steam Audio on phone only if the build works; report honestly what ran.
- Reviewer pass (claude runs it) before integration; max 2 correction cycles, then escalate.

## Deliverables
Branches and commits in each touched repo, the state file with the verification-phase report, effort actually spent per stage, open points, and a go/no-go proposal for stages 3-4. Report in English per team-protocol: reused vs redone, tests really run, open points.
