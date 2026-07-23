---
name: project-m15-selection
description: M15 Verification-Aware Test Selection & Minimization in candoit/native/Selection - reduce suite preserving verification value (coverage/req/oracle/regression/boundary)
metadata: 
  node_type: memory
  type: project
  originSessionId: 8da3a320-3c2e-46f7-b0ea-62b4512fac00
---

**M15 = Verification-Aware Test Selection & Minimization**, module `candoit/native/Selection/` (orchestrator over Strategy+TestModel+Coverage+backend; no new layer, mirrors [[project_m14_expansion]]). Reduces a suite while PRESERVING verification value, not merely test count. Frozen-arch V1.0 line ([[project_roadmap_v1]]).

**Core idea: SCORE ranks, INVARIANTS gate.** VerificationScore = 6 weighted dims (requirement_importance +.30, coverage_contribution +.25, oracle_strength +.20, regression_value +.15, execution_cost −.05, duplicate_value −.30), reported per test — only picks WHICH test fills a need. Preservation invariants decide WHAT must stay: never drop boundary/null-handling/error-path on branch-overlap; never reduce stmt/decision/branch/condition coverage; every requirement keeps ≥1 linked test; every oracle class/kind representative kept; every distinct regression baseline (golden/user expected) kept unless exact behavioural duplicate retained.

Components: `selection_engine.{h,cpp}`. `SelectionEngine(sema,prog,profile,backend)`. `minimize(TestProject&, CoveragePlan, compat, runtime, Options{protect_boundary,preserve_oracle_diversity,preserve_regression})` → measures per-test coverage (parse_coverage per_test), scores, selects (Phase A forced robustness+baselines → B requirement coverage → C oracle diversity → D greedy set-cover), rewrites project.cases to retained set, RE-RUNS to verify preservation. Also `minimize_for(cut,src,sm,file)` builds full strategy suite+instruments then minimizes. `SelectionResult{original/final_size, coverage_before/after, requirements_before/after, oracle_kinds_before/after, regression_baselines_before/after, 4 *_preserved flags, removed[RemovedTest{name,reason,score}], retained[RetainedTest{name,why_kept,score}], stop_reason}`. behaviour_signature = cut+sorted inputs+expected → exact-duplicate detection; oracle_signature = class/kind.

**PROVEN host: classify suite 11→8 (−3), stmt/branch 100%→100%, reqs 4→4, oracle preserved, boundaries retained; golden baselines 7→7 regression_preserved; non-redundant 3→3 removed 0.** Both configs /W4 /WX clean, 2975 tests. Doc: `native/docs/M15-TestSelectionMinimization.md`.

Gotcha found: classify's strategy suite contains an exact-duplicate test (two requirements → same input+expected), so even all-golden suites legitimately drop the duplicate while preserving the distinct baseline set — not a bug. Next per roadmap: M16 Certification & Reporting (+Requirements Import). M12 native TASKING stays license-gated/deferred (no bypass).
