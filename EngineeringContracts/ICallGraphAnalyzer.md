# Contract: ICallGraphAnalyzer

| | |
|---|---|
| **Architecture module** | Interface Analyzer (**capability of — not a new module**) |
| **Layer** | L3 |
| **Binds to** | Architecture v1.1 `InterfaceAnalysis.md`, **`GraphTraversalContract.md`**; IDM v1.1 |
| **Key ADRs** | **ADR-011** (traversal contract — this is its most safety-critical consumer) |

---

## 1. Purpose
Answer one question, correctly and terminatingly: **"Starting from this unit under test, what does it call — directly and transitively?"** The result (`CallGraphSlice`) is what determines the **stub boundary**. It is a **derived view** over the `CallSite` records the Semantic Resolver already produced — it computes no new facts about the code.

> **Why this is its own contract:** the call graph is **cyclic** (recursion, mutual recursion) and it is the graph most likely to hang a naive implementation. AR-08 exists largely because of this walk.

## 2. Responsibilities
- Build the **call graph** as a derived view over all `CallSite` records (caller → callee edges).
- Compute a **`CallGraphSlice`** from a UUT: the bounded, transitive set of callees reachable from the entry function(s).
- Classify each edge's reachability: in-project (`Resolved`), external-undefined, indirect (function pointer), intrinsic, unresolved.
- **Detect and report recursion** (direct and mutual) as **back-edges — not errors**.
- Honor the `TestEnvironment.isolationPolicy`: `StrictUnit` (stop at the first callee) vs `Integration` (include internal callees).
- Report truncation **honestly** when a depth/node budget is hit.

## 3. Non-Responsibilities
- **Does not create `CallSite`s** — `ISemanticResolver` owns them. This module only **walks** them.
- **Does not decide what to stub** — it produces the reachable set; `IDependencyAnalyzer` classifies and `IStubGenerator` stubs.
- **Does not resolve indirect call targets** (undecidable in general) — it flags them for pointer-based stubbing.
- **Does not implement its own traversal** — it **uses `IGraphTraversal`** (ADR-011).
- **Does not read the AST or a `CompilerProfile`.**

## 4. Consumes
| Entity | Notes |
|---|---|
| `Function` | Entry point(s); callees |
| `CallSite` | The edges (`caller`, `calleeFunction`/`callee`, `isIndirect`, `isIntrinsic`, `resolutionStatus`) |
| `FunctionPointerType` | Signature for indirect calls |
| `TestEnvironment` | `unitUnderTest`, `isolationPolicy` |
| `Symbol` | Callee identity/linkage |

## 5. Produces
| Entity / output | Notes |
|---|---|
| `CallGraphSlice` | A **derived read-model** (not a new IDM entity — it is a view over `CallSite`s, per IDM `CallSite.md`) |
| `Diagnostic` | Category `InterfaceAnalysis` |

> **Produces no new persisted entity.** It feeds `IInterfaceAnalyzer`, which owns `Dependency`/`TestEnvironment`.

## 6. Public Operations

### `BuildSlice`
- **Purpose:** Compute the bounded transitive callee set from a UUT.
- **Inputs:** `SliceRequest { entryFunctions: Ref<Function>[], isolationPolicy, maxDepth, maxNodes, revision, traversal, cancellation }`
- **Outputs:** `CallGraphSlice { nodes: Ref<Function>[], edges: Ref<CallSite>[], backEdges: [(from,to)], external[], indirect[], intrinsic[], unresolved[], outcome: TraversalResult.outcome }`
- **Errors:** `EntryNotFound` (Error), `TraversalTruncated` (Warning — **must be surfaced**)
- **Preconditions:** `CallSite`s lowered for the revision; entry functions exist.
- **Postconditions:** **Uses `IGraphTraversal`** — visited set (T1), depth bound (T2), **iterative walk** (T3), **recursion recorded as back-edges, not errors** (T4), **deterministically ordered** nodes/edges (T5), node budget (T6). `outcome ≠ Completed` ⇒ the slice is **partial and must be reported as such** (a silently-truncated slice ⇒ an incomplete stub set ⇒ tests that pass for the wrong reason).

### `FindCallers`
- **Purpose:** Reverse edges — who calls this function? (impact analysis, reports)
- **Inputs:** `{ functionRef, maxDepth, revision, traversal }`
- **Outputs:** `{ callers: Ref<Function>[], outcome }`
- **Errors:** `TraversalTruncated` (Warning)
- **Postconditions:** Same traversal guarantees; deterministic order.

### `DetectRecursion`
- **Purpose:** Report recursion cycles reachable from a UUT.
- **Inputs:** `{ entryFunctions[], revision, traversal }`
- **Outputs:** `{ cycles: [Ref<Function>[]] }` — deterministically ordered
- **Errors:** none.
- **Postconditions:** **Recursion is a normal finding, never an error** (ADR-011 T4). Reported so generators and reports can render it as a recursion marker rather than an infinite tree.

## 7. Dependencies
- `IProjectKnowledgeModel` (read `Function`, `CallSite`, `Symbol`)
- **`IGraphTraversal`** (mandatory — ADR-011)
- `IDiagnosticService`

## 8. Forbidden Dependencies
`IProjectScanner` · `ILexer` · `IParser` · `ISemanticResolver` *(it reads the DB, not the resolver)* · Generators · `ITestRunner` · `ICoverageProvider` · `IReportGenerator` · `ICompilerAdapter` · `ICompilerProfileManager` · **`IAIProvider`**.
**Forbidden in source:** any hand-rolled recursive walk over the call graph (ADR-011; architecture test).

## 9. Thread Safety Requirements
- **Pure/read-only** over a DB snapshot ⇒ trivially parallel across environments.
- No shared mutable state; a traversal's visited set is per-call.

## 10. Determinism Requirements
- Same `CallSite` set + same entry + same budgets ⇒ **identical slice**, including node/edge **order** (D1, ADR-011 T5).
- Successors visited in **sorted `EntityId` order** — never hash-map or thread order.
- `backEdges` and `cycles` reported in a deterministic order.
- Truncation outcome is deterministic (the same budget truncates at the same point).

## 11. Diagnostics Produced
| Code | Severity | Category | When |
|---|---|---|---|
| `CDI-CG-0001` | Error | InterfaceAnalysis | Entry function not found |
| `CDI-CG-0002` | Info | InterfaceAnalysis | Recursion detected (direct/mutual) — **normal, not an error** |
| `CDI-CG-0003` | Warning | InterfaceAnalysis | Slice truncated (depth/node budget) — **stub set may be incomplete** |
| `CDI-CG-0004` | Warning | InterfaceAnalysis | Indirect call — target undecidable; pointer-based stub required |
| `CDI-CG-0005` | Warning | InterfaceAnalysis | Unresolved callee (no definition, no declaration) |

## 12. Performance Expectations
- Cost proportional to the **slice**, not the project (that is the point of bounding).
- Target: a slice for a typical UUT in **< 100 ms**.
- ⚠️ **Deferred AR-03:** the call graph is recomputed per query with no cache entity. If slices become a UI bottleneck, a materialized cache is an internal optimization — **no contract change** — but escalate before adding one.

## 13. Definition of Done
- Acceptance Criteria pass.
- **Cycle fixtures (mandatory):** direct recursion (`f→f`), mutual recursion (`a→b→a`), a deep chain, an indirect call, and an intrinsic call — **all terminate**.
- **Architecture test:** no hand-rolled recursion; `IGraphTraversal` is used.
- **Determinism test:** identical slices across runs/threads; shuffled input order changes nothing.
- **Honesty test:** a budget-truncated slice returns `DepthLimitExceeded`/`NodeBudgetExceeded` and the caller surfaces it.

---

## Data Ownership Statement
| | |
|---|---|
| **Consumes** | `Function`, `CallSite`, `Symbol`, `FunctionPointerType`, `TestEnvironment` (`isolationPolicy`) |
| **Produces** | `CallGraphSlice` (**derived view — not a persisted entity**), `Diagnostic` |
| **Never Modifies** | `CallSite` (owned by `ISemanticResolver`); `Function`; any entity |
| **Never Owns** | `CallSite`, `Dependency`, `TestEnvironment`, `Stub` — it owns **no** IDM entity |
| **Never Depends On** | L2 modules, generators, runner, coverage, reports, `CompilerProfile`, **AI** |

## Acceptance Criteria
- ✓ Builds a bounded transitive callee slice from a UUT
- ✓ **Terminates on direct and mutual recursion** (back-edges, not hangs)
- ✓ **Uses `IGraphTraversal`** — no hand-rolled recursion (ADR-011)
- ✓ Iterative walk — no stack overflow on deep chains
- ✓ Classifies external / indirect / intrinsic / unresolved callees
- ✓ Honors `isolationPolicy` (`StrictUnit` vs `Integration`)
- ✓ **Reports truncation honestly** — never presents a partial slice as complete
- ✓ Recursion is reported as **Info, not an error**
- ✓ Deterministic (sorted successors; stable slice) · Pure/read-only · Thread safe
- ✓ Creates **no** `CallSite`s (read-only over the resolver's output)

## Failure Scenarios
| Scenario | Expected behaviour | Diagnostics | Recovery |
|---|---|---|---|
| **Direct recursion** `f(){f();}` | Visited set stops re-expansion; back-edge recorded | `CDI-CG-0002` (Info) | Normal. Reports render a recursion marker |
| **Mutual recursion** `a→b→a` | Terminates; back-edge recorded | `CDI-CG-0002` | Normal — this is the AR-08 scenario, now safe |
| Very deep call chain | Iterative walk; no stack overflow; budget applies | `CDI-CG-0003` if exceeded | Raise the budget, or accept a bounded slice |
| **Slice truncated** | Return partial slice **with `outcome`** | `CDI-CG-0003` (Warning) | Caller **must not** treat it as complete — the stub set would be missing entries |
| **Indirect call** (function pointer) | Cannot resolve target; flag for pointer-based stubbing | `CDI-CG-0004` | `IStubGenerator` emits a callback-shaped stub |
| Intrinsic callee | Tagged; not a stub candidate in the normal sense | — | `IDependencyAnalyzer` classifies as `IntrinsicEmulate` |
| Unresolved callee | Flag | `CDI-CG-0005` | Likely a missing include or a genuinely external symbol |
| Entry function not found | Error | `CDI-CG-0001` | User picks a valid UUT |

## Future Extension Points
- **Materialized call-graph cache** (for AR-03 performance): internal; **no contract change**.
- **Indirect-call target inference** (points-to analysis): could refine `indirect[]`; the contract already models the uncertainty.
- **Cross-TU / whole-program slices:** already expressible (the graph spans TUs).
- **New edge kinds** (e.g. a coroutine/task edge): additive on `CallSite`.

## References
- **Architecture:** `InterfaceAnalysis.md` (call-graph slice → stub boundary), **`GraphTraversalContract.md`** (**G1 Call Graph**; rules T1–T6; the worked example uses `a→b→a`), `ProjectDatabase.md` (`CallEdge`/call graph is a derived view).
- **IDM entities:** `CallSite` (aggregates into the call graph), `Function`, `Symbol`, `FunctionPointerType`, `TestEnvironment`, `Diagnostic`.
- **Compiler Profile elements:** **none** — the call graph is pure IDM data. *(Intrinsic recognition already happened in `ISemanticResolver`.)*
- **Engineering Decisions:** **D-08** (traversal is an L0 capability, not a module), **D-09** (iterative, not merely cycle-guarded), **D-10** (cycles are data), **D-11** (truncation reported, never silent).
- **ADR:** **ADR-011**, ADR-012 (AR-03 deferred).
