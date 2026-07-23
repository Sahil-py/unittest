# P3 — Stage 2 Implementation Backlog

**Execution backlog only. No code.** Turns the approved Stage 2 plan into independently implementable,
independently testable tasks. All new code lives in **`BuildOrchestrator/` (`cdi::build`)**, outside
Product, depending on Product + Engine. Nothing persists to the Product document. Conventions match the
codebase: value-type DTO headers, `core::Result`, TEST/CHECK/REQUIRE tags (`p3`), MSBuild gate.

Legend — **Complexity** S/M/L · **Risk** Low/Med/High.

---

## Deliverable 1 — Implementation backlog (by milestone)

### S2.0 — Contracts (Foundation only; headers, no behaviour)

**Foundation**

- **T0.1 — Build DTO headers**
  *Objective:* define the value types the whole pipeline shares.
  *Files:* new `buildorchestrator/render_request.h`, `header_bundle.h`, `build_signature.h`,
  `build_artifact.h`, `test_outcome.h`, `run_report.h`, `selection.h`.
  *New classes/structs:* `RenderRequest{project_ref, header_ref, coverage_enabled, cut_selection,
  stub_notes}`; `HeaderBundle{compat, runtime}`; `BuildSignature{code_hash, toolchain_id,
  toolchain_version, generator_version}`; `DataFingerprint{per_project_hash[]}`;
  `DispatchMap{identity→index}`; `BuildArtifact{exe_path, signature, dispatch_map, work_dir, logs}`;
  `TestOutcome{identity, status, passed, log, duration_ms}`; `RunReport{build_status, outcomes[],
  coverage(optional/empty), logs}`; `Selection{all()|one(id)|subset(ids)}`.
  *Public methods:* value equality; `Selection` factories; `empty()` predicates.
  *Unit tests:* struct default/equality/round-trip; `Selection` factories. *Integration:* none.
  *Acceptance:* headers compile in `cdi::build`; no logic; no FS/compiler includes.
  *Dependencies:* Product model, TestModel `test_case.h`. *Complexity:* S *Risk:* Low.

- **T0.2 — `IHarnessCompiler` interface**
  *Objective:* the compile seam that hides toolchain specifics (extension point for a future engine
  build→handle API).
  *Files:* new `buildorchestrator/harness_compiler.h`.
  *New interfaces:* `IHarnessCompiler{ Result<CompiledExe> compile(const std::string& source, const
  BackendConfig&, std::string_view work_dir) }`; `CompiledExe{exe_path, compile_log}`.
  *Unit tests:* a mock impl satisfies the interface. *Acceptance:* header-only; no impl.
  *Dependencies:* T0.1, Execution `execution_config.h`. *Complexity:* S *Risk:* Low.

- **T0.3 — `BuildTrace` diagnostics contract**
  *Objective:* uniform, optional trace sink (mirrors `BackendManager::log()`).
  *Files:* new `buildorchestrator/build_trace.h`.
  *New classes:* `BuildTrace{ append(stage, msg); const vector<string>& lines() }`; off unless enabled.
  *Unit tests:* append/read; disabled = no-op. *Acceptance:* pure sink, no control flow.
  *Dependencies:* none. *Complexity:* S *Risk:* Low.

- **T0.4 — Test/project scaffolding & naming**
  *Objective:* wire the new headers + a `test_p3_s2_*.cpp`; adopt "**toolchain profile**" wording in
  `cdi::build` (doc/comment level) to disambiguate from the engine frontend `CompilerProfile`.
  *Files:* `NativeTests.vcxproj`, `NativeTests/src/main.cpp` (register `run_p3_s2_tests`), new test files;
  `Directory.Build.props` already exposes `BuildOrchestrator/include` (Stage 1).
  *Acceptance:* empty suite builds + runs under the `p3` tag. *Complexity:* S *Risk:* Low.

---

### S2.1 — Association & RenderRequest Assembly

**Foundation:** T0.1 DTOs.

**Implementation**

- **T1.1 — `associate()` (identity join)**
  *Objective:* map each Environment `Unit.path` ↔ `TestProject.source_unit`.
  *Files:* new `buildorchestrator/association.h/.cpp`.
  *New classes:* free fn `associate(const TestEnvironment&, span<const TestProject>) → vector<Assoc>`
  (`Assoc{unit, project_ref}` + diagnostics).
  *Private helpers:* path-normalize/compare.
  *Unit tests:* match; unit-with-no-project (advisory); project-not-in-env (excluded+diag);
  duplicate `source_unit` (build error).
  *Acceptance:* deterministic; Product inputs const/unmutated; no FS, no compiler.
  *Dependencies:* T0.1. *Complexity:* M *Risk:* Med (path-equality rules).

- **T1.2 — Role → CUT selection**
  *Objective:* from UUT-role units, choose the CUT functions.
  *Files:* `buildorchestrator/render_assembly.cpp`.
  *Private helpers:* filter `role==UUT`; collect CUTs from the associated project's `cuts`.
  *Unit tests:* UUT→CUTs; non-UUT excluded; unknown role round-trips as diagnostic.
  *Acceptance:* deterministic; no override invented. *Dependencies:* T1.1. *Complexity:* S *Risk:* Low.

- **T1.3 — Default auto-stub + surface unsupported overrides**
  *Objective:* honor the default auto-stub model; **emit a diagnostic** for any `stub_decisions` override
  or `DontStub` that generation cannot apply (the recorded engine gap — surfaced, never silently dropped).
  *Files:* `render_assembly.cpp`.
  *Unit tests:* decision matching default → no diagnostic; force-real/force-stub/DontStub →
  "unsupported-override" diagnostic; identity `(unit_path, function)` respected.
  *Acceptance:* no functionality silently reduced; overrides reported.
  *Dependencies:* T1.2. *Complexity:* M *Risk:* Med (must not fabricate a workaround).

- **T1.4 — `assemble_render_requests()`**
  *Objective:* compose association + role/stub → `RenderRequest[]` (one per UUT), attach coverage flag +
  HeaderBundle reference.
  *Files:* `render_assembly.h/.cpp`.
  *Public methods:* `Result<vector<RenderRequest>> assemble_render_requests(const TestEnvironment&,
  span<const TestProject>)`.
  *Unit tests:* request count == UUT count; determinism; const inputs.
  *Integration:* SAS_ECU-style environment → association covers all UUTs.
  *Acceptance:* pure/deterministic; no FS/compiler. *Dependencies:* T1.1–T1.3. *Complexity:* M *Risk:* Med.

---

### S2.2 — Two-axis Build Signature

**Foundation:** T0.1 signature structs.

**Implementation**

- **T2.1 — Code-axis canonicalization**
  *Objective:* canonical, ordered serialization of the Environment definition (units, roles, search_list,
  defines, compiler config, stub policy) — **excluding test-case data**.
  *Files:* new `buildorchestrator/build_signature.cpp`.
  *Private helpers:* stable field ordering; explicit include of every code-affecting field.
  *Unit tests:* canonical form stable across runs; ordering deterministic.
  *Acceptance:* timestamp-free; test data absent. *Dependencies:* T0.1. *Complexity:* M *Risk:* Med.

- **T2.2 — `compute_build_signature()`**
  *Files:* `build_signature.cpp`.
  *Public methods:* `BuildSignature compute_build_signature(const TestEnvironment&, const
  ResolvedToolchain&)`.
  *Unit tests:* identical inputs → identical hash; any code-axis change flips `code_hash`; toolchain
  id/version change flips it. *Dependencies:* T2.1, Stage-1 `ResolvedToolchain`, a Core hash util (verify
  it exists; else add a small one). *Complexity:* S *Risk:* Med (hash util provenance).

- **T2.3 — `compute_data_fingerprint()`**
  *Files:* `build_signature.cpp`.
  *Public methods:* `DataFingerprint compute_data_fingerprint(span<const TestProject>)`.
  *Unit tests:* **test-data-only change flips `data_fingerprint` but NOT `code_hash`** (the D1 forward-
  compat guarantee). *Dependencies:* T0.1. *Complexity:* S *Risk:* Low.

---

### S2.3 — Harness Build

**Foundation:** T0.1 BuildArtifact/DispatchMap, T0.2 IHarnessCompiler.

**Implementation**

- **T3.1 — HeaderBundle producer**
  *Objective:* produce `{compat, runtime}` from the engine **frontend** `CompilerProfile` (+coverage),
  cached per `(profile, coverage flag)`.
  *Files:* new `buildorchestrator/header_bundle.cpp`.
  *Private helpers:* construct `HarnessGenerator` with default-constructed Semantic/Program models (verified
  unused by the header methods); append `coverage::generate_coverage_runtime()` when enabled.
  *Public methods:* `HeaderBundle make_header_bundle(const profile::CompilerProfile&, bool coverage)`.
  *Unit tests:* deterministic per profile; coverage flag toggles runtime; independent of models.
  *Acceptance:* no Engine change; reuses `generate_compat_header`/`generate_runtime_header`.
  *Dependencies:* Generation `harness_generator.h`, Coverage runtime. *Complexity:* M *Risk:* Med.

- **T3.2 — Render step + dispatch map capture**
  *Objective:* `render_suite(project, hb.compat, hb.runtime)` per RenderRequest; capture
  identity→index from the cases iteration order.
  *Files:* `buildorchestrator/harness_build.cpp`.
  *Unit tests:* source non-empty; `DispatchMap` matches `TestProject.cases` order; render deterministic.
  *Dependencies:* T3.1, TestModel `renderer.h`. *Complexity:* M *Risk:* Med (index order = correctness).

- **T3.3 — `IHarnessCompiler` implementations**
  *Objective:* compile-only step (split from run) for each toolchain.
  *Files:* new `buildorchestrator/msvc_compiler.cpp`, `gcc_compiler.cpp`.
  *New classes:* `MsvcHarnessCompiler` (`cl /nologo /std:c11 /w /TC harness.c /Fe:harness.exe` via
  vcvars); `GccHarnessCompiler` (host: `-std=c11 -w <flags> harness.c -o harness_gcc.exe -lwinmm`; cross:
  `-c … -o harness_gcc.o`). Use `proc.h`.
  *Unit tests:* command assembly (string) exact-match to spec; host compile success (skips if toolchain
  absent); failure surfaces `compile_log`.
  *Integration:* compile a real rendered harness on host-msvc; build under tricore-gcc.
  *Dependencies:* T0.2, Stage-1 `BackendConfig`, `proc.h`. *Complexity:* L *Risk:* Med (R6 duplication).

- **T3.4 — `build_harness()` orchestration + error taxonomy**
  *Files:* `harness_build.h/.cpp`.
  *Public methods:* `Result<BuildArtifact> build_harness(span<const RenderRequest>, const BackendConfig&,
  const BuildSignature&, string_view work_dir)`; `BuildFailure{stage: Render|Compile|Link, log}`.
  *Unit tests:* render-incomplete→Render; compiler-missing→(Stage-1 0013) build error; nonzero
  compile→Compile+log; timeout→failure.
  *Integration:* end-to-end render→compile→BuildArtifact on host.
  *Dependencies:* T3.1–T3.3, T2.2. *Complexity:* M *Risk:* Med.

- **T3.5 — Working-dir layout**
  *Objective:* per-environment/per-signature subdir under the machine-local derived root; write
  `harness.c`, exe, logs there (avoid backend scratch collision).
  *Unit tests:* path derivation deterministic + unique per signature.
  *Dependencies:* T3.4. *Complexity:* S *Risk:* Low.

---

### S2.4 — Build Cache

**Foundation:** cache store type (in T0.1 or a small `build_cache.h`).

**Implementation**

- **T4.1 — `get_or_build()`**
  *Files:* new `buildorchestrator/build_cache.h/.cpp`.
  *Public methods:* `Result<BuildArtifactHandle> get_or_build(const BuildSignature&, BuildThunk)`.
  *Unit tests:* miss→build→store→hit (thunk called once). *Dependencies:* T2.2, T3.4. *Complexity:* M
  *Risk:* Med.

- **T4.2 — `invalidate()` + integrity**
  *Unit tests:* invalidate→miss; corrupt/missing exe → treated as miss (rebuild); build failure NOT cached
  as success. *Dependencies:* T4.1. *Complexity:* S *Risk:* Low.

- **T4.3 — Storage medium + eviction**
  *Objective:* in-memory session map keyed by signature + on-disk exe reuse; a cleanup/eviction policy.
  *Unit tests:* two runs same signature → one build; data-only change → hit (code_hash unchanged).
  *Dependencies:* T4.1, T2.3. *Complexity:* M *Risk:* Med (unbounded-growth guard).

- **T4.4 — Concurrency guard**
  *Objective:* define single-threaded assumption or a per-signature lock for concurrent `get_or_build`.
  *Unit tests:* two calls same signature don't double-build (if lock) or documented single-thread.
  *Dependencies:* T4.1. *Complexity:* S *Risk:* Low (now).

---

### S2.5 — Identity Dispatch & Execution

**Foundation:** T0.1 TestOutcome + Selection.

**Implementation**

- **T5.1 — Identity → index resolution**
  *Files:* new `buildorchestrator/dispatch.h/.cpp`.
  *Public methods:* `Result<int> resolve_index(const DispatchMap&, const TestIdentity&)`.
  *Unit tests:* known identity→index; unknown→error. *Dependencies:* T0.1, T3.2. *Complexity:* S
  *Risk:* Low.

- **T5.2 — `run_selection()` (per-test invocation)**
  *Objective:* invoke `exe <index>` per identity via `run_process_timeout`; parse
  `CDI_TESTS total/passed`; map `ExecStatus` (Ok/Crash/Timeout).
  *Files:* `dispatch.cpp`.
  *Public methods:* `Result<vector<TestOutcome>> run_selection(const BuildArtifact&, const Selection&,
  const BackendConfig&)`.
  *Unit tests:* run-one → one process, others untouched; unknown identity isolated; timeout→Timeout;
  crash(no summary)→Crash. *Integration:* build once, run only TC004 with **no** recompile (cache hit).
  *Dependencies:* T5.1, T4.1, `proc.h`. *Complexity:* L *Risk:* Med.

- **T5.3 — Selection helpers**
  *Objective:* `all()/one(id)/subset(ids)` semantics (the CBT/groups seam).
  *Unit tests:* each resolves to the right index set. *Dependencies:* T0.1. *Complexity:* S *Risk:* Low.

- **T5.4 — Run-all fast path**
  *Objective:* single harness invocation (no per-test spawn) for `all()`; per-test isolation for subset.
  *Unit tests:* run-all process count == 1 (host path) vs subset == N; result parity with per-test.
  *Dependencies:* T5.2. *Complexity:* M *Risk:* Med.

---

### S2.6 — Build/Run Facade + Result Aggregation

**Implementation**

- **T6.1 — `build()` facade** → `Result<BuildArtifactHandle> build(const TestEnvironment&, span<const
  TestProject>)`. Composes S2.1→S2.2→S2.4(get_or_build→S2.3). *Files:* new
  `buildorchestrator/build_facade.h/.cpp`. *Complexity:* M *Risk:* Med.
- **T6.2 — `run()` facade** → `Result<RunReport> run(env, projects, Selection=all())`; **BuildError
  short-circuits** execution. *Unit tests:* build error blocks run; success runs selection. *Complexity:* M
  *Risk:* Med.
- **T6.3 — Association lifecycle enumeration** — expose enumerate/cascade *points* (delete/clone/bundle are
  later; Stage 2 = enumeration only). *Complexity:* S *Risk:* Low.
- **T6.4 — RunReport aggregation + coverage hook** (present-but-empty). *Complexity:* S *Risk:* Low.
- **T6.5 — `BuildTrace` wiring** through the facade (compile command, signature, cache hit/miss, dispatch
  map, per-test outcome). *Complexity:* S *Risk:* Low.
  *Integration (S2.6):* full environment build + run-all + subset + coverage hook present.

---

## Deliverable 2 — Dependency graph (parallelism)

```
S2.0  T0.1 ─┬─► T0.2 ─┐
            ├─► T0.3  │
            └─► T0.4  │
                      │
   ┌──────────────────┼───────────────────────────────┐
   ▼                  ▼                                ▼
 S2.1 (T1.1→T1.2→T1.3→T1.4)   S2.2 (T2.1→T2.2, T2.3)   S2.3-compilers (T3.3)*   ← all parallel after S2.0
                      │                 │                        │
                      └──────► S2.3 (T3.1→T3.2→T3.4→T3.5) ◄──────┘
                                        │
                                        ▼
                                     S2.4 (T4.1→T4.2→T4.3→T4.4)
                                        │
                                        ▼
                                     S2.5 (T5.1→T5.2→T5.3→T5.4)   ← T5.x testable early vs a FIXTURE exe
                                        │
                                        ▼
                                     S2.6 (T6.1→T6.2→T6.3→T6.4→T6.5)
```
`*` **T3.3 compilers** develop in parallel with S2.1/S2.2 against a **hand-written harness fixture** (no
render needed). **S2.4** and **S2.5** develop against the **T0.1 contracts + a prebuilt fixture exe** in
parallel with S2.3's render wiring. **Parallel tracks:** {S2.1}, {S2.2}, {S2.3 compilers}, {S2.5 against
fixture} can all run at once after S2.0.

---

## Deliverable 3 — Critical path (first Build → Compile → Run-one)

Minimum vertical slice, one UUT, host-msvc, no cache/signature/facade:

```
T0.1 → T0.2 → T1.1 → T1.2 → T1.4 → T3.1 → T3.2 → T3.3(msvc only) → T3.4 → T5.1 → T5.2(one)
```
Deferred off the critical path: T1.3 (override diagnostics), S2.2 (signature), S2.4 (cache), T3.3(gcc),
T5.3/T5.4 (subset/fast-path), S2.6 (facade). Hitting this path proves **render → compile → run one test →
parse a `CDI_TESTS` summary** end-to-end; everything else hardens around it.

---

## Deliverable 4 — Developer checklist (key tasks)

| Task | How to verify | Logs to expect | Expected output | Common mistakes |
|---|---|---|---|---|
| **T1.1 assoc** | run p3 unit tests | (trace) "assoc: unit X ↔ project Y", "unmatched: …" | 1:1 map; diagnostics for unmatched/dupe | path case/slash mismatch; mutating Product input |
| **T1.3 overrides** | unit test with a force-real decision | "unsupported-override: fn @ unit" | diagnostic emitted, build proceeds | silently dropping the override; inventing a workaround |
| **T2.2/T2.3 sig** | determinism + sensitivity tests | (trace) `code_hash=…` inputs | data-only edit ⇒ same `code_hash` | leaking test data into `code_hash`; timestamps in hash |
| **T3.1 headers** | render a harness, compile it | compat `#define __near` lines present | compiles on host | passing real models (unneeded) / omitting coverage runtime |
| **T3.2 render** | dispatch_map test | — | index order == `cases` order | off-by-one vs case order; persisting the index |
| **T3.3 compile** | host compile of fixture harness | `compile.log`/`gcc_compile.log` | `harness.exe`/`harness_gcc.exe` exists | adding `/I` include paths (harness is self-contained); missing `-lwinmm` on host-gcc; forgetting `call vcvars` |
| **T3.4 build** | end-to-end build test | stage-tagged failure logs | `BuildArtifact{exe_path,…}` | conflating Compile vs Link stage; not surfacing `compile_log` |
| **T4.1/T4.3 cache** | miss→hit; data-only→hit | "cache miss/hit sig=…" | one build for identical signature | caching a failed build; unbounded artifact dir |
| **T5.2 run-one** | run only TC004 after build | `CDI_TESTS total=1 passed=M`; per-test `CDI_RESULT` | one process; other tests not run | recompiling on run (must be cache hit); mis-parsing summary; not bounding timeout |
| **T6.2 run facade** | build-error test | "BuildError → run skipped" | RunReport with build_status set | running tests after a build failure |

---

## Deliverable 5 — Definition of Done (per milestone)

**S2.0 complete when:** ✓ all DTO/interface headers compile in `cdi::build` · ✓ empty `p3` suite builds+runs
· ✓ no logic, no FS/compiler includes · ✓ regression gate green.

**S2.1 complete when:** ✓ association resolves 1:1 (match/no-match/dupe handled) · ✓ role→CUT correct · ✓
unsupported stub overrides **surfaced as diagnostics** (none dropped) · ✓ `assemble_render_requests`
deterministic · ✓ Product inputs unmutated · ✓ **no filesystem, no compiler** · ✓ SAS_ECU integration
covers all UUTs · ✓ unit tests pass.

**S2.2 complete when:** ✓ `code_hash` deterministic · ✓ any code-axis change flips it · ✓ **test-data-only
change does NOT flip `code_hash`** (flips `data_fingerprint`) · ✓ toolchain id/version change flips it · ✓
timestamp-free · ✓ no FS/compiler · ✓ unit tests pass.

**S2.3 complete when:** ✓ HeaderBundle deterministic per (frontend profile, coverage) and model-independent
· ✓ render deterministic, `DispatchMap` == cases order · ✓ host-msvc compiles a real harness AND
tricore-gcc builds it · ✓ compile failure surfaces stage + log · ✓ `BuildArtifact` fully populated · ✓
work-dir per-signature (no collision) · ✓ unit + integration tests pass.

**S2.4 complete when:** ✓ miss→build→hit (thunk once) · ✓ invalidate→miss · ✓ code-axis change → exactly
one rebuild · ✓ data-only change → hit · ✓ failed build not cached as success · ✓ eviction/cleanup defined
· ✓ concurrency behaviour defined · ✓ never referenced by Product (grep gate) · ✓ tests pass.

**S2.5 complete when:** ✓ identity→index correct; unknown isolated · ✓ run-one spawns one process, others
untouched · ✓ crash→Crash, timeout→Timeout · ✓ **run only TC004 with no recompile (cache hit proven)** · ✓
run-all fast path parity with per-test · ✓ `Selection` all/one/subset correct · ✓ tests pass.

**S2.6 complete when:** ✓ `build()`/`run()` compose the pipeline in order · ✓ **BuildError short-circuits
run** · ✓ RunReport aggregates outcomes + carries an empty coverage hook · ✓ association enumeration exposed
(cascade deferred) · ✓ BuildTrace emits compile command/signature/cache/dispatch/outcomes · ✓ full
environment integration (build+run-all+subset) passes · ✓ **no Engine types above the facade** (grep gate)
· ✓ full regression gate green.

**Stage 2 complete when:** every milestone DoD met · the critical-path workflow (build→compile→run-one)
plus subset execution and caching all pass on the corpus · Product→Core and no-Engine-types-above-facade
gates pass · full regression gate green.

---

*No implementation performed. This backlog is the Stage 2 execution roadmap; architecture, D2, milestones,
and scope are unchanged.*
