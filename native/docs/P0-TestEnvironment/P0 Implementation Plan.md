# P0 — Implementation Plan (codebase-grounded)

**Purpose.** Bridge the frozen P0 design (`P0 Design Specification.md` et al.) to the existing CanDoIt
codebase. This is an implementation plan, **not** a new architecture or roadmap. Every recommendation
references real source. The architecture and P0 design are immutable inputs here.

**Method.** I surveyed the native tree before writing this. Recommendations prefer reuse; every "new
implementation required" is justified by showing the capability does not already exist.

---

## 1. Codebase survey (P0-relevant subsystems)

| Subsystem | Location | Responsibility | Maturity | Reusable for P0? | Required change |
|---|---|---|---|---|---|
| **JSON value/parse/dump** | `TestModel/include/testmodel/json.h`, `TestModel/src/json.cpp` (193 LOC) | `json::Value` with **ordered members (deterministic `dump`)**, tolerant reads (`str_at/int_at/bool_at`), `parse(text,&error)` | **Mature** — the M10 persistence substrate | **Yes, directly** — it is exactly the P0 format engine | **Relocate to Core** (see §2, §6) so the Product layer can use it without depending on an engine module |
| **Serialize + schema migration** | `TestModel/include/testmodel/serialization.h`, `TestModel/src/serialization.cpp` (`migrate(Value&)` @202, `kCurrentSchemaVersion`, free-function `serialize`/`deserialize`) | Versioned JSON persistence with forward-migration; additive fields default on read | **Mature** — proven across schema v1→v2 (M16) | **Yes, as the pattern to copy** (not the code — it is TestCase-specific) | None (reference implementation only) |
| **Diagnostics / validation vocabulary** | `Core/include/core/diagnostic.h`, `src/diagnostic.cpp` | `Diagnostic` + `DiagnosticSink`; `Severity{Hint,Info,Warning,Error,Fatal}`; `Category::Configuration`; `is_blocking()`; deterministic `sorted()`; `normalize_message()` | **Mature** — Law L6: *no module defines its own error type* | **Yes, mandatory** — P0 validation findings are Diagnostics | None to Core; P0 *uses* it |
| **Operation error handling** | `Core/include/core/status.h`, `expected.h` | `Status` (`IoError`,`NotFound`,`AlreadyExists`,`MalformedInput`,`InvalidArgument`…), `Result<T>`/`Expected`, `VoidResult`, `CDI_TRY_*` | **Mature** | **Yes, directly** — load/save/lifecycle return `Result`/`Status` | None |
| **Stable identity** | `Core/include/core/entity_id.h`, `src/entity_id.cpp` | Content-derived `EntityId` (kind+scope+name+sig → hash) | Mature | **No** — it is *content-derived*; P0 needs an id that is **stable under rename** (independent of name/path). A content hash of name would change on rename. | — (drives a new, minimal id-minting utility, §3) |
| **UUID / random** | — none — (`grep uuid\|guid\|random_device\|UuidCreate` → 0 hits) | — | absent | — | **New, minimal** (justified §3) |
| **Filesystem I/O** | `TestModel/src/host_backend.cpp:38` local `read_file`, `ofstream` writes; `EngineCli/src/main.cpp` uses `std::filesystem` (`fs::`) | ad-hoc read/write; **no atomic write, no shared helper** | thin/local | Pattern only, not shared | **New, minimal** atomic-write+read helper (justified §3) |
| **Build/layout** | `Directory.Build.props` (`NativeIncludeDirs`, `OutDir`, x64/v143), per-module `*.vcxproj`, `NativeTests` ProjectReferences | one shared props file; one static lib per module; public `include/<lib>/` only | Mature | **Yes** — new module follows the `Environment.vcxproj` leaf template | Add `Product` include dir + project (§6, §7) |
| **Test harness** | `NativeTests/src/main.cpp` (`want("tag")` dispatch), `test_harness.h`, per-suite `run_*_tests()` | filtered suite runner | Mature | **Yes** — add `run_p0_tests()` + tag `p0` | 2-line dispatch add (§6) |
| **C# product UI** | `../can_do_it/can_do_it/EnvironmentBuilderForm.cs`, `StartCenterForm*.cs` (M18A) | WinForms Start Center / builder | Mature (UI) | **Out of P0 scope** (no UI in P0) | None — noted so it is not touched |

**Survey conclusion.** P0 is ~80% reuse: JSON, migration-pattern, Diagnostics, Status/Result, build and
test infrastructure all exist. Only **id-minting** and **atomic file I/O** are genuinely absent.

---

## 2. Architecture → code mapping

| Architecture object (Product Object Model) | Code status | Verdict | Why |
|---|---|---|---|
| `TestEnvironment` (identity + SearchList + units) | **Missing** | **New (Product module)** | No product-layer object exists; `Environment/environment_model.h` is the *fixture* subsystem (different scope, R4) — must **not** be extended |
| `SearchList`, `Unit{path,role}` | **Missing** | **New (data in Product)** | Plain structs inside `TestEnvironment` |
| Persistence (serialize/deserialize/migrate) | **Pattern exists** (`testmodel/serialization.*`) | **New code, existing pattern** | Copy the free-function + `migrate(Value&)` shape; JSON engine reused |
| JSON `Value`/`parse`/`dump` | **Implemented** | **Reuse — needs relocation** | Lives in `cdi::testmodel::json`; Product depending on TestModel would violate rule 6 (product↮engine). Relocate to Core (shared foundation) |
| Validation findings | **Implemented** (`core::Diagnostic`) | **Reuse unchanged** | L6 mandates it; `Severity`/`Category::Configuration`/`is_blocking()` already fit the Error/Warning/Info model |
| Load/save error propagation | **Implemented** (`core::Status`/`Result`) | **Reuse unchanged** | `IoError`/`NotFound`/`AlreadyExists`/`MalformedInput` already exist |
| Stable `id` | **Partial** (`EntityId` exists but content-derived) | **New (needs replacement primitive)** | Rename-stable id ≠ content hash |
| Atomic save + read | **Missing** | **New (minimal)** | No temp+rename anywhere |
| Build/module wiring | **Implemented** (props + vcxproj + tests) | **Reuse (extend lists)** | Add one module + include dir + test refs |

**Needs wrapper:** none. **Needs replacement:** the id primitive (content-derived → minted). **Needs
extension:** build lists only.

---

## 3. Reuse analysis (per required P0 capability)

| P0 capability | Decision | Basis |
|---|---|---|
| JSON serialize/parse | **Reuse (relocated)** | `testmodel/json.h` `Value/parse/dump` — deterministic ordered members already guarantee canonical output |
| Schema version + migration | **Reuse pattern, new code** | mirror `serialization.cpp:migrate()`; store `schema_version` via `Value::of`, read via `int_at` |
| Validation severities + findings | **Reuse unchanged** | `core::Diagnostic`/`DiagnosticSink`; map V1–V11 to `Severity` + `Category::Configuration` |
| Error/result propagation | **Reuse unchanged** | `core::Result`/`Status`/`CDI_TRY_*` |
| Deterministic output | **Reuse (free)** | `json::Value::dump` already emits ordered members; LF/UTF-8 to confirm in a test |
| `TestEnvironment` model | **New** | no product object exists (proved: `Environment/*` is the fixture subsystem, not this) |
| Stable `id` minting | **New, minimal — JUSTIFIED** | no UUID/random facility exists (grep = 0 hits); `EntityId` is content-derived so unusable for rename-stable identity |
| Atomic write + read-file | **New, minimal — JUSTIFIED** | no atomic write anywhere; `host_backend` helpers are private + non-atomic |
| Lifecycle ops | **New (free functions)** | compose over model + persistence; no class hierarchy (rule 3) |
| Module/build/test wiring | **Reuse (extend)** | follow `Environment.vcxproj` template; extend `Directory.Build.props` + `NativeTests` |

**Justification of the two "new" items** (rule: never say "create X" without proving X is absent):
- **Id minting** — `grep -rniE "uuid|guid|CoCreateGuid|random_device|mt19937|UuidCreate"` over the native
  tree returns **zero** hits. `EntityId::make/from_hash` are deterministic content hashes; using one for
  the environment id would change the id on rename, breaking Lifecycle Spec §3 (`id` immutable across
  rename) and Test T3. Therefore a minted (random/v4-style) id is genuinely required. Keep it **in the
  Product module**, not Core: Core is the determinism-critical foundation (D1); a deliberately
  non-deterministic minter belongs with authored state, not in Core.
- **Atomic file I/O** — no temp-file-then-rename exists. `host_backend.cpp` does plain `ofstream` writes,
  which are exactly the non-atomic pattern P0 forbids (Persistence Spec §6). A ~30-LOC helper is required.
  Keep it in Product (Core currently contains no filesystem code and should stay pure computation).

---

## 4. Dependency analysis

```
        Core  (Status, Expected, Diagnostic, hash, + RELOCATED json)   ← depends on nothing
          ▲
          │  (allowed: shared foundation, used by every layer)
          │
       Product  (TestEnvironment, store, validation, id, fs)           ← NEW, leaf
          ▲
          │  (test-only)
      NativeTests
```

- **Allowed dependencies:** `Product → Core` only. `NativeTests → Product, Core`.
- **Forbidden dependencies (must be enforced):**
  - `Product → Environment` (fixture subsystem) — Architecture Risk R4/F5.
  - `Product → TestModel / Analysis / Generation / Execution / …` (engine services) — Canonical
    Architecture rule 6 (product ↮ engine). **This is the reason JSON must move to Core**: leaving JSON in
    TestModel and having Product link TestModel would be exactly this violation.
  - `Product → Engine` (the ABI) — P0 invokes no engine.
- **Potential architecture violation (call out):** the *tempting* shortcut of `Product → TestModel` for
  JSON. Rejected; relocation to Core removes the temptation structurally.
- **Cyclic dependencies:** none. Core is a sink; Product is a new leaf above Core; no back-edges. The
  relocation does not introduce a cycle (Core gains no dependency).
- **Enforcement:** the repo already lints the include-graph via public `include/<lib>/` surfaces
  (`Directory.Build.props` comment, "Review W4"). The `Product.vcxproj` must reference **only**
  `Core.vcxproj`; a review/CI check that Product's ProjectReference set == {Core} is the guard for the
  forbidden edges above (Completion Checklist G3).

---

## 5. Implementation plan (small, compiling, testable stages)

Each stage builds green and is independently testable. Order minimizes risk (boundary move first, then
model, then persistence, then safety, then validation, then lifecycle).

- **Stage 0 — Relocate JSON to Core (no behaviour change).** Move `json.h`→`Core/include/core/json.h`,
  `json.cpp`→`Core/src/json.cpp`; namespace `cdi::testmodel::json` → `cdi::core::json`. Leave
  `TestModel/include/testmodel/json.h` as a 3-line forwarding shim (`#include "core/json.h"` +
  `namespace cdi::testmodel::json { using namespace cdi::core::json; }`) so `serialization.cpp` is
  **unchanged**. Update `Core.vcxproj` (+json), `TestModel.vcxproj` (drop `src/json.cpp`). **Gate:** full
  existing suite (3408 tests) still green — proves zero behaviour change.
- **Stage 1 — Product module skeleton.** New `Product/Product.vcxproj` (leaf, references only Core, x64,
  from the `Environment.vcxproj` template), empty `include/product/` + `src/`. Add `Product\include` to
  `NativeIncludeDirs`. **Gate:** solution builds; Product.lib links empty.
- **Stage 2 — TestEnvironment model + id minting.** `test_environment.h` (structs: identity, `SearchList`,
  `Unit{path, role="UUT"}`) + `test_environment.cpp` (`create(name)` mints `id`, in-memory
  modify/dirty-flag). **Gate:** unit tests for create/modify/id-immutability compile+run.
- **Stage 3 — Serialize / deserialize + migration.** `test_environment_store.h/.cpp`: `serialize(env)` →
  canonical `core::json` doc (fixed key order, `schema_version=1`); `deserialize(text,&out,&err)` with a
  `migrate(Value&)` no-op step and **preserve-unknown**. **Gate:** round-trip (definition equality) +
  determinism (byte-identical dump) tests.
- **Stage 4 — Atomic save/load to disk.** File-local `read_file` + `atomic_write` (temp in same dir →
  fsync → backup `.bak` → atomic replace). `save(env,path)` / `load(path)` returning `core::Result`.
  **Gate:** save→load round-trip on disk; crash-simulation (interrupt before rename → original intact).
- **Stage 5 — Validation.** `test_environment_validation.h/.cpp`: run rules V1–V11 into a
  `core::DiagnosticSink` (`Category::Configuration`, `Severity` per the Validation Spec table); save is
  blocked iff `has_blocking()`. **Gate:** one test per rule asserting severity + blocking.
- **Stage 6 — Lifecycle operations.** Free functions `reload/delete/clone/import/export` over model+store
  (Lifecycle Spec tables); `clone`/`import-as-new` mint fresh ids. **Gate:** state-machine + all-or-nothing
  failure tests.
- **Stage 7 — Corpus, scale, wiring.** Freeze a small golden corpus of `.cdienv.json`; large-environment
  determinism; register `run_p0_tests()` under tag `p0` in `NativeTests/src/main.cpp` + add the test cpp +
  `Product` ProjectReference to `NativeTests.vcxproj`. **Gate:** `NativeTests.exe p0` green; full suite green.

---

## 6. Existing file modifications

| File | Why | Est. size | Risk | Avoidable? |
|---|---|---|---|---|
| `Core/Core.vcxproj` | add relocated `src/json.cpp` + `include/core/json.h` | +2 lines | **Low** | No — needed to build json in Core |
| `TestModel/TestModel.vcxproj` | drop `src/json.cpp` (now in Core) | −1 line | **Low** | No |
| `TestModel/include/testmodel/json.h` | becomes 3-line forwarding shim (keeps `serialization.cpp` untouched) | ~3 lines | **Low** | Alternative: edit `serialization.cpp` includes/namespace — *more* churn, so shim preferred |
| `TestModel/src/json.cpp` | **moved** to `Core/src/json.cpp`; namespace change | move + 1 line | **Low** | No |
| `Directory.Build.props` | append `;$(NativeRoot)Product\include` to `NativeIncludeDirs` | +1 token | **Low** | No |
| `NativeTests/NativeTests.vcxproj` | add `Product` ProjectReference + `test_p0_environment.cpp` | +6 lines | **Low** | No |
| `NativeTests/src/main.cpp` | declare + dispatch `run_p0_tests()` under `want("p0")` | +2 lines | **Low** | No |

**No engine *service* source is modified.** The only touched engine files are the JSON relocation
(infrastructure, not a service) and pure build/test wiring. `serialization.cpp` and all analysis/
generation/execution code are untouched. This satisfies "existing engine code unchanged whenever
possible" while honouring the stronger product↮engine boundary (the relocation is what makes both true at
once).

**Note on the relocation trade-off.** Strict "touch no engine file" would instead make `Product` depend on
`TestModel` for JSON — but that is a **frozen-architecture violation** (rule 6). When the soft "don't
modify" guidance conflicts with the hard product↮engine boundary, the boundary wins; the relocation is the
minimal, contained way to satisfy it (JSON is Core-grade infrastructure that was merely mis-filed).

---

## 7. New files (kept minimal)

| File | Why it must exist | Could it be avoided? |
|---|---|---|
| `Product/Product.vcxproj` | the new product-layer static lib (leaf, Core-only) | No — P0 needs its own module (R4: not inside `Environment`) |
| `Product/include/product/test_environment.h` | the `TestEnvironment` + `SearchList` + `Unit` model | No — the P0 object |
| `Product/src/test_environment.cpp` | model logic + id minting (file-local) | No |
| `Product/include/product/test_environment_store.h` | `serialize`/`deserialize`/`save`/`load` (free functions, mirroring `testmodel/serialization.h`) | No |
| `Product/src/test_environment_store.cpp` | persistence + migration + atomic I/O (file-local `atomic_write`/`read_file`) | No |
| `Product/include/product/test_environment_validation.h` | `validate(env) → DiagnosticSink` (rules V1–V11) | No |
| `Product/src/test_environment_validation.cpp` | validation impl | No |
| `NativeTests/src/test_p0_environment.cpp` | the P0 test suite (`run_p0_tests()`) | No |

**Deliberately NOT created** (rule 3, minimize abstraction): no separate `product_fs.*`, no
`product_id.*`, no lifecycle "manager" class — id minting and atomic I/O are file-local helpers, and
lifecycle ops are free functions over model+store (mirroring how `testmodel/serialization.h` is free
functions, not a class). New public classes: **zero** — the model is plain structs; everything else is
free functions. (If a second consumer later needs atomic I/O or id-minting, promote them to Core then, not
now.)

---

## 8. Implementation risks

| Type | Risk | Cause | Impact | Mitigation | Detection |
|---|---|---|---|---|---|
| **Technical** | JSON relocation breaks TestModel build | namespace/include churn | red build | forwarding shim keeps `serialization.cpp` unchanged; Stage 0 gates on full suite | run 3408-test suite after Stage 0 |
| **Technical** | Non-deterministic dump (key/line-ending drift) | relying on map order / CRLF | round-trip/diff break | `json::Value` already orders members; add a determinism test (LF/UTF-8) | Test T2/Stage 3 gate |
| **Technical** | Non-atomic save corrupts file on crash | plain `ofstream` (the `host_backend` pattern) | lost environment | temp+fsync+rename+`.bak` helper | crash-simulation test Stage 4 |
| **Architectural** | Product→engine coupling creeps in (JSON, or "just reuse TestModel") | convenience | frozen boundary (rule 6) broken | relocate JSON to Core; `Product.vcxproj` references **only** Core | CI/review: Product ProjectReference set == {Core} (G3) |
| **Architectural** | Overloading `Environment` fixture subsystem | shared word "environment" | R4/F5 god-object | Product is a **separate** module; no dependency on `native/Environment` | dependency review (G3) |
| **Architectural** | Derived data leaks into the file | caching resolved paths/facts | file stops being source-of-truth (F6) | schema is a closed whitelist; validation is pure (no path rewrite) | key-set ⊆ whitelist test (T7) |
| **Migration** | Future schema change breaks old files | non-additive edit without a step | data loss | copy the additive `migrate()` discipline; bump only on breaking change; refuse newer files | migration tests T9 |
| **Migration** | Unknown fields dropped | loader ignores unknown keys | forward-compat break (F3) | preserve-unknown on the model, write back verbatim | preservation test T5 |
| **Testing** | Round-trip test compares volatile metadata | comparing whole file incl. timestamps | false failures | compare **definition** only (Persistence Spec §2) | Stage 3 test design |
| **Testing** | P0 tests accidentally link the fixture subsystem | copy-paste from Environment tests | boundary erosion | test cpp includes only `product/*` + `core/*` | build-input review (T14) |
| **Maintenance** | `id` derived from name/path later "for convenience" | misunderstanding identity | rename breaks references | minted id, documented; test asserts id stable on rename | Test T3 |
| **Maintenance** | "Missing compiler"/role logic added in P0 | scope creep from P1/P2 | boundary + scope bloat | Validation Spec V5 = N/A in P0; role fixed to UUT, preserved-not-acted | scope review; T6 |

---

## 9. Final implementation checklist (ordered as coding proceeds)

**Stage 0 — JSON relocation (boundary first)**
1. [ ] Move `TestModel/src/json.cpp` → `Core/src/json.cpp`; `TestModel/include/testmodel/json.h` →
   `Core/include/core/json.h`; rename namespace to `cdi::core::json`.
2. [ ] Replace `TestModel/include/testmodel/json.h` with a forwarding shim (`#include "core/json.h"` +
   `namespace cdi::testmodel::json { using namespace cdi::core::json; }`).
3. [ ] `Core.vcxproj`: add `src/json.cpp` + `include/core/json.h`. `TestModel.vcxproj`: remove
   `src/json.cpp`.
4. [ ] Build all; **run full NativeTests suite — must stay green (3408).** ← gate.

**Stage 1 — Product module**
5. [ ] Create `Product/Product.vcxproj` from the `Environment.vcxproj` template; **ProjectReference =
   Core only**; new ProjectGuid.
6. [ ] Append `;$(NativeRoot)Product\include` to `NativeIncludeDirs` in `Directory.Build.props`.
7. [ ] Build; Product.lib links empty. ← gate.

**Stage 2 — Model + id**
8. [ ] `product/test_environment.h`: structs for identity (`id`,`name`,`description`), `SearchList`
   (`source_dirs`,`include_dirs`,`defines`), `Unit{path, role="UUT"}`, and the aggregate `TestEnvironment`.
9. [ ] `test_environment.cpp`: `create(name)` mints a v4-style id (file-local minter); in-memory
   modify + dirty flag; `id` immutable on rename.
10. [ ] Tests: create, modify, id-stable-on-rename. ← gate.

**Stage 3 — Persistence**
11. [ ] `product/test_environment_store.h`: free functions `serialize`, `deserialize` (mirror
    `testmodel/serialization.h`).
12. [ ] `test_environment_store.cpp`: build/read `core::json` doc, fixed key order, `schema_version=1`,
    `migrate(Value&)` no-op, **preserve-unknown**.
13. [ ] Tests: round-trip (definition equality), determinism (byte-identical dump), unknown-field
    preservation. ← gate.

**Stage 4 — Atomic disk I/O**
14. [ ] File-local `read_file` + `atomic_write` (temp→fsync→`.bak`→atomic replace) in the store cpp.
15. [ ] `save(env,path)`/`load(path)` returning `core::Result`/`Status`.
16. [ ] Tests: on-disk round-trip; crash-before-rename leaves original intact; backup recovery. ← gate.

**Stage 5 — Validation**
17. [ ] `product/test_environment_validation.h`: `validate(env) → core::DiagnosticSink`.
18. [ ] Implement V1–V11 with the Validation Spec severities (`Category::Configuration`); path
    normalization for V1/V2; save blocked iff `has_blocking()`; V5 explicitly **not** implemented.
19. [ ] Tests: one per rule (severity + blocking + full-result-set). ← gate.

**Stage 6 — Lifecycle**
20. [ ] Free functions `reload`, `delete`, `clone`, `import` (as-new + preserving), `export` over
    model+store; clone/import-as-new mint new ids; all-or-nothing failure semantics.
21. [ ] Tests: state machine (NEW/DIRTY/CLEAN), dirty-reload confirmation, atomic export/import. ← gate.

**Stage 7 — Corpus + wiring + close-out**
22. [ ] Freeze a golden corpus (minimal / full / empty-named / unicode / preserved-unknown /
    reserved-role); large-environment determinism test.
23. [ ] `NativeTests.vcxproj`: add `Product` ProjectReference + `src/test_p0_environment.cpp`.
24. [ ] `NativeTests/src/main.cpp`: declare `run_p0_tests()` + `if (want("p0")) run_p0_tests();`.
25. [ ] `NativeTests.exe p0` green; **full suite green**; walk the P0 Completion Checklist (A1–H2);
    confirm **G1 (no derived data), G2/G3 (engine untouched, Product refs = Core only)** by inspection. ←
    P0 done.
```
```
