# Contract: ILinkerAdapter

| | |
|---|---|
| **Architecture module** | Toolchain Adapter — **link** (a **plugin**; `IToolchainAdapter.Link` in `CompilerIntegration.md`) |
| **Layer** | Plugin (invoked by the Build Orchestrator) |
| **Binds to** | Architecture v1.1 `CompilerIntegration.md`; KB `linker.md`, `linker_flags.json`, `runtime.md` |
| **Key ADRs** | **ADR-001** (behavior = plugin), ADR-008 (normalized diagnostics) |

---

## 1. Purpose
Link objects, stubs, driver, runtime, and libraries into a **runnable test executable**. Like `ICompilerAdapter`, it is the **only** place that knows a real linker's flags, its linker-script/locate model, and its error format. Embedded linking is where the hard, target-specific problems live (memory layout, startup code, veneers, library selection) — and all of that stays **inside this plugin**.

## 2. Responsibilities
- **Translate neutral link intent → linker flags** using `CompilerProfile.flags` (`linker_flags.json`) and `toolchain`.
- Assemble the link line: objects (UUT + stubs + driver), libraries, the **linker script / locate description**, and the **startup/runtime** (CRT) per `runtime.md`.
- **Invoke the linker** as a subprocess with a **timeout** and cancellation.
- **Normalize linker output into `Diagnostic`s** (`origin=Toolchain`) — including the classic embedded failures: unresolved symbol, duplicate symbol, section overflow, out-of-range branch.
- Produce the **executable artifact** (content-addressed) + optional map file.
- Resolve the **stub-vs-library** ordering so a stub reliably overrides a real symbol when isolation demands it.

## 3. Non-Responsibilities
- **Does not compile or assemble** (`ICompilerAdapter`).
- **Does not decide *what* to link** (`ITestEnvironmentBuilder` supplies the object set).
- **Does not generate** stubs/driver source (the Generators).
- **Does not run** the executable (`ITestRunner`).
- **Does not author linker scripts** — it uses the project's / the profile's; it may *supply a test-harness default* from profile data.
- **Does not leak linker flags into the IDM.**

## 4. Consumes
| Entity / input | Notes |
|---|---|
| `CompilerProfile` | **`flags`** (link catalog), **`toolchain`** (linker exe, extensions, invocation shape), `runtime` facts |
| Object artifacts | UUT objects + stub objects + driver object |
| `BuildConfiguration` | `capabilities`, `targetKind` |
| `Dependency` (`LibraryLink`) | Which real libraries must be linked |
| `TestEnvironment` | The environment being built |

## 5. Produces
| Entity / output | Notes |
|---|---|
| Executable artifact | `ArtifactRef` (content-addressed) — the thing `ITestRunner` runs |
| Map file artifact | `ArtifactRef` (optional; useful for coverage/debug) |
| **`Diagnostic`** | **Normalized** (category `Link`, `origin=Toolchain`) |

## 6. Public Operations

### `Link`
- **Purpose:** Produce the test executable.
- **Inputs:** `LinkRequest { objects: ArtifactRef[], libraries[], linkerScript?, startupCode?, capabilities, outputPath, profileCtx, timeout, cancellation }`
- **Outputs:** `LinkResult { executable: ArtifactRef?, mapFile?: ArtifactRef, diagnostics: Diagnostic[], exitCode, outcome: Succeeded|Failed|TimedOut|Cancelled }`
- **Errors:** `LinkerNotFound` (Fatal), `UnresolvedSymbol` (Error), `DuplicateSymbol` (Error), `SectionOverflow` (Error), `LinkFailed` (Error), `Timeout` (Error)
- **Preconditions:** All objects compiled; every `MustStub` dependency **satisfied** (else the link *will* fail with unresolved symbols — the `ValidateReadyToBuild` gate exists to catch this earlier and more clearly).
- **Postconditions:** Executable is **content-addressed**. All linker output **normalized** into `Diagnostic`s. **A timeout is enforced** — a hung linker (e.g. license-server stall) must never hang the pipeline (deferred **AR-16** mitigation).

### `TranslateLinkCapabilities`
- **Purpose:** Neutral intent → linker flags (**the translation boundary**).
- **Inputs:** `{ capabilities, profileRef }`
- **Outputs:** `FlagList` (compiler-specific — **lives only here**)
- **Errors:** `UnsupportedCapability` (Warning), `FlagTranslationFailed` (Error)
- **Postconditions:** **Deterministic** — same capabilities ⇒ identical flag list and order (part of the build cache key).

### `ResolveLinkOrder`
- **Purpose:** Order objects/libraries so stubs correctly **override** real symbols where isolation requires it.
- **Inputs:** `{ objects[], libraries[], stubs: Ref<Stub>[], policy: StubWins|LibraryWins }`
- **Outputs:** `LinkOrder`
- **Errors:** `AmbiguousOverride` (Warning)
- **Postconditions:** **Deterministic order.** Under `StubWins` (the default for unit isolation), a stub reliably takes precedence over a library definition of the same symbol.

### `ParseDiagnostics`
- **Purpose:** Normalize linker output into `Diagnostic`s.
- **Inputs:** `RawToolOutput`
- **Outputs:** `Diagnostic[]` (normalized)
- **Errors:** `UnparsableOutput` (Warning)
- **Postconditions:** `origin=Toolchain`; `nativeCode` preserved; absolute paths/timestamps/PIDs/locale **stripped**; raw → `rawArtifact`. **An unresolved-symbol diagnostic must name the symbol** — it is the single most common failure and must be actionable.

## 7. Dependencies
- `ICompilerProfileManager` (`flags`, `toolchain`, runtime facts)
- `IDiagnosticService` (normalization)
- Artifact Store
- Process facilities (timeout + cancellation)

## 8. Forbidden Dependencies
`IProjectScanner` · `ILexer` · `IParser` · `ISemanticResolver` · `IInterfaceAnalyzer` · Generators · `ITestRunner` · `ICoverageProvider` · `IReportGenerator` · `IProjectKnowledgeModel` · **`IAIProvider`**.
**Hard rule:** **AI must never generate or influence a link command line** (ADR-004).

## 9. Thread Safety Requirements
- Multiple environments link **in parallel** ⇒ concurrent invocation must be safe.
- ⚠️ **Per-invocation isolation is required** (unique temp/output dirs, own env) — concurrent links sharing temp names cause **nondeterministic failures** (**deferred AR-19**). Escalate rather than improvising.
- Adapter is stateless; state lives in the invocation.

## 10. Determinism Requirements
- Same objects + same flags + same link order ⇒ **identical executable artifact** (or at minimum an identical cache key) (D1).
- **Link order is deterministic** — never dependent on filesystem enumeration or thread completion order (link order changes symbol resolution, so nondeterminism here changes *behavior*, not just bytes).
- Diagnostics normalized ⇒ byte-identical across runs/machines/locales.
- Toolchain version recorded for reproducibility.

## 11. Diagnostics Produced
| Code | Severity | Category | When |
|---|---|---|---|
| `CDI-LNK-0001` | Fatal | Link | Linker executable not found |
| `CDI-LNK-0002` | Error | Link | **Unresolved symbol** (names the symbol) |
| `CDI-LNK-0003` | Error | Link | **Duplicate symbol** (e.g. stub + real definition) |
| `CDI-LNK-0004` | Error | Link | Section/memory overflow (does not fit the target's memory) |
| `CDI-LNK-0005` | Error | Link | **Linker timed out** |
| `CDI-LNK-0006` | Error | Link | Capability could not be translated to a flag |
| `CDI-LNK-0007` | Warning | Link | Ambiguous stub/library override |
| `CDI-LNK-0008` | Warning | Link | Out-of-range branch resolved via a veneer/trampoline |
| `CDI-LNK-0009` | Warning | Link | Weak symbol resolved to a real definition (**the stub did not win**) |

## 12. Performance Expectations
- Linking is typically once per environment (not per TU) — but it is on the **critical path to running a test**.
- Target: **< 5 s** for a typical unit-test executable.
- Content-addressed: identical objects + flags ⇒ **skip the link**.
- Timeout mandatory and configurable.

## 13. Definition of Done
- Acceptance Criteria pass.
- **TASKING plugin:** links UUT + stubs + driver + runtime into a runnable executable; the LSL/linker-script and startup code come from profile/project data.
- **Isolation test:** a stub **overrides** the real library symbol under `StubWins`.
- **Failure tests:** unresolved symbol names the symbol; duplicate symbol is clear; section overflow is actionable; a hung linker is killed (`CDI-LNK-0005`).
- **Determinism test:** identical link order and cache key across runs.
- **Architecture test:** no linker flags in the IDM; AI never influences a link line.

---

## Data Ownership Statement
| | |
|---|---|
| **Consumes** | `CompilerProfile` (**`flags`**, **`toolchain`**, runtime), object artifacts, `Dependency` (`LibraryLink`), `BuildConfiguration.capabilities`, `TestEnvironment` |
| **Produces** | Executable artifact, map-file artifact, **normalized `Diagnostic`s** (category `Link`) |
| **Never Modifies** | Objects; source; the IDM; `CompilerProfile` |
| **Never Owns** | Any IDM entity except the `Diagnostic`s it raises; the *object set* (`ITestEnvironmentBuilder` decides it) |
| **Never Depends On** | Any pipeline module; the Project Database; **AI** |

## Acceptance Criteria
- ✓ Links UUT + stubs + driver + runtime/CRT + libraries into a **runnable executable**
- ✓ Translates neutral capabilities → **linker flags** using `CompilerProfile.flags`
- ✓ **Linker flags exist ONLY here** — never in the IDM
- ✓ Uses the linker script / locate description and startup code (profile/project data)
- ✓ **Stub reliably overrides a library symbol** under `StubWins` (deterministic link order)
- ✓ **Normalizes linker output into `Diagnostic`s**; an unresolved-symbol diagnostic **names the symbol**
- ✓ Enforces a **timeout** — a hung linker never hangs the pipeline
- ✓ Reports section overflow, duplicate symbols, veneers actionably
- ✓ Content-addressed executable ⇒ cacheable
- ✓ Deterministic link order · Parallel-safe · **AI never influences the link line**
- ✓ Is a **plugin** — a new linker adds **no core code**

## Failure Scenarios
| Scenario | Expected behaviour | Diagnostics | Recovery |
|---|---|---|---|
| **Unresolved symbol** | Fail; **name the symbol** | `CDI-LNK-0002` | Usually a missing stub ⇒ `IDependencyAnalyzer`/`IStubGenerator` missed a dependency (often from a **truncated slice** — see `CDI-CG-0003`) |
| **Duplicate symbol** (stub + real) | Fail, or resolve per `StubWins` policy | `CDI-LNK-0003` | Adjust link order/policy |
| Stub did **not** win over a weak/real symbol | Warn — the test may be exercising the **real** function unintentionally | `CDI-LNK-0009` | Fix link order. **Silent failure here invalidates the test** |
| **Section overflow** (won't fit target memory) | Fail with the section + sizes | `CDI-LNK-0004` | Adjust the linker script, or run on host |
| Out-of-range branch | Linker inserts a veneer; warn | `CDI-LNK-0008` | Normal for large images |
| **Linker hangs** (license stall) | **Kill on timeout** | `CDI-LNK-0005` | ⚠️ Mitigates deferred **AR-16** |
| Linker not installed | Fail fast | `CDI-LNK-0001` (Fatal) | Install the toolchain |
| Concurrent links collide on temp/output | Must not happen — per-invocation isolation | — | ⚠️ **Deferred AR-19** — escalate |

## Future Extension Points
- **New linker** (GNU ld, IAR ilink, TI, GHS, armlink): a new plugin. **Zero core change** (ADR-001).
- **Incremental linking / partial link:** internal to the adapter.
- **Custom test-harness linker scripts** (e.g. a host-test memory map): profile/project **data**.
- **Position-independent / relocatable test images:** capability + flag translation; no contract change.
- **Distributed/cached linking:** the content-addressed key already supports it.

## References
- **Architecture:** **`CompilerIntegration.md`** (`IToolchainAdapter.Link`, `ParseDiagnostics`), **`linker.md`** (KB: linking/locating, LSL, veneers, libraries), **`runtime.md`** (KB: CRT/startup/initialization), `TestExecution.md`.
- **IDM entities:** `Diagnostic` (category `Link`, `origin=Toolchain`), `Dependency` (`LibraryLink`), `Stub` (link-override), `TestEnvironment`, `TestExecution.buildArtifact` (the executable this produces).
- **Compiler Profile elements:** **`linker_flags.json`**, **`executables.json`** (linker exe/invocation), **`linker.md`** (locate model, LSL, long-branch veneers), **`runtime.md`** (startup code, CRT, initialization), `memory_qualifiers.json` (section/placement context).
- **Engineering Decisions:** D-02 (capabilities, not flags), D-05 (normalization mandatory), §2 deferred **AR-16**, **AR-19**.
- **ADR:** **ADR-001**, ADR-005, ADR-008, ADR-004.
