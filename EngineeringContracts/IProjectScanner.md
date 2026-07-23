# Contract: IProjectScanner

| | |
|---|---|
| **Architecture module** | Project Scanner (**unchanged**) |
| **Layer** | L1 |
| **Binds to** | Architecture v1.1 §DataFlow (Import → Scan), IDM v1.1 |
| **Key ADRs** | ADR-009 (per-TU compile commands), ADR-008 (Diagnostic) |

---

## 1. Purpose
Discover the physical shape of a project: every file, and the **neutral build intent** that says how those files are compiled. It is the first stage of the pipeline and the only module (besides the toolchain adapters) that reads the user's filesystem. It turns "a folder on disk / a build system" into `File` and `BuildConfiguration` records — **without ever compiling or parsing anything**.

## 2. Responsibilities
- Enumerate files under the project roots; classify each (`File.kind`) and hash its content (`File.contentHash`).
- Harvest **build evidence** from the project's build system and emit a neutral `BuildConfiguration`, including **per-file `CompileCommand`s** (ADR-009) for: `compile_commands.json`, CMake, Makefiles, TASKING/Eclipse projects, and (via plugins) future formats.
- **Parse native command lines into neutral fields** (`defines`, `includeDirs`, `capabilityOverrides`) — delegating dialect knowledge to the compiler plugin. Record provenance in `CompileCommand.originHash` and `BuildConfiguration.harvestedFrom`.
- Populate `File.includes`/`includedBy` **only** as raw textual evidence if cheaply available; authoritative include resolution belongs to `ISourceResolver`.
- Detect content changes on re-scan (via `contentHash`) to drive incremental invalidation.
- Emit `Diagnostic`s for anything it cannot faithfully represent.

## 3. Non-Responsibilities
- **Does not preprocess, lex, parse, or resolve includes.** (`ISourceResolver`, `ILexer`, `IParser`.)
- **Does not decide which compiler** the project uses — it produces *evidence*; `ICompilerDetector` decides.
- **Does not translate neutral capabilities into compiler flags** — that is `ICompilerAdapter`.
- **Does not create `TranslationUnit`s** — `ISourceResolver` does, from the config it produced.
- **Does not write to, modify, move, or delete any project file. Ever.**

## 4. Consumes
| Entity / input | Notes |
|---|---|
| *(filesystem)* | Project roots, source globs — external input, not an IDM entity |
| `Project` | Root aggregate (roots, name) |
| `CompilerProfile` *(read-only, optional)* | Only via a plugin, to parse a native command line into neutral fields |

## 5. Produces
| Entity | Notes |
|---|---|
| `File` | One per discovered file; `path`, `kind`, `contentHash`, `sizeBytes`, `encoding` |
| `BuildConfiguration` | Neutral intent: `includeDirs`, `defines`, `capabilities`, `compileCommands[]`, `resolutionPolicy`, `harvestedFrom` |
| `CompileCommand` *(value object, inside `BuildConfiguration`)* | Per-file neutral overrides (ADR-009) |
| `Diagnostic` | Category `Configuration` (and `Preprocess` for unreadable files) |

## 6. Public Operations

### `Scan`
- **Purpose:** Discover all files under the project roots and classify/hash them.
- **Inputs:** `ScanRequest { projectRef, rootPaths[], sourceGlobs[], revision, cancellation }`
- **Outputs:** `ScanResult { files: File[], diagnostics: Diagnostic[], outcome }`
- **Errors:** `RootNotFound` (Fatal), `PermissionDenied` (Error, per path), `UnreadableFile` (Warning, per file)
- **Preconditions:** `rootPaths` non-empty and canonicalized; revision open.
- **Postconditions:** Every readable file has a `File` with a valid `contentHash`; `files` sorted by `path` (D1); **no file on disk was modified**.

### `HarvestBuildConfiguration`
- **Purpose:** Produce the neutral `BuildConfiguration` (incl. per-file `CompileCommand`s) from the project's build system.
- **Inputs:** `HarvestRequest { projectRef, files[], buildSystemHint?, profileHint?, revision, cancellation }`
- **Outputs:** `HarvestResult { config: BuildConfiguration, diagnostics: Diagnostic[], confidence }`
- **Errors:** `NoBuildEvidence` (Warning → an empty/default config is still produced), `UnparsableCommand` (Error, per command), `RawFlagLeak` (Error — see below)
- **Preconditions:** `Scan` completed for this revision.
- **Postconditions:** `(file, variantKey)` unique across `compileCommands`; **no field contains a raw compiler flag string**; `originHash` set for every harvested command; config fields serve as **defaults** (ADR-009), `compileCommands` as overrides.

### `Rescan`
- **Purpose:** Incremental re-discovery; report what changed.
- **Inputs:** `RescanRequest { projectRef, previousRevision, revision, cancellation }`
- **Outputs:** `RescanResult { added: File[], changed: File[], removed: Ref<File>[], configChanged: bool, diagnostics[] }`
- **Errors:** as `Scan`.
- **Preconditions:** `previousRevision` exists.
- **Postconditions:** `changed` is exactly the set whose `contentHash` differs; the result is sufficient for `IProjectKnowledgeModel.ImpactOf` to compute the minimal dirty set.

## 7. Dependencies
- `IProjectKnowledgeModel` (persist `File`/`BuildConfiguration`)
- `IDiagnosticService` (raise normalized diagnostics)
- `IPluginManager` → a compiler plugin's command-line parser (to turn native flags into neutral fields)
- Filesystem (read-only)

## 8. Forbidden Dependencies
`ILexer` · `IParser` · `ISemanticResolver` · `IInterfaceAnalyzer` · any Generator · `ITestRunner` · `ICoverageProvider` · `IReportGenerator` · **`IAIProvider`** · any higher layer (L2+). Must not reach into another module's internals; communicates only via the IDM and L0 interfaces.

## 9. Thread Safety Requirements
- `Scan`/`Rescan` **must** parallelize file discovery/hashing safely; results are **merged deterministically** (sorted by `path`) before publish — hash-map or completion order must never leak into output (L4/D1).
- Instances are stateless across calls; all state lives in the revision.
- Read-only on the filesystem ⇒ no lock contention with the user's editor or a concurrent build.

## 10. Determinism Requirements
- Same directory tree + same build evidence ⇒ **byte-identical** `File[]` and `BuildConfiguration` (D1).
- Sort every collection (`files` by `path`; `compileCommands` by `(file, variantKey)`; `includeDirs` preserve **declared order**, never sorted).
- Paths are **project-relative and canonical**; absolute paths never enter persisted data.
- Symlinks, case-insensitive filesystems, and glob ordering must be normalized to one canonical form.

## 11. Diagnostics Produced
| Code | Severity | Category | When |
|---|---|---|---|
| `CDI-SCAN-0001` | Fatal | Configuration | A project root does not exist |
| `CDI-SCAN-0002` | Error | Configuration | Permission denied reading a path |
| `CDI-SCAN-0003` | Warning | Configuration | File unreadable/corrupt; skipped |
| `CDI-SCAN-0010` | Warning | Configuration | No build evidence found; defaults used |
| `CDI-SCAN-0011` | Error | Configuration | A native compile command could not be parsed into neutral fields |
| `CDI-SCAN-0012` | Error | Configuration | A raw compiler flag string reached an IDM field (contract violation) |
| `CDI-SCAN-0013` | Error | Configuration | `resolutionPolicy=ExplicitOnly` but a source file has no `CompileCommand` |
| `CDI-SCAN-0014` | Warning | Configuration | Duplicate `(file, variantKey)`; first kept |

## 12. Performance Expectations
- Discovery+hashing is **I/O-bound**: parallelize; stream file bytes (never load a whole tree into memory).
- Target: ≥10k files scanned+hashed in **< 10 s** cold, **< 1 s** warm (mtime/size pre-filter before re-hashing).
- `Rescan` cost must scale with **changed** files, not total files.
- Memory bounded and independent of project size.

## 13. Definition of Done
- All Acceptance Criteria pass.
- Golden-fixture corpus reproduces byte-identical output across two runs and across OSes (D1).
- Fixtures exist for: `compile_commands.json`, CMake, Makefile, TASKING/Eclipse project, multi-variant (same file, two `variantKey`s).
- Architecture test proves: no raw flag string in any IDM field; no filesystem **write**; no forbidden dependency.
- All errors surface as `Diagnostic`s (L6); zero bespoke error types.

---

## Data Ownership Statement
| | |
|---|---|
| **Consumes** | filesystem (read-only), `Project`, `CompilerProfile` (read-only, via plugin) |
| **Produces** | `File`, `BuildConfiguration` (+ `CompileCommand` value objects), `Diagnostic` |
| **Never Modifies** | Any file on disk; any entity it does not produce; `CompilerProfile` |
| **Never Owns** | `TranslationUnit`, `Symbol`, `Type`, `Macro`, `Include`, any test/coverage/report entity |
| **Never Depends On** | L2+ modules, generators, runner, coverage, reports, **AI** |

## Acceptance Criteria
- ✓ Finds all translation units (source files)
- ✓ Finds all headers
- ✓ Finds build files and harvests them
- ✓ Produces `BuildConfiguration` (defaults + per-file `CompileCommand`s)
- ✓ Represents the same file compiled under two variants (distinct `variantKey`s)
- ✓ Stores **neutral** defines/includes — **no raw compiler flags**
- ✓ Produces `Diagnostic`s for every failure
- ✓ **Never modifies project files**
- ✓ Deterministic (byte-identical across runs and OSes)
- ✓ Thread safe (parallel scan, deterministic merge)
- ✓ Incremental (`Rescan` cost ∝ changes)

## Failure Scenarios
| Scenario | Expected behaviour | Diagnostics | Recovery |
|---|---|---|---|
| Project root missing | Abort the stage | `CDI-SCAN-0001` (Fatal) | Stage fails; revision records the failure; no partial publish |
| Permission denied on a subtree | Skip subtree, continue | `CDI-SCAN-0002` (Error) | Scan completes; affected files absent; user can fix and rescan |
| Corrupted / unreadable source file | Skip the file, continue | `CDI-SCAN-0003` (Warning) | File recorded without content hash **or** omitted; downstream TU is not created |
| No build system found | Produce a default config from defaults + globs | `CDI-SCAN-0010` (Warning) | User completes the config in the UI |
| Native command unparsable | Skip that command; the file inherits config defaults | `CDI-SCAN-0011` (Error) | Import proceeds; user is told which file lost fidelity |
| Same file, two variants | Emit **two** `CompileCommand`s with distinct `variantKey`s | — | Two `TranslationUnit`s are created downstream |
| Unsupported/unknown compiler in the command | Harvest neutral fields it *can* (`-I`, `-D` shapes are common); leave the rest | `CDI-SCAN-0011` (Error) | `ICompilerDetector` handles compiler identity separately |
| Circular / self-referential symlinks | Detect and break the cycle | `CDI-SCAN-0003` (Warning) | Scan terminates; no hang |
| File changes mid-scan | Hash is point-in-time; next `Rescan` catches it | — | Incremental convergence |

## Future Extension Points
*(All are additive — none changes a public operation.)*
- **New build-system importer** (IAR `.ewp`, Keil `.uvprojx`, GHS, Bazel): ships as a **compiler/importer plugin** emitting neutral `CompileCommand`s. **No contract change** (ADR-009).
- **New `File.kind`** and new `harvestedFrom` values: additive IDM enum values.
- **Build interception** (wrapping a real build to capture commands): a new harvest source behind the same `HarvestBuildConfiguration` operation.
- **Remote/VFS project roots:** swap the filesystem port; the contract is I/O-agnostic.

## References
- **Architecture:** `DataFlow.md` (Import → Project Scanner → Compiler Detection), `ProjectDatabase.md` (`File`, `BuildConfiguration`, `CompileCommand`, `ImpactOf`), `CompilerIntegration.md` (plugins parse native command lines).
- **IDM entities:** `File`, `BuildConfiguration` (+`CompileCommand`), `Project`, `Diagnostic`.
- **Compiler Profile elements:** *(indirect only)* the plugin's command-line dialect knowledge; `toolchain` (executable fingerprints) are used by `ICompilerDetector`, not here.
- **Engineering Decisions:** D-01 (`CompileCommand` is a value object), D-02 (config fields are defaults), D-03 (TU id suffix optional).
- **ADR:** ADR-009 (per-TU compile commands), ADR-008 (Diagnostic), ADR-001 (data vs behavior).
