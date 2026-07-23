# Contract: IReportGenerator

| | |
|---|---|
| **Architecture module** | Report Engine (**unchanged**); rendering delegated to `IExporter` **plugins** |
| **Layer** | L3 |
| **Binds to** | Architecture v1.1 `ReportEngine.md`; IDM v1.1 `Report.md` |
| **Key ADRs** | ADR-004 (AI content is optional + labeled), ADR-011 (call-tree traversal), ADR-008 |

---

## 1. Purpose
Aggregate results, coverage, diagnostics, and traceability into a **neutral `Report` model**, then render it to exportable formats (HTML / PDF / JUnit / Cobertura / JSON) via **exporter plugins**. Reports are the product's **evidence surface** — for engineers, for CI, and for certification auditors.

> **The purity rule (`ReportEngine.md`):** reports depend **only** on the Project Database snapshot. **No `CompilerProfile`, no AST, no compiler dependency.** A report must be reproducible from a revision alone.

## 2. Responsibilities
- Build the neutral `Report` model for a scope (project / environment / test case) at a **revision**: `summary` (pass/fail/blocked/crashed), `coverageSummary`, `diagnostics`, `traceability`, `trends`, `includedExecutions`.
- **Render** via `IExporter` plugins to one or more formats; store each as an `ArtifactRef`.
- **Localize at render time** (stored diagnostic text is invariant — see `IDiagnosticService`).
- Render call trees / type diffs **safely** — via `IGraphTraversal` (recursion must render as a marker, not an infinite tree).
- Clearly **label any AI content** and keep it out of the numbers.

## 3. Non-Responsibilities
- **Does not compute** results, coverage, or diagnostics — it **aggregates** what other modules produced.
- **Does not run or build** anything.
- **Does not read a `CompilerProfile` or the AST** (architecture rule — reports are compiler-independent).
- **Does not let AI affect any figure** — AI annotations are optional, labeled, and excluded from summaries.
- **Does not decide pass/fail** — `ITestRunner` did.

## 4. Consumes
| Entity | Notes |
|---|---|
| `ProjectSnapshot` | The immutable revision view (its **only** real input) |
| `TestExecution` | Verdicts, actual vs expected, failed comparisons |
| `CoverageResult` | Metrics, uncovered spans |
| `Diagnostic` | Normalized; rolled up |
| `TestEnvironment`, `TestCase`, `Function` | Scope + naming |
| `Stub` | Stub interactions |
| `AIContext` *(optional)* | **Labeled annotations only** — never affects figures |
| `IExporter` | **Plugins** — format rendering |

## 5. Produces
| Entity | Notes |
|---|---|
| **`Report`** | Neutral model: `summary`, `coverageSummary`, `traceability`, `trends`, `diagnostics`, `includedExecutions`, `aiAnnotations`, `renderedArtifacts` |
| Rendered artifacts | HTML / PDF / JUnit / Cobertura / JSON (`ArtifactRef` per format) |
| `Diagnostic` | Category `Internal` (report-generation failures) |

## 6. Public Operations

### `BuildReport`
- **Purpose:** Assemble the neutral report model for a scope + revision.
- **Inputs:** `ReportRequest { scope: Project|Environment|TestCase, scopeRef, revision, includeAI: bool, traversal, cancellation }`
- **Outputs:** `Report`
- **Errors:** `ScopeNotFound` (Error), `RevisionNotFound` (Error), `TraversalTruncated` (Warning)
- **Preconditions:** Revision committed; executions/coverage present (or explicitly absent).
- **Postconditions:** **Every summary figure traces to `includedExecutions`/`CoverageResult`s in the same revision** (IDM validation). **`aiAnnotations` are `authoritative=false` and never affect summary counts.** Deterministic given the snapshot.

### `Render`
- **Purpose:** Render the model to one or more formats via exporter plugins.
- **Inputs:** `RenderRequest { reportRef, formats: [Html|Pdf|JUnit|Cobertura|Json|…], locale?, revision }`
- **Outputs:** `{ artifacts: ArtifactRef[], diagnostics[] }`
- **Errors:** `ExporterNotRegistered` (Warning — that format is skipped), `RenderFailed` (Error)
- **Preconditions:** `Report` model built; exporter plugin registered for each requested format.
- **Postconditions:** **Deterministic given (model + exporter + locale)** — timestamps are **pinned to the revision**, not to wall-clock (a report rendered twice must be byte-identical, or CI diffs become noise). Localization happens **here**, not in stored data.

### `RenderCallTree` *(a report view)*
- **Purpose:** Render a call tree / dependency tree for display.
- **Inputs:** `{ rootFunction, maxDepth, maxNodes, traversal }`
- **Outputs:** `TreeView { nodes, backEdges, outcome }`
- **Errors:** `TraversalTruncated` (Warning)
- **Postconditions:** **MUST use `IGraphTraversal`** (ADR-011). **Recursion renders as a recursion marker, never an infinite tree** — this is the exact AR-08 scenario (a report renderer hanging on mutual recursion). Truncation is **shown to the user**, never hidden.

### `ComputeTrends`
- **Purpose:** Revision-over-revision deltas (pass rate, coverage).
- **Inputs:** `{ scopeRef, revisions[] }`
- **Outputs:** `TrendPoint[]`
- **Errors:** `RevisionNotFound` (Warning — that point is skipped)
- **Postconditions:** Deterministic; based on **immutable historical `TestExecution`/`CoverageResult` records** (which is precisely why they are never rewritten — ADR-006).

## 7. Dependencies
- `IProjectKnowledgeModel` (`ProjectSnapshot` — **its only real input**)
- `IExporter` **plugins** (format rendering)
- **`IGraphTraversal`** (call trees / type trees — ADR-011)
- `IDiagnosticService`
- Artifact Store

## 8. Forbidden Dependencies
`IProjectScanner` · `ILexer` · `IParser` · `ISemanticResolver` · `IInterfaceAnalyzer` · Generators · `ITestEnvironmentBuilder` · `ITestRunner` · `ICoverageProvider` · `ICompilerAdapter`/`ILinkerAdapter` · **`ICompilerProfileManager`** ← **notably forbidden**.
**Architecture rule (`ReportEngine.md`):** reports depend **only on the DB snapshot** — **no Profile, no AST, no compiler dependency**. `IAIProvider` is **not a dependency**: AI content arrives as `AIContext` **data** (optional), never as a call.

## 9. Thread Safety Requirements
- **Pure/read-only** over an immutable snapshot ⇒ trivially parallel.
- Multiple reports/formats render concurrently.
- Exporter plugins must be stateless (or declare their concurrency limit to `IPluginManager`).

## 10. Determinism Requirements
- Same snapshot + same exporter + same locale ⇒ **byte-identical rendered output** (D1).
- **Timestamps pinned to the revision**, never wall-clock; no hostnames, no absolute paths, no generation counters (all classic D1 leaks in report generators — they turn every CI diff into noise).
- Collections sorted deterministically.
- **AI annotations excluded from all figures** ⇒ enabling/disabling AI **cannot change a single number** (this is directly testable — see DoD).

## 11. Diagnostics Produced
| Code | Severity | Category | When |
|---|---|---|---|
| `CDI-RPT-0001` | Error | Internal | Scope/revision not found |
| `CDI-RPT-0002` | Warning | Internal | No exporter registered for a requested format |
| `CDI-RPT-0003` | Error | Internal | Render failed |
| `CDI-RPT-0004` | Warning | Internal | Call-tree/type-tree traversal truncated (**shown in the report**) |
| `CDI-RPT-0005` | Warning | Internal | Coverage absent for some executions (report shows "not measured", **not 0 %**) |
| `CDI-RPT-0006` | Info | Internal | AI annotations included and **labeled** |

## 12. Performance Expectations
- Report build: proportional to `includedExecutions` + coverage size.
- ⚠️ Large projects: snapshot + call-tree rendering can be costly (**deferred AR-03**). Use bounded traversals (already mandatory) and stream large tables.
- Target: a project report in **< 5 s** for a typical suite.
- Rendering is parallel across formats.

## 13. Definition of Done
- Acceptance Criteria pass.
- **Formats:** HTML, JUnit, and Cobertura exporters render correctly (CI-consumable).
- **AI-independence test (critical):** build a report **with AI enabled and disabled** ⇒ **every figure is identical**; only labeled annotations differ. This is an executable proof of ADR-004.
- **Recursion test:** a report over mutually-recursive code **renders a recursion marker** and does **not** hang (the AR-08 scenario).
- **Determinism test:** rendering the same revision twice ⇒ **byte-identical** artifacts (no wall-clock timestamps).
- **Architecture test:** no `CompilerProfile`, no AST reachable from this module.
- **Honesty test:** absent coverage renders as "not measured", never as 0 %.

---

## Data Ownership Statement
| | |
|---|---|
| **Consumes** | `ProjectSnapshot`, `TestExecution`, `CoverageResult`, `Diagnostic`, `TestEnvironment`, `TestCase`, `Function`, `Stub`, `AIContext` (**optional, labeled**), `IExporter` plugins |
| **Produces** | **`Report`** (neutral model), rendered format artifacts, `Diagnostic` |
| **Never Modifies** | Any source entity — it **aggregates**, never computes; verdicts, coverage numbers, and diagnostics are read-only |
| **Never Owns** | `TestExecution`, `CoverageResult`, `Diagnostic`, `AIContext` — it owns only the `Report` |
| **Never Depends On** | **`CompilerProfile`**, the **AST**, any compiler; generators; runner; **AI as a call** (AI arrives as optional data) |

## Acceptance Criteria
- ✓ Aggregates results, coverage, diagnostics, traceability, trends into a neutral `Report`
- ✓ **Depends only on the DB snapshot** — **no `CompilerProfile`, no AST, no compiler dependency**
- ✓ Renders HTML / PDF / JUnit / Cobertura / JSON via **exporter plugins**
- ✓ **Every figure traces to executions/coverage in the same revision**
- ✓ **AI annotations are labeled, `authoritative=false`, and excluded from every figure** — enabling AI **cannot change a number**
- ✓ **Call trees render recursion as a marker — never hang** (via `IGraphTraversal`)
- ✓ Truncated trees are **shown as truncated**, never presented as complete
- ✓ Absent coverage renders as **"not measured"**, never as 0 %
- ✓ Localizes at **render time** (stored text stays invariant)
- ✓ Trends built on **immutable** historical records
- ✓ **Deterministic: same revision ⇒ byte-identical output** (timestamps pinned to the revision)

## Failure Scenarios
| Scenario | Expected behaviour | Diagnostics | Recovery |
|---|---|---|---|
| **Mutually-recursive call tree** | Render a **recursion marker**; terminate | — (normal) | The AR-08 scenario — now safe (ADR-011) |
| Tree exceeds the node budget | Render partial + **"truncated" indicator** | `CDI-RPT-0004` | User raises the budget. **Never present partial as whole** |
| No exporter for a format | Skip that format; still produce the others | `CDI-RPT-0002` | Install the exporter plugin |
| **Coverage not measured** | Show **"not measured"** | `CDI-RPT-0005` | **Never render 0 %** — that would misrepresent an unmeasured suite as an uncovered one |
| **AI enabled vs disabled** | **Identical figures**; only labeled annotations differ | `CDI-RPT-0006` | Executable proof of AI-optionality (D2) |
| Report rendered twice | **Byte-identical** | — | Timestamps pinned to the revision; CI diffs stay clean |
| Historical revision requested | Renders from immutable records | — | Certification evidence is reproducible (ADR-006) |
| Very large project | Bounded traversals; streamed tables | `CDI-RPT-0004` if bounded | ⚠️ **Deferred AR-03** |

## Future Extension Points
- **New export format** (SARIF, custom XML, a certification template): a new **`IExporter` plugin**. **No contract change** (ADR-005).
- **New report section** (MISRA findings, AUTOSAR, requirements coverage): additive on the `Report` model; future analysis plugins raise their findings as `Diagnostic`s with new `code` namespaces (`CDI-MISRA-*`).
- **Localization:** add a language at render time — **stored data is unaffected**.
- **Traceability to requirements:** `Report.traceability` (`TraceLink`) already exists.
- **Trend dashboards / historical baselines:** built on immutable revisions.

## References
- **Architecture:** **`ReportEngine.md`** (*"Reports depend only on the DB snapshot — no Profile, AST, or compiler dependency"*; exporters are plugins; rendering is deterministic), `GraphTraversalContract.md` (**the call-tree renderer is a named consumer**), `AIIntegration.md` (AI content is optional + labeled), `Coverage.md`.
- **IDM entities:** **`Report`** (owns; `summary`, `coverageSummary`, `traceability`, `trends`, `diagnostics`, `includedExecutions`, **`aiAnnotations` (`authoritative=false`, never affect summary counts)**, `renderedArtifacts`), `TestExecution`, `CoverageResult`, `Diagnostic` (**localized at render, invariant in storage**), `AIContext`.
- **Compiler Profile elements:** **NONE — by design.** Depending on a profile here would break the architecture's report-purity rule.
- **Engineering Decisions:** D-05 (invariant stored text; localize at render), D-11 (report truncation honestly).
- **ADR:** **ADR-004** (AI optional/labeled), ADR-011, ADR-006 (immutable evidence ⇒ trustworthy trends), ADR-005, ADR-008.
