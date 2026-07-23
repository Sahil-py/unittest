# AI Integration

> **AI is OPTIONAL.** The entire product works perfectly offline with AI absent.
> **AI only consumes data.** It never parses C, never generates compiler/linker commands, never replaces a deterministic module, and never produces authoritative results.

---

## 1. Position in the architecture

The **AI Advisor** is a **side-car** that hangs off the read-only edge of the system. It reads `ProjectSnapshot`s, results, coverage, and skeletons; it writes only **`AdviceRecord`s** (non-authoritative). A human accepts advice to turn it into real data (e.g. a `TestVector`).

```
Deterministic core ──writes──▶ Project Database ──read-only snapshot──▶ AI Advisor ──advice──▶ AdviceRecord
                                      ▲                                                           │
                                      └──────────── user ACCEPTS advice ─────────────────────────┘
                                                    (becomes TestVector / note)
```

There is **no arrow from any deterministic module into the AI Advisor.** (Dependency rule §Q11.)

---

## 2. What AI may and may not do

| AI MAY (consume data, suggest) | AI MUST NOT |
|---|---|
| Suggest test vectors to fill skeletons / raise coverage | Parse or lex C source |
| Explain a failing test or a diagnostic in plain language | Generate compiler/linker/assembler commands |
| Propose boundary/equivalence partitions | Decide pass/fail or compute coverage |
| Triage/cluster failures; summarize a report | Write to authoritative DB entities |
| Suggest stub return values (as advice) | Replace Parser/Resolver/Generators/Build/Executor/Coverage |
| Draft requirement↔test traceability hints | Be required for any feature to work |

**Hard rule:** removing the AI plugin and setting `ai.enabled=false` leaves a fully functional product with identical deterministic outputs (Invariant D2).

---

## 3. Contracts (L0)

```csharp
interface IAiProvider : IPlugin {            // a swappable backend (local model, hosted API, none)
    bool IsAvailable { get; }
    AiResponse Complete(AiRequest request);  // text/JSON in, text/JSON out — NO tool execution
    ProviderCapabilities Capabilities { get; }
}

interface IAiAdvisor {                        // the only module that talks to IAiProvider
    IReadOnlyList<AdviceRecord> SuggestTestVectors(TestCaseSkeleton skel, ProjectSnapshot ctx);
    IReadOnlyList<AdviceRecord> ExplainFailure(ExecutionResult result, ProjectSnapshot ctx);
    IReadOnlyList<AdviceRecord> SuggestCoverageGaps(CoverageModel cov, ProjectSnapshot ctx);
    AdviceRecord Summarize(ReportModel report);
}
record AdviceRecord(AdviceId Id, AdviceKind Kind, object Payload, string Provider,
                    double? Confidence, bool Accepted /*=false until a human accepts*/);
```

- `IAiProvider` is a **plugin** (local LLM, hosted API, or none). No provider ⇒ `IAiAdvisor` is not registered.
- The Advisor builds prompts from **already-computed, structured data** (snapshots, skeletons, results). It never receives raw source to "understand C" — it receives the *model* the deterministic pipeline produced.

---

## 4. Data-flow guarantees

1. **Read-only input:** the Advisor only gets `ProjectSnapshot`/DTOs (immutable). It cannot mutate the model.
2. **Advice-only output:** everything AI produces is an `AdviceRecord` tagged `Accepted=false`, provider-labeled, and confidence-scored.
3. **Human-in-the-loop promotion:** accepting advice is an explicit deterministic action that copies the payload into a real entity (`TestVector`, note). The provenance (`Provider`, `AdviceId`) is retained for audit.
4. **Offline default:** `ai.enabled=false` by default in safety contexts; CI runs with AI off to prove determinism.

---

## 5. Privacy, safety & determinism
- **No network required:** a local-model provider satisfies air-gapped environments; the hosted provider is opt-in.
- **No AI in the evidence chain:** results, coverage, and reports are computed without AI, so certification evidence is AI-free.
- **Auditability:** accepted advice is traceable; reports label AI-originated content distinctly.
- **Replaceable:** swap providers or remove AI entirely with zero impact on deterministic modules (Open/Closed + AI-Optional).

---

## 6. Why this design
It gives users AI leverage (faster test authoring, failure triage) **without** compromising the two things a safety-critical tool must guarantee: **determinism** and **offline operability**. AI is a productivity layer on top of a provably deterministic core, never a load-bearing dependency.
