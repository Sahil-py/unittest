---
name: project_compiler_driven_frontend_v1
description: Compiler-Driven Frontend v1 COMPLETE and FROZEN (ADR-017). Compiler owns -E; parser consumes .i. M1-M6+M6.5+P1. 186/186 harnesses compile. Phase 2 = Execution next.
metadata: 
  node_type: memory
  type: project
  originSessionId: 8da3a320-3c2e-46f7-b0ea-62b4512fac00
---

**Compiler-Driven Frontend v1 — FROZEN** (commits d9963e7 M6.5 → 573d23c M10 → 6a2e500 P1 → 4f83d8d report). ADR-017 migration done: the real compiler owns preprocessing (`<compiler> -E` → `.i`), CanDoIt owns parse→semantic→analysis→strategy→generation→harness-build. Report: native/docs/MILESTONE-Compiler-Driven-Frontend-v1.md.

Seam: `ITranslationUnitProvider`, selected by env var **CDI_HOST_GCC** — present → CompilerPreprocessedProvider (primary, runs compiler -E); absent → RenderedProvider (in-house preprocessor, fallback). Nothing machine/toolchain hard-coded.

Milestones: M1 CompilerDriver, M2 PreprocessorInvoker, M3 LineMarker capture (byte offset; lexer sets span.start_line=0), M4 SourceMapper (.i offset→file/line), M5 TranslationUnitProvider, M6 CompilerPreprocessedProvider, M6.5 Declaration Attribution (Analysis attributes each decl to origin file, drops Toolchain — no name heuristics), P1 function-pointer declarator fix (parenthesised `(*p)(void)` now pointer-to-function, not function-returning-ptr; parser.cpp direct_declarator_suffix placeholder-rebind).

Also: M10 (native/TestModel) renders parameter locals via generation::format_decl (ParamSig.decl), never `type+" "+name` concat — see [[project_m10_testmodel]]. Renderer is a FAITHFUL AST printer; it must never "correct" the model (that masked P1).

Validation on FreeRTOS/MinGW corpus (9 TUs, MinGW GCC 16.1.0 at WinGet WinLibs path): **186/186 harnesses compile clean**, native suite **3184/0**.

FREEZE: CompilerDriver, PreprocessorInvoker, LineMarker, SourceMapper, TranslationUnitProvider, CompilerPreprocessedProvider, Declaration Attribution, parser declarator/type construction are FROZEN. Parser changes require a MEASURED correctness defect from a real corpus; no proactive language features.

Known limits (measured, none block execution): K&R param types lost, _Alignas/array-bracket-quals dropped, VLA-as-array, implicit-typedef recovery (never fires on -E path), opaque attrs, anon-tag printer fallback → cdi_anon. None exercised by corpus.

Next: **Phase 2 = Execution** (run the 186 harnesses on host backend, capture actuals) → Oracle → Coverage → Expansion → Selection → Certification. Backend bring-up branches off Execution. Builds on [[project_m17_execution]]. Supersedes the TASKING-first framing for now: GCC is the active validation target ([[feedback_tasking_first_priority]] still holds for the product, but TASKING is parked/unavailable).
