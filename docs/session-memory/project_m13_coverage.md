---
name: project-m13-coverage
description: M13 Source-level coverage instrumentation in candoit/native/Coverage - statement/branch/decision/condition; plain-C probes survive ctc
metadata: 
  node_type: memory
  type: project
  originSessionId: 8da3a320-3c2e-46f7-b0ea-62b4512fac00
---

**M13 = Source-Level Coverage Instrumentation**, module `candoit/native/Coverage/` (depends on Core+Frontend). Compiler-INDEPENDENT source-to-source rewriting: inserts plain-C probes so instrumented CUT compiles with ANY compiler incl. TASKING ctc. Part of frozen-arch V1.0 line ([[project_roadmap_v1]]).

Components: `coverage_model.h` (CoveragePoint{id,kind,line}; CoveragePlan{points,decisions,conditions,alloc}; CoverageSummary{statement/branch/decision/condition %}), `instrumentor.{h,cpp}` (Instrumentor.instrument(cut_source, AST body, sm, file, plan) → instrumented source via edits; statement probe before each block-item; decision wrap `cdi_dec(T,F,(cond))` via paren-match from if/while/for/do keyword; condition wrap `cdi_cond(T,F,(atom))` splitting compound `&&`/`||`; case probes; apply edits by offset), `coverage_report.{h,cpp}` (generate_coverage_runtime() = plain-C bit array + cdi_cov_mark/dec/cond/reset/report; parse_coverage(stdout `CDI_COV <test> <id>`); summarize(plan,fired)).

Integration in TestModel: TestProject.coverage_enabled → renderer emits cdi_cov_reset() per test + cdi_cov_report(name); coverage runtime appended to runtime header; per-test fired ids → TestCase.coverage.covered_blocks (serialized, persists).

**PROVEN host: instrumented CUT compiles+runs, doesn't change outcomes; boundary-tested CUT → statement 100% (3/3), decision 100% (2/2), branch 100%; compound conditions get per-condition points; coverage monotonic; attaches+persists.** Both configs /W4 /WX clean, 2913 tests. Report: `native/docs/M13-CoverageInstrumentationProgress.md`.

Honest limits: CONDITION coverage (each cond T+F), NOT full MC/DC independence (needs per-evaluation condition-vector logging + independence analysis = next increment). Statement probes on block-items only (single-stmt if-bodies covered via decision outcome, not stmt-probed). ctc survival by construction (plain C) + confirmed by parallel M12. Next: M14 coverage-driven generation (find uncovered decisions/statements → targeted tests; augments requirement-based M8/M9).
