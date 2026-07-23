# P1 — Technical Design (Implementation Blueprint)

**Status: FROZEN once accepted. Technical design, not code.** Translates the frozen *P1 Functional
Specification* into an implementation blueprint. It does not contradict the Canonical Architecture,
Product Object Model, Engine Responsibilities, Product Workflow, Future Roadmap, the P0 design/release
review, or the P1 Functional Specification.

**Reading of "P0 is frozen."** P0's *architecture, public behaviour, persisted-file compatibility, and
test suite* are preserved. P1 extends the Product module **additively and backward-compatibly** — new
fields default cleanly, existing P0 files load unchanged, P0 tests stay green, and `Product → Core
only` holds. This is the sanctioned evolution the P1 Functional Spec froze ("additions to the model,
persistence, lifecycle, validation"), not a modification of P0's architecture. Every P0 file touched is
listed as an **additive extension**; genuinely new concepts are **new files**.

**File-change map (authoritative for this design).**

| P0 file (additively extended) | What is added |
|---|---|
| `Product/include/product/test_environment.h` | `stub_decisions` field; `UnitRole`/`StubState` value domains |
| `Product/src/test_environment_store.cpp` (+ header) | serialize/parse of `role` value + `stub_decisions`; **new extras-carrying entry points** for preserve-unknown |
| `Product/include/product/environment_session.h` (+ src) | carry `preserved_extras`; hold **transient** injected facts/view; clone/save/load thread extras |
| `Product/src/test_environment_validation.cpp` (+ header) | Tier-1 role/stub rules; **new** Tier-2 fact-aware `validate` entry point |

| New file (new concept) | Purpose |
|---|---|
| `Product/include/product/stub_decision.h` | `StubDecision` type + `UnitRole`/`StubState` domains |
| `Product/include/product/dependency_facts.h` | `DependencyFacts` DTO (derived, Product-owned, plain data) |
| `Product/include/product/dependency_view.h` (+ src) | transient `DependencyView` + pure builder |
| *(outside Product)* Analysis Adapter | orchestration that fetches engine facts → builds the DTO |

The Analysis Adapter is **not part of Product**; it is the composition-root layer that may depend on
both Engine and Product. This is how facts reach Product without a `Product → Engine` edge (rule 3).

---

## 1. Object Model Evolution

| Object | Status | Change |
|---|---|---|
| `SearchList` | **Unchanged** | — |
| `Unit` | **Extended (semantics only)** | `role` string now carries a defined `UnitRole` value; **no new field** |
| `TestEnvironment` | **Extended** | adds `stub_decisions` (function-level overrides) |
| `StubDecision` | **New** | `{ unit_path, function, state }` |
| `UnitRole`, `StubState` | **New** (value domains over strings) | defined valid sets |
| `DependencyFacts`, `DependencyView`, `IsolationProposal` | **New, derived, NOT model** | never persisted (§5, §8) |

**Fields added (conceptual shape; strings preserve forward-compatibility exactly as P0's `role` does):**

```
TestEnvironment            (extended)
  id, name, description, search_list, units        [P0, unchanged]
  stub_decisions : [ StubDecision ]                [NEW - default empty]

Unit                       (unchanged shape)
  path                                             [P0]
  role : string   in {"UUT","StubbedDependent","DontStub"}, default "UUT"   [P0 field, P1 domain]

StubDecision               (NEW)
  unit_path : string       (identifies the owning unit)
  function  : string       (the function name within that unit)
  state     : string   in {"real","stubbed"}
```

**Why P0 cannot already represent these:**
- `stub_decisions` / `StubDecision` — **[NEW]** P0's `Unit` holds only `path`+`role`; there is *no
  function-level granularity and no stub state* anywhere in the P0 model.
- `UnitRole` semantics — **[EXTENSION]** P0 stored `role` as an opaque, un-acted string fixed to
  `"UUT"` (P0 Design Spec §1.5); P1 supplies the meaning the reserved field was placed for.
- `StubState`/`role` as **strings, not enums** — chosen to match P0's forward-compat decision: an
  unknown future value round-trips and is flagged by validation, never dropped by the model.
- Value equality extends automatically: `TestEnvironment::operator==` is `= default`, so adding
  `stub_decisions` makes it participate in equality and in dirty tracking with **no new mechanism**
  (reuses P0, rule 7).

Derived types (`DependencyFacts`, `DependencyView`, `IsolationProposal`) are **not** model fields;
they are transient view inputs/outputs and are covered in §5/§8. Persisting them would violate rule 6.

---

## 2. Persistence Evolution

### 2.1 New persisted content (additive)

```
{
  "object_kind": "cdi.test_environment",   [P0]
  "schema_version": 1,                      [P0 - UNCHANGED, additive evolution]
  "id": ..., "name": ..., "description": ...,        [P0]
  "search_list": { ... },                            [P0]
  "units": [ { "path": ..., "role": "UUT" } ],       [P0 - role now a defined value]
  "stub_decisions": [                                 [NEW - default [] ]
    { "unit_path": ..., "function": ..., "state": "stubbed" }
  ]
  // ...any unknown keys preserved verbatim (2.3)...
}
```

- **New keys:** `stub_decisions[]` (and its element fields). `units[].role` gains a defined value set
  (shape unchanged).
- **Serializer:** writes `stub_decisions` after `units`, in fixed key order, elements in model order —
  preserving P0's deterministic-output guarantee.

### 2.2 Versioning & compatibility

- **`schema_version` stays `1`.** Adding `stub_decisions` is additive (old readers/files default it);
  per the P1 Functional Spec §4.3 and P0's additive-evolution rule, a bump is required only for a
  *non-additive* change. The `migrate()` dispatch hook (P0) remains a no-op, reserved for any future
  non-additive step.
- **Backward compatibility:** a P0 file (no `stub_decisions`, `role` all `"UUT"`) loads as a valid P1
  environment — `stub_decisions` defaults empty, roles default `UUT`. No rewrite on load.
- **Forward compatibility:** from P1 onward, unknown keys are *preserved* (2.3), so a P1 tool that
  loads and re-saves a P2 file does not drop P2 fields.

### 2.3 Preserve-unknown — implemented BEFORE `stub_decisions` is introduced

This is P1's **first** persistence task and a hard precondition (P0 Functional Spec §4.1; P0 release
review). It must not pollute the domain model (P0's model-agnostic rule).

**Mechanism (model stays agnostic; extras live in the persistence/lifecycle layer):**
1. Add **new store entry points** that carry an opaque *extras* value alongside the model — conceptually
   an ordered `preserved_extras : json::Value(object)` holding every top-level key the deserializer did
   **not** consume. (The P0 signatures `serialize(env)` / `deserialize(text)` remain **unchanged** so
   P0 tests keep passing; the new entry points are additive.)
2. On **deserialize-with-extras**: after reading all known keys, every remaining member of the parsed
   object is copied verbatim into `preserved_extras`.
3. On **serialize-with-extras**: emit the known keys (fixed order) then merge `preserved_extras`
   members in a **stable order** (e.g. sorted by key) so output stays deterministic.
4. The **`EnvironmentSession` carries `preserved_extras`** (a new member) and threads it through
   load/save/reload/clone. The domain model never sees it.

**Result:** the *file* round-trip (load→save) preserves unknown keys; the *model* round-trip
(`deserialize(serialize(model)) == model`) is unaffected (extras are not model state). Determinism
holds. `stub_decisions` is added **after** this mechanism exists, so it is protected against future
unknowns from day one.

**Ordering constraint:** implement 2.3 first, then 2.1. Never ship a new persisted field before
preserve-unknown.

---

## 3. Lifecycle Evolution

Behaviour only. All P0 operations are reused; the additions are threading extras and holding transient
facts. The `EnvironmentSession` remains the single lifecycle owner.

- **Dirty tracking — unchanged mechanism.** Snapshot comparison already compares the whole model by
  value; because `stub_decisions` and `role` are model fields, edits to them flip `state()` to Dirty
  and reverts return to Clean with **no new machinery**. (Extras do not participate in dirty state —
  they are opaque passthrough, not user-edited intent.)
- **save / save_as / reload — extended to thread extras.** Save writes model + `preserved_extras`
  (atomically, as P0). Reload re-reads both, all-or-nothing. No new failure modes.
- **clone — extended.** Deep-copies the model (including `stub_decisions`), mints a new id (P0), and
  **carries `preserved_extras`** (the clone is a faithful copy of the definition, including
  not-yet-understood future keys). The clone is NEW/unsaved (P0 semantics).
- **Defaults on load / create.** A P0 file or a new environment loads with roles `= UUT` and
  `stub_decisions` empty — a valid, usable pre-analysis state (identical to P0 behaviour). The
  isolation-first proposal is **advisory** and applied only through the Dependency-View accept flow
  (§6.4); nothing is persisted until the user accepts.
- **New operation — Analyze / Refresh (facts injection).** The `EnvironmentSession` gains the ability
  to **hold transient `DependencyFacts` injected from outside** (a `set_facts(DependencyFacts)`-style
  capability) and to expose the derived `DependencyView`. **The Session never fetches facts itself** —
  the Analysis Adapter (§8) performs the engine request and injects the result. Injected facts and the
  view are **transient**: never serialized, discarded on close, and invalidated when the search
  list/units change (so a stale view is never shown as current). This is how the "Analyze lifecycle
  verb" (Functional Spec §5.1) is realized without a `Product → Engine` call.

---

## 4. Validation Evolution

Two tiers, both reusing the P0 validation surface (`core::DiagnosticSink`, `Category::Configuration`,
Error blocks / Warning-Info advise). Tier 1 is the P0 `validate(env, sink)` **extended additively**;
Tier 2 is a **new** entry point `validate(env, facts, sink)` that runs only when facts are present.

### Tier 1 — structural, engine-independent, MANDATORY (no filesystem, no facts)

| Code | Rule | Severity | Status |
|---|---|---|---|
| CDI-CONFIG-0001 | missing name | Error | P0 |
| CDI-CONFIG-0002 | missing id | Error | P0 |
| CDI-CONFIG-0003 | empty environment (no units) | Warning | P0 |
| CDI-CONFIG-0004 | empty unit path | Error | P0 |
| CDI-CONFIG-0005 | duplicate unit path | Error | P0 |
| CDI-CONFIG-0006 | malformed define | Warning | P0 |
| CDI-CONFIG-0007 | role value not in {UUT,StubbedDependent,DontStub} | **Warning** | **EXT of P0 V11** (was Info) |
| CDI-CONFIG-0008 | stub decision references a `unit_path` not in the environment | **Error** | **NEW** |
| CDI-CONFIG-0009 | stub decision on a unit whose role is `DontStub` (contradiction) | **Warning** | **NEW** |
| CDI-CONFIG-0010 | duplicate / conflicting stub decisions for the same (unit,function) | **Warning** | **NEW** |
| CDI-CONFIG-0011 | `state` value not in {real,stubbed} | **Warning** | **NEW** |

### Tier 2 — analysis-backed, OPTIONAL (runs only when `DependencyFacts` supplied)

| Code | Rule | Severity | Status |
|---|---|---|---|
| CDI-CONFIG-0020 | stub decision names a function analysis does not find in that unit (dangling) | **Warning** | **NEW** |
| CDI-CONFIG-0021 | a unit with role UUT that analysis shows defines no functions | **Warning** | **NEW** |
| CDI-CONFIG-0022 | a referenced dependency with no defining unit and no decision (will be prototype-stubbed) | **Info** | **NEW** |

Tier 1 preserves P0's fact-free/filesystem-free property (rule: engine-independent). Tier 2 never runs
in the base path; a caller opts in by passing facts. Both are deterministic (`DiagnosticSink::sorted()`
/ `content_hash()`), as verified for P0.

---

## 5. Dependency View (transient, derived)

- **Inputs:** the `TestEnvironment` (intent) **+** a `DependencyFacts` value (derived data, §8).
- **Outputs:** a transient `DependencyView` tree — units → their functions; cross-unit call edges;
  a "prototype-only" group for referenced symbols no unit defines; per node the **effective isolation**
  (role + any function override) and a **reason-for-dependency** (the call edge that pulled it in, from
  the RDL1 closure carried in the facts).
- **Ownership:** Product owns the `DependencyView` type and the **pure builder** `build(env, facts) →
  DependencyView`. The Analysis Adapter owns *fetching* the facts.
- **Lifetime:** transient. Built on Analyze/Refresh, held by the Session as non-persisted state,
  discarded on close, invalidated on search-list/unit change. **Never serialized.**
- **Refresh strategy:** the Adapter re-fetches facts (on explicit user request, or when the source /
  search list changes) and Product rebuilds the view. It is **not** rebuilt per keystroke; editing a
  stub decision updates the *effective isolation* projection over the existing facts without a new
  engine call.
- **Why it is NOT persisted:** it is a function of *derived facts* (which change with source) and the
  intent model. Persisting it would make regenerable facts a source of truth — a direct violation of
  rules 4 and 6. Only the *decisions* the user makes in the view (intent) are persisted (§6).

---

## 6. Stub Decisions

- **Ownership:** the `TestEnvironment` (persisted intent). Unit-level isolation is the `role`;
  function-level overrides are `stub_decisions`.
- **Identity:** `(unit_path, function)` — a **stable string identity**, not a derived index. This is
  the same identity principle M10 uses to bind test cases to functions by name so they survive
  regeneration (reuse of an established P0/engine pattern).
- **Persistence:** the additive `stub_decisions[]` key (§2). Round-trips like any model field.
- **Defaults (effective state resolution):** the effective stub state of a function is:
  1. an explicit `StubDecision` for `(unit,function)` if present; else
  2. the owning unit's `role` (UUT → real, StubbedDependent → stubbed, DontStub → real-but-untested).
  Absent decisions store nothing — the default is *computed*, never materialized, keeping persistence
  minimal (intent only).
- **Interaction with the Dependency View:** the view displays effective state; a user edit in the view
  creates, updates, or removes a `StubDecision` (an override). Removing an override reverts the function
  to its unit-role default (the decision disappears from persistence).
- **Surviving re-analysis:** because decisions are **name-keyed**, they persist across re-analysis
  unchanged. If a re-analysis no longer finds the function, the decision is **retained** (intent is not
  silently discarded) and Tier-2 rule CDI-CONFIG-0020 flags it as dangling (Warning) for the user to
  resolve. This is the deliberate "preserve intent, warn on drift" stance.

---

## 7. Unit Roles

- **Allowed roles:** `UUT`, `StubbedDependent`, `DontStub`.
- **Semantics:** UUT = compiled real and under test; StubbedDependent = present but its functions are
  stubbed by default (overridable per-function via §6); DontStub = linked real, neither tested nor
  stubbed (the P0 `ENVIRO.DONT_STUB` analogue from the VectorCAST research).
- **Persistence:** the **existing** `units[].role` string. No schema-shape change.
- **Validation:** Tier-1 CDI-CONFIG-0007 (unknown value → Warning); interacts with 0009 (DontStub +
  overrides).
- **Defaults:** `UUT` (P0's default, unchanged).
- **Why the P0 reserved field is sufficient:** it is already a *persisted, round-tripping,
  forward-compatible* string that P0 defaults to `"UUT"` and preserves for unknown values. P1 adds only
  a *defined value domain and behaviour* — no field, no schema shape, no migration. A P0 file (all
  `"UUT"`) is already a valid P1 file.

---

## 8. Product ↔ Engine Boundary (interface only; data-oriented)

**Principle:** the boundary is **data**, not an in-Product engine call. Product defines the *shape* of
the facts it consumes; an out-of-Product **Analysis Adapter** produces that data from the engine and
hands it in. `Product → Core only` is preserved because Product includes no engine header and calls no
engine function.

**Request (adapter → engine; conceptual, engine internals NOT designed here).** Input data derived from
the Product model: the environment's `search_list` (source dirs, include dirs, defines) and its `units`
(paths). The adapter uses the engine's *existing* facilities (the `deps` DEF/REF export, RDL1
`DependencyClosureBuilder`, RDL2 `LinkagePolicy` as the isolation-first proposer) — reuse, rule 7.

**Response (adapter → Product) — the `DependencyFacts` DTO (Product-owned plain data, Core/std only):**

```
DependencyFacts                     (derived; NEVER persisted)
  defining_unit : map<symbol, unit_path>          (who defines each symbol - from DEF)
  references    : map<unit_path, set<symbol>>      (what each unit calls externally - from REF)
  functions     : map<unit_path, list<function>>   (functions each unit defines)
  reason_edges  : list< (from_unit, symbol, to_unit) >   (RDL1 closure - reason-for-dependency)
  proposal      : IsolationProposal (optional)     (RDL2 isolation-first default, advisory)

IsolationProposal                   (derived; advisory; NEVER persisted)
  unit_roles      : map<unit_path, role>
  function_states : map<(unit_path,function), state>
```

**Ownership.** The Adapter owns *obtaining* facts and constructing the DTO. Product owns the DTO *type*
and its *consumption* (`build_dependency_view`, Tier-2 `validate`, applying an accepted proposal to
produce persisted decisions). The Adapter depends on Product (for the DTO type) and on Engine; Product
depends on neither.

**Failure modes (all data-shaped, no exceptions across the boundary):**
- *Analysis unavailable / failed* → the Adapter injects **no facts**. Product behaves as pre-analysis:
  the Dependency View is empty, Tier-2 validation is skipped, effective isolation falls back to
  role-based only. No error is fatal to the environment.
- *Partial facts* → the view shows what is present; missing reason edges degrade to "no reason shown."
- *Stale facts* (source changed since fetch) → invalidated on search-list/unit change; the user
  refreshes. The design never treats stale facts as current.

**Interface form.** Preferred: **plain pass-in data** (the DTO), which keeps the boundary purely
data-oriented per the rule. If a callback interface is ever used instead, it must be *defined in Product
over Product-owned DTOs* and *implemented in the Adapter* (dependency inversion) so the compile-time
edge still points Adapter → Product, never Product → Engine.

---

## 9. Migration Strategy (P0 environment → valid P1 environment)

- **No version upgrade needed.** `schema_version` stays `1`; the change is additive. `migrate()` remains
  a no-op hook.
- **Missing fields → defaults.** `stub_decisions` absent → empty. `units[].role` absent or `"UUT"` →
  `UUT`. `description`/`search_list` absent → empty (P0 behaviour). No rewrite occurs on load.
- **First P1 save.** Writes `stub_decisions` (possibly `[]`) plus any `preserved_extras`. A P0 file thus
  gains the key on its next save — additively, losslessly.
- **Preserve-unknown.** Implemented first (§2.3); from P1 on, unknown keys survive load→save.
- **Value drift.** A hand-authored file with an out-of-domain `role`/`state` loads (value preserved) and
  is flagged by validation (0007/0011 Warning) rather than dropped — no silent data loss.
- **Known limitation (documented, not fixable retroactively):** a *shipped P0 tool* (frozen, without
  preserve-unknown) that loads and re-saves a **P1** file will drop `stub_decisions`. P0 and P1 are the
  same tool upgraded, so the exposure is concurrent P0/P1 use on shared files — a known, accepted window
  (see §10). It cannot be repaired in P0 (frozen); P1 shipping preserve-unknown protects P1→P2+.

---

## 10. Risks & Mitigations

| Category | Risk | Mitigation |
|---|---|---|
| **Architectural** | Product acquires a direct Engine dependency (via a convenience call) | Facts enter only as the `DependencyFacts` DTO built by the Adapter; CI/include-graph check asserts Product's references == {Core} and no engine header is included (as enforced through P0) |
| **Architectural** | Derived facts leak into the persisted file | Facts DTO is a separate type from the model; serialize touches only model + `preserved_extras`; a test asserts a saved file contains no facts keys (defining_unit/references/functions/reason_edges) |
| **Persistence** | P0 (frozen, no preserve-unknown) drops P1 fields on re-save | Documented limitation (§9); ship preserve-unknown in P1 to protect P1→P2+; advise upgrading, discourage concurrent P0/P1 on shared files |
| **Persistence** | Preserve-unknown breaks determinism | Extras re-emitted in a stable (sorted) order after known keys; determinism test over files carrying unknown keys |
| **Migration** | Role/state value drift silently mis-handled | Validation Warnings (0007/0011), value preserved not dropped; backward-compat test loads P0 goldens unchanged |
| **Performance** | Analysis is slow on large projects; view build over many units/functions | Facts fetched on demand/refresh (not per-keystroke); view is O(facts) and cached until source/search-list changes; editing a decision reprojects effective state without re-fetching |
| **Performance** | Dirty snapshot comparison now includes `stub_decisions` | O(n) value compare over a small collection; negligible at expected sizes; unchanged mechanism |
| **Testing** | Stub-decision identity survival across re-analysis is untested | Tests: rename/remove a function → decision retained + 0020 dangling Warning; name-keyed identity |
| **Testing** | Tier-2 needs engine facts | Test with **synthetic `DependencyFacts`** fixtures (no engine dependency in tests), plus one adapter-level integration check outside Product |
| **Testing** | Preserve-unknown / backward-compat regressions | Golden-corpus incl. files with unknown keys and P0-shape files; assert load→save preserves unknowns and P0 files load byte-compatibly for known content |

---

## 11. Acceptance Criteria (objective)

P1 is complete when **all** hold:

1. **Model:** `TestEnvironment` carries `stub_decisions`; `StubDecision` and the `UnitRole`/`StubState`
   domains exist; equality/dirty tracking include the new fields with no new mechanism.
2. **Preserve-unknown:** implemented **before** `stub_decisions`; a file with unknown keys survives
   load→save byte-for-byte in its unknown region; the domain model does not carry the extras.
3. **Persistence:** `units[].role` and `stub_decisions[]` serialize/deserialize; output remains
   deterministic (stable key order + stable extras order); `schema_version` stays `1`.
4. **Backward compatibility:** every P0 file loads as a valid P1 environment (roles → UUT, decisions →
   empty) with no rewrite; **all P0 tests remain green**.
5. **Boundary:** `Product → Core only` verified (no engine reference in Product); the Analysis Adapter is
   the sole component depending on both Engine and Product.
6. **No facts persisted:** a saved environment file provably contains no dependency facts (asserted by
   test).
7. **Dependency View:** a pure `build(env, facts) → DependencyView` produces the unit/function tree with
   reason-for-dependency and effective isolation; the view is transient and never serialized.
8. **Stub decisions:** editable per-unit (role) and per-function (override); name-keyed identity
   survives re-analysis; removing an override reverts to the unit-role default.
9. **Roles:** the three roles have defined semantics, default UUT, and are validated.
10. **Validation:** Tier 1 (structural, fact-free) is mandatory and includes rules 0007–0011; Tier 2
    (fact-aware, rules 0020–0022) runs only when facts are supplied; both deterministic.
11. **Defaults:** the isolation-first proposal is advisory (derived), applied only on user acceptance;
    nothing derived is persisted.
12. **Regression:** the full native test suite is green, including new P1 tests and the unchanged P0
    suite.

An engineer can determine P1 completeness by checking these twelve criteria; each is objectively
verifiable.

---

**Acceptance freezes this blueprint.** P1 implementation references it without further technical
redesign; a change to P1's technical approach is a change to this document, made deliberately. It
generates no implementation tasks and no code — those follow, gated, after this design is accepted.
