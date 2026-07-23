# P3 — Technical Design (Implementation Blueprint)

**Status: FROZEN once accepted. Technical design, not code.** Translates the frozen *P3 Functional
Specification* into an implementation blueprint. No code, APIs, classes, threading, engine internals, or
UI. Conforms to all frozen inputs; contradicts none. Describes **how** P3 is built while preserving every
architectural invariant established by P0–P2.

**The spine.** P3 introduces one new component — the **Build Orchestrator** — living **outside Product**,
the build-direction analogue of P1's Analysis Adapter. It is the *only* component that depends on both
Product and Engine. It reads the environment's persisted **intent as data**, drives the Engine's existing
generation / instrumentation / build / execution / coverage capabilities, owns all **derived** artifacts
and their cache, computes the build/execution **state**, and surfaces derived results/diagnostics to the
caller (CLI/UI, future). Product stays `Product → Core only` and never references the Engine.

**Reuse (functional).** Generation, coverage instrumentation, execution backends (with their
machine-local build config), per-test isolation/timeout, and oracle verdicts are **existing Engine
capabilities**. P3 orchestrates them; it adds **no new Engine capability** and changes no Engine, Product
persistence, validation, or lifecycle mechanism.

---

## 1. Build Orchestrator responsibilities (mandatory)

**Nature.** A composition-root component *outside Product* (its own module/namespace, e.g. a
build-orchestration layer). Depends on Product (to read intent) and Engine (to perform work). Not part of
Product; Product has no reference to it.

**Responsibilities.**
- Read an environment's **intent** (definition + test cases) as data.
- **Resolve** the compiler profile machine-locally to a concrete toolchain.
- **Translate** Product intent into Engine inputs (CompilerConfiguration → the Engine's build config;
  CoverageConfiguration → the Engine's coverage selection; units/roles/stub-decisions → generation
  inputs).
- **Drive** the Engine through the build pipeline (generate → instrument → compile → link) and the
  execution pipeline (run → collect results/coverage).
- **Own the derived artifact store and cache** — create, cache, invalidate, and destroy every derived
  artifact; compute the build/dirty and execution status.
- **Aggregate diagnostics** (build + execution) through the existing diagnostic model.
- Support **cancellation** and **recovery**.

**Inputs (all data, read-only):** the environment definition (units, roles, stub decisions, search list,
CompilerConfiguration, CoverageConfiguration), the test cases, and the machine-local compiler profile
registry.

**Outputs (all derived, never persisted as intent):** build state + build diagnostics; on execute,
per-test results + oracle verdicts + coverage data + execution diagnostics; the built/dirty status.

**Ownership boundaries.** The Orchestrator owns the **lifecycle** of every derived artifact (creation
timing, caching, invalidation, destruction). Engine components produce artifact *content*; the
Orchestrator manages *where it lives, when it is reused, and when it dies*. Product owns **intent only**
and is never asked to hold a derived artifact.

**Interactions with Product.** Read-only: it consumes the Product's public definition model and test
cases as data. It never mutates the definition and never asks Product to store a derived result.

**Interactions with Engine.** It invokes the Engine's generation/instrumentation/build/execution/coverage
capabilities with translated inputs and collects their outputs. The Engine has no knowledge of Product;
all Product→Engine translation happens in the Orchestrator.

**Lifecycle.** Created by the composition root (CLI/app) to service build/execute requests for
environments; long-lived enough to hold the derived cache; owns no persisted state.

---

## 2. Build pipeline architecture

Ordered, all-or-nothing stages; each consumes intent (and prior derived outputs) and produces derived
outputs. Failure at any stage stops the pipeline with a specific diagnostic.

```
Resolve compiler  →  Generate harness  →  Instrument (if coverage)  →  Compile  →  Link  →  Built
   (registry)          (Engine gen)          (Engine coverage)        (Engine backend)
```

| Stage | Consumes | Produces (derived) | Engine capability used |
|---|---|---|---|
| Resolve compiler | CompilerConfiguration.profile + machine-local registry | resolved toolchain (build config) | profile registry (machine-local) |
| Generate harness | units, roles, stub decisions, search list, test cases | generated harness sources | test generation |
| Instrument | generated sources + CoverageConfiguration (kind, exclusions) | instrumented sources | coverage instrumentation |
| Compile | (instrumented or generated) sources + resolved toolchain + flags/target | object files | execution backend |
| Link | object files + resolved toolchain | built executable | execution backend |

**Instrument is conditional** (skipped when coverage kind = None). **Every stage's output is derived**
and owned by the Orchestrator's cache/store (§4, §5).

## 3. Execution pipeline architecture

Applies only to a **Built** environment.

```
Prepare run  →  Run per test (isolated)  →  Collect results + verdicts  →  Collect coverage (if built in)  →  Completed
                (per-test isolation)          (oracle verdicts)             (coverage data)
```

- **Run per test, isolated** — each test runs so a crash/hang does not corrupt others (reusing the
  Engine's existing per-test isolation and per-test deadline). A crashed/timed-out test is a **result**,
  not an execution failure.
- **Results + verdicts** — per-test pass/fail/crash/timeout plus the oracle correctness verdict (and
  regression status where applicable), via the Engine's oracle capability.
- **Coverage** — if the executable was built with instrumentation, coverage data is collected during the
  run. All outputs are **derived, latest-run** evidence.

## 4. Artifact ownership and lifecycle

Every derived artifact, with the seven required attributes. **Owner = the Build Orchestrator** for all
of them (Product owns none; the Engine *produces content* but does not own lifecycle).

| Artifact | Created by | Destroyed by | Becomes stale when | Cached or recreated | Survives restart | Invalidating transitions | Persisted? |
|---|---|---|---|---|---|---|---|
| Resolved toolchain (build config) | Orchestrator (from registry) | Orchestrator (end of build) | machine registry changes / profile edited | recreated each build | No | any Build start | **No** (machine-local) |
| Generated harness sources | Orchestrator via Engine gen | Orchestrator on invalidation/rebuild | build-affecting definition changes | **cached** (regenerable) | as non-authoritative cache only | Stale, rebuild | **No** |
| Instrumented sources | Orchestrator via Engine coverage | Orchestrator on invalidation/rebuild | sources change or coverage kind/exclusions change | **cached** | non-authoritative cache | Stale, coverage change, rebuild | **No** |
| Object files | Orchestrator via Engine backend | Orchestrator after link | any source change | recreated (temporary) | No | rebuild | **No** |
| Built executable | Orchestrator via Engine backend | Orchestrator on invalidation/rebuild | build-affecting definition changes | **cached** until Stale | non-authoritative cache | Stale, rebuild, BuildFailed | **No** |
| Coverage data | Orchestrator via Engine coverage (run) | Orchestrator on re-run/rebuild | rebuild or re-execute | latest run only | non-authoritative cache | rebuild, re-execute | **No** |
| Results + oracle verdicts | Orchestrator via Engine oracle (run) | Orchestrator on re-run/rebuild | rebuild or re-execute | latest run only | non-authoritative cache | rebuild, re-execute | **No** |
| Build / execution logs | Orchestrator | Orchestrator (retention policy) | per attempt | recreated (temporary) | No | new attempt | **No** |
| Build / execution status | Orchestrator (computed) | n/a (recomputed) | any invalidating transition | recomputed | recomputed on reopen | any transition | **No** |
| Build diagnostics | Orchestrator (aggregated) | Orchestrator on rebuild | per build attempt | latest attempt | non-authoritative | rebuild | **No** |
| Execution diagnostics | Orchestrator (aggregated) | Orchestrator on re-run | per run | latest run | non-authoritative | re-execute, rebuild | **No** |

**Invariant:** the entire table is derived. Deleting every row and rebuilding from the definition +
machine-local resolution reproduces identical behaviour. Nothing here is ever written into the persisted
environment.

## 5. Cache ownership and invalidation

- **Owner:** the Build Orchestrator, in a **derived store** kept clearly separate from the persisted
  environment file (deletable without losing intent — the P0 "delete-derived-and-rebuild" property).
- **Cache key:** a **build-affecting definition signature** — a fingerprint over exactly the intent that
  affects the build: units, roles, stub decisions, search list, CompilerConfiguration, CoverageConfiguration,
  and the test-generation inputs. Non-build-affecting fields (e.g. name/description) do **not** enter the
  signature.
- **Freshness rule:** a cached build is **fresh** iff its signature equals the current definition's
  signature *and* its resolved toolchain still resolves. Otherwise it is **Stale** and must be rebuilt.
- **Invalidation:** any build-affecting definition edit changes the signature → cache Stale. Coverage
  changes invalidate instrumented sources + executable. A rebuild or BuildFailed invalidates the prior
  executable. Re-execute/rebuild invalidates prior results/coverage.
- **Restart:** on reopen, the cache is **revalidated** against the current signature. A cache whose
  signature no longer matches is treated as absent (never trusted as fresh). The cache is **non-
  authoritative** — it accelerates reopen-reuses-latest-results, it does not define truth.

## 6. Build state model

**States:** NotBuilt · Resolving · Generating · Instrumenting · Compiling · Linking · Built · BuildFailed
· Cancelled · Stale. (Resolving…Linking are the transient sub-states of "Building".)

**Legal transitions:**

```
NotBuilt      → Resolving            (user triggers Build)
Resolving     → Generating           (compiler resolved)
Resolving     → BuildFailed          (unresolvable / no compiler)      | Cancelled
Generating    → Instrumenting        (coverage kind != None)
Generating    → Compiling            (coverage kind == None)
Generating    → BuildFailed          (generation error)                | Cancelled
Instrumenting → Compiling            (instrumentation ok)
Instrumenting → BuildFailed          (instrumentation error)           | Cancelled
Compiling     → Linking              (compile ok)
Compiling     → BuildFailed          (compile errors)                  | Cancelled
Linking       → Built                (link ok)
Linking       → BuildFailed          (link errors)                     | Cancelled
Built         → Stale                (build-affecting definition change)
Built         → Resolving            (rebuild triggered)
Stale         → Resolving            (rebuild triggered)
BuildFailed   → Resolving            (retry)         | NotBuilt (reset)
Cancelled     → Resolving            (rebuild)        | NotBuilt (reset)
```

**Rules:** transient sub-states may only advance in pipeline order (no skipping except the conditional
Instrument bypass); Cancelled/BuildFailed are terminal-until-retried; **Stale is reachable only from
Built** (a definition change after a successful build); a fresh Build always starts at Resolving.

## 7. Execution state model

**States:** NotRun · Running · Completed · ExecutionError · Cancelled. **Precondition:** Execute is legal
only when Build state = Built.

**Legal transitions:**

```
NotRun         → Running        (user triggers Execute; Build == Built)
Running        → Completed      (run finished; results/verdicts/coverage available)
Running        → ExecutionError (executable could not run at all)
Running        → Cancelled      (user cancels)
Completed      → Running        (re-execute)
ExecutionError → Running        (retry)
Cancelled      → Running        (retry)
(any)          → NotRun         (Build leaves Built: Stale / rebuild → results invalidated)
```

**Rules:** a failing/crashed/timed-out **test** keeps the run in **Completed** (it is a result); only an
inability to run reaches **ExecutionError**. When the environment becomes **Stale** or is rebuilt, the
execution state resets to **NotRun** (prior results are invalidated), and Execute is refused until a
fresh Built state exists.

## 8. Compiler profile resolution design

- **Input:** the environment's CompilerConfiguration.profile (a portable **name**, never a path — P2).
- **Registry:** a **machine-local profile registry** (the machine's installed compiler profiles) mapping
  a profile name to a concrete toolchain + build parameters.
- **Resolution:** performed by the Orchestrator at **build time** (the Resolving stage). It yields a
  **resolved toolchain / build config** (including the concrete compiler path + the environment's flags +
  target model) — a **derived, machine-local, transient** value, **never persisted**.
- **Translation:** CompilerConfiguration (profile + flags + target) → the Engine's machine-local build
  config; CoverageConfiguration (kind + exclusions) → the Engine's coverage selection. This translation
  lives **entirely in the Orchestrator**; Product never sees the Engine's build config type.
- **Failure:** an unnamed or unresolvable profile → **BuildFailed** at Resolving with a specific
  diagnostic. Never a silent mis-build with the wrong compiler.

## 9. Product ↔ Orchestrator ↔ Engine boundaries

```
   PRODUCT (Core-only)                ORCHESTRATOR (outside Product)              ENGINE
   ───────────────────                ──────────────────────────────             ──────────────
   environment definition   ── data ▶  reads intent; resolves compiler;   ── inputs ▶  generation,
   (intent) + test cases              translates to engine inputs;                    instrumentation,
                                       drives the pipeline; owns the                   build/execute,
   (no knowledge of the                derived cache; computes state;     ◀ outputs ─  coverage, oracle
    Orchestrator or Engine)            aggregates diagnostics             (no knowledge of Product)
                                              │
                                              ▼ derived results / diagnostics / status (never persisted)
                                        surfaced to CLI/UI (future)
```

- **Direction of dependency:** Orchestrator → Product (reads intent) and Orchestrator → Engine (drives
  work). **No `Product → Engine` and no `Product → Orchestrator` edge.** Product remains `Product → Core
  only`.
- **Data-only boundary:** intent flows *out* of Product as data; derived results flow *back* through the
  Orchestrator and are surfaced, never stored in Product.
- **Engine isolation:** the Engine sees only Orchestrator-translated inputs; it has no Product types.

## 10. Diagnostics flow

- **One diagnostic model** — build and execution diagnostics use the existing engine diagnostic
  mechanism (severity/category/deterministic ordering). No new error type.
- **Build diagnostics** — resolution (Configuration/Build category), generation, instrumentation,
  compile, link. Toolchain output is **normalized** (machine-local paths stripped, deterministic) so
  diagnostics are portable and reproducible — reusing the existing normalization guarantee.
- **Execution diagnostics** — per-test outcome, oracle verdict, run-level error; runtime evidence.
- **Ownership & lifetime:** the Orchestrator aggregates diagnostics per attempt; they are **derived**,
  tied to the build/run attempt, replaced on the next attempt, and **never persisted** as intent.

## 11. Cancellation model

- **Cooperative cancellation** at stage/attempt boundaries (reusing the Engine's existing cooperative
  cancellation for execution; the same discipline applies to build stages).
- A cancelled build → **Cancelled**; **no partial artifact is treated as a valid build** (the cache is
  not marked fresh). A cancelled execution → **Cancelled**; partial results are marked **incomplete** and
  non-authoritative.
- **The definition is never left inconsistent** by a cancellation; only derived state is affected.

## 12. Recovery model

- **BuildFailed** retains the **generated sources for diagnosis** (per the Functional Spec) but marks the
  cache **not fresh** — Execute is refused (nothing valid to run). Retry = a fresh build from Resolving.
- **No definition mutation** ever results from a failed build/run.
- **Restart recovery:** the derived cache is revalidated against the current signature (§5); a stale or
  mismatched cache is discarded and rebuilt. Persisted intent is the only guaranteed survivor.
- **Determinism:** because a build is a pure function of intent + machine-local resolution, recovery is
  always "rebuild" — there is no corrupt-derived-state to repair, only to discard and regenerate.

## 13. Validation integration

- **Pre-build (structural, engine-independent):** the existing Tier-1 rules (P0–P2) run before a build;
  a definition with a structural **Error** is not built.
- **0013 hardens at build:** P2's advisory "no compiler configured" (CDI-CONFIG-0013, Warning) becomes a
  **blocking build Error** when Build is attempted with no resolvable compiler — realized in the
  Orchestrator's Resolving stage, **without changing the Product validation rules** (Product still emits
  0013 as a Warning; the Orchestrator treats an unresolved compiler as a build blocker).
- **Build-time preconditions:** resolvable compiler; at least one unit under test; for Execute, at least
  one test case. Precondition failures are build/execution diagnostics — not persisted state, not Product
  validation changes.
- **Tier-2 (fact-aware)** remains optional (P1) and is not required by P3.

## 14. Migration strategy

- **No Product schema change.** P3 persists **no new intent** (results are derived), so `schema_version`
  is unchanged and P0/P1/P2 environments build **as-is** — their intent is already complete.
- **No new persisted field, no migration of existing files.** The derived cache is Orchestrator-managed
  and lives outside the environment file.
- **The global compiler seam is retired at build:** P3 requires a **resolvable per-environment compiler**
  (via the profile registry). An environment relying on the old ambient seam simply reports the 0013
  blocker until a resolvable compiler is configured — a documented, intended consequence.
- **Reopen:** derived cache is optional and revalidated (§5); nothing about reopening an older
  environment changes its persisted form.

## 15. Risks & Mitigations

| Category | Risk | Severity | Mitigation |
|---|---|---|---|
| **Architecture** | The Orchestrator depends on Product + Engine; a stray Product→Orchestrator/Engine edge would break the boundary. | High if it lands | Orchestrator is a separate module outside Product; the standing `Product → Core only` / no-engine-include check is retained; Product has no reference to the Orchestrator. |
| **Cache correctness** | The build-affecting signature omits a field → a stale build is trusted as fresh → wrong results. | High | Signature covers the **complete** build-affecting intent; conservative (any build-affecting change invalidates); a "delete-derived-and-rebuild reproduces results" property is the guard. |
| **Cache/restart** | A cache from a prior definition is trusted after restart. | Med | Revalidate against the current signature on reopen; mismatched cache treated as absent. |
| **Persistence leak** | A derived artifact (path, coverage data, results) leaks into the persisted environment. | High | The entire artifact table is derived and Orchestrator-owned; Product persists no new field; a test asserts no derived shape in the environment file. |
| **Resolution** | Named profile not installed on the machine → cannot build there. | Med | Correct behaviour: BuildFailed with a clear diagnostic (not a silent wrong-compiler build). |
| **Diagnostics determinism** | Toolchain compile errors carry machine-local paths. | Med | Normalize toolchain output through the existing deterministic diagnostic normalization. |
| **Independence** | Concurrent builds of different environments share mutable derived state. | Med | Each environment's derived store is keyed per environment; no shared mutable derived state; the Engine's execution isolation is reused. Scheduling is deferred. |
| **Scope** | Drift into UI / reports / history / scheduling. | Med | The Functional Spec's deferrals are restated; P3 surfaces data, keeps latest-run only, builds/executes locally on demand. |

## 16. Acceptance criteria (objective)

P3's design is correctly realized when **all** hold:

1. **Boundary:** the Build Orchestrator exists **outside Product**; `Product → Core only` and Product
   includes no Engine header (verified); no `Product → Engine` or `Product → Orchestrator` edge.
2. **Intent-only persistence:** no new persisted field; `schema_version` unchanged; a saved environment
   contains **no** derived artifact (asserted). P0/P1/P2 files build unchanged.
3. **Build pipeline:** Resolve → Generate → Instrument(if coverage) → Compile → Link → Built, each
   all-or-nothing, each failure a specific diagnostic; Build and Execute are **separate** operations
   (Execute requires Built).
4. **Artifact ownership:** every artifact in §4 is Orchestrator-owned and derived; created/destroyed/
   invalidated per the table; **none persisted**; delete-derived-and-rebuild reproduces behaviour.
5. **Cache:** keyed to the build-affecting signature; Stale on any build-affecting change; revalidated on
   restart; non-authoritative.
6. **State models:** the Build and Execution state machines (§6, §7) with exactly the defined legal
   transitions; Stale reachable only from Built; a failing test keeps the run Completed; becoming Stale
   resets execution to NotRun.
7. **Resolution:** profile name → machine-local registry → derived toolchain at build time; path never
   persisted; unresolvable → BuildFailed.
8. **Diagnostics:** build + execution diagnostics via the existing model, normalized/deterministic,
   derived, latest-attempt only.
9. **Cancellation/recovery:** cancellable at boundaries; no partial artifact treated as valid; no
   definition mutation on failure/cancel; recovery = discard-derived-and-rebuild.
10. **Validation:** structural Tier-1 unchanged in Product; 0013 hardens to a build blocker in the
    Orchestrator without changing Product rules; build-time preconditions enforced as diagnostics.
11. **Engine reuse:** generation/instrumentation/build/execution/coverage/oracle used unchanged; no new
    Engine capability; no Engine redesign.

---

**Acceptance freezes this blueprint.** The P3 implementation survey and gated implementation reference it
without further technical redesign; a change to P3's technical approach is a change to this document, made
deliberately. It defines no code, APIs, classes, threading, or UI.
