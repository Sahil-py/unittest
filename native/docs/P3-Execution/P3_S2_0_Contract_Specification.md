# P3 — S2.0 Contract Specification

**Specification only. No code.** Specifies every S2.0 contract in `cdi::build` in enough detail to
implement without further design decisions. S2.0 is **contracts only**: value-type DTOs + two interfaces.
**No behaviour, no compiler, no filesystem, no Engine execution.** Frozen by ADR-028; this document does
not reopen it.

**Cross-cutting rules (apply to every type below unless stated otherwise):**
- **Namespace** `cdi::build`. **Header-only** (S2.0 ships no `.cpp`).
- **Serialization: NONE.** Every S2.0 type is **derived/transient**. Only Product `TestEnvironment` and
  Engine `TestProject` persist (both pre-existing). No S2.0 type gains `to_json`/`from_json`.
- **Value semantics:** DTOs are copyable + movable (compiler-defaulted) unless noted; equality
  `= default` where a meaningful value identity exists.
- **Immutability:** DTOs are **immutable after construction** in normal use (populated by a producer, then
  read) → freely shareable as `const`. The two exceptions (`BuildTrace`, `IHarnessCompiler` impls) are
  called out.
- **Const-correctness:** all accessors `const`; all query helpers `[[nodiscard]]`.

---

## 1. Contract specifications

### 1.1 `TestIdentity` — the stable test-case key
- **Purpose.** The single identity used everywhere (dispatch, outcomes, selection). Never the compiled-in
  index. Frozen identity = `(source_unit, cut, name)`.
- **Ownership.** Created by S2.1 (from `TestProject`/`TestCase`); consumed by DispatchMap, TestOutcome,
  Selection, facade. No owner — a pure value.
- **Lifetime.** Temporary value; copied freely.
- **Data members.**
  | field | type | meaning | invariant |
  |---|---|---|---|
  | `source_unit` | `std::string` | the `.c` TU (== `TestProject.source_unit`) | non-empty |
  | `cut` | `std::string` | function-under-test (== `TestCase.cut`) | non-empty |
  | `name` | `std::string` | test-case name (== `TestCase.name`) | non-empty within a (source_unit,cut) |
- **Public interface.** Aggregate; `operator==`/`operator<=>` `= default` (ordering enables use as a
  `std::map` key). Provide `struct Hash { std::size_t operator()(const TestIdentity&) const; }` combining
  the three fields (FNV/`core` hash) for `unordered_map`/`unordered_set`.
- **Relationships.** Referenced by `DispatchMap`, `TestOutcome`, `Selection`. Depends on: std only.
  **Allowed includes:** `<string>`, `<compare>`. **Forbidden:** any engine/product header (keep it a leaf).
- **Thread safety.** Immutable value → thread-safe to share.
- **Error handling.** Empty-field is invalid; producers (S2.1) guarantee non-empty; the type itself does
  not validate (a plain aggregate).
- **Logging.** Rendered as `source_unit::cut::name` in traces (a free `to_string(const TestIdentity&)`).
- **Future extensibility.** CBT/Groups/Suites/History all address tests by this identity — no field
  changes needed; a suite is a set of these.

### 1.2 `Selection` — which tests to run
- **Purpose.** Injectable set of `TestIdentity` for execution (the CBT/groups seam). Frozen shape.
- **Ownership.** Created by the caller/facade; consumed by S2.5 dispatch.
- **Lifetime.** Temporary.
- **Data members.**
  | field | type | meaning | invariant |
  |---|---|---|---|
  | `kind` | `enum class Kind { All, One, Subset }` | selection mode | — |
  | `ids` | `std::vector<TestIdentity>` | targets (empty when `All`) | non-empty when `One`/`Subset`; `One` ⇒ size==1 |
- **Public interface.** Static factories `Selection::all()`, `Selection::one(TestIdentity)`,
  `Selection::subset(std::vector<TestIdentity>)`. `[[nodiscard]] bool matches_all() const`. Copy/move
  defaulted. Equality `= default`.
- **Relationships.** Depends on `test_identity.h`. Consumed by `run_report`/dispatch. **Forbidden:** engine
  headers.
- **Thread safety.** Immutable value.
- **Error handling.** Factories enforce the `One`⇒size==1 invariant (an `assert`/precondition; no runtime
  I/O).
- **Logging.** Trace as `all` / `one(id)` / `subset(N)`.
- **Future extensibility.** A **Group/Suite** is a named `Selection`; **CBT** produces a `subset(...)` from
  change+RDL facts. No interface change.

### 1.3 `HeaderBundle` — compiler-specific harness headers
- **Purpose.** Carries `{compat, runtime}` produced once per engine **frontend** `CompilerProfile`
  (+coverage). Consumed by `render_suite`.
- **Ownership.** Produced by S2.3 (`make_header_bundle`); owned by the build flow; cached per
  `(frontend profile, coverage flag)`.
- **Lifetime.** Cached (per frontend profile); recomputed only when the profile or coverage flag changes.
- **Data members.**
  | field | type | meaning | invariant |
  |---|---|---|---|
  | `compat` | `std::string` | TASKING-neutralising header (profile-driven) | non-empty after production |
  | `runtime` | `std::string` | stub/observation/reporting runtime (+ coverage runtime if enabled) | non-empty after production |
- **Public interface.** Aggregate; copy/move defaulted; equality `= default` (used to detect cache reuse).
- **Relationships.** Depends on std only. Consumed by S2.3 render. **Forbidden:** must **not** hold a
  profile pointer (it is a produced artifact, not a producer).
- **Thread safety.** Immutable value after production.
- **Error handling.** Emptiness after production signals a generation fault (S2.3 checks; not the DTO).
- **Logging.** Trace lengths only (`compat=%zuB runtime=%zuB`), never the full text.
- **Future extensibility.** Additional coverage kinds change only `runtime` content — no field change.

### 1.4 `BuildSignature` — the code-axis cache key
- **Purpose.** Deterministic identity of a *buildable* environment (code axis only). Cache key for S2.4.
  **Never** includes test-case data.
- **Ownership.** Produced by S2.2; consumed by S2.3/S2.4; embedded in `BuildArtifact`/`RunReport`.
- **Lifetime.** Temporary value (also stored inside a cached artifact).
- **Data members.**
  | field | type | meaning | invariant |
  |---|---|---|---|
  | `code_hash` | `std::uint64_t` | hash of the canonical env definition (units, roles, search_list, defines, compiler config, stub policy) | stable/deterministic; timestamp-free |
  | `toolchain_id` | `std::string` | resolved toolchain profile id (`"gcc-host"`/`"host-msvc"`) | non-empty |
  | `toolchain_version` | `std::string` | compiler `--version`/vcvars marker | may be empty if unknown |
  | `generator_version` | `std::string` | engine generation/renderer version tag | non-empty |
- **Public interface.** Aggregate; `operator==` `= default`; `struct Hash` over all four fields for use as
  an `unordered_map` key.
- **Relationships.** Depends on std + `core` hashing. **Forbidden:** must never reference a `TestCase`,
  `DataFingerprint`, or any test-data type (the axis wall).
- **Thread safety.** Immutable value.
- **Error handling.** Empty `toolchain_id`/`generator_version` is a producer bug (S2.2 guarantees them).
- **Logging.** Trace `code_hash` (hex) + `toolchain_id` + versions.
- **Future extensibility.** **Data-driven harness:** because test data is absent here, a future engine that
  reads data at runtime drops the rebuild with **no signature change**. This is the load-bearing
  forward-compat property.

### 1.5 `DataFingerprint` — the test-data axis (staleness, not build)
- **Purpose.** Detect *result* staleness on a test-data edit, **separate** from the build. Never a cache
  key for the build.
- **Ownership.** Produced by S2.2; consumed by the facade/reporting to decide whether cached *results* are
  stale.
- **Lifetime.** Temporary value.
- **Data members.**
  | field | type | meaning | invariant |
  |---|---|---|---|
  | `per_unit` | `std::vector<std::pair<std::string, std::uint64_t>>` | `source_unit → hash(its TestProject's cases/oracle)` | sorted by source_unit; unique keys |
- **Public interface.** Aggregate; `operator==` `= default`; `[[nodiscard]] std::uint64_t combined() const`
  (fold of entries) for a quick "any data changed" check.
- **Relationships.** Depends on std + `core` hashing. **Kept in a separate header from `BuildSignature`**
  so the two axes are physically un-mergeable (frozen).
- **Thread safety.** Immutable value.
- **Error handling.** None intrinsic.
- **Logging.** Trace `combined()` + entry count.
- **Future extensibility.** Consumed later by CBT (which data changed) without shape change.

### 1.6 `StubOverrideNotice` — surfaced (never silent) unsupported override
- **Purpose.** Records a Product `stub_decisions`/`DontStub` override that generation **cannot** apply
  (the known Engine gap). Surfacing mechanism required by ADR-028.
- **Ownership.** Produced by S2.1; carried on `RenderRequest`; consumed by facade/UI.
- **Lifetime.** Temporary.
- **Data members.** `unit_path:string`, `function:string`, `requested:string` (`"real"`/`"stubbed"`/
  `"DontStub"`), `reason:string` (why unsupported).
- **Public interface.** Aggregate; equality `= default`.
- **Relationships.** std only. **Forbidden:** engine headers.
- **Thread safety.** Immutable value.
- **Error handling.** N/A (it *is* a diagnostic).
- **Logging.** Trace verbatim as `unsupported-override: fn @ unit (requested; reason)`.
- **Future extensibility.** When **Rich SmartStubs** lands, these notices simply stop being produced — no
  shape change.

### 1.7 `RenderRequest` — one harness to render
- **Purpose.** The per-TestProject unit of rendering (association + role/stub mapping already applied).
- **Ownership.** Produced by S2.1 (`assemble_render_requests`); consumed by S2.3.
- **Lifetime.** Temporary; **non-owning** over the TestProject.
- **Data members.**
  | field | type | meaning | invariant |
  |---|---|---|---|
  | `project` | `const testmodel::TestProject*` | the suite to render (non-owning; owned by caller) | non-null |
  | `coverage_enabled` | `bool` | env coverage intent (authoritative) | **must equal** `project->coverage_enabled` |
  | `unsupported` | `std::vector<StubOverrideNotice>` | overrides that couldn't be applied | may be empty |
- **Public interface.** Aggregate; **copyable** (shallow — pointer copy) + movable; equality `= default`
  (pointer identity + flags). `[[nodiscard]] std::string_view source_unit() const` → `project->source_unit`.
- **Relationships.** Depends on `testmodel/test_case.h` (`TestProject`) + `stub_override_notice.h`.
  **Allowed** because `cdi::build` is the composition root (may see Engine types); **Product must not see
  this header.** Direction: build → engine (one-way).
- **Thread safety.** Immutable view; safe to read concurrently **iff** the pointed-to `TestProject`
  outlives it (caller guarantee).
- **Error handling.** Null `project` is a producer bug; the coverage-equality invariant is checked in S2.1,
  not the DTO.
- **Logging.** Trace `source_unit`, `#cuts`, `#cases`, `coverage`, `#unsupported`.
- **Future extensibility.** **Rich SmartStubs** adds explicit stub-policy inputs *upstream* (S2.1) → at
  most `unsupported` shrinks; no field removed. HeaderBundle deliberately **not** here (it is env-level;
  see Interface Review §I-2).

### 1.8 `CompiledExe` — output of a compile step
- **Purpose.** The result of `IHarnessCompiler::compile`.
- **Ownership.** Produced by an `IHarnessCompiler` impl; consumed by S2.3 to populate `BuildArtifact`.
- **Lifetime.** Temporary (folded into a cached `BuildArtifact`).
- **Data members.** `exe_path:string` (built executable/object), `compile_log:string`,
  `host_executes:bool` (false for cross-gcc object-only).
- **Public interface.** Aggregate; move-friendly; no equality needed.
- **Relationships.** std only.
- **Thread safety.** Immutable value.
- **Error handling.** Failure is conveyed by `Result<CompiledExe>` (error = `BuildFailure`), not by an
  empty path.
- **Logging.** Trace `exe_path` + log size.
- **Future extensibility.** A future engine build→handle API returns the same shape.

### 1.9 `IHarnessCompiler` — the compile seam (interface)
- **Purpose.** Hide toolchain specifics; the extension point for a future engine build→handle API.
- **Ownership.** Impl created by S2.3 (per toolchain); used via pointer/reference; **not** a DTO.
- **Lifetime.** Thread-confined; created and used within one build.
- **Data members.** None (interface).
- **Public interface.**
  `virtual ~IHarnessCompiler() = default;`
  `[[nodiscard]] virtual core::Result<CompiledExe> compile(const std::string& harness_source, const cdi::execution::BackendConfig& cfg, std::string_view work_dir) = 0;`
  `[[nodiscard]] virtual std::string id() const = 0;` (`"msvc"`/`"gcc-host"`/`"gcc-cross"`).
  Non-copyable (interface). Impls: `MsvcHarnessCompiler`, `GccHarnessCompiler` (land in S2.3, **not**
  S2.0).
- **Relationships.** Depends on `compiled_exe.h`, `execution/execution_config.h` (`BackendConfig`),
  `core/expected.h`. Consumed by S2.3.
- **Thread safety.** Impls are **thread-confined** (own a work dir); the interface makes no concurrency
  guarantee.
- **Error handling.** All failure via `core::Result` + `BuildFailure`; no exceptions, no partial state.
- **Logging.** Impls append the exact compile command + exit to `BuildTrace` (passed by the caller, not
  stored on the interface).
- **Future extensibility.** **Data-driven harness** / engine build→handle: a new impl satisfies the same
  signature; callers unchanged.

### 1.10 `BuildFailure` — the build-error payload (a.k.a. "BuildError")
- **Purpose.** Structured build failure. This *is* the "BuildError" concept — **no separate `BuildError`
  type** (see Interface Review §I-1).
- **Ownership.** Produced by S2.3/compiler; carried in `core::Result` and in `RunReport.build_status`.
- **Lifetime.** Temporary.
- **Data members.** `stage: enum class Stage { Config, Render, Compile, Link }`, `message:string`,
  `log:string` (compile/render log).
- **Public interface.** Aggregate; move-friendly; `[[nodiscard]] const char* stage_name() const`.
- **Relationships.** std only.
- **Thread safety.** Immutable value.
- **Error handling.** It *is* the error; `Config` reuses the Stage-1 CDI-CONFIG-0013 meaning.
- **Logging.** Trace `stage` + `message` + log size.
- **Future extensibility.** New stages appended to the enum additively.

### 1.11 `DispatchMap` — identity ↔ harness index
- **Purpose.** Map a stable `TestIdentity` to the harness's `argv[1]` index (render order). Derived at
  build time, **never persisted**.
- **Ownership.** Produced by S2.3 (from render order); embedded in `BuildArtifact`; consumed by S2.5.
- **Lifetime.** Lives with its `BuildArtifact`.
- **Data members.** `ordered: std::vector<TestIdentity>` where `ordered[i]` is the identity of harness
  index `i` (index == render/`cases` order). Invariant: matches the emitted harness exactly; identities
  unique.
- **Public interface.** `[[nodiscard]] std::optional<int> index_of(const TestIdentity&) const`;
  `[[nodiscard]] std::size_t size() const`; `[[nodiscard]] const TestIdentity& at(int) const`.
  Copy/move defaulted.
- **Relationships.** Depends on `test_identity.h`. **Forbidden:** must not expose the raw index outside the
  Orchestrator (addressing stays identity-based).
- **Thread safety.** Immutable after construction.
- **Error handling.** `index_of` returns `nullopt` for an unknown identity (S2.5 turns that into an
  isolated per-identity error outcome).
- **Logging.** Trace `size` + optionally the identity→index list at verbose level.
- **Future extensibility.** Rebuilt each build → stays correct as tests are added/removed; CBT selects a
  subset of these identities.

### 1.12 `BuildArtifact` — the cached built harness
- **Purpose.** The compiled executable + everything needed to run it by identity. Derived; one per
  environment; **never persisted**.
- **Ownership.** Produced by S2.3; **owned by the S2.4 cache**; handed out via `BuildArtifactHandle`.
- **Lifetime.** **Cached** (session/derived); invalidated when its `BuildSignature` changes.
- **Data members.**
  | field | type | meaning | invariant |
  |---|---|---|---|
  | `signature` | `BuildSignature` | the code-axis key it was built for | matches the cache key |
  | `exe_path` | `std::string` | built executable (host) or object (cross) | non-empty; file exists at build time |
  | `dispatch_map` | `DispatchMap` | identity→index for this exe | size == harness test count |
  | `work_dir` | `std::string` | per-signature working dir | non-empty; machine-local/derived |
  | `host_executes` | `bool` | whether the exe runs on this host | false ⇒ build-only (cross) |
  | `logs` | `std::string` | compile log (diagnostics) | may be empty on success |
- **Public interface.** Move-friendly; **not** cheaply copyable in intent (represents an on-disk artifact)
  — copy allowed but discouraged; the cache stores it in `std::shared_ptr<const BuildArtifact>`. Accessors
  `const`. No equality (identity is its `signature`).
- **Relationships.** Depends on `build_signature.h`, `dispatch_map.h`. **Forbidden:** no `TestCase`/data.
- **Thread safety.** Immutable after construction → safe to share as `shared_ptr<const>`.
- **Error handling.** A missing `exe_path` at run time ⇒ S2.4 treats it as a cache miss (rebuild).
- **Logging.** Trace `signature`, `exe_path`, `host_executes`, `dispatch_map.size`.
- **Future extensibility.** **Data-driven harness** keeps this shape (still one exe per env); CBT reuses it
  across selections unchanged.

### 1.13 `BuildArtifactHandle` — a safe reference to a cached artifact
- **Purpose.** Hand a built artifact to execution without transferring ownership or risking a dangling
  pointer.
- **Ownership.** Minted by S2.4 from a cache entry; held by callers/facade.
- **Lifetime.** As long as any handle lives, the artifact lives (shared ownership of an immutable object).
- **Data members.** `std::shared_ptr<const BuildArtifact> artifact`.
- **Public interface.** `[[nodiscard]] const BuildArtifact& get() const` (precondition: valid);
  `[[nodiscard]] bool valid() const`; copyable + movable (cheap).
- **Relationships.** Depends on `build_artifact.h`.
- **Thread safety.** Copyable across threads (shared_ptr to immutable data).
- **Error handling.** `valid()` guards use; `get()` on an invalid handle is a precondition violation.
- **Logging.** Trace the underlying `signature` when dereferenced.
- **Future extensibility.** Backend-agnostic — unaffected by roadmap items.

### 1.14 `TestOutcome` — one test's result
- **Purpose.** Result of running one identity. Folds toward `TestCase.history` later (Stage 2 returns it;
  persistence is a later concern).
- **Ownership.** Produced by S2.5; aggregated into `RunReport`.
- **Lifetime.** Temporary.
- **Data members.**
  | field | type | meaning | invariant |
  |---|---|---|---|
  | `identity` | `TestIdentity` | which test | valid |
  | `status` | `cdi::testmodel::ExecStatus` | **reused** engine enum (Ok/Crash/Timeout/…) | — |
  | `passed` | `bool` | oracle/summary pass | meaningful only when `status==Ok` |
  | `duration_ms` | `long long` | wall time | ≥ 0 |
  | `log` | `std::string` | per-test stdout/detail | may be empty |
- **Public interface.** Aggregate; equality `= default`.
- **Relationships.** Depends on `test_identity.h` + `testmodel/execution_backend.h` (for `ExecStatus`).
  **Reuses** the engine enum — no parallel status enum (Interface Review §I-1).
- **Thread safety.** Immutable value.
- **Error handling.** Execution errors are represented *here* (via `status`) — there is **no separate
  `ExecutionError` type**.
- **Logging.** Trace `identity status passed duration_ms`.
- **Future extensibility.** **History** appends these (with a future `run_id`) — additive.

### 1.15 `RunReport` — one build+run aggregate
- **Purpose.** The facade's return: build status + per-test outcomes + a coverage hook.
- **Ownership.** Produced by S2.6; consumed by app/UI/reporting.
- **Lifetime.** Temporary.
- **Data members.**
  | field | type | meaning | invariant |
  |---|---|---|---|
  | `signature` | `BuildSignature` | what was built | set |
  | `build_status` | `std::optional<BuildFailure>` | empty ⇒ build OK | if set, `outcomes` empty (build short-circuits) |
  | `outcomes` | `std::vector<TestOutcome>` | per-test results | one per executed identity |
  | `coverage` | `std::optional<CoverageSummary>` | **empty in Stage 2** (hook) | present-but-empty |
  | `trace` | `std::vector<std::string>` | BuildTrace lines (if enabled) | may be empty |
- **`CoverageSummary`** (placeholder value type, empty for now): `{ /* reserved */ }` — defined so the hook
  exists without a later shape break.
- **Public interface.** Aggregate; `[[nodiscard]] bool built() const { return !build_status; }`;
  `[[nodiscard]] std::size_t passed() const`. Move-friendly.
- **Relationships.** Depends on `build_signature.h`, `build_failure.h`, `test_outcome.h`.
- **Thread safety.** Immutable after production.
- **Error handling.** Build failure ⇒ `build_status` set + `outcomes` empty (the frozen short-circuit).
- **Logging.** Trace summary line `built=… passed=N/M`.
- **Future extensibility.** **Additional coverage** fills `coverage`; **Groups/Suites** produce many
  `RunReport`s; **History** consumes `outcomes` — all additive.

### 1.16 `BuildTrace` — diagnostics sink
- **Purpose.** Uniform, optional, greppable trace across the pipeline (mirrors `BackendManager::log()`).
- **Ownership.** Created by the facade/caller; passed by reference into stages; read after.
- **Lifetime.** Thread-confined to one build/run.
- **Data members.** `std::vector<std::string> lines_`; `bool enabled_`.
- **Public interface.** `void append(std::string_view stage, std::string_view msg)` (no-op when disabled);
  `[[nodiscard]] const std::vector<std::string>& lines() const`; `[[nodiscard]] bool enabled() const`.
  **Move-only** (semantically one sink; discourage accidental copies).
- **Relationships.** std only. Passed (by ref) into S2.1–S2.6.
- **Thread safety.** **Mutable + thread-confined** — one `BuildTrace` per build; not shared across threads.
- **Error handling.** Pure sink; never affects control flow; never throws on append.
- **Logging.** It *is* the log.
- **Future extensibility.** New stages append new tagged lines; no interface change.

---

## 2. Include-dependency diagram (between contracts)

```
                    test_identity.h  (leaf: std only)
                     ▲     ▲     ▲
       selection.h ──┘     │     └── dispatch_map.h ──► build_artifact.h ──► build_artifact_handle.h
                           │                                   ▲
   stub_override_notice.h  │            build_signature.h ─────┘
        ▲                  │                 ▲     ▲
 render_request.h          │   run_report.h ─┘     └─ data_fingerprint.h
   │  (→ testmodel/test_case.h)   │  ▲
   │                              │  └── build_failure.h
 test_outcome.h ─────────────────┘        ▲
   │ (→ testmodel/execution_backend.h)     │
   └────────────────────────────────► run_report.h

 header_bundle.h        (std only)
 compiled_exe.h         (std only)
 harness_compiler.h     → compiled_exe.h, execution/execution_config.h, core/expected.h
 build_trace.h          (std only)
```

**Engine/Product touch-points (one-way, build → {engine, product, core}):**
- `render_request.h` → `testmodel/test_case.h` (TestProject).
- `test_outcome.h` → `testmodel/execution_backend.h` (`ExecStatus`).
- `harness_compiler.h` → `execution/execution_config.h` (`BackendConfig`), `core/expected.h`.
- `build_signature.h` / `data_fingerprint.h` → `core` hashing.
- S2.1 producers (later) → `product/*` (TestEnvironment/Unit/StubDecision) — **not** S2.0 headers.

## 3. Include-dependency rules

1. **`cdi::build` may include** std, `core/`, `product/` (Core-only model), and Engine public headers
   (`testmodel/`, `execution/`, `profile/`, `generation/`, `coverage/`). It is the composition root.
2. **Nothing in Product or the Engine may include a `buildorchestrator/` header.** One-way edge; enforced
   by the existing include-graph lint + a new grep gate.
3. **`test_identity.h`, `selection.h`, `header_bundle.h`, `build_signature.h`, `data_fingerprint.h`,
   `dispatch_map.h`, `build_failure.h`, `compiled_exe.h`, `stub_override_notice.h`, `build_trace.h` are
   std/core-only leaves** — they must **not** include any engine/product header (keeps the DTO core
   engine-free and cheap to compile).
4. **`build_signature.h` and `data_fingerprint.h` stay in separate headers** and neither includes the
   other (the two-axis wall is physical, not just conventional).
5. **No S2.0 header includes another Orchestrator behaviour header** (S2.0 is contracts; there is no
   behaviour to include).

## 4. Namespace organization

- All types in **`cdi::build`**.
- Reused engine symbols keep their namespace: `cdi::testmodel::ExecStatus`, `cdi::execution::BackendConfig`,
  `cdi::core::Result`, `cdi::profile::CompilerProfile`.
- Nested enums live inside their owner (`Selection::Kind`, `BuildFailure::Stage`).
- Free helpers (`to_string(const TestIdentity&)`, `to_string(Selection)`) in `cdi::build`.
- **No** `using namespace` in headers. Hash functors are nested (`TestIdentity::Hash`,
  `BuildSignature::Hash`).

## 5. Folder layout

```
native/BuildOrchestrator/
  include/buildorchestrator/
    test_identity.h          build_signature.h        build_artifact.h
    selection.h              data_fingerprint.h       build_artifact_handle.h
    header_bundle.h          dispatch_map.h           run_report.h
    stub_override_notice.h   build_failure.h          build_trace.h
    render_request.h         test_outcome.h
    compiled_exe.h           harness_compiler.h
    (Stage 1, unchanged: compiler_profile.h, build_config.h)
  src/                        # EMPTY in S2.0 (behaviour lands S2.1+)
```
Tests: `NativeTests/src/test_p3_s2_contracts.cpp` (tag `p3`), registered via `run_p3_s2_tests()` in
`main.cpp`; `NativeTests.vcxproj` updated. `Directory.Build.props` already exposes
`BuildOrchestrator/include` (Stage 1). **No** aggregate umbrella header (avoid a compile-coupling hub).

---

## Interface Review

- **§I-1 — Collapse redundant error types.** The backlog listed `BuildError` *and* `ExecutionError`.
  **Decision:** `BuildFailure` **is** the build error (drop `BuildError` as a separate type); execution
  errors are `TestOutcome.status` (`cdi::testmodel::ExecStatus`) — **drop `ExecutionError`**. Reusing the
  engine enum avoids a parallel status vocabulary that would drift.
- **§I-2 — `HeaderBundle` is env-level, not per-request.** Keeping it out of `RenderRequest` removes a
  field duplicated across every request; the build flow passes one `HeaderBundle` alongside the request
  span.
- **§I-3 — `coverage_enabled` duplication.** `RenderRequest.coverage_enabled` overlaps
  `TestProject.coverage_enabled`. **Decision:** keep it on `RenderRequest` as the authoritative env intent,
  with the **invariant** that it equals `project->coverage_enabled` (S2.1 asserts). Not removed, because
  the request should be self-describing without dereferencing the engine model.
- **§I-4 — Single identity type.** All addressing uses `TestIdentity`; no ad-hoc tuples/indices leak into
  public surfaces (`DispatchMap` hides the index). Prevents the unstable-index mistake ADR-028 forbids.
- **§I-5 — Two-axis separation is structural.** `BuildSignature` vs `DataFingerprint` are separate headers
  that never reference each other — a missing-invariant risk (accidental conflation) closed by construction.
- **§I-6 — Naming.** Use **`toolchain_id`** (not "profile") inside `BuildSignature` to avoid the
  frontend-`CompilerProfile` collision (ADR-028). `HeaderBundle` is the produced artifact; the *producer*
  is `make_header_bundle` (S2.3) — the DTO holds no profile pointer.
- **§I-7 — No speculative abstractions.** No `IBuildCache`/`IExecutor` interfaces in S2.0; only
  `IHarnessCompiler` (justified: the data-driven/engine-build→handle seam). `BuildArtifactHandle` uses
  `shared_ptr<const>` rather than a bespoke handle registry.

No architectural change recommended; all items above are field/naming/placement refinements that improve
implementation clarity.

---

## Definition of Done — S2.0

✓ All 16 contract headers exist under `buildorchestrator/` in `cdi::build`, header-only.
✓ **No behaviour:** only trivial inline ctors, factories, predicates, accessors, hash functors,
  `to_string`. No FS, no compiler, no Engine *execution*, no rendering.
✓ Leaf DTO headers (§3.3) include **std/core only**; only `render_request.h`, `test_outcome.h`,
  `harness_compiler.h` reach into engine public headers, per §2.
✓ `BuildSignature` and `DataFingerprint` are separate headers, neither including the other.
✓ Reuse `cdi::testmodel::ExecStatus`; **no** `BuildError`/`ExecutionError` types exist.
✓ Equality/factories/hash behave: unit tests in `test_p3_s2_contracts.cpp` cover value equality,
  `Selection` factories + `One`⇒size-1, `TestIdentity`/`BuildSignature` hashing, `DispatchMap.index_of`
  hit/miss (against a hand-built map), `Selection::matches_all`, `RunReport.built()` short-circuit shape.
✓ No S2.0 type is serializable (grep: no `to_json`/`from_json` on these types).
✓ Product/Engine include **no** `buildorchestrator/` header (grep gate) — one-way edge intact.
✓ Empty-behaviour compile check: headers compile standalone (each included alone in a TU).
✓ `p3` suite builds and runs; **full regression gate green** (baseline 3903 + new S2.0 assertions, 0
  failures).

**Sufficiency:** every type's fields, ownership, lifetime, thread-safety, includes, and extensibility are
fixed above — implementation of S2.0 requires no further design decision.
