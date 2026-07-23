# Contract: ICoverageProvider

| | |
|---|---|
| **Architecture module** | Coverage Engine (**unchanged**) + a coverage **plugin** (`ICoverageProvider`) |
| **Layer** | L3 / Plugin |
| **Binds to** | Architecture v1.1 `Coverage.md`; IDM v1.1 `CoverageResult.md` |
| **Key ADRs** | ADR-005 (providers are plugins), ADR-004 (coverage is pure decode+map — no AI) |

---

## 1. Purpose
Measure which code a test suite actually exercised, and map it back to source: **statement, branch/decision, MC-DC, function, and call** coverage. Coverage is obtained either from **compiler-native** support (gcov-style) or from **source instrumentation** where the compiler has none. Either way, this module's job is **decode + map**, and it is **strictly deterministic**.

## 2. Responsibilities
- Declare the metrics it supports (**capability negotiation** — a provider that cannot do MC-DC must **say so**, not fake it).
- Supply **build requirements** before compilation: either a native coverage capability (a flag the adapter translates) **or** instrumented sources + an **instrumentation map**.
- **Decode** the raw coverage stream produced by a run.
- **Map** probes back to `Statement`s / `Expression`s (condition atoms for MC-DC) via the instrumentation map and `SourceSpan`s.
- Produce `CoverageResult` (per-execution) and **aggregate** across executions (per test case / environment / project).
- Identify `uncoveredSpans` for reports and (deterministically) for coverage-directed skeletons.

## 3. Non-Responsibilities
- **Does not run tests** (`ITestRunner`) — it decodes what a run produced.
- **Does not build** (`ITestEnvironmentBuilder`) — it *states requirements*; the builder applies them.
- **Does not compile or add flags itself** — the adapter translates the coverage capability.
- **Does not judge** whether coverage is "enough" (that is a report/policy concern).
- **Does not use AI.** Coverage is pure decode+map — deterministic evidence.
- **Does not modify the user's source** permanently (instrumentation produces *derived* sources; the original is never rewritten).

## 4. Consumes
| Entity | Notes |
|---|---|
| Raw coverage stream | From `ITestRunner` (artifact) |
| Instrumentation map | Produced at build time (artifact) |
| `TestExecution` | The run being measured |
| `Statement`, `Expression` | **Mapping targets** (`isConditionAtom` for MC-DC) |
| `Function` | `bodySpan` for function coverage |
| `BuildConfiguration` | `capabilities.coverage` (which metrics were requested) |
| `CompilerProfile` | Native-coverage capability (a flag exists?) — **capability only** |

## 5. Produces
| Entity | Notes |
|---|---|
| **`CoverageResult`** | `statement`/`branch`/`mcdc`/`function`/`call` metrics; `perStatement` hit counts; `uncoveredSpans`; `providerTag` |
| Instrumentation map | `ArtifactRef` (build-time output) |
| Instrumented sources | `ArtifactRef` (source-instrumentation mode only) |
| `Diagnostic` | Category `Coverage` |

## 6. Public Operations

### `DeclareCapabilities`
- **Purpose:** State which metrics this provider supports.
- **Inputs:** `{ profileRef }`
- **Outputs:** `CoverageCapabilities { statement, branch, mcdc, function, call: bool; mode: Native|SourceInstrumentation }`
- **Errors:** none.
- **Postconditions:** **Honest.** A provider that cannot do MC-DC returns `mcdc=false` — the pipeline then reports MC-DC as **unavailable** rather than producing a wrong number. **Never claim a metric you cannot correctly measure.**

### `PrepareBuild`
- **Purpose:** Supply what the build needs for coverage.
- **Inputs:** `{ environmentRef, requestedMetrics[], sources[], profileRef, revision }`
- **Outputs:** `BuildRequirements { capabilityFlags?: BuildCapabilities, instrumentedSources?: ArtifactRef[], instrumentationMap: ArtifactRef, diagnostics[] }`
- **Errors:** `MetricUnsupported` (Warning — degrade + report), `InstrumentationFailed` (Error)
- **Preconditions:** Sources available; environment analyzed.
- **Postconditions:** In **source-instrumentation** mode the original sources are **never modified in place**; instrumented copies are artifacts. **`#line` directives must be preserved** so diagnostics and coverage map to the *original* lines (⚠️ this is deferred risk **AR-22** — get it right or coverage highlights the wrong statements).

### `Decode`
- **Purpose:** Turn a raw coverage stream into mapped coverage.
- **Inputs:** `{ rawStream: ArtifactRef, instrumentationMap: ArtifactRef, executionRef, revision }`
- **Outputs:** `CoverageResult`
- **Errors:** `DecodeFailed` (Error), `MapMismatch` (Error — map does not match the binary that ran)
- **Preconditions:** The map corresponds to the **exact** executable that produced the stream.
- **Postconditions:** **Deterministic.** Probes mapped to `Statement`/`Expression` ids in the same revision. `CoverageMetric.pct` consistent with `covered/total`. **A map/binary mismatch is an error — never a best-effort mapping** (mismapped coverage is worse than none: it certifies the wrong lines).

### `Aggregate`
- **Purpose:** Merge coverage across executions.
- **Inputs:** `{ coverageResults: Ref<CoverageResult>[], scope: TestCase|Environment|Function|Project, revision }`
- **Outputs:** `CoverageResult` (aggregate scope)
- **Errors:** `IncompatibleResults` (Error — different revisions/maps)
- **Postconditions:** **Deterministic and order-independent** — merging A then B equals merging B then A (union of hit sets). This is essential: parallel test runs must aggregate to the same number every time.

## 7. Dependencies
- `IPluginManager` (provider registration/capability negotiation)
- `IProjectKnowledgeModel` (read `Statement`/`Expression`/`Function`; publish `CoverageResult`)
- `ITestRunner` (**raw stream** — passed in, not called)
- Artifact Store · `IDiagnosticService`

## 8. Forbidden Dependencies
`IProjectScanner` · `ILexer` · `IParser` · `ISemanticResolver` · `IInterfaceAnalyzer` · Generators · `ITestEnvironmentBuilder` *(it supplies requirements; it does not drive the build)* · `IReportGenerator` *(reports consume coverage)* · **`IAIProvider`**.
**Hard rule (ADR-004):** **coverage is pure decode+map — AI must never influence a coverage number.**

## 9. Thread Safety Requirements
- Decoding of different executions runs **in parallel**.
- **Aggregation must be order-independent and race-free** (a hit-set union).
- The instrumentation map is immutable/shared.

## 10. Determinism Requirements
- Same raw stream + same map ⇒ **identical `CoverageResult`** (D1).
- **Aggregation is commutative and associative** — parallel run order must never change the final percentage.
- `uncoveredSpans` emitted in a **deterministic (sorted)** order.
- Percentages computed from integer covered/total with a **fixed rounding rule** (a float formatting difference must not change a reported number).
- Probe→statement mapping is exact — an off-by-one in a `SourceSpan` silently mis-attributes coverage.

## 11. Diagnostics Produced
| Code | Severity | Category | When |
|---|---|---|---|
| `CDI-COV-0001` | Warning | Coverage | Requested metric unsupported by this provider — **reported, not faked** |
| `CDI-COV-0002` | Error | Coverage | Raw stream decode failed |
| `CDI-COV-0003` | Error | Coverage | **Instrumentation map does not match the executable that ran** |
| `CDI-COV-0004` | Error | Coverage | Source instrumentation failed |
| `CDI-COV-0005` | Warning | Coverage | Probe could not be mapped to a statement (dropped) |
| `CDI-COV-0006` | Warning | Coverage | No coverage data produced (test crashed before flush?) |
| `CDI-COV-0007` | Warning | Coverage | MC-DC requested but the provider supports only branch coverage |

## 12. Performance Expectations
- Decode: proportional to the **stream size**, not project size.
- ⚠️ **Deferred AR-02: `perStatement` hit-count maps explode** with suite size (executions × statements). Use sparse representations. **Do not invent a retention/tiering policy — escalate.**
- Aggregation must be incremental (merge as runs complete), not a whole-suite re-scan.
- Instrumentation adds build time and runtime overhead — must be **opt-in** per `BuildCapabilities`.

## 13. Definition of Done
- Acceptance Criteria pass.
- **Fixtures:** statement coverage on a simple UUT; branch coverage on if/else; **MC-DC on a compound condition** (`a && b || c`); function/call coverage; an uncovered branch appears in `uncoveredSpans` at the **correct source lines**.
- **Map-mismatch test:** running a stale map against a new binary **errors** (`CDI-COV-0003`) — never silently mismaps.
- **Aggregation test:** merge order does not change the result.
- **Honesty test:** a provider without MC-DC reports it **unavailable**, and the number is **not fabricated**.
- **Line-fidelity test:** with source instrumentation, coverage maps to the **original** line numbers (`#line` preserved — AR-22).

---

## Data Ownership Statement
| | |
|---|---|
| **Consumes** | Raw coverage stream, instrumentation map, `TestExecution`, `Statement`, `Expression`, `Function`, `BuildConfiguration.capabilities.coverage` |
| **Produces** | **`CoverageResult`**, instrumentation map + instrumented sources (artifacts), `Diagnostic` (category `Coverage`) |
| **Never Modifies** | **The user's source files** (instrumented copies are derived artifacts); `Statement`/`Expression` (read-only mapping targets); `TestExecution` |
| **Never Owns** | `TestExecution` (Test Executor), `Report` (Report Engine), `Statement`/`Expression` (Parser) |
| **Never Depends On** | Generators, builder (invocation), reports, L2 modules, **AI** (**AI never influences a coverage number**) |

## Acceptance Criteria
- ✓ Supports statement, branch/decision, **MC-DC**, function, and call coverage (per declared capability)
- ✓ **Declares capabilities honestly** — never fabricates a metric it cannot measure
- ✓ Works in **both** modes: compiler-native and source instrumentation
- ✓ **Never modifies the user's source in place**; preserves `#line` fidelity so coverage maps to original lines
- ✓ Decodes raw streams and maps probes to `Statement`/`Expression` exactly
- ✓ **Errors on a map/binary mismatch** — never mismaps
- ✓ Aggregation is **order-independent** (parallel runs ⇒ same number)
- ✓ Produces `uncoveredSpans` for reports and coverage-directed skeletons
- ✓ **Pure decode+map — no AI** (ADR-004)
- ✓ Deterministic (fixed rounding; sorted spans) · Thread safe
- ✓ Is a **plugin** — a new coverage technology adds no core code

## Failure Scenarios
| Scenario | Expected behaviour | Diagnostics | Recovery |
|---|---|---|---|
| Compiler has **no native coverage** | Fall back to **source instrumentation** | — (normal) | This is the designed path for many embedded compilers |
| **MC-DC requested, provider can't** | Report **unavailable** — do **not** substitute branch coverage and call it MC-DC | `CDI-COV-0007` | Install a capable provider. **A fabricated MC-DC number would fail an audit** |
| **Stale instrumentation map** | **Error** — refuse to map | `CDI-COV-0003` | Rebuild. Mismapped coverage certifies the wrong lines — worse than none |
| Test crashed before flushing coverage | Partial/no data; report honestly | `CDI-COV-0006` | Fix the crash; coverage for that case is absent, **not zero-but-claimed** |
| Instrumentation shifts line numbers | **Must not happen** — `#line` preserved | `CDI-COV-0004` if it does | ⚠️ **Deferred AR-22.** Coverage highlighting the wrong lines destroys trust |
| Probe maps to no statement | Drop + warn | `CDI-COV-0005` | Usually a map/source drift |
| Huge suite ⇒ enormous hit maps | Sparse storage | — | ⚠️ **Deferred AR-02** — escalate; do not invent tiering |
| Parallel runs aggregated in different orders | **Identical result** | — | Order-independent union (required) |

## Future Extension Points
- **New coverage technology** (hardware trace, ETM, object-code coverage for DO-178C Level A): a new **provider plugin**. **No core change** (ADR-005).
- **New metric** (e.g. call-return, object-code): additive on `CoverageResult` (optional fields).
- **Coverage-directed test generation:** consumes `uncoveredSpans` — deterministic, **AI-free** (AI may *suggest*, but the gaps themselves are computed).
- **Coverage trends across revisions:** `Report.trends` already models it; `CoverageResult` is revision-scoped.
- ⚠️ **Sparse/tiered storage (AR-02)** and **instrumentation build contract (AR-22)** plug in behind this contract when their RFCs land.

## References
- **Architecture:** **`Coverage.md`** (native vs source-instrumentation providers; the instrumentation map; decode+map), `TestExecution.md` (raw stream hand-off), `DriverGeneration.md` (`coverageHooks`), `ReportEngine.md` (consumer).
- **IDM entities:** **`CoverageResult`** (owns; `statement`/`branch`/`mcdc`/`function`/`call` metrics, `perStatement`, `uncoveredSpans`, `instrumentationMapRef`, `providerTag`; *"Coverage never depends on AI; it is pure decode+map"*), `Statement` (`isDecisionPoint`, `branchCount`), `Expression` (`isConditionAtom` — MC-DC), `TestExecution`, `Function` (`bodySpan`), `Diagnostic`.
- **Compiler Profile elements:** `compiler_flags.json` (a **native coverage capability**, if the compiler has one — translated by `ICompilerAdapter`), `capabilities` (does this compiler support coverage natively?).
- **Engineering Decisions:** §2 deferred **AR-02** (coverage storage scaling), **AR-22** (source-instrumentation build contract).
- **ADR:** ADR-005, **ADR-004**, ADR-008.
