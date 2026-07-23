# P1 — Implementation Survey (final planning artifact)

**Status: planning only. No code.** Bridges the frozen P1 specs (Functional + Technical Design) to the
existing codebase and determines exactly how to implement P1 with least disruption. Conforms to all
authoritative inputs; contradicts none. Every reuse/extend/new conclusion references real source.

**Method.** The reusable subsystems were read before writing: RDL1 (`testmodel/dependency_closure.h`),
RDL2 (`testmodel/linkage_policy.h`), the `deps` export (`EngineCli/src/main.cpp`), the ABI call-graph
accessors (`include/candoit_abi.h`), and the P0 Product module. Findings below are grounded in those.

---

## 1. Codebase survey (P1-relevant subsystems)

| Subsystem | Location | Responsibility | Maturity | Reuse verdict |
|---|---|---|---|---|
| **RDL1 dependency facts + closure** | `TestModel/include/testmodel/dependency_closure.h` (`cdi::testmodel`) | `DependencyFacts{defining_tu: fn→unit, referenced: unit→fns}`, `parse_dependency_facts(istream)`, `Closure{translation_units, unresolved_symbols, edges}`, `DependencyClosureBuilder` | **Mature** (this session, frozen) | **Reuse by the ADAPTER only** — engine module, Product may not reference it |
| **RDL2 linkage policy** | `TestModel/include/testmodel/linkage_policy.h` (`cdi::testmodel`) | `LinkagePlan{real_tus, stubbed_tus, decisions}`, `CurrentPolicy` (isolation-first), `measure_stub_impact` — **TU-level only** | Mature, frozen | **Reuse by the ADAPTER** for the unit-level proposal; no function-level SBF here |
| **`deps` fact export** | `EngineCli/src/main.cpp` `run_deps` | Emits `DEF/REF <tu> <function>` from the frozen call graph (`cdi_project_get_function` + callees) | Mature | **Reuse the logic** in the adapter (in-process) or the TSV via `parse_dependency_facts` |
| **ABI call graph / function identity** | `include/candoit_abi.h` (`cdi_function_info{name[128],file[260]}`, `cdi_project_get_function`, `cdi_project_get_function_callee`/`cdi_name_info`) | The frozen facts source: functions and caller→callee edges | Frozen ABI | **Reuse** — function identity `(file,name)` == P1 `(unit_path,function)` |
| **Core JSON** | `Core/include/core/json.h` (`cdi::core::json`) | ordered `Value`, `parse`, `dump` (deterministic) | Mature (relocated P0 Stage 0) | **Reuse unchanged** — Product's persistence substrate |
| **Core diagnostics** | `Core/include/core/diagnostic.h` | `DiagnosticSink`, `Severity`, `Category::Configuration`, `DiagCode`, deterministic `sorted()`/`content_hash()` | Mature | **Reuse unchanged** — validation surface (both tiers) |
| **Core error handling** | `Core/include/core/{expected.h,status.h}` | `Result`/`Status` (`MalformedInput`, `Unsupported`, `IoError`, `NotFound`, `InvalidState`) | Mature | **Reuse unchanged** |
| **P0 domain model** | `Product/include/product/test_environment.h` | `TestEnvironment/SearchList/Unit` value structs, defaulted `==` | Mature (P0) | **Extend** (additive: `stub_decisions`; role value domain) |
| **P0 persistence** | `Product/src/test_environment_store.cpp` (+ h) | `serialize`/`deserialize`, schema framing, deterministic output | Mature (P0) | **Extend** (role/stub keys; new extras entry points) |
| **P0 lifecycle** | `Product/…/environment_session.{h,cpp}` | create/load/save/save_as/reload/clone, snapshot dirty, atomic write, `mint_id` | Mature (P0) | **Extend** (thread extras; hold transient injected facts) |
| **P0 validation** | `Product/…/test_environment_validation.{h,cpp}` | `validate(env,sink)` Tier-1 rules, `CDI-CONFIG-000x` | Mature (P0) | **Extend** (new Tier-1 rules; new Tier-2 entry point) |
| **Function identity (content)** | `Core/include/core/entity_id.h` | content-derived `EntityId` | Mature | **Not used** — content hash changes with source; P1 needs name-stable `(unit,fn)` |
| **Stub generation** | `native/Generation` (M7) | emits stub code | Mature | **Out of P1 scope** — P1 stores decisions; generation *consuming* them is P2/P3 |
| **Managed adapter pattern** | `can_do_it/*` (WinForms), `managed/EngineGatewayCheck` | ABI marshalling for the app | Mature | Reference only — the P1 Analysis Adapter is **native** (builds a native DTO) |
| **Product↔Engine adapter** | — none — | bridge Product to engine facts | **absent** (P0 kept them separate) | **New** (the Analysis Adapter, §5) |

**Survey conclusion.** Everything the *facts pipeline* needs already exists (RDL1/RDL2/`deps`/ABI) — but
all of it is engine-side. The Product-side gaps are: additive model/persistence/validation extensions, a
Product-owned facts DTO + view, and one new composition component (the adapter). Function identity and
the isolation proposal are reused, not reinvented.

---

## 2. Design → code mapping

| P1 concept (Technical Design) | Status | Justification |
|---|---|---|
| `TestEnvironment.stub_decisions` | **Needs extension** | P0 `TestEnvironment` exists; add one field. No new object. |
| `Unit.role` semantics | **Reusable (extend meaning)** | P0 field exists and round-trips; only the value domain is defined. |
| `StubDecision`, `UnitRole`, `StubState` | **New** | P0 has no function-level granularity or stub state anywhere (`Unit` = path+role only). |
| Preserve-unknown | **Needs new implementation** | P0 *ignores* unknown keys (release review); no capture/re-emit exists. |
| Role/stub serialize+parse | **Needs extension** | P0 `store` serializes model; add keys additively. |
| Tier-1 role/stub validation | **Needs extension** | P0 `validate` exists; add rules 0007–0011 (0007 upgrades V11 Info→Warning). |
| Tier-2 fact-aware validation | **New entry point** | P0 validation is fact-free by design; add `validate(env,facts,sink)`. |
| `DependencyFacts` DTO | **New (Product-owned)** | `testmodel::DependencyFacts` exists but is engine-module (unreferenceable by Product) and lacks `functions`/`reason_edges`/`proposal`. |
| `DependencyView` + builder | **New** | No view type exists; P0 has no derived-data concept. |
| `IsolationProposal` | **New (data) — computed by reuse** | The *value* is derived from RDL2 `CurrentPolicy` (reuse); the Product-side DTO carrying it is new. |
| Transient facts on the Session | **Needs extension** | P0 `EnvironmentSession` holds only model+path+snapshot; add injected transient facts/view. |
| Analysis Adapter | **New (outside Product)** | No component bridges Product↔Engine (P0 design). |

---

## 3. File impact

### 3.1 Existing files — additive, backward-compatible modifications

| File | Why | Size | Architectural risk |
|---|---|---|---|
| `Product/include/product/test_environment.h` | add `stub_decisions` field; include `stub_decision.h` | small | **Low** — additive field; defaulted `==` covers it |
| `Product/include/product/test_environment_store.h` + `src` | serialize/parse `role`+`stub_decisions`; **new extras-carrying entry points** (preserve-unknown) | medium | **Low–Med** — keep P0 `serialize/deserialize` signatures intact (P0 tests) |
| `Product/include/product/environment_session.h` + `src` | carry `preserved_extras`; hold **transient** injected facts/view; thread extras through save/load/reload/clone | medium | **Low–Med** — new members, existing ops extended |
| `Product/include/product/test_environment_validation.h` + `src` | Tier-1 rules 0007–0011; **new** `validate(env,facts,sink)` for Tier-2 | medium | **Low** — additive rules + new overload |
| `Product/Product.vcxproj` | add new headers/sources | trivial | Low |
| `NativeTests/NativeTests.vcxproj` + `src/main.cpp` | new P1 test files + `p1` dispatch tag | trivial | Low |
| `Directory.Build.props` | add adapter module include dir (if a new module) | trivial | Low |

**No P0 behaviour changes.** P0's `serialize(env)`/`deserialize(text)` remain as-is (the extras variants
are additive), so the P0 test suite stays green (release-review invariant).

### 3.2 New files

| New file | Why necessary |
|---|---|
| `Product/include/product/stub_decision.h` | the `StubDecision` type + `UnitRole`/`StubState` domains — a genuinely new concept (no P0 equivalent) |
| `Product/include/product/dependency_facts.h` | the Product-owned `DependencyFacts` DTO — `testmodel::DependencyFacts` cannot be referenced from Product (engine module) and lacks the needed fields |
| `Product/include/product/dependency_view.h` + `src` | transient `DependencyView` + pure `build(env,facts)` — no view type exists |
| **Adapter** (new native module *outside Product*, e.g. `native/ProductAdapter/…`) | the composition root that depends on TestModel(RDL1/RDL2)+Engine and Product, translating engine facts → Product DTO. Must not live in Product. |
| `NativeTests/src/test_p1_*.cpp` | P1 tests (persistence/extras, roles/stubs, validation tiers, view, adapter integration) |

New files are kept to the minimum: one type header, one DTO, one view, one adapter, plus tests.

---

## 4. Reuse analysis (per capability)

| Capability | Verdict | Basis |
|---|---|---|
| JSON serialize/parse | **Reuse unchanged** | `core::json` |
| Deterministic output | **Reuse unchanged** | ordered `Value::dump` |
| Error/result types | **Reuse unchanged** | `core::Result/Status` |
| Diagnostics (both tiers) | **Reuse unchanged** | `core::DiagnosticSink`, `Category::Configuration` |
| Dirty tracking | **Reuse unchanged** | snapshot `==` already covers new fields |
| Atomic save / id minting | **Reuse unchanged** | P0 `environment_session` internals |
| Model / store / session / validation | **Reuse with extension** | additive fields/keys/rules (§3.1) |
| Dependency facts production | **Reuse with wrapper** | RDL1 `parse_dependency_facts` + `DependencyClosureBuilder`; wrapped by the adapter |
| Isolation-first proposal | **Reuse with wrapper** | RDL2 `CurrentPolicy.plan()` → unit roles; wrapped by the adapter |
| `deps` export | **Reuse with wrapper** | adapter reuses `run_deps` logic (in-process ABI) or the TSV |
| Preserve-unknown | **New implementation** | *justified:* P0 ships ignore-not-preserve; no capture/re-emit exists; must precede new fields (rule 9) |
| `StubDecision`/`UnitRole`/`StubState` | **New implementation** | *justified:* no function-level or stub-state type in P0 |
| `DependencyFacts` DTO (Product) | **New implementation** | *justified:* engine `testmodel::DependencyFacts` unreferenceable by Product + missing fields |
| `DependencyView` + builder | **New implementation** | *justified:* no view/derived-data type exists |
| Analysis Adapter | **New implementation** | *justified:* no Product↔Engine bridge exists (P0 boundary) |

---

## 5. Product ↔ Engine boundary — adapter feasibility

**Verdict: implementable without violating architecture.** The adapter lives *outside* Product, depends
on TestModel(RDL1/RDL2)+Engine and Product, and hands Product a value. Product references nothing new.

**Existing reusable pieces the adapter composes:**
- **Export mechanism:** `run_deps` already turns the frozen call graph into `DEF/REF <tu> <function>`;
  `parse_dependency_facts` already parses it into `testmodel::DependencyFacts`. The adapter can reuse
  either the in-process ABI walk (`cdi_project_get_function`/callees) or the TSV round-trip.
- **Dependency representation:** `testmodel::DependencyFacts` (fn→unit, unit→fns) + `Closure.edges`
  (reason) supply *everything* the Product DTO needs: `functions` = invert `defining_tu`; `defining_unit`
  = `defining_tu`; `references` = `referenced`; `reason_edges` = `Closure.edges`.
- **Proposal:** `RDL2 CurrentPolicy.plan(entry)` yields unit-level real/stubbed → maps to
  UnitRole UUT/StubbedDependent for `IsolationProposal.unit_roles`.

**Why a new Product DTO is required (rule 4 — prove the equivalent can't be reused):** `testmodel::
DependencyFacts` is the closest existing type, but (a) it lives in `cdi::testmodel`, an **engine module
Product must never reference** (rules 5/6), and (b) it omits `functions`, `reason_edges`, and the
`proposal`. Product therefore defines its own `DependencyFacts`/`IsolationProposal` DTOs (plain data,
Core/std only); the adapter **translates** engine facts → Product DTO. This is translation, not
duplication of logic.

**Boundary shape (data-oriented, per the Technical Design §8):** adapter input = the environment's search
list + unit paths (read from the Product model); adapter output = the Product `DependencyFacts` value,
injected into the Session. Failure = no facts injected (view empty, Tier-2 skipped). No engine call ever
originates in Product.

---

## 6. Implementation order (small, independently compiling, testable stages)

Each stage builds green and is single-review-sized. **Preserve-unknown is first (rule 9); the adapter is
last (largest surface, depends on everything).**

- **Stage 1 — Preserve-unknown (persistence).** Add extras-carrying `serialize`/`deserialize` entry
  points (P0 signatures untouched); `EnvironmentSession` carries `preserved_extras` and threads it
  through save/load/reload/clone. **Test:** a file with unknown keys survives load→save; model round-trip
  unchanged; P0 suite green. *(Extends store + session; no new persisted field yet.)*
- **Stage 2 — Roles + StubDecision model & persistence.** New `stub_decision.h`; add
  `TestEnvironment.stub_decisions`; serialize/parse `role` value + `stub_decisions` (additive,
  schema_version stays 1). **Test:** round-trip incl. decisions; P0 files load (roles→UUT, decisions
  empty); determinism holds.
- **Stage 3 — Tier-1 validation.** Add rules 0007–0011 to `validate(env,sink)`. **Test:** each rule's
  severity/blocking; fact-free; deterministic.
- **Stage 4 — DependencyFacts DTO + DependencyView builder.** New `dependency_facts.h`,
  `dependency_view.{h,cpp}` with pure `build(env,facts)`. **Test:** synthetic facts → tree with
  reason-for-dependency + effective isolation; transient (nothing serialized).
- **Stage 5 — Tier-2 validation + effective-state resolution.** New `validate(env,facts,sink)` (rules
  0020–0022); the role+override → effective-stub-state rule. **Test:** synthetic facts; dangling decision
  → 0020; name-keyed survival across a simulated re-analysis.
- **Stage 6 — Session transient facts + proposal application.** `set_facts`/`dependency_view` on the
  Session (injected, transient, invalidated on search-list/unit change); accept-proposal → materialize
  decisions (intent). **Test:** facts injected then invalidated; accepting the proposal writes decisions.
- **Stage 7 — Analysis Adapter (outside Product).** New module: reuse `deps`/RDL1/RDL2 → build the
  Product DTO. **Test:** an integration check (adapter → real facts → DTO → view) *outside* Product; a
  dependency check that Product still references only Core.

Stages 1–6 are pure Product (Core-only) and need no engine. Stage 7 is the only engine-touching work and
is isolated to the adapter module.

---

## 7. Risks & mitigations

| Category | Risk | Mitigation |
|---|---|---|
| **Architectural** | Product acquires an engine reference (e.g. `#include "testmodel/…"`) | The DTO is Product-owned; the adapter is a separate module; keep the P0 CI/include-graph check asserting Product references == {Core}; Stage 7 is the only engine-touching code and is not in Product |
| **Migration** | Extending P0 files breaks the frozen P0 suite | Keep P0 `serialize/deserialize` signatures; extras variants additive; run the full P0 suite each stage (release-review invariant) |
| **Persistence** | Preserve-unknown non-deterministic or model-polluting | Extras live in the session (not the model); re-emit in stable sorted order after known keys; determinism + agnosticism tests (Stage 1) |
| **Persistence** | New `stub_decisions` key breaks P0 file loads | Additive + defaulted; backward-compat test loads P0 goldens (Stage 2) |
| **Adapter** | Translating engine facts drifts from `testmodel` semantics | Reuse `parse_dependency_facts`/`Closure` directly; unit-test the translation against known facts; the `deps` TSV is the stable contract |
| **Adapter** | Adapter placed where it inverts layering (Engine→Product) | Adapter is a *composition root above both*; it depends on Product, never the reverse; do not add a Product dependency to Engine/TestModel |
| **Dependency** | Function identity `(unit,fn)` ambiguous | C has no overloads; `(file,name)` is unique per TU (confirmed from `deps`/ABI); dangling handled by Tier-2 0020, intent retained |
| **Testing** | Tier-2/view tests need engine facts | Use **synthetic `DependencyFacts`** fixtures in Product tests (no engine dependency); one adapter-level integration test outside Product |
| **Testing** | Missing regression guards for format drift | Golden-corpus incl. unknown-key files + P0-shape files (Stage 1/2) |

---

## 8. Acceptance checklist (engineer-facing, ordered as coding proceeds)

**Stage 1 — preserve-unknown**
1. [ ] Add extras-carrying serialize/deserialize entry points; **P0 `serialize(env)`/`deserialize(text)` unchanged**.
2. [ ] `EnvironmentSession` carries `preserved_extras`; save/load/reload/clone thread it.
3. [ ] Test: unknown keys survive load→save (stable order); model round-trip unchanged; **full P0 suite green**.

**Stage 2 — roles + stub decisions (model + persistence)**
4. [ ] New `product/stub_decision.h` (`StubDecision`, `UnitRole`, `StubState` as validated string domains).
5. [ ] `TestEnvironment.stub_decisions` added; `==`/dirty cover it automatically.
6. [ ] Serialize/parse `role` value + `stub_decisions[]`; `schema_version` stays 1; deterministic order.
7. [ ] Test: round-trip incl. decisions; P0 files load (roles→UUT, decisions empty); byte-determinism.

**Stage 3 — Tier-1 validation**
8. [ ] Rules 0007 (unknown role→Warning), 0008 (decision→missing unit→Error), 0009 (DontStub+override→Warning), 0010 (conflicting decisions→Warning), 0011 (bad state→Warning); fact-free.
9. [ ] Test: severity/blocking per rule; deterministic.

**Stage 4 — facts DTO + view**
10. [ ] New `product/dependency_facts.h` (Product DTO: defining_unit, references, functions, reason_edges, proposal).
11. [ ] New `product/dependency_view.{h,cpp}` pure `build(env,facts)`; view is transient, never serialized.
12. [ ] Test (synthetic facts): tree + reason-for-dependency + effective isolation; assert no view/facts key in any saved file.

**Stage 5 — Tier-2 validation + effective state**
13. [ ] New `validate(env,facts,sink)` rules 0020–0022; effective-stub-state resolution (override else role).
14. [ ] Test: dangling decision→0020 (intent retained); name-keyed survival across simulated re-analysis.

**Stage 6 — session facts + proposal**
15. [ ] Session `set_facts`/`dependency_view` (transient; invalidated on search-list/unit change).
16. [ ] Accept-proposal materializes decisions (intent); nothing derived persisted.
17. [ ] Test: injection/invalidations; accepting proposal writes decisions.

**Stage 7 — adapter (outside Product)**
18. [ ] New adapter module (depends on TestModel/Engine + Product); reuse `deps`/RDL1/RDL2 → build Product DTO.
19. [ ] Integration test (adapter→DTO→view) outside Product.
20. [ ] **Verify Product references == {Core}**; no engine include in Product; full native suite green.

**Global (P1 done — Technical Design §11):** model carries decisions; preserve-unknown before new fields;
roles/decisions persist & round-trip; P0 files load; Product→Core only; no facts persisted; view pure &
transient; decisions name-keyed & survive re-analysis; Tier-1 mandatory/fact-free, Tier-2 opt-in;
proposal advisory; full suite green.

---

**This is the final planning artifact.** Implementation may begin at Stage 1 immediately, gated
stage-by-stage exactly as P0 was, with the full test suite as the standing regression gate.
