---
name: project-m11-oracle
description: "M11 Oracle & Verification Engine in candoit/native/TestModel - golden/user/spec oracles, verification, regression, history; Regression≠Correctness"
metadata: 
  node_type: memory
  type: project
  originSessionId: 8da3a320-3c2e-46f7-b0ea-62b4512fac00
---

**M11 = Oracle & Verification Engine**, EXTENDS `candoit/native/TestModel/` (no new module). Gives tests expected results + checks actual. Backend-independent via M10b IExecutionBackend. Part of frozen-arch V1.0 line ([[project_roadmap_v1]], [[project_m10_testmodel]]).

Components: `oracle_engine.{h,cpp}` (OracleEngine{record_golden, set_user_return, verify}; VerificationReport{total,passed,failed,regressions,per-test}). Renderer extended: harness prints machine-readable actuals (`CDI_TEST ret=`, `CDI_REC <t> stub <n>=<count>`, `CDI_REC <t> global <n>=<val>`) AND asserts expected values when populated. Model: CutInfo.output_globals (globals CUT writes) added; ExecutionRecord history serialized.

- **record_golden**: run → parse actuals → populate OracleSpec.expected_return/expected_globals + StubConfig.expected_call_count; kind=Golden (REGRESSION oracle).
- **verify**: render w/ expected asserted → run → compare → append ExecutionRecord to TestCase.history, set last_result, flag regressions (failing test that had a baseline).
- **set_user_return**: kind=User/Specification (CORRECTNESS oracle).

**Regression Oracle ≠ Correctness Oracle** enforced via OracleSpec::Kind (Golden vs User/Specification); golden catches CHANGES not spec violations (assumes code correct when recorded). Central honesty point.

**PROVEN (host backend): golden record→replay 13/13 pass 0 regressions; regress CUT (return 0→7) → 10 failed 10 regressions; wrong user expected → fails; history persists.** Both configs /W4 /WX clean, 2866 tests. Report: `native/docs/M11-OracleVerificationProgress.md`.

Limits: expected captured for scalar return + stub counts + scalar global post-state (aggregate/deep state out of scope). Host backend now; same engine drives any IExecutionBackend. Next: M12 ctc (parallel) + M13 source coverage instrumentation (attach coverage to TestCase → feeds M14 coverage-driven gen).
