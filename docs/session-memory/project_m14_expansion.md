---
name: project-m14-expansion
description: "M14 Intelligent Test Expansion in candoit/native/Expansion - iterative coverage-driven gap-closing with justification, dedup, stop reasons"
metadata: 
  node_type: memory
  type: project
  originSessionId: 8da3a320-3c2e-46f7-b0ea-62b4512fac00
---

**M14 = Intelligent Test Expansion**, module `candoit/native/Expansion/` (orchestrator over Strategy+TestModel+Coverage+backend; no new layer). Iterative Generate→Execute→Measure→Repeat that adds ONLY tests increasing measurable coverage value, justifies each, never regenerates equivalents. Frozen-arch V1.0 line ([[project_roadmap_v1]]).

Components: `expansion_engine.{h,cpp}` (ExpansionEngine.expand(cut, cut_source, sm, file, target_pct, max_iter, seed_minimal) → ExpansionResult{initial/final CoverageSummary, added_tests, duplicates_avoided, iterations, stop_reason, added[AddedTest{name,requirement,gap_closed,why_insufficient}], remaining[UncoveredItem{element,reason,line}]}). Loop: build initial (strategy→builder) → instrument (M13, DecisionPoint.condition text added) → render+run+measure → for each uncovered decision outcome parse condition 'param OP const' → derive flip value (>k true=k+1 false=k; etc.; operands either order) → dedup by (param=value) signature → add justified TestCase → repeat until target or no new tests. Non-param/complex condition → remaining "requires symbolic reasoning". TestCase.justification field added + serialized.

**PROVEN host: weak suite classify(speed) → initial decision 0% → final 100%, +4 tests, 2 iters, stop='coverage target reached'; already-covered→0 added; unique input sigs (no dup); non-param decision (y>1000000) → recorded symbolic.** Both configs /W4 /WX clean, 2936 tests. Output doc: `native/docs/M14-IntelligentTestExpansion.md`.

Stop reasons: coverage target reached / no further parameter-driven opportunities / remaining gaps require symbolic reasoning or unreachable / iteration limit / harness did not run. Coverage is A driver not THE only driver (augments requirement-based M8/M9). Limits: drives decision outcomes w/ param-vs-const only; computed-local/multi-var/pointer gaps classified symbolic not force-gen; MC/DC-directed + switch-selector driving = next increments. Next per roadmap: M15 test selection/minimization.
