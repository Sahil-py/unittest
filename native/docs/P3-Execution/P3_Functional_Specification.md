# P3 — Execution: Functional Specification

**Status: FROZEN once accepted. Purely functional — no classes, APIs, implementation, threading, or
engine internals.** Defines the functional contract for all future P3 work. Preserves every frozen
milestone (P0/P1/P2) and the Canonical Architecture. This is the first milestone where the Product
*actively drives* the Engine.

**The architectural clarification that governs everything below.** "Product drives the Engine" does
**not** mean Product calls the Engine. Product remains `Product → Core only` with no compile dependency
on the Engine. Driving is realized through a **Build Orchestrator** — a composition-root component
outside Product that depends on both Product and Engine (the build-direction analogue of the P1 Analysis
Adapter). The Orchestrator reads the environment's persisted **intent as data**, runs the Engine's
existing generation/build/execution/coverage capabilities, and returns **derived** results/diagnostics
that the Product **surfaces but never persists**. The user triggers actions on the Product; the intent
drives the build; the Orchestrator does the driving.

**What P3 reuses (functionally):** the Engine's test generation, execution backends, coverage
instrumentation, and oracle/verdict capabilities, plus the P2 CompilerConfiguration / CoverageConfiguration
and the P0/P1 definition (units, roles, stub decisions, search list) and test cases. **P3 introduces no
new engine capability** — it orchestrates existing ones from the environment's intent.

---

## 0. The mental model: what "Build" and "Execute" mean

- **Build** = turn the environment's **frozen intent** into a **runnable executable**. It resolves the
  compiler (machine-local), generates the test harness from the intent (units, roles, stub decisions),
  instruments the sources if coverage is requested, compiles, and links. Its product is a **built
  executable** (derived).
- **Execute** = **run the built executable** against the environment's **test cases**, producing
  **results** (per-test pass/fail plus oracle verdicts) and, if coverage was configured, **coverage
  data** (derived).

Build and Execute are **separate, ordered** actions: Execute requires a successful Build. Everything
Build and Execute produce is **derived** — never persisted as part of the environment definition.

---

## 1. Build workflow (user's perspective)

1. The user opens an environment whose intent is already specified (units + roles + stub decisions from
   P0/P1; compiler + coverage configuration from P2; test cases).
2. The user triggers **Build**.
3. The system resolves the compiler profile machine-locally, generates the harness, instruments (if
   coverage is requested), compiles, and links — surfacing progress and any diagnostics.
4. On success the environment is **Built**; a built executable exists (derived).
5. On failure the environment is **BuildFailed**; build diagnostics explain which stage failed; no valid
   executable exists.
6. Editing any build-affecting part of the definition marks the environment **Stale** (needs rebuild).

**Build consumes intent only.** It does not read prior derived state as authoritative; a build is a pure
function of the current definition + test-generation inputs + the resolved (machine-local) toolchain.

## 2. Build lifecycle (stages)

A build proceeds through ordered stages; each may fail, and failure stops the build with a well-defined
diagnostic (no silent partial success):

```
Resolve compiler  ->  Generate harness  ->  Instrument (if coverage)  ->  Compile  ->  Link  ->  Built
```

- **Resolve compiler** — map the environment's `CompilerConfiguration.profile` to a concrete
  machine-local toolchain (§8). Failure → BuildFailed (unresolvable/absent compiler).
- **Generate harness** — produce test-harness sources from the intent (units under test, roles, stub
  decisions). Failure → BuildFailed (generation error).
- **Instrument** — if `CoverageConfiguration.kind` ≠ None, instrument the sources for the selected kind,
  honouring exclusions. Skipped when kind = None.
- **Compile / Link** — compile the (possibly instrumented) sources with the resolved toolchain and the
  environment's flags/target, then link into an executable. Failure → BuildFailed (compile/link errors,
  normalized from the toolchain).

Each stage is **all-or-nothing**. A later stage never runs on a failed earlier stage.

## 3. Build states

| State | Meaning |
|---|---|
| **NotBuilt** | Never built, or a prior build was invalidated; no valid executable. |
| **Building** | A build is in progress. |
| **Built** | A valid executable exists and reflects the current definition. |
| **BuildFailed** | A build stage failed; diagnostics available; no valid executable. |
| **Stale** | The definition changed since the last successful build; a rebuild is required before results are trustworthy. |

The **built/dirty (Built vs Stale/NotBuilt) status** is a first-class, user-visible signal (roadmap P3).
It is **derived** (computed from whether a valid executable exists and matches the current definition),
never persisted as intent.

## 4. Execution lifecycle

Execute applies only to a **Built** environment:

1. The user triggers **Execute** (optionally a subset of test cases).
2. The system runs the built executable against the selected test cases, in isolation per test (a
   failing or hanging test does not corrupt the others).
3. Per test it records a **result** (passed / failed / crashed / timed out) and the **oracle verdict**
   (correctness decision).
4. If coverage was built in, it collects **coverage data** during the run (§9).
5. On completion, **results and coverage** are available as **runtime views** over the environment.

Execute against a non-Built environment is refused with a diagnostic (build first). Execute never
modifies the definition.

## 5. Execution states

| State | Meaning |
|---|---|
| **NotRun** | The environment has not been executed since its last build. |
| **Running** | Execution is in progress. |
| **Completed** | Execution finished; per-test results + verdicts (+ coverage) are available. Includes runs with failing/crashed/timed-out tests — those are *results*, not execution failures. |
| **Cancelled** | Execution was cancelled; partial results are marked incomplete, not authoritative. |
| **ExecutionError** | The executable could not be run at all (e.g. missing/invalid executable); a diagnostic explains why. |

A **failing test is a result, not an execution failure.** Execution "fails" only when the run itself
cannot proceed.

## 6. Build diagnostics

Build produces diagnostics for each failure mode, surfaced through the existing diagnostic model
(configuration category for setup problems; build/link categories for toolchain output, normalized to be
deterministic and machine-independent):

- **No/unresolvable compiler** — the environment names no profile, or a profile that cannot be resolved
  on this machine (§8). **Blocking** (build cannot proceed) — this is where P2's advisory "no compiler"
  (CDI-CONFIG-0013) hardens to a build-time Error.
- **Generation failure** — the harness could not be generated from the intent.
- **Instrumentation failure** — coverage instrumentation could not be applied.
- **Compilation errors** — from the toolchain, normalized.
- **Link errors** — from the linker, normalized.

Build diagnostics are **derived**, tied to the build attempt, and regenerated on the next build. They are
never persisted as intent.

## 7. Execution diagnostics

Execution produces diagnostics/results for:

- **Per-test outcome** — passed / failed / crashed / timed out (isolated per test).
- **Oracle verdict** — the correctness decision per test (and regression status where applicable).
- **Run-level errors** — the executable could not launch, or the run was cancelled.

These are **runtime evidence** — derived, tied to the run, never persisted as intent.

## 8. Machine-local compiler profile resolution

- The environment persists only a **profile name** (P2) — a portable reference, never a path.
- At **build time**, the Orchestrator resolves that name against a **machine-local profile registry**
  (the machine's installed compiler profiles) to obtain the concrete toolchain used to build. **The
  resolved path is derived and machine-local; it is never persisted** in the environment.
- **Resolution failure is a build diagnostic** (§6): if the named profile is not installed/resolvable on
  this machine, the build fails cleanly — never a silent mis-build with a wrong compiler.
- This is what replaces the historical global compiler seam: selection is per-environment (the profile
  name, portable), resolution is per-machine (the registry, local).

## 9. Coverage collection workflow

- If `CoverageConfiguration.kind` = **None** (the default), no instrumentation and no coverage data —
  Build/Execute proceed without coverage.
- If a kind is selected, Build **instruments** the sources for that kind (honouring exclusions) and links
  an instrumented executable; Execute **collects coverage data** during the run.
- **Coverage data is derived** — tied to the run, regenerable, never persisted as intent. It is a
  runtime view over the environment (the raw measured coverage), distinct from a **coverage report**
  (visualization/formatting), which is deferred (§15).

## 10. Generated artifact ownership

Every artifact Build and Execute produce is **derived and Engine/Orchestrator-owned**, never part of the
environment definition:

| Artifact | Ownership | Lifetime |
|---|---|---|
| Generated harness sources | derived | cached (regenerable); invalidated when the definition changes |
| Instrumented sources | derived | temporary/cached |
| Object files, build logs, scratch | derived | temporary |
| Built executable | derived | cached until Stale, then rebuilt |
| Coverage data | derived | runtime evidence (latest run) |
| Results + verdicts | derived | runtime evidence (latest run) |
| Resolved toolchain path | derived, machine-local | transient (per build) |
| Build/execution status | derived | computed |

The environment owns **intent only**. Nothing in the table above is a source of truth; all of it is
reproducible from the definition + machine-local resolution.

## 11. User interactions

| Interaction | Type | What the user sees |
|---|---|---|
| **Build** | user action | progress through the build stages; Built or BuildFailed + diagnostics |
| **Execute** (all / subset) | user action; requires Built | per-test results + oracle verdicts (+ coverage if configured) |
| **Cancel** | user action | a build or execution is cancelled cleanly (§13) |
| **View build status** | view | Built / Stale / NotBuilt / BuildFailed |
| **View execution status + results** | view | latest run's results/verdicts as runtime views |
| **View coverage data** | view | latest run's measured coverage (raw), if coverage was configured |

All interactions operate on **one environment**. Rich rendering, report generation, and coverage
*visualization* are deferred (§15) — P3 surfaces the data, not the presentation.

## 12. Validation behavior

- **Pre-build validation (structural, engine-independent)** — the existing Tier-1 rules (P0–P2) still
  apply; a definition with structural Errors is not built.
- **The P2 "no compiler" advisory hardens at build:** CDI-CONFIG-0013 is an advisory Warning in P2 (not
  yet buildable). In P3, attempting to **Build** an environment with no resolvable compiler is a
  **blocking build Error** — the environment is simply not buildable until a resolvable compiler is
  configured.
- **Build-time validation** — beyond structural checks, Build verifies the buildability preconditions
  (resolvable compiler, presence of at least one unit under test, presence of test cases to run for
  Execute). Failures are build/execution diagnostics, not persisted state.
- **Fact-aware (Tier-2)** validation remains optional and runs only when dependency facts are available
  (P1); P3 does not require it.

## 13. Error handling

- **Well-defined failure per stage** — every failure mode (resolution, generation, instrumentation,
  compile, link, run) produces a specific diagnostic; there is no silent partial success.
- **Generation succeeds but compilation fails** — the environment is **BuildFailed** at the compile
  stage; generated sources are **retained for diagnosis**; compile diagnostics are surfaced; **no
  executable is produced**; Execute is refused (nothing valid to run).
- **No compiler available** — Build cannot proceed; a blocking diagnostic (§6/§12); the environment stays
  NotBuilt/Stale.
- **Cancellation** — a Build or Execute may be **cancelled**. Cancellation is cooperative and leaves a
  **well-defined state**: no partial artifact is treated as a valid build; partial results are marked
  incomplete. The definition is never left inconsistent.
- **All-or-nothing at the definition boundary** — no build/run outcome ever mutates the persisted
  definition.

## 14. Persistence boundaries

| Category | Members | Persisted? |
|---|---|---|
| **User intent** | the environment definition (units, roles, stub decisions, search list, compiler config, coverage config) + test cases | **YES — the only source of truth** |
| **Derived (build)** | generated/instrumented sources, object files, built executable, resolved toolchain path | **No** — regenerable; may be cached, never intent |
| **Derived (run)** | results, oracle verdicts, coverage data, build/execution status | **No** — runtime evidence; may be cached (latest run) to support reopen-reuses-results; never intent, never a history (history deferred, §15) |

**What survives application restart:** only **persisted intent** (definition + test cases). Derived
build/run artifacts are **not authoritative** across restart — they may be retained as a derived cache so
a reopened environment can show its **built/dirty status and latest results** without re-running, but
they are invalidated whenever the definition changes and are always regenerable. **No derived artifact is
ever persisted as part of the environment definition.**

## 15. Deferred functionality (explicit)

Out of P3, per the task's non-goals and the roadmap:

- **Rich UI** and **coverage visualization** — later UI milestones. P3 surfaces results/coverage as
  runtime data, not rendered views.
- **Reports** (formatted coverage/traceability/certification output) — later.
- **Historical execution management** (multiple retained runs, trends, run comparison) — later. P3 keeps
  the **latest** run's derived results only.
- **Scheduling**, **multi-machine execution**, **cloud execution** — later. P3 builds/executes locally,
  on demand.
- **Project-level orchestration** (building/running many environments as a suite) — P5.

---

## Explicit answers to the required design questions

- **What does "Build" mean?** Resolve the compiler (machine-local), generate the harness from the intent,
  instrument if coverage is configured, compile, and link into a runnable executable. (§0, §2)
- **What does "Execute" mean?** Run the built executable against the environment's test cases, producing
  per-test results + oracle verdicts (+ coverage data if built in). (§0, §4)
- **What artifacts are generated?** Harness sources, instrumented sources, object files, the executable,
  coverage data, results/verdicts, build/run logs, the resolved toolchain path, status. (§10)
- **Which artifacts are temporary?** Object files, build logs, scratch, the resolved toolchain path
  (per build). (§10)
- **Which artifacts are cached?** Generated sources and the built executable (kept until Stale to avoid
  needless rebuilds); the latest run's results/coverage (to support reopen-reuses-results). (§10, §14)
- **Which artifacts are persisted?** **None of the derived artifacts.** Only user intent (the definition
  + test cases) is persisted. (§14)
- **How are compiler profiles resolved?** By name, at build time, against a machine-local profile
  registry → a concrete toolchain; the path is derived and machine-local, never persisted. (§8)
- **What happens if no compiler is available?** Build cannot proceed; a blocking build diagnostic (P2's
  0013 advisory hardened to a build Error); the environment stays unbuilt. (§6, §12)
- **What happens if generation succeeds but compilation fails?** BuildFailed at compile; generated
  sources retained for diagnosis; compile diagnostics surfaced; no executable; Execute refused. (§13)
- **Can builds be cancelled?** Yes — cooperatively, leaving a well-defined state; no partial artifact is
  treated as valid. (§13)
- **Can multiple environments build simultaneously?** Functionally, each environment's build/execute is
  **independent** and may proceed independently; P3 makes no scheduling guarantee and enforces no
  cross-environment serialization (scheduling is deferred). Within one environment, Execute requires a
  prior successful Build. (§4, §15)
- **What survives application restart?** Only persisted intent (definition + test cases). Derived
  artifacts may be cached (latest build/results) but are non-authoritative, invalidated on definition
  change, and always regenerable. (§14)
- **What is considered user intent?** The environment definition (units, roles, stub decisions, search
  list, compiler config, coverage config) and test cases. (§14)
- **What is considered derived state?** Everything Build and Execute produce — generated/instrumented
  sources, executable, results, verdicts, coverage data, resolved toolchain path, build/run status. (§14)

---

## Architectural guardrails P3 must preserve

1. **`Product → Core only`; the Engine stays isolated.** Product drives the build only through the
   out-of-Product Build Orchestrator; no `Product → Engine` compile dependency.
2. **Product persists only user intent.** Derived artifacts (generated sources, executables, coverage
   reports, results) are never persisted as part of the definition.
3. **Toolchain paths remain machine-local** (resolved at build, never persisted).
4. **Coverage reports, generated sources, and executable binaries remain derived.**
5. **Reuse the Engine unchanged** — P3 orchestrates existing generation/build/execution/coverage; it adds
   no new engine capability.

---

**Acceptance turns this document frozen.** It is the functional contract for all future P3 work
(technical design, implementation survey, gated implementation, release review) — sequenced exactly as
P0, P1, and P2 were. A change to P3's functionality is a change to this document, made deliberately. No
classes, APIs, or implementation are defined here.
