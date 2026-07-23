---
name: project-m4-frontend
description: M4 TASKING Frontend (lexer/preprocessor/parser/AST) in candoit/native/Frontend; parser coverage of production-corpus is the primary metric
metadata: 
  node_type: memory
  type: project
  originSessionId: 8da3a320-3c2e-46f7-b0ea-62b4512fac00
---

**M4 = TASKING Frontend** for CAN Do It, in `candoit/native/Frontend/` (new static-lib module, wired via Directory.Build.props + NativeTests). Consumes the preprocessed token stream; **compiler-independent** — every TASKING spelling enters only through `CompilerProfile` (ADR-002). Primary success metric: **parser coverage of the production corpus** (standing regression, `CDI_CORPUS` overridable).

Components: `token.h` (C17 pp-tokens), `source_manager` (FileId/line-col), `lexer` (pp-tokens, splices, digraphs, header-names), `macro`+`preprocessor`+`pp_eval` (includes/guards, object+function macros with #/##, conditionals w/ full const-expr eval, predefined-macro seed), `ast.h` (arena Decl/Stmt/Expr/Type/Attr), `parser` (recursive-descent ISO C, scoped typedef table, error recovery with classified `ParseFailure`).

**Current coverage (both configs, /W4 /WX clean, 2645 tests): parser 154/154 TUs = 100.0% parse with ZERO failures, 106,975 external decls, 0 failures.** Lexer 440/440 files clean; preprocessor 154/154 TUs, 94.6% includes.

Root-cause discipline got there (don't assume parser bug): (1) missing `<stdint.h>` toolchain header broke fixed-width typedef cascades → added stub C-stdlib in `Frontend/test_support/ccstdlib/` (53%→97%); (2) real LEXER bug — a `;` before a `\`-newline folded the splice into its token text, breaking `is_punct(";")` → fixed via `Lexer::tok_end_` (97%→98%); (3) `__noreturn__` shorthand + `_Pragma` parser gaps fixed (→99.4%); (4) unknown types from a missing pre-include (`uint8`/`uint32` in uds_securityAlgo.c) → parser now treats an unknown identifier followed by a declarator as an IMPLICIT type in unambiguous declaration contexts (file scope, params, struct fields) via `declaration_specifiers(spec, decl_context=true)`; OFF at block scope to keep `a*b;` an expression (→100%). Report: `native/docs/M4-FrontendProgress.md`.

Next: semantic analysis (next milestone). Corpus is the standing 100% regression guard. See [[feedback_tasking_first_priority]].
