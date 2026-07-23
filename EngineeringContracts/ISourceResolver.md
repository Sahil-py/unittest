# Contract: ISourceResolver

| | |
|---|---|
| **Architecture module** | Preprocessor (**unchanged**) |
| **Layer** | L2 |
| **Binds to** | Architecture v1.1 `ParserArchitecture.md §1`, `CompilerProfileUsage.md`; IDM v1.1 |
| **Key ADRs** | **ADR-009** (per-TU compile commands), ADR-002 (profile-driven), ADR-011 (include-graph traversal) |

---

## 1. Purpose
Turn a source file + its `BuildConfiguration` into a **`TranslationUnit`**: resolve the *effective* compile settings, resolve every `#include`, seed the predefined macro environment from the `CompilerProfile`, expand macros/conditionals, and produce the preprocessed text the Lexer will consume. It is the stage where **per-file build variance becomes real** (ADR-009) and where **compiler-specific include search** is applied — as **data**, never as code.

## 2. Responsibilities
- **Resolve effective settings** (ADR-009): `effective = configDefaults ⊕ matchingCompileCommand` — null field inherits, non-null replaces; `defines` merge key-wise (command wins); `includeDirs` **prepend** command's before defaults. Materialize onto `TranslationUnit.effectiveDefines` / `effectiveIncludeDirs`.
- **Seed the macro environment** from `CompilerProfile.predefinedMacros` + effective defines − undefines.
- **Resolve every `#include`** using `CompilerProfile.includeSearch` (the ordered policy — **data**), producing `Include` records with `resolvedVia` and `searchOrderIndex`.
- Build the **include closure** and construct the `TranslationUnit` (incl. `variantKey`, `compileCommandRef`, `inputHash`).
- Expand macros and evaluate conditionals; emit `Macro` records (origin: `Predefined` / `CommandLine` / `Source`).
- Produce the preprocessed token source for `ILexer`.

## 3. Non-Responsibilities
- **Does not lex or parse** (`ILexer`, `IParser`).
- **Does not implement an include-search algorithm per compiler** — the *order* comes from `CompilerProfile.includeSearch`. No `if (compiler == …)`.
- **Does not translate capabilities into flags** (`ICompilerAdapter`).
- **Does not read the KB** directly — only the served `CompilerProfile`.
- **Does not resolve symbols or types** (`ISemanticResolver`).

## 4. Consumes
| Entity | Notes |
|---|---|
| `File` | Root + candidate headers (content by `contentHash`) |
| `BuildConfiguration` | Defaults + `compileCommands[]` + `resolutionPolicy` |
| `CompileCommand` *(value object)* | The per-file override for this TU |
| `CompilerProfile` | `predefinedMacros`, **`includeSearch`**, `languagePolicy` (C standard), `keywords` (lexical policy hand-off) |

## 5. Produces
| Entity | Notes |
|---|---|
| `TranslationUnit` | `rootFile`, `variantKey`, `compileCommandRef`, `effectiveDefines`, `effectiveIncludeDirs`, `includeClosure`, `inputHash`, `status` |
| `Include` | One per directive; `resolvedVia`, `searchOrderIndex`, `isSystem` |
| `Macro` | Predefined / CommandLine / Source |
| `Diagnostic` | Category `Preprocess` |

## 6. Public Operations

### `ResolveEffectiveSettings`
- **Purpose:** Compute a TU's effective defines/includes from config defaults ⊕ its `CompileCommand` (ADR-009).
- **Inputs:** `{ fileRef, variantKey, configRef, profileRef, revision }`
- **Outputs:** `EffectiveSettings { defines: map, includeDirs: string[], capabilities }`
- **Errors:** `NoCompileCommand` (Error — only when `resolutionPolicy=ExplicitOnly`), `ConfigUnresolved` (Fatal)
- **Preconditions:** `BuildConfiguration` published; `profileRef` validated.
- **Postconditions:** Deterministic merge (⊕ semantics exactly as specified in `BuildConfiguration.md §Resolution`); `includeDirs` order preserved (**never sorted** — order is semantic).

### `ResolveIncludes`
- **Purpose:** Resolve every `#include` for a TU using the profile's search policy.
- **Inputs:** `{ tuRef, effectiveSettings, profileRef, revision, traversal }`
- **Outputs:** `IncludeResolution { includes: Include[], closure: Ref<File>[], diagnostics[] }`
- **Errors:** `IncludeNotFound` (Error), `IncludeCycle` (handled, not an error), `TraversalTruncated` (Warning)
- **Preconditions:** `CompilerProfile.includeSearch` available.
- **Postconditions:** Every `Include` records **how** it resolved (`resolvedVia`, `searchOrderIndex`) — auditable. **The include graph is cyclic; the closure walk MUST use `IGraphTraversal`** (ADR-011): mutually-including headers terminate via the visited set, never hang.

### `Preprocess`
- **Purpose:** Produce the preprocessed source + macro records for a TU.
- **Inputs:** `{ tuRef, effectiveSettings, profileRef, revision, cancellation }`
- **Outputs:** `PreprocessResult { preprocessedSource, macros: Macro[], tu: TranslationUnit, diagnostics[] }`
- **Errors:** `IncludeNotFound` (Error), `ConditionalEvaluationFailed` (Error), `MacroRecursionLimit` (Error), `EncodingError` (Error)
- **Preconditions:** Effective settings resolved; root `File` readable.
- **Postconditions:** `TranslationUnit` fully populated; `inputHash` covers **rootFile + closure hashes + effectiveDefines + effectiveIncludeDirs + profile version + `CompileCommand.originHash`** (so a per-file change invalidates **only that TU**). `status = Assembled` on success, `Error` if any `Fatal`/`Error` diagnostic.

### `BuildTranslationUnits`
- **Purpose:** Produce all TUs for a configuration (incl. one per file **per variant**).
- **Inputs:** `{ configRef, files[], revision, cancellation }`
- **Outputs:** `TranslationUnit[]` (deterministically ordered)
- **Errors:** as above (per TU; one failing TU does not abort the others).
- **Postconditions:** `(rootFile, buildConfig, variantKey)` unique. A file with two `CompileCommand`s ⇒ **two TUs**.

## 7. Dependencies
- `ICompilerProfileManager` (`predefinedMacros`, `includeSearch`, `languagePolicy`)
- `IProjectKnowledgeModel` (read `File`/`BuildConfiguration`; publish `TranslationUnit`/`Include`/`Macro`)
- **`IGraphTraversal`** (include-graph closure — ADR-011)
- `IDiagnosticService`

## 8. Forbidden Dependencies
`IParser` · `ISemanticResolver` · `IInterfaceAnalyzer` · Generators · `ITestRunner` · `ICoverageProvider` · `IReportGenerator` · `ICompilerAdapter` · **`IAIProvider`** · `IProjectScanner`.
**Also forbidden:** any hard-coded include-search order or compiler name (it is profile data).

## 9. Thread Safety Requirements
- **TUs are preprocessed in parallel** — this is the main parallelism in the frontend. Each TU is independent; no shared mutable state between TUs.
- File content and `CompilerProfile` are read-only shared (safe).
- A per-file content cache (by `contentHash`) must be concurrency-safe and must not make output order-dependent.

## 10. Determinism Requirements
- Same file + same effective settings + same profile ⇒ **byte-identical** preprocessed output and identical `Include`/`Macro` sets (D1).
- **`includeDirs` order is semantic — never reorder or sort it.**
- Include resolution must be deterministic on case-insensitive filesystems and across OSes.
- `inputHash` must be reproducible (it is the incremental cache key **and** a D1 input).
- Macro expansion order is fixed by the C standard — no locale/hash-order dependence.

## 11. Diagnostics Produced
| Code | Severity | Category | When |
|---|---|---|---|
| `CDI-PRE-0001` | Error | Preprocess | **Include not found** (records the full search order tried) |
| `CDI-PRE-0002` | Warning | Preprocess | Include cycle detected (normal C; broken via visited set) |
| `CDI-PRE-0003` | Error | Preprocess | Conditional (`#if`) evaluation failed |
| `CDI-PRE-0004` | Error | Preprocess | Macro recursion/expansion limit exceeded |
| `CDI-PRE-0005` | Error | Preprocess | Encoding error / undecodable bytes |
| `CDI-PRE-0006` | Error | Configuration | `resolutionPolicy=ExplicitOnly` but the file has no `CompileCommand` |
| `CDI-PRE-0007` | Warning | Preprocess | `#include` resolved to a system path when a project header was expected |
| `CDI-PRE-0008` | Warning | Preprocess | Include-closure traversal truncated (budget) |

## 12. Performance Expectations
- Preprocessing dominates frontend time in embedded projects (a TU may pull **hundreds** of register headers).
- **Cache preprocessed headers by `contentHash` + effective macro state** — re-preprocessing the same header for every TU is the classic performance failure here.
- Target: a typical TU (with a large SFR header set) preprocessed in **< 200 ms** warm.
- Memory must be bounded: **stream**; never hold the whole closure's text for every TU simultaneously (⚠️ relates to deferred **AR-07**).

## 13. Definition of Done
- Acceptance Criteria pass.
- **Fixtures:** missing include; circular include (mutually-including headers) — **must terminate**; a file compiled under two variants ⇒ two TUs with different `effectiveDefines`; a header included by 50 TUs; conditional compilation driven by a profile predefined macro.
- **Determinism test:** identical preprocessed output across OSes/locales/thread counts (D1).
- **Architecture test:** no hard-coded include order; no compiler name; the AST never appears here.
- **Incremental test:** changing one file's `CompileCommand` invalidates **only that TU**.

---

## Data Ownership Statement
| | |
|---|---|
| **Consumes** | `File`, `BuildConfiguration` (+`CompileCommand`), `CompilerProfile` (`predefinedMacros`, `includeSearch`, `languagePolicy`) |
| **Produces** | `TranslationUnit`, `Include`, `Macro`, `Diagnostic` (category `Preprocess`) |
| **Never Modifies** | `File` content (read-only); `BuildConfiguration`; `CompilerProfile` |
| **Never Owns** | `Symbol`, `Type`, `Function`, `Statement`, `Expression` (Semantic Resolver/Parser); the AST |
| **Never Depends On** | `IParser`, `ISemanticResolver`, any L3 module, **AI** |

## Acceptance Criteria
- ✓ Resolves effective settings per TU (defaults ⊕ `CompileCommand`) exactly per the ⊕ rule
- ✓ Same file + two variants ⇒ **two distinct `TranslationUnit`s** with different macro environments
- ✓ Seeds predefined macros from the `CompilerProfile` (conditional compilation is faithful)
- ✓ Resolves includes via the profile's **ordered search policy** — no hard-coded order
- ✓ Records **how** each include resolved (`resolvedVia`, `searchOrderIndex`)
- ✓ **Terminates on circular includes** via `IGraphTraversal` (never hangs)
- ✓ `inputHash` covers effective settings ⇒ per-file changes invalidate only that TU
- ✓ Produces `Diagnostic`s (missing include reports the search order tried)
- ✓ Deterministic · Thread safe (parallel TUs) · Header caching bounded

## Failure Scenarios
| Scenario | Expected behaviour | Diagnostics | Recovery |
|---|---|---|---|
| **Missing include** | Record `Include` with `resolvedVia=Unresolved`; continue if possible; TU `status=Error` | `CDI-PRE-0001` (Error) — **lists every path tried, in order** | User adds the include dir; only this TU re-runs |
| **Circular include** | Terminate via visited set; **not an error** (legal C with guards) | `CDI-PRE-0002` (Warning) | Normal — cycles are data (ADR-011) |
| **Corrupted source file** | Skip the TU; mark `status=Error` | `CDI-PRE-0005` | Other TUs unaffected |
| **Permission denied** on a header | Treat as unresolved | `CDI-PRE-0001` + `CDI-SCAN-0002` | User fixes permissions; rescan |
| Conditional depends on an undefined macro | Standard C semantics (undefined ⇒ 0); warn only if suspicious | `CDI-PRE-0003` if malformed | User adds the define to the config/command |
| Runaway macro recursion | Bounded; abort that TU | `CDI-PRE-0004` | User fixes the macro |
| `ExplicitOnly` policy, file has no command | TU is **not** created | `CDI-PRE-0006` | User supplies the command (import fidelity issue) |
| Header included by 500 TUs | Cached by `contentHash`+macro state | — | Performance, not correctness |
| Profile lacks a needed predefined macro | Report a **capability gap**; do **not** invent a value | `CDI-PROF-0006` | Discover experimentally; add to KB |

## Future Extension Points
- **New include-search semantics** (a compiler with an exotic order): **profile data only** — `includeSearch` policy. **No code change.**
- **C++ preprocessing** (modules/headers): additive; the TU/Include/Macro shapes already suffice.
- **Precompiled headers / preprocessed-source caching:** internal optimization behind the same operations.
- **Response files / build interception** feeding `CompileCommand`s: handled upstream by `IProjectScanner`.

## References
- **Architecture:** `ParserArchitecture.md §1` (frontend pipeline; Preprocessor uses `PredefinedMacros` + `IncludeSearch`), `CompilerProfileUsage.md` (KB→consumer matrix), `GraphTraversalContract.md` (**G6 Include graph**), `ProjectDatabase.md` (`ImpactOf`, per-file `inputHash`).
- **IDM entities:** `TranslationUnit` (incl. `variantKey`, `compileCommandRef`, `effectiveDefines`, `effectiveIncludeDirs`, `inputHash`), `Include`, `Macro`, `File`, `BuildConfiguration` (+`CompileCommand`), `Diagnostic`.
- **Compiler Profile elements:** `predefined_macros.json`, **`include_search`** (`include_search.md`), `compiler_profile.json` (`languagePolicy`/C standard).
- **Engineering Decisions:** D-01/D-02/D-03 (`CompileCommand` value object; defaults; optional TU id suffix).
- **ADR:** **ADR-009**, ADR-002, ADR-011.
