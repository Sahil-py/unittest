# Engineering Contracts — v1.0

**Binds to:** Compiler Knowledge Base **v1.1** · Architecture **v1.1** · Internal Data Model **v1.1** · `ArchitectureDecisionLog.md` · `EngineeringDecisions.md` · `MigrationNotes.md`.
Those documents are the **single source of truth**. These contracts **bridge** them to implementation. They add **no** architecture, **no** new modules, **no** new concepts, **no** renames.

> **The rule that makes this work:** these contracts define **WHAT** each module guarantees. Implementation defines **HOW**.
> **Implementation teams must never make an architectural decision.** If a contract does not answer a question, the answer is in Architecture v1.1 / IDM v1.1 / the ADR log. If it is in *none* of them, **stop and escalate** — do not invent. (See §6.)

---

## 1. How to use this pack

| You are… | Read |
|---|---|
| Implementing one module | `README.md` (this file) → your `I*.md` → `DeveloperGuide.md` → `AcceptanceCriteria.md` |
| Planning/sequencing work | `ImplementationOrder.md` → `ModuleDependencyMatrix.md` |
| Reviewing a PR | The module's `Definition of Done` + `AcceptanceCriteria.md` + `ImplementationChecklist.md` |
| Blocked on a design question | §6 Escalation. **Do not decide it yourself.** |

Ten teams can work independently: every contract states exactly what it consumes, produces, never touches, and never depends on. Contracts meet **only** through the Internal Data Model and L0 interfaces — never through each other's internals.

---

## 2. Contract → Architecture module map

Contract names are **interface names**. They do **not** rename modules — each maps onto an existing Architecture v1.1 module. Several contracts are **capabilities of one module** (called out below); this is deliberate and adds no module.

| Contract | Architecture module (unchanged) | Layer |
|---|---|---|
| [IProjectScanner](IProjectScanner.md) | Project Scanner | L1 |
| [ICompilerDetector](ICompilerDetector.md) | Compiler Detector | L1 |
| [ICompilerProfileManager](ICompilerProfileManager.md) | Compiler Profile Provider | L1 |
| [IPluginManager](IPluginManager.md) | Plugin Host | L1 |
| [ISourceResolver](ISourceResolver.md) | Preprocessor | L2 |
| [ILexer](ILexer.md) | Lexer | L2 |
| [IParser](IParser.md) | Parser | L2 |
| [ISemanticResolver](ISemanticResolver.md) | Semantic Resolver | L2 |
| [IProjectKnowledgeModel](IProjectKnowledgeModel.md) | Project Database | L3 (data plane) |
| [IDiagnosticService](IDiagnosticService.md) | Project Database (owns `Diagnostic` persistence/identity per **OI6**) | L3 |
| [IInterfaceAnalyzer](IInterfaceAnalyzer.md) | Interface Analyzer | L3 |
| [ICallGraphAnalyzer](ICallGraphAnalyzer.md) | Interface Analyzer *(capability)* | L3 |
| [IDependencyAnalyzer](IDependencyAnalyzer.md) | Interface Analyzer *(capability)* | L3 |
| [IStubGenerator](IStubGenerator.md) | Stub Generator | L3 |
| [IDriverGenerator](IDriverGenerator.md) | Driver Generator | L3 |
| [ISkeletonGenerator](ISkeletonGenerator.md) | Skeleton Generator | L3 |
| [ICompilerAdapter](ICompilerAdapter.md) | Toolchain Adapter *(compile/assemble; **plugin**)* | Plugin |
| [ILinkerAdapter](ILinkerAdapter.md) | Toolchain Adapter *(link; **plugin**)* | Plugin |
| [ITestEnvironmentBuilder](ITestEnvironmentBuilder.md) | Build Orchestrator | L3 |
| [ITestRunner](ITestRunner.md) | Test Executor | L3 |
| [ICoverageProvider](ICoverageProvider.md) | Coverage Engine + coverage **plugin** | L3 / Plugin |
| [IReportGenerator](IReportGenerator.md) | Report Engine | L3 |
| [IAIProvider](IAIProvider.md) | AI Advisor *(optional side-car)* | L4 |

**Not a contract, but binding on many of them:** `Architecture/GraphTraversalContract.md` (**ADR-011**) — the `IGraphTraversal` L0 capability. Any module walking the Call, Reference, Type, Statement, Expression, or Include graph **must** inject and use it. Hand-rolled recursion over those graphs is forbidden.

---

## 3. The seven laws (apply to every contract; not repeated in each file)

| # | Law | Source |
|---|---|---|
| **L1** | **No compiler name in the core.** Compiler variance arrives as **data** (`CompilerProfile`) or **plugin behavior**. No `if (compiler == …)` outside a plugin. | ADR-001, ADR-002 |
| **L2** | **The Project Database is the system of record.** The AST is transient and must not escape L2. Downstream modules consume the lowered IDM, never the AST. | ADR-003 |
| **L3** | **The deterministic pipeline never depends on AI.** Removing the AI plugin must leave every other module fully functional. | ADR-004, D2 |
| **L4** | **Determinism (D1).** Same inputs ⇒ byte-identical outputs. Sort collections; canonicalize numbers; never emit timestamps/paths/PIDs/hash-order into persisted data. | Architecture Invariant D1 |
| **L5** | **Immutable after publish.** Never mutate a published record; produce a new version in a new revision. | ADR-006 |
| **L6** | **One error shape.** Every error/warning/info is a `Diagnostic`, normalized via `IDiagnosticService`. No module defines its own error type. **AI never produces a `Diagnostic`.** | ADR-008, OI6 |
| **L7** | **Traverse only via `IGraphTraversal`.** Visited set, depth+node bounds, iterative (never language-recursive), cycles-as-data, deterministic order. | ADR-011 |

An **architecture test** enforces each of these. A PR that violates one does not merge.

---

## 4. Contract file template (every `I*.md` has exactly these sections)

1. Purpose · 2. Responsibilities · 3. Non-Responsibilities · 4. Consumes · 5. Produces · 6. Public Operations (Name / Purpose / Inputs / Outputs / Errors / Preconditions / Postconditions) · 7. Dependencies · 8. Forbidden Dependencies · 9. Thread Safety · 10. Determinism · 11. Diagnostics Produced · 12. Performance Expectations · 13. Definition of Done
Plus, in every file: the **Data Ownership Statement** (Consumes / Produces / Never Modifies / Never Owns / Never Depends On), **Acceptance Criteria**, **Failure Scenarios** (expected behaviour · diagnostics · recovery), **Future Extension Points**, and **References** (Architecture §, IDM entities, Compiler Profile elements, Engineering Decisions, ADRs).

---

## 5. Shared conventions (assume in every contract)

- **Types & IDs.** All entity names, field names, ID schemes, and value objects come from **IDM v1.1** verbatim. Never invent an entity. `EntityId`, `Ref<T>`, `SourceSpan`, `Hash`, `ArtifactRef`, `RevisionId` are IDM `README §2`.
- **Signatures are illustrative, not prescriptive.** Operation signatures show *shape* (inputs/outputs/errors), not a language binding. Teams choose the language idiom; they do not change the semantics.
- **Errors are `Diagnostic`s, not exceptions**, unless the contract says `Fatal` (which aborts the stage). A returned result always distinguishes *succeeded* / *succeeded-with-diagnostics* / *failed*.
- **Revision scope.** Every operation runs within one `RevisionId`. Reads see a consistent snapshot; writes publish atomically (L5).
- **Cancellation.** Every long-running operation accepts a cancellation signal and must honor it promptly and leave no partial published state.
- **No I/O outside your contract.** Only `IProjectScanner` and the toolchain adapters touch the filesystem/processes for their stated purpose; only `IProjectKnowledgeModel` writes the database; only the Artifact Store writes artifacts.

---

## 6. Escalation — when a contract does not answer your question

Implementation teams **must not** resolve architectural ambiguity. Follow this order, and stop at the first hit:

1. **This contract** (including its Failure Scenarios and Extension Points).
2. **Internal Data Model v1.1** — for anything about entity shape, ownership, validation, ids.
3. **Architecture v1.1** — for anything about module boundaries, layering, plugins, determinism.
4. **`ArchitectureDecisionLog.md` / `EngineeringDecisions.md`** — for *why*, and for the disposition of known risks.
5. **`MigrationNotes.md` §5** — for the v1.1 implementation obligations.
6. **Still unanswered ⇒ raise an Architecture Question.** Do **not** decide. Do **not** "just pick something." An undocumented decision made in code is how compiler-independence, determinism, and AI-isolation erode.

**Known-deferred items are not open questions.** Retention/GC (AR-01), coverage storage scaling (AR-02), interning concurrency (AR-05), DB concurrency (AR-06), float canonicalization (AR-10), the version matrix (AR-13) are **deferred with owners** (`EngineeringDecisions.md §2`). If your module is blocked on one, escalate — do not improvise a local fix that becomes the de-facto architecture.
