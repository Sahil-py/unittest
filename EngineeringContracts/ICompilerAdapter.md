# Contract: ICompilerAdapter

| | |
|---|---|
| **Architecture module** | Toolchain Adapter — **compile/assemble** (a **plugin**; `IToolchainAdapter` in `CompilerIntegration.md`) |
| **Layer** | Plugin (invoked by the Build Orchestrator) |
| **Binds to** | Architecture v1.1 `CompilerIntegration.md`, `build_process.md` (KB) |
| **Key ADRs** | **ADR-001** (behavior = plugin), ADR-008 (normalized diagnostics), ADR-005 |

---

## 1. Purpose
The **only** component allowed to know how to actually invoke a real compiler. It translates **neutral build intent** (`BuildCapabilities` + effective defines/includes) into that compiler's **actual flags**, runs the compiler/assembler process, and **normalizes its output into `Diagnostic`s**.

> **This is where the raw compiler flags live — and the only place.** The IDM stores *capabilities*, never flags (`BuildConfiguration` validation rule). This adapter is the translation boundary. It is a **plugin**, so adding a compiler adds no core code.

## 2. Responsibilities
- **Translate neutral capabilities → concrete flags** using `CompilerProfile.flags` (`compiler_flags.json`, `assembler_flags.json`), honoring `requiredForUnitTesting` tags.
- Assemble the command line: flags + effective `defines` + effective `includeDirs` + input/output paths (from the TU's **effective** settings — ADR-009).
- **Invoke** the compiler/assembler as a subprocess, with a **timeout** and cancellation.
- **Parse and normalize** the tool's stdout/stderr into `Diagnostic`s (`origin=Toolchain`, `nativeCode` preserved, raw bytes → `rawArtifact`) via `IDiagnosticService.Normalize`.
- `Probe()` — report the toolchain's version/paths (for detection and reproducibility).
- Produce object artifacts (content-addressed).

## 3. Non-Responsibilities
- **Does not link** (`ILinkerAdapter`).
- **Does not decide *what* to build** (`ITestEnvironmentBuilder`).
- **Does not generate source** (the Generators).
- **Does not choose** the compiler (`ICompilerDetector`).
- **Does not leak flags back into the IDM** — flags exist only inside this adapter and its command line.
- **Does not interpret** the compiler's semantics (it is a process wrapper + translator).

## 4. Consumes
| Entity / input | Notes |
|---|---|
| `CompilerProfile` | **`flags`** (compile/assemble catalog), **`toolchain`** (executables, extensions, invocation shapes, env vars) |
| `BuildConfiguration` | `capabilities` (neutral intent), `targetKind` |
| `TranslationUnit` | **`effectiveDefines`**, **`effectiveIncludeDirs`** (ADR-009) |
| Source artifacts | Generated stubs/drivers + project sources |

## 5. Produces
| Entity / output | Notes |
|---|---|
| Object artifacts | `ArtifactRef` (content-addressed) |
| **`Diagnostic`** | **Normalized** (category `Build`, `origin=Toolchain`) |
| `ToolchainProbe` | Version/paths (recorded in the revision for reproducibility) |

## 6. Public Operations

### `Compile`
- **Purpose:** Compile one translation unit.
- **Inputs:** `CompileRequest { tuRef | sourceArtifact, effectiveDefines, effectiveIncludeDirs, capabilities, outputPath, profileCtx, timeout, cancellation }`
- **Outputs:** `CompileResult { objectArtifact: ArtifactRef?, diagnostics: Diagnostic[], exitCode, outcome: Succeeded|Failed|TimedOut|Cancelled }`
- **Errors:** `ToolNotFound` (Fatal), `CompileFailed` (Error), `Timeout` (Error), `FlagTranslationFailed` (Error)
- **Preconditions:** `CompilerProfile` validated; toolchain installed and probed; effective settings resolved.
- **Postconditions:** Output is **content-addressed**. **All tool output is normalized into `Diagnostic`s** — no raw text leaks into the model. **⚠️ A timeout MUST be enforced** (a hung compiler must never hang the pipeline — this is the mitigation for deferred risk AR-16).

### `Assemble`
- **Purpose:** Assemble a `.s`/`.asm` input.
- **Inputs:** `AssembleRequest { sourceArtifact, capabilities, outputPath, profileCtx, timeout, cancellation }`
- **Outputs:** `AssembleResult { objectArtifact, diagnostics[], outcome }`
- **Errors:** as `Compile`.
- **Postconditions:** As `Compile`.

### `TranslateCapabilities`
- **Purpose:** Turn neutral intent into this compiler's flags (**the translation boundary**).
- **Inputs:** `{ capabilities: BuildCapabilities, profileRef, purpose: Compile|Assemble }`
- **Outputs:** `FlagList` (raw, compiler-specific — **lives only here**)
- **Errors:** `UnsupportedCapability` (Warning — degrade + report), `FlagTranslationFailed` (Error)
- **Postconditions:** **Deterministic**: same capabilities + same profile ⇒ **identical flag list, in identical order** (D1 — the flag list is part of the build's cache key). A capability this compiler cannot honor is **reported, never silently dropped**.

### `ParseDiagnostics`
- **Purpose:** Normalize raw tool output into `Diagnostic`s (ADR-008).
- **Inputs:** `RawToolOutput`
- **Outputs:** `Diagnostic[]` (**already normalized**)
- **Errors:** `UnparsableOutput` (Warning — raw is still preserved)
- **Postconditions:** `origin = Toolchain`; `nativeCode` preserved; **absolute paths, timestamps, PIDs, hostnames, locale text stripped**; raw bytes → `rawArtifact`. Sorted + deduplicated. **This is a D1 obligation** — unnormalized tool output is the classic determinism leak.

### `Probe`
- **Purpose:** Report toolchain identity/version.
- **Inputs:** *(none)*
- **Outputs:** `ToolchainProbe { version, paths, available: bool }`
- **Errors:** `ToolNotFound`
- **Postconditions:** Timeout-bounded; used by `ICompilerDetector` and recorded for reproducibility.

## 7. Dependencies
- `ICompilerProfileManager` (`flags`, `toolchain`)
- `IDiagnosticService` (normalization)
- Artifact Store
- Process/subprocess facilities (with timeout + cancellation)

## 8. Forbidden Dependencies
`IProjectScanner` · `ILexer` · `IParser` · `ISemanticResolver` · `IInterfaceAnalyzer` · Generators · `ITestRunner` · `ICoverageProvider` · `IReportGenerator` · `IProjectKnowledgeModel` *(it receives inputs; it does not query the DB)* · **`IAIProvider`**.
**Hard rule (ADR-004):** **AI must never generate or influence a compiler command line.**

## 9. Thread Safety Requirements
- **Many TUs compile in parallel** — the adapter must be safe under concurrent invocation.
- ⚠️ **Each invocation must be isolated:** unique temp files, its own working directory, its own env. Concurrent invocations sharing temp names or a cache dir cause **nondeterministic build failures** (this is **deferred risk AR-19**). **Escalate rather than improvising a sandboxing scheme.**
- The adapter object itself must be stateless; state lives in the invocation.

## 10. Determinism Requirements
- Same source + same flags + same profile version ⇒ **identical object artifact** (ideally byte-identical; at minimum, an identical **cache key**).
- **Flag order is deterministic** (it is part of the build cache key).
- Diagnostics normalized ⇒ **byte-identical diagnostic sets across runs, machines, and locales** (D1).
- No absolute paths in anything that reaches the model.
- The **toolchain version is pinned/recorded**, so a build is reproducible against the exact compiler that produced it.

## 11. Diagnostics Produced
| Code | Severity | Category | When |
|---|---|---|---|
| `CDI-CC-0001` | Fatal | Build | Compiler executable not found |
| `CDI-CC-0002` | Error | Build | Compilation failed (with the tool's normalized diagnostics) |
| `CDI-CC-0003` | Error | Build | **Compiler timed out** (hung process killed) |
| `CDI-CC-0004` | Error | Build | Capability could not be translated to a flag |
| `CDI-CC-0005` | Warning | Build | Capability unsupported by this compiler — **degraded, reported** |
| `CDI-CC-0006` | Warning | Build | Tool output could not be fully parsed (raw preserved) |
| `CDI-CC-0007` | Info | Build | Toolchain probe result (version/paths — recorded for reproducibility) |
| *(passthrough)* | any | Build | The compiler's own errors/warnings, **normalized**, `nativeCode` preserved |

## 12. Performance Expectations
- Compilation dominates build time. **Parallelize across TUs.**
- **Content-addressed caching:** identical (source + flags + profile version) ⇒ **skip the compile entirely**.
- Process spawn overhead must be amortized where the toolchain supports batch/multi-file invocation.
- Timeouts must be **generous but finite** (default configurable) — a license-server stall must not hang CI forever.

## 13. Definition of Done
- Acceptance Criteria pass.
- **TASKING plugin:** compiles a driver+stubs+UUT using flags translated from neutral capabilities; `requiredForUnitTesting` flags honored (e.g. debug on, optimization off, inlining off).
- **Normalization test:** the compiler's absolute paths/timestamps are stripped; diagnostics are byte-identical across two machines.
- **Timeout test:** a wedged compiler process is killed and reported (`CDI-CC-0003`) — **the pipeline never hangs**.
- **Architecture test:** no raw flag string ever reaches an IDM field; AI never influences a command line.
- **Determinism test:** identical flag lists and cache keys across runs.

---

## Data Ownership Statement
| | |
|---|---|
| **Consumes** | `CompilerProfile` (**`flags`**, **`toolchain`**), `BuildConfiguration.capabilities`, `TranslationUnit` (**effective** defines/includes), source artifacts |
| **Produces** | Object artifacts (`ArtifactRef`), **normalized `Diagnostic`s** (category `Build`, `origin=Toolchain`), `ToolchainProbe` |
| **Never Modifies** | Source files; the IDM; `CompilerProfile`; `BuildConfiguration` |
| **Never Owns** | Any IDM entity except the `Diagnostic`s it raises; the *decision* of what to build (`ITestEnvironmentBuilder`) |
| **Never Depends On** | Any pipeline module; the Project Database; **AI** (AI must never generate a compiler command) |

## Acceptance Criteria
- ✓ Translates **neutral capabilities → real flags** using `CompilerProfile.flags`
- ✓ **Raw compiler flags exist ONLY here** — never in the IDM
- ✓ Honors `requiredForUnitTesting` flags (debug on, optimization/inlining off)
- ✓ Uses each TU's **effective** defines/includes (per-file variance — ADR-009)
- ✓ Invokes the toolchain as a subprocess with a **mandatory timeout** — **a hung compiler never hangs the pipeline**
- ✓ **Normalizes all tool output into `Diagnostic`s** (paths/timestamps/PIDs/locale stripped; `nativeCode` preserved; raw → `rawArtifact`)
- ✓ Reports (never silently drops) an unsupported capability
- ✓ Content-addressed object artifacts ⇒ cacheable
- ✓ Deterministic flag order and cache keys · Parallel-safe
- ✓ **AI never influences a command line** (ADR-004)
- ✓ Is a **plugin** — adding a compiler adds **no core code** (ADR-001)

## Failure Scenarios
| Scenario | Expected behaviour | Diagnostics | Recovery |
|---|---|---|---|
| Compiler not installed | Fail fast | `CDI-CC-0001` (Fatal) | User installs the toolchain / fixes the path |
| **Compilation error in user code** | Report the compiler's own errors, **normalized** with `nativeCode` | passthrough + `CDI-CC-0002` | User fixes the source; only that TU rebuilds |
| **Compiler hangs** (license server stall, deadlock) | **Kill on timeout**; report | `CDI-CC-0003` | ⚠️ Mitigates deferred **AR-16**. Pipeline never blocks indefinitely |
| Capability unsupported (e.g. no MC-DC flag) | **Degrade and report** — never pretend it was applied | `CDI-CC-0005` | User picks a supported capability, or a source-instrumentation coverage provider |
| Tool output in an unexpected format | Preserve raw; parse what is possible | `CDI-CC-0006` | Diagnostics degraded, build result still correct |
| **Concurrent compiles collide on temp files** | Must not happen — per-invocation isolation required | — | ⚠️ **Deferred AR-19.** Escalate; do not improvise sandboxing |
| Absolute paths in tool output | **Stripped** during normalization | — | D1 preserved |
| Toolchain version changes | Recorded in the revision; invalidates the cache | `CDI-CC-0007` | Reproducibility maintained |

## Future Extension Points
- **New compiler** (GCC, IAR, TI, Keil, GHS, MSVC, Clang): a new plugin implementing this contract. **Zero core change** (ADR-001).
- **Compiler cache / distributed build:** a content-addressed cache already keys on (source + flags + profile version).
- **Batch/multi-file invocation:** an internal optimization behind `Compile`.
- **Response files** (very long command lines): internal to the adapter.
- **New capability** (e.g. a new coverage mode): additive on `BuildCapabilities`; each adapter maps it or reports it unsupported.

## References
- **Architecture:** **`CompilerIntegration.md`** (**`IToolchainAdapter`**: `Compile`/`Assemble`/`Link`/`ParseDiagnostics`/`Probe`; v1.1 — *`ParseDiagnostics` produces the real, **normalized** `Diagnostic` entity*), `build_process.md` (KB: compile→assemble→link flow), `TestExecution.md`.
- **IDM entities:** `Diagnostic` (**`origin=Toolchain`**, `nativeCode`, `rawArtifact`), `BuildConfiguration` (**`capabilities`, not flags** — validation rule), `TranslationUnit` (**`effectiveDefines`/`effectiveIncludeDirs`**), `CompilerProfile`.
- **Compiler Profile elements:** **`compiler_flags.json`**, **`assembler_flags.json`** (categories, `requiredForUnitTesting`), **`executables.json`** (`toolchain`: exe names, extensions, invocation shapes), `build_process.md`, `include_search.md`.
- **Engineering Decisions:** D-02 (capabilities, not flags), **D-05** (diagnostic normalization is mandatory), §2 deferred **AR-16** (toolchain timeouts) and **AR-19** (per-invocation sandboxing).
- **ADR:** **ADR-001**, ADR-005, ADR-008, ADR-004.
