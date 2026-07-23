# P1 — Editable Isolation: Functional Specification

**Status: FROZEN once accepted. Functional specification, not implementation.** Defines the
user-visible functionality and the additions to the product object model, persistence, lifecycle, and
validation. It does not design classes, APIs, file layouts, or algorithms. It builds on the released,
frozen P0 and does not modify P0's architecture.

**Authority.** Scope is fixed by `../architecture/Future Roadmap.md` **P1** ("Editable Isolation: Unit
Roles + Stub Decisions, with the Dependency View"). Anything the roadmap assigns to a later phase is
out of scope here (§1.2), regardless of whether it appeared in the prompt's capability list.

**Convention.** Every addition is tagged **[NEW]** (a concept P0 does not have) or **[EXTENSION]** (a
concept P0 has, given more meaning), and every one states **why P0 cannot already represent it**.

---

## 1. Scope

### 1.1 In scope (P1, per the roadmap)

- **Unit roles** — give the three roles UUT / StubbedDependent / DontStub real meaning.
- **Stub decisions** — persisted, user-editable isolation choices, at unit level and at function level
  (Stub-By-Function, SBF), seeded by an isolation-first default proposal.
- **Dependency View** — a user surface that displays the environment's dependencies (with a
  reason-for-dependency) and is the place where stub decisions are edited.
- **Consumption of dependency facts** ("search resolution" results) — the derived dependency
  information the view displays. P1 *consumes* facts the engine already produces; it does not add
  resolution logic.

### 1.2 Explicitly OUT of scope (deferred, with the phase that owns each)

| Capability | Owner | Why not P1 |
|---|---|---|
| **Compiler configuration** (per-environment toolchain) | **P2** | The roadmap places CompilerConfiguration in P2. P1's dependency facts are produced by the engine's *existing* analysis configuration; the environment does not yet own build config. |
| Coverage configuration | P2 | Roadmap P2. |
| Execution / results / rebuild-and-run | P3 | Roadmap P3. P1 makes decisions *persist and be ready to drive* generation; it does not itself build or run. |
| User / custom stub code | P4 | Roadmap P4. P1 stub state is Real-vs-Stubbed intent; hand-written stub bodies are later. |
| Multi-environment Project | P5 | Roadmap P5. |
| Programmatic model API (DataAPI) | P6 | Roadmap P6. |

**The prompt listed "compiler configuration" — it is deliberately excluded here** because the frozen
roadmap assigns it to P2, and the instruction admits a capability "only if already defined in the
roadmap" as P1. Including it would contradict the frozen roadmap.

### 1.3 The one hard architectural guardrail P1 inherits

P0 froze **Product → Core only**, and the rule *nothing derived/generated becomes a source of truth*.
P1 must honour both:

- **Stub decisions and roles are user INTENT** → persisted in the environment (this section's model
  additions).
- **Dependency facts (the dependency graph, resolvability, functions) are DERIVED** → **never
  persisted in the environment**, displayed transiently by the view. They are produced by the engine
  and enter the product layer as data; **how** they enter is implementation (deferred), but the
  functional rule is fixed: facts are read, never stored as definition.

This is the seam P0 defined but left inactive (P0 Design Spec §3). P1 activates it *without changing
P0's boundary*: the environment gains intent fields; it does not gain a dependency on the engine, and
it does not persist engine facts.

---

## 2. User-visible functionality

A P1 user, working on an existing (or newly created) environment, can now:

1. **See each unit's role.** Every unit is shown as one of: **Unit Under Test** (real, tested),
   **Stubbed Dependent** (its functions replaced by stubs), or **Don't-Stub** (linked but neither
   tested nor stubbed).
2. **Open the Dependency View.** A tree of the environment's units and, beneath them, their functions,
   plus a grouping for prototype-only dependencies ("stubbed subprograms" that no unit defines). Each
   dependency node can show **why it is here** — the call edge that pulled it in.
3. **Accept the proposed default isolation.** On first analysis the system proposes an
   **isolation-first** default (the CUT's own unit real, its dependents stubbed), so a user who edits
   nothing gets a sensible, isolated environment — matching P0's and the roadmap's stated default.
4. **Override the isolation, at two granularities:**
   - **Per unit** — change a unit's role (e.g. promote a stubbed dependent to real, or mark a unit
     don't-stub).
   - **Per function (SBF)** — within a unit, stub or un-stub an individual function, leaving the rest
     of the unit as its role dictates. This includes stubbing a function *inside a UUT* that another
     UUT function calls.
5. **See decisions persist.** Role and stub-decision edits are saved with the environment (reusing P0
   save/load) and survive reopen; they are the durable truth that a later phase's generation will
   consume.
6. **See dirtiness react to decision edits.** Changing a role or a stub decision marks the environment
   dirty (reusing P0's existing dirty tracking); reverting returns it to clean.
7. **See validation of decisions.** Inconsistent or dangling stub decisions surface as diagnostics
   (reusing P0's validation surface), blocking or advisory per severity.

**What the user still cannot do in P1** (so expectations are set): build, run, see coverage, choose a
compiler, or write custom stub bodies. P1 makes the isolation *decidable and persistent*; turning those
decisions into a built, run harness is P2/P3.

---

## 3. Product object model additions

### 3.1 `UnitRole` — the meaning of the reserved field  **[EXTENSION]**

P0's `Unit` already carries `role`, a string **reserved** and fixed to `"UUT"`, which P0 never
interprets. P1 gives it a defined domain: **UUT**, **StubbedDependent**, **DontStub**.

- **Why P0 cannot already represent this:** P0 deliberately stored the role as an opaque, un-acted-upon
  string (P0 Design Spec §1.5). It has no notion of a stubbed or don't-stub role and no behaviour keyed
  on the value. P1 supplies the semantics the reserved field was placed for. This is an *extension of a
  field P0 built for exactly this*, not a new concept.

### 3.2 `StubDecision` (function-level, SBF)  **[NEW]**

A per-function isolation override: for a named function within a unit, whether it is **Real** or
**Stubbed**, independent of the unit's role. This expresses SBF and UUT-internal stubbing.

- **Why P0 cannot already represent this:** P0's `Unit` has only `path` + `role` — **no function-level
  granularity and no stub state whatsoever**. There is nowhere in the P0 model to say "function `foo`
  in this unit is stubbed while the rest is real." This is a genuinely new concept.

### 3.3 `Function` as a decision target  **[NEW, derived]**

The set of functions a unit defines — needed so a stub decision can name a target and so the view can
list them.

- **Why P0 cannot already represent this:** P0's model has no function concept at all. **Crucially, the
  function *list* is DERIVED** (produced by engine analysis of the unit), so it is **not persisted** in
  the environment; only a *decision that references a function by identity* is persisted. This keeps the
  "nothing derived becomes truth" rule intact.

### 3.4 `DependencyFacts` / dependency tree  **[NEW, derived, NOT part of the persisted model]**

The transient structure the Dependency View displays: units, their functions, cross-unit call edges,
which referenced symbols are resolvable vs prototype-only, and the reason-for-dependency per node.

- **Why P0 cannot already represent this:** P0's model is *pure user intent* with no derived data and
  no active engine seam. Dependency facts are engine-derived and change as source changes; representing
  them in the persisted model would violate P0's persistence boundary. **They are explicitly not a
  model addition** — they are a *view input*, listed here only to fix that they are derived and
  transient.

### 3.5 The isolation-first default proposal  **[NEW, derived]**

A computed proposal (from the existing RDL2 linkage policy, isolation-first) used to seed roles/stub
decisions when none exist yet.

- **Why P0 cannot already represent this:** P0 has no policy consumption and no notion of a default
  isolation. The proposal is derived (a recommendation), not stored; once the user has decisions, the
  stored decisions are the truth and the proposal is only a starting point.

---

## 4. Persistence additions

All additions are **additive** to the P0 schema. P0 environments must continue to load unchanged.

### 4.1 Prerequisite: unknown-field preservation  **[EXTENSION — completes a P0-deferred item]**

Before P1 writes any new persisted field, persistence must **preserve unknown fields** across
load→save (P0 shipped with *ignore*, not preserve — see the P0 release review). Without this, a P0-era
tool that loads and re-saves a P1 file would silently drop P1's fields.

- **Why P0 cannot already represent this:** P0 could not implement full preservation without either
  polluting the model or widening its API (documented at P0 Stage 3). It is the first persistence task
  of P1 and a hard precondition for everything in §4.2–§4.3.

### 4.2 `units[].role` carries a meaningful value  **[EXTENSION]**

The already-persisted, already-round-tripping `role` now holds one of the defined `UnitRole` values.

- **Why P0 cannot already represent this:** P0 round-trips the string but assigns it no meaning and
  defaults it to `"UUT"`. No schema shape changes — only the *set of valid values* is now defined. P0
  environments (all `"UUT"`) remain valid.

### 4.3 Stub decisions become a persisted definition element  **[NEW]**

A new, additive persisted element records the function-level stub decisions (§3.2). Unit-level
isolation is already captured by `role`; this covers the SBF overrides.

- **Why P0 cannot already represent this:** the P0 schema has **no key** for stub state and no
  function-level structure. It is an additive schema element; a P0 file lacking it loads with the
  isolation-first default applied (§5.2).
- **Schema version:** because the addition is additive and old files default cleanly, it follows P0's
  additive-evolution rule (preserve-unknown carries it; a version bump is required only if a
  *non-additive* change is ever made). Dependency facts are **not** added to the schema.

### 4.4 What is NOT added to persistence

Dependency facts, the function list, resolvability, reason-for-dependency, and the default proposal are
**derived** and are **not** written to the environment file. Persisting them would make regenerable
facts a source of truth (a P0 boundary violation).

---

## 5. Lifecycle additions

### 5.1 Analyze / Refresh dependency facts  **[NEW]**

A new, read-only lifecycle action that produces the transient dependency facts for the current
environment (from its search list + units) and makes them available to the Dependency View. It mutates
no persisted state and writes no files.

- **Why P0 cannot already represent this:** P0's lifecycle never invokes the engine — the Product→Engine
  seam was designed but left inactive (P0 kept Product → Core only). P1 activates that seam for a
  read-only facts request. It is a new lifecycle verb distinct from create/load/save/reload; it neither
  loads nor saves and does not change dirtiness.

### 5.2 Default-seeding on load / first analysis  **[NEW behaviour]**

When an environment has no stored stub decisions (a P0 file, or a freshly created one), the system
seeds the isolation-first default from the proposal (§3.5) so the environment is immediately usable.

- **Why P0 cannot already represent this:** P0 has no decisions to seed and no proposal. Seeding is a
  new lifecycle behaviour; whether the seeded decisions are materialized on first edit or held
  transiently until the user acts is an implementation choice (deferred), but functionally the user
  always sees a sensible default.

### 5.3 Decision edits participate in existing dirty tracking  **[EXTENSION]**

Editing a role or a stub decision marks the environment dirty; reverting returns it to clean.

- **Why P0 cannot already represent this:** it *already can* — P0's snapshot-comparison dirty tracking
  compares the whole model by value. Once roles/stub decisions are model fields (§3), edits to them are
  detected with **no new mechanism**. This is a pure extension; it is called out to confirm P1 needs no
  new dirty-tracking machinery.

### 5.4 Save/load/reload/clone are reused unchanged  **[EXTENSION]**

The P0 lifecycle operations carry the new fields automatically (they serialize/deserialize the whole
model and copy it by value). Clone continues to mint a new id and copy decisions; reload restores
persisted decisions.

- **Why P0 cannot already represent this:** it already does — these operations are model-agnostic. No
  new lifecycle operation is required for persistence of the additions.

---

## 6. Validation additions

P1 adds rules over the new intent. Existing P0 rules are unchanged. All reuse the P0 validation surface
(Core diagnostics; Error blocks, Warning/Info advise).

### 6.1 Role-value validation  **[EXTENSION of P0 V11]**

In P0, a non-`"UUT"` role was preserved as an **Info** (P0 didn't know the role set). In P1 the role set
is defined, so a role value outside {UUT, StubbedDependent, DontStub} becomes a **Warning** (unknown
role) rather than a benign Info.

- **Why P0 cannot already represent this:** P0 had no defined role set, so it could not distinguish a
  valid role from an unknown one. This tightens an existing rule now that the domain exists.

### 6.2 Stub-decision structural consistency  **[NEW]** (fact-free)

- A stub decision that references a unit **not present** in the environment → **Error**.
- A function-level stub decision on a unit whose role is **DontStub** (which by definition is not
  stubbed) → **Warning** (contradictory intent).
- Duplicate/conflicting stub decisions for the same function → **Warning** (last-writer ambiguity).

- **Why P0 cannot already represent this:** P0 has no stub decisions to check. These rules validate the
  new intent structurally and require **no engine facts** (they compare decisions against the units
  already in the model), so they preserve P0 validation's filesystem-/fact-free property.

### 6.3 Fact-aware decision validation  **[NEW, optional tier]**

When dependency facts are available (after Analyze, §5.1), additional rules may run: a stub decision
that references a **function the analysis does not find** in the named unit → **Warning**; a unit marked
UUT that analysis shows **defines nothing** → **Warning**.

- **Why P0 cannot already represent this:** these need derived facts, which P0 validation deliberately
  never touched. P1 introduces an **optional, fact-aware validation tier** that runs only when facts are
  present; the structural tier (§6.2) remains mandatory and fact-free. This keeps the base validation
  independent of the engine while allowing richer checks when the view is populated.

---

## 7. New vs Extension — summary & justification matrix

| Addition | Kind | Why P0 cannot represent it |
|---|---|---|
| UnitRole semantics (UUT/StubbedDependent/DontStub) | **EXT** | P0 stored `role` as an opaque, un-acted string fixed to "UUT" |
| Function-level StubDecision (SBF) | **NEW** | P0 Unit has only path+role; no function granularity, no stub state |
| Function (as decision target) | **NEW** (derived list) | P0 has no function concept; the list is derived, not persisted |
| DependencyFacts / dependency tree | **NEW** (derived, not model) | P0 model is pure intent with no derived data and no active engine seam |
| Isolation-first default proposal | **NEW** (derived) | P0 consumes no policy and has no default-isolation notion |
| Preserve-unknown persistence | **EXT** (completes P0-deferred) | P0 shipped ignore-not-preserve; prerequisite before new fields |
| `units[].role` meaningful value | **EXT** | P0 round-trips the string but defines no valid value set |
| Persisted stub decisions (additive key) | **NEW** | P0 schema has no stub-state key or function structure |
| Analyze/Refresh lifecycle verb | **NEW** | P0 lifecycle never invokes the engine (seam left inactive) |
| Default-seeding on load | **NEW** behaviour | P0 has no decisions or proposal to seed |
| Decision edits → dirty | **EXT** | P0 snapshot dirty tracking already covers new model fields |
| Save/load/reload/clone carry decisions | **EXT** | P0 lifecycle ops are model-agnostic |
| Role-value validation | **EXT of V11** | P0 had no defined role set to validate against |
| Stub-decision structural rules | **NEW** (fact-free) | P0 has no stub decisions to check |
| Fact-aware decision rules | **NEW** (optional tier) | P0 validation deliberately used no derived facts |

---

## 8. Architectural guardrails P1 must preserve (invariants, not implementation)

1. **Product → Core only.** The environment gains intent fields; it does not gain a dependency on the
   engine. Dependency facts enter the product layer as *data* through the seam P0 designed; the mechanism
   is implementation (deferred), but the boundary is fixed.
2. **Nothing derived becomes truth.** Roles and stub decisions (intent) are persisted; dependency facts,
   the function list, resolvability, and the default proposal (derived) are **never** persisted.
3. **Policy proposes, Environment stores, (later) Generation consumes.** RDL2 stays a *proposer* seeding
   defaults; the persisted decisions are the authority. P1 does not make the policy authoritative and
   does not build/generate.
4. **Isolation-first default.** A user who edits nothing gets an isolated environment. Closure linkage
   remains an opt-in overlay, never the default (consistent with ADR-027 and the roadmap).
5. **Additive persistence + preserve-unknown first.** P0 files load unchanged; preserve-unknown lands
   before any new field so mixed-version workflows never lose data.
6. **Validation stays layered.** The structural/fact-free tier is mandatory and engine-independent; the
   fact-aware tier is optional and runs only when facts are present.

---

## 9. Deferred to implementation (flagged, not decided here)

These are real decisions the P1 implementation must make; this spec fixes the *functional* outcome, not
the mechanism:

- **How dependency facts enter the product layer** (a read-only facts interface consumed by the view vs
  facts passed in as plain data by an orchestrator) — must not create a Product→Engine link.
- **Whether seeded defaults are materialized eagerly or lazily** (on first edit).
- **How stub decisions reference functions** (by name, by signature, by stable identity) so they survive
  re-analysis.
- **The exact persisted shape** of the stub-decision element (schema detail).
- **The Dependency View's presentation** (tree grouping, icons, filtering, navigation) — a UI-stage
  concern.

Each of these is an implementation-planning task to be taken **after** this specification is accepted
and frozen, exactly as P0 sequenced its own implementation planning after its architecture froze.

---

**Acceptance turns this document frozen.** Subsequent P1 implementation references it without further
functional redesign; a change to P1's *functionality* is a change to this document, made deliberately.
