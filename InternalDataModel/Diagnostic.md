# Entity: Diagnostic

> **Version:** 1.1 (new entity)
> **Modified because:** Accepted Finding **AR-15 — Diagnostic Entity**
> **Reason:** `TranslationUnit.diagnostics` and `Report.diagnostics` were typed `list<Ref<Diagnostic>>` in v1.0, but no `Diagnostic` entity existed — a dangling reference that violated the universal rule "all `Ref<>` must resolve" and left every error/warning in the system without an identity, owner, or persistence story.
> **Backward Compatibility:** **Additive.** No existing field changes type or cardinality. v1.0 records that left `diagnostics` empty/null remain valid. This is a **MINOR** schema bump (1.0 → 1.1) under `VersioningStrategy.md`.
> **Migration Notes:** See [MigrationNotes.md](../MigrationNotes.md#ar-15--diagnostic-entity). No data migration is required; `diagnostics` was optional and defaulted to `[]`.

---

## Purpose
A single normalized message produced anywhere in the pipeline — preprocessing, parsing, semantic resolution, interface analysis, generation, build (compiler/linker via a Toolchain Adapter), execution, or coverage decoding. `Diagnostic` gives every error, warning, and informational note **one identity, one shape, and one home**, so they can be persisted, deduplicated, aggregated into reports, anchored to source, and — critically — **normalized to be deterministic** so they never break the D1 reproducibility invariant.

This entity is the single home for *all* tool output that describes a problem. No module may invent its own error shape.

## Owner module
**Project Database** (persists). Diagnostics are **produced by many modules** but normalized through one path; the producing module is recorded in `producedBy` (the common envelope field) and in `origin`.

> This is the one entity with many producers and a neutral owner, by design: a diagnostic's authority comes from its producer, not from a single owning module. `OwnershipMatrix.md` records this explicitly.

## Lifecycle
`Raised` (a module or an external tool emits it) → `Normalized` (mapped to this shape; nondeterministic content stripped — see §Deterministic normalization) → `Attached` (to a TranslationUnit, Report, or other scope) → immutable per revision. Diagnostics are **never mutated**; a re-run produces a fresh set in a new revision.

## Unique identifier
`id` = `"diag:<scope-id>#<stableHash>"` where `stableHash` is a content hash over the **normalized** tuple `(origin, code, severity, category, primarySpan, normalizedMessage)`.

Example: `"diag:tu:src/util.c@default#4f1a9c"`.

Using the normalized content hash (not a counter) means:
- the **same problem re-detected produces the same id** (idempotent, dedupable, diffable across revisions), and
- ids are reproducible, satisfying D1.

## Fields
> Plus the common envelope fields from `README.md §2.1`.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `severity` | enum<Fatal, Error, Warning, Info, Hint> | How serious | No | Yes | — | `"Error"` |
| `category` | enum<Preprocess, Parse, Semantic, InterfaceAnalysis, Generation, Build, Link, Execution, Coverage, Profile, Plugin, Configuration, Internal> | Which pipeline concern raised it | No | Yes | — | `"Parse"` |
| `origin` | enum<Engine, Toolchain, Plugin> | Produced internally, by an external tool, or by a plugin | No | Yes | `Engine` | `"Toolchain"` |
| `code` | string | Stable, neutral diagnostic code | No | Yes | — | `"CDI-PARSE-0107"` |
| `nativeCode` | string | The external tool's original code, verbatim | Yes | No | null | `"E0021"` |
| `message` | string | Normalized, human-readable message | No | Yes | — | `"unresolved include 'io.h'"` |
| `primarySpan` | SourceSpan | Where the problem is | Yes | No | null | `{fileRef:"file:src/util.c",startLine:3,…}` |
| `relatedSpans` | list<RelatedSpan> | Secondary locations (e.g. "previous definition here") | Yes | No | `[]` | `[{span:{…},note:"first declared here"}]` |
| `scopeKind` | enum<TranslationUnit, File, Function, TestEnvironment, TestExecution, Project, BuildConfiguration> | What the diagnostic is attached to | No | Yes | — | `"TranslationUnit"` |
| `scopeRef` | Ref<TranslationUnit\|File\|Function\|TestEnvironment\|TestExecution\|Project\|BuildConfiguration> | The scoped entity | No | Yes | — | `"tu:src/util.c@default"` |
| `symbolRef` | Ref<Symbol> | Symbol the diagnostic concerns, if any | Yes | No | null | `"sym:util.c/crc32"` |
| `suppressed` | bool | Suppressed by configuration/policy | No | Yes | `false` | `false` |
| `occurrenceCount` | uint | Times this identical diagnostic was raised | No | Yes | `1` | `3` |
| `rawArtifact` | ArtifactRef | Unnormalized tool output, for forensics | Yes | No | null | `"sha256:9c2e…"` |

`RelatedSpan` (value object): `{ span: SourceSpan, note: string }`.

## Severity semantics (normative)
| Severity | Meaning | Pipeline effect |
|---|---|---|
| `Fatal` | The stage cannot continue | Stage aborts; revision commits with the failure recorded |
| `Error` | Correctness is compromised | Owning entity marked `Error` (e.g. `TranslationUnit.status=Error`); downstream consumers must not treat it as valid |
| `Warning` | Suspicious but usable | Pipeline proceeds |
| `Info` | Informational | Pipeline proceeds |
| `Hint` | Advisory/actionable suggestion | Pipeline proceeds |

`Fatal`/`Error` are the only severities that may block a stage. **AI never raises a Diagnostic** — advice lives in `AIContext` (`authoritative=false`); this keeps diagnostics deterministic.

## Deterministic normalization (normative — required by invariant D1)
Raw tool output is nondeterministic. Before a `Diagnostic` is persisted it **must** be normalized:

1. **Strip absolute paths** → all paths become project-relative and are expressed as a `SourceSpan.fileRef`, never as free text in `message`.
2. **Strip timestamps, durations, PIDs, hostnames, temp-file names, and memory addresses** from `message`.
3. **Strip tool-version banners and locale-dependent text**; force an invariant (non-localized) message form. Localization happens at *render* time in the Report Engine, never in stored data.
4. **Canonicalize numbers** in messages per `README.md §2.4` (same canonical numeric rules as all serialization).
5. **Sort** diagnostic collections by `(primarySpan.fileRef, startLine, startCol, code)` before persisting, so ordering does not depend on thread scheduling or tool emission order.
6. **Deduplicate** identical normalized diagnostics; increment `occurrenceCount` instead of appending duplicates.

The unnormalized text may be retained out-of-band in `rawArtifact` for forensics; it is **excluded from `stableHash` and from all determinism comparisons**.

> Consequence: two runs of the same inputs produce byte-identical diagnostic sets. This closes the determinism hole AR-23 identified for the diagnostics path.

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| TranslationUnit | **Many-to-One** | `TranslationUnit.diagnostics` — parse/resolve diagnostics. |
| Report | **Many-to-Many** | `Report.diagnostics` — rolled-up diagnostics. |
| File | **Many-to-One** | Anchored via `SourceSpan.fileRef`. |
| Symbol | **Many-to-One** | Optional subject of the diagnostic. |
| TestEnvironment / TestExecution / BuildConfiguration / Project | **Many-to-One** | Other attachment scopes. |

## Producers
Preprocessor, Parser, Semantic Resolver, Interface Analyzer, Stub/Driver/Skeleton Generators, Build Orchestrator (normalizing Toolchain Adapter output), Test Executor, Coverage Engine, Compiler Profile Provider (profile validation), Plugin Host (plugin faults). **Never the AI Advisor.**

## Consumers
Report Engine (aggregation/rendering/localization), UI (inline squiggles via `SourceSpan`), Workflow Engine (stage gating on `Fatal`/`Error`), CI exporters, AI Advisor (**read-only**, may explain a diagnostic but never create one).

## Serialization
Canonical JSON. `message` is the normalized invariant form. `rawArtifact` holds unnormalized bytes by reference and is never inlined.

## Persistence
Project Database, revision-scoped, immutable. Diagnostics from a superseded revision are retained for history.

## Validation rules
- `primarySpan` is required when `category ∈ {Preprocess, Parse, Semantic}` (these always have a source location); it may be null for `Build`/`Link`/`Configuration` diagnostics that are project-wide.
- `origin = Toolchain` ⇒ `nativeCode` **should** be populated and `rawArtifact` **must** be populated (forensics).
- `message` must contain no absolute path, timestamp, PID, hostname, or memory address (enforced by a normalization lint).
- `severity = Fatal|Error` ⇒ the `scopeRef` entity's status must reflect the failure (e.g. `TranslationUnit.status = Error`).
- `authoritative` is always `true` (diagnostics are deterministic engine/tool output, never AI output).
- `stableHash` must be computed over normalized content only.
