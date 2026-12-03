# Mission 0008 - Output-struct size negotiation (ABI safety of engine-filled public structs)

STATUS: LAUNCHED 2026-12-03 (drafted the evening before). Dev Leader: dev-leader-opus first (user decision, exceptional), Astra only as relay via mission-resume.
Owner: claude. Dev Leader: to decide when launching (default routing: dev-leader-astra first; the user chose Opus first for missions 0005-0007, ask again).
Parent branch (when launched): `agent/claude/solid-abi-2` from the engine `main` after the Mission 0007 documentation pass is integrated. Repos concerned: engine (`abyssal-engine/`) and every call site: `platform/glfw`, `platform/android`, `launcher`, `apps/00`, `apps/01`.
Sources: the two independent challenge reports below (advisor and reviewer, 2026-12-02) summarised here; originals are in the Hermes delegation transcripts deleg_605ba705.

## Problem (verified in source by the reviewer)
Mission 0007 appended four `uint64_t` fields (`over_release_count`, `over_release_bytes`, `retire_underflow_count`, `retire_underflow_bytes`) at the end of `abyssal_engine_memory_stats` (`engine/src/api/engine/memory_types.h:180-212`, new fields ~206-211). `engine_memory_fill_stats` does `memset(stats, 0, sizeof(*stats))` then stores every field (`engine/src/core/engine_memory_control.c:190`, `:249-252`), called from `abyssal_engine_get_memory_stats` (`engine/src/api/engine.c:244-252`) after `entry_check` and a NULL check only. The struct has no size or version member, so a caller built against the v15 header (32 bytes smaller) is overwritten past its object (stack smash, not a link error). `docs/engine-contract.md:239-240` and `engine/src/api/engine/core.h:88` justify it with "appended at the end + the static library is rebuilt with its host": the user rejects that assumption (a stale object file must not corrupt memory).

## Synthesis of the two opinions
Both agree: a negotiation mechanism is required, ALL engine-filled caller-owned structs must get it (not only memory_stats), `0` must NOT mean "legacy v15", and the same-class audit is part of the mission. They differ on the mechanism:
- **Advisor:** `uint32_t version` as first field of 5 structs, reject 0 and future versions, init helpers, bump API to 17. Weak points found by the reviewer: it does not protect a v15 binary either (a v15 object has `policy` at offset 0, so a leading field shifts `policy` and breaks the layout), and it needs a leading field plus a helper for every struct.
- **Reviewer (grounded in our layout, preferred):** Prefer an explicit `uint32_t struct_size` **argument** on each getter (caller passes `sizeof(its struct)`), not a leading field: a forgotten size is a compile error, offsets do not move, C `{0}` and designated initialisers keep working, and every call site must change anyway because 0 is rejected. A leading field is acceptable only if helpers pass the struct on, which this API does not.
- Claude's initial proposal (leading `size_t struct_size`, `0` = legacy, no bump) is REJECTED by both on: `0 = legacy` (stack garbage and zero-init both hit it), `size_t` (width is not an ABI constant, use `uint32_t`), and silent clamping.

## Rules to implement (reviewer's shape, adopt unless the Dev Leader demonstrates a better one)
1. Size type `uint32_t`. The caller passes `sizeof(its_struct)`.
2. `0`, `< 4`, a mid-field size, or any size that is neither a published historical snapshot nor `>= sizeof(current)` returns `INVALID_PARAMETER_EXCEPTION` and writes nothing. No silent clamping, no torn `uint64_t`.
3. A published historical snapshot size writes exactly that prefix of the CURRENT layout (append-only structs, no partial field). A size larger than `sizeof(current)` writes only `sizeof(current)` and leaves the tail untouched.
4. Validation order: `entry_check`, NULL checks, then the size check, all BEFORE any `memset` or store. NULL `info` / NULL `frame_stats` stay legal where they are today (`engine_frame.c:235`, `:409`) and must not be read as size 0. `frame_begin` mutates the frame before copying (`engine_frame.c:179`, copy at `:236`): reject a bad `info` size at the public entry, before `engine_frame_begin`.
5. Nested structs (`category_stats`, `physical_stats`) and `CATEGORY_COUNT` / `KIND_COUNT` are frozen with `_Static_assert`; a top-level size cannot re-layout them.
6. `config_init` returns void and memsets `sizeof(*config)` (`engine.c:70`): freeze `config` size (v16 did not grow it); `create` already rejects a mismatched `api_version` before reading it. Document that `host` has no size of its own (latent if it grows).
7. Documentation: amend `engine-contract.md:239-240`, `core.h:88` and section 8.19: delete "appended at the end is enough", document the size rule beside each getter, and never document `0` as v15.

## Exhaustive list of affected caller-owned output structs (reviewer; verify again before editing)
| Struct | Write site | Verdict |
|---|---|---|
| `abyssal_engine_memory_stats` | `engine_memory_control.c:190` | unsafe NOW (32 bytes) |
| `abyssal_engine_memory_failure` | `engine_memory_control.c:79` | unsafe pattern, not grown in v16 |
| `abyssal_engine_frame_stats` | `engine_frame.c:411` | unsafe pattern (grew at v12/v13) |
| `abyssal_engine_frame_info` | `engine_frame.c:236` | unsafe pattern (`transient_status` appended v13) |
| `abyssal_engine_asset_stats` | `engine_assets.c:726` | unsafe pattern |
| `abyssal_engine_mesh_asset` | `engine_assets.c:669` | unsafe pattern |
| `abyssal_engine_audio_asset` | `engine_assets.c:679` | unsafe pattern |
| `abyssal_engine_config` via `config_init` | `engine.c:70` | latent; reads already gated by `api_version` |
| `abyssal_engine_gpu` (list_gpus) | `renderer_instance.c:594-596` | safe today (capacity counts elements; element not grown); note capacity does not version the element |
| handles, `get_device_lost` `uint8_t`, scalars | - | safe |
| `step_info`, reclaimer `need`, `acquired_frame` | engine-owned | safe |
| `config` / `host` / `app` as inputs | - | already negotiated for reads |
Nothing is negotiated on an output struct today. The advisor listed 5 of these (frame_stats, frame_info, asset_stats, memory_failure, gpu): the reviewer's table is the more complete one.

## Decisions taken at launch (claude; the user left them to the recommendations, challenge them in your spec if you find a better answer)
1. Scope: ALL structs judged unsafe in the audit table, in one coherent change. 2. API version: stay inside unreleased v16 (nothing pushed); if you find a concrete reason to bump, argue it in the spec. 3. Signature style: `uint32_t struct_size` argument on each getter (reviewer's shape). The spec written first is validated by claude through your report; if it deviates from these decisions, say so explicitly.

## Open decisions (original list, now resolved above)
1. Scope: all unsafe output structs in one coherent change (recommended by both, "prevents partial ABI debt") or `memory_stats` first.
2. API version: stay inside unreleased v16 (reviewer; nothing has been pushed) or bump to 17 (advisor). Because the getters' signatures change (compile-time break for every host), a single clean bump is also defensible: decide once and document why.
3. Signature style: size argument (reviewer's preference) versus leading field plus init helper (advisor); the Dev Leader should challenge with the call-site count (tests, platform/glfw, platform/android, launcher, apps/00, apps/01).

## Work items
1. Verify the audit table in source; write the exact API spec (declarations, size snapshots, error semantics, migration of every call site) in `missions/0008-*.state.md` BEFORE implementing; claude validates the spec.
2. Implement the size negotiation for every struct judged unsafe, plus `_Static_assert`s for the frozen nested layouts and published snapshot sizes.
3. Migrate every call site in engine tests, `platform/glfw`, `platform/android` (source only, no NDK here), `launcher`, `apps/00`, `apps/01` (separate same-named branches per repo).
4. Tests (canary, one allocation with the struct at the front and `0xA5` bytes after it; a later stack local is not a canary): `sizeof` leaves the canary; size past `sizeof` leaves the tail; published prefix leaves bytes beyond the prefix; `0`, `1..3`, mid-field and between-field sizes return `INVALID_PARAMETER` with the buffer unchanged; NULL pointer; NULL engine and wrong thread leave a prefilled buffer unchanged; an old-layout proof in a separate TU with a hand-copied v15 struct and its own prototype must get `INVALID_PARAMETER` and an intact canary (not a legacy fill). Run under UBSan and the hardening lane.
5. Docs: contract, `core.h` comment, README API table, architecture, Doxygen comments in the project style, no new Doxygen warnings (documentalist afterwards for graphs and vault notes).

## Acceptance criteria
Full `engine/tst/run_gate.sh` (GATE_UBSAN=1 GATE_HARDENING=1 GATE_REQUIRE_GPU=1 GATE_LAUNCHER=1) passes every lane with 0 warnings and 0 unexpected validation messages (real output attached); zero out-of-bounds write proven by the canary tests; every unsafe struct from the table fixed or explicitly justified; all hosts still build against the new headers; reviewer verdict before integration.

## Constraints
CONVENTIONS.md and engine-contract.md; no goto, no mutable globals, single allocation point, English logs. No push, no history rewrite. No new third-party dependency. Small commits; mechanical call-site migration separate from logic. Max 2 correction cycles per task; no token budget (removed by the user). Review by the reviewer after the gate.
