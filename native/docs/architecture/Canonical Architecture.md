# CanDoIt — Canonical Architecture

**Status: AUTHORITATIVE.** This is the single reference architecture for CanDoIt as a product. It
supersedes the recommendation in `../vectorcast-research/Recommended Architecture.md` by promoting it
to canon. Future milestones reference this document; changing it is an explicit architectural decision,
not a side effect of implementation.

**Scope.** Architecture only — objects, relationships, and boundaries. No classes, no APIs, no
implementation. Companion documents: *Product Object Model.md* (Task 2), *Engine Responsibilities.md*
(Tasks 1, 5), *Product Workflow.md* (Task 4), *Future Roadmap.md* (Task 6), *Architecture Risks.md*
(Task 7).

**Source of truth for design decisions.** The nine VectorCAST research documents in
`../vectorcast-research/`. Their central finding governs this architecture: *a test tool is organised
top-down around a declarative Environment that is the SCM source-of-truth, and everything buildable is
regenerated from it.* CanDoIt already has the engine; this architecture defines the product layer above
it.

---

## 1. The governing principle

**CanDoIt = a stable engine of reusable services + a declarative product layer that configures them.**

- The **engine** answers *"what is true about this code, and how do I turn a test definition into a
  running, measured result?"* It is analysis + generation + execution + coverage + oracles + reporting.
  It is considered **frozen** (Task 1).
- The **product layer** answers *"what does the user want tested, how isolated, built how, measured
  how?"* It is a small, declarative, persisted definition — the **Environment** — plus the objects
  that group and configure it.

Everything the engine can reproduce is **generated** and never persisted as truth. Everything the user
decides is **persisted** and never regenerated. This single split (Task 3) is the backbone of the whole
architecture.

## 2. The three-layer model

```
┌─────────────────────────────────────────────────────────────────────┐
│ PRODUCT LAYER  (declarative, persisted, user-editable)               │
│   TestProject → TestEnvironment → { CompilerConfig, SearchList,      │
│   UnitRoles, StubDecisions, CoverageConfig, ExecutionConfig,         │
│   UserCode, TestSuite → TestCase }                                    │
│   The SCM source-of-truth. Small. Diffable. Reproducible.            │
└───────────────▲───────────────────────────────────┬─────────────────┘
                │ configures                          │ regenerates
                │                                      ▼
┌───────────────┴───────────────────────────────────────────────────┐
│ ENGINE LAYER  (reusable services — FROZEN)                          │
│   Frontend · Semantic · Analysis · Dependency/Closure · Knowledge   │
│   · Fixture · Strategy · TestGen · Generation · Execution ·         │
│   Coverage · Oracle/Verify · Reporting                              │
│   Pure functions of their inputs. Own no user intent.               │
└───────────────┬───────────────────────────────────────────────────┘
                │ produces
                ▼
┌───────────────────────────────────────────────────────────────────┐
│ DERIVED / RUNTIME LAYER  (regenerated, disposable)                  │
│   parse DB · dependency graph · harness sources · executable ·      │
│   coverage data · results · reports · build markers                 │
│   Never a source of truth. Rebuildable from the product layer.      │
└───────────────────────────────────────────────────────────────────┘
```

**Rule (non-negotiable):** arrows point down for *configuration/regeneration* and up for *nothing*. The
derived layer never writes back into the product layer. The engine never stores user intent.

## 3. The primary product object: TestEnvironment

**The Environment is the atomic testable unit and the centre of the product.** (Directly from the
VectorCAST finding; see *VectorCAST Architecture.md*.) A `TestEnvironment` is the declarative definition
of one test harness:

```
TestEnvironment                      (persisted; the ".env + CCAST_.CFG" analogue)
  identity          name, path, owning project (optional)
  CompilerConfig    toolchain, flags, target type model      (per-environment)
  SearchList        source dirs + include paths + defines
  Units[]           { file, role ∈ UUT | StubbedDependent | DontStub }
  StubDecisions[]   per-unit stub + per-function SBF + UUT-internal stub
  CoverageConfig    kind + exclusions
  ExecutionConfig   host/target, timeout, run options
  UserCode[]        custom stub / setup blocks
  TestSuites[]      → TestCase[]     (reuse the existing versioned TestCase model)
```

Four independent configuration axes meet here — *what* is tested (Units), *how isolated* (StubDecisions),
*how built* (CompilerConfig + SearchList), *how measured* (CoverageConfig). Each is separately editable;
each edit marks the environment as needing regeneration.

**Naming discipline (carried from the Compatibility Report, Risk R4):** the product-level
`TestEnvironment` is **not** the existing engine `Environment` subsystem (which constructs fixtures/
objects). They share a word, not a scope. This document always means the product object unless it says
"Environment subsystem." The fixture subsystem is one *service the engine offers*, not the product
Environment.

## 4. Ownership boundaries

| Concern | Owner | Not owned by |
|---|---|---|
| User intent (what/how-isolated/how-built/how-measured) | **Product layer** (TestEnvironment) | never the engine |
| Facts about the code (symbols, calls, dependencies, coverage-ability) | **Engine** (Analysis) | never the product layer |
| Turning a definition into a harness | **Engine** (Generation) | never the product layer |
| Running and measuring | **Engine** (Execution, Coverage) | never the product layer |
| Correctness decision | **Engine** (Oracle) | never Reporting |
| Presenting results/evidence | **Engine** (Reporting) | never Execution |
| Grouping/orchestrating environments | **Product layer** (TestProject) | never a single Environment |

**Single-writer rule:** each piece of state has exactly one owner that may write it. The Dependency View
edits *StubDecisions* (product layer); Analysis produces the *dependency graph* (derived) and never the
decisions. A policy (RDL2 `LinkagePolicy`) may *propose* a default StubDecisions set, but the persisted
decisions are owned by the Environment, not the policy.

## 5. Persistence, generation, derivation, runtime (Task 3)

Four categories. Membership is decided by one test: *"can the engine reproduce it deterministically from
the product layer?"* If yes → it is **not** persisted.

| Category | Definition | Members | Source of truth? |
|---|---|---|---|
| **Persistent** | User intent + human-authored data. Under SCM. | TestProject, TestEnvironment definition (compiler, search list, unit roles, stub decisions, coverage kind, execution options), UserCode, TestCases | **YES — the only source of truth** |
| **Generated** | Deterministically produced from the persistent layer by the engine. | harness sources, built executable, prototype/generated stub bodies | No — rebuildable |
| **Derived** | Facts computed from source + definition; a cache, not intent. | parse/semantic DB, call graph, **dependency graph & real/stub classification**, closure | No — recomputable |
| **Runtime** | Produced by execution; transient evidence. | results, coverage data, build/run logs, reports, build-status markers | No — re-runnable |

**The load-bearing rule (Task 3):** *nothing generated, derived, or runtime may become a source of
truth.* Concretely — the dependency graph is **derived**, never persisted as intent; the harness is
**generated**, never hand-edited in place; results are **runtime**, never treated as the definition. This
is exactly VectorCAST's discipline (`.env` is truth; `UNITDATA.VCD`, harness, coverage are derived) and it
is what makes environments diffable and forward-portable.

## 6. Generation boundary

**One direction, one function.** `Generation( TestEnvironment definition + code + engine facts ) → harness`.

- The generator is a **pure function** of the persisted definition plus derived facts. RDL2 already
  proved CanDoIt's generator is byte-deterministic (372/372 harnesses identical across a no-op change);
  this architecture makes that a *requirement*, not a happy accident.
- Generation **consumes** decisions; it never **makes** them. If a stub is emitted, it is because
  StubDecisions said so — Generation does not decide isolation.
- Regeneration is the only way changed intent reaches the harness. There is no in-place patching of
  generated artifacts.

## 7. Relationship to the frozen engine (Task 1 summary)

The engine subsystems (detailed in *Engine Responsibilities.md*) are **reusable services with stable
contracts**. The product layer treats them as black boxes with typed inputs/outputs:

- It hands **facts requests** to Analysis and gets back a dependency graph + classification.
- It hands the **definition** to Generation and gets back a harness.
- It hands the **harness** to Execution and gets back results + coverage.
- It hands **results** to Oracle/Reporting and gets back verdicts + evidence.

The product layer never reaches *inside* a subsystem. UI never binds to analysis internals (Risk R5). The
only coupling is through each service's declared input/output.

## 8. What this architecture deliberately keeps from CanDoIt

CanDoIt's engine is ahead of VectorCAST in several places, and this architecture preserves those as
first-class engine capabilities the product layer can surface:

- **Fact-derived dependency closure with per-edge explainability** (RDL1) — enables a Dependency View
  that answers *"why is this here"*, which VectorCAST's view does not.
- **Versioned TestCase model with migration** (M10) — the TestSuite/TestCase axis reuses this directly;
  no `.tst` format copy is required.
- **Rich oracle model** (M11: golden/user/spec, regression ≠ correctness).
- **Strategy/expansion/minimization auto-gen pipeline** (M8/M9/M14/M15).
- **Pluggable execution backends** (M17: Host-MSVC/GCC/TASKING).

These are engine strengths; the product layer exposes them through the Environment without redesigning
them.

## 9. What this architecture deliberately defers

- **Multi-environment Project orchestration** (compiler × testsuite × environment matrix) is real but not
  required for single-environment parity — deferred (Roadmap P2).
- **Closure linkage as a default** is rejected: the default is **isolation-first** (UUT real, dependents
  stubbed), matching VectorCAST and ADR-027's own measured recommendation. Closure linkage remains an
  opt-in overlay.
- **Improvements over VectorCAST** (impact estimation, recommendations, health checks) are optional
  overlays that must not alter the familiar primary workflow.

## 10. Stability contract

This document is intended to be stable enough that implementation milestones reference it without further
architectural redesign. A future milestone may add objects *within* these boundaries; it may not:

- move a source of truth into the generated/derived/runtime layers,
- give a second owner write access to owned state,
- let Generation make isolation decisions,
- couple the UI to engine internals,
- overload the existing fixture `Environment` subsystem with product-Environment responsibilities.

Any change to the above five is a change to *this* document, made deliberately.
