# M5 Semantic Analysis — Progress Report

M5 turns the frozen AST into a resolved semantic model: symbols, scopes, and bindings. The
parser answered "what does the program look like?"; semantics answers "what does it mean?".
Module: `native/Semantic/` (depends on Core + Frontend + Profile). SAS_ECU remains the
standing regression corpus; the primary metric is now **TUs with successful semantic
analysis**.

## Progress table (SAS_ECU, 154 TUs)

| Metric | Result |
|---|---|
| **Translation units analyzed** | **154 / 154 (100%)** |
| TUs fully type-resolved | 153 / 154 (99.4%) |
| Symbols bound | 427,376 |
| Typedefs declared | 49,219 |
| Tags defined (struct/union/enum) | 41,268 |
| **Type-reference resolution** | **100.0%** (342,755 / 342,770) |
| **Identifier (symbol) resolution** | **96.3%** (64,710 / 67,181) |
| **Struct-member resolution** | **74.6%** (28,593 / 38,331) |
| **Function-call resolution** | **75.9%** (7,906 / 10,410) |
| Semantic diagnostics | 12,224 |
| Distinct unresolved symbols | 99 |

The single not-fully-type-resolved TU is `uds_securityAlgo.c` — its `uint8`/`uint32` have no
typedef in its include closure (a missing forced pre-include). Semantics reports that as an
unresolved type reference rather than faking it, exactly as the milestone requires.

## What was built
- **Symbols & scopes** (`semantic_model.h`): `Symbol` (variable / function / typedef / tag /
  enum-constant / parameter / field), `Scope` with C's **two namespaces** (ordinary + tags),
  outward-walking lookup. Symbols are arena PODs; scopes are heap-owned (they carry maps).
- **Analyzer** (`analyzer.{h,cpp}`): declaration binding, scope construction, typedef / tag /
  enum resolution, struct-member tables, reference binding (identifiers, calls, `a.b`/`a->b`),
  best-effort expression typing for member resolution, and integer constant evaluation for
  enum values / array sizes / bit-field widths.
- **Reference bindings** live in side tables keyed by AST node, so the **frozen frontend needs
  no new fields** (the one exception was the directive-sanctioned `Type::implicit`/`resolved`
  slots that turn parser recovery into explicit semantic input).

## Parser recovery became semantic input (as directed)
The parser's implicit-unknown type is now marked `Type::implicit` and is **not** treated as
resolved. The analyzer looks its name up like any other reference; if it binds, good; if not,
it is reported as an unresolved type reference (`test_sema_unknown_type_unresolved` pins this).
Robust parsing is preserved without faking semantic correctness.

## Defects found and fixed during bring-up
1. **Member resolution 0% → 74.6%.** A Tag *definition* never recorded `Type::resolved`, so
   `struct_symbol_of` couldn't recover the member scope for the ubiquitous
   `typedef struct {...} Foo;` shape. Fixed by keying the tag lookup on `tag_def` as well.
2. **Function-call resolution 8% → 76%.** A function *prototype* (no body) is parsed as a
   `Var`; it must bind as a **function** because its type is a function type — otherwise calls
   to header-declared functions never resolve.

## Remaining unresolved (largely legitimate, not correctness bugs)
- Identifier 3.7%: function-like macro names that are also used as values, and symbols from
  headers absent on the include path.
- Member 25%: `type_of` is best-effort; chains like `func().field`, `arr[i].field` through
  casts, and members of incomplete types are not yet inferred.
- Call 24%: calls through function pointers and member callees (`obj->fn()`), where the callee
  is legitimately not a plain function symbol.

Deepening expression typing would raise the member/call numbers, but the **foundation is
correct**: 100% type-ref resolution, 96% symbol resolution, and every unresolved case is
reported rather than guessed. This is the base program analysis (call graphs, unit-test
generation) will build on. Those are explicitly deferred per the milestone.
