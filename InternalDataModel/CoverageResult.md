# Entity: CoverageResult

## Purpose
Coverage measured for an execution (or aggregated across executions), mapped back to source: statement, branch/decision, MC-DC, function, and call coverage, each anchored to `SourceSpan`s/`Statement`s so reports can highlight covered/uncovered code. (Equivalent to the architecture's `CoverageRecord`.)

## Owner module
**Coverage Engine** (delegates decoding to an `ICoverageProvider` plugin).

## Lifecycle
`Collected` (raw stream decoded via the instrumentation map) → `Mapped` → optionally `Aggregated` (merge across runs) → immutable per revision.

## Unique identifier
`id` = `"cov:<execution-id>"` for per-run, or `"cov:<environment-id>@<revision>"` for aggregate. Example: `"cov:exec:tc:env:util/checksum/001@rev_0007#1"`.

## Fields
> Plus common envelope fields.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `scope` | enum<Execution, TestCase, Environment, Function, Project> | Aggregation scope | No | Yes | `Execution` | `"Execution"` |
| `execution` | Ref<TestExecution> | Source run (per-run scope) | Yes | No | null | `"exec:…#1"` |
| `environment` | Ref<TestEnvironment> | Scope environment | Yes | No | null | `"env:util/checksum"` |
| `statement` | CoverageMetric | Statement coverage | No | Yes | — | `{covered:18,total:20,pct:90.0}` |
| `branch` | CoverageMetric | Branch/decision coverage | Yes | No | null | `{covered:6,total:8,pct:75.0}` |
| `mcdc` | CoverageMetric | MC-DC coverage | Yes | No | null | `{covered:3,total:5,pct:60.0}` |
| `function` | CoverageMetric | Function coverage | Yes | No | null | `{covered:1,total:1,pct:100.0}` |
| `call` | CoverageMetric | Call coverage | Yes | No | null | `{covered:2,total:3,pct:66.7}` |
| `uncoveredSpans` | list<SourceSpan> | Uncovered locations (for highlighting) | Yes | No | `[]` | `[{…}]` |
| `perStatement` | map<Ref<Statement>,uint> | Hit counts by statement | Yes | No | `{}` | `{"stmt:util.c#12:3":4}` |
| `instrumentationMapRef` | ArtifactRef | Map used for decoding | Yes | No | null | `"sha256:77aa…"` |
| `providerTag` | string | Neutral tag of the coverage provider | No | Yes | — | `"source-instrument"` |

`CoverageMetric` value object: `{ covered:uint, total:uint, pct:decimal }`.

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| TestExecution | **One-to-One** (per-run) | Coverage of one run. |
| Statement | **One-to-Many** | Hit counts anchor to statements. |
| Function/TestEnvironment/Project | **Many-to-One** | Aggregation targets. |
| Report | **Many-to-Many** | Reported/aggregated. |

## Producers / Consumers
Coverage Engine produces (via provider + instrumentation map). Report Engine renders coverage & trends; AI (read-only) may suggest vectors to close `uncoveredSpans`; the UI highlights source.

## Serialization / Persistence
Canonical JSON metrics + span lists; raw coverage streams and maps are artifacts. Project Database, revision-scoped and mergeable across runs.

## Validation rules
- Each `CoverageMetric.pct` consistent with `covered/total`.
- `mcdc` present only when the provider supports MC-DC.
- `perStatement` keys must resolve to `Statement`s in the same revision.
- Coverage never depends on AI; it is pure decode+map (see `Architecture/Coverage.md`).
