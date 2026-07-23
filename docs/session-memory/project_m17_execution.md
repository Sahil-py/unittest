---
name: project-m17-execution
description: "M17 Execution Platform in candoit/native/Execution - pluggable backends (Host/GCC/TASKING) run the same TestProject via BackendManager, selected by capability"
metadata: 
  node_type: memory
  type: project
  originSessionId: 8da3a320-3c2e-46f7-b0ea-62b4512fac00
---

**M17 = Execution Platform.** New module `candoit/native/Execution/`. Any backend (Host, GCC, TASKING, sim, hardware, Docker, CI) runs the SAME canonical TestProject; TestProject stays backend-independent; switching backend = config only, never regeneration. Backends are plugins behind `testmodel::IExecutionBackend`. Frozen-arch V1.0 line ([[project_roadmap_v1]]). Contract frozen in `native/docs/ExecutionBackendContract.md`.

**Interface (TestModel, extended additively):** IExecutionBackend gained non-pure virtuals w/ defaults — `name()/version()/capabilities()/diagnostics()` — so existing impls compile unchanged; `run()` core unchanged (Oracle/Coverage/Selection/Reporting untouched). ExecutionResult extended additively: `status`(ExecStatus{Ok,BuildFailure,ExecutionFailure,Crash,Timeout,Unavailable,InvalidConfiguration}), stderr_text, error_detail, backend_id, cancelled, duration_ms. `BackendCapabilities{build,execute,oracle,coverage}` — engine DISCOVERS caps, no compiler if-statements. Backend knows NOTHING above seam (header includes <string> only); oracle/coverage parsed ABOVE backend from same stdout → identical evidence across backends by construction.

**Components:** `execution_config.h`(ExecutionConfig{timeout_ms,max_retries,working_dir}, BackendConfig{compiler_path,extra_flags,vcvars_path}, CancellationToken(atomic), BackendDescriptor). `BackendManager`(register/discover/select-by-capability/execute w/ retries[transient only]+cancellation[attempt boundaries]+timeout budget[post-hoc]+diagnostics log). `GccBackend`(auto-discovers CDI_GCC→g++/gcc/clang/cc→tricore-elf-gcc; host gcc=build+exec+oracle+cov, cross gcc=build+cov only, compiles harness to .o as build proof). `TaskingBackend` SKELETON(ctc discovery+version+license detection+build_command; NEVER bypasses license/forges run stamp; returns structured Unavailable; validated in M12). HostMsvcBackend migrated in place (name/version/caps/diagnostics/status).

**PROVEN (Phase 6): 3079 tests pass both configs /W4 /WX.** Discovery: host-msvc avail(build+exec+oracle+cov); gcc avail=tricore-elf-gcc 11.3.1 detected as CROSS (build+cov, exec=0); tasking-ctc unavail(no ctc)→structured. **MARQUEE: one project/one harness → host-msvc EXECUTES 9/9 passed; gcc(tricore) COMPILES the identical harness (compiled=1, real 2nd toolchain); project byte-identical before==after; backend ids differ.** Capability select({exec,cov})→host (not cross gcc). Manager fidelity=direct run. TASKING run→Unavailable never Ok. Cancellation→cancelled=true.

Gotcha fixed: probe false-positive — cmd "'"g++"' is not recognized" text contains "g++" → matched version check → resolved gcc to nonexistent g++. Fix: require probe rc==0 + reject "not recognized"/"cannot find". No new persisted fields (ExecutionResult transient; ExecutionRecord.backend/metadata from M16 suffice; schema stays v2). Docs: M17-ExecutionPlatform.md, ExecutionBackendContract.md. Next: M18 UI integration (+ABI facade). M12 = license-gated TASKING validation (flips TaskingBackend live, unchanged). Host-execute for GCC path lights up by setting CDI_GCC.
