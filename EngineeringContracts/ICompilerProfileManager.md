# Contract: ICompilerProfileManager

| | |
|---|---|
| **Architecture module** | Compiler Profile Provider (**unchanged**) |
| **Layer** | L1 |
| **Binds to** | Architecture v1.1 `CompilerProfileUsage.md`, `CompilerIntegration.md`; KB v1.1 |
| **Key ADRs** | ADR-001 (data vs behavior), **ADR-010** (layout strategy), ADR-008 |

---

## 1. Purpose
Own the **only compiler-specific entity in the system**. Load, validate, and cache the Compiler Knowledge Base (`CompilerProfiles/<Compiler>/*.json`) and serve it as an **immutable** `CompilerProfile` to every consumer. **No other module may read the KB JSON directly.** This module is the reason every other module can be compiler-independent.

## 2. Responsibilities
- Load & merge KB artifacts (base + version overrides + user overlays) into one `CompilerProfile` view.
- **Validate**: JSON-schema + cross-file consistency (every intrinsic with `stubRequired` has a `replacementStrategy`; every flag has a category; **`layoutRules.strategy` resolves to a registered `ILayoutStrategy`**).
- **Cache** immutably, keyed by `ProfileRef`; pinned in CI for determinism.
- Expose `ProfileCapabilities` — the **known-unknowns** from `missing_information.md` as explicit feature flags, so consumers **degrade gracefully instead of guessing**.
- Resolve the **layout strategy** for a profile (ADR-010), falling back to built-in `StandardCLayout` when a profile declares no `layoutRules`.

## 3. Non-Responsibilities
- **Does not invoke any compiler** (that is `ICompilerAdapter`).
- **Does not detect** which profile a project needs (`ICompilerDetector`).
- **Does not implement layout algorithms** — it *resolves and serves* the strategy; the algorithm lives in the compiler plugin (ADR-010).
- **Does not translate capabilities into flags** (`ICompilerAdapter`).
- **Never mutates a profile.** Profiles are immutable; a change is a new version and a new `id`.

## 4. Consumes
| Entity / input | Notes |
|---|---|
| KB artifacts (`CompilerProfiles/<Compiler>/*.json`) | **External data — the source of truth.** Read-only. |
| Registered `ILayoutStrategy` ids | From `IPluginManager`, to validate `layoutRules.strategy` |

## 5. Produces
| Entity | Notes |
|---|---|
| `CompilerProfile` | Immutable, validated, cached. **The only entity allowed to name a compiler.** |
| `Diagnostic` | Category `Profile` |

## 6. Public Operations

### `Get`
- **Purpose:** Return the immutable, validated profile for a reference.
- **Inputs:** `ProfileRef` (e.g. `profile:tasking/10.2r1/tc1.8`)
- **Outputs:** `CompilerProfile` (immutable view)
- **Errors:** `ProfileNotFound` (Fatal), `ProfileInvalid` (Fatal)
- **Preconditions:** The profile is registered/discoverable.
- **Postconditions:** The returned object is **immutable and safely shareable across threads**; repeated calls return an identical view (cached). Never returns a partially-valid profile.

### `Validate`
- **Purpose:** Full schema + cross-reference validation without committing to use.
- **Inputs:** `ProfileRef`
- **Outputs:** `ValidationReport { valid: bool, diagnostics: Diagnostic[] }`
- **Errors:** none (findings are diagnostics, not exceptions).
- **Preconditions:** none.
- **Postconditions:** Deterministic; diagnostics sorted; **an unresolvable `layoutRules.strategy` is reported `Fatal`** (a profile whose layout cannot be computed is unusable — guessing offsets is never acceptable, ADR-010 / D-07).

### `Available`
- **Purpose:** Enumerate registered profiles (for detection/UI).
- **Inputs:** *(none)*
- **Outputs:** `ProfileRef[]` — sorted, deterministic
- **Errors:** none.
- **Postconditions:** Read-only.

### `Capabilities`
- **Purpose:** Report what this profile *does not* know, so consumers degrade instead of guessing.
- **Inputs:** `ProfileRef`
- **Outputs:** `ProfileCapabilities { map<string,bool> }` (derived from KB `capabilities` / `missing_information.md`)
- **Errors:** `ProfileNotFound`
- **Postconditions:** A missing fact is reported as a **capability gap**, never as a default value.

### `ResolveLayoutStrategy`
- **Purpose:** Return the `ILayoutStrategy` this profile's `layoutRules` selects (ADR-010).
- **Inputs:** `ProfileRef`
- **Outputs:** `ILayoutStrategy`
- **Errors:** `StrategyNotRegistered` (**Fatal**)
- **Preconditions:** Plugins loaded (strategy registry populated).
- **Postconditions:** Returns the profile's strategy, or built-in `StandardCLayout` when `layoutRules` is absent (v1.0-compatible behavior). **Never** returns a "best guess" strategy.

## 7. Dependencies
- KB data files (read-only)
- `IPluginManager` (strategy registry; plugin-supplied profiles)
- `IDiagnosticService`

## 8. Forbidden Dependencies
`IProjectScanner` · `ILexer` · `IParser` · `ISemanticResolver` · `IInterfaceAnalyzer` · Generators · `ITestEnvironmentBuilder` · `ITestRunner` · `ICoverageProvider` · `IReportGenerator` · **`IAIProvider`** · `IProjectKnowledgeModel`.
**The Profile Provider depends on nothing in the pipeline** — it is a leaf, by design. Everything depends on *it*.

## 9. Thread Safety Requirements
- **Fully thread-safe and lock-free on the read path.** `Get`/`Capabilities` are called concurrently by parser/resolver/generator worker threads on every TU.
- The cache must publish a **fully-constructed, immutable** profile (no partially-initialized object may ever be observable).
- Load/validate may be synchronized; **reads must not contend**.

## 10. Determinism Requirements
- Same KB bytes ⇒ **identical** `CompilerProfile` view and identical validation diagnostics (D1).
- A profile is **pinned by version** to a `BuildConfiguration`; a KB change is a **new profile id**, never an in-place mutation (this is what makes builds reproducible across time).
- Merge order (base → override → overlay) is fixed and documented; never dependent on filesystem enumeration order.

## 11. Diagnostics Produced
| Code | Severity | Category | When |
|---|---|---|---|
| `CDI-PROF-0001` | Fatal | Profile | Profile not found |
| `CDI-PROF-0002` | Fatal | Profile | Schema validation failed |
| `CDI-PROF-0003` | Fatal | Profile | `layoutRules.strategy` names an unregistered strategy (**ADR-010**) |
| `CDI-PROF-0004` | Error | Profile | Cross-reference failure (e.g. `stubRequired` intrinsic with no `replacementStrategy`) |
| `CDI-PROF-0005` | Error | Profile | A flag has no category |
| `CDI-PROF-0006` | Warning | Profile | Capability gap consumed by a module (a known-unknown was hit) |
| `CDI-PROF-0007` | Warning | Profile | A user overlay shadows a base fact |

## 12. Performance Expectations
- Load+validate a profile: **< 500 ms** once, at startup/first use.
- `Get` on the hot path: **O(1)**, allocation-free, no lock — it is called for **every TU and every type resolution**.
- Memory: one cached instance per `ProfileRef`, shared by reference across all threads.

## 13. Definition of Done
- Acceptance Criteria pass.
- The TASKING KB v1.1 (incl. `layout_rules.json`) loads, validates, and serves.
- Architecture test: **no other module reads KB JSON directly.**
- Negative tests: invalid schema, unregistered layout strategy, missing `replacementStrategy` → correct `Fatal`/`Error` diagnostics, and the pipeline **refuses to proceed** rather than guessing.
- Concurrency test: N threads calling `Get` see one immutable instance; no torn reads.

---

## Data Ownership Statement
| | |
|---|---|
| **Consumes** | KB JSON artifacts (read-only), registered layout-strategy ids |
| **Produces** | `CompilerProfile` (immutable), `Diagnostic` (category `Profile`) |
| **Never Modifies** | The KB on disk; any profile after publish; any pipeline entity |
| **Never Owns** | `File`, `TranslationUnit`, `Symbol`, `Type`, or **any** project data |
| **Never Depends On** | Any pipeline module; the Project Database; **AI** |

## Acceptance Criteria
- ✓ Loads every KB artifact into one `CompilerProfile` view
- ✓ Validates schema + cross-references; **refuses to serve an invalid profile**
- ✓ Resolves `layoutRules.strategy`; falls back to `StandardCLayout` when absent (ADR-010)
- ✓ **Fatal** when a declared strategy is unregistered — never guesses layout
- ✓ Exposes capability gaps (known-unknowns) instead of inventing defaults
- ✓ Serves an **immutable**, thread-safe, cached view; O(1) hot-path reads
- ✓ Is the **only** module that reads KB JSON
- ✓ Deterministic · Profiles pinned by version for reproducibility

## Failure Scenarios
| Scenario | Expected behaviour | Diagnostics | Recovery |
|---|---|---|---|
| Profile file missing | Refuse to serve | `CDI-PROF-0001` (Fatal) | Install/point at the KB |
| Corrupt/invalid KB JSON | Refuse to serve; report the exact schema failure | `CDI-PROF-0002` (Fatal) | Fix the KB; profiles are data, so no code change |
| `layoutRules.strategy` unregistered | **Refuse to serve the profile** | `CDI-PROF-0003` (Fatal) | Load the compiler plugin that provides the strategy |
| Intrinsic marked `stubRequired` with no strategy | Report; profile invalid | `CDI-PROF-0004` (Error) | Fix KB (this is exactly what KB validation exists to catch) |
| Consumer needs a fact the manual never documented | Report a **capability gap**; consumer degrades | `CDI-PROF-0006` (Warning) | Discover experimentally; add to KB (see `missing_information.md`) |
| Two overlays conflict | Deterministic merge order wins; warn | `CDI-PROF-0007` (Warning) | User adjusts the overlay |
| Concurrent `Get` during load | Callers block until a **complete** profile is published; never observe a partial one | — | — |

## Future Extension Points
- **New compiler KB** (GCC/IAR/TI/Keil/GHS/MSVC): drop in `CompilerProfiles/<Compiler>/*.json`. **No code change, no contract change.**
- **New KB artifact** (e.g. a future `abi_variants.json`): additive surface on `CompilerProfile`; consumers opt in.
- **New layout strategy:** register via a plugin; selected by profile **data** (ADR-010).
- **Profile overlays** (site-specific/user tweaks) already supported by the merge pipeline.
- **KB schema evolution** is versioned independently of the IDM (`VersioningStrategy.md`; note the deferred AR-13 version-matrix risk).

## References
- **Architecture:** `CompilerProfileUsage.md` (provider responsibilities; KB→consumer matrix; `ICompilerProfile` with `LayoutRules`), `CompilerIntegration.md` (`ICompilerPlugin`, `ILayoutStrategy`).
- **IDM entities:** `CompilerProfile` (incl. **`layoutRules`**/`LayoutRules` value object), `Diagnostic`.
- **Compiler Profile elements:** *all of them* — `compiler_profile.json`, `executables.json`, `compiler_flags.json`, `linker_flags.json`, `assembler_flags.json`, `predefined_macros.json`, `keywords.json`, `pragmas.json`, `attributes.json`, `data_types.json`, **`layout_rules.json` (v1.1)**, `memory_qualifiers.json`, `intrinsic_functions.json`, `missing_information.md`.
- **Engineering Decisions:** D-06 (data selects strategy), D-07 (strategies total; never guess), D-12 (KB rules derived, not invented).
- **ADR:** ADR-001, ADR-005, **ADR-010**.
