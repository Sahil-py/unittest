# Entity: TestExecution

## Purpose
The immutable **result** of running one `TestCase` (or a batch) on a target: actual outputs, pass/fail verdict, captured logs, stub-interaction record, timing, and a link to the coverage produced. It is the evidence record for reports and trends. (Equivalent to the architecture's `ExecutionResult`.)

## Owner module
**Test Executor** (delegates the run to a `ITargetLauncher` plugin).

## Lifecycle
`Queued` → `Running` → `Completed` (`Passed`/`Failed`/`Blocked`/`Crashed`/`Timeout`) → immutable. A re-run produces a **new** `TestExecution` in a new revision (history preserved).

## Unique identifier
`id` = `"exec:<testcase-id>@<revision>#<attempt>"`. Example: `"exec:tc:env:util/checksum/001@rev_2026_0007#1"`.

## Fields
> Plus common envelope fields.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `testCase` | Ref<TestCase> | The executed case | No | Yes | — | `"tc:env:util/checksum/001"` |
| `environment` | Ref<TestEnvironment> | Owning environment | No | Yes | — | `"env:util/checksum"` |
| `buildArtifact` | ArtifactRef | The executable that was run | No | Yes | — | `"sha256:ff01…"` |
| `targetKind` | enum<Host, Simulator, Hardware, Remote> | Where it ran | No | Yes | — | `"Host"` |
| `status` | enum<Passed, Failed, Blocked, Crashed, Timeout, Skipped> | Verdict | No | Yes | — | `"Passed"` |
| `actualOutputs` | list<ValueBinding> | Captured actual outputs | No | Yes | `[]` | `[{slot:"return",value:0}]` |
| `expectedOutputs` | list<ValueBinding> | Snapshot of expectations (for diff) | No | Yes | `[]` | `[{slot:"return",value:0}]` |
| `failedComparisons` | list<Comparison> | Slots where actual ≠ expected | Yes | No | `[]` | `[]` |
| `stubInteractions` | list<StubInteraction> | Recorded stub calls/args | Yes | No | `[]` | `[{stub:"…/crc32",calls:1}]` |
| `logsArtifact` | ArtifactRef | Captured stdout/diagnostics | Yes | No | null | `"sha256:2b9c…"` |
| `coverageResult` | Ref<CoverageResult> | Coverage produced by this run | Yes | No | null | `"cov:exec:…#1"` |
| `durationMs` | duration | Wall-clock/simulated duration | Yes | No | null | `12` |
| `startedAt` | timestamp | Run start | No | Yes | — | `"2026-07-13T10:00:00Z"` |

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| TestCase | **Many-to-One** | Many executions per case (history/targets). |
| TestEnvironment | **Many-to-One** | Belongs to one environment. |
| CoverageResult | **One-to-One** | Coverage for this run. |
| Stub | **Many-to-Many** | Records stub interactions. |
| Report | **Many-to-Many** | Aggregated into reports. |

## Producers / Consumers
Test Executor produces (decoding the driver's neutral result protocol). Coverage Engine attaches a `CoverageResult`; Report Engine aggregates; AI (read-only) may explain failures via `failedComparisons`/logs.

## Serialization / Persistence
Canonical JSON; logs/executable are artifacts. Project Database, revision-scoped and pinned to `buildArtifact` + `revision` + `profileRef` (reproducibility).

## Validation rules
- `status=Failed` ⇒ `failedComparisons` non-empty; `status=Passed` ⇒ empty.
- `expectedOutputs` is a snapshot taken at run time (so later edits to the `TestCase` do not rewrite history).
- Immutable: never updated in place; re-runs create new records.
- No AI field influences `status`.
