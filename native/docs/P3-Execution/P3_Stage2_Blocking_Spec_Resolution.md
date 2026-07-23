# P3 — Stage 2 Blocking Specification Resolution

**Spec resolution only. No architecture change, no D2 revisit, no new milestones, no implementation.**
Resolves the three items that gated S2.3, grounded in the actual engine code (`test_m17_execution.cpp`,
`harness_generator.cpp`, `host_backend.cpp`, `gcc_backend.cpp`, `builder.h`, `renderer.h`). Every claim
below is traced to a source line.

---

## 1. HeaderBundle specification

### Provenance (traced)
The existing render path is `test_m17_execution.cpp:78-81`:
```cpp
cdi::generation::HarnessGenerator hg(sema, prog, &profile);   // profile = engine frontend CompilerProfile
std::string compat  = hg.generate_compat_header();
std::string runtime = hg.generate_runtime_header() + cdi::coverage::generate_coverage_runtime();
harness = render_suite(project, compat, runtime);
```
- **`compat`** ← `HarnessGenerator::generate_compat_header()`. Traced (`harness_generator.cpp:45-88`): it
  reads **only `profile_`** — it walks the profile's TASKING extension keywords and `#define`s each away.
  **No use of `sema_`/`prog_`.** Depends solely on the **engine frontend `CompilerProfile`**.
- **`runtime`** ← `HarnessGenerator::generate_runtime_header()`. Traced (`harness_generator.cpp:90+`): a
  **constant** runtime-support block (stub observation/config/reporting struct + helpers). Uses **neither
  the profile nor `sema_`/`prog_`.** When coverage is enabled, append
  `cdi::coverage::generate_coverage_runtime()` (as the M17 path does).

### Key finding
The two header methods are **independent of the Semantic/Program models** (verified). The
`HarnessGenerator(sema, prog, &profile)` constructor requires those refs, but for HeaderBundle production
they are unused — a HarnessGenerator built with **default-constructed** `SemanticModel`/`ProgramModel`
suffices. **The only real input is the engine frontend `CompilerProfile` (+ the coverage flag.)**

> Disambiguation (the readiness-review naming note, now concrete): this **`profile::CompilerProfile`** is
> the engine **frontend** profile (e.g. `TASKINGProfile`) used to *parse the TASKING source* — **NOT** the
> Stage-1 build **toolchain profile** (`"gcc-host"`/`"host-msvc"`). HeaderBundle is keyed on the frontend
> profile; the compile command (§3) is keyed on the toolchain profile. Two different "profiles."

### HeaderBundle spec
```
struct HeaderBundle { std::string compat; std::string runtime; };   // derived, never persisted
```
- **Required inputs:** the engine frontend `CompilerProfile` for the project's source dialect; the
  environment's coverage flag (`coverage_enabled`).
- **Determinism:** deterministic per `(frontend profile, coverage flag)` — pure string production from a
  fixed keyword set + a constant block.
- **Generate once or per build:** **once per `(frontend profile, coverage flag)`.** The source dialect is
  fixed for a project, so in practice this is a near-constant, cacheable per environment. **Not** per-TU,
  **not** per-test.
- **Lifetime / ownership:** a **derived** build input owned by the Build Orchestrator; lives with the
  BuildArtifact; recomputed only if the frontend profile or coverage flag changes. Never persisted; never
  owned by Product.
- **Generation flow (Orchestrator):** obtain the frontend profile → `HarnessGenerator hg(dummySema,
  dummyProg, &profile)` → `hb.compat = hg.generate_compat_header()`; `hb.runtime =
  hg.generate_runtime_header()` (+ coverage runtime if enabled) → pass `hb` with each `TestProject` into
  `render_suite(project, hb.compat, hb.runtime)` in S2.3. **No new renderer; Engine responsibilities
  unchanged.**

**Status: fully resolved.**

---

## 2. Role / Stub policy mapping

### Traced generation behaviour
- Stub membership is **analysis-derived, not policy-driven.** `harness_generator.cpp:258` — *"Stubs: one
  per external FUNCTION the analysis found"* — iterates `prog_.externals`. The M10 path renders
  `project.stub_sigs`, populated by `TestProjectBuilder::build(cut, plan, cut_source)`
  (`builder.h:25`), whose signature accepts **no stub-policy / role parameter**.
- The CUT is compiled in via embedded `cut_source`; everything the CUT calls that analysis marks external
  is auto-stubbed. This is exactly the ADR-027 "stub_decisions are analysis-only" boundary — confirmed in
  code.

### Mapping table
| Product field | → Engine field | Translation | Support status |
|---|---|---|---|
| `Unit.role = "UUT"` | the `cut` (`FunctionInfo`) passed to `build()` + embedded `project.cuts[].source` | Orchestrator selects CUT functions from UUT units; one TestProject per CUT | **SUPPORTED** |
| `Unit.role = "StubbedDependent"` | `project.stub_sigs` (auto: its called functions are externals → stubbed) | Honored **by default** when the unit is a dependency and not a CUT (analysis makes its functions externals → auto-stub) | **SUPPORTED by default** (implicit, not an explicit marker) |
| `Unit.role = "DontStub"` (link real) | *(none)* | Self-contained single-file harness embeds only CUT source; there is **no input to compile/link another whole unit real** | **NOT REPRESENTABLE — engine gap** |
| `stub_decisions.state = "stubbed"` (force-stub a function) | `project.stub_sigs` from `prog_.externals`; `build()` takes no override | Satisfied **only when it coincides** with the analysis default (function already external). A resolvable/compiled-in function cannot be forced to a stub. | **PARTIAL — override is an engine gap** |
| `stub_decisions.state = "real"` (force-real an external) | *(none — externals are always auto-stubbed)* | Would require linking the real definition (compile its unit in) | **NOT REPRESENTABLE — engine gap** |
| `stub_decisions` identity `(unit_path, function)` | name-based match to `cut`/stub names | identity join is clean | **SUPPORTED (identity)** |

### Verdict for Item 2: **PARTIALLY SUPPORTED**
- **Fully supported (the Stage-2 baseline):** role → CUT selection, and the **default isolation model**
  (UUT compiled in, analysis-external dependencies auto-stubbed). This is the current, proven behaviour
  (the 186/186-harness corpus) and the correct Stage-2 baseline.
- **Engine limitation (explicit overrides):** `DontStub` link-real, `stub_decisions="real"` on an
  external, and `stub_decisions="stubbed"` on a resolvable function have **no generation input**.
- **Exact missing Engine capability:** *`TestProjectBuilder::build` (and `render_suite`'s stub emission)
  accept no explicit per-function stub policy.* To honor Product overrides, generation would need an input
  that can (a) force a resolvable function into `stub_sigs`, (b) exclude an external from `stub_sigs` and
  **link its real definition** (compile the extra unit into the harness), and (c) realize `DontStub`
  (link a unit real without stubbing or testing it). **This is precisely the accepted "Rich SmartStubs"
  roadmap item.**
- **No workaround invented; functionality is not silently reduced:** Stage 2 honors `stub_decisions` only
  where they match the analysis default, and unsupported overrides must be **surfaced** (validation/UI),
  consistent with the existing "a later stage flags a decision that can't be applied" behaviour.

---

## 3. Compile command specification (for `IHarnessCompiler`)

The harness is a **self-contained single C file** — no environment include/library paths are needed at
compile time (search paths are consumed earlier, during analysis). Only `BackendConfig.extra_flags` (and
`-lwinmm` for host-gcc) are appended.

### host-msvc (`host_backend.cpp:76-92`)
- **Executable:** `cl.exe`, reached via `call "<vcvars>"` first.
- **vcvars:** `BackendConfig.vcvars_path` → else `$CDI_VCVARS` → else
  `…/VC/Auxiliary/Build/vcvars64.bat`.
- **Compile+link (fused today):** `cl /nologo /std:c11 /w /TC harness.c /Fe:harness.exe` + extra_flags.
  `/TC` = compile as C. **No `/I`, no libs.**
- **Build-once/run-many (Orchestrator split):** run the compile bat up to `/Fe:harness.exe` (stop), then
  invoke `harness.exe <i>` per test via `run_process_timeout` (mirrors the gcc host path — the current
  host backend instead runs once with no index = all tests).
- **Files:** source `work/harness.c`; exe `work/harness.exe`; compile log `work/compile.log`; run log
  `work/run.log`. `compiled = (rc != 2) && exists(harness.exe)`.

### gcc host (`gcc_backend.cpp:118-179`)
- **Executable:** resolved `compiler_` (`BackendConfig.compiler_path` → `$CDI_GCC` → g++/gcc/clang/cc).
- **Compile+link:** `"<compiler>" -std=c11 -w <extra_flags> harness.c -o harness_gcc.exe -lwinmm`
  (`-lwinmm` follows the object; needed by the FreeRTOS Win32-sim port). **No `-I`.**
- **Run-many (already build-once):** loop `"<exe>" <i>` via `run_process_timeout(cmd, work, runlog,
  per_test_timeout_ms, &timed_out)`; stop when a run reports `total=0` (sentinel) or `kMaxTests=512`;
  no-summary → CRASH, timeout → TIMEOUT (per-test isolation).
- **Files:** source `work/harness.c`; exe `work/harness_gcc.exe`; compile log `work/gcc_compile.log`; run
  log `work/gcc_run.log`.

### gcc cross (e.g. tricore-elf-gcc) (`gcc_backend.cpp:180-198`)
- **Compile to object only:** `"<compiler>" -std=c11 -w <extra_flags> -c harness.c -o harness_gcc.o`.
- **No host execution** (capabilities = build + coverage, no execute); host run needs a target/sim backend.

### Filesystem layout (Orchestrator, per environment build)
- **Working dir:** `BackendConfig.working_dir` (from Stage-1 resolution), placed under the machine-local
  derived/scratch root, in a **per-environment / per-signature subdirectory** (closes readiness A9: avoid
  collision with the backends' own `TEMP/cdi_backend`/`TEMP/cdi_gcc` scratch).
- **Artifacts:** `harness.c` (rendered source) → kept for diagnostics; `harness.exe`/`harness_gcc.exe` →
  `BuildArtifact.exe_path` (the cached executable); `compile.log`/`gcc_compile.log` →
  `BuildArtifact.logs`; per-index run log → transient, parsed to `TestOutcome`.
- **Summary parsing:** `parse_test_summary` on `CDI_TESTS total=N passed=M` (`host_backend.cpp:26-34`);
  per-test `CDI_RESULT`/`CDI_COV` lines are retained for oracle/coverage.

**Status: fully resolved** — sufficient to implement `IHarnessCompiler` for all three toolchains without
guessing.

---

## 4. Final verdict — **GO**

- **Item 1 (HeaderBundle): fully resolved.** Provenance, inputs, determinism, lifetime, ownership, and the
  generate-once rule are specified; reuses the existing `HarnessGenerator` header methods + `render_suite`
  with **no Engine change**.
- **Item 3 (compile command): fully resolved.** Exact commands + filesystem layout for cl.exe, host-gcc,
  and cross-gcc are captured from the shipping backends.
- **Item 2 (role/stub): baseline fully specified; overrides are a scoped, pre-accepted engine gap.** Role
  → CUT selection and the default auto-stub model — the correct Stage-2 baseline — are fully supported.
  Explicit stub overrides (`DontStub` link-real, force-real/force-stub) are an **engine limitation**
  already covered by the accepted **Rich SmartStubs** roadmap item; they are **not** required for baseline
  build+execute and **not** a Stage-2 blocker.

**GO** because all uncertainty blocking S2.3 is eliminated: the two hard blockers are fully specified, and
Item 2's boundary is now *known and bounded* rather than uncertain — Stage 2 will implement role→CUT +
default auto-stub and will **surface** (not silently swallow) any stub-decision override it cannot yet
honor. Coding may begin.

**Recorded engine gap (non-blocking, roadmap-owned):** generation accepts no explicit per-function stub
policy (`TestProjectBuilder::build` / `render_suite` stub emission are analysis-driven only). Filling it =
the **Rich SmartStubs** engine enhancement. Until then, Stage 2 must not claim stub-override fidelity.

**No implementation performed. No architecture, D2, milestones, or scope changed.**
