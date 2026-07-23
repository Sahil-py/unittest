# CAN Do It — Backend Architecture

> **Version:** 1.1
> **Modified because:** Accepted Findings **AR-15** (Diagnostic Entity), **AR-21** (Per-TU Build Configuration), **AR-17** (Compiler Layout Strategy), **AR-08** (Graph Traversal Contract) — from `../ArchitectureReview.md`.
> **Reason:** Close the four accepted pre-implementation review findings. **No module added, removed, or renamed; no architectural principle changed.**
> **Backward Compatibility:** **Additive.** One new *document* (`GraphTraversalContract.md`), one new plugin *capability* (`ILayoutStrategy`), one new *entity* (`Diagnostic`), one new *value object* (`CompileCommand`). No existing interface loses a member.
> **Migration Notes:** See [../MigrationNotes.md](../MigrationNotes.md) · Decisions: [../ArchitectureDecisionLog.md](../ArchitectureDecisionLog.md) (ADR-008…012).
>
> **Documents changed in v1.1:** `CompilerIntegration.md`, `CompilerProfileUsage.md`, `ParserArchitecture.md`, `ProjectDatabase.md`, **`GraphTraversalContract.md` (new)**, this README. All others remain at v1.0 and are unmodified.

Architecture design for the CAN Do It embedded-C unit testing platform (class of VectorCAST / Parasoft C/C++ / Tessy). **Design only — no implementation, no parser code.** The **Compiler Knowledge Base** (`CompilerProfiles/<Compiler>/*.json`, e.g. the TASKING KB) is the **source of truth** and is consumed, never regenerated.

## Read in this order
1. **SystemOverview.md** — modules, the 11-question answer matrix, principles, layering.
2. **ModuleDependency.md** — allowed/forbidden edges, communication, invariants, composition root.
3. **DataFlow.md** — the import→report pipeline, every stage explained.
4. **CompilerIntegration.md** + **CompilerProfileUsage.md** — compiler abstraction & how the KB is used *(v1.1: adds `ILayoutStrategy`)*.
5. **ParserArchitecture.md** + **AST.md** — the compiler-blind front-end and neutral AST *(v1.1: the Resolver delegates layout)*.
6. **ProjectDatabase.md** — the canonical data model & data ownership *(v1.1: `Diagnostic`, `CompileCommand`)*.
7. **GraphTraversalContract.md** *(v1.1, new)* — **mandatory** traversal rules for the six cyclic/unbounded graphs. Binding on every graph consumer.
8. **InterfaceAnalysis.md** → **StubGeneration.md** → **DriverGeneration.md** → **SkeletonGeneration.md**.
9. **TestExecution.md** → **Coverage.md** → **ReportEngine.md**.
10. **AIIntegration.md** (optional AI) + **PluginArchitecture.md** (extension points).
11. **FutureRoadmap.md** — scalability & growth.
12. **diagrams/** — consolidated diagrams and the proposed source-tree folder structure.

## The five load-bearing decisions
1. **Compiler knowledge = data (Profiles) + behavior (plugins).** The core contains no compiler name.
2. **The parser knows only Tokens, AST, and the Compiler Profile.** All dialect variance arrives as data via an extension-resolver hook.
3. **The Project Database is the system of record.** AST is transient; downstream modules use the lowered, neutral model.
4. **The deterministic pipeline (import→executable→coverage→report) never touches AI.** AI is a read-only side-car.
5. **Everything variable is a plugin** (compiler, launcher, coverage, exporter, AI, future MISRA/AUTOSAR), wired by DI at a single composition root.

## Deliverable coverage map
| Requested deliverable | Where |
|---|---|
| Architecture diagrams | `SystemOverview.md`, `diagrams/Diagrams.md` |
| Dependency diagrams | `ModuleDependency.md`, `diagrams/Diagrams.md` |
| Module interaction diagrams | `ModuleDependency.md §4`, `DataFlow.md`, `diagrams/Diagrams.md` |
| Folder structure | `diagrams/FolderStructure.md` |
| Interfaces & public APIs | each module doc (L0 contracts) + `diagrams/Diagrams.md §Interfaces` |
| Class responsibilities | `SystemOverview.md §3`, per-module docs |
| Data ownership | `SystemOverview.md §3`, `ProjectDatabase.md` |
| Extension points | `PluginArchitecture.md`, `FutureRoadmap.md §6` |
| Future scalability | `FutureRoadmap.md` |
