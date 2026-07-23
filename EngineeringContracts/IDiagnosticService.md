# Contract: IDiagnosticService

| | |
|---|---|
| **Architecture module** | Project Database (owns `Diagnostic` identity + persistence per **OI6**) |
| **Layer** | L3 — but **callable from every layer** (L1–L4), because every stage raises diagnostics |
| **Binds to** | IDM v1.1 `Diagnostic.md`; Architecture v1.1 `ProjectDatabase.md` |
| **Key ADRs** | **ADR-008** (Diagnostic entity), ADR-004 (AI never produces one), D1 (determinism) |

---

## 1. Purpose
The **single, normalized path** through which every error, warning, and informational message in the product is raised, normalized, deduplicated, and persisted. `Diagnostic` is the **only** error shape in CAN Do It (law **L6**). This service is what makes that rule enforceable — and what makes diagnostics **deterministic**, which invariant D1 depends on.

> Without this, every module invents its own error type and leaks timestamps/paths/PIDs into persisted data — exactly the defect AR-15 identified.

## 2. Responsibilities
- Accept a raised diagnostic from **any** module (L1–L4) or from normalized toolchain output.
- **Normalize deterministically** (IDM `Diagnostic.md §Deterministic normalization`, mandatory):
  1. Strip absolute paths → project-relative `SourceSpan.fileRef`
  2. Strip timestamps, durations, PIDs, hostnames, temp-file names, memory addresses
  3. Strip tool-version banners and locale-dependent text (force the invariant form; **localize only at render time**)
  4. Canonicalize numbers per IDM `README §2.4`
  5. **Sort** collections by `(fileRef, startLine, startCol, code)`
  6. **Deduplicate** identical normalized diagnostics → increment `occurrenceCount`
- Compute the **stable content-hash id** (`diag:<scope>#<stableHash>`) over *normalized* content only.
- Preserve unnormalized bytes in `rawArtifact` (**excluded from hashing and determinism comparisons**).
- Enforce **severity semantics**: `Fatal` aborts the stage; `Error` marks the owning entity (e.g. `TranslationUnit.status=Error`).
- **Reject any diagnostic originating from the AI Advisor** (ADR-004 / OI6).
- Serve queries: by scope, severity, category, file.

## 3. Non-Responsibilities
- **Does not decide** whether a condition *is* an error — the raising module decides severity; this service normalizes and stores it.
- **Does not render or localize** — that is `IReportGenerator`/UI. Stored text is invariant.
- **Does not throw exceptions** as a control-flow mechanism for callers.
- **Does not suppress** on its own — suppression is configuration, recorded in `Diagnostic.suppressed`.
- **Does not produce advice.** AI output is `AIContext` (`authoritative=false`), never a `Diagnostic`.

## 4. Consumes
| Entity / input | From |
|---|---|
| Raw diagnostic reports | **Every** module (L1–L4) |
| Normalized toolchain output | `ICompilerAdapter.ParseDiagnostics`, `ILinkerAdapter` |
| `SourceSpan` / `Ref<File>` / `Ref<Symbol>` | For anchoring |

## 5. Produces
| Entity | Notes |
|---|---|
| `Diagnostic` | Normalized, deduplicated, deterministic, immutable. `authoritative` is **always `true`**. |

## 6. Public Operations

### `Raise`
- **Purpose:** Raise a single diagnostic; normalize and stage it.
- **Inputs:** `RaiseRequest { severity, category, origin, code, nativeCode?, message, primarySpan?, relatedSpans[]?, scopeKind, scopeRef, symbolRef?, rawArtifact?, producedBy, revision }`
- **Outputs:** `Ref<Diagnostic>`
- **Errors:** `InvalidScope` (scopeRef doesn't resolve), `AIOriginRejected` (**hard rejection**), `NormalizationViolation` (message still contains a path/timestamp/PID after normalization)
- **Preconditions:** Revision open; `producedBy` is **not** the AI Advisor; `primarySpan` present when `category ∈ {Preprocess, Parse, Semantic}`.
- **Postconditions:** Normalized; id = content hash of normalized content; **if an identical normalized diagnostic exists, `occurrenceCount` is incremented instead of a duplicate being created**. `severity=Fatal|Error` ⇒ the scoped entity's status reflects failure.

### `RaiseBatch`
- **Purpose:** Raise many at once (e.g. a compiler's whole output).
- **Inputs:** `RaiseBatchRequest { items[], revision }`
- **Outputs:** `Ref<Diagnostic>[]` — **sorted deterministically**
- **Errors:** as `Raise` (per item; a bad item does not discard the batch)
- **Postconditions:** The batch is sorted and deduplicated **as a set**, so output is independent of arrival/thread order (D1).

### `Normalize`
- **Purpose:** Normalize without persisting (used by adapters to pre-normalize tool output).
- **Inputs:** `RawDiagnostic`
- **Outputs:** `Diagnostic` (unpersisted)
- **Errors:** `NormalizationViolation`
- **Postconditions:** **Pure and deterministic** — same raw input ⇒ same normalized output, on every OS and locale.

### `Query`
- **Purpose:** Retrieve diagnostics for display/report/gating.
- **Inputs:** `DiagnosticQuery { revision, scopeRef?, severity?, category?, fileRef? }`
- **Outputs:** `Diagnostic[]` — deterministically ordered
- **Errors:** `RevisionNotFound`
- **Postconditions:** Read-only.

### `HasBlocking`
- **Purpose:** Ask whether a stage must not proceed.
- **Inputs:** `{ revision, scopeRef }`
- **Outputs:** `bool` (true if any `Fatal` or `Error`)
- **Postconditions:** Used by the Workflow Engine to gate stages. Pure query.

## 7. Dependencies
- `IProjectKnowledgeModel` (persistence — this service *is* its `Diagnostic` surface)
- Artifact Store (for `rawArtifact`)

## 8. Forbidden Dependencies
`ILexer` · `IParser` · `ISemanticResolver` · `IInterfaceAnalyzer` · Generators · `ITestRunner` · `ICoverageProvider` · `IReportGenerator` · `ICompilerProfileManager` · **`IAIProvider`**.
**Every module depends on this service; it depends on none of them.** It is a leaf, so that any module can raise a diagnostic without creating a cycle.

## 9. Thread Safety Requirements
- **Must be safe under heavy concurrent `Raise`** — every parallel TU worker raises diagnostics simultaneously. This is one of the hottest concurrent write paths in the product.
- Deduplication and `occurrenceCount` increments must be **race-free** (two threads raising the identical diagnostic ⇒ one record, `occurrenceCount=2`).
- The final persisted set must be **sorted deterministically**, so thread interleaving never affects output.

## 10. Determinism Requirements
**This module is load-bearing for invariant D1.** Two runs of the same inputs must produce a **byte-identical diagnostic set**.
- Normalization (all 6 steps) is **mandatory**, not best-effort.
- `message` must never contain: an absolute path, a timestamp, a duration, a PID, a hostname, a temp filename, a memory address, or locale-dependent text.
- Collections sorted by `(fileRef, startLine, startCol, code)`.
- The id is a hash of **normalized** content ⇒ the same problem re-detected yields the **same id** (dedupable, diffable across revisions).
- `rawArtifact` is **excluded** from hashing and from determinism comparisons.

## 11. Diagnostics Produced
*(This service produces `Diagnostic`s **on behalf of** every module. It raises these about itself:)*

| Code | Severity | Category | When |
|---|---|---|---|
| `CDI-DIAG-0001` | Error | Internal | `scopeRef` does not resolve |
| `CDI-DIAG-0002` | Error | Internal | **Diagnostic originated from AI** — rejected (ADR-004/OI6) |
| `CDI-DIAG-0003` | Error | Internal | Normalization violation (path/timestamp/PID survived into `message`) |
| `CDI-DIAG-0004` | Error | Internal | `primarySpan` missing for a `Preprocess`/`Parse`/`Semantic` diagnostic |
| `CDI-DIAG-0005` | Warning | Internal | `origin=Toolchain` without a `rawArtifact` (forensics lost) |

## 12. Performance Expectations
- `Raise` must be **cheap enough to call freely** — a hot path during parse (target: **< 10 µs** normalize + stage, amortized).
- Dedup lookup: **O(1)** by content hash.
- A pathological source file producing 100k diagnostics must not exhaust memory: cap + summarize (`occurrenceCount`, "N more of this kind") rather than storing unbounded duplicates.
- Normalization must not perform I/O.

## 13. Definition of Done
- Acceptance Criteria pass.
- **Determinism test (critical):** the same project on Windows and Linux, in different locales, with different thread counts ⇒ **byte-identical** diagnostic sets and ids.
- **Normalization lint:** a property test proves no persisted `message` contains a path/timestamp/PID/address.
- **Dedup test:** N threads raising the identical diagnostic ⇒ exactly 1 record, `occurrenceCount = N`.
- **AI rejection test:** an attempted `Raise` with `producedBy = AI Advisor` is rejected (`CDI-DIAG-0002`).
- **Architecture test:** no module anywhere defines its own error/warning type (L6).

---

## Data Ownership Statement
| | |
|---|---|
| **Consumes** | Raw diagnostic reports from **every** module; normalized toolchain output; `SourceSpan`/`Ref<File>`/`Ref<Symbol>` |
| **Produces** | `Diagnostic` — normalized, deduplicated, deterministic, immutable, `authoritative=true` |
| **Never Modifies** | Any other entity (it *reads* status to enforce `Fatal`/`Error` semantics; the owner writes it); a published `Diagnostic` |
| **Never Owns** | Any entity other than `Diagnostic`; the *decision* of what severity a condition has (the raiser decides) |
| **Never Depends On** | Any pipeline module; **AI** (and it actively **rejects** AI-originated diagnostics) |

## Acceptance Criteria
- ✓ Is the **single** path for every error/warning/info in the product (**no module defines its own error type**)
- ✓ Applies all 6 normalization steps — **mandatory, not best-effort**
- ✓ Persisted messages contain **no** absolute path, timestamp, PID, hostname, address, or locale text
- ✓ Deterministic: byte-identical diagnostic sets across runs, OSes, locales, and thread counts (**D1**)
- ✓ Content-hash ids ⇒ the same problem re-detected yields the same id (dedupable, diffable)
- ✓ Deduplicates race-free into `occurrenceCount`
- ✓ `Fatal` aborts the stage; `Error` marks the owning entity's status
- ✓ **Rejects AI-originated diagnostics** (ADR-004 / OI6)
- ✓ Preserves raw tool output in `rawArtifact`, excluded from hashing
- ✓ Thread safe under heavy concurrent raise · Cheap enough to call freely

## Failure Scenarios
| Scenario | Expected behaviour | Diagnostics | Recovery |
|---|---|---|---|
| Tool emits an absolute path/timestamp | Normalization strips it; raw kept in `rawArtifact` | — (normal) | Determinism preserved |
| Normalization fails to strip something | **Reject the diagnostic** and report the violation | `CDI-DIAG-0003` | Fix the normalizer — never persist nondeterministic text |
| AI tries to raise a diagnostic | **Hard reject** | `CDI-DIAG-0002` | AI must use `AIContext` (advice), not diagnostics |
| Two threads raise the identical diagnostic | One record; `occurrenceCount=2` | — | — |
| 100k diagnostics from one file | Cap + summarize; do not exhaust memory | Warning summary | User fixes the root cause |
| `Fatal` raised mid-stage | Stage **aborts**; revision records the failure; no partial publish | the Fatal itself | User fixes and re-runs |
| Parse diagnostic with no `SourceSpan` | Reject (a parse error must have a location) | `CDI-DIAG-0004` | Fix the raiser |
| Toolchain diagnostic with no raw artifact | Accept but warn (forensics degraded) | `CDI-DIAG-0005` | Adapter should attach raw output |

## Future Extension Points
- **New `category` / `severity` values:** additive IDM enums.
- **New `code` namespaces** (`CDI-MISRA-*`, `CDI-AUTOSAR-*`) for future analysis plugins — **no contract change**; they raise through this same service.
- **Suppression policies** (per-rule, per-file, per-project) already modeled by `Diagnostic.suppressed`; the policy engine is configuration.
- **Localization** happens at render time in `IReportGenerator`/UI — stored data stays invariant, so adding a language changes nothing here.
- **Diagnostic diffing across revisions** is free from the content-hash id (same problem ⇒ same id).

## References
- **Architecture:** `ProjectDatabase.md` (`Diagnostic` in the entity catalog), `CompilerIntegration.md` (`IToolchainAdapter.ParseDiagnostics` → normalized `Diagnostic`s), `ReportEngine.md` (rendering/localization).
- **IDM entities:** **`Diagnostic`** (identity, severity semantics, normalization rules, validation), `TranslationUnit.diagnostics`, `Report.diagnostics`, `SourceSpan`.
- **Compiler Profile elements:** **none directly** — but toolchain diagnostics carry `nativeCode` from the compiler and are normalized here.
- **Engineering Decisions:** **D-04** (many producers, neutral owner — OI6), **D-05** (normalization is mandatory, not best-effort).
- **ADR:** **ADR-008**, ADR-004, ADR-012 (AR-23 determinism conformance — this module is its biggest dependency, now fixed).
