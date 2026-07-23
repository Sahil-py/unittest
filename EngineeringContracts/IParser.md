# Contract: IParser

| | |
|---|---|
| **Architecture module** | Parser (**unchanged**) |
| **Layer** | L2 |
| **Binds to** | Architecture v1.1 `ParserArchitecture.md`, `AST.md`; KB `parser_notes.md`, `pragmas.json`, `attributes.json` |
| **Key ADRs** | **ADR-002** (parser knows only Tokens, AST, Profile), **ADR-003** (AST is transient) |

---

## 1. Purpose
Build a **neutral AST** from a `TokenStream`. The parser is a **standard C parser plus profile-driven extension hooks**. It contains **no compiler name, no `if (tasking)`, no knowledge of `__near`/`__interrupt`/intrinsics**. Every non-standard construct is resolved by **asking the profile** what category it belongs to.

> **This is the module the whole compiler-independence claim rests on.** If a compiler name ever appears here, the architecture has failed.

## 2. Responsibilities
- Parse the C grammar (C90/99/11/17 per `languagePolicy`) into the **neutral AST** defined in `Architecture/AST.md`.
- Handle extension constructs via the **hook points** (`ParserArchitecture.md §2`) — for each, the parser knows only the *generic category*, never the compiler meaning:
  - unknown `__xyz` before a declarator → `Keywords.Classify` → qualifier/keyword/attribute
  - `__attribute__((...))` / `__name__` → `Attributes.Resolve`
  - `#pragma foo` → `Pragmas.Resolve` (`Ignore` / `Preserve` / `Effect`)
  - `__asm(...)` → captured **opaquely** (template + operand lists); **never interpreted**
  - intrinsic call → parsed as a **normal call**; tagged later by Semantic/Generators via `Intrinsics.Lookup`
- Record **profile-derived facts as neutral `metadata`** on AST nodes (e.g. placement, ISR vector) — values, never behavior.
- Produce the **structural** entities: `Statement` and `Expression` summaries (coverage/decision anchors).
- Recover from syntax errors to keep parsing (one bad function ≠ lost file).

## 3. Non-Responsibilities
- **Does not lex** (`ILexer`) or **preprocess** (`ISourceResolver`).
- **Does not resolve symbols, types, sizes, or layout** — that is `ISemanticResolver`. The parser does **not** compute `sizeof`.
- **Does not interpret inline assembly.** Ever. It is an opaque span.
- **Does not know what an extension keyword means** — only its profile-assigned *category*.
- **Does not persist the AST** (ADR-003) — the AST is transient and must not escape L2.

## 4. Consumes
| Entity / input | Notes |
|---|---|
| `TokenStream` | From `ILexer` (transient) |
| `TranslationUnit` | Span anchoring, `effectiveDefines` context |
| `CompilerProfile` | **`keywords`**, **`attributes`**, **`pragmas`**, `languagePolicy` (C standard) |

## 5. Produces
| Entity / output | Notes |
|---|---|
| **AST** | **Transient** (L2-only; ADR-003). Handed to `ISemanticResolver`; **never** written to the DB. |
| `Statement` | Structural summary (kind, span, parent/children, `controllingExpression`, `branchCount`, `isDecisionPoint`) |
| `Expression` | Structural summary (kind, span, operator, operands, `isConditionAtom` for MC-DC) |
| `Diagnostic` | Category `Parse` |

## 6. Public Operations

### `Parse`
- **Purpose:** Build the AST for a TU from its token stream.
- **Inputs:** `ParseRequest { tuRef, tokens: TokenStream, profileRef, cancellation }`
- **Outputs:** `ParseResult { ast: Ast (transient), statements: Statement[], expressions: Expression[], diagnostics[], outcome }`
- **Errors:** `SyntaxError` (Error), `UnknownExtension` (Warning/Error per policy), `UnsupportedConstruct` (Error), `RecursionLimit` (Error)
- **Preconditions:** Tokens produced; profile validated.
- **Postconditions:** The AST contains **no compiler-specific node kinds** — only neutral kinds plus `metadata`. Inline asm is an **opaque** node. Every `Statement`/`Expression` has a valid `SourceSpan` inside `Function.bodySpan`. Parsing is **iterative or depth-bounded** — deeply nested code must not overflow the stack.

### `ParseDeclarationsOnly`
- **Purpose:** A fast path that parses declarations/signatures without function bodies (for header-only or interface-only passes).
- **Inputs:** `{ tuRef, tokens, profileRef }`
- **Outputs:** `ParseResult` (no statements/expressions)
- **Errors:** as `Parse`.
- **Postconditions:** Cheaper; used where bodies are not needed. Same neutrality guarantees.

## 7. Dependencies
- `ILexer` (token stream)
- `ICompilerProfileManager` (`keywords`, `attributes`, `pragmas`, `languagePolicy`)
- `IDiagnosticService`

## 8. Forbidden Dependencies
`IProjectScanner` · `ISemanticResolver` *(the resolver consumes the parser's AST, not vice-versa)* · `IProjectKnowledgeModel` · `IInterfaceAnalyzer` · Generators · `ITestRunner` · `ICoverageProvider` · `IReportGenerator` · `ICompilerAdapter` · **`IAIProvider`**.
**Absolutely forbidden in this module's source:** any compiler name; any hard-coded extension keyword, pragma, attribute, or intrinsic; any ABI/size knowledge; any inline-asm interpretation. **Enforced by architecture test (ADR-002).**

## 9. Thread Safety Requirements
- **Stateless and re-entrant** — TUs are parsed in parallel; one parser instance serves many threads.
- Profile tables are immutable/shared.
- No global symbol table in the parser (symbol binding is the Resolver's job) ⇒ no cross-TU shared mutable state.

## 10. Determinism Requirements
- Same tokens + same profile ⇒ **identical AST, identical `Statement`/`Expression` sets, identical ids** (D1).
- `Statement`/`Expression` ids are **span-based** (`stmt:<file>#<line>:<col>`) ⇒ stable across unrelated edits.
- Node/child ordering is source order — never hash or thread order.
- Error-recovery decisions must be deterministic (the same malformed input recovers identically every time).

## 11. Diagnostics Produced
| Code | Severity | Category | When |
|---|---|---|---|
| `CDI-PARSE-0001` | Error | Parse | Syntax error (recovered) |
| `CDI-PARSE-0002` | Error | Parse | Unsupported construct (see `unsupported_features.md`) |
| `CDI-PARSE-0003` | Warning | Parse | Unknown extension construct — no profile rule; treated per policy |
| `CDI-PARSE-0004` | Warning | Parse | Pragma unknown to the profile → ignored |
| `CDI-PARSE-0005` | Warning | Parse | Attribute unknown to the profile → ignored |
| `CDI-PARSE-0006` | Info | Parse | Inline assembly captured opaquely (not interpreted) |
| `CDI-PARSE-0007` | Error | Parse | Nesting/recursion limit exceeded |
| `CDI-PARSE-0107` | Error | Parse | *(example code from IDM `Diagnostic.md`)* — reserved |

## 12. Performance Expectations
- Target: **> 5 MB/s** of preprocessed source per core.
- **Single pass**; no backtracking-heavy grammar.
- Memory proportional to the current TU, not the project. ⚠️ A TU with hundreds of register headers produces a very large AST — see deferred **AR-07** (bounded-memory frontend). Do not hold AST + annotated copy + lowering output simultaneously if avoidable.
- The AST must be **released promptly** after lowering (ADR-003).

## 13. Definition of Done
- Acceptance Criteria pass.
- **Architecture test (the critical one):** grep proves **zero** compiler names, zero hard-coded extension keywords/pragmas/attributes/intrinsics in this module.
- **Portability proof:** parsing the *same* source under a *different profile* changes extension handling **with no code change**.
- **Fixtures:** every construct in the KB `examples/` folder parses; inline asm stays opaque; unknown pragma/attribute degrades gracefully; deeply-nested code does not stack-overflow.
- **Determinism test:** identical ASTs/ids across runs and OSes.
- The AST does not escape L2 (architecture test).

---

## Data Ownership Statement
| | |
|---|---|
| **Consumes** | `TokenStream` (transient), `CompilerProfile` (`keywords`, `attributes`, `pragmas`, `languagePolicy`), `TranslationUnit` |
| **Produces** | AST (**transient**), `Statement`, `Expression`, `Diagnostic` (category `Parse`) |
| **Never Modifies** | Source; `CompilerProfile`; `TranslationUnit`; any entity it does not produce |
| **Never Owns** | `Symbol`, `Type`, `Function`, `Variable`, `CallSite`, `Reference` (**all Semantic Resolver**); any size/layout fact |
| **Never Depends On** | `ISemanticResolver`, the Project Database, any L3 module, **AI** |

## Acceptance Criteria
- ✓ Parses C90/99/11/17 per the profile's `languagePolicy`
- ✓ **Contains no compiler name and no hard-coded extension list** (ADR-002)
- ✓ Resolves every extension construct through a profile hook (`Classify`/`Resolve`)
- ✓ Captures inline assembly **opaquely** — never interprets it
- ✓ Parses intrinsic calls as **normal calls** (tagged later)
- ✓ Produces neutral `Statement`/`Expression` summaries with valid spans (coverage/MC-DC anchors)
- ✓ Records profile facts as neutral `metadata` (values, not behavior)
- ✓ Recovers from syntax errors; degrades gracefully on unknown pragmas/attributes
- ✓ Does not overflow the stack on deeply-nested code
- ✓ **AST never escapes L2** (ADR-003)
- ✓ Deterministic (span-based stable ids) · Stateless · Thread safe

## Failure Scenarios
| Scenario | Expected behaviour | Diagnostics | Recovery |
|---|---|---|---|
| **Syntax error** | Report; recover at the next declaration/statement boundary; keep parsing | `CDI-PARSE-0001` | The rest of the file still yields symbols; TU `status=Error` |
| **Unknown extension keyword** | Ask the profile; if `Unknown`, treat as an ignorable qualifier (default) or hard-error (strict mode) | `CDI-PARSE-0003` | **Never guess semantics.** Fix by adding to `keywords.json` — **data, not code** |
| Unknown `#pragma` | **Ignore it** (standard C behavior) and warn | `CDI-PARSE-0004` | Add to `pragmas.json` if it matters |
| Unknown attribute | Ignore and warn | `CDI-PARSE-0005` | Add to `attributes.json` |
| Inline assembly | Capture as an **opaque span**; do not interpret | `CDI-PARSE-0006` (Info) | Downstream stubs/drivers treat it as a black box |
| Unsupported construct (per `unsupported_features.md`) | Report clearly; skip that construct | `CDI-PARSE-0002` | Documented MVP limitation — **not** silently mis-parsed |
| Deeply nested expressions/blocks | Bounded/iterative parse; no stack overflow | `CDI-PARSE-0007` if a limit is hit | ⚠️ This is the parser-side of AR-08's depth concern |
| Corrupted/garbage input | Bounded error cascade (error-limit) | `CDI-PARSE-0001` ×N, then stop | TU marked `Error`; other TUs unaffected |
| Same source, different profile | **Different extension handling, no code change** | — | This is the compiler-independence proof |

## Future Extension Points
- **New extension keyword / pragma / attribute / intrinsic** (any compiler): **KB data only.** No parser change. *(This is ADR-002's entire purpose.)*
- **New C standard (C23):** `languagePolicy` + grammar additions; extension mechanism unchanged.
- **C++ support:** additive AST `NodeKind`s (⚠️ **deferred AR-04** — closed discriminators make this a MAJOR bump; escalate before assuming).
- **Alternative parser backends** (libclang / Tree-sitter / custom): the AST is neutral and the contract is parser-agnostic — swapping the backend must not change any consumer (see IDM `VersioningStrategy.md`, Producer Conformance Kit).

## References
- **Architecture:** **`ParserArchitecture.md`** (hard constraint; §2 extension hook-point table; §1 pipeline), **`AST.md`** (neutral node kinds; AST is transient; same node kinds serve GCC/IAR/TI — only metadata values differ).
- **IDM entities:** `Statement`, `Expression`, `TranslationUnit`, `Diagnostic`. *(Produces **no** `Symbol`/`Type` — those are the Resolver's.)*
- **Compiler Profile elements:** `keywords.json`, `pragmas.json`, `attributes.json`, `intrinsic_functions.json` (recognition only), `parser_notes.md`, `unsupported_features.md`, `language_extensions.md`, `examples/`.
- **Engineering Decisions:** laws L1/L2 (no compiler name in core; profile-driven).
- **ADR:** **ADR-002**, **ADR-003**, ADR-001, ADR-012 (AR-04 deferred).
