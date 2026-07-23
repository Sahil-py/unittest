---
name: project-m9-testgen
description: M9 Executable Test Generation in candoit/native/TestGen - Test Plans to compilable+runnable multi-test harness with traceability
metadata: 
  node_type: memory
  type: project
  originSessionId: 8da3a320-3c2e-46f7-b0ea-62b4512fac00
---

**M9 = Executable Test Generation** for CAN Do It, module `candoit/native/TestGen/` (depends on Strategy+[[project_m7_generation]]+Analysis+Semantic+Frontend). Turns [[project_m8_strategy]] Test Plans into an executable multi-test harness using the M7.5 runtime. One test → one/more requirements (traceability).

Components: `test_generator.{h,cpp}` (GeneratedTest{id,name,category,oracle,requirement,target,value,stubs,globals,body}; TestSuite{tests,source,requirements_covered}; TestGenerator.generate(cut,plan,cut_source,stats) → per-value tests for drivable requirements + one nominal test for the rest; emits multi-test harness = compat+runtime(+cdi_reset)+CUT+stubs+valid_buf+cdi_test_N fns+main runner; each test: cdi_reset→zero globals→decl params {0}→override target→__try/__except-guarded invoke→record ret→cdi_assert(executed); traceability manifest comment). Runtime got `cdi_reset()`. M8 got `TestRequirement.target/values` (sanctioned, required by M9). Test fn names sanitized ('-' in category names like "equivalence-class" → '_').

**VERIFIED host run: 13-test suite for classify(speed,mode) compiled+ran, CDI_TESTS total=13 passed=13.** Manifest traces test→category→target→value→source condition (test7 boundary speed=99 <= 'speed>100').

**Coverage (both configs /W4 /WX clean, 2803 tests): corpus 8042 CUTs → 8042 suites, 16,606 executable tests, 100% traceability, 119 unsupported.** Report: `native/docs/M9-ExecutableTestGenProgress.md`.

Scope held (correctness>optimization): no minimization; assertions = execution/crash-guard + recorded behavior (NOT golden/spec — oracle class carried per test for later); value-driven tests need a PARAMETER target (boundary on `obj->field` covered by nominal exec only, so param-driven boundary/switch counts < M8 opportunity counts — honest TU-local limit). Next: golden/user assertions where oracle allows; then test minimization/coverage. See [[feedback_tasking_first_priority]].
