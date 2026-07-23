# Contract: ICompilerDetector

| | |
|---|---|
| **Architecture module** | Compiler Detector (**unchanged**) |
| **Layer** | L1 (core orchestration) + detection **rules** supplied by each compiler plugin |
| **Binds to** | Architecture v1.1 `CompilerIntegration.md §Detection`, IDM v1.1 |
| **Key ADRs** | ADR-001 (data vs behavior), ADR-005 (plugins) |

---

## 1. Purpose
Decide **which `CompilerProfile` a project should be built with**, from evidence — never from a hard-coded compiler branch in the core. The core runs a scoring loop; **every detection signal is data or plugin-supplied**. This is what lets a new compiler become detectable without touching the core (ADR-001).

## 2. Responsibilities
- Collect detection **evidence** from the scan: toolchain executable names/paths, build-file flag dialects, macro fingerprints, file extensions, project-file format.
- Ask **each registered compiler plugin** to score the evidence (`ICompilerDetector.Score` in the plugin), then rank.
- Resolve the winner to a `ProfileRef` and pin it onto `BuildConfiguration.profileRef`.
- Report ambiguity/low confidence honestly rather than guessing.
- Support explicit **user override** — an override always wins and is recorded.

## 3. Non-Responsibilities
- **Does not contain compiler-identifying logic in the core.** No `if (exe == "ctc")` in this module — those signals live in the **plugin's** `DetectionSignal` data.
- **Does not load or validate profiles** — that is `ICompilerProfileManager`.
- **Does not invoke the toolchain** to probe (it may *request* a probe via `ICompilerAdapter.Probe`, but does not implement it).
- **Does not modify `BuildConfiguration`** beyond setting the detected `profileRef` (and only when authorized).

## 4. Consumes
| Entity / input | Notes |
|---|---|
| `BuildConfiguration` | Evidence: `harvestedFrom`, neutral defines/includes, `CompileCommand.originHash` |
| `File` | Inventory: extensions, project files, toolchain paths |
| `CompilerProfile` (available set, read-only) | Candidate profiles from `ICompilerProfileManager.Available()` |
| Plugin `DetectionSignal`s | Supplied by each `ICompilerPlugin.Detector` |

## 5. Produces
| Entity | Notes |
|---|---|
| `BuildConfiguration.profileRef` | The pinned profile (a **field update**, published in a new revision — L5) |
| `Diagnostic` | Category `Configuration` |

> It produces **no new entity**. It resolves one field. This is deliberate.

## 6. Public Operations

### `Detect`
- **Purpose:** Score all candidate profiles against the evidence and return a ranked result.
- **Inputs:** `DetectRequest { projectRef, configRef, files[], revision, cancellation }`
- **Outputs:** `DetectResult { ranked: [{ profileRef, score, matchedSignals[] }], best?: ProfileRef, confidence: High|Medium|Low|None, diagnostics[] }`
- **Errors:** `NoProfilesAvailable` (Fatal), `NoMatch` (Warning), `Ambiguous` (Warning)
- **Preconditions:** `IProjectScanner.Scan`+`Harvest` completed; ≥1 profile registered.
- **Postconditions:** `ranked` sorted by `(score desc, profileRef asc)` — **deterministic tie-break** (D1). No side effects: detection does **not** pin anything.

### `Resolve`
- **Purpose:** Pin the chosen profile onto the configuration.
- **Inputs:** `ResolveRequest { configRef, profileRef, source: Detected|UserOverride, revision }`
- **Outputs:** `ResolveResult { config: BuildConfiguration, diagnostics[] }`
- **Errors:** `ProfileNotFound` (Fatal), `ProfileInvalid` (Fatal — delegated from `ICompilerProfileManager.Validate`)
- **Preconditions:** `profileRef` resolves to a **validated** profile.
- **Postconditions:** `BuildConfiguration.profileRef` set; the choice and its `source` recorded for reproducibility; published in a new revision.

### `Explain`
- **Purpose:** Return the human-readable evidence trail for a detection (UI/report/audit).
- **Inputs:** `ExplainRequest { configRef, profileRef }`
- **Outputs:** `Explanation { matchedSignals[], rejectedCandidates[{profileRef, reason}] }`
- **Errors:** none (pure query).
- **Preconditions:** a prior `Detect` for this revision.
- **Postconditions:** Read-only; deterministic.

## 7. Dependencies
- `ICompilerProfileManager` (available + validated profiles)
- `IPluginManager` (registered `ICompilerPlugin.Detector` signals)
- `IProjectKnowledgeModel` (read `File`/`BuildConfiguration`; publish the pinned `profileRef`)
- `IDiagnosticService`
- `ICompilerAdapter.Probe` *(optional, only if a probe is authorized)*

## 8. Forbidden Dependencies
`ILexer` · `IParser` · `ISemanticResolver` · `IInterfaceAnalyzer` · Generators · `ITestRunner` · `ICoverageProvider` · `IReportGenerator` · **`IAIProvider`**.
**Also forbidden:** any hard-coded compiler identity in this module's source (architecture test enforces).

## 9. Thread Safety Requirements
- Stateless and **pure** apart from the single `Resolve` publish. `Detect` may score plugins in parallel; results merged deterministically.
- Safe to call concurrently for different configs.

## 10. Determinism Requirements
- Same evidence + same registered plugin set ⇒ **identical ranking**, always (D1).
- **Ties broken deterministically** by `profileRef` ascending — never by plugin load order, hash order, or thread completion order.
- Scores are computed from data; no wall-clock, no randomness, no filesystem-order dependence.

## 11. Diagnostics Produced
| Code | Severity | Category | When |
|---|---|---|---|
| `CDI-DETECT-0001` | Fatal | Configuration | No compiler profiles registered |
| `CDI-DETECT-0002` | Warning | Configuration | No profile matched the evidence |
| `CDI-DETECT-0003` | Warning | Configuration | Two+ profiles tied / confidence Low — user must choose |
| `CDI-DETECT-0004` | Fatal | Configuration | Chosen `profileRef` does not resolve |
| `CDI-DETECT-0005` | Info | Configuration | Detection succeeded (records the evidence trail) |
| `CDI-DETECT-0006` | Warning | Configuration | User override conflicts with strong contrary evidence |

## 12. Performance Expectations
- Detection is **evidence-scoring only**, never compilation: target **< 200 ms** for a typical project, independent of source size.
- Cost scales with *number of registered plugins*, not project size.
- An optional toolchain `Probe` (subprocess) must be **timeout-bounded** and is never on the fast path.

## 13. Definition of Done
- Acceptance Criteria pass.
- Architecture test: **zero** compiler names/identifying logic in this module (all signals come from plugin data).
- Determinism test: shuffle plugin registration order ⇒ identical ranking.
- Fixtures: TASKING project detected; ambiguous project reports `Ambiguous` rather than guessing; unknown compiler reports `NoMatch` and the pipeline degrades gracefully.

---

## Data Ownership Statement
| | |
|---|---|
| **Consumes** | `File`, `BuildConfiguration`, `CompilerProfile` (read-only), plugin `DetectionSignal`s |
| **Produces** | `BuildConfiguration.profileRef` (field resolution), `Diagnostic` |
| **Never Modifies** | `CompilerProfile` (immutable); `File`; any other `BuildConfiguration` field |
| **Never Owns** | Any entity. It owns a *decision*, not data. |
| **Never Depends On** | L2+ modules, generators, runner, coverage, reports, **AI** |

## Acceptance Criteria
- ✓ Detects the compiler from evidence (executables, flag dialect, macros, project format)
- ✓ **No compiler name appears in this module's code** — all signals are plugin data
- ✓ Ranks candidates with a deterministic tie-break
- ✓ Reports ambiguity instead of guessing
- ✓ Supports and records an explicit user override
- ✓ Pins `BuildConfiguration.profileRef` to a **validated** profile
- ✓ Produces `Diagnostic`s (incl. an evidence trail)
- ✓ Deterministic · Thread safe · Never invokes a compiler on the fast path

## Failure Scenarios
| Scenario | Expected behaviour | Diagnostics | Recovery |
|---|---|---|---|
| **Unsupported compiler** | Report `NoMatch`; do **not** guess a profile | `CDI-DETECT-0002` | Pipeline pauses at import; user selects a profile manually, or installs a plugin |
| Two profiles tie | Report `Ambiguous` with both candidates + evidence | `CDI-DETECT-0003` | User chooses; choice recorded as `UserOverride` |
| No profiles registered | Abort | `CDI-DETECT-0001` (Fatal) | Install a compiler plugin |
| Chosen profile fails validation | Abort; never proceed with an invalid profile | `CDI-DETECT-0004` (Fatal) | Fix/replace the KB data |
| User override contradicts evidence | **Honor the override**, but warn | `CDI-DETECT-0006` | User keeps or reverts; decision is recorded |
| Toolchain probe times out / not installed | Fall back to static evidence only | Warning | Detection still succeeds at lower confidence |
| Same evidence, different plugin load order | **Identical result** (deterministic tie-break) | — | — |

## Future Extension Points
- **New compiler** (GCC, IAR, TI, Keil, GHS, MSVC, Clang): ships a plugin with `DetectionSignal` data. **No core change, no contract change.**
- **New signal kind** (e.g. a compiler-version banner, an SDK marker): additive `DetectionSignal` type consumed generically by the scoring loop.
- **Confidence policy** (auto-accept threshold) is configuration, not code.
- **Multi-compiler projects** (different configs → different profiles): already expressible — `Detect`/`Resolve` operate **per `BuildConfiguration`**, not per project.

## References
- **Architecture:** `CompilerIntegration.md` (`ICompilerDetector`, `DetectionSignal`, detection table), `DataFlow.md` (Compiler Detection stage).
- **IDM entities:** `BuildConfiguration` (`profileRef`, `harvestedFrom`), `File`, `CompilerProfile`, `Diagnostic`.
- **Compiler Profile elements:** `toolchain` (executable fingerprints), `flags` (dialect shapes), `predefinedMacros` (macro fingerprints), `compiler`/`version`/`target` identity.
- **Engineering Decisions:** L1 law (no compiler name in core); AR-18 note (independence guards).
- **ADR:** ADR-001, ADR-005.
