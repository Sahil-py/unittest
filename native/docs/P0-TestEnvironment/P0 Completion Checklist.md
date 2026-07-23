# P0 — Completion Checklist

**Task 9.** P0 is complete when **every** item below is objectively verified. Each item is a checkable fact,
not a judgement. Items reference the success criteria (S1–S9), risks (R-P0-*), and test areas (T1–T14) from
the P0 design set.

Verification column: **Test** = proven by an automated test; **Inspect** = proven by build/dependency/file
inspection; **Review** = proven by design/schema review against a spec.

---

## A. Capability (the user can do the P0 things)

- [ ] **A1.** A `TestEnvironment` can be created with a name and receives a stable, auto-generated `id`. *(S1; T11; Test)*
- [ ] **A2.** Identity (name, description) can be configured and persisted. *(S1; T1; Test)*
- [ ] **A3.** SearchList (source dirs, include dirs, defines) can be configured, ordered, and persisted. *(S1; T1; Test)*
- [ ] **A4.** Units Under Test can be added/removed/reordered and persisted (role fixed to `"UUT"`). *(S1; T1, T6; Test)*
- [ ] **A5.** An environment can be saved to a `.cdienv.json` file. *(S1; T11; Test)*
- [ ] **A6.** An environment can be reloaded from disk. *(S1; T1, T11; Test)*

## B. Round-trip & determinism

- [ ] **B1.** Save→load yields a **definition-equal** model for every field-space case, **including list order**. *(S2; T1; Test)*
- [ ] **B2.** Round-trip equality is checked on the **definition**, excluding volatile metadata (documented and enforced in the test). *(S2; T1; Review+Test)*
- [ ] **B3.** The same model serializes to **byte-identical** canonical content on repeated saves. *(S3; T2; Test)*
- [ ] **B4.** Byte-identical canonical content holds **across at least two OS/machines**. *(S3; T2; Test)*
- [ ] **B5.** Canonical content contains **no timestamp/volatile bytes**, uses LF + UTF-8 + fixed key order. *(S3; T2; Inspect+Test)*

## C. Versioning, compatibility, migration

- [ ] **C1.** Every persisted file carries `object_kind` and integer `schema_version` (=1 in P0). *(S4; T9; Inspect)*
- [ ] **C2.** A current-version file loads directly. *(S4; T9; Test)*
- [ ] **C3.** An older-version file **migrates up** with no data loss (proven with a simulated `1→2` migration). *(S4; T9; Test)*
- [ ] **C4.** A newer-than-reader file is **refused** with an actionable error and left untouched. *(S4; T9; Test)*
- [ ] **C5.** Unknown fields (top-level and nested) are **preserved verbatim** across load→save. *(S5; T5, T13; Test)*
- [ ] **C6.** A file is **never** rejected solely for containing unknown fields (Info severity). *(S5; T10; Test)*

## D. Persistence safety

- [ ] **D1.** Save is atomic: an interruption after temp-write/before rename leaves the **prior good file intact**. *(S6; T8; Test)*
- [ ] **D2.** Save is atomic: an interruption **during** temp-write never touches the target. *(S6; T8; Test)*
- [ ] **D3.** A single backup of the prior good file is produced on overwrite. *(S6; T8; Test)*
- [ ] **D4.** A corrupt target is detected (no partial load), reported precisely, and backup recovery is offered and reported (not silent). *(T8, T10; Test)*
- [ ] **D5.** A serialization error aborts save **before** any disk write; in-memory model unchanged. *(T8; Test)*

## E. Validation

- [ ] **E1.** Duplicate UUT → **Error**, save blocked, both entries named. *(V1; T4, T10; Test)*
- [ ] **E2.** Non-existent path → **Warning**, save allowed. *(V2; T10; Test)*
- [ ] **E3.** Malformed path string → **Error**. *(V3; T10; Test)*
- [ ] **E4.** Invalid SearchList structure/type → **Error**; odd-but-parseable define → **Warning**. *(V4; T10; Test)*
- [ ] **E5.** "Missing compiler" is **not** evaluated in P0 (no such rule fires). *(V5; Review)*
- [ ] **E6.** Empty (named, no units) environment → **Warning**, save allowed. *(V6; T10; Test)*
- [ ] **E7.** Missing `id`/`name` or wrong `object_kind`/bad version type → **Error**, load blocked. *(V9; T10; Test)*
- [ ] **E8.** Corrupted/foreign file → **Error**, refuse, no partial model. *(V10; T10; Test)*
- [ ] **E9.** Non-UUT `role` value → **Info**, preserved, not acted upon. *(V11; T6; Test)*
- [ ] **E10.** Validation returns the **full result set** (all findings), carries rule id + severity + message + locator, and **never mutates** model or files. *(Validation Spec §5; T10; Test)*
- [ ] **E11.** Path normalization matches the spec (case/slash/relative), and the **persisted path is the user's original string**. *(V2/§2; T4; Test)*

## F. Lifecycle

- [ ] **F1.** State machine (NEW/DIRTY/CLEAN) and the dirty flag behave per spec across create/modify/save/reload. *(T11; Test)*
- [ ] **F2.** `id` is immutable across rename/move/reload/export; Clone and import-as-new mint a **new** `id`. *(R-P0-7; T3; Test)*
- [ ] **F3.** Reload of a DIRTY environment requires confirmation and, when confirmed, discards unsaved edits; on error the prior model is preserved. *(T11; Test)*
- [ ] **F4.** Delete removes the environment file(s) per policy; on error the file is intact. *(T11; Test)*
- [ ] **F5.** Clone produces an **independent** deep copy (incl. preserved-unknown); source unchanged. *(T11; Test)*
- [ ] **F6.** Import (as-new and preserving-id) and Export behave per spec; export/import use atomic writes; no partial destination on failure. *(T11; Test)*
- [ ] **F7.** No lifecycle operation invokes the engine (no parse/analyze/generate/build/execute/ABI). *(§Integration; T7; Inspect+Test)*

## G. Boundary & engine-unchanged

- [ ] **G1.** The persisted file's key set ⊆ (P0 whitelist ∪ preserved-unknown) — **no derived/generated data** present. *(S9; T7; Test)*
- [ ] **G2.** No engine subsystem source file is modified by the P0 change set. *(S8; T14; Inspect)*
- [ ] **G3.** The P0 product module's build/dependency graph **excludes `native/Environment`** (the fixture subsystem) and all engine subsystems. *(R-P0-8; T14; Inspect)*
- [ ] **G4.** The full existing engine test suite passes unchanged after P0 is added. *(S8; T14; Test)*
- [ ] **G5.** P0 lives in the new product-layer module (per Design §0), not inside any engine module. *(Review)*

## H. Scale & regression

- [ ] **H1.** Environments with thousands of units/paths round-trip and remain deterministic; save/load time is roughly linear. *(T12; Test)*
- [ ] **H2.** A frozen **golden corpus** of environment files loads, validates at expected severities, and canonical-serializes to frozen bytes; any change to a golden is a deliberate, reviewed decision. *(T13; Test)*

---

## Sign-off condition

P0 is **DONE** when every box A1–H2 is checked, the golden corpus is frozen, and a reviewer confirms
**F5 (no compiler rule), G1 (no derived data), and G2/G3 (engine untouched, fixture subsystem
independent)** by direct inspection — these three are the boundary guarantees that the rest of the roadmap
depends on and are the most damaging to get wrong silently.

**Explicitly NOT required for P0 done** (guards against over-building): any UI, Dependency View, stub/role
editing, compiler configuration, coverage, execution, generation, multi-environment Project, or DataAPI.
Their absence is correct, not incomplete.
