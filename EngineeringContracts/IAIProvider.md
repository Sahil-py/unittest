# Contract: IAIProvider

| | |
|---|---|
| **Architecture module** | AI Advisor (**unchanged**) — an **optional, removable side-car** |
| **Layer** | L4 (side-car; **outside the deterministic pipeline**) |
| **Binds to** | Architecture v1.1 `AIIntegration.md`; IDM v1.1 `AIContext.md` |
| **Key ADRs** | **ADR-004** (the deterministic pipeline never depends on AI) |

---

## 1. Purpose
Offer **optional, non-authoritative assistance**: suggest test vectors, explain a failure, propose values for coverage gaps, summarize, triage. It **consumes derived data and produces advice** — nothing more.

> **The four hard rules (ADR-004, non-negotiable):**
> 1. **AI is OPTIONAL.** The product must work **perfectly offline** with this plugin uninstalled.
> 2. **AI only consumes data.** It **never parses C**.
> 3. **AI never generates compiler or linker commands.**
> 4. **AI never replaces a deterministic module** — and **never produces a `Diagnostic`**, a verdict, a coverage number, or a build.
>
> Every AI output is `authoritative = false` until a **human accepts** it.

## 2. Responsibilities
- Assemble an **`AIContext`** from a **read-only `ProjectSnapshot`** — containing **only derived model data** (interface, coverage gaps, failure diffs, skeleton slots).
- Call an AI provider plugin (local model, hosted API, or none).
- Produce **`AdviceRecord`s** (`TestVector` / `Explanation` / `Partition` / `Triage` / `Summary`), always `authoritative = false`.
- Support **human acceptance**: an accepted advice becomes a `TestCase` with `author = AIAccepted` and `aiProvenance` retained.
- **Degrade to nothing** when disabled or absent — with no effect on any other module.

## 3. Non-Responsibilities
**This section is the contract.** AI **never**:
- parses, lexes, or preprocesses C (`ILexer`/`IParser`/`ISourceResolver` do);
- resolves symbols, types, or **layout** (`ISemanticResolver` / `ILayoutStrategy` do);
- decides what to stub (`IDependencyAnalyzer`) or generates stubs/drivers/skeletons (the Generators);
- **generates or influences a compiler/linker command line** (`ICompilerAdapter`/`ILinkerAdapter`);
- **determines a test verdict** (`ITestRunner`);
- **computes or influences a coverage number** (`ICoverageProvider`);
- **produces a `Diagnostic`** (`IDiagnosticService` **rejects** AI-origin diagnostics — OI6);
- **changes any figure in a report** (`IReportGenerator` labels AI content and excludes it from summaries);
- writes any authoritative entity.

## 4. Consumes
| Entity | Notes |
|---|---|
| `ProjectSnapshot` | **Read-only**, derived data only |
| `TestEnvironment` | Interface (inputs/outputs) |
| `SkeletonTest` | **Typed slots to fill** (the primary, safe AI surface) |
| `CoverageResult` | `uncoveredSpans` (for gap-closing suggestions) |
| `TestExecution` | `failedComparisons`, logs (for failure explanation) |
| `Report` | For summarization |

> **Never consumes:** the AST, a `TokenStream`, a `CompilerProfile`, or raw source for the purpose of parsing it.

## 5. Produces
| Entity | Notes |
|---|---|
| **`AIContext`** | `inputSnapshot` (derived data), `purpose`, `provider`, `advice[]`, `accepted[]` — **always `authoritative = false`** |
| `AdviceRecord` *(value object)* | `kind`, `payload`, `confidence`, `accepted` |

> **Produces no authoritative entity.** Not a `Diagnostic`, not a `TestCase` (until a human accepts), not a verdict, not a number.

## 6. Public Operations

### `IsAvailable`
- **Purpose:** Report whether AI is configured/enabled at all.
- **Inputs:** *(none)*
- **Outputs:** `bool`
- **Errors:** none.
- **Postconditions:** **Must be safe to call, and return `false`, when no AI plugin is installed.** Every caller must handle `false` as a **normal** state, not an error.

### `AssembleContext`
- **Purpose:** Build the read-only snapshot slice to send.
- **Inputs:** `{ scopeRef, purpose: SuggestVectors|ExplainFailure|CoverageGaps|Summarize|Triage, revision }`
- **Outputs:** `AIContext` (no advice yet)
- **Errors:** `ScopeNotFound` (Error), `SourceTextRejected` (**Error — see below**)
- **Preconditions:** AI enabled.
- **Postconditions:** `inputSnapshot` contains **only derived model data** — interfaces, coverage metrics, failure diffs, typed slots. **Raw source text must not be included.** ⚠️ This boundary is currently **rule-enforced, not type-enforced** (deferred **AR-20**): fields like `Macro.body` and `Function.signatureText` *are* source-ish. **Implement an explicit allow-list** and reject anything else. Sending customer source to a hosted provider is an IP/privacy incident, not a bug.

### `RequestAdvice`
- **Purpose:** Ask the provider for suggestions.
- **Inputs:** `{ context: AIContext, provider, timeout, cancellation }`
- **Outputs:** `AIContext` (with `advice[]`)
- **Errors:** `ProviderUnavailable` (Warning), `ProviderTimeout` (Warning), `ProviderError` (Warning), `MalformedAdvice` (Warning)
- **Preconditions:** Context assembled.
- **Postconditions:** All advice is **`authoritative = false`**, `accepted = false`. **Every failure here is a `Warning`** — AI failing must **never** fail a build, a run, or a report. Advice is **validated against the skeleton's typed slots** before being offered (a value that doesn't fit its slot's `Type` is rejected).

### `AcceptAdvice`
- **Purpose:** A **human** promotes advice into a real `TestCase`.
- **Inputs:** `{ aiContextRef, adviceId, revision, acceptedBy: user }`
- **Outputs:** `TestCase` (`author = AIAccepted`, `aiProvenance` set)
- **Errors:** `AdviceNotFound` (Error), `TypeMismatch` (Error — value doesn't fit the slot)
- **Preconditions:** **A human explicitly accepted it.** There is **no auto-accept path.**
- **Postconditions:** A `TestCase` is created by the **test-authoring flow** (not by this module) and becomes `authoritative = true` — because a human vouched for it. `aiProvenance` is retained for audit.

## 7. Dependencies
- `IProjectKnowledgeModel` (**read-only** snapshot)
- `IPluginManager` (the AI provider plugin)
- Artifact Store (read-only)

## 8. Forbidden Dependencies
**Everything else.** `IProjectScanner` · `ISourceResolver` · `ILexer` · `IParser` · `ISemanticResolver` · `IInterfaceAnalyzer` · `ICallGraphAnalyzer` · `IDependencyAnalyzer` · `IStubGenerator` · `IDriverGenerator` · `ISkeletonGenerator` · `ICompilerAdapter` · `ILinkerAdapter` · `ITestEnvironmentBuilder` · `ITestRunner` · `ICoverageProvider` · `IReportGenerator` · `ICompilerProfileManager` · `IDiagnosticService` *(it may not raise diagnostics)*.

**And — the rule that matters most — the dependency must never point the other way:**
> **No deterministic module may depend on `IAIProvider`.** This is enforced by an architecture test **and** by the D2 executable proof: **uninstall the AI plugin ⇒ the entire pipeline still completes.**

## 9. Thread Safety Requirements
- Advice requests are independent and may run concurrently.
- Provider plugins declare their concurrency; the Plugin Host honors it.
- **AI must never block the deterministic pipeline** — all calls are **async, timeout-bounded, and cancellable**. A hung provider must be abandoned, never waited on.

## 10. Determinism Requirements
**AI is explicitly exempt from D1 — and that is precisely why it is quarantined outside the pipeline.**
- AI output **may be nondeterministic** (a model can return different suggestions for the same prompt).
- Therefore: **no deterministic artifact may depend on AI output.** `AIContext` is `authoritative = false` and is **excluded from every determinism comparison and every content hash**.
- **D1 must hold with AI enabled *and* disabled**, producing **byte-identical** pipeline outputs in both cases. If enabling AI changes any artifact, verdict, coverage number, or report figure, **the architecture has been violated.**
- Accepted advice becomes deterministic **because a human froze it into a `TestCase`** — after which the AI is no longer in the loop.

## 11. Diagnostics Produced
**NONE.**

> **This module produces no `Diagnostic`s — by hard rule (ADR-004 / OI6).** `IDiagnosticService` **actively rejects** any diagnostic whose `producedBy` is the AI Advisor (`CDI-DIAG-0002`).
> AI failures surface as **advice-level warnings in the UI** (provider unavailable, timed out) — **never** as pipeline diagnostics, because a diagnostic is deterministic evidence and AI is not.

## 12. Performance Expectations
- **Never on the critical path.** All calls are async and cancellable.
- A slow/absent provider must not delay any build, run, or report by **even one millisecond**.
- Timeouts are aggressive and configurable; a hung provider is abandoned.
- Context assembly must be bounded (do not serialize a whole large project into a prompt).

## 13. Definition of Done
- Acceptance Criteria pass.
- **The D2 proof (the single most important test in the product):**
  > **Uninstall the AI plugin ⇒ import, parse, analyze, generate, build, run, cover, and report ALL still complete, producing byte-identical outputs.**
- **AI-neutrality test:** run the full pipeline with AI **enabled** and **disabled** ⇒ **every artifact hash, verdict, coverage number, and report figure is identical**.
- **Rejection test:** an attempt by AI to raise a `Diagnostic` is rejected (`CDI-DIAG-0002`).
- **Source-leak test:** `AssembleContext` **rejects** raw source text (allow-list enforced) — AR-20.
- **Architecture test:** **no deterministic module imports `IAIProvider`.**
- **Offline test:** with no network and no model, the product is fully functional.

---

## Data Ownership Statement
| | |
|---|---|
| **Consumes** | `ProjectSnapshot` (**read-only, derived data only**), `TestEnvironment`, `SkeletonTest`, `CoverageResult`, `TestExecution`, `Report` |
| **Produces** | **`AIContext`** + `AdviceRecord`s — **always `authoritative = false`** |
| **Never Modifies** | **Anything.** No authoritative entity, ever. |
| **Never Owns** | `TestCase` (created by the authoring flow **on human acceptance**), `Diagnostic` (**forbidden**), `TestExecution`, `CoverageResult`, `Report`, `Stub`, `Driver`, or any pipeline entity |
| **Never Depends On** | Any deterministic module. **And no deterministic module may depend on it.** |

## Acceptance Criteria
- ✓ **The product works perfectly with this plugin uninstalled** (D2 — the executable proof of ADR-004)
- ✓ **AI never parses C** — it consumes only derived model data
- ✓ **AI never generates a compiler or linker command**
- ✓ **AI never produces a `Diagnostic`** (rejected by `IDiagnosticService`)
- ✓ **AI never determines a verdict, a coverage number, or a report figure**
- ✓ All AI output is `authoritative = false` until a **human accepts** it
- ✓ **No auto-accept path exists** — acceptance is always human
- ✓ Accepted advice ⇒ `TestCase` with `author = AIAccepted` + retained `aiProvenance`
- ✓ Advice is **validated against typed skeleton slots** before being offered
- ✓ `AssembleContext` sends **only derived data** — **no raw source** (allow-list; AR-20)
- ✓ **Never on the critical path** — async, timeout-bounded, cancellable
- ✓ **Enabling AI changes no deterministic output whatsoever**
- ✓ **No deterministic module imports this interface** (architecture test)

## Failure Scenarios
| Scenario | Expected behaviour | Diagnostics | Recovery |
|---|---|---|---|
| **AI plugin not installed** | **Everything works.** `IsAvailable() = false`; AI features hidden | **none** | This is the **expected offline/default mode**, not a failure |
| Provider unreachable / no network | Advice unavailable; **pipeline unaffected** | none (UI warning only) | Retry later; nothing is blocked |
| Provider times out | Abandon the call | none (UI warning) | **Never delays a build/run/report** |
| Provider returns garbage / malformed advice | Reject it; offer nothing | none (UI warning) | **Never surface unvalidated advice as if it were authoritative** |
| Advice value doesn't fit its typed slot | **Reject** at validation | none (UI warning) | Typed skeleton slots are what make this catchable |
| **AI tries to raise a `Diagnostic`** | **Hard reject** | `CDI-DIAG-0002` (raised **by `IDiagnosticService`**, not by AI) | Architecture violation — fix the caller |
| **Context assembly would include raw source** | **Reject** (allow-list) | `SourceTextRejected` | ⚠️ **Deferred AR-20.** Source leaking to a hosted provider is an IP incident |
| AI suggests a **wrong expected value** | Human reviews before accepting | none | Human-in-the-loop is the safeguard. An accepted-but-wrong test is a *human* error, and is auditable via `aiProvenance` |
| **AI enabled vs disabled** | **Byte-identical pipeline outputs** | — | If not, **the architecture is broken** — treat as P0 |

## Future Extension Points
- **New AI provider** (local LLM, different vendor, on-prem): a new **plugin**. **No core change** (ADR-005).
- **New advice kind** (refactoring hints, MISRA explanations, requirement drafting): additive `AdviceRecord.kind`.
- **Air-gapped/local-only mode:** already the default posture; a local-model plugin needs no contract change.
- **Coverage-gap-directed suggestions:** consumes `uncoveredSpans` — but note the **gaps themselves are computed deterministically** by `ICoverageProvider`; AI only proposes values to close them.
- ⚠️ **Type-enforced snapshot surface (AR-20)** hardens `AssembleContext` when its RFC lands. Until then, enforce the allow-list by convention **and test it**.

## References
- **Architecture:** **`AIIntegration.md`** (AI is a read-only side-car; *AI only consumes data; AI never parses C; AI never generates compiler commands; AI never replaces deterministic modules*), `SystemOverview.md` (**invariant D2**: removing AI leaves the pipeline fully functional), `PluginArchitecture.md` (AI is a removable plugin), `ReportEngine.md` (AI content labeled + excluded from figures).
- **IDM entities:** **`AIContext`** (owns; `inputSnapshot` = *"only derived model data — never raw source to parse"*; `advice[]`; `accepted[]`; **`authoritative = false`**), `AdviceRecord`, `TestCase` (`author = AIAccepted`, `aiProvenance`), `SkeletonTest` (the typed fill target), `Diagnostic` (**AI may never produce one** — OI6).
- **Compiler Profile elements:** **NONE.** AI never reads a `CompilerProfile` (`AIContext.md`: *"AI never reads the profile or parses C"*).
- **Engineering Decisions:** the AI-optional law (**L3**), D-04 (OI6 — AI excluded from `Diagnostic` production), §2 deferred **AR-20** (type-enforced AI snapshot surface).
- **ADR:** **ADR-004** (the load-bearing decision this entire contract enforces), ADR-005, ADR-008.
