# Contract: ISemanticResolver

| | |
|---|---|
| **Architecture module** | Semantic Resolver (**unchanged**) |
| **Layer** | L2 |
| **Binds to** | Architecture v1.1 `ParserArchitecture.md §1` (incl. the v1.1 three-way layout split), `AST.md`, `GraphTraversalContract.md` |
| **Key ADRs** | **ADR-010** (layout is a profile-selected strategy), **ADR-011** (traversal), ADR-003 (lowering) |

---

## 1. Purpose
Turn the transient AST into the **persisted, compiler-neutral semantic model**: bind names to `Symbol`s, resolve and **intern** `Type`s, infer parameter directions, build `CallSite`s and `Reference`s, and **lower** everything into the Project Database. It owns more IDM entities than any other module.

> **The v1.1 rule that defines this module (ADR-010): it computes NO layout.** It resolves member types and then **delegates** to the profile-selected `ILayoutStrategy`. It contains no offsets, no bit-field arithmetic, and no `if (compiler == …)`. This is what makes "the Semantic Resolver is compiler-independent" **true rather than aspirational**.

## 2. Responsibilities
- **Symbol binding:** name → `Symbol` (linkage, storage, scope, `isDefined`, `binding`, `aliasOf`).
- **Type resolution + interning:** build `Type` and its subtypes; **intern** structurally-identical types to one id (value semantics); resolve `Typedef` chains to `canonicalType`.
- **Layout — by delegation (ADR-010):**
  `layout = ILayoutStrategy.ComputeLayout(recordShape, profile.Abi, profile.LayoutRules)`
  and **store the neutral result** (`offsetBytes`, `offsetBits`, `bitWidth`, padding, `sizeBytes`, `alignBytes`) on `Struct`/`Union`.
- **Scalar facts** from `CompilerProfile.abi`: sizes, alignment, signedness, endianness → `PrimitiveType`, `PointerType`, `Enum.underlyingType`.
- **Parameter direction inference:** value/`const*` ⇒ `In`; non-const pointer/array ⇒ `Out`/`InOut`; record `directionSource` (`Inferred`/`UserOverride`/`ProfileHint`).
- **Call graph:** one `CallSite` per call — `Resolved` / `ExternalUndefined` / `Indirect` / `Intrinsic` / `Unresolved`.
- **References:** every use-site (`Read`/`Write`/`Call`/`AddressOf`/…) → drives global in/out classification and impact analysis.
- **Function facts:** signature, `readsGlobals`/`writesGlobals`, complexity, neutral `roleMetadata` (ISR/inline — **values from the profile, not behavior**).
- **Lower** all of it into the DB, then **release the AST** (ADR-003).

## 3. Non-Responsibilities
- **Does NOT compute record layout.** (ADR-010 — the single most important non-responsibility in this contract.)
- **Does not parse or lex.**
- **Does not decide what to stub or test** (`IInterfaceAnalyzer`).
- **Does not read the KB** directly — only the served `CompilerProfile`.
- **Does not interpret inline assembly** (opaque from the parser).
- **Does not persist the AST**; the AST must not escape L2.

## 4. Consumes
| Entity | Notes |
|---|---|
| AST (transient) | From `IParser` |
| `Statement`, `Expression` | Structural summaries from `IParser` |
| `TranslationUnit` | Scope, `effectiveDefines`, span anchoring |
| `CompilerProfile` | **`abi`**, **`layoutRules`**, `keywords` (qualifier semantics), `attributes`, `pragmas`, `intrinsics`, `memoryQualifiers` |
| `ILayoutStrategy` | **Injected**; selected by `profile.layoutRules` (ADR-010) |

## 5. Produces
| Entity | Notes |
|---|---|
| `Symbol` | Identity/linkage/binding |
| `Type` + `PrimitiveType`, `PointerType`, `ArrayType`, `FunctionPointerType`, `Struct`, `Union`, `Enum`, `Typedef` | Interned; layout **from the strategy** |
| `Function`, `Parameter`, `Variable` | Signatures, directions, globals |
| `CallSite` | The call graph |
| `Reference` | Every use-site |
| `Diagnostic` | Category `Semantic` |

> This module owns **more IDM entities than any other**. See `OwnershipMatrix.md`.

## 6. Public Operations

### `Resolve`
- **Purpose:** Bind, type, and lower one TU's AST into the semantic model.
- **Inputs:** `ResolveRequest { tuRef, ast, statements[], expressions[], profileRef, layoutStrategy, traversal, revision, cancellation }`
- **Outputs:** `ResolveResult { symbols[], types[], functions[], variables[], callSites[], references[], diagnostics[], outcome }`
- **Errors:** `UnresolvedType` (Error), `UnresolvedSymbol` (Error), `LayoutFailed` (Error — **from the strategy; never guessed**), `TypedefCycle` (Error), `AmbiguousBinding` (Error)
- **Preconditions:** AST available; profile validated; **`ILayoutStrategy` resolved** (an unregistered strategy is `Fatal` at `ICompilerProfileManager` — this module never runs without one).
- **Postconditions:** All entities lowered to the DB; **types interned deterministically**; `TranslationUnit.status = Resolved|Lowered|Error`; **the AST is released**. Every `Struct`/`Union` layout came **from the strategy** — never computed here.

### `ResolveTypes`
- **Purpose:** Resolve and intern the type graph for a TU.
- **Inputs:** `{ tuRef, ast, profileRef, layoutStrategy, traversal }`
- **Outputs:** `Type[]` (interned)
- **Errors:** `UnresolvedType`, `LayoutFailed`, `TypedefCycle`
- **Postconditions:** Structurally-identical types share **one id** (D1). **The type graph is cyclic** (`struct node { struct node *next; }`, mutually-recursive types) ⇒ **MUST use `IGraphTraversal`** (ADR-011): visited set, iterative walk, cycles as back-edges. **A `Typedef` alias cycle is illegal C** ⇒ escalate to a `Diagnostic` (the one case where a cycle *is* an error).

### `InferParameterDirections`
- **Purpose:** Classify each parameter `In`/`Out`/`InOut`.
- **Inputs:** `{ functionRef, userOverrides? }`
- **Outputs:** `Parameter[]` with `direction` + `directionSource`
- **Errors:** none (unknown ⇒ `Unknown`, surfaced to the user)
- **Postconditions:** `Out`/`InOut` require a pointer/array type (a by-value scalar can never be an output). A `UserOverride` **wins** and is **persisted** (so results stay reproducible).

### `BuildReferencesAndCallSites`
- **Purpose:** Record every use-site and call.
- **Inputs:** `{ tuRef, ast, traversal }`
- **Outputs:** `Reference[]`, `CallSite[]`
- **Errors:** `UnresolvedSymbol` (Warning for externals — expected; they become stub candidates)
- **Postconditions:** `Function.readsGlobals`/`writesGlobals` derived from `Reference` kinds; an intrinsic callee is tagged via `profile.intrinsics` (**recognition only** — stored neutrally).

## 7. Dependencies
- `IParser` (AST)
- `ICompilerProfileManager` (`abi`, `layoutRules`, `keywords`, `attributes`, `intrinsics`)
- **`ILayoutStrategy`** (injected; **ADR-010**)
- **`IGraphTraversal`** (type + reference graphs; **ADR-011**)
- `IProjectKnowledgeModel` (lower/persist; intern)
- `IDiagnosticService`

## 8. Forbidden Dependencies
`IProjectScanner` · `IInterfaceAnalyzer` · Generators · `ITestEnvironmentBuilder` · `ITestRunner` · `ICoverageProvider` · `IReportGenerator` · `ICompilerAdapter` · **`IAIProvider`**.
**Forbidden in this module's source (architecture-tested):**
- **any layout/offset arithmetic** (ADR-010 — it must all be in a strategy),
- any compiler name or `if (compiler == …)`,
- any hand-rolled recursion over the Type/Reference graphs (ADR-011).

## 9. Thread Safety Requirements
- TUs are resolved **in parallel**; the resolver must be re-entrant.
- ⚠️ **`Type` interning is a shared-mutable hotspot across threads** — this is **deferred risk AR-05** (*Population-Phase Concurrency Contract*). Interning **must be deterministic**: a race that yields two ids for one structural type **breaks D1**.
  **Do not improvise a locking scheme — escalate** (`README.md §6`).
- `CompilerProfile` and `ILayoutStrategy` are immutable/shared and must be safe to call concurrently (a strategy must be **stateless**).

## 10. Determinism Requirements
- Same AST + same profile + same strategy ⇒ **identical symbols, types, ids, layouts** (D1).
- **Interning is deterministic:** the same structural type always yields the same id, on every run and machine.
- **Layout is deterministic and total** (ADR-010 / D-07): identical `(recordShape, abi, layoutRules)` ⇒ identical layout, **always**. A strategy that cannot lay out a record raises a `Diagnostic` — **it never guesses an offset**.
- All emitted collections are deterministically ordered; traversal successor order is sorted (ADR-011 T5).

## 11. Diagnostics Produced
| Code | Severity | Category | When |
|---|---|---|---|
| `CDI-SEM-0001` | Error | Semantic | Unresolved type |
| `CDI-SEM-0002` | Warning | Semantic | Unresolved external symbol (**expected** — becomes a stub candidate) |
| `CDI-SEM-0003` | Error | Semantic | **Record layout failed** — strategy could not lay it out (**never guessed**) |
| `CDI-SEM-0004` | Error | Semantic | `Typedef` alias **cycle** (illegal C — the one cycle that *is* an error) |
| `CDI-SEM-0005` | Error | Semantic | Ambiguous/conflicting declaration |
| `CDI-SEM-0006` | Warning | Semantic | Parameter direction `Unknown` — user should confirm |
| `CDI-SEM-0007` | Warning | Semantic | Write to a `const` object |
| `CDI-SEM-0008` | Warning | Semantic | Type/reference graph traversal truncated (budget) |
| `CDI-SEM-0009` | Warning | Semantic | Profile **capability gap** hit — a needed ABI/layout fact is undocumented (**did not guess**) |

## 12. Performance Expectations
- Resolution is CPU-bound and parallel across TUs.
- **Interning must be O(1)** by structural hash — it is called for every type occurrence.
- Layout is computed **once per record shape** and cached with the interned type — never recomputed per use.
- ⚠️ Memory: AST + annotated model + lowering output may be live simultaneously ⇒ **deferred AR-07** (bounded-memory frontend). Release the AST **promptly** after lowering.

## 13. Definition of Done
- Acceptance Criteria pass.
- **Architecture test (critical): no layout arithmetic anywhere in this module** — all offsets come from an `ILayoutStrategy` (ADR-010).
- **Architecture test:** no compiler name; no hand-rolled graph recursion.
- **Layout conformance:** for the TASKING profile, `TriCoreRecordLayout` reproduces the KB's documented halfword/word packing and bit-field rules; a `StandardCLayout` profile reproduces standard C layout.
- **Cycle fixtures:** self-referential struct, mutually-recursive structs, alias chain — all **terminate**; a typedef cycle **errors**.
- **Determinism test:** identical ids/types/layouts across runs, OSes, and thread counts.

---

## Data Ownership Statement
| | |
|---|---|
| **Consumes** | AST (transient), `Statement`, `Expression`, `TranslationUnit`, `CompilerProfile` (`abi`, **`layoutRules`**, `keywords`, `attributes`, `intrinsics`), `ILayoutStrategy` |
| **Produces** | `Symbol`, `Type` (+ all 8 subtypes), `Function`, `Parameter`, `Variable`, `CallSite`, `Reference`, `Diagnostic` (category `Semantic`) |
| **Never Modifies** | The AST (consumes then releases); `CompilerProfile`; `Statement`/`Expression` structure (it annotates, the Parser owns the shape) |
| **Never Owns** | **Record layout algorithms** (ADR-010 — the strategy owns them); `Dependency`/`TestEnvironment` (Interface Analyzer); any test/coverage/report entity |
| **Never Depends On** | `IInterfaceAnalyzer`, Generators, any L3 stage, **AI** |

## Acceptance Criteria
- ✓ Binds symbols; resolves + **interns** types deterministically
- ✓ **Computes NO layout** — delegates to the profile-selected `ILayoutStrategy` (**ADR-010**)
- ✓ **Contains no compiler name and no offset arithmetic** (architecture test)
- ✓ Stores the strategy's neutral layout result on `Struct`/`Union`
- ✓ **Never guesses an offset** — an un-layoutable record raises an `Error` diagnostic
- ✓ Infers parameter directions; honors + persists user overrides
- ✓ Builds `CallSite`s (incl. indirect/intrinsic/external classification) and `Reference`s
- ✓ Derives `readsGlobals`/`writesGlobals` from references
- ✓ **Terminates on cyclic type/reference graphs** via `IGraphTraversal`; a **typedef cycle errors**
- ✓ Lowers to the DB and **releases the AST** (ADR-003)
- ✓ Deterministic (ids, types, layouts) · Thread safe

## Failure Scenarios
| Scenario | Expected behaviour | Diagnostics | Recovery |
|---|---|---|---|
| **Self-referential struct** (`struct node { struct node *next; }`) | Terminate via visited set; emit a pointer field | — (normal) | Cycles are **data** (ADR-011) |
| **Mutually-recursive types** | Terminate; back-edges recorded | — | Normal |
| **Typedef alias cycle** | **Error** — this cycle is illegal C | `CDI-SEM-0004` | User fixes the source |
| **Layout strategy cannot lay out a record** | **Fail loudly. Never guess.** | `CDI-SEM-0003` (Error) | Fix the KB `layout_rules.json` or the strategy. A guessed offset would silently corrupt on-target tests (D-07) |
| Unregistered layout strategy | Never reached — `ICompilerProfileManager` already failed `Fatal` | `CDI-PROF-0003` | Install the compiler plugin |
| Unresolved **external** symbol | **Expected**; mark undefined; it becomes a stub candidate | `CDI-SEM-0002` (Warning) | `IInterfaceAnalyzer` will stub it |
| Unresolved **type** | Error; affected symbols degraded | `CDI-SEM-0001` | Usually a missing include (`CDI-PRE-0001`) |
| Profile lacks a needed ABI/layout fact | Report a **capability gap**; do **not** default | `CDI-SEM-0009` | Discover experimentally; add to KB (`missing_information.md`) |
| Ambiguous parameter direction | Mark `Unknown`; surface to user | `CDI-SEM-0006` | User overrides; override is persisted (reproducible) |
| Deep type nesting | Bounded iterative traversal; no stack overflow | `CDI-SEM-0008` if budget hit | Report truncation honestly |
| Concurrent interning race | ⚠️ **Must not** produce duplicate ids (would break D1) | — | **Deferred AR-05** — escalate, do not improvise |

## Future Extension Points
- **New compiler with exotic layout** (MSVC bit-fields, TI vectors): ships **its own `ILayoutStrategy`** in its plugin. **No change to this module.** *(This is exactly what ADR-010 bought.)*
- **New extension keyword/qualifier semantics:** KB data (`keywords.json`, `memory_qualifiers.json`) → neutral `metadata`. No code change.
- **New type kind:** ⚠️ closed discriminator ⇒ **deferred AR-04** (MAJOR). Escalate.
- **Improved direction inference** (e.g. from usage analysis): internal; `directionSource` already models provenance.
- **Alternative parser backend:** this module consumes a neutral AST, so a parser swap requires no change here.

## References
- **Architecture:** **`ParserArchitecture.md §1`** (v1.1: *"Semantic Resolver — binds and types using `Abi`, and **obtains record layout by calling the injected `ILayoutStrategy`**. It contains no layout algorithm of its own"*; the **three-way separation** table), **`CompilerIntegration.md`** (`ILayoutStrategy`), **`GraphTraversalContract.md`** (G2 Reference, G3 Type), `AST.md` (AST transient), `ProjectDatabase.md` (lowering, interning).
- **IDM entities:** `Symbol`, `Type`, `PrimitiveType`, `PointerType`, `ArrayType`, `FunctionPointerType`, **`Struct`**, **`Union`**, `Enum`, `Typedef`, `Function`, `Parameter`, `Variable`, `CallSite`, `Reference`, `Diagnostic`; **`CompilerProfile.layoutRules`**.
- **Compiler Profile elements:** `data_types.json` (`Abi`), **`layout_rules.json` (v1.1)**, `keywords.json`, `memory_qualifiers.json`, `attributes.json`, `pragmas.json`, `intrinsic_functions.json`, `missing_information.md` (capability gaps).
- **Engineering Decisions:** **D-06** (data selects strategy; not folded into `IEmitDialect`), **D-07** (strategies total; never guess), D-09/D-10 (iterative traversal; cycles are data), D-12 (KB rules derived, not invented).
- **ADR:** **ADR-010**, **ADR-011**, ADR-003, ADR-002, ADR-012 (AR-05, AR-07, AR-04 deferred).
