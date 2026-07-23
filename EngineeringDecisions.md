# Engineering Decisions — v1.1

Decisions taken while implementing the four accepted amendments, and the explicit disposition of every **deferred** review finding.

This document exists to answer two questions later, when memory has faded:
1. *Why is the v1.1 amendment shaped the way it is?* (§1 — the judgement calls)
2. *What happened to the other 20 findings?* (§2 — deferred, with an owner and a home)

---

## 1. Decisions taken inside the v1.1 amendments

### D-01 — `CompileCommand` is a **value object**, not an entity
**Context (AR-21):** per-file compile settings need representing.
**Options:** (a) new top-level `CompileCommand` **entity**; (b) **value object embedded in `BuildConfiguration`**.
**Decision:** (b).
**Why:** A compile command has no independent identity or lifecycle — it exists only as part of a build configuration, and is always read with it. Making it an entity would add a 36th entity, a new ownership row, a new id scheme, and new `Ref` resolution for **zero** query benefit. The brief also said *do not introduce new architectural concepts*; a value object honors that, a new entity strains it.
**Consequence:** `TranslationUnit.compileCommandRef` is a `CompileCommandKey` (`file` + `variantKey`), a lookup **into** the config — not an entity reference.

### D-02 — Config fields become **defaults**, not deprecated
**Context (AR-21):** the temptation was to move includes/defines wholly onto `CompileCommand`.
**Decision:** keep `BuildConfiguration.includeDirs`/`defines` **exactly as they are** and redefine them as *inherited defaults*.
**Why:** This is the difference between a MINOR and a MAJOR bump. Deprecating them would break every v1.0 project and every consumer. As defaults they are still useful (most projects are homogeneous) *and* fully backward compatible: absent `compileCommands` ⇒ v1.0 behavior, bit for bit.

### D-03 — The TU id gains an **optional** suffix
**Context (AR-21):** one file × many variants ⇒ many TUs ⇒ ids must disambiguate.
**Decision:** `tu:<path>@<config>[#<variantKey>]`, with the suffix **omitted** when `variantKey = "default"`.
**Why:** Changing an id scheme is a **MAJOR** break (`VersioningStrategy.md §2`) and would invalidate every stored project, cache, and cross-reference. Omitting the suffix in the default case makes every v1.0 id byte-identical under v1.1. This was a hard constraint we designed *to*, not a happy accident.

### D-04 — `Diagnostic` has **many producers** and a **neutral owner**
**Context (AR-15):** invariant OI1 says "exactly one owner per entity".
**Decision:** the **Project Database** owns identity/persistence; the producing module is recorded in `producedBy`/`origin`; codified as the deliberate exception **OI6**.
**Why:** Every stage raises diagnostics. Naming a single owning *producer* would be a fiction that the code would immediately violate. Better to state the exception explicitly, with two hard guardrails so it doesn't become a loophole: (a) no module may define its own error shape; (b) **AI may never produce a `Diagnostic`**.

### D-05 — Diagnostic normalization is **mandatory**, not best-effort
**Context (AR-15 + the D1 determinism invariant).**
**Decision:** normalization (strip paths/timestamps/PIDs/locale, canonicalize numbers, sort, dedupe) is a **validation rule**, not a guideline. Raw output is preserved out-of-band in `rawArtifact` and **excluded from hashing**.
**Why:** Unnormalized tool output is the single most likely source of nondeterminism in the whole pipeline (a compiler that prints an absolute path or a timestamp would flake D1 forever). Making it a rule — with a lint — closes the hole rather than documenting it.
**Bonus:** the content-hash id means the same problem re-detected gets the same id, so diagnostics are dedupable and diffable across revisions for free.

### D-06 — Layout: **data selects a strategy**; the strategy lives in the plugin
**Context (AR-17).**
**Options:** (a) keep one core algorithm, parameterize harder; (b) put layout in `IEmitDialect` (an existing plugin interface); (c) **a new `ILayoutStrategy` capability on the compiler plugin, selected by profile data**.
**Decision:** (c).
**Why not (a):** the problem *is* that rules differ algorithmically (bit-field straddling, allocation units, TASKING's halfword packing). More parameters on one algorithm just hides the branch — and it would still be a compiler dependence inside the core.
**Why not (b):** `IEmitDialect` is about **spelling generated code**; layout is about **computing the ABI truth of existing code**. Conflating them would muddy a clean interface.
**Why (c):** it matches the architecture's existing, load-bearing split — *knowledge = data (Profile) + behavior (plugin)*. It adds a capability to an existing plugin rather than a module, so the Open/Closed principle holds: a new compiler with exotic layout ships **its own strategy**; the core never changes.
**Guardrail:** `StandardCLayout` is built in, so conforming compilers need no plugin work, and a profile without `layoutRules` reproduces v1.0 exactly.

### D-07 — Layout strategies must be **total**; never guess
**Decision:** an un-layoutable record raises a `Semantic` `Diagnostic` (`Error`); an unresolvable strategy id is a **`Fatal`** `Profile` diagnostic.
**Why:** A guessed offset is worse than a failed build. Wrong offsets silently corrupt marshaled test values and produce false pass/fail **on target** — a correctness-of-evidence failure for safety work. Failing loudly is the only defensible behavior.

### D-08 — The Graph Traversal Contract is a **contract, not a module**
**Context (AR-08); the brief forbids new modules/concepts.**
**Decision:** an **L0 Contracts capability** (`IGraphTraversal`), injected by DI like any other — the same status as `SourceSpan` or the DTOs. No new module, no new layer, **no schema change**.
**Why:** AR-08 is a *behavioral* defect (naive recursive walks), not a structural one. The fix is an obligation on existing consumers of existing graphs. Modeling it as data would have been the wrong shape; modeling it as a module would have violated the brief.

### D-09 — Traversal is **iterative**, not merely cycle-guarded
**Decision:** rule **T3** mandates an explicit work stack, not language recursion — even for the Statement/Expression *trees*.
**Why:** A visited set alone stops **cycles** but not **depth**. Trees are acyclic yet unbounded: deeply nested expressions/blocks will overflow a recursive-descent walker on real embedded code. Both failure modes had to be closed, and only T1+T3 together do it.

### D-10 — Cycles are **data**, not errors
**Decision:** a detected cycle produces a `backEdge` observation; only genuinely-illegal cycles (a `Typedef` alias cycle) escalate to a `Diagnostic`.
**Why:** Recursion is legal, idiomatic C. A tool that errors on `struct node { struct node *next; }` or on mutual recursion is broken. The contract must make cycles *survivable and reportable*, not fatal.

### D-11 — Truncation must be **reported**, never silent
**Decision:** `TraversalResult.outcome` distinguishes `Completed` from `DepthLimitExceeded` / `NodeBudgetExceeded`; consumers must surface it.
**Why:** A silently-truncated call graph produces a silently-incomplete stub set — which produces tests that pass for the wrong reason. The most dangerous failure is the one that looks like success.

### D-12 — KB gains `layout_rules.json` (KB v1.1), derived — not invented
**Decision:** TASKING's layout rules are transcribed from the **frozen** `data_types.json` (`structUnionRules`, `alignmentControls`) into strategy data. **No new compiler facts were invented.**
**Why:** The KB is the source of truth and is frozen as *knowledge*; AR-17 changes only how that knowledge is *shaped for consumption*. Anything not in the manual stays in `missing_information.md` — guessing ABI facts is exactly the failure mode the KB exists to prevent.

---

## 2. Deferred findings — disposition

All 20 remaining findings from `ArchitectureReview.md` are **accepted as real risks** but are **not model amendments**. Each is assigned a home. Deferral is a scheduling decision, **not** a dismissal.

### 2a. Deferred to **Engineering Contracts** (binding, pre-implementation; no spec change)
These are implementation obligations that need a written contract + tests, but change no entity or module.

| ID | Risk | Contract that must exist | Why it isn't a v1.1 model change |
|---|---|---|---|
| **AR-10** | Float/number canonicalization → hash stability | *Canonical Serialization Contract* (shortest round-trip, NaN/Inf/−0.0, exponent form, locale-invariant) | The IDM already mandates "canonical JSON"; this pins **how**. A serializer detail, not a schema. |
| **AR-05** | Type interning races during parallel populate | *Population-Phase Concurrency Contract* (deterministic interning + merge) | "Immutable after publish" is already specified; this pins the **producer** phase. No entity changes. |
| **AR-23** | D1 rests on AR-05/AR-10/AR-15 | *Determinism Conformance Spec* (enumerate every nondeterminism source) | A test/verification contract. **AR-15 (its biggest dependency) is fixed in v1.1.** |
| **AR-06** | Cross-process DB concurrency; event ordering | *Storage Concurrency & Event Delivery Contract* (MVCC/locking; ordering/idempotency) | A storage-engine and bus contract; the IDM is storage-independent by design. |
| **AR-16** | No build/link timeout or partial-failure semantics | *Toolchain Invocation Contract* (timeout, cancellation, partial-failure) | Behavior of an existing module. **v1.1 already gives partial failure a home** (`TranslationUnit.status=Error` + `Diagnostic`). |
| **AR-19** | L0 interface evolution; concurrent tool temp/env collisions | *Plugin ABI Evolution Policy* + *Toolchain Sandboxing Contract* | Plugin/process discipline. No entity impact. |
| **AR-18** | Compiler concepts leak via `metadata` values | *Metadata Usage Lint* (beyond the name-grep) | A guard, not a shape. **AR-17 removes the biggest real leak (layout).** |
| **AR-20** | AI snapshot "no raw source" is prose-enforced | *AI Snapshot Allow-List Contract* | Enforcement mechanism; the isolation architecture is already sound. |
| **AR-24** | Host intrinsic-emulation fidelity unproven | *Intrinsic Emulation Conformance Harness* (host vs target differential) | A test harness. Strategy is already in the KB. |
| **AR-22** | Source-instrumentation build interaction | *Instrumentation Build Contract* (`#line` fidelity, incremental safety) | Coverage-plugin behavior. |

### 2b. Deferred to **implementation / operations** (needs a design, not a spec bump)

| ID | Risk | Home |
|---|---|---|
| **AR-01** | No revision/artifact retention or GC → unbounded growth | Storage design + ops policy. **Highest-priority deferred item.** |
| **AR-02** | Per-statement coverage storage explodes | Coverage storage design (sparse bitsets, roll-up tiers). |
| **AR-12** | Orphan artifacts; mixed-version records; crash safety | Storage engine design (follows AR-01). |
| **AR-07** | Large-TU memory spike; interned-graph reclamation | Frontend memory design. |
| **AR-03** | Reference volume; snapshot/call-graph cost | Indexing + caching design. **AR-08's node budgets partially mitigate.** |
| **AR-09** | Determinism double-run + on-read re-migration cost | CI/perf budget. |

### 2c. Deferred to a **future version** (would be a MAJOR break; not needed to ship v1)

| ID | Risk | Disposition |
|---|---|---|
| **AR-04** | Closed discriminators make C++/exotic types MAJOR | Revisit at **v2.0**, when C++ lands. Adding an "opaque kind" fallback now would add a concept the brief forbids, for a need we don't yet have. |
| **AR-13** | Tri-axis version matrix (IDM × KB × plugin) | Needs a policy + CI matrix once ≥2 compilers and ≥1 external plugin exist. Premature at one compiler. |
| **AR-14** | Id hash algorithm is unversioned | Pin the algorithm now (cheap); formalize versioning when it first must change. |
| **AR-11** | `metadata` keys un-namespaced | Revisit when the 2nd/3rd compiler lands and collisions become real. |

---

## 3. Principles reaffirmed by this amendment

The amendment was constrained to *preserve every module, every name, every principle*. Worth noting how each finding was resolved **within** the existing principles rather than by relaxing them:

| Principle | How v1.1 honored it |
|---|---|
| **Compiler independence** | AR-17 made it **more** true: the layout algorithm left the core. AR-21 keeps `CompileCommand` neutral (no raw flags). |
| **Data-driven design** | Layout rules became **data** (`layout_rules.json`); build variance became **data** (`compileCommands`). |
| **Plugin architecture / Open-Closed** | `ILayoutStrategy` is a new *capability on an existing plugin* — not a new module. New compilers extend; the core doesn't change. |
| **AI-optional** | `Diagnostic` explicitly excludes AI as a producer, strengthening the isolation boundary. |
| **Determinism (D1)** | Strengthened in three places: normalized diagnostics, deterministic traversal order, total/deterministic layout strategies. |
| **Separation of concerns** | Layout (ABI truth) kept distinct from `IEmitDialect` (code spelling) — see D-06. |
| **Everything replaceable** | Layout strategy, traversal service, and compile-command importers are all injected/replaceable. |
