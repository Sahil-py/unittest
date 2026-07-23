# M4 TASKING Frontend — Progress Report

Primary metric: **parser coverage of the SAS_ECU production corpus** (154 translation units,
286 headers, ~61.6 kLOC). The frontend consumes the preprocessed token stream; it is
compiler-independent — every TASKING spelling enters only through `CompilerProfile`.

## Progress table (current)

| Stage | Metric | Result |
|---|---|---|
| Lexer | source files lexed clean to EOF | 440 / 440 (100%) |
| Preprocessor | TUs reaching EOF, no fatal | 154 / 154 (100%) |
| | include resolution | 94.6% (only C-stdlib toolchain headers unresolved) |
| **Parser** | **TUs discovered** | **154** |
| | **TUs successfully preprocessed** | **154** |
| | **TUs parsed with ZERO failures** | **154 / 154 (100.0%)** |
| | external declarations produced | 106,975 |
| | total parse failures | **0** |

### Failure classification (the required taxonomy)
All zero. The corpus parses completely.
| Class | Count |
|---|---|
| unsupported-grammar | 0 |
| unsupported-extension | 0 |
| unsupported-attribute | 0 |
| parser-bug | 0 |
| preprocessor-issue | 0 |

## Root-cause discipline (not every failure is a parser problem)

The first parser run scored 53.2% with 1,408 failures. Investigating the top offenders — as
mandated — showed **most were not parser defects**:

1. **`CPU_INT08S`, `uint8`, `CPU_ADDR` … (hundreds of failures) → preprocessor input gap.**
   `typedef int8_t CPU_INT08S;` depends on `<stdint.h>`, a TASKING-toolchain header absent
   from the corpus. With `int8_t` unknown, every fixed-width typedef cascaded into a failure.
   Fix: minimal stub C-stdlib headers (`Frontend/test_support/ccstdlib/`) supplying the base
   typedefs, mirroring the toolchain `-I` the production build assumes. **53.2% → 96.8%.**

2. **`;\` (256 failures) → a real LEXER defect the parser exposed.** A `;` immediately
   followed by a `\`-newline line-continuation had the splice bytes folded into its token
   text (`";\\\n"`), so `is_punct(";")` no longer matched. Fixed by tracking the token's
   logical end separately from the cursor's splice-skip (`Lexer::tok_end_`). This is the one
   case the directive anticipated: fix the preprocessor/lexer only when the parser proves a
   defect. **96.8% → 98.1%.**

3. **`__noreturn__` / `_Pragma(...)` → parser gaps (fixed).** Bare `__name__` attribute
   shorthand and the C99 `_Pragma` operator are now consumed (shorthand via the profile's
   `find_attribute`, keeping the parser compiler-independent). **98.1% → 99.4%.**

4. **`SeedKey`/`)` (the last case) → unknown type from a missing pre-include, fixed by
   robustness.** `uds_securityAlgo.c:23` is `void Pw_Algo39(uint8 SeedKey[], const uint32
   Para[])`, but that TU includes only `SHA256.h` + `uds_securityAlgo.h` — neither defines
   `uint8`/`uint32` (the real build supplies them via a forced pre-include). Rather than
   special-case the file, the parser now handles **unknown type names in unambiguous
   declaration contexts** (file scope, parameters, struct fields): an unknown identifier
   followed by a declarator is taken as an implicit type and registered for the rest of the
   unit. The heuristic is deliberately OFF at block scope, where `a * b;` is ambiguous
   (pinned by `test_parse_block_scope_not_misread`). **99.4% → 100%.**

## What was built (Phases 3 + 4)

- **AST** (`frontend/ast.h`): compiler-independent arena nodes — Decl/Stmt/Expr/Type/Attr.
  TASKING `__near`/`__packed__`/`__interrupt(3)` become generic `Attr`s; no special nodes.
- **Parser** (`frontend/parser.{h,cpp}`): recursive-descent ISO C over the preprocessed
  stream — declaration-specifiers, declarators (pointer/array/function, grouped), struct/
  union/enum, typedef tracking (scoped symbol table for the identifier-vs-typedef-name
  ambiguity), full statement and expression grammar (precedence climbing, casts, sizeof,
  ternary, compound literals, designated initializers), and function definitions. It reopens
  no files and expands no macros. Extensions are recognised solely by asking the profile.
- **Error recovery**: a syntax error records a classified `ParseFailure` and resynchronises
  at the next declaration boundary, so coverage is a monotonically-improvable metric.

## Compiler-independence check
The parser hard-codes only ISO C keywords. `__near`, `__sat`, `__packed__`, `__interrupt`,
`__attribute__`, extension types, and the `__x__` attribute shorthand are all resolved
through `CompilerProfile`. Removing the profile leaves a working ISO C parser.

## Next
The corpus parses at 100%. The frontend is ready for semantic analysis (the next milestone).
The SAS_ECU corpus remains the standing regression suite (`CDI_SAS_ECU` overridable), now
guarding against any regression below 100%.
