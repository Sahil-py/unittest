# P3 — Implementation Survey (investigation)

**Status: investigation only. No code.** Surveys the existing codebase to determine how it supports the
frozen P3 Functional Specification + Technical Design, to maximize reuse and expose risk before any
implementation. Conforms to the frozen inputs; proposes no code, no engine/Product change, no
speculative refactor. Every finding references real source read for this survey.

**Headline.** The Engine already contains **most of the primitives P3 needs** — harness generation,
coverage instrumentation, a per-test process runner, toolchain discovery, execution backends, and oracle
verdicts. But there are **two structural gaps** between the frozen P3 design and the existing code that
warrant a decision before staging (see Recommendation): (1) the Engine's execution backend **fuses
build+run** and exposes **no separate build**, and (2) the Engine's generation **does not consume Product
stub decisions/roles**, which the P3 spec requires the harness to be generated from. Neither is an
architecture violation; both are integration-approach questions.

---

## Survey of existing capabilities (goals 1–15)

| # | Capability | Current implementation | Location | Ownership | Reuse | Required changes | Risk |
|---|---|---|---|---|---|---|---|
| 1 | **Build pipeline** | `IExecutionBackend::run(harness_source)` **fuses** compile+link+run in one call; returns `ExecutionResult{compiled, status, compile_log, stdout_text}`. No separate build/link stage exposed. | `TestModel/…/execution_backend.h`; `TestModel/src/host_backend.cpp`; `Execution/…/gcc_backend.h` | Engine (M17) | **Partial** — the compile/link *logic* exists; a separate "build → cached exe" entry does **not** | Orchestrator must **compose** generate+compile+link itself (no engine change) — the largest new piece | **High** (fused-run vs separate-Build — see §Blocking) |
| 2 | **Test-generation pipeline** | `harness_generator.h` (M7) + `renderer.h` (M10) render a compilable harness; ABI `cdi_project_get_test_harness`. Driven by **engine analysis + a CUT**, not by Product intent. | `Generation/…`, `TestModel/…/renderer.h`, ABI | Engine (M7/M10) | **Yes** for the mechanics; **gap** for consuming Product roles/stub-decisions | Orchestrator must translate Product intent → generation inputs (new); generation itself unchanged | **High** (stub-decisions→generation gap) |
| 3 | **Execution pipeline** | Per-test isolation exists (E2/E3): the harness `main(argc,argv)` runs one test by index; the backend spawns a process per test with a per-test deadline; `BackendManager` adds discovery/select/retries/cancellation/timeout + a diagnostics log. | `TestModel/src/proc.cpp` (`run_process_timeout`, `SetErrorMode` WER suppression); `Execution/…/backend_manager.h` | Engine (M17) | **Yes** — the per-test process runner is directly reusable | Orchestrator runs the **cached** exe per test via this runner | Med |
| 4 | **Coverage instrumentation** | `Instrumentor::instrument(cut_source, …)` → instrumented source + placed-points plan; plain-C probes survive the build. Kinds: Statement/Branch/Decision/Condition/MC-DC. | `Coverage/…/instrumentor.h` (M13) | Engine (M13) | **Yes** — direct reuse; Orchestrator selects kind + exclusions | Orchestrator invokes it in the build (conditional on coverage kind) | Med |
| 5 | **Coverage collection** | Probes emit during the run; a coverage model records placed points. | `Coverage/…/coverage_model.h` | Engine (M13) | **Yes** — collect from run output | Orchestrator gathers coverage from the instrumented run | Med |
| 6 | **BackendConfig model** | `BackendConfig{compiler_path, extra_flags, vcvars_path, working_dir}`; `ExecutionConfig{timeout, working_dir}`; `BackendDescriptor`. | `Execution/…/execution_config.h` | Engine (M17) | **Reference** (engine type; Product may not use it) | Orchestrator maps Product CompilerConfiguration → BackendConfig (§BackendConfig survey) | Med |
| 7 | **Compiler resolution** | Backends **discover** a toolchain (env `CDI_GCC`, then `g++/gcc/clang/cc` on PATH, then a cross-gcc; host-msvc via vcvars). No **named-profile registry**. | `gcc_backend`, `host_backend` | Engine | **Partial** — discovery exists; a name→profile registry does **not** | Orchestrator adds a machine-local **profile registry** mapping profile name → discovered toolchain | Med |
| 8 | **Diagnostic system** | Core `DiagnosticSink` (severity/category/deterministic ordering + path normalization); `ExecutionResult.compile_log/error_detail`; `BackendManager.log()`. | `Core/…/diagnostic.h`; execution results | Core/Engine | **Yes** — one diagnostic model, reuse | Orchestrator normalizes toolchain output into diagnostics | Med |
| 9 | **Artifact management** | Backends write to a per-run `working_dir` (harness.c, harness.exe, compile.log, run.log) — **transient scratch, no caching/lifecycle**. | `host_backend.cpp`, `gcc_backend` | Engine (transient) | **Pattern only** | Orchestrator owns a **derived store** with lifecycle (new) | Med |
| 10 | **Cache management** | **None.** No build cache, no signature/fingerprint, no invalidation, no reuse across runs (grep of Execution/TestModel/Generation/Coverage → empty). | — | — | **None — entirely new** | Orchestrator builds a derived cache keyed to a build-affecting signature (new) | **High** (cache correctness) |
| 11 | **Lifecycle / state** | No build/execution **state machine** — backends return a one-shot `ExecutionResult`. Product has environment dirty state (session), unrelated to build state. | `EnvironmentSession` (Product, dirty only) | Product/Engine | **Partial** — dirty exists; build/exec state does not | Orchestrator owns the Build + Execution state models (new) | Med |
| 12 | **Validation integration** | Product Tier-1/Tier-2 validation (P0–P2), incl. 0013 "no compiler" advisory. | `test_environment_validation.cpp` | Product | **Yes** — reuse pre-build; 0013 hardens **in the Orchestrator** | Orchestrator treats unresolved compiler as a build blocker without changing Product rules | Low |
| 13 | **Logging** | `compile.log`/`run.log` (backends); `BackendManager.log()` (ordered discovery/attempt trail). | backends, manager | Engine | **Yes** — raw logs reusable as derived logs | Orchestrator retains per-attempt logs (transient) | Low |
| 14 | **Composition root** | Native `EngineCli`; the P1 **Analysis Adapter** (`cdi::adapter`, depends on Product+TestModel); the managed app. | `EngineCli/`, `ProductAdapter/`, `can_do_it/` | outside Product | **Pattern** — the P1 adapter is the exact precedent | The Build Orchestrator is a **new** composition-root module like the adapter, build-direction | Med |
| 15 | **Extension points** | `BackendManager.register_backend`; `IExecutionBackend` (capabilities); `ITranslationUnitProvider` (compiler seam). | Execution/Engine | Engine | **Yes** — register/select by capability | Orchestrator selects a backend/toolchain by capability + profile | Low |

---

## Build Orchestrator survey

- **Where it should live:** a **new composition-root module outside Product**, mirroring the P1 Analysis
  Adapter (`ProductAdapter/`, `cdi::adapter`). Suggested: a `BuildOrchestrator/` module (`cdi::build`),
  depending on Product (read intent) + Engine (Generation/Coverage/Execution/TestModel). **Not in
  Product.**
- **Closest existing component:** the **P1 Analysis Adapter** — same shape (reads Product intent,
  translates to engine inputs, returns derived data), in the build direction. `BackendManager` (M17) is
  the closest *engine* orchestrator but operates on the fused run-a-harness flow.
- **Responsibilities that already exist (reuse):** harness generation, coverage instrumentation, per-test
  process execution, toolchain discovery, oracle verdicts, diagnostic aggregation/normalization, backend
  selection.
- **Responsibilities genuinely new (the Orchestrator builds these):** the **derived cache** + build-
  affecting **signature** + invalidation/revalidation; the **Build and Execution state models**; the
  **machine-local profile registry**; the **Product-intent → generation/BackendConfig translation**;
  **separate Build vs Execute** with a cached executable; the **built/dirty status**.
- **Responsibilities that must stay in the Engine:** the actual generation, instrumentation, compilation,
  linking, per-test running, and verdict computation. The Orchestrator **coordinates**; it does not
  re-implement the Engine's algorithms (though it must compose the compile/link/run *steps*, see
  Blocking).
- **Responsibilities that belong only to the Orchestrator:** everything derived-artifact-lifecycle,
  state, caching, resolution, and Product↔Engine translation.

---

## Artifact survey (per Technical Design §4)

| Artifact | Exists today? | Where | Created how | Destroyed how | Reusable? |
|---|---|---|---|---|---|
| Resolved toolchain (build config) | Partial | backends discover a compiler | discovery on construction | n/a | Discovery reusable; the **registry + resolution** is new |
| Generated harness sources | Yes (content) | M7/M10 render | `harness_generator`/`renderer` | transient scratch today | Generation reusable; **caching** is new |
| Instrumented sources | Yes (content) | M13 `Instrumentor` | `instrument(...)` | transient | Reusable; caching new |
| Object files | Yes (transient) | backend working_dir | backend compile | after run (implicitly) | Pattern reusable; explicit lifecycle new |
| Built executable | Yes (transient) | backend working_dir (`harness.exe`) | backend compile+link (inside `run`) | overwritten next run | Exists but **not cached/separable** — the core gap |
| Coverage data | Partial | M13 model + run output | probes during run | transient | Reusable; collection wiring new |
| Results + verdicts | Yes | oracle + `ExecutionResult` | run + oracle | per run | Reusable |
| Build/exec logs | Yes | compile.log/run.log, manager log | backend/manager | transient | Reusable |
| Build/exec status | **No** | — | — | — | **New** (Orchestrator state) |
| Build/exec diagnostics | Partial | ExecutionResult/DiagnosticSink | run/manager | per attempt | Reusable (aggregation new) |

**Conclusion:** every artifact's *content* has an existing producer; what is missing across the board is
**lifecycle ownership, caching, and state** — all Orchestrator-new, none requiring engine change.

---

## BackendConfig survey (CompilerConfiguration → BackendConfig)

Mapping (translation lives in the Orchestrator; **BackendConfig is not changed**):

| Product `CompilerConfiguration` | → | Engine `BackendConfig` | Notes |
|---|---|---|---|
| `profile` (name) | resolve via machine-local registry | `compiler_path` | name → concrete toolchain; path is derived, machine-local, never persisted |
| `flags` | direct | `extra_flags` | per-environment compiler flags |
| `target` (word sizes, dialect) | translate to flags | *(folded into `extra_flags`)` | **BackendConfig has no target field** → target model must map to compiler flags |
| — (host-msvc toolchain) | machine-local | `vcvars_path` | machine-local, from the registry, not from Product |
| — (derived store) | Orchestrator | `working_dir` | the Orchestrator's derived location |
| `CoverageConfiguration.kind/exclusions` | — | **not in BackendConfig** | coverage is the separate M13 instrumentation stage, not a build-config field |

**Missing concepts in BackendConfig (do not change it):** no profile name (it is already-resolved), no
target model (target → flags), no coverage (separate stage). These are correctly *absent* — the
Orchestrator bridges them. No BackendConfig change is required or proposed.

---

## Cache survey

**No build/execution cache infrastructure exists** (verified: no signature/fingerprint/invalidation in
Execution/TestModel/Generation/Coverage). Backends use a transient per-run working directory with no
reuse. Therefore:

- **Generated sources, executables, coverage data, results** — **no cache today**; all are transient
  scratch overwritten each run.
- The Technical Design's derived cache (signature-keyed, invalidated on build-affecting change,
  revalidated on restart) is **entirely new Orchestrator work**. This is documented explicitly as a
  net-new component with no reusable base.

---

## Blocking / structural findings (the two that drive the recommendation)

**Finding A — the Engine fuses build+run; P3 requires them separate.** `IExecutionBackend::run(harness)`
compiles+links+runs in one call and rebuilds each time (host_backend runs a `cl … /Fe:harness.exe` then
`harness.exe` in one script; gcc_backend compiles once then spawns per-test but still inside `run`). P3's
frozen contract requires **separate Build (produce+cache an executable) and Execute (run the cached
exe)**. Under the frozen rule "Do NOT modify Engine," the only in-scope realization is: the Orchestrator
**composes finer primitives** — generation (M7) + instrumentation (M13) + a compile/link invocation
(reusing the resolved toolchain) + the per-test process runner (`proc.cpp`) + oracle (M11) — rather than
using the fused `run()`. This is viable and preserves all rules, but it **duplicates the compile/link/run
composition** the backends already perform, and it is the **largest new component**. *Decision needed:*
confirm the composed approach (accept the duplication) — or, if the team is willing to revisit "no engine
change," a minimal additive build-only entry point would remove the duplication. The frozen rule forbids
the latter, so the composed approach is the default.

**Finding B — generation does not consume Product stub decisions/roles.** The P3 spec says the harness is
"generated from the intent (units, roles, stub decisions)." But the Engine's generation is driven by
analysis + a CUT, and the Product's stub decisions/roles (P1) were, per ADR-027 (RDL2), **analysis-only —
explicitly not wired into the build**. So "build honours the user's isolation decisions" requires **new
translation** from Product stub-decisions/roles into the generation stub policy — wiring that does not
exist. *Decision needed:* does P3 wire Product isolation intent into generation now (larger Orchestrator
+ a generation-input translation), or does P3's first cut build with the engine's default stub policy and
defer honouring stub decisions? The frozen spec implies the former; the code supports only the latter
today.

Neither finding is an architecture *violation* (Product→Core holds; no engine change is proposed); both
are **integration-approach decisions** that materially size the two largest Orchestrator components.

---

## Recommended implementation stages

Each stage is a new module (Orchestrator) + tests; no Product/Engine change; each compiles independently
and carries near-zero regression risk (additive).

- **Stage 1 — Orchestrator skeleton + profile registry + resolution.** New `BuildOrchestrator` module
  (outside Product, depends on Product+Engine); machine-local profile registry; `CompilerConfiguration →
  BackendConfig` translation + resolution; 0013-hardening at resolve. *Test:* resolution success/failure;
  no path persisted; Product→Core intact.
- **Stage 2 — Build pipeline (no coverage).** Generate harness from intent (incl. the Finding-B decision
  on stub-decisions) → compile+link (composed) → cached executable + build-affecting signature. Build
  state model. Build diagnostics (normalized). *Test:* Built/BuildFailed transitions; generation-ok +
  compile-fail path; cache freshness.
- **Stage 3 — Coverage in the build.** Conditional instrumentation (M13) by kind + exclusions →
  instrumented executable. *Test:* None vs a kind; instrumented build.
- **Stage 4 — Execute pipeline.** Run the cached exe per test (proc runner) → oracle verdicts → results.
  Execution state model. *Test:* Completed with mixed pass/fail/crash/timeout; ExecutionError; requires-
  Built gating.
- **Stage 5 — Coverage collection.** Collect coverage data during the instrumented run. *Test:* coverage
  data present for an instrumented run, absent for None.
- **Stage 6 — Cache invalidation + status + restart.** Build-affecting signature invalidation; Stale on
  definition change; built/dirty status; restart revalidation; delete-derived-and-rebuild reproduces
  results. *Test:* Stale on each build-affecting field; stale cache discarded on reopen.

**Order rationale:** resolution first (gates everything), build before execute (spec-mandated
separation), coverage layered onto each, cache/state last (it observes the whole pipeline).

## Expected regression impact

**Low.** P3 is a **new composition-root module** plus tests; it changes **no Product code, no Engine
code, no persistence, no validation rules**. Existing P0/P1/P2 and engine tests are unaffected. The only
way regression risk rises is if honouring stub decisions (Finding B) is (incorrectly) implemented by
editing generation — which is out of scope and must be done by translation instead.

## Blocking issues

No hard blockers (no architecture violation, no missing primitive that cannot be composed). **Two design
clarifications** (Findings A and B) should be resolved before Stages 2 and (for B) the harness-generation
step, because they size the two largest components and determine whether P3 "honours isolation intent" or
defers it.

## Recommendation — **B — Design clarification required**

**Justification.** The codebase strongly supports P3 by reuse: generation, instrumentation, the per-test
runner, toolchain discovery, oracle, and diagnostics all exist and compose cleanly, and the Orchestrator
has a proven precedent (the P1 Analysis Adapter). No architecture issue exists (Product→Core and Engine
isolation hold; no engine/Product change is required) — so this is **not C**. But two structural mismatches
between the frozen P3 design and the existing code — the **fused build+run** vs required separate
Build/Execute (Finding A), and **generation not consuming Product stub decisions/roles** (Finding B) — are
integration-approach decisions that materially shape the two largest new components. Confirming them (the
composed-primitives approach for A; wire-now-or-defer for B) before staging is prudent, so this is
**B rather than A**. Both are resolvable within the frozen rules; neither requires touching Engine or
Product. With those two decisions recorded, P3 is ready for the staged plan above.

---

**This is the final investigation artifact before implementation.** With Findings A and B decided, the
gated implementation may begin at Stage 1, with the full test suite as the standing regression gate.
