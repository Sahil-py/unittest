# Report Engine

Aggregates results + coverage + project model into reports and delegates rendering to **Export plugins**. Deterministic. Reads the DB only (no Profile, no AST, no compiler). **Does not depend on AI** (may *surface* accepted AI advice as annotations).

---

## 1. Responsibility

- Build a compiler-neutral `ReportModel` from a `ProjectSnapshot` (test results, coverage, requirements traceability, history/trends).
- Delegate **format rendering** to `IExporter` plugins (HTML dashboard, JSON, PDF, JUnit/CI XML, coverage XML/Cobertura, CSV).
- Support **traceability**: every reported pass/fail and coverage figure links back to a `TestCase → ExecutionResult → CoverageRecord → Revision → ProfileRef` (the evidence chain from `ProjectDatabase.md §4`).

---

## 2. Inputs / outputs

```
Input:  ProjectSnapshot (results + coverage + model) + selected IExporter[]
Output: ReportArtifact[] (rendered) + Report record (DB)
```

## 3. Public API (L0)

```csharp
interface IReportEngine {
    ReportModel Build(ProjectSnapshot snapshot, ReportScope scope);
    IReadOnlyList<ReportArtifact> Render(ReportModel model, IReadOnlyList<IExporter> exporters);
}
interface IExporter : IPlugin {
    ExportFormat Format { get; }                 // Html | Json | Pdf | JUnit | Cobertura | Csv | Custom
    ReportArtifact Render(ReportModel model, ExportOptions options);
}
```

## 4. Report content
- **Test summary:** pass/fail/blocked/crashed per UUT, actual vs expected, timing.
- **Coverage:** statement/branch/MC-DC/function/call, with source highlighting refs.
- **Traceability:** requirement ↔ test ↔ result ↔ coverage (for safety standards).
- **Trends:** revision-over-revision deltas (coverage %, pass rate).
- **Diagnostics:** normalized compiler/linker/parser diagnostics rolled up.
- **AI annotations (optional):** *accepted* advice shown as clearly-labeled annotations, never as authoritative results.

## 5. Standards-oriented exporters (roadmap-friendly)
Because exporters are plugins, safety-standard report packs (ISO 26262, DO-178C, MISRA summaries via a MISRA plugin) are added **without touching the engine** — the engine emits a neutral `ReportModel`; exporters shape it.

## 6. Rules
- **RE1** Reads DB snapshots only; no Profile, no AST, no compiler, no build.
- **RE2** Deterministic: same snapshot + same exporter ⇒ same report bytes (modulo timestamps, which are pinned to the revision).
- **RE3** AI content is optional, read-only, and labeled; disabling AI removes annotations but not the report.
- **RE4** New formats = new `IExporter` plugins (Open/Closed).
