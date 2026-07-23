# Contract: ITestEnvironmentBuilder

| | |
|---|---|
| **Architecture module** | Build Orchestrator (**unchanged**) |
| **Layer** | L3 |
| **Binds to** | Architecture v1.1 `DataFlow.md` (Compiler Manager → Executable), `CompilerIntegration.md` |
| **Key ADRs** | ADR-001 (adapters are plugins), ADR-006 (revisions), ADR-008 |

---

## 1. Purpose
Turn an **analyzed, generated `TestEnvironment` into a runnable executable**. It decides *what* to build and in *what order*, drives `ICompilerAdapter` and `ILinkerAdapter`, and manages the **content-addressed build cache** and incremental rebuilds. It is the **orchestrator** — it knows the build *plan*, never a compiler *flag*.

> **The separation to keep clear:** this module decides **what** to build; the adapters (plugins) know **how** to invoke the tools. No compiler/linker flag ever appears here.

## 2. Responsibilities
- **Gate the build:** refuse to build an environment that is not ready (`IInterfaceAnalyzer.ValidateReadyToBuild` — every `MustStub` dependency satisfied, driver present).
- Compute the **build plan**: which TUs (UUT + its included callees under `Integration`), which stub sources, the driver source, libraries, runtime/startup.
- Drive **compile** (parallel, per TU) then **link** (once) via the adapters.
- Manage the **content-addressed build cache**: identical (source + flags + profile version + plugin set) ⇒ **skip the work**.
- **Incremental rebuild**: rebuild only what `ImpactOf` marked dirty.
- Enforce **timeouts and cancellation** end-to-end; a hung tool must never hang the pipeline.
- Record the produced **executable `ArtifactRef`** and the toolchain/plugin versions for reproducibility.

## 3. Non-Responsibilities
- **Does not know any compiler or linker flag** — adapters translate capabilities (a flag string appearing here is an architecture violation).
- **Does not generate** stubs/driver/skeleton source (the Generators).
- **Does not analyze** the interface (`IInterfaceAnalyzer`).
- **Does not run** the executable (`ITestRunner`).
- **Does not decode coverage** (`ICoverageProvider`) — it only *requests* the coverage capability in the build.
- **Does not author test cases.**

## 4. Consumes
| Entity | Notes |
|---|---|
| `TestEnvironment` | UUT, `stubs`, `driver`, `dependencies`, `buildConfig`, `status` |
| `Stub`, `Driver` | Their `sourceArtifact`s |
| `Dependency` | `LibraryLink` → libraries to link |
| `TranslationUnit` | UUT (and, under `Integration`, its internal callees) with **effective** settings |
| `BuildConfiguration` | `capabilities` (incl. `coverage`), `targetKind`, `profileRef` |
| `CompilerProfile` | *(passed through to adapters — this module does not interpret flags)* |
| `ICompilerAdapter`, `ILinkerAdapter` | **Plugins** — injected |

## 5. Produces
| Entity / output | Notes |
|---|---|
| Executable artifact | `ArtifactRef` — consumed by `ITestRunner` |
| Object/intermediate artifacts | `ArtifactRef` (cached) |
| `TestEnvironment.status → Built` | State transition |
| `Diagnostic` | Category `Build` (its own) + **normalized passthrough** from the adapters |

## 6. Public Operations

### `Build`
- **Purpose:** Compile + link an environment into a runnable executable.
- **Inputs:** `BuildRequest { environmentRef, revision, forceRebuild?, timeout, cancellation }`
- **Outputs:** `BuildResult { executable: ArtifactRef?, objects[], diagnostics: Diagnostic[], outcome: Succeeded|Failed|TimedOut|Cancelled|CacheHit, toolchainVersion, pluginSet }`
- **Errors:** `NotReadyToBuild` (Error), `CompileFailed` (Error), `LinkFailed` (Error), `Timeout` (Error)
- **Preconditions:** Environment `Generated` (stubs + driver exist); **`ValidateReadyToBuild` passes**; profile validated.
- **Postconditions:** On success, `TestEnvironment.status = Built` and an executable artifact exists. **On failure, no partial success is reported** — the environment does not become `Built`. Toolchain + plugin versions are **recorded in the revision** (reproducibility). All tool output arrives as **normalized `Diagnostic`s**.

### `PlanBuild`
- **Purpose:** Compute what would be built (dry run — for UI/CI preview and cache analysis).
- **Inputs:** `{ environmentRef, revision }`
- **Outputs:** `BuildPlan { compileUnits[], stubSources[], driverSource, libraries[], linkOrder, cacheHits[], cacheMisses[] }`
- **Errors:** `NotReadyToBuild` (Error)
- **Postconditions:** **Pure** — no side effects, no processes spawned. Deterministic.

### `Rebuild`
- **Purpose:** Incremental rebuild of only the dirty parts.
- **Inputs:** `{ environmentRef, dirtySet: EntityId[], revision, cancellation }`
- **Outputs:** `BuildResult`
- **Errors:** as `Build`.
- **Postconditions:** Only dirty units recompile; unchanged units come from the **content-addressed cache**. **Changing a `TestCase` triggers NO rebuild** (the driver is data-parameterized — `IDriverGenerator`).

### `Clean`
- **Purpose:** Discard an environment's build outputs.
- **Inputs:** `{ environmentRef, revision }`
- **Outputs:** `{ removed: ArtifactRef[] }`
- **Errors:** none.
- **Postconditions:** Artifacts dereferenced. *(Actual artifact GC is **deferred AR-01/AR-12** — do not invent a retention policy.)*

## 7. Dependencies
- **`ICompilerAdapter`**, **`ILinkerAdapter`** (plugins)
- `IInterfaceAnalyzer` (`ValidateReadyToBuild`)
- `IProjectKnowledgeModel` (read env/stubs/driver; publish status)
- `ICompilerProfileManager` (pass-through to adapters)
- `ICoverageProvider` (**coverage build requirements only** — e.g. "instrument these sources" / "add this capability")
- Artifact Store · `IDiagnosticService`

## 8. Forbidden Dependencies
`IProjectScanner` · `ILexer` · `IParser` · `ISemanticResolver` · `IStubGenerator`/`IDriverGenerator`/`ISkeletonGenerator` *(it **consumes** their artifacts via the DB; it must not invoke them)* · `ITestRunner` *(the runner consumes the executable; no back-edge)* · `IReportGenerator` · **`IAIProvider`**.
**Forbidden in source:** any compiler/linker flag string; any compiler name. **AI must never influence a build** (ADR-004).

## 9. Thread Safety Requirements
- **Compiles are parallel** across TUs; the link is a **join point**.
- Multiple environments may build concurrently.
- ⚠️ Adapter invocations must be **isolated** (temp/env/cwd) — concurrent tool runs colliding on temp files cause nondeterministic failures (**deferred AR-19**). This module is responsible for **requesting** isolation; do not improvise the sandbox.
- Cache writes are content-addressed ⇒ concurrent identical writes are idempotent.

## 10. Determinism Requirements
- Same sources + same capabilities + same profile version + same plugin set ⇒ **same executable (or at least the same cache key)** (D1).
- **Build order is deterministic**; link order is deterministic (link order affects symbol resolution — nondeterminism would change *behavior*).
- The **cache key must include**: source hashes, translated flags, profile version, plugin set, and coverage settings. Omitting any of these causes **false cache hits** — the worst failure mode (you test a stale binary and believe it).
- No timestamps/paths/hostnames in anything persisted.

## 11. Diagnostics Produced
| Code | Severity | Category | When |
|---|---|---|---|
| `CDI-BLD-0001` | Error | Build | Environment not ready (unsatisfied dependency / no driver) |
| `CDI-BLD-0002` | Error | Build | Compilation failed (adapter diagnostics attached) |
| `CDI-BLD-0003` | Error | Build | Link failed (adapter diagnostics attached) |
| `CDI-BLD-0004` | Error | Build | **Build timed out** |
| `CDI-BLD-0005` | Info | Build | **Cache hit** — build skipped |
| `CDI-BLD-0006` | Warning | Build | Coverage requested but unsupported by the toolchain — **degraded, reported** |
| `CDI-BLD-0007` | Info | Build | Toolchain + plugin versions recorded (reproducibility) |
| *(passthrough)* | any | Build/Link | **Normalized** adapter diagnostics |

## 12. Performance Expectations
- **Parallel compile** across TUs (the dominant cost).
- **Cache hit ⇒ near-zero cost.** A no-change rebuild must be **< 1 s**.
- **Adding/editing a `TestCase` ⇒ ZERO rebuild** (data-parameterized driver) — the single most important interactive-performance property of the product.
- Incremental rebuild cost ∝ dirty set, not project size.
- End-to-end timeout enforced.

## 13. Definition of Done
- Acceptance Criteria pass.
- **End-to-end:** a TASKING UUT + stubs + driver builds into a runnable executable.
- **Cache tests:** identical inputs ⇒ cache hit; a changed flag/profile-version/plugin-set ⇒ **cache miss** (no false hits).
- **Data-parameterization test:** adding 100 test cases ⇒ **no rebuild**.
- **Gate test:** an environment with an unsatisfied `MustStub` **cannot** build (`CDI-BLD-0001`).
- **Timeout test:** a hung tool is killed; the pipeline continues.
- **Architecture test:** no compiler/linker flags or compiler names in this module.

---

## Data Ownership Statement
| | |
|---|---|
| **Consumes** | `TestEnvironment`, `Stub`, `Driver`, `Dependency`, `TranslationUnit`, `BuildConfiguration`, `CompilerProfile` (pass-through), adapter plugins |
| **Produces** | Executable + object **artifacts**, `TestEnvironment.status = Built`, `Diagnostic` (category `Build`) |
| **Never Modifies** | Source; `Stub`/`Driver` (consumes their artifacts); `CompilerProfile`; generated source |
| **Never Owns** | `Stub`/`Driver` (Generators), `TestExecution` (Test Executor), `CoverageResult` (Coverage Engine), **flag translation** (the adapters) |
| **Never Depends On** | Generators (invocation), `ITestRunner`, reports, L2 modules, **AI** |

## Acceptance Criteria
- ✓ **Gates the build**: refuses an environment with unsatisfied dependencies or no driver
- ✓ Computes the build plan (UUT + stubs + driver + libraries + runtime)
- ✓ Drives compile (parallel) and link (join) **via adapter plugins**
- ✓ **Contains no compiler/linker flag and no compiler name** (architecture test)
- ✓ **Content-addressed cache** keyed on source + flags + profile version + plugin set (**no false hits**)
- ✓ Incremental rebuild ∝ dirty set
- ✓ **Adding a `TestCase` triggers NO rebuild**
- ✓ Enforces timeouts — a hung tool never hangs the pipeline
- ✓ Records toolchain + plugin versions for reproducibility
- ✓ Reports coverage-unsupported honestly (never silently drops instrumentation)
- ✓ Deterministic build/link order · Parallel-safe · **AI never influences a build**

## Failure Scenarios
| Scenario | Expected behaviour | Diagnostics | Recovery |
|---|---|---|---|
| **Unsatisfied dependency** | **Refuse to build** (fail early and clearly) | `CDI-BLD-0001` | Generate the missing stub. Better here than as a cryptic `CDI-LNK-0002` |
| Compile error in the UUT | Report normalized adapter diagnostics; env not `Built` | `CDI-BLD-0002` + passthrough | User fixes source; only that TU rebuilds |
| **Unresolved symbol at link** | Fail; the linker names the symbol | `CDI-BLD-0003` + `CDI-LNK-0002` | Usually a missed dependency (check for a **truncated slice**, `CDI-CG-0003`) |
| **Tool hangs** | Kill on timeout; report | `CDI-BLD-0004` | ⚠️ Mitigates deferred **AR-16** |
| Coverage requested, toolchain can't | **Degrade + report** — never silently produce an uninstrumented binary and call it covered | `CDI-BLD-0006` | Use a source-instrumentation provider |
| **Stale cache / false hit** | **Must not happen** — the key includes flags + profile + plugin set | — | A false hit means testing a stale binary while believing it is current. Treat any near-miss as a **P0 bug** |
| Concurrent builds collide on temp | Isolated invocations | — | ⚠️ **Deferred AR-19** — escalate |
| Test case added | **No rebuild** | `CDI-BLD-0005` (cache hit) | Fast iteration |
| Profile version bumped | **Cache miss**; full rebuild | `CDI-BLD-0007` | Correct — the ABI may have changed |

## Future Extension Points
- **Distributed / remote build:** the content-addressed cache key already enables it — **no contract change**.
- **New target kind** (simulator/hardware/remote): affects the adapters + launcher, not this orchestrator.
- **Source instrumentation for coverage:** already modeled — the Coverage Engine supplies instrumented sources / build requirements before compile.
- **Build profiles** (fast-iterate vs certification-grade): a `BuildCapabilities` preset — **data, not code**.
- ⚠️ **Artifact retention/GC:** **deferred AR-01/AR-12**. Do not invent a policy.

## References
- **Architecture:** `DataFlow.md` (Compiler Manager → Executable stage), **`CompilerIntegration.md`** (adapters are plugins; the core never sees flags), `Coverage.md` (build-time instrumentation requirements), `ProjectDatabase.md` (`ImpactOf` → dirty set).
- **IDM entities:** `TestEnvironment` (`status → Built`; validation: every `MustStub` satisfied before `Built`), `Stub`/`Driver` (`sourceArtifact`), `Dependency` (`LibraryLink`), `TranslationUnit` (**effective** settings), `BuildConfiguration` (**`capabilities`, not flags**), `TestExecution.buildArtifact`, `Diagnostic`.
- **Compiler Profile elements:** consumed **only via the adapters** — `compiler_flags.json`, `linker_flags.json`, `assembler_flags.json`, `executables.json`, `build_process.md`, `runtime.md`. *(This module reads **none** of them directly — that is the point.)*
- **Engineering Decisions:** D-02 (capabilities, not flags), §2 deferred **AR-01/AR-12** (retention), **AR-16** (timeouts), **AR-19** (sandboxing).
- **ADR:** ADR-001, ADR-005, ADR-006, ADR-008, ADR-004.
