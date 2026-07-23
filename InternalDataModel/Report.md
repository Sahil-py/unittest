# Entity: Report

> **Version:** 1.1
> **Modified because:** Accepted Finding **AR-15 — Diagnostic Entity**
> **Reason:** `Report.diagnostics : list<Ref<Diagnostic>>` referenced an entity that did not exist in v1.0. It now resolves to [Diagnostic](Diagnostic.md).
> **Backward Compatibility:** **Additive; no field changed.** `diagnostics` keeps its name, type, and optionality — the referenced target simply now exists. **MINOR** bump (1.0 → 1.1).
> **Migration Notes:** See [MigrationNotes.md](../MigrationNotes.md#ar-15--diagnostic-entity). No data migration required.

---

## Purpose
An aggregated, exportable view over results and coverage for a scope (test case, environment, or project) at a revision: pass/fail summary, coverage, traceability, trends, and normalized diagnostics. The `Report` entity is the neutral **model**; rendered formats (HTML/PDF/JUnit/Cobertura/JSON) are artifacts produced by Export plugins.

## Owner module
**Report Engine** (delegates rendering to `IExporter` plugins).

## Lifecycle
`Built` (model assembled from a `ProjectSnapshot`) → `Rendered` (format artifacts produced) → immutable; a new report is built per revision/scope.

## Unique identifier
`id` = `"report:<scope-id>@<revision>"`. Example: `"report:proj:ivi_headunit@rev_2026_0007"`.

## Fields
> Plus common envelope fields.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `scope` | enum<Project, Environment, TestCase> | Report scope | No | Yes | — | `"Project"` |
| `scopeRef` | Ref<Project|TestEnvironment|TestCase> | The scoped entity | No | Yes | — | `"proj:ivi_headunit"` |
| `revision` | RevisionId | Revision reported | No | Yes | — | `"rev_2026_0007"` |
| `summary` | ResultSummary | Pass/fail/blocked/crashed counts | No | Yes | — | `{passed:42,failed:1}` |
| `coverageSummary` | CoverageSummary | Rolled-up coverage metrics | Yes | No | null | `{statementPct:90.0}` |
| `traceability` | list<TraceLink> | Requirement ↔ test ↔ result links | Yes | No | `[]` | `[…]` |
| `trends` | list<TrendPoint> | Revision-over-revision deltas | Yes | No | `[]` | `[…]` |
| `diagnostics` | list<Ref<Diagnostic>> | Rolled-up build/parse diagnostics — **resolves to [Diagnostic](Diagnostic.md) as of v1.1** | Yes | No | `[]` | `["diag:tu:src/util.c@default#4f1a9c"]` |
| `includedExecutions` | list<Ref<TestExecution>> | Executions covered | No | Yes | `[]` | `["exec:…#1"]` |
| `aiAnnotations` | list<Ref<AIContext>> | Optional, clearly-labeled AI notes | Yes | No | `[]` | `[]` |
| `renderedArtifacts` | list<ArtifactRef> | Exported files (per format) | Yes | No | `[]` | `["sha256:aa..(html)"]` |

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| Project/TestEnvironment/TestCase | **Many-to-One** | Report scopes an entity. |
| TestExecution | **Many-to-Many** | Aggregates executions. |
| CoverageResult | **Many-to-Many** | Rolls up coverage. |
| **Diagnostic** | **Many-to-Many** | **(v1.1)** Rolls up normalized diagnostics; rendering localizes, stored data stays invariant. |
| AIContext | **Many-to-Many** (optional) | Annotations only. |

## Producers / Consumers
Report Engine produces the model; Export plugins render formats. The UI/CLI display; CI consumes JUnit/Cobertura artifacts; auditors consume traceability. AI content is optional and labeled.

## Serialization / Persistence
Neutral `Report` model in the Project Database; rendered format files in the Artifact Store. Revision-scoped so a report is a reproducible snapshot.

## Validation rules
- Every summary figure traces to `includedExecutions`/`CoverageResult`s in the same revision.
- `aiAnnotations` are `authoritative=false` and never affect summary counts.
- Reports depend only on the DB snapshot — no Profile, AST, or compiler dependency (see `Architecture/ReportEngine.md`).
- Rendering is deterministic given the model + exporter (timestamps pinned to the revision).
