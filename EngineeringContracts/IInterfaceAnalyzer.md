# Contract: IInterfaceAnalyzer

| | |
|---|---|
| **Architecture module** | Interface Analyzer (**unchanged**) — the owner; `ICallGraphAnalyzer` and `IDependencyAnalyzer` are its capabilities |
| **Layer** | L3 |
| **Binds to** | Architecture v1.1 `InterfaceAnalysis.md`; IDM v1.1 `TestEnvironment.md`, `Dependency.md` |
| **Key ADRs** | ADR-011 (traversal), ADR-003 (works on the lowered model, never the AST) |

---

## 1. Purpose
Own the **`TestEnvironment`** — the container that binds a Unit Under Test to everything needed to test it. It computes the UUT's **interface** (what goes in, what comes out) and, via its two capabilities, the **call-graph slice** and the **classified dependency set**. It is the hinge between *understanding the code* (L2) and *generating a test harness* (Generators).

## 2. Responsibilities
- **Create and own `TestEnvironment`**: `unitUnderTest`, `buildConfig`, `isolationPolicy`, `status`.
- **Compute the interface:**
  - **Inputs** = `In`/`InOut` `Parameter`s **+** globals the UUT (and its slice) **reads**.
  - **Outputs** = return value **+** `Out`/`InOut` `Parameter`s **+** globals the UUT **writes**.
  - Derived from `Parameter.direction` and `Reference` read/write kinds — **not guessed**.
- Orchestrate `ICallGraphAnalyzer` (slice) → `IDependencyAnalyzer` (classified `Dependency` set).
- Maintain environment **lifecycle**: `Created → Analyzed → Generated → Populated → Built → Executed → Stale`.
- **Re-analyze** when the UUT's code changes (driven by `ImpactOf`), marking the environment `Stale`.
- Enforce the IDM validation rule: **every `MustStub`/`IntrinsicEmulate`/`IndirectStub` dependency must be satisfied before `status ≥ Built`**.

## 3. Non-Responsibilities
- **Does not generate** stubs, drivers, or skeletons (the three Generators).
- **Does not build or run** anything (`ITestEnvironmentBuilder`, `ITestRunner`).
- **Does not author test cases** (user/AI-accepted).
- **Does not parse or resolve** — it consumes the lowered model (ADR-003).
- **Does not read a `CompilerProfile`** except transitively via `IDependencyAnalyzer` (intrinsic recognition).

## 4. Consumes
| Entity | Notes |
|---|---|
| `Function` | The UUT entry point(s); `readsGlobals`/`writesGlobals` |
| `Parameter` | `direction`, `directionSource` |
| `Variable` | Global input/output surface |
| `Reference` | Read/write classification of globals |
| `Type` (+ record types) | Interface types |
| `CallSite` | (via `ICallGraphAnalyzer`) |
| `BuildConfiguration` | The config the environment builds under |
| `CallGraphSlice`, `Dependency` | From its two capabilities |

## 5. Produces
| Entity | Notes |
|---|---|
| **`TestEnvironment`** | The aggregate it owns (`inputs`, `outputs`, `dependencies`, `stubs`, `driver`, `skeletons`, `testCases`, `isolationPolicy`, `status`) |
| **`Dependency`** | Via `IDependencyAnalyzer` (same owning module) |
| `Diagnostic` | Category `InterfaceAnalysis` |

## 6. Public Operations

### `CreateEnvironment`
- **Purpose:** Create a `TestEnvironment` for a selected UUT.
- **Inputs:** `CreateRequest { projectRef, unitUnderTest: Ref<Function>[], buildConfigRef, isolationPolicy, revision }`
- **Outputs:** `TestEnvironment` (`status = Created`)
- **Errors:** `FunctionNotFound` (Error), `NotEntryCandidate` (Error), `ConfigUnresolved` (Fatal)
- **Preconditions:** UUT `Function` exists, is defined, and `isEntryCandidate`.
- **Postconditions:** Environment id = `env:<uut-scope>/<uut-name>`; `status = Created`; nothing analyzed yet.

### `AnalyzeInterface`
- **Purpose:** Compute inputs/outputs, the call-graph slice, and the classified dependency set.
- **Inputs:** `AnalyzeRequest { environmentRef, revision, traversal, maxDepth, maxNodes, cancellation }`
- **Outputs:** `AnalyzeResult { environment: TestEnvironment, dependencies: Dependency[], slice: CallGraphSlice, diagnostics[], outcome }`
- **Errors:** `UUTNotDefined` (Error — cannot test a function with no body), `SliceTruncated` (Warning), `UnclassifiableDependency` (Error)
- **Preconditions:** The UUT's TU is `Lowered`; `Parameter.direction` inferred.
- **Postconditions:** `inputs`/`outputs` **consistent with** `Parameter.direction` and global read/write `Reference`s (IDM validation rule). `status = Analyzed`. **If the slice was truncated, the environment is flagged** — an incomplete dependency set must never be silently treated as complete.

### `RecomputeOnChange`
- **Purpose:** Re-analyze a `Stale` environment after source changes.
- **Inputs:** `{ environmentRef, changedEntities[], revision }`
- **Outputs:** `AnalyzeResult`
- **Errors:** as `AnalyzeInterface`; `UUTRemoved` (Error) if the UUT no longer exists.
- **Preconditions:** `ImpactOf` marked this environment dirty.
- **Postconditions:** Interface and dependencies re-derived. **Existing `TestCase`s are preserved**; those whose slots no longer exist are flagged (never silently deleted — a user's test data is precious).

### `SetIsolationPolicy`
- **Purpose:** Switch `StrictUnit` ↔ `Integration`.
- **Inputs:** `{ environmentRef, isolationPolicy, revision }`
- **Outputs:** `TestEnvironment` (`status → Created`, requiring re-analysis)
- **Errors:** none.
- **Postconditions:** Changing the policy **re-derives dependencies** (an internal callee that was included becomes stubbed, or vice-versa).

### `ValidateReadyToBuild`
- **Purpose:** Gate: can this environment be built?
- **Inputs:** `{ environmentRef, revision }`
- **Outputs:** `{ ready: bool, unsatisfied: Ref<Dependency>[], diagnostics[] }`
- **Errors:** none (findings are diagnostics).
- **Postconditions:** `ready = false` if **any** `MustStub`/`IntrinsicEmulate`/`IndirectStub` dependency lacks `satisfiedBy`, or the driver is missing (IDM `TestEnvironment` validation).

## 7. Dependencies
- **`ICallGraphAnalyzer`**, **`IDependencyAnalyzer`** (its own capabilities)
- `IProjectKnowledgeModel` (read the semantic model; publish `TestEnvironment`/`Dependency`)
- **`IGraphTraversal`** (ADR-011)
- `IDiagnosticService`

## 8. Forbidden Dependencies
`IProjectScanner` · `ILexer` · `IParser` · `ISemanticResolver` *(reads the DB, not the resolver)* · **`IStubGenerator`** · **`IDriverGenerator`** · **`ISkeletonGenerator`** *(generators depend on **it**)* · `ITestEnvironmentBuilder` · `ITestRunner` · `ICoverageProvider` · `IReportGenerator` · `ICompilerAdapter` · **`IAIProvider`**.
**Direction matters:** generators read the environment; the analyzer must never call a generator. That edge would be a cycle.

## 9. Thread Safety Requirements
- **Many environments analyzed in parallel** — each is independent.
- Read-only over the semantic model; writes are confined to its own `TestEnvironment`/`Dependency` records.
- No shared mutable state between environments.

## 10. Determinism Requirements
- Same lowered model + same UUT + same `isolationPolicy` + same budgets ⇒ **identical interface, slice, and dependency set** (D1).
- `inputs`/`outputs` emitted in a **stable order** (parameters by index; globals sorted by `EntityId`) — this order **is the driver's data layout**, so instability here would break generated code reproducibility.
- Environment/dependency ids are deterministic.

## 11. Diagnostics Produced
| Code | Severity | Category | When |
|---|---|---|---|
| `CDI-IFC-0001` | Error | InterfaceAnalysis | UUT function not found / not an entry candidate |
| `CDI-IFC-0002` | Error | InterfaceAnalysis | UUT has no definition (cannot test a declaration) |
| `CDI-IFC-0003` | Warning | InterfaceAnalysis | **Interface incomplete** — slice/dependency truncation propagated |
| `CDI-IFC-0004` | Warning | InterfaceAnalysis | A parameter's direction is `Unknown` — user should confirm |
| `CDI-IFC-0005` | Warning | InterfaceAnalysis | Environment `Stale` — source changed; re-analysis required |
| `CDI-IFC-0006` | Error | InterfaceAnalysis | Not ready to build: unsatisfied dependencies |
| `CDI-IFC-0007` | Warning | InterfaceAnalysis | Existing `TestCase` slots no longer match the interface (**preserved, flagged**) |
| `CDI-IFC-0008` | Warning | InterfaceAnalysis | UUT reads an uninitialized global (test must set it) |

## 12. Performance Expectations
- Interface analysis is **interactive** — the user clicks "select unit under test" and waits. Target: **< 300 ms** end-to-end (slice + dependencies + interface).
- Cost proportional to the slice, not the project.
- ⚠️ **Deferred AR-03:** re-deriving the slice per invocation may become a UI bottleneck on very large projects. Cache is an internal optimization — escalate before adding one.

## 13. Definition of Done
- Acceptance Criteria pass.
- **Fixtures:** a UUT with in/out/inout params; a UUT reading and writing globals; a UUT calling external, intrinsic, indirect, and internal functions; `StrictUnit` vs `Integration` producing different dependency sets; a recursive UUT (must terminate).
- **Validation test:** an environment with an unsatisfied `MustStub` **cannot** reach `Built`.
- **Preservation test:** re-analysis after a source change **does not delete** user test cases.
- **Determinism test:** identical interfaces/slices/dependency sets across runs.

---

## Data Ownership Statement
| | |
|---|---|
| **Consumes** | `Function`, `Parameter`, `Variable`, `Reference`, `Type`, `CallSite`, `BuildConfiguration` |
| **Produces** | **`TestEnvironment`** (owns), **`Dependency`** (owns, via `IDependencyAnalyzer`), `Diagnostic` |
| **Never Modifies** | The semantic model (`Symbol`/`Type`/`Function`/`CallSite`/`Reference` — all `ISemanticResolver`'s); `TestCase` content (it may **flag** stale slots, never rewrite user data); `Stub`/`Driver` (generators own them — it only holds refs) |
| **Never Owns** | `Stub`, `Driver`, `SkeletonTest`, `TestCase`, `TestExecution`, `CoverageResult`, `Report` |
| **Never Depends On** | Generators, builder, runner, coverage, reports, L2 modules, **AI** |

## Acceptance Criteria
- ✓ Creates and owns `TestEnvironment` for a selected UUT
- ✓ Computes **inputs** (In/InOut params + read globals) and **outputs** (return + Out/InOut params + written globals)
- ✓ Interface is **derived** from `Parameter.direction` + `Reference` kinds — never guessed
- ✓ Orchestrates the call-graph slice and the classified dependency set
- ✓ Honors `isolationPolicy`; changing it **re-derives** dependencies
- ✓ **Propagates truncation** — an incomplete interface is flagged, never silently complete
- ✓ Enforces: **no unsatisfied `MustStub` dependency may reach `Built`**
- ✓ Re-analysis **preserves user test cases** (flags stale slots, never deletes)
- ✓ Terminates on recursive UUTs (via `IGraphTraversal`)
- ✓ Deterministic (stable input/output ordering = stable driver data layout) · Thread safe

## Failure Scenarios
| Scenario | Expected behaviour | Diagnostics | Recovery |
|---|---|---|---|
| UUT is only declared (no body) | Cannot create an environment | `CDI-IFC-0002` | User picks a defined function |
| **Recursive UUT** | Slice terminates (back-edges) | `CDI-CG-0002` (Info) | Normal |
| **Slice truncated** (budget) | Environment flagged **incomplete** | `CDI-IFC-0003` | **Never build as if complete**; raise budget or accept a flagged partial env |
| Parameter direction ambiguous | Mark `Unknown`; ask the user | `CDI-IFC-0004` | User override; persisted (reproducible) |
| Source changed under an environment | Mark `Stale`; re-analyze on demand | `CDI-IFC-0005` | `RecomputeOnChange`; **test cases preserved** |
| Interface changed; a test case's slot vanished | **Preserve the test case**; flag the mismatch | `CDI-IFC-0007` | User fixes/remaps — we never destroy user data |
| Unsatisfied dependency at build time | **Block the build** | `CDI-IFC-0006` | Generate the missing stub |
| UUT removed from source | Environment cannot re-analyze | `CDI-IFC-0001` | User deletes/retargets the environment |
| UUT reads an uninitialized global | Warn (the test must set it) | `CDI-IFC-0008` | Skeleton/driver exposes it as an input slot |

## Future Extension Points
- **Multi-entry environments** (several UUT functions): already modeled — `unitUnderTest` is a list.
- **New isolation policies** (e.g. `PartialIntegration`): additive enum; dependency re-derivation already keys off it.
- **Requirements traceability** (link a UUT to a requirement): additive; `Report.traceability` already exists.
- **Auto-selection of UUTs** (e.g. "all public functions"): a caller-side policy; **no contract change**.

## References
- **Architecture:** **`InterfaceAnalysis.md`** (the interface model, stub boundary, call-graph slice), `StubGeneration.md`/`DriverGeneration.md`/`SkeletonGeneration.md` (its consumers), `GraphTraversalContract.md` (G1/G2/G3), `ProjectDatabase.md` (`UnitUnderTest`/`InterfaceModel` ≡ `TestEnvironment`).
- **IDM entities:** **`TestEnvironment`** (owns; bundles `UnitUnderTest + InterfaceModel`), **`Dependency`** (owns), `Function`, `Parameter`, `Variable`, `Reference`, `CallSite`, `Type`, `Stub`/`Driver`/`SkeletonTest`/`TestCase` (referenced, not owned), `Diagnostic`.
- **Compiler Profile elements:** **none directly** (intrinsic recognition is delegated to `IDependencyAnalyzer` via `intrinsic_functions.json`) — this is what keeps interface analysis compiler-neutral.
- **Engineering Decisions:** D-11 (truncation reported, never silent).
- **ADR:** ADR-011, ADR-003, ADR-012 (AR-03 deferred).
