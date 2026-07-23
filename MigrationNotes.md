# Migration Notes — v1.0 → v1.1

**Scope:** Architecture v1.1, Internal Data Model v1.1, Compiler Knowledge Base v1.1.
**Driver:** the four accepted findings from the pre-implementation architecture review (`ArchitectureReview.md`): **AR-15**, **AR-21**, **AR-17**, **AR-08**.

---

## 0. Executive summary

| Question | Answer |
|---|---|
| **Is v1.1 a breaking change?** | **No.** Every change is additive. IDM `schemaVersion` 1.0 → **1.1 (MINOR)**. |
| **Is a data migration required?** | **No.** A v1.0 record is a valid v1.1 record. No up-conversion script is needed. |
| **Do stored `EntityId`s change?** | **No.** Including `TranslationUnit` ids — the new `#<variantKey>` suffix is *omitted* for the default variant, so v1.0 ids are byte-identical. |
| **Do existing modules change?** | **None added, none removed, none renamed.** Two modules gain an obligation (Semantic Resolver delegates layout; every graph consumer uses the traversal service). |
| **Does determinism (D1) change?** | It gets **stronger** — diagnostics and traversals are now explicitly normalized/ordered. |
| **What must engineering do before coding?** | Read §5 (Implementation checklist). Nothing to migrate; several things to *honor*. |

**Net:** four significant review findings were resolved without breaking a single stored project — the additive-first versioning policy working as designed.

---

## AR-15 — Diagnostic Entity

### What changed
| Artifact | Change |
|---|---|
| `InternalDataModel/Diagnostic.md` | **NEW entity** (the IDM goes from 34 → 35 entities). |
| `InternalDataModel/TranslationUnit.md` | `diagnostics: list<Ref<Diagnostic>>` now **resolves**. Added rule: `status=Error` ⇒ ≥1 `Fatal`/`Error` diagnostic. |
| `InternalDataModel/Report.md` | `diagnostics: list<Ref<Diagnostic>>` now **resolves**. Added `Diagnostic` relationship row. |
| `InternalDataModel/README.md` | Entity index + note that "all `Ref<>` must resolve" now genuinely holds. |
| `InternalDataModel/OwnershipMatrix.md` | New ownership row + **invariant OI6** (the deliberate many-producer exception). |
| `InternalDataModel/RelationshipDiagram.md` | Diagnostic attachment edges. |
| `Architecture/ProjectDatabase.md` | `Diagnostic` added to the entity catalog + logical schema. |
| `Architecture/CompilerIntegration.md` | `IToolchainAdapter.ParseDiagnostics` now returns real, **normalized** `Diagnostic`s (was an undefined `DiagnosticSet`). |

### Why (the defect being closed)
v1.0 typed two fields as `list<Ref<Diagnostic>>` while **no `Diagnostic` entity existed**. This (a) violated the universal rule that all `Ref<>` must resolve, and (b) left every error/warning in the product with no identity, owner, serialization, or persistence — guaranteeing that each module would invent its own ad-hoc error shape on day one.

### Backward compatibility
**Fully additive.** `diagnostics` was already optional with default `[]`. v1.0 records that never populated it remain valid and unchanged.

### Migration
**None required.** No stored data to transform.

### What engineering MUST honor (new obligations)
1. **One error shape.** No module may define its own error/warning type. `Diagnostic` is the only one.
2. **Normalize before persisting** (`Diagnostic.md §Deterministic normalization`): strip absolute paths, timestamps, PIDs, hostnames, temp names, addresses, locale, tool banners; canonicalize numbers; **sort** collections by `(file, line, col, code)`; **dedupe** into `occurrenceCount`. Raw bytes go to `rawArtifact`, excluded from hashing.
   *This is a determinism obligation:* unnormalized diagnostics would break invariant **D1** (and were a root cause in review finding AR-23).
3. **AI never produces a `Diagnostic`.** AI output is advice (`AIContext`, `authoritative=false`). This preserves both AI isolation and diagnostic determinism.
4. **Deterministic ids:** `id = "diag:<scope>#<stableHash>"` over *normalized* content — so the same problem re-detected yields the same id (dedupable, diffable across revisions).

---

## AR-21 — Per Translation Unit Build Configuration

### What changed
| Artifact | Change |
|---|---|
| `InternalDataModel/BuildConfiguration.md` | **NEW** `CompileCommand` **value object** (not a new entity); new optional `compileCommands: list<CompileCommand>`; new `resolutionPolicy` (default `InheritAndOverride`); `harvestedFrom` gained `CMake`, `CompileCommandsJson`, `TaskingProject`. Existing fields **retained**, now serving as **defaults**. |
| `InternalDataModel/TranslationUnit.md` | New optional `compileCommandRef`, `variantKey` (default `"default"`), `effectiveIncludeDirs`. `effectiveDefines` keeps its name — now *resolved* rather than copied. `inputHash` covers **effective** settings. |
| `Architecture/ProjectDatabase.md` | `CompileCommand` in the catalog; `ImpactOf` note on per-file precision. |

### Why (the defect being closed)
v1.0 held includes/defines **only** at project scope. Real builds (Make, CMake, `compile_commands.json`, TASKING/Eclipse) compile the *same file* with *different* defines across targets. A project-scoped-only model parses files under the wrong macro environment → wrong conditional compilation → wrong symbols → wrong tests. A silent-correctness failure at the very first pipeline stage.

### Backward compatibility
**Fully additive and behavior-preserving.**
- Absent `compileCommands` ⇒ every TU inherits the config defaults — **exactly v1.0 semantics**.
- **TU ids are stable:** the `#<variantKey>` suffix is **omitted** for the default variant, so `tu:src/util.c@default` is unchanged.

### Migration
**None required** for single-variant projects. Multi-variant projects gain fidelity *on re-import* (the Scanner emits `CompileCommand`s); no transformation of existing records.

### Resolution semantics (the one rule to implement correctly)
```
effective = configDefaults ⊕ matchingCompileCommand
  · null field in the command  → INHERIT the config default
  · non-null field             → REPLACE the default
  · defines                    → merge key-wise (command wins on conflict)
  · includeDirs                → command's list PREPENDS the defaults (search order preserved)
  · no matching command        → inherit entirely (v1.0 behavior)
  · resolutionPolicy=ExplicitOnly → a TU MUST have a command; nothing is inherited
```
The result is **materialized** on the TU (`effectiveDefines`, `effectiveIncludeDirs`) so no downstream stage ever re-derives it.

### Compiler independence is preserved
A `CompileCommand` stores **neutral** includes/defines/capabilities — **never a raw flag string**. Parsing a native command line (`-DX`, `--define=X`, `/D X`) into neutral fields is the **importer's/plugin's** job. The IDM never sees flag syntax. `originHash` keeps provenance without storing dialect.

### Incremental win (free consequence)
Because `inputHash` now covers *effective* settings, changing one file's compile command invalidates **only that TU** — not the whole project.

---

## AR-17 — Compiler Layout Strategy

### What changed
| Artifact | Change |
|---|---|
| `CompilerProfiles/Tasking/layout_rules.json` | **NEW KB artifact (KB v1.1).** TASKING's record-layout rules as **data** (halfword/word packing, bit-field rules, `__sfrbit*` access widths), derived verbatim from the frozen `data_types.json`. |
| `InternalDataModel/CompilerProfile.md` | New `layoutRules: LayoutRules` field + the **three-way separation** table. |
| `InternalDataModel/Struct.md`, `Union.md` | Layout is **computed by the profile-selected `ILayoutStrategy`**, not by the Semantic Resolver. **No stored field changed.** |
| `Architecture/CompilerIntegration.md` | **NEW `ILayoutStrategy`** L0 interface; `ICompilerPlugin` gains `Layout`; `ICompilerProfile` gains `LayoutRules`. |
| `Architecture/ParserArchitecture.md` | Semantic Resolver **delegates** layout; the three-way separation is normative. |
| `Architecture/CompilerProfileUsage.md` | `layout_rules.json` → consumer matrix; Provider resolves & validates the strategy. |

### Why (the defect being closed)
v1.0 said layout was "computed by the Semantic Resolver from `CompilerProfile.abi`". But layout **rules** are compiler-specific *algorithms*, not scalar parameters: MSVC vs GCC bit-field straddling and allocation units differ; TASKING auto-packs halfword and word (already documented in the frozen KB). One hard-coded routine parameterized by scalar ABI facts would **silently mis-lay-out structs** — a hidden compiler dependence inside the "compiler-independent" core, producing wrong offsets, wrong marshaled test values, and false pass/fail on target.

### The separation (now normative)
| Layer | Kind | Holds |
|---|---|---|
| **CompilerProfile** | **Data** | `abi` (sizes/alignment) **+ `layoutRules`** (strategy id + parameters) |
| **Compiler Layout Rules** | **Strategy** (`ILayoutStrategy`, in the **compiler plugin**; built-in `StandardCLayout` for conforming compilers) | the **algorithm** only |
| **Semantic Resolver** | **Compiler-independent consumer** | calls `ComputeLayout(...)`, stores the neutral result. **No offsets. No `if (compiler == …)`.** |

```
layout = ILayoutStrategy.ComputeLayout(recordShape, profile.Abi, profile.LayoutRules)
```

### Backward compatibility
**No stored field changed** — `offsetBytes`, `offsetBits`, `bitWidth`, `isPacked`, `packAlignment`, `sizeBytes`, `alignBytes` keep their shape. Only *who computes them* moves. A profile without `layoutRules` resolves to `StandardCLayout`, reproducing v1.0 results byte-for-byte.

### Migration
**None required.** Re-resolution under an unchanged profile yields identical offsets.
**Caveat to verify, not to migrate:** if any v1.0 prototype hard-coded TASKING's halfword packing in the core, that code moves into the TASKING plugin's `TriCoreRecordLayout` strategy. There is no *data* to migrate — only code to relocate.

### What engineering MUST honor
1. The Semantic Resolver **may not compute offsets**. An architecture test forbids layout arithmetic outside a registered strategy.
2. Strategies are **deterministic and total** (D1): same `(recordShape, abi, layoutRules)` ⇒ same layout, always.
3. **Never guess an offset.** An un-layoutable record raises a `Semantic` `Diagnostic` (`Error`).
4. An unresolvable `layoutRules.strategy` is a **`Fatal` `Profile` `Diagnostic`** — the profile is unusable.

---

## AR-08 — Graph Traversal Contract

### What changed
| Artifact | Change |
|---|---|
| `Architecture/GraphTraversalContract.md` | **NEW document.** Normative contract for the six cyclic/unbounded graphs. |
| `InternalDataModel/README.md` | New §2.8 binding all graph consumers to the contract. |
| `InternalDataModel/RelationshipDiagram.md` | Cycle-capable edges marked **⟲**. |
| `Architecture/ParserArchitecture.md`, `ProjectDatabase.md` | Resolver + `ImpactOf` bound to the contract. |

### Why (the defect being closed)
The IDM is **deliberately cyclic** (recursion, self-referential types, alias chains, mutually-including headers). v1.0 bounded only the call-graph slice. Every other consumer — report call-tree renderer, type serializer, snapshot builder, impact analysis — could infinite-loop or stack-overflow. Because `Ref<>` hides cycles inside any single record, this is easy to introduce and hard to catch in review.

### The six graphs
Call ⟲ · Reference ⟲ · Type ⟲ · Statement (unbounded depth) · Expression (unbounded depth) · Include ⟲

### The six rules (all mandatory)
**T1** visited set · **T2** explicit depth bound · **T3** **iterative, never language-recursive** · **T4** cycle is *data*, not an error · **T5** deterministic (sorted) successor order · **T6** node budget.

### Backward compatibility
**Zero schema impact.** Adds **no entity, no field, no module**. It constrains *behavior* only — which is why v1.1 needs no schema change for it.

### Migration
**None.** Route existing/planned traversal code through the shared service.

### What engineering MUST honor
1. **No hand-rolled recursion** over the six graphs. Inject the traversal service (an L0 contract). Enforced by an architecture test.
2. **Cycles are normal C** — a detected cycle is a `backEdge` observation, **not** an exception. Only genuinely-illegal cycles (e.g. a `Typedef` alias cycle) escalate to a `Diagnostic`.
3. **Report truncation honestly.** A traversal that hits its depth/node budget returns `DepthLimitExceeded`/`NodeBudgetExceeded`; the consumer must surface that rather than present a partial graph as whole.
4. Add the mandatory cycle fixtures to the golden corpus: direct recursion, mutual recursion, self-referential struct, mutually-recursive structs, typedef cycle, mutually-including headers.

---

## 5. Implementation checklist (v1.1 gate)

| # | Obligation | Owner | Enforced by |
|---|---|---|---|
| 1 | All errors/warnings flow through `Diagnostic`; no ad-hoc error types | every module | code review + architecture test |
| 2 | Diagnostics normalized (paths/timestamps/PIDs/locale stripped, sorted, deduped) before persist | every producer | normalization lint + D1 double-run |
| 3 | AI never emits a `Diagnostic` | AI Advisor | architecture test (OI6) |
| 4 | Native command lines parsed to **neutral** `CompileCommand` fields; no raw flag strings in the IDM | Scanner / compiler plugins | lint (raises a `Configuration` `Diagnostic`) |
| 5 | TU `effectiveDefines`/`effectiveIncludeDirs` resolved once and materialized | Preprocessor | unit tests on the ⊕ rule |
| 6 | Semantic Resolver computes **no** offsets; delegates to `ILayoutStrategy` | Semantic Resolver | architecture test (no layout arithmetic outside a strategy) |
| 7 | Layout strategies deterministic + total; never guess an offset | compiler plugins | strategy conformance tests + D1 |
| 8 | No hand-rolled recursion over the six graphs | every graph consumer | architecture test |
| 9 | Cycle fixture corpus passes for every graph consumer | QA | golden-fixture suite |
| 10 | `schemaVersion` written as `1.1`; readers accept `>=1.0 <2.0` | Project Database | contract tests |

---

## 6. What was deliberately NOT changed

The other 20 review findings are **intentionally deferred** to Engineering Contracts, implementation, or a future version — see `EngineeringDecisions.md` and `ArchitectureDecisionLog.md`. Notably **not** in v1.1: revision/artifact GC (AR-01), coverage storage scaling (AR-02), interning concurrency (AR-05), cross-process DB concurrency (AR-06), float canonicalization (AR-10), the tri-axis version matrix (AR-13). These are real risks with real owners — they are simply not *model amendments*, so they do not belong in a v1.1 spec bump.
