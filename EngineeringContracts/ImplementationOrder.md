# Implementation Order

The sequence in which the 23 modules should be built, derived from `ModuleDependencyMatrix.md`. It is designed so that **ten teams can work in parallel** with the fewest possible blocking handoffs.

**The governing principle:** build the **leaves** first (they unblock everyone), then the **spine** (import→parse→model), then the **branches** (which parallelize widely).

---

## 1. Waves

### Wave 0 — Foundations *(blocks everything; must be first)*
| Module | Team | Why first |
|---|---|---|
| **L0 Contracts** (entities, DTOs, `EntityId`, `SourceSpan`, `Ref<>`, `ArtifactRef`) | Core | **Everyone** depends on it. Freeze it early — changes here rebuild the world. |
| **`IGraphTraversal`** (ADR-011) | Core | Small, but **8+ modules** need it. Cheap to build, catastrophic to retrofit. |
| **`IDiagnosticService`** (ADR-008) | Core | **No module can report a failure until this exists.** Every contract's error path depends on it. |
| **`IProjectKnowledgeModel`** (ADR-003/006) | Data | The data plane. Second-highest fan-in. |
| **`IPluginManager`** (ADR-005) | Core | Registries that `ICompilerProfileManager` and the adapters need. |
| **`ICompilerProfileManager`** (ADR-001/010) | Compiler | Nothing compiler-aware works without it. A **leaf** — no pipeline deps. |

> **Wave 0 is the critical path.** Staff it first and heaviest. Everything else waits on it.
> **Exit gate:** L0 frozen; a `Diagnostic` can be raised, normalized, and persisted; a `CompilerProfile` (TASKING KB v1.1, incl. `layout_rules.json`) loads and validates; the DB can commit a revision atomically.

### Wave 1 — Intake *(the front door)*
| Module | Team | Depends on |
|---|---|---|
| **`IProjectScanner`** (ADR-009) | Import | W0 |
| **`ICompilerDetector`** | Compiler | W0 |

**Exit gate:** a real project (Make/CMake/`compile_commands.json`/TASKING) imports into `File` + `BuildConfiguration` (with **per-file `CompileCommand`s**), and the right `CompilerProfile` is pinned.

### Wave 2 — Frontend *(the compiler-blind spine — strictly sequential internally)*
| Module | Team | Depends on |
|---|---|---|
| **`ISourceResolver`** (ADR-009) | Frontend | W0, W1 |
| **`ILexer`** (ADR-002) | Frontend | W0 |
| **`IParser`** (ADR-002/003) | Frontend | Lexer |
| **`ISemanticResolver`** (**ADR-010**) | Frontend | Parser + **`ILayoutStrategy`** |

> ⚠️ **`ISemanticResolver` needs an `ILayoutStrategy` to exist.** Build the built-in **`StandardCLayout`** in Wave 0/1 so the resolver is never blocked, and the compiler team can deliver `TriCoreRecordLayout` in parallel.

**Exit gate:** a TU parses and lowers to `Symbol`/`Type`/`Function`/`CallSite`/`Reference`, with **struct layout produced by a strategy** — and the parser contains **zero** compiler names.

### Wave 3 — Analysis *(unblocks all generators)*
| Module | Team | Depends on |
|---|---|---|
| **`ICallGraphAnalyzer`** (ADR-011) | Analysis | W0, W2 |
| **`IDependencyAnalyzer`** | Analysis | CallGraph |
| **`IInterfaceAnalyzer`** | Analysis | both above |

**Exit gate:** selecting a UUT yields a `TestEnvironment` with a computed interface and a **classified `Dependency` set** — and it **terminates on recursive code**.

### Wave 4 — Generation + Toolchain *(the big parallel wave — 5 teams at once)*
| Module | Team | Depends on |
|---|---|---|
| **`IStubGenerator`** | Gen-A | W3 + `IEmitDialect` |
| **`IDriverGenerator`** | Gen-B | W3 + Stub + `IEmitDialect` |
| **`ISkeletonGenerator`** | Gen-C | W3 |
| **`ICompilerAdapter`** (plugin) | Compiler | W0 |
| **`ILinkerAdapter`** (plugin) | Compiler | W0 |

> **`ISkeletonGenerator` and the adapters have no dependency on each other or on the other generators** — three fully independent tracks.

**Exit gate:** stubs + driver + skeletons generate for a real UUT; the TASKING adapters compile and link something.

### Wave 5 — Build & Run
| Module | Team | Depends on |
|---|---|---|
| **`ITestEnvironmentBuilder`** | Build | W4 (generators + adapters) |
| **`ITestRunner`** | Runtime | Builder + `ITargetLauncher` (host) |

**Exit gate:** 🎯 **The first green test.** A UUT builds, runs on the host, and produces a `TestExecution` with a correct verdict. *This is the product's first real milestone.*

### Wave 6 — Evidence
| Module | Team | Depends on |
|---|---|---|
| **`ICoverageProvider`** | Coverage | W5 |
| **`IReportGenerator`** | Reports | W5 (+ Coverage) |

**Exit gate:** coverage measured and mapped to source; an HTML + JUnit report renders **deterministically**.

### Wave 7 — Optional side-car *(deliberately last)*
| Module | Team | Depends on |
|---|---|---|
| **`IAIProvider`** (ADR-004) | AI | Everything (read-only) |

> **AI is last by design, not by accident.** Building it last **proves** the product works without it. If any earlier module turns out to need AI, ADR-004 has been violated — stop and escalate.

---

## 2. Critical path

```
L0 Contracts → IDiagnosticService → IProjectKnowledgeModel
     → IProjectScanner → ISourceResolver → ILexer → IParser → ISemanticResolver
     → ICallGraphAnalyzer → IInterfaceAnalyzer
     → IStubGenerator → IDriverGenerator
     → ITestEnvironmentBuilder → ITestRunner        🎯 first green test
     → ICoverageProvider → IReportGenerator
```
Everything **off** this path (Detector, PluginManager, Skeleton, adapters, AI) can proceed in parallel. Protect the critical path: a slip in Wave 0 or Wave 2 slips everything.

---

## 3. Ten-team parallel assignment

| Team | Owns | Starts |
|---|---|---|
| 1 · **Core** | L0 Contracts, `IGraphTraversal`, `IPluginManager` | W0 |
| 2 · **Data** | `IProjectKnowledgeModel`, `IDiagnosticService` | W0 |
| 3 · **Compiler** | `ICompilerProfileManager`, `ICompilerDetector`, `ICompilerAdapter`, `ILinkerAdapter`, `StandardCLayout` + `TriCoreRecordLayout` | W0 |
| 4 · **Import** | `IProjectScanner` | W1 |
| 5 · **Frontend-A** | `ISourceResolver`, `ILexer` | W2 |
| 6 · **Frontend-B** | `IParser`, `ISemanticResolver` | W2 |
| 7 · **Analysis** | `ICallGraphAnalyzer`, `IDependencyAnalyzer`, `IInterfaceAnalyzer` | W3 |
| 8 · **Generators** | `IStubGenerator`, `IDriverGenerator`, `ISkeletonGenerator` | W4 |
| 9 · **Runtime** | `ITestEnvironmentBuilder`, `ITestRunner`, `ITargetLauncher` | W5 |
| 10 · **Evidence** | `ICoverageProvider`, `IReportGenerator`, `IExporter`, later `IAIProvider` | W6 |

**Teams 1–3 must start immediately and are the bottleneck.** Teams 4–10 can spec, scaffold, and write tests against the frozen contracts while waiting.

---

## 4. How teams work in parallel before their dependencies land

They do **not** wait. Each contract is a complete specification, so a team can immediately:

1. **Write the test suite from the contract** — Acceptance Criteria and Failure Scenarios are *already* a test plan.
2. **Build against L0 interfaces with test doubles.** Every dependency is an interface injected by DI (ADR-005) — so mock it and proceed.
3. **Build the golden-fixture corpus** for their module (fixtures need no code).
4. **Implement the architecture tests** for their own module's forbidden dependencies.

> This is exactly what contracts buy: **a team is blocked by a missing *implementation*, never by a missing *decision*.**

---

## 5. Milestones

| # | Milestone | Wave | Proves |
|---|---|---|---|
| **M1** | Foundations ready | W0 | A diagnostic can be raised; a profile loads; a revision commits |
| **M2** | Project imports | W1 | Files + per-file compile commands + a pinned profile |
| **M3** | **Code understood** | W2 | Symbols/types/layout — with **no compiler name in the parser** |
| **M4** | Interface computed | W3 | A UUT's inputs/outputs/dependencies — **terminating on recursion** |
| **M5** | Harness generated | W4 | Stubs + driver + skeletons for a real UUT |
| **M6** | 🎯 **FIRST GREEN TEST** | W5 | The product does its job end-to-end |
| **M7** | Evidence produced | W6 | Coverage + deterministic reports |
| **M8** | **Second compiler (GCC)** | post-W6 | **Compiler-independence is real** — a new plugin + KB, **zero core change** |
| **M9** | AI side-car | W7 | AI adds value **without** the pipeline depending on it |

> **M8 is the true architectural test.** M6 proves the product works; **M8 proves the architecture was worth it.** If adding GCC requires *any* core change, ADR-001/002/010 have failed and it is far better to learn that at M8 than at M20.

---

## 6. Sequencing risks (schedule these deliberately)

| Risk | Impact | Mitigation |
|---|---|---|
| **L0 churn** after Wave 0 | Everything rebuilds | **Freeze L0 at the end of W0.** Any change is an RFC. |
| `ISemanticResolver` blocked on a layout strategy | Critical-path stall | Ship **`StandardCLayout` in W0/W1**; `TriCoreRecordLayout` follows in parallel |
| `IGraphTraversal` retrofitted late | Cycle bugs everywhere; expensive rework | **Build it in W0.** It is small; retrofitting it after 8 consumers exist is not |
| **Determinism (D1) tested late** | Flaky CI blamed on tests, not the spec gap | Wire the **double-run D1 check from Wave 1** — the first day it can possibly run |
| Diagnostics bolted on late | Ad-hoc error types proliferate (the exact AR-15 defect) | **`IDiagnosticService` is a Wave-0 module**, not an afterthought |
| **AI built early** | The pipeline quietly acquires an AI dependency | **AI is Wave 7.** Its lateness is a feature |
| Deferred risks improvised locally | An ad-hoc lock/retention policy becomes de-facto architecture | **Escalate** (README §6). AR-01/05/06/10 have owners — they are not open questions |

---

## References
- `ModuleDependencyMatrix.md` (the edges this order is derived from), Architecture `ModuleDependency.md`, `SystemOverview.md` (invariants D1–D4), `FutureRoadmap.md` (GCC as compiler #2).
- ADRs: **ADR-003** (DB first), **ADR-004** (AI last), **ADR-005** (DI/plugins enable mocking), **ADR-008** (diagnostics early), **ADR-010** (`StandardCLayout` unblocks the resolver), **ADR-011** (traversal early).
- `EngineeringDecisions.md §2` — deferred risks with owners (do not improvise them).
