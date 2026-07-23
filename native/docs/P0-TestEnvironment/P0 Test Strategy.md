# P0 — Test Strategy

**Task 7.** The verification strategy for P0 — **what must be proven and how**, without writing the tests.
Each area states its **objective**, **method**, and **pass condition**, and maps to the P0 success criteria
(S1–S9) and risks (R-P0-*) from *P0 Design Specification.md*. These mirror the engine's own discipline
(deterministic serialization, golden corpora, regression) already used in the TestModel/RDL milestones.

Test placement (per Risk R-P0-8): P0 tests live with the **new product module**, not with the fixture
`Environment` tests. They must not link the fixture subsystem.

---

## T1 — Round-trip persistence (→ S1, S2; F1)
- **Objective.** A saved environment reloads into a definition-equal model.
- **Method.** Build models across the P0 field space (identity only; identity + search_list; identity +
  units; full; empty-but-named; ordered lists with meaningful order; Unicode name; long paths). Save → load
  → compare **definition** equality (identity core + search_list + units incl. order + preserved-unknown).
  Explicitly do **not** compare volatile metadata.
- **Pass.** Every case: reloaded definition equals the original. Order preserved in all lists.

## T2 — Deterministic serialization (→ S3; F2, R-P0-1)
- **Objective.** The same model always yields byte-identical canonical content.
- **Method.** Serialize the same model twice → compare bytes. Serialize, mutate an unrelated in-memory
  field and revert, serialize again → compare. Run on a second machine/OS (Windows + one other) → compare.
  Confirm LF endings, UTF-8, fixed key order, no timestamp bytes in canonical content.
- **Pass.** All byte-identical; no volatile data in the canonical bytes.

## T3 — Identity stability (→ R-P0-7)
- **Objective.** `id` survives rename/move/reload/export; new objects get new ids.
- **Method.** Create → capture `id`; rename, change description, add/remove units, save, reload → assert
  `id` unchanged. Move the file (path change) → reload → `id` unchanged. Clone and import-as-new → assert a
  **different** `id`. Export → assert `id` preserved in the exported file.
- **Pass.** `id` immutable except on Create/Clone/import-as-new, where it is fresh.

## T4 — Path normalization & duplicate detection (→ V1, V2, V3; R-P0-5)
- **Objective.** Duplicates are caught regardless of case/slashes/relative form; existence checks are
  correct; the stored path is the user's original.
- **Method.** Feed unit sets differing only by case (`Src/Queue.c` vs `src/queue.c`), by separator
  (`src/queue.c` vs `src\queue.c`), by relative/absolute equivalence → expect V1 Error on Windows. Feed
  a non-existent path → expect V2 Warning (not Error), save still succeeds. Feed an empty/illegal path →
  V3 Error. Confirm the persisted string is the original, un-normalized form.
- **Pass.** Severities and blocking behaviour exactly per the Validation Spec; persisted path unchanged by
  normalization.

## T5 — Unknown-field preservation (→ S5; F3, R-P0-3, V8)
- **Objective.** Unknown keys survive load→save unharmed.
- **Method.** Load a version-1 file containing extra top-level and nested keys (including a future-looking
  `stub_decisions` blob and an unknown scalar). Save. Diff the unknown regions byte-for-byte against the
  input. Also: load → modify a known field → save → confirm unknown keys still present.
- **Pass.** All unknown keys preserved verbatim; no Error raised for their presence (Info only).

## T6 — Reserved-role forward-compat (→ R-P0-6, V11)
- **Objective.** P0 does not interpret or drop P1 role values.
- **Method.** Load a file whose `units[].role` is `"StubbedDependent"`. Round-trip. Assert the value is
  preserved and that **no P0 logic branched on it** (env behaves identically to a UUT-only env; no stub
  handling occurs).
- **Pass.** Role value round-trips untouched; P0 remains role-agnostic.

## T7 — Persistence boundary / no derived data (→ S9; F6, R-P0-2)
- **Objective.** The file contains only the intent whitelist.
- **Method.** After configuring and saving a rich environment, parse the file and assert its key set ⊆
  (P0 whitelist ∪ preserved-unknown). Assert absence of any derived key (no parsed symbols, dependency
  graph, resolved absolute-path cache, harness text, results). Confirm no engine call occurred during
  create/configure/save (no analysis, no ABI use).
- **Pass.** Only whitelisted/preserved keys present; zero derived artifacts; zero engine invocation.

## T8 — Atomic save & crash recovery (→ S6; F4, R-P0-4)
- **Objective.** An interrupted save never corrupts the prior good file.
- **Method.** Simulate failure at each save step: after temp-write but before rename; during temp-write.
  Assert the target file is either the old good content or the full new content — never truncated. Verify a
  single `.bak` of the prior good file exists after a successful overwrite. Corrupt the target and confirm
  recovery-from-backup is offered and works, and is reported (not silent).
- **Pass.** No scenario yields a truncated/partial target; backup behaves as specified.

## T9 — Version migration (→ S4; F3, V7)
- **Objective.** Older files migrate; newer files are refused; current files load directly.
- **Method.** With reader at `Rmax = 1`, load a v1 file → direct load. Simulate a future reader at `Rmax = 2`
  with a registered `1→2` migration; load a v1 file → assert migrated model correct and re-saved at v2.
  Present a file with `schema_version` = `Rmax + 1` → assert refuse-to-load Error with actionable message,
  and the file is left untouched.
- **Pass.** Migrate/direct/refuse exactly per Persistence Spec §4; no data loss on migration; no silent
  read of a newer file.

## T10 — Invalid-data handling (→ S7; F7)
- **Objective.** Every validation rule behaves at its specified severity.
- **Method.** One case per rule V1–V11 (skipping V5 as N/A): duplicate UUT (Error/block), non-existent path
  (Warning/allow), malformed path (Error), bad SearchList type (Error), empty environment (Warning/allow),
  newer version (Error/refuse), unknown field (Info/preserve), missing `id`/`name`/bad `object_kind`
  (Error/block-load), corrupted JSON (Error/refuse), non-UUT role (Info/preserve). Assert severity, blocking
  behaviour, and that the full result set (not just the first) is returned.
- **Pass.** Each rule matches the Validation Spec table exactly; validation never mutates the model/files.

## T11 — Lifecycle operations (→ Lifecycle Spec)
- **Objective.** Create/Load/Modify/Save/Reload/Delete/Clone/Import/Export behave per spec, including
  all-or-nothing failure.
- **Method.** Drive the state machine: create→modify→save→reload; reload of a DIRTY env requires
  confirmation and, when confirmed, discards edits; delete removes file(s); clone produces an independent
  new-id copy; import-as-new mints a new id; import-preserving surfaces id collisions; export writes a
  self-contained file with atomic-write. Inject I/O failures to confirm prior state is preserved on error.
- **Pass.** All transitions and failure-handling match the Lifecycle Spec tables; no partially-applied
  operation.

## T12 — Large environments (scale)
- **Objective.** Correctness and determinism hold at scale; performance is acceptable.
- **Method.** Generate environments with thousands of units and many search-list entries. Round-trip;
  determinism check; save/load timing recorded. (No hard performance SLA in P0; the objective is
  "no super-linear blowup and determinism preserved.")
- **Pass.** Round-trip and determinism hold; save/load complete in reasonable, roughly-linear time; ordering
  preserved across thousands of entries.

## T13 — Golden-corpus regression
- **Objective.** A fixed set of environment files continues to load and round-trip identically over time —
  the durable guard against accidental format drift.
- **Method.** Maintain a small **golden corpus** of `.cdienv.json` files (hand-authored: minimal, full,
  empty-named, unicode, with-preserved-unknown, with-reserved-role). Each must load, validate at expected
  severities, and round-trip to byte-identical canonical content. Freeze their expected canonical bytes as
  goldens. Any future change that alters a golden must be an explicit, reviewed format decision.
- **Pass.** Every golden loads and canonical-serializes to its frozen bytes; deviations fail the build.

## T14 — Engine-unchanged guard (→ S8; F5, R-P0-8)
- **Objective.** P0 changes no engine code and does not depend on the fixture subsystem.
- **Method.** Confirm the P0 module's build inputs exclude every engine subsystem and `native/Environment`;
  confirm no engine source file is modified by the P0 change set; confirm the full existing engine test
  suite still passes unchanged.
- **Pass.** Zero engine-source edits; P0 module dependency graph excludes the fixture subsystem; existing
  engine suite green.

---

## Coverage map (strategy → criteria)

| Success criterion | Covered by |
|---|---|
| S1 create/configure/save | T1, T11 |
| S2 round-trip no loss | T1, T5, T13 |
| S3 deterministic serialization | T2, T12, T13 |
| S4 versioning behaviour | T9 |
| S5 unknown-field preservation | T5, T13 |
| S6 atomic save | T8 |
| S7 validation severities | T10 |
| S8 engine unchanged | T14 |
| S9 no derived artifact persisted | T7 |

| Risk | Covered by |
|---|---|
| R-P0-1 determinism | T2 |
| R-P0-2 derived leak | T7 |
| R-P0-3 unknown drop | T5 |
| R-P0-4 crash save | T8 |
| R-P0-5 path norm | T4 |
| R-P0-6 P1 scope creep | T6 |
| R-P0-7 identity | T3 |
| R-P0-8 subsystem overload | T14 |
