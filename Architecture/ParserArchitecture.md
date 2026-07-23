# Parser Architecture

> **Version:** 1.1
> **Modified because:** Accepted Findings **AR-17 — Compiler Layout Strategy** and **AR-08 — Graph Traversal Contract**
> **Reason:** (AR-17) v1.0 said the Semantic Resolver performs "layout using `Abi`" — but layout **rules** are compiler-specific algorithms, not scalar parameters. The Resolver now **delegates** layout to a profile-selected `ILayoutStrategy`, keeping it compiler independent. (AR-08) The Resolver walks the Type and Reference graphs, which are cyclic; it must use the shared traversal contract.
> **Backward Compatibility:** **Fully compatible.** No AST node, no interface signature seen by the Parser/Lexer changes. Only *where the layout algorithm lives* changes; a profile without `layoutRules` uses `StandardCLayout` and produces v1.0-identical offsets.
> **Migration Notes:** See [MigrationNotes.md](../MigrationNotes.md#ar-17--compiler-layout-strategy).

> **Hard constraint:** the parser knows **only** Tokens, AST, and the Compiler Profile.
> It contains **no** compiler name, no `if (tasking)`, no knowledge of `__near`/`__interrupt`/intrinsics.
> Every compiler-specific decision is answered by **data from the Compiler Profile**.

---

## 1. The frontend pipeline (L2)

```
preprocessed TU ─▶ Lexer ─▶ TokenStream ─▶ Parser ─▶ AST ─▶ Semantic Resolver ─▶ resolved model
                    ▲                        ▲                     ▲          │
                    │ keyword/ext table      │ classification      │ ABI      │ ComputeLayout()
                    └──────────────── ICompilerProfile (data) ─────┘          ▼
                                                                        ILayoutStrategy   (v1.1, AR-17)
                                                                        (selected by profile.LayoutRules,
                                                                         implemented in the compiler plugin)
```

Three cooperating components, each compiler-blind, each parameterized only by the Profile:
- **Preprocessor** — expands macros/includes/conditionals using `PredefinedMacros` + `IncludeSearch`.
- **Lexer** — tokenizes using the profile's `Keywords` (extension keyword table) + lexical policy.
- **Parser** — builds the AST; consults `Keywords/Attributes/Pragmas` classification + policy for any non-standard construct.
- **Semantic Resolver** — binds and types symbols using `Abi`, and **(v1.1)** obtains record layout by **calling the injected `ILayoutStrategy`**. It contains **no layout algorithm of its own**.

### (v1.1, AR-17) Layout: the three-way separation
| Layer | Role | Contains |
|---|---|---|
| **CompilerProfile** (`Abi` + `LayoutRules`) | **Data** — the compiler's declared facts and which strategy applies | sizes/alignment; bit-field allocation/straddling/order, packing semantics, tail padding, strategy parameters |
| **Compiler Layout Rules** (`ILayoutStrategy`) | **Strategy** — the *algorithm* that interprets those rules; ships in the **compiler plugin** (or built-in `StandardCLayout`) | layout algorithm only; no project data |
| **Semantic Resolver** | **Compiler-independent consumer** — resolves member types, then **delegates** | type interning, symbol binding; **no offsets, no `if (compiler == …)`** |

```
layout = ILayoutStrategy.ComputeLayout(recordShape, profile.Abi, profile.LayoutRules)
```
The Resolver stores the neutral result (`offsetBytes` / `offsetBits` / padding / size / alignment) on `Struct`/`Union`. Supporting a compiler with exotic layout (e.g. TASKING's halfword/word packing) means shipping a strategy **in that compiler's plugin** — the core never changes. Strategies must be **deterministic and total** (D1); an un-layoutable record raises a `Semantic` `Diagnostic` rather than a guessed offset.

### (v1.1, AR-08) Graph traversal
The Semantic Resolver walks the **Type graph** (self-referential structs, mutually-recursive types) and the **Reference graph** (alias chains). It **must** use the shared traversal service defined in [GraphTraversalContract.md](GraphTraversalContract.md) — visited set, explicit depth/node bounds, iterative (non-recursive) walk, deterministic successor order. `Typedef` alias chains are the one case where a detected cycle is escalated to a `Diagnostic` (an alias cycle is illegal C).

---

## 2. How compiler-specificity is kept OUT of the parser

The parser is a **standard C parser** plus a small set of **extension hook points** that delegate to the Profile:

| Situation the parser hits | It does NOT decide | It asks the Profile |
|---|---|---|
| Sees an unknown `__xyz` token before a declarator | whether it's TASKING's `__near` | `Keywords.Classify("__xyz") → {Kind: MemoryQualifier/TypeQualifier/FunctionQualifier/Keyword/Attribute/Unknown, Policy: Ignore/Preserve/Transform, PlacementMetadata?}` |
| Sees `__attribute__((...))` / `__name__` | which attributes exist | `Attributes.Resolve(name) → {LayoutAffecting?, SymbolBinding?, GccEquivalent?}` |
| Sees `#pragma foo` | what `foo` means | `Pragmas.Resolve("foo") → {Ignore? / Preserve? / Effect}` |
| Sees `__asm( … )` | how to read assembly | `Keywords.Classify("__asm") → InlineAsm`; parser captures template+operand lists **opaquely** |
| Needs `sizeof`/alignment | the numbers | deferred to Semantic Resolver via `Abi` |
| Needs a **struct/union layout** | offsets, padding, bit-field placement | **(v1.1)** deferred to the profile-selected `ILayoutStrategy` via `LayoutRules` — never computed in the parser or the Resolver |
| Sees an intrinsic call `__min(...)` | that it's special | it parses as a normal call; `Intrinsics.Lookup` (in Semantic/Generators) tags it later |

The parser's only "extension awareness" is the **generic categories** (qualifier / attribute / pragma / inline-asm / keyword) — which are **language-level concepts**, not compiler-level. The *mapping token→category* is 100% Profile data.

### Extension hook interface (L0)

```csharp
interface IExtensionResolver {                 // implemented by the Profile view; injected into the parser
    TokenClassification Classify(string lexeme, ParseContext ctx);
    AttributeSemantics ResolveAttribute(string name);
    PragmaSemantics ResolvePragma(string name, IReadOnlyList<Token> args);
    bool IsExtensionKeyword(string lexeme);
}

enum ExtensionKind { None, TypeQualifier, MemoryQualifier, FunctionQualifier,
                     StorageLike, TypeSpecifier, Attribute, PragmaLike, InlineAsm }
enum HandlingPolicy { KeepInAst, RecordMetadataThenDrop, TransformToStandard }
record TokenClassification(ExtensionKind Kind, HandlingPolicy Policy, string? Canonical, object? Metadata);
```

The parser calls `Classify` whenever it meets a token it can't place by standard C grammar. It then:
- **KeepInAst** → attach as an `ExtensionQualifierNode`/`AttributeNode` child.
- **RecordMetadataThenDrop** → store on the declaration's `metadata` bag, don't clutter the tree.
- **TransformToStandard** → rewrite to the canonical standard form (e.g. `__packed__ → packed attribute`) recorded as metadata.

This is the mechanism that lets `parser_notes.md`'s "must-understand / may-ignore / preserve / transform" policy be **pure data** the parser obeys.

---

## 3. Parser public API (L0)

```csharp
interface IParser {
    ParseResult Parse(TokenStream tokens, ParseOptions options, IExtensionResolver ext);
}

record ParseResult(Ast Ast, IReadOnlyList<Diagnostic> Diagnostics, ParseStats Stats);
```

- **Input:** a `TokenStream` (from the Lexer) + an `IExtensionResolver` (a thin view over `ICompilerProfile`).
- **Output:** an `Ast` + diagnostics. **No side effects, no I/O, no DB, no compiler binary.**
- **Purity:** deterministic and referentially transparent — same tokens + same profile ⇒ same AST.

### Dependency allow-list (enforced in CI)
The Parser assembly may reference **only**: `Contracts (L0)` and `ProfileProvider` types (for `IExtensionResolver`). Any reference to a Generator, DB, Build, Executor, Coverage, Report, AI, or a Compiler *plugin* fails the build (architecture test — Invariant D3).

---

## 4. Error handling & recovery
- **Error-tolerant parsing:** on a syntax error, the parser records a `Diagnostic` and performs panic-mode recovery to a synchronizing token so a single bad TU doesn't abort the whole import.
- **Unknown extension token:** if `Classify` returns `Unknown` and the profile has no rule, the parser emits a *warning-level* diagnostic and treats it as an ignorable qualifier (configurable to hard-error in strict mode). Gaps come from `ProfileCapabilities` (`missing_information.md`).
- Diagnostics are normalized `Diagnostic` records (severity, span, code, message) — later merged with toolchain diagnostics by the Report Engine.

---

## 5. Grammar strategy
- A single **ISO C grammar core** (C90–C17 selectable via `Language`), engineered as a hand-written recursive-descent or a generated parser — an implementation choice, out of scope here.
- **Dialect variance is not new grammar; it is classification.** GNU statement-expressions, MS `__declspec`, IAR `@`-placement, TI/GHS pragmas all map onto the *same* extension hook points with different Profile data. Only genuinely new *syntax* (rare) is handled by optional, Profile-gated grammar features flagged in `Language.GrammarFeatures` (e.g. `kanji-strings`, `imaginary-suffix`).
- C++ is a **separate front-end** reusing the same contracts (`AST.md §C++`), added later (roadmap).

---

## 6. Why this satisfies the requirement
- **Compiler-agnostic:** the parser binary is identical for TASKING, GCC, IAR — only the injected `IExtensionResolver` (data) differs.
- **Open/Closed:** a new compiler adds Profile data; the parser is untouched.
- **Testable:** parser unit tests feed synthetic tokens + a fake `IExtensionResolver`; no compiler needed.
- **Deterministic & AI-free:** no randomness, no network, no AI — ever.
