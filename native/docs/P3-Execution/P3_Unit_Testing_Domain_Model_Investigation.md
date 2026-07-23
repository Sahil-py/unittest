# P3 — Unit Testing Domain Model Investigation

**Investigation only. No code; Product and Engine unchanged.** Validates that the product's core object
model is correct *before* Stage 2 makes build, executable, cache and execution-ownership permanent.
This is about the **product's concepts**, not the implementation.

---

## The decisive fact: we already have TWO persisted intent models, not one

Reading the two model headers settles the whole investigation:

- **`cdi::product::TestEnvironment`** (`Product/include/product/test_environment.h`) — the **environment
  definition**: `id`, `name`, `search_list`, `units[]` (UUTs + role), `stub_decisions[]`
  (function-level stub *policy*), `compiler`, `coverage`. It is *pure user intent* and holds **no test
  cases**. (P0–P2, frozen.)
- **`cdi::testmodel::TestProject` / `TestCase`** (`TestModel/include/testmodel/test_case.h`, M10) — the
  **tests themselves**: one `TestProject` **per translation unit** (`source_unit`), each holding
  `TestCase[]` with `inputs`, `oracle`, per-test `stubs`, `coverage`, and execution `history`. Persisted
  by the **Engine**.

These two models are **not yet linked by a persisted reference**: the Product environment does not point
at its test projects, and `TestProject.environment` (EM1) is a separate engine-side field that generation
does not consume. The central domain-model question is therefore *not* "what objects should exist" — most
already exist — but **"is the split between these two models correct, and how do they relate?"**

**Verdict up front:** the split is correct and matches how mature tools separate *environment* from
*tests*. The one thing to formalize before Stage 2 is the **relationship** (the join key and the
ownership boundary), because Stage 2's build cache and executable ownership are defined precisely across
that boundary.

---

## How VectorCAST organizes it (for comparison — facts from Vector's own docs, cited below)

| VectorCAST concept (documented behaviour) | Our equivalent today |
|---|---|
| **UUT = one compilation unit** (a single C/C++ source file); an environment may hold **more than one UUT** (integration) | `Unit` (Product) / `source_unit` (TestProject) ✔ |
| **Subprogram** = the function under test within a UUT | `cut` coordinate on `TestCase`; `stub_decisions` target functions ✔ (a *reference*, not an owned object) |
| **Environment** = scope + config over a set of source files; its harness components are **auto compiled + linked into ONE executable test harness** | `product::TestEnvironment` (definition) ✔ + one Orchestrator-derived executable (P3) |
| **Test Case** = the input/expected **data** the driver invokes the subprogram with | `testmodel::TestCase` ✔ |
| **Incremental Rebuild**: the tool rebuilds the *environment* on code change and **executes only the affected test cases** | Orchestrator-derived build + per-identity execution (P3) |
| **Coverage**: source instrumented; reports on **individual OR multiple** test runs | `CoverageMeta` per test + `CoveragePlanData` + M16 aggregation ✔ |
| **Project (`.vcm`)** = an XML file under source control + a project dir holding builds and a **historical SQL database**; groups **many environments** | **does not exist yet** (future grouping) + `history[]`/`run_id` already model the history |
| **Enterprise: Environment Groups & Test Suites** — an Environment can belong to **multiple** Groups; a Group to **multiple** Suites (**many-to-many membership**) | tags/`category`/`requirement_ids` + M15 selection — a *membership query*, not an ownership tree ✔ |

Three documented facts drive the recommendations below:

1. **Environment is the build/execution unit** — its harness compiles+links into *one executable*, and
   incremental rebuild + "run only affected test cases" operate at the environment level. → per-env
   executable, per-test selection.
2. **Grouping is many-to-many** (Environments ∈ many Groups; Groups ∈ many Suites). Membership that is
   many-to-many *cannot* be a containment/ownership hierarchy — it is decisively a **selection** concept.
   → model Test Groups / Regression Suites as selections, never as owning objects.
3. **Project is a source-controlled grouping of environments with a history DB** — a parent *above*
   Environment, orthogonal to the per-environment model. → reserve Project as a future parent; do not
   build it into P3.

The lesson holds and is now externally grounded: **Environment and Test Case are the two persistent
nouns; Build, Executable, Execution and Coverage-measurement are derived; Project/Groups/Suites are
grouping & selection layers *above* the environment.** Our model already lines up with this.

---

## Deliverable 1 — The recommended Unit Testing Domain Model

Three tiers. **Nothing new needs to be invented for P3**; the recommendation is to *name the tiers and
the boundaries* and stop.

### Tier A — Persistent intent (user authored)
| Object | Purpose | Owns | References | Persistent? | Created by | Modified by |
|---|---|---|---|---|---|---|
| **Environment** (`product::TestEnvironment`) | scope + build/coverage config for one testable slice | identity, search list, units, roles, **stub policy**, compiler config, coverage config | source files by path | **Yes** (Product) | user (definition) | user |
| **Unit / Translation Unit** (`Unit` + `TestProject.source_unit`) | a source file under test; the anchor for functions, its test suite, and coverage | its path/role; *is the join key* to its test project | functions within it | Yes (inside Environment; suite inside TestProject) | user (adds UUT) | user |
| **Function** (the `cut` coordinate) | the subprogram under test | *nothing* — it is a **named coordinate**, not an owned object | resolved from analysis facts | No (derived identity) | analysis / user selection | — |
| **Test Case** (`testmodel::TestCase`) | one concrete test: inputs → expected | **inputs, oracle/expected, per-test stub behaviour, tags/category, identity** | its Function (`cut`) + its Unit (`source_unit`) | **Yes** (Engine M10) | user | user |

### Tier B — Derived, never persisted (Orchestrator-owned)
| Object | Purpose | Owns | References | Persistent? | Created by | Modified by |
|---|---|---|---|---|---|---|
| **Build** | one build action for an environment | build signature, logs | Environment definition | No | Orchestrator | Orchestrator |
| **Executable** | the compiled harness for an environment | the binary + its dispatch map | the Build that produced it | No (cache) | Orchestrator | Orchestrator |
| **Build Cache** | keeps executables valid across runs | executables keyed by build signature | Builds | No | Orchestrator | Orchestrator |
| **Execution** | one run request + its outcome | selection (which test identities), run results | Executable + Test Case identities | No (result folds into `history`) | Orchestrator | Orchestrator |
| **Coverage (measurement)** | per-run coverage of a test | transient fired-ids | Test Case + coverage plan | No (recorded onto `TestCase.coverage`) | Engine (M13) via Orchestrator | — |

### Tier C — Views / selections (not owned objects)
**Test Result**, **Regression Suite**, **Test Group / Smoke / Safety group**, **Coverage report** are
**projections** over Tier A+B: results already live in `TestCase.history`; groups are tag/`category`/
`requirement_id` **queries**; coverage reports are M16 aggregations. Modeling them as *selectors*, not as
new owned objects, keeps **single ownership** of every fact (the test case owns its results; a suite just
names a subset).

---

## Deliverable 2 — Recommended hierarchy of core product objects

```
(Project)              ← FUTURE grouping of environments (regression/CI); NOT needed for P3
   ↓
Environment            ← persistent product object (Product)   [unit of BUILD + EXECUTION scope]
   ↓  contains
Translation Unit       ← a UUT source file (Product Unit  ↔  Engine TestProject.source_unit)
   ↓  hosts
Function (cut)         ← named coordinate (not an owned object)
   ↓  grouped under
Test Case              ← persistent test intent (Engine M10 TestProject/TestCase)
```

**Verdict on the example hierarchy (Workspace → Project → Environment → TU → Function → Test Case):**

- **Environment → TU → Function → Test Case: correct and already realized.** Keep it.
- **Project: defer, do not build now.** VectorCAST's Project (`.vcm`) is a source-controlled XML file
  that *groups many environments* and owns a history database — a parent **above** Environment. It is
  additive and orthogonal to everything in P3; introducing it now would be speculative. Add it only when
  multi-environment regression/CI is actually built — it will hang above Environment without disturbing
  anything below. **Groups/Suites within a Project are many-to-many memberships (see below), not extra
  hierarchy levels.**
- **Workspace: reject as a modeled object.** "Workspace" is an IDE/session notion (the open set of
  projects on disk), not a domain object with owned facts. Do not persist it. If ever needed, it is a UI
  concept, not part of the test domain model.

So the **frozen-worthy** hierarchy for P3 is exactly: **Environment → Translation Unit → Function →
Test Case**, with Project reserved as a future parent.

---

## Deliverable 3 — Ownership responsibilities (the boundary that matters)

The single boundary Stage 2 depends on is **Environment definition (Tier A intent, code-affecting)** vs
**Test Case data (Tier A intent, data-only)** vs **derived build/exec (Tier B)**:

- **Environment owns the *code-affecting* intent:** which units, search list, compiler config, unit
  roles, and **stub policy** (which functions are stubbed). Changing any of these changes the harness
  code → invalidates the build. → **This set is the build-signature source.**
- **Test Case owns the *data* intent:** inputs, expected/oracle, per-test stub behaviour, tags. With the
  current compile-time harness these are *also* compiled in (so they also invalidate the build today),
  but they are **conceptually a separate axis** — the same "two axes" the Execution-Model Investigation
  named, now grounded in *two different objects*.
- **Orchestrator owns everything derived:** Build, Executable, Cache, Execution — keyed off the
  Environment build signature, never persisted, never owned by Product.
- **Engine owns generation & the run mechanism** — unchanged.

**Stub ownership (explicitly asked):** already correctly split and should stay split.
*Which* functions are stubbed = **Environment** (`stub_decisions`, a per-environment policy over
functions). *How* a stub behaves for a given test (return value, expected call count) = **Test Case**
(`StubConfig`). Neither belongs solely to the Function or the TU. This two-level model is exactly right
and needs no change.

**Execution ownership (explicitly asked):** the **Execution request + selection** is an Orchestrator
concern (transient); the **result/history** belongs to the **Test Case** (`ExecutionRecord history[]`
already). There should be **no separate persistent "Execution" object** — a run's outcome folds into each
test case's history (with `run_id` joining a run). This preserves single ownership.

**Coverage ownership (explicitly asked):** coverage is **measured per Test Case** (`TestCase.coverage`
against a persisted `CoveragePlanData`) and **aggregated upward** (function → unit → environment) only at
**report time** (M16). Coverage is therefore *owned per test, aggregated as a view* — not a first-class
persistent object at the unit/environment level. Keep it that way.

**Build-cache granularity (explicitly asked):** **per-Environment executable**, keyed by the environment
build signature. This matches the engine (one harness per environment/CUT) and VectorCAST (per-env
build). **Per-Translation-Unit incremental caching is *not* available now** — the engine fuses
generate+compile+run at harness granularity and does not compile TUs into separately cached objects;
per-TU incremental build is a **future engine capability**, not a P3 cache design. For hundreds of source
files this means one executable per environment and *many environments* (scaling by environment count,
grouped later by Project) — which is precisely how VectorCAST scales.

---

## Deliverable 4 — Architectural refinements recommended before Stage 2

All three are **modeling clarifications only** — no code, no Product change, no Engine change. They exist
because Stage 2 *freezes* the build signature, the executable↔environment↔test-case relationship, and the
cache key, and those are defined **across the Environment/Test-Case boundary**.

1. **Formalize the Environment ↔ TestProject relationship and the join key.** State canonically that a
   TestProject belongs to exactly one Environment Unit, joined by **TU identity**
   (`Environment.Unit.path` ↔ `TestProject.source_unit`), and that test-case identity is
   **`(source_unit, cut, name)`** — stable, name-based (reaffirming the Execution-Model Investigation).
   *Why before Stage 2:* execution addresses test cases by identity across this join; leaving it
   informal invites addressing by the unstable compiled-in `TestCase.id`/index.

2. **Derive the Stage-2 build signature from the Environment definition only (the code axis), keeping
   Test-Case data as a separate, non-code input.** The two "axes" of the Execution-Model Investigation
   are, concretely, **two objects**: Environment (code) and Test Case (data). Bind the cache key to the
   Environment/code axis and keep test data out of it in the *model*, even though today's compile-time
   harness still forces a rebuild on data change. *Why before Stage 2:* the cache key is frozen in
   Stage 2; keying it to "environment + all test data as one blob" makes the future data-driven-harness
   engine refinement (the only path to modify-data-without-rebuild) a cache rework instead of a no-op.

3. **Model Test Groups / Regression Suites as selections, not as owned objects.** Before Stage 2 commits
   to any "suite" object, record that grouping is a **membership query over tags/`category`/
   `requirement_ids`** and that results live in `TestCase.history`. VectorCAST proves the point: its
   Environment Groups and Test Suites are **many-to-many** (an environment sits in multiple groups, a
   group in multiple suites) — a relationship that *cannot* be ownership. *Why before Stage 2:* it
   prevents a "Suite owns tests" model from competing with "TestProject owns tests," which would fracture
   single ownership right as execution/regression concepts land.

**Nothing here requires touching Product or Engine.** These are constraints the Orchestrator and the
Stage-2 design adopt.

---

## Deliverable 5 — Is the architecture sufficient to proceed into Stage 2?

**Yes.** The core object model is correct and already largely realized:

- The two persistent nouns (**Environment**, **Test Case**) exist and are cleanly separated into intent;
  build/executable/cache/execution are derived and unowned by Product; results and coverage already hang
  off the Test Case; stub policy vs stub behaviour is already two-level.
- **No fundamental issue was found** — only an *unformalized relationship* (Environment ↔ TestProject)
  and an *unnamed boundary* (code axis vs data axis = two objects). Both are closed by modeling
  clarifications (Deliverable 4), not by redesign.
- The model scales to the requested future capabilities without new hierarchy:
  **Run Single Test / Run Function / Run Failed** = identity/coordinate selections over one env
  executable; **Regression / Smoke / Safety groups** = tag queries; **Historical tracking** = existing
  `history[]` + `run_id`; **CI / Parallel** = many environments run independently (Project groups them
  later); **Incremental builds / Multiple toolchains** = per-environment build signature + machine-local
  profile resolution (already P3 Stage 1); **Coverage reporting** = M16 aggregation over per-test
  coverage.

**Recommendation:** adopt the three modeling clarifications in Deliverable 4 as Stage-2 constraints,
freeze the hierarchy **Environment → Translation Unit → Function → Test Case** (Project reserved as a
future parent, Workspace rejected as a domain object), and **proceed into Stage 2**.

**Stop after investigation.** No code, no Product/Engine changes; awaiting review before Stage 2.

---

## Sources (VectorCAST behaviour cited above)

- VectorCAST/C++ Unit & Integration Test — UUT = compilation unit; multiple UUTs per environment;
  harness auto compiled+linked into one executable:
  https://manuals.plus/m/3cf94bb667538744ba0e8e395907d4b26ef401f630e2e87ae379af595625ab37
- VectorCAST/QA — incremental rebuild detects code changes and executes only affected test cases:
  https://www.vector.com/int/en/products/products-a-z/software/vectorcast/vectorcast-qa/
- VectorCAST Enterprise Testing User Guide — Project (`.vcm`) XML under source control, project dir with
  builds + historical SQL DB; Environment Groups and Test Suites are many-to-many:
  https://cdn.vector.com/cms/content/products/VectorCAST/Docs/User_Guides/vcast_enterprise.pdf
- VectorCAST/Cover — source instrumentation; coverage over individual or multiple test runs:
  https://manualzz.com/doc/o/na93m/compiling-the-instrumented-source-files-using-vectorcast-probe
