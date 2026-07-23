# Contract: IDependencyAnalyzer

| | |
|---|---|
| **Architecture module** | Interface Analyzer (**capability of — not a new module**) |
| **Layer** | L3 |
| **Binds to** | Architecture v1.1 `InterfaceAnalysis.md`, `StubGeneration.md`; IDM v1.1 `Dependency.md` |
| **Key ADRs** | ADR-011 (traversal), ADR-001 (intrinsics come from profile **data**) |

---

## 1. Purpose
Answer: **"What does this unit under test *need* in order to build and run in isolation — and how should each need be satisfied?"** It turns the call-graph slice + reference set into a classified list of `Dependency` records, each with a **resolution strategy**. This is the direct input to `IStubGenerator`.

## 2. Responsibilities
- Discover every **need** of a UUT: external functions, external variables, types, headers, intrinsics, indirect callees, library symbols.
- **Classify** each into a resolution strategy (`Dependency.classification`):
  | Classification | Meaning |
  |---|---|
  | `Internal` | Defined in-project and included (not stubbed) |
  | `MustStub` | External/undefined ⇒ generate a stub |
  | `LibraryLink` | Satisfied by linking a real library |
  | `IntrinsicEmulate` | A compiler intrinsic ⇒ host emulation / replacement per **profile data** |
  | `IndirectStub` | Called through a function pointer ⇒ callback-shaped stub |
- Record **why** (`Dependency.reason`) and **where** (`originCallSites`) — the dependency list must be explainable.
- Recognize intrinsics via **`CompilerProfile.intrinsics`** (data), and carry the profile's `replacementStrategy` forward.
- Track satisfaction: link `Dependency.satisfiedBy` → `Stub` once generated.

## 3. Non-Responsibilities
- **Does not generate stubs** (`IStubGenerator`) — it decides *what must be stubbed*, not *how it is spelled*.
- **Does not build the call graph** (`ICallGraphAnalyzer`) — it consumes the slice.
- **Does not create `CallSite`s or `Reference`s** (`ISemanticResolver`).
- **Does not decide the emit dialect** or write any source code.
- **Does not implement intrinsic emulation** — it *classifies* and hands over the profile's strategy.

## 4. Consumes
| Entity | Notes |
|---|---|
| `CallGraphSlice` | From `ICallGraphAnalyzer` (derived view) |
| `CallSite` | `resolutionStatus`, `isIndirect`, `isIntrinsic` |
| `Symbol` | `linkage`, `isDefined`, `binding` (weak/strong) |
| `Function`, `Variable` | The needed things |
| `Reference` | Global reads/writes reachable from the UUT |
| `Type`, `Struct`, `Union`, `Enum`, `Typedef` | Type needs |
| `TestEnvironment` | `unitUnderTest`, `isolationPolicy` |
| `CompilerProfile` | **`intrinsics`** (recognition + `replacementStrategy`), `capabilities` |

## 5. Produces
| Entity | Notes |
|---|---|
| `Dependency` | One per need; classified; with `reason` + `originCallSites` |
| `Diagnostic` | Category `InterfaceAnalysis` |

> `Dependency` is **owned by the Interface Analyzer** (`OwnershipMatrix.md`), of which this is a capability.

## 6. Public Operations

### `AnalyzeDependencies`
- **Purpose:** Produce the classified dependency set for an environment.
- **Inputs:** `DependencyRequest { environmentRef, slice: CallGraphSlice, profileRef, revision, traversal, cancellation }`
- **Outputs:** `DependencyResult { dependencies: Dependency[], diagnostics[], outcome }`
- **Errors:** `SliceIncomplete` (Warning — **propagated from a truncated slice**), `UnclassifiableDependency` (Error), `ProfileCapabilityGap` (Warning)
- **Preconditions:** Slice computed; profile validated.
- **Postconditions:** Every unresolved/external/indirect/intrinsic callee reachable from the UUT has **exactly one** `Dependency`. Every `Dependency` has a `classification` and a `reason`. **A truncated slice ⇒ the dependency set is incomplete and must be flagged** (an incomplete stub set silently breaks the build or, worse, links the wrong symbol).

### `ClassifyDependency`
- **Purpose:** Decide the resolution strategy for a single need.
- **Inputs:** `{ symbolRef | typeRef | headerPath, context, profileRef, isolationPolicy }`
- **Outputs:** `Classification { classification, reason }`
- **Errors:** `Unclassifiable` (Error)
- **Postconditions:** **Deterministic and total** — every need gets a classification or an explicit `Error`. **Never silently drop a need.** Intrinsics are identified from **profile data**, never a hard-coded name list.

### `ResolveTypeClosure`
- **Purpose:** Find every type the UUT's interface transitively needs (for stub/driver headers).
- **Inputs:** `{ environmentRef, revision, traversal, maxDepth }`
- **Outputs:** `{ types: Ref<Type>[], headers: string[], outcome }`
- **Errors:** `TraversalTruncated` (Warning)
- **Postconditions:** **The type graph is cyclic** (self-referential structs) ⇒ **MUST use `IGraphTraversal`** (ADR-011). Deterministically ordered.

### `LinkSatisfaction`
- **Purpose:** Record which `Stub` satisfied which `Dependency`.
- **Inputs:** `{ dependencyRef, stubRef, revision }`
- **Outputs:** `Dependency` (updated `satisfiedBy`, new revision)
- **Errors:** `AlreadySatisfied`, `ClassificationMismatch` (a `LibraryLink` dep cannot be satisfied by a stub)
- **Postconditions:** Before an environment can reach `status ≥ Built`, **every** `MustStub`/`IntrinsicEmulate`/`IndirectStub` dependency **must** have a `satisfiedBy` (IDM `TestEnvironment` validation rule).

## 7. Dependencies
- `ICallGraphAnalyzer` (the slice)
- `IProjectKnowledgeModel` (read symbols/types/references; publish `Dependency`)
- `ICompilerProfileManager` (**`intrinsics`**, `capabilities`)
- **`IGraphTraversal`** (type-closure walk — ADR-011)
- `IDiagnosticService`

## 8. Forbidden Dependencies
`IProjectScanner` · `ILexer` · `IParser` · `ISemanticResolver` · **`IStubGenerator`** *(the generator depends on this, not vice-versa)* · `IDriverGenerator` · `ITestRunner` · `ICoverageProvider` · `IReportGenerator` · `ICompilerAdapter` · **`IAIProvider`**.
**Forbidden in source:** a hard-coded intrinsic/library name list (it is **profile data**); hand-rolled recursion over the type graph.

## 9. Thread Safety Requirements
- **Pure/read-only** over a DB snapshot except for the `Dependency` publish ⇒ safe to analyze many environments in parallel.
- `CompilerProfile` is immutable/shared.
- No shared mutable state between environments.

## 10. Determinism Requirements
- Same slice + same profile ⇒ **identical dependency set, identical classifications, identical ids** (D1).
- `Dependency` ids are derived from `(environment, symbol/header)` ⇒ stable across runs.
- Dependencies emitted in **sorted** order; classification never depends on traversal/thread order.
- Intrinsic recognition is **data-driven** ⇒ adding a compiler cannot change classification of an existing project.

## 11. Diagnostics Produced
| Code | Severity | Category | When |
|---|---|---|---|
| `CDI-DEP-0001` | Error | InterfaceAnalysis | A need could not be classified |
| `CDI-DEP-0002` | Warning | InterfaceAnalysis | **Dependency set incomplete** — derived from a truncated call-graph slice |
| `CDI-DEP-0003` | Warning | InterfaceAnalysis | Indirect callee ⇒ `IndirectStub` (target undecidable) |
| `CDI-DEP-0004` | Warning | InterfaceAnalysis | Intrinsic has `stubRequired` but the profile gives no `replacementStrategy` (**capability gap**) |
| `CDI-DEP-0005` | Warning | InterfaceAnalysis | Weak symbol — a real definition may override the stub at link time |
| `CDI-DEP-0006` | Info | InterfaceAnalysis | Dependency classified `LibraryLink` (real library will be linked) |
| `CDI-DEP-0007` | Warning | InterfaceAnalysis | Type closure traversal truncated |

## 12. Performance Expectations
- Proportional to the **slice + its type closure**, not the project.
- Target: **< 200 ms** for a typical UUT.
- Type-closure results should be cached per environment (they change only when the interface changes).

## 13. Definition of Done
- Acceptance Criteria pass.
- **Fixtures:** external function ⇒ `MustStub`; intrinsic ⇒ `IntrinsicEmulate` (from KB data); function-pointer call ⇒ `IndirectStub`; in-project callee under `Integration` ⇒ `Internal`, under `StrictUnit` ⇒ `MustStub`; self-referential struct in the interface ⇒ type closure terminates.
- **Architecture test:** no hard-coded intrinsic/library names; no hand-rolled type recursion.
- **Completeness test:** every `MustStub` dependency is satisfied before an environment builds.
- **Determinism test:** identical dependency sets across runs.

---

## Data Ownership Statement
| | |
|---|---|
| **Consumes** | `CallGraphSlice`, `CallSite`, `Symbol`, `Function`, `Variable`, `Reference`, `Type` (+record types), `TestEnvironment`, `CompilerProfile` (`intrinsics`) |
| **Produces** | **`Dependency`**, `Diagnostic` (category `InterfaceAnalysis`) |
| **Never Modifies** | `CallSite`, `Symbol`, `Function`, `Type` (all `ISemanticResolver`'s); `Stub` (it only links `satisfiedBy`) |
| **Never Owns** | `Stub` (Stub Generator), `Driver`, `CallSite`, `TestEnvironment` (owned by `IInterfaceAnalyzer` proper) |
| **Never Depends On** | Generators, runner, coverage, reports, L2 modules, **AI** |

## Acceptance Criteria
- ✓ Discovers **every** need of a UUT (functions, variables, types, headers, intrinsics, indirect calls)
- ✓ Classifies each into exactly one strategy — **never silently drops a need**
- ✓ Recognizes intrinsics from **`CompilerProfile.intrinsics`** — **no hard-coded name list**
- ✓ Carries the profile's `replacementStrategy` forward to the Stub Generator
- ✓ Flags indirect callees for pointer-based stubbing
- ✓ Records `reason` + `originCallSites` — the dependency list is **explainable**
- ✓ Honors `isolationPolicy` (`StrictUnit` stubs internal callees; `Integration` includes them)
- ✓ **Propagates slice truncation** — an incomplete dependency set is flagged, never presented as complete
- ✓ Type closure **terminates on cyclic types** via `IGraphTraversal`
- ✓ Every `MustStub` dep is satisfied before the environment builds
- ✓ Deterministic · Thread safe · Read-only over the semantic model

## Failure Scenarios
| Scenario | Expected behaviour | Diagnostics | Recovery |
|---|---|---|---|
| **External undefined function** | `MustStub` | — (normal) | `IStubGenerator` stubs it |
| **Intrinsic call** | `IntrinsicEmulate` using the profile's `replacementStrategy` | — | Host emulation stub generated |
| Intrinsic with **no** replacement strategy in the KB | Flag a **capability gap**; do **not** invent an emulation | `CDI-DEP-0004` | Add to KB. ⚠️ A wrong emulation (e.g. wrapping instead of saturating) = green host / red hardware (**deferred AR-24**) |
| **Indirect call** | `IndirectStub` (callback-shaped) | `CDI-DEP-0003` | Driver injects the callback |
| **Truncated slice** upstream | Dependency set marked **incomplete** | `CDI-DEP-0002` | **Never build as if complete** — raise the budget or accept a flagged partial environment |
| Weak symbol | Stub it, but warn that a real definition may win at link | `CDI-DEP-0005` | User decides |
| Self-referential struct in the interface | Type closure terminates via visited set | — | Normal (ADR-011) |
| Unclassifiable need | **Error** — never silently skip | `CDI-DEP-0001` | Escalate; a dropped dependency = a broken link or a wrong-symbol link |
| Library symbol (e.g. `memcpy`) | `LibraryLink` (or `MustStub` if the user wants isolation) | `CDI-DEP-0006` | Policy-driven |

## Future Extension Points
- **New dependency kind** (e.g. a linker-script symbol, an RTOS object): additive `Dependency.dependencyKind` enum value.
- **New classification** (e.g. `PartialMock`): additive; `Stub.isPartialMock` already exists in the IDM.
- **Smarter library policy** (stub vs link per symbol) is configuration, not a contract change.
- **Points-to analysis** to narrow `IndirectStub` targets: internal refinement; the contract already models uncertainty.

## References
- **Architecture:** `InterfaceAnalysis.md` (dependency discovery → stub boundary), `StubGeneration.md` (what the generator expects), `CompilerProfileUsage.md` (`intrinsic_functions.json` → Stub Generator/Semantic Resolver), **`GraphTraversalContract.md`** (G3 Type graph).
- **IDM entities:** **`Dependency`** (kinds, classifications, `satisfiedBy`, `originCallSites`), `CallSite`, `Symbol`, `TestEnvironment` (validation: every `MustStub` satisfied before `Built`), `Stub`, `Diagnostic`.
- **Compiler Profile elements:** **`intrinsic_functions.json`** (prototype, `stubRequired`, `replacementStrategy`), `capabilities` / `missing_information.md` (gaps), `runtime.md` (library boundary).
- **Engineering Decisions:** D-11 (truncation reported, never silent), §2 deferred **AR-24** (intrinsic emulation fidelity has no conformance harness — do not assume host == target).
- **ADR:** ADR-011, ADR-001, ADR-012.
