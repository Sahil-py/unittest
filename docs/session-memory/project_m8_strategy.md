---
name: project-m8-strategy
description: M8 Test Strategy Engine in candoit/native/Strategy - produces a Test Plan (how to test) per CUT; NOT test code
metadata: 
  node_type: memory
  type: project
  originSessionId: 8da3a320-3c2e-46f7-b0ea-62b4512fac00
---

**M8 = Test Strategy Engine** for CAN Do It, module `candoit/native/Strategy/` (depends on Core+Frontend+Semantic+[[project_m6_analysis]]). Output = a **Test Plan** per function (HOW to test + WHY), NOT generated C. Teaches the engine to DESIGN tests before generating them.

Components: `test_plan.h` (TestCategory{Boundary,EquivalenceClass,NullHandling,Range,ErrorPath,Branch,Loop,Switch,Dependency,GlobalState,FunctionPointer,EnumCase,BooleanValue}; OracleClass{AutomaticallyVerifiable,StubDriven,UserAssertionRequired,Unknown}; ParamRole; TestRequirement{category,description,rationale,inputs,stubs,assertion}; TestPlan{params,global in/out,externals,branches/loops/switches,oracle+reason,requirements}), `strategy_engine.{h,cpp}` (walks CUT AST+CFG+call-graph: boundary extraction from relational/equality-vs-const → {k-1,k,k+1}; switch case gather; null from ptr==0/if(ptr); enum→per-enumerator; _Bool→true/false; loops→{0,1,N}; error-path heuristic negative/ERR-named return; dependency+global-state reqs; oracle classify w/ WHY).

Semantic tweak driven by M8: enum constants now also recorded on the enum tag's member scope (so strategy can enumerate enumerators).

**Coverage (both configs /W4 /WX clean, 2769 tests): 8042 functions → 8042 plans (100%); 28,737 requirements; 5668 branches; 6235 boundary opportunities; 193 switches; 2693 loops; 1829 enum-cases; 4784 null-checks; oracle auto 2538 / stub 2452 / user 3052 / unknown 0; 119 unsupported (param role unknown).** Report: `native/docs/M8-TestStrategyProgress.md`.

Scope held: no test-case enumeration, no C generated. Next milestone: turn selected requirements into executable tests by injecting inputs/config into M7.5 harness `CDI_CONFIG_SECTION`/`CDI_ASSERT_SECTION`. See [[project_m7_generation]], [[feedback_tasking_first_priority]].
