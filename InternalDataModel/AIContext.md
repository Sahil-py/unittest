# Entity: AIContext

## Purpose
The **read-only snapshot bundle** the AI Advisor consumes plus the **non-authoritative advice** it produces. It is the strict seam that keeps AI a pure data consumer: AI reads an `AIContext` assembled from already-computed model data and emits `AdviceRecord`s. Nothing in the deterministic pipeline depends on this entity, and the product is fully functional with AI disabled.

## Owner module
**AI Advisor** (the only module that reads it and writes advice). Assembled from a `ProjectSnapshot` by the Advisor; never by a deterministic module.

## Lifecycle
`Assembled` (snapshot slice gathered) → `Consumed` (sent to an `IAiProvider`) → `Advised` (advice records attached) → optionally `Accepted` (a human promotes advice into a `TestCase`/note). If AI is disabled, this entity is simply never created.

## Unique identifier
`id` = `"aictx:<scope-id>/<seq>"`. Example: `"aictx:env:util/checksum/17"`.

## Fields
> Plus common envelope fields. **`authoritative` is always `false` for advice payloads.**

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `scopeRef` | Ref<TestEnvironment|Function|SkeletonTest|TestExecution|Report> | What the AI is advising about | No | Yes | — | `"env:util/checksum"` |
| `purpose` | enum<SuggestVectors, ExplainFailure, CoverageGaps, Summarize, Triage> | Why AI was invoked | No | Yes | — | `"SuggestVectors"` |
| `inputSnapshot` | JsonValue | Read-only, derived data given to AI (never raw source to "parse") | No | Yes | — | `{interface:{…},coverage:{…}}` |
| `provider` | string | AI provider plugin id | Yes | No | null | `"ai:local-model"` |
| `advice` | list<AdviceRecord> | Non-authoritative suggestions | No | Yes | `[]` | `[…]` |
| `accepted` | list<Ref<TestCase>> | Cases created from accepted advice | Yes | No | `[]` | `["tc:env:util/checksum/007"]` |
| `createdAt` | timestamp | When assembled | No | Yes | — | `"2026-07-13T10:05:00Z"` |

`AdviceRecord` value object: `{ id, kind: enum<TestVector,Explanation,Partition,Triage,Summary>, payload: JsonValue, confidence: decimal?, accepted: bool }`.

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| TestEnvironment/Function/SkeletonTest/TestExecution/Report | **Many-to-One** | AI advises about a scope. |
| TestCase | **One-to-Many** | Accepted advice promotes to cases. |
| CompilerProfile | **none** | AI never reads the profile or parses C. |

## Producers / Consumers
AI Advisor produces (from a `ProjectSnapshot`). The UI surfaces advice for human acceptance; accepted advice flows to `TestCase` (marked `author=AIAccepted`, then authoritative). No deterministic module consumes `AIContext` as input.

## Serialization / Persistence
Canonical JSON; the `inputSnapshot` is a derived, read-only slice (not raw files). Project Database, revision-scoped, always tagged `authoritative=false`.

## Validation rules
- `advice[*].accepted=false` until a human accepts; acceptance creates a `TestCase` and links it in `accepted`.
- `inputSnapshot` must contain **only derived model data** (interfaces, coverage, results) — never a request for the AI to parse source or emit compiler commands.
- No authoritative entity may reference an `AIContext`/`AdviceRecord` as a hard dependency.
- Removing AI (provider absent / `ai.enabled=false`) must leave all other entities valid and the pipeline complete.
