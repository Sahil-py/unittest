---
name: project-m7-generation
description: "M7 Harness Generation in candoit/native/Generation - stubs + driver + compat header; \"generated code builds\" verified with tricore-elf-gcc"
metadata: 
  node_type: memory
  type: project
  originSessionId: 8da3a320-3c2e-46f7-b0ea-62b4512fac00
---

**M7 = Unit-test Harness Generation** for CAN Do It, module `candoit/native/Generation/` (depends on Core+Frontend+Semantic+[[project_m6_analysis]]+Profile). Produces a COMPILABLE harness (not intelligent tests). Success criterion: "generated code builds."

Components: `c_printer.{h,cpp}` (C declarator printer: Type→correct C incl. pointers/arrays/function-pointers/quals/tags; threads name through recursion; `format_decl`/`format_type`/`format_const_expr`), `harness_generator.{h,cpp}` (stubs from analysis external list preserving signature; external-global storage defs; driver main() with zero-init params + CUT invoke + result capture + assertion hook; profile-driven compat header that `#define`s TASKING extensions away — memory/type/fn qualifiers, `__interrupt(...)`, `__packed__`→`__attribute__((packed))`).

**VERIFIED: generated harness (CUT + stubs + driver) COMPILES with tricore-elf-gcc** (test writes source, runs `tricore-elf-gcc -mtc18 -c`; Windows std::system needs whole cmd wrapped in quotes + backslash paths). Representative CUT exercised `__near`, struct-by-value param, global, external call.

**Coverage (both configs, /W4 /WX clean, 2725 tests): corpus 8042 defined fns → 100% drivers generated, 100% complete harnesses, 186,034 stubs, 0 unsupported render constructs.** Report: `native/docs/M7-HarnessGenerationProgress.md`.

**Two claims kept distinct (per user directive): (1) generator correctness — generated code is internally consistent/well-formed C; (2) compiler compatibility — WHICH compiler accepts it.** M7 proves generator correctness + **Validation Level 1 = compiles with tricore-elf-gcc (GCC compat profile)**. It does NOT prove **Validation Level 2 = compiles UNMODIFIED with native TASKING ctc.exe** (blocked on licensed ctc; architecture keeps targeting L2 — generator is already profile-driven so L2 is validate-and-tune, not redesign; NO licence bypass — refused, need legit ctc access). Recorded in the M7 report.

Honest scope: "builds" validated by real compilation on a representative self-contained harness (iLLD supports GNU-C so tricore-gcc is a legit target). Corpus metric = generation COMPLETENESS (emit stubs+driver for every fn); compiling all 8042 standalone needs a whole-program type emitter (out of scope). Function-pointer declarator fidelity limited by frozen parser's approximate types (never blocks generation).

**M7.5 (Harness Execution) DONE:** generated harness now EXECUTES on host. Runtime added to generated code (in `harness_generator.cpp` `generate_runtime_header`): per-stub registry (call_count, recorded scalar args, configurable return via `cdi_set_return`), `cdi_report()`, `cdi_assert` hook; driver does deterministic global init + `CDI_CONFIG_SECTION`/`CDI_ASSERT_SECTION` markers + prints `CDI_CUT_RETURN=`. Compat header neutralizes `__attribute__` under `_MSC_VER` for host build. **VERIFIED via MSVC cl.exe (vcvars): harness compiles+runs, CUT executes, stub calls/args observable, configurable return propagates (set clamp_ext→42 ⇒ CUT=43), globals deterministic.** Batch gotcha: use `.\harness.exe` (NoDefaultCurrentDirectoryInExePath). Report: `native/docs/M7_5-HarnessExecutionProgress.md`. Validation Level 1-Exec PASSED; Level 2 (native ctc.exe) still target.

NOTE: Debug full-suite run is slow (~9 min) due to sequential corpus sweeps (M4-M7) + host-compile execution tests; Release ~<450s. Both green (2736 tests). Next: M8 = automatic test-case generation, coverage, boundary analysis, assertion generation — inject into CDI_CONFIG_SECTION/CDI_ASSERT_SECTION of the runtime harness. See [[feedback_tasking_first_priority]].
