---
name: project-m6-analysis
description: "M6 Program Analysis in candoit/native/Analysis - call graph, CFG, global R/W, indirect calls, reachability, external classification, built on the M5 semantic model"
metadata: 
  node_type: memory
  type: project
  originSessionId: 8da3a320-3c2e-46f7-b0ea-62b4512fac00
---

**M6 = Program Analysis** for CAN Do It, module `candoit/native/Analysis/` (depends on Core+Frontend+[[project_m5_semantic]]). Builds graphs ON TOP of the semantic model (not more name resolution) to prepare for stub + unit-test generation. production-corpus is the standing regression suite.

Components: `program_model.h` (FunctionInfo w/ direct_callees, call_sites, reads/writes_globals, Cfg; GlobalInfo w/ readers/writers; External w/ Kind+Origin; CallSite w/ indirect+candidates; AnalysisStats), `program_analyzer.{h,cpp}` (index functions/globals from sema file scope; walk bodies + global initializers; CfgBuilder for structured CFG incl. goto/label; indirect-candidate matching by arity; BFS reachability from non-static roots; external classification StdLib/Toolchain(`Ifx*`/`__*`)/Project).

**Coverage (both configs, /W4 /WX clean, 2708 tests): 154/154 TUs; DIRECT call resolution 100% (7906/7906); CFG coverage 100% (8042/8042 defined, 45.8k blocks); globals 5914 (reads 2880, writes 1834); reachable 2559; externals 7352 (stdlib 8, toolchain 3846, project 3498); indirect sites 2504 @ 8.3% candidates.** Report: `native/docs/M6-ProgramAnalysisProgress.md`.

Semantic change driven by analysis need (allowed by directive): function Symbol now points at its DEFINITION (not earlier prototype) so analysis reaches the body.

Honest limit: indirect-candidate 8.3% is a TU-LOCAL ceiling — most indirect calls are struct-member function pointers (driver callbacks) wired cross-TU/runtime; whole-program link analysis would raise it (later phase). Direct-call figure not inflated (unbound callees counted indirect).

Next: stub generation (from external worklist) + unit-test generation (call graph + CFG + read/write sets). See [[feedback_tasking_first_priority]].
