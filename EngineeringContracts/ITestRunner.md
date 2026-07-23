# Contract: ITestRunner

| | |
|---|---|
| **Architecture module** | Test Executor (**unchanged**); delegates the actual run to an `ITargetLauncher` **plugin** |
| **Layer** | L3 |
| **Binds to** | Architecture v1.1 `TestExecution.md`; IDM v1.1 `TestExecution.md` |
| **Key ADRs** | ADR-005 (launcher is a plugin), ADR-006 (immutable evidence), ADR-008 |

---

## 1. Purpose
Run the built test executable on a target — **host, simulator, hardware, or remote** — feed it the `TestCase` data, decode the driver's neutral **result protocol**, compare actual vs expected, and record an **immutable `TestExecution`** per case. It is the module that produces the **evidence**.

> **The target is a plugin (`ITargetLauncher`).** This module is target-agnostic: it knows the result *protocol*, not the *hardware*. Adding a debugger probe or a simulator adds no core code.

## 2. Responsibilities
- Load `TestCase` data and feed it to the data-parameterized driver (**no regeneration, no rebuild**).
- Launch the executable via the appropriate `ITargetLauncher` (host process / simulator / hardware probe / remote agent).
- **Decode the neutral result protocol** (`Stdout` / `MemorySection` / `Socket` / `DebuggerProbe`).
- **Compare** actual vs expected per the driver's `compareRules` (exact / member-wise / array / float tolerance) and set the **verdict**.
- Capture logs, stub interactions, timing; hand raw coverage output to `ICoverageProvider`.
- **Enforce timeouts** and capture crashes — a hanging or crashing target must be reported, never allowed to hang the pipeline.
- Record an **immutable** `TestExecution` per case (a re-run creates a **new** record — history is never rewritten).

## 3. Non-Responsibilities
- **Does not build** (`ITestEnvironmentBuilder`) or generate anything.
- **Does not decode coverage** (`ICoverageProvider`) — it *captures the raw stream* and hands it over.
- **Does not author or modify `TestCase`s** — it reads them as data.
- **Does not decide** whether a test *should* pass — it compares against the case's declared expectations.
- **Does not know the target hardware** — that is the launcher plugin.
- **Does not use AI** to interpret results.

## 4. Consumes
| Entity | Notes |
|---|---|
| `TestEnvironment` | `driver`, `stubs`, `buildConfig` |
| `TestCase` | `inputs`, `stubProgramming`, `expectedOutputs`, `compareRules`, `enabled` |
| `Driver` | `resultProtocol`, `inputBindingPlan`, `outputCapturePlan` |
| Executable artifact | From `ITestEnvironmentBuilder` |
| `BuildConfiguration` | `targetKind` (host/sim/hardware/remote) |
| `ITargetLauncher` | **Plugin** — how to run on this target |

## 5. Produces
| Entity | Notes |
|---|---|
| **`TestExecution`** | Immutable evidence: `status`, `actualOutputs`, `expectedOutputs` (**snapshot**), `failedComparisons`, `stubInteractions`, `durationMs`, `logsArtifact` |
| Raw coverage stream | `ArtifactRef` → handed to `ICoverageProvider` |
| `Diagnostic` | Category `Execution` |

## 6. Public Operations

### `RunCase`
- **Purpose:** Execute one `TestCase` and record the evidence.
- **Inputs:** `RunRequest { testCaseRef, environmentRef, executable: ArtifactRef, launcher, timeout, revision, cancellation }`
- **Outputs:** `TestExecution`
- **Errors:** `ExecutableMissing` (Error), `LaunchFailed` (Error), `Timeout` (→ `status=Timeout`), `Crashed` (→ `status=Crashed`), `ProtocolDecodeFailed` (Error)
- **Preconditions:** Environment `Built`; executable exists; `TestCase.enabled`.
- **Postconditions:** A `TestExecution` is created and is **immutable**. `expectedOutputs` is a **snapshot taken at run time** — so later edits to the `TestCase` never rewrite history. `status=Failed` ⇒ `failedComparisons` non-empty; `status=Passed` ⇒ empty (IDM validation). **No AI field influences `status`.**

### `RunAll`
- **Purpose:** Execute an environment's whole suite.
- **Inputs:** `{ environmentRef, filter?: tags/enabled, parallelism, timeout, revision, cancellation }`
- **Outputs:** `{ executions: TestExecution[], summary, diagnostics[] }`
- **Errors:** as `RunCase` (per case — **one crashing case must not lose the others' results**).
- **Postconditions:** Every enabled case yields exactly one `TestExecution`. Results are **deterministically ordered**. A crash in one case is **isolated**.

### `DecodeResults`
- **Purpose:** Turn the driver's raw protocol output into actual values.
- **Inputs:** `{ rawOutput, driver: Driver, environmentRef }`
- **Outputs:** `{ actualOutputs: ValueBinding[], stubInteractions[], diagnostics[] }`
- **Errors:** `ProtocolDecodeFailed` (Error)
- **Postconditions:** **Pure and deterministic.** Decoding uses the driver's `outputCapturePlan` (whose slot order **is** the wire layout) — a mismatch is an error, **never** a best-effort guess at which bytes are which.

### `Compare`
- **Purpose:** Produce the verdict for one case.
- **Inputs:** `{ actual[], expected[], compareRules[] }`
- **Outputs:** `{ status, failedComparisons[] }`
- **Errors:** none (a mismatch is a **result**, not an error).
- **Postconditions:** **Deterministic.** Float comparison honors the declared tolerance; struct comparison is member-wise using the **strategy-computed layout**; union comparison is byte-wise unless a member is named.

## 7. Dependencies
- `ITargetLauncher` (**plugin**: host/simulator/hardware/remote)
- `IProjectKnowledgeModel` (read cases/driver; publish `TestExecution`)
- `ICoverageProvider` (hand off the raw coverage stream)
- Artifact Store (executable, logs)
- `IDiagnosticService`

## 8. Forbidden Dependencies
`IProjectScanner` · `ILexer` · `IParser` · `ISemanticResolver` · `IInterfaceAnalyzer` · Generators · `ITestEnvironmentBuilder` *(it consumes the executable; no back-edge)* · `IReportGenerator` *(reports consume executions)* · `ICompilerAdapter`/`ILinkerAdapter` · `ICompilerProfileManager` · **`IAIProvider`**.
**Hard rule (ADR-004):** **AI must never influence a verdict.** A pass/fail is deterministic evidence.

## 9. Thread Safety Requirements
- Test cases may run **in parallel on the host**; on hardware, parallelism is typically **1** (a single probe/board) — the launcher plugin declares its concurrency limit and this module **must honor it**.
- Each case must be **isolated**: a crash in one must not corrupt another's result.
- Results are merged **deterministically** (sorted by test-case id), never in completion order.

## 10. Determinism Requirements
- Same executable + same test data + same target ⇒ **identical verdicts** (D1).
- **Results ordered deterministically**, never by completion order.
- `TestExecution` records are **immutable**; a re-run creates a **new** record (never rewrite evidence — this is what makes historical results trustworthy for certification).
- `expectedOutputs` is snapshotted at run time.
- ⚠️ Timing (`durationMs`) is inherently nondeterministic ⇒ it must be **excluded from determinism comparisons and from any content hash**.
- ⚠️ Float comparison must use the canonical numeric form (**deferred AR-10**).

## 11. Diagnostics Produced
| Code | Severity | Category | When |
|---|---|---|---|
| `CDI-RUN-0001` | Error | Execution | Executable missing / environment not built |
| `CDI-RUN-0002` | Error | Execution | Launch failed (probe not connected, sim unavailable) |
| `CDI-RUN-0003` | Error | Execution | **Test timed out** (`status=Timeout`) |
| `CDI-RUN-0004` | Error | Execution | **Target crashed** (`status=Crashed`) — with any captured fault info |
| `CDI-RUN-0005` | Error | Execution | Result protocol decode failed |
| `CDI-RUN-0006` | Warning | Execution | Stub call-count expectation not met |
| `CDI-RUN-0007` | Warning | Execution | Test case skipped (disabled / unsupported target) |
| `CDI-RUN-0008` | Warning | Execution | Raw coverage stream absent though coverage was requested |

## 12. Performance Expectations
- **Host:** thousands of cases per second; parallelize across cores.
- **Hardware:** flash/attach cost dominates — **batch cases into one image/session** rather than re-flashing per case.
- **Adding a test case ⇒ no rebuild** (data-parameterized) — only a re-run.
- Timeouts per case, configurable; a hung target is killed.

## 13. Definition of Done
- Acceptance Criteria pass.
- **Host end-to-end:** run a TASKING-built UUT on the host launcher with intrinsic emulation; pass/fail verdicts correct.
- **Failure tests:** timeout → `Timeout`; segfault/hardfault → `Crashed` (**other cases still run**); decode mismatch → `ProtocolDecodeFailed`.
- **Immutability test:** re-running creates a **new** `TestExecution`; the old one is unchanged.
- **Determinism test:** identical verdicts and ordering across runs (timing excluded).
- ⚠️ **Host-vs-target fidelity:** a differential harness is **deferred AR-24** — a wrong intrinsic emulation yields green host / red hardware. Do not assume host == target.

---

## Data Ownership Statement
| | |
|---|---|
| **Consumes** | `TestEnvironment`, `TestCase`, `Driver`, `Stub`, executable artifact, `BuildConfiguration.targetKind`, `ITargetLauncher` |
| **Produces** | **`TestExecution`** (immutable evidence), raw coverage stream (artifact), `Diagnostic` (category `Execution`) |
| **Never Modifies** | `TestCase` (**read-only** — user data is never rewritten); `Driver`/`Stub`; the executable; a published `TestExecution` |
| **Never Owns** | `CoverageResult` (Coverage Engine **decodes**; the runner only captures the raw stream), `Report`, `TestCase` |
| **Never Depends On** | Generators, builder, reports, L2 modules, **AI** (**AI never influences a verdict**) |

## Acceptance Criteria
- ✓ Runs on **host, simulator, hardware, and remote** via `ITargetLauncher` **plugins** — no target knowledge in this module
- ✓ Feeds `TestCase` data to the data-parameterized driver — **no rebuild per case**
- ✓ Decodes the neutral result protocol
- ✓ Compares actual vs expected per `compareRules` (exact / member-wise / array / float tolerance)
- ✓ **Isolates failures** — a crashing case does not lose the other cases' results
- ✓ Enforces timeouts; captures crashes — **a hung target never hangs the pipeline**
- ✓ Records **immutable** `TestExecution` (re-run ⇒ **new** record; history never rewritten)
- ✓ Snapshots `expectedOutputs` at run time (later `TestCase` edits don't rewrite history)
- ✓ Captures the raw coverage stream and hands it to `ICoverageProvider`
- ✓ **AI never influences a verdict** (ADR-004)
- ✓ Deterministic verdicts & ordering (timing excluded from hashes)

## Failure Scenarios
| Scenario | Expected behaviour | Diagnostics | Recovery |
|---|---|---|---|
| **Target crashes** (hardfault/segv) | `status=Crashed`; capture fault info + logs; **other cases still run** | `CDI-RUN-0004` | The crash *is* the finding — often the bug the test was written to catch |
| **Test hangs** (infinite loop) | Kill on timeout; `status=Timeout` | `CDI-RUN-0003` | Pipeline continues |
| Hardware probe not connected | Launch fails cleanly | `CDI-RUN-0002` | User connects the probe; **no false pass/fail is recorded** |
| Protocol decode mismatch | **Error — never guess which bytes are which** | `CDI-RUN-0005` | Driver/runner protocol version mismatch; rebuild |
| Expected ≠ actual | `status=Failed` with `failedComparisons` | — (a result, not an error) | The normal, valuable outcome |
| Float comparison at tolerance boundary | Honors the declared tolerance | — | ⚠️ Canonical float form — **deferred AR-10** |
| Stub call-count expectation unmet | Recorded in `stubInteractions`; fail if asserted | `CDI-RUN-0006` | Test intent clarified |
| Coverage requested but no raw stream | Warn; execution still valid | `CDI-RUN-0008` | Check the build's instrumentation |
| **Passes on host, fails on hardware** | Both recorded as separate `TestExecution`s (different `targetKind`) | — | ⚠️ Often an intrinsic-emulation divergence — **deferred AR-24** |

## Future Extension Points
- **New target** (new probe, new simulator, cloud HIL farm): a new **`ITargetLauncher` plugin**. **Zero core change** (ADR-005).
- **New result protocol** (RTT, semihosting): additive `Driver.resultProtocol` + a decoding launcher.
- **Batched/streamed execution on hardware:** internal to the launcher.
- **Flaky-test detection / re-run policy:** built on the **immutable execution history** (multiple `TestExecution`s per `TestCase` already exist).
- **Requirements traceability:** `Report.traceability` links executions to requirements.

## References
- **Architecture:** **`TestExecution.md`** (launcher plugins; the neutral result protocol; timeouts/crash capture), `Coverage.md` (raw stream hand-off), `DriverGeneration.md` (the protocol the driver emits).
- **IDM entities:** **`TestExecution`** (owns; immutable; `expectedOutputs` snapshot; `status=Failed ⇔ failedComparisons` non-empty; *"No AI field influences `status`"*), `TestCase` (read-only), `Driver` (`resultProtocol`), `Stub` (`stubInteractions`), `CoverageResult` (produced by the Coverage Engine from the raw stream), `Diagnostic`.
- **Compiler Profile elements:** **none directly.** *(Intrinsic **emulation** for host runs was baked into the stubs by `IStubGenerator` from `intrinsic_functions.json` — the runner is compiler-agnostic.)*
- **Engineering Decisions:** §2 deferred **AR-24** (intrinsic emulation conformance — host≠target risk), **AR-10** (float canonicalization).
- **ADR:** ADR-005, ADR-006 (immutable evidence), ADR-008, **ADR-004** (AI never influences a verdict).
