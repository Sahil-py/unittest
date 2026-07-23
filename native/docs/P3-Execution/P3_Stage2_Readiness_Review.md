# P3 — Stage 2 Design Freeze & Implementation-Readiness Review

**Readiness review only. No architecture changes, no new milestones, no VectorCAST comparison.** Purpose:
decide whether coding starts tomorrow. Architecture, D2, the six milestones, and the roadmap are frozen.
Findings are grounded in the actual engine headers (`renderer.h`, `host_backend.h`, `gcc_backend.h`,
`execution_config.h`, `execution_backend.h`, `backend_manager.h`, `proc.h`).

**Headline:** one **omitted required input** was found (S2.3's render step needs two compiler-specific
headers the plan never listed), plus a small set of bounded verifications. No architectural blocker. →
**CONDITIONAL GO:** S2.1, S2.2, and the contract headers can begin immediately; three short, non-
architectural specs must close before S2.3 wiring.

---

## Deliverable 1 — Missing specifications (per milestone)

**S2.1 Association & RenderRequest Assembly**
- *Scope assumption unstated:* Stage 2 treats `TestProject`s (with `cases`/`cuts`/`stub_sigs`) as
  **pre-existing inputs** (produced by the M9/M10 generation pipeline). State this explicitly — Stage 2
  does **not** author tests.
- *RenderRequest contents under-specified:* the exact fields expressing role/stub translation are TBD
  (see Assumption A6). Blocks S2.1 completion, not start.
- Inputs/outputs/ownership/errors otherwise defined.

**S2.2 Two-axis Build Signature**
- *Canonical form unspecified:* define precisely which `TestEnvironment` fields enter `code_hash` and in
  what canonical order (search_list/defines/units/roles/stub_decisions ordering; how compiler `flags`
  order is treated). Without a pinned canonicalization, "determinism" is untestable.
- *Hash utility provenance:* assumes a Core hashing primitive exists (A7) — confirm or specify one.

**S2.3 Harness Build — HAS AN OMITTED REQUIRED INPUT**
- **`render_suite(project, compat_header, runtime_header)` requires two header strings the plan never
  lists.** The plan's data flow ("RenderRequest → harness source") is incomplete. `compat_header` and
  `runtime_header` come from `generation::HarnessGenerator::generate_compat_header()` /
  `generate_runtime_header()`, which need a `HarnessGenerator` (constructed from `SemanticModel&`,
  `ProgramModel&`, `profile::CompilerProfile*`). **Provenance of these headers must be specified** (almost
  certainly by reusing the exact path the M9/M10 render+execute tests already use). **Blocking for S2.3.**
- *Working-directory layout unspecified:* where harness source, the exe, and logs are written; exe naming;
  collision-avoidance vs the host backend's own implicit TEMP scratch (A9).
- *Compile command unspecified:* the exact cl.exe-via-vcvars and gcc command lines (A4) — the backends
  build these privately; the Orchestrator must reproduce them.

**S2.4 Build Cache**
- *Storage medium unspecified:* in-memory (per session) vs on-disk (survives restart). Pick one.
- *Eviction/lifetime unspecified:* unbounded artifact growth risk; define a cleanup/eviction policy.
- *Concurrency unspecified:* two `get_or_build` calls for the same signature (A10) — define single-threaded
  assumption or a lock.

**S2.5 Identity Dispatch & Execution**
- *Dispatch-index provenance:* assumes `argv[1]=N` index == position in `TestProject.cases` as rendered
  (A3). Must be confirmed and the `dispatch_map` captured from the **same iteration order** the renderer
  uses.
- *Single-test summary format:* assumes a one-test run still emits a parseable `CDI_TESTS total=1 passed=M`
  for `parse_test_summary` (A8). Confirm.
- *No-summary case:* behaviour when a test crashes before printing the summary — map to `Crash` via exit
  code; specify.

**S2.6 Build/Run Facade**
- *Cascade scope boundary unclear:* the plan says the facade "exposes cascade points for delete/clone/
  bundle." Clarify that Stage 2 delivers **association enumeration only**; delete/clone/bundle operations
  are later. Otherwise scope creep.
- *`RunReport.coverage` hook:* define it now as an explicit empty/optional field (placeholder), so later
  coverage attaches without a struct change.

---

## Deliverable 2 — Hidden assumptions

| # | Assumption | Why it's an assumption | How to validate | Blocks? |
|---|---|---|---|---|
| **A1** | Rendering needs only the TestProject | `render_suite` actually needs `compat_header` + `runtime_header` too | Header signature (confirmed) | **Yes — S2.3** |
| **A2** | compat/runtime headers are obtainable as near-constants per profile | They come from `HarnessGenerator`, which needs Semantic+Program models + `CompilerProfile` | Read `generate_compat/runtime_header` impl + the M9/M10 render call site | **Yes — S2.3** |
| **A3** | dispatch index == `TestProject.cases` order | renderer.h doesn't state it; only the .cpp does | Read `render_suite`; run a harness with `argv[1]` | Correctness, not start |
| **A4** | Orchestrator can reproduce the backend compile command from `BackendConfig` | Command assembly lives privately in `host_backend.cpp`/`gcc_backend.cpp` | Read those .cpp command builders | **Yes — S2.3** |
| **A5** | TestProjects pre-exist with all cases/cuts/stub_sigs | Stage 2 treats them as inputs | Confirm the upstream producer; state scope | Input contract, not start |
| **A6** | role/stub_decisions map onto existing render inputs | RDL2 was analysis-only; generation never consumed them | Field-map spike vs `TestProject`/renderer; if absent → escalate engine gap | **Yes — S2.1** |
| **A7** | a Core hashing utility exists | not verified | grep Core | Minor |
| **A8** | a single-index run prints a parseable summary | `parse_test_summary` expects `CDI_TESTS total=N passed=M` | run harness `argv[1]=0` | Correctness, not start |
| **A9** | Orchestrator work_dir won't collide with host backend's TEMP scratch | `HostMsvcBackend` uses its own TEMP scratch when work empty | define explicit derived-dir layout | Minor/DX |
| **A10** | no concurrent builds of one environment | not addressed | define single-thread or lock | Minor now |

The two **blocking** roots are A1/A2 (render needs headers of non-trivial provenance) and A4/A6 (compile
command + role/stub mapping live in engine internals). All are **field/command verification**, none
architectural.

---

## Deliverable 3 — Diagnostics recommendations (lightweight, additive)

Reuse the pattern already in `BackendManager` (`log()` returns `vector<string>`). Thread a single
`BuildTrace` sink through the facade; each stage appends structured, greppable lines. Priority order by
debugging value:

1. **Compile command + exit code + path to the saved harness source + compile-log path** on any build
   failure — this is the single biggest time-saver; a failed build must be reproducible by hand.
2. **BuildSignature dump** (code_hash + the canonical inputs that produced it) — to explain
   rebuild-vs-cache decisions.
3. **Cache hit/miss** with the signature — to prove "run only TC004" didn't rebuild.
4. **Association trace** (which TestProject bound to which Unit; unmatched units/projects).
5. **RenderRequest summary** (per UUT: #cases, #stubs, CUT).
6. **dispatch_map dump** (identity → index).
7. **Per-test outcome + duration_ms** (reuse `ExecutionResult` fields).

Keep it a pure sink (no control flow); off by default, enabled by a flag/env — no pipeline change.

---

## Deliverable 4 — API review

- **RenderRequest** — *incomplete.* Must carry (or reference) the `compat_header`/`runtime_header` bundle,
  or the facade must pair each request with them. Add a `HeaderBundle{compat, runtime}` (per profile) as an
  explicit input. Otherwise cohesive.
- **BuildSignature / DataFingerprint** — good; keep them **two separate structs** (never conflate code vs
  data axis). Already carry toolchain id/version + generator version.
- **BuildArtifact** — *pin the struct now:* `{exe_path, signature, dispatch_map, work_dir, logs}`. S2.4 and
  S2.5 both depend on this shape; freeze it as a contract before those milestones.
- **RunReport** — define `{build_status, vector<TestOutcome>, coverage(optional/empty), logs}` explicitly;
  make the coverage field present-but-empty now.
- **Selection** — `all()/one(id)/subset(ids)` is cohesive and is the exact CBT/groups seam. Keep.
- **IHarnessCompiler** — good extension seam; fix its contract as `(harness_source, BackendConfig,
  work_dir) → Result<{exe_path, logs}>` so a future engine build→handle API is a drop-in.
- **Naming collision (DX-critical):** `cdi::build` "compiler **profile**" (Stage-1 strings like
  `"gcc-host"`) vs the engine's `profile::CompilerProfile` (the TASKING frontend profile that drives
  compat headers) are **different concepts with the same word.** A new engineer *will* conflate them.
  Rename the build-side concept to **"toolchain profile"** in `cdi::build` (naming only, no architecture).
- Unify **BuildResult/BuildArtifact** wording (the plan uses both) into a single `Result<BuildArtifact>`
  with a `BuildFailure` error payload.

All structs are value types with room to add roadmap fields (rich stubs, coverage) without breaking
compatibility — good.

---

## Deliverable 5 — Recommended implementation order

1. **S2.0 (new, tiny) — Contract headers first.** Define the data structs (`RenderRequest` +
   `HeaderBundle`, `BuildSignature`/`DataFingerprint`, `BuildArtifact` + `DispatchMap`, `TestOutcome`,
   `RunReport`, `Selection`, `IHarnessCompiler`) as headers with no logic. Freezes the contracts so S2.3/
   S2.4/S2.5 develop in parallel against them.
2. **Spikes in parallel (read-only, non-blocking to start):** (a) compat/runtime provenance [A1/A2],
   (b) role/stub → render-input mapping [A6], (c) compile-command shape [A4], (d) dispatch order [A3] +
   single-test summary [A8].
3. **S2.1 + S2.2 now** — pure, deterministic, fully unit-testable **before any toolchain**. Start today.
4. **S2.4 + S2.5 against the S2.0 contracts, in parallel** — unit-test the cache with a stub build thunk,
   and dispatch/execution against a **prebuilt fixture exe** (no real compile needed yet).
5. **S2.3** — after spikes (a)(c) close; the only milestone gated on the blocking specs.
6. **S2.6** — integrate end-to-end last.

**Unit-before-integration is fully achievable:** S2.1, S2.2, S2.4 (stub thunk), S2.5 (fixture exe) all
unit-test without a real build. Integration (real render→compile→run) lands only at S2.3/S2.6. This front-
loads the low-risk, high-coverage work and isolates the toolchain-dependent risk to one milestone.

---

## Deliverable 6 — Final decision: **CONDITIONAL GO**

Not a clean GO: S2.3's render step has an **omitted required input** (`compat_header`/`runtime_header`)
whose provenance pulls in the Semantic/Program models + `CompilerProfile` — a real specification gap, not
mere field verification. Not NO GO: there is **no architectural or design blocker**; every gap is a
bounded, non-architectural verification, and half the plan (S2.0/S2.1/S2.2) can start immediately.

**Blocking specifications to close before S2.3 wiring (short, non-architectural):**
1. **Specify compat/runtime-header provenance** for `render_suite` — reuse the existing M9/M10 render path;
   add a `HeaderBundle` input to `RenderRequest`/S2.3. *(A1/A2)*
2. **Confirm the role/stub_decisions → TestProject/render-input mapping** — if no engine input carries it,
   escalate as an engine gap (do not fabricate a workaround, do not modify the Engine). *(A6)*
3. **Validate the exact compile+link command** from `BackendConfig` for host-msvc (vcvars) and gcc, and
   define the derived work-dir / exe / log layout. *(A4, S2.3 FS layout)*

**Non-blocking validations (close within their milestone):** dispatch-order + single-test summary [A3/A8],
Core hash utility [A7], cache medium/eviction/concurrency [A10], work-dir collision [A9], naming rename
(toolchain profile), BuildArtifact/RunReport struct pinning.

**May begin immediately:** S2.0 contract headers, S2.1, S2.2, and all four read-only spikes.

**Recommendation:** start S2.0 + S2.1 + S2.2 and the spikes today; close the three blocking specs (all
small); then proceed to S2.3 → S2.4/S2.5 → S2.6. With those three items resolved, Stage 2 is fully
implementation-ready and the architecture can be frozen.
