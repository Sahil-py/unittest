# Contract: ILexer

| | |
|---|---|
| **Architecture module** | Lexer (**unchanged**) |
| **Layer** | L2 |
| **Binds to** | Architecture v1.1 `ParserArchitecture.md §1–2`; KB `keywords.json`, `parser_notes.md` |
| **Key ADRs** | **ADR-002** (parser knows only Tokens, AST, Profile), ADR-001 |

---

## 1. Purpose
Convert preprocessed source into a **`TokenStream`**. The lexer is **compiler-blind**: it knows standard C lexical rules plus a **profile-supplied extension keyword table**. It never knows that `__near` is TASKING or that `__saddr` is IAR — it asks the profile what a `__`-token *is*.

## 2. Responsibilities
- Tokenize per the C standard: identifiers, keywords, literals (int/float/char/string), operators, punctuators, comments.
- **Classify extension tokens via `CompilerProfile.keywords`** — `Keywords.Classify(lexeme)` returns `{Kind, Policy, PlacementMetadata?}`. The lexer applies the **classification**; it never hard-codes the lexeme.
- Apply the profile's **lexical policy**: C standard level (C90/99/11/17), `//`-comment acceptance, character encoding (incl. multi-byte such as Shift-JIS where the profile enables it), `char` signedness is *not* a lexical concern but the **suffix/literal rules** are.
- Attach a precise **`SourceSpan`** to every token (line, col, byte offsets) — everything downstream (coverage, diagnostics, reports) depends on this.
- Preserve tokens that later stages must see (attributes, pragmas, inline-asm bodies) as **opaque** where the profile says `Preserve`.

## 3. Non-Responsibilities
- **Does not preprocess** (`ISourceResolver`) — it consumes already-preprocessed text.
- **Does not build an AST or parse grammar** (`IParser`).
- **Does not decide what an extension keyword *means*** semantically — it classifies per profile; meaning is applied by `IParser`/`ISemanticResolver`.
- **Does not resolve types or sizes.**
- **Contains no compiler name and no hard-coded extension keyword list.**

## 4. Consumes
| Entity / input | Notes |
|---|---|
| Preprocessed source | From `ISourceResolver` (in-memory; not an IDM entity) |
| `TranslationUnit` | For `SourceSpan` anchoring (`fileRef`) |
| `CompilerProfile` | **`keywords`** (extension table + classification + policy), `languagePolicy` (C standard, comment/encoding rules) |

## 5. Produces
| Entity / output | Notes |
|---|---|
| `TokenStream` | **Transient** (L2-internal, like the AST — must not escape L2 or reach the DB) |
| `Diagnostic` | Category `Parse` (lexical errors) |

> The lexer produces **no persisted IDM entity** except `Diagnostic`. This is intentional: tokens are an implementation detail of the frontend (ADR-003).

## 6. Public Operations

### `Tokenize`
- **Purpose:** Produce the token stream for a preprocessed TU.
- **Inputs:** `TokenizeRequest { tuRef, preprocessedSource, profileRef, cancellation }`
- **Outputs:** `TokenizeResult { tokens: TokenStream, diagnostics[], outcome }`
- **Errors:** `UnterminatedLiteral` (Error), `UnterminatedComment` (Error), `InvalidCharacter` (Error), `InvalidNumericLiteral` (Error), `EncodingError` (Error)
- **Preconditions:** Source is preprocessed; `profileRef` validated.
- **Postconditions:** Every token carries a valid `SourceSpan`; every `__`-token carries its profile **classification**; the stream is **fully ordered and reproducible** (D1). On error, tokenization recovers to the next safe boundary and continues (so one bad literal does not lose the whole file).

### `ClassifyExtensionToken`
- **Purpose:** Ask the profile what an extension token is (exposed for `IParser`).
- **Inputs:** `{ lexeme, profileRef }`
- **Outputs:** `Classification { kind: MemoryQualifier|TypeQualifier|FunctionQualifier|Keyword|Attribute|InlineAsm|Intrinsic|Unknown, policy: Ignore|Preserve|Transform, placementMetadata? }`
- **Errors:** none (an unknown token returns `Unknown`).
- **Postconditions:** **Pure**, deterministic, and **100 % profile-data-driven**. `Unknown` is a valid answer and must be handled gracefully (see Failure Scenarios).

## 7. Dependencies
- `ICompilerProfileManager` (`keywords`, `languagePolicy`)
- `IDiagnosticService`

## 8. Forbidden Dependencies
`IProjectScanner` · `IParser` *(the parser depends on the lexer, not vice-versa)* · `ISemanticResolver` · `IProjectKnowledgeModel` · `IInterfaceAnalyzer` · Generators · `ITestRunner` · `ICoverageProvider` · `IReportGenerator` · `ICompilerAdapter` · **`IAIProvider`**.
**Hard rule:** no compiler name, no hard-coded extension-keyword list, no `if (tasking)` (ADR-002; architecture test).

## 9. Thread Safety Requirements
- **Stateless and re-entrant.** One instance must safely tokenize many TUs in parallel.
- The profile's keyword table is **immutable and shared** (safe to read concurrently, no copy needed).
- No shared mutable state between `Tokenize` calls.

## 10. Determinism Requirements
- Same source bytes + same profile ⇒ **identical token stream and identical spans** (D1).
- Token spans must be stable and byte-exact (coverage and diagnostics anchor to them — an off-by-one here corrupts coverage highlighting).
- No locale-dependent behavior (e.g. `isalpha`, number parsing, case folding must be **invariant**, not locale-sensitive — a classic cross-platform determinism bug).
- Encoding handling (UTF-8/Latin-1/Shift-JIS) must be explicit and profile-driven, never platform-default.

## 11. Diagnostics Produced
| Code | Severity | Category | When |
|---|---|---|---|
| `CDI-LEX-0001` | Error | Parse | Unterminated string/char literal |
| `CDI-LEX-0002` | Error | Parse | Unterminated comment |
| `CDI-LEX-0003` | Error | Parse | Invalid character in source |
| `CDI-LEX-0004` | Error | Parse | Malformed numeric literal (incl. an unknown suffix) |
| `CDI-LEX-0005` | Error | Parse | Encoding/decoding error |
| `CDI-LEX-0006` | Warning | Parse | **Unknown `__` extension token** — no profile rule (treated per `Unknown` policy) |

## 12. Performance Expectations
- Lexing is on the hot path for every TU: target **> 10 MB/s** of preprocessed source per core.
- **Zero-allocation / span-based** tokenization where the language allows; avoid materializing a string per token.
- Keyword classification: **O(1)** lookup against the profile's immutable table.
- Memory proportional to the token window, not the whole file, where feasible.

## 13. Definition of Done
- Acceptance Criteria pass.
- **Architecture test:** zero compiler names; zero hard-coded extension keywords — swapping the profile changes the classification with **no code change**.
- **Fixture:** the same source lexed under two different profiles yields different classifications for the same `__`-token, proving profile-driven behavior.
- **Determinism test:** identical token streams across OSes and locales (explicitly test a Turkish locale for the classic case-folding bug).
- Recovery test: an unterminated literal does not abort the file.

---

## Data Ownership Statement
| | |
|---|---|
| **Consumes** | Preprocessed source (transient), `CompilerProfile` (`keywords`, `languagePolicy`), `TranslationUnit` (for span anchoring) |
| **Produces** | `TokenStream` (**transient — never persisted**), `Diagnostic` (category `Parse`) |
| **Never Modifies** | Source text; `CompilerProfile`; any IDM entity |
| **Never Owns** | Any persisted IDM entity (except the `Diagnostic`s it raises); the AST |
| **Never Depends On** | `IParser`, `ISemanticResolver`, the Project Database, any L3 module, **AI** |

## Acceptance Criteria
- ✓ Tokenizes standard C correctly (identifiers, literals, operators, comments)
- ✓ Classifies **every** extension token via `CompilerProfile.keywords` — **no hard-coded list**
- ✓ **Contains no compiler name** (ADR-002; architecture test)
- ✓ Attaches a byte-exact `SourceSpan` to every token
- ✓ Handles profile-driven encodings (incl. multi-byte, where enabled)
- ✓ Recovers from lexical errors (one bad literal ≠ lost file)
- ✓ Treats an unknown `__`-token gracefully (warn + configurable policy)
- ✓ **Locale-invariant** (no `isalpha`/case-folding locale bugs)
- ✓ Deterministic · Stateless · Thread safe · Fast (>10 MB/s/core)
- ✓ `TokenStream` never escapes L2

## Failure Scenarios
| Scenario | Expected behaviour | Diagnostics | Recovery |
|---|---|---|---|
| Unterminated string/comment | Report; **recover** at the next safe boundary; continue | `CDI-LEX-0001/0002` | Rest of the file still lexes; TU marked `Error` |
| **Corrupted source file** / bad bytes | Report encoding error; abort that TU only | `CDI-LEX-0005` | Other TUs unaffected |
| **Unknown extension keyword** (profile has no rule) | Treat per `Unknown` policy: default = ignorable qualifier + warn; strict mode = hard error | `CDI-LEX-0006` | **Do not guess semantics.** Add the keyword to the KB (`keywords.json`) — a **data** fix, no code change |
| Malformed numeric literal / unknown suffix | Report; emit an error token; continue | `CDI-LEX-0004` | Recovery continues |
| Multi-byte (e.g. Shift-JIS) text where the profile enables it | Lex correctly per the profile's encoding policy | — | — |
| Locale differs across machines | **Identical tokens** (invariant behavior) | — | Determinism preserved (D1) |
| Very large generated file | Stream; bounded memory | — | No OOM |

## Future Extension Points
- **New extension keyword** (any compiler): add to `keywords.json`. **Data only — no lexer change.** This is the whole point of ADR-002.
- **New C standard / dialect** (C23): extend `languagePolicy`; lexical rules stay data-driven.
- **C++ lexing:** additive token kinds; the profile-classification mechanism is unchanged.
- **New encodings:** profile-declared; the lexer's encoding port is pluggable.

## References
- **Architecture:** `ParserArchitecture.md §1` (Lexer tokenizes using the profile's `Keywords` + lexical policy), **§2** (extension hook points table — *"Sees an unknown `__xyz` token … asks `Keywords.Classify`"*).
- **IDM entities:** `TranslationUnit` (span anchoring), `Diagnostic`, `SourceSpan`. *(No persisted entity is owned.)*
- **Compiler Profile elements:** **`keywords.json`** (extension keyword table, classification, policy, AST-inclusion), `compiler_profile.json` (`languagePolicy`, C standard), `parser_notes.md` (tokenization notes), `language_extensions.md`.
- **Engineering Decisions:** L1/L2 laws (no compiler name in core; profile-driven classification).
- **ADR:** **ADR-002**, ADR-001, ADR-003 (tokens/AST are transient).
