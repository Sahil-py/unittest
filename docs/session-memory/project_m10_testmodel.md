---
name: project-m10-testmodel
description: M10 Test-Case Model & Persistence in candoit/native/TestModel - canonical versioned TestCase; generated C is a rendering of the model; IExecutionBackend seam
metadata: 
  node_type: memory
  type: project
  originSessionId: 8da3a320-3c2e-46f7-b0ea-62b4512fac00
---

**M10 = Test-Case Model & Persistence** for CAN Do It, module `candoit/native/TestModel/` (depends on Strategy+Generation+Analysis+Semantic+Frontend+Profile). First milestone of the frozen-architecture V1.0 line ([[project_roadmap_v1]]). **TestCase = canonical source of truth; generated C, reports, exec metadata, UI state, exports are RENDERINGS of it.**

Components: `test_case.h` (TestCase{id,name,cut,category,inputs,stubs,OracleSpec,requirement_links,CoverageMeta,history,last_result}; TestProject{schema_version,cases,CutInfo sigs+source,StubSig,extern_globals}; coverage/oracle-expected/history fields DEFINED now, populated by M11/M13), `json.{h,cpp}` (dependency-free JSON writer+parser), `serialization.{h,cpp}` (versioned serialize/deserialize + forward migrate() hook; stable round-trip), `execution_backend.h` (IExecutionBackend + ExecutionResult; **M10b pulled forward**), `host_backend.{h,cpp}` (HostMsvcBackend: cl.exe via vcvars, parse CDI_TESTS summary), `builder.{h,cpp}` (pipeline TestPlan→TestProject), `renderer.{h,cpp}` (TestProject+compat+runtime→C multi-test harness).

**PROVEN end-to-end: build→serialize→RELOAD→render C→execute = 13/13 pass** (C generated from reloaded model runs green → model is authoritative). Schema v0→current migration tested. IExecutionBackend host works.

**Coverage (both configs /W4 /WX clean, 2841 tests).** Report: `native/docs/M10-TestCaseModelProgress.md`.

5 accepted decisions all met: arch frozen (new module for new concern, no reopening); TestCase canonical; schema versioned+migration day 1; IExecutionBackend backend-independent; native TASKING stays parallel (host backend used, ctc deferred). Next: M11 Oracle & Verification (populate OracleSpec expected values: golden record/replay + user/spec; verification+regression; write to TestCase history; Regression≠Correctness oracle).
