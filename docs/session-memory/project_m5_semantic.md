---
name: project-m5-semantic
description: M5 Semantic Analysis in candoit/native/Semantic; symbol/scope/type resolution over the AST; TU semantic coverage of production-corpus is the primary metric
metadata: 
  node_type: memory
  type: project
  originSessionId: 8da3a320-3c2e-46f7-b0ea-62b4512fac00
---

**M5 = Semantic Analysis** for CAN Do It, module `candoit/native/Semantic/` (depends on Core+Frontend+Profile). Turns the frozen [[project_m4_frontend]] AST into a resolved model. Primary metric: TUs with successful semantic analysis of the production corpus.

Components: `semantic_model.h` (Symbol = arena POD; Scope = heap-owned, two namespaces ordinary+tags; SemanticModel owns scopes + side-table ref/tag bindings so the frozen frontend needs no new Expr fields), `analyzer.{h,cpp}` (declaration binding, scope construction, typedef/tag/enum resolution, struct-member tables, reference binding for idents/calls/`a.b`, best-effort `type_of` for member resolution, integer const-eval for enum/array/bitfield).

**Directive-sanctioned frontend change:** parser's implicit-unknown type now marked `Type::implicit` + `Type::resolved` slot; semantics resolves or diagnoses it (NOT faked as resolved).

**Coverage (both configs, /W4 /WX clean, 2678 tests):** 154/154 TUs analyzed; 153/154 fully type-resolved; 427k symbols; **type-ref 100%, symbol/identifier 96.3%, struct-member 74.6%, function-call 75.9%.** Report: `native/docs/M5-SemanticProgress.md`.

Two bring-up bugs fixed: (1) Tag *definition* didn't set `Type::resolved` → member resolution 0%→74.6% (key tag lookup on tag_def); (2) function *prototype* parsed as Var must bind as Function → call resolution 8%→76%. Remaining unresolved are largely legitimate (function-pointer/member callees, macro-value names, best-effort type_of gaps), all reported not guessed.

Next (deferred per directive): deeper expression typing would raise member/call %; then program analysis (call graphs, unit-test generation). M5 is the correct foundation those depend on. See [[feedback_tasking_first_priority]].
