# P2 — Implementation Survey (final planning artifact)

**Status: planning only. No code.** Determines exactly how P2 (per-environment build & coverage
configuration) is implemented in the existing codebase. Conforms to the frozen inputs; contradicts none.
Every reuse/extend/new conclusion references real source read for this survey.

**Method.** The P0/P1 Product module and the engine's build/coverage infrastructure were read:
`test_environment.{h}`, `test_environment_store.cpp`, `test_environment_validation.cpp`,
`Execution/include/execution/execution_config.h` (M17 `BackendConfig`/`ExecutionConfig`),
`Execution/.../backend_manager.h`, `Coverage/include/coverage/*`, and the `CDI_HOST_GCC` /
`ITranslationUnitProvider` seam.

**Headline.** P2 is a **small, additive** milestone. It reuses P0/P1's model/persistence/validation
patterns wholesale (the exact recipe P1 Stage 2 used for `stub_decisions`), needs **no session change**
and **no engine change**, and adds no adapter — the build orchestrator that consumes the config is P3.

---

## 1. Codebase Survey (P2-relevant subsystems)

| Subsystem | Location | Responsibility | Reuse verdict |
|---|---|---|---|
| **Product model** | `Product/include/product/test_environment.h` (`cdi::product`) | `TestEnvironment` value struct, defaulted `==` | **Extend** (+`compiler`, +`coverage`) |
| **Product persistence** | `Product/src/test_environment_store.cpp` | `build_doc` (l.44), `is_known_key` (l.37), lenient `deserialize` (stub_decisions block l.157), preserve-unknown extras | **Extend** (mirror the `stub_decisions` recipe) |
| **Product validation** | `Product/src/test_environment_validation.cpp` | Tier-1 `validate(env,sink)`, `CDI-CONFIG-00NN` codes (0001–0012, 0020–0022) | **Extend** (+0013–0016) |
| **Product lifecycle** | `Product/.../environment_session.{h,cpp}` | create/load/save/reload/clone, snapshot dirty, extras threading | **Reuse unchanged** (value-carried) |
| **Value-domain pattern** | `Product/include/product/unit_role.h`, `stub_decision.h` | string constants + `is_valid_*` predicates (forward-compat) | **Reuse pattern** for coverage kinds / dialect |
| **Core JSON / diagnostics / result** | `Core/include/core/{json,diagnostic,expected}.h` | serialization, `DiagnosticSink`, `Result/Status` | **Reuse unchanged** |
| **M17 execution config** | `Execution/include/execution/execution_config.h` (`cdi::execution`) | `BackendConfig{compiler_path, extra_flags, vcvars_path, working_dir}`, `ExecutionConfig`, `BackendDescriptor` | **Reference only** (engine-side; the P3 target of translation) |
| **M17 backend manager** | `Execution/.../backend_manager.h`, `gcc_backend.h`, `tasking_backend.h` | selects/runs a backend | **Reference only** (P3 consumes) |
| **M13 coverage** | `Coverage/include/coverage/{coverage_model,instrumentor}.h` | coverage kinds (Statement/Branch/Decision/Condition/MC-DC), instrumentation | **Reference only** (P3 consumes; supplies the kind domain) |
| **Global compiler seam** | `Engine/.../translation_unit_provider.h`, `CDI_HOST_GCC` | ambient compiler selection | **Reference only** (what P2 config supersedes at build, P3) |

**Survey conclusion.** Everything P2 *persists and validates* is a straight reuse of the P0/P1 Product
patterns. Everything P2 *configures* (backends, coverage, toolchain) already exists engine-side and is
consumed later (P3). No new engine capability, no new Product mechanism.

---

## 2. Design → Code Mapping

| P2 concept (Technical Design) | Status | Justification |
|---|---|---|
| `TestEnvironment.compiler` / `.coverage` fields | **Needs extension** | additive fields on the existing struct; `==`/dirty extend automatically |
| `CompilerConfiguration` + `TargetModel` | **New (Product-owned)** | *equivalent exists but is unusable* — see §4 (`cdi::execution::BackendConfig`) |
| `CoverageConfiguration` + coverage-kind domain | **New (Product-owned)** | M13 has the kinds as engine enums; Product needs a portable, validated string domain |
| Compiler/coverage serialize+parse | **Needs extension** | mirror the `stub_decisions` add to `build_doc`/`is_known_key`/`deserialize` |
| Tier-1 rules 0013–0016 | **Needs extension** | additive codes on `validate(env,sink)` |
| Machine-local toolchain resolution | **Reference / P3** | maps `profile` → `BackendConfig.compiler_path` at build time (§6) |
| Build orchestrator (config → engine) | **P3, out of P2** | data-oriented seam; not built in P2 |

---

## 3. File Impact Analysis

### 3.1 Existing files — additive, backward-compatible modifications

| File | Why | Size | Risk |
|---|---|---|---|
| `Product/include/product/test_environment.h` | add `compiler`/`coverage` fields + includes | small | **Low** — additive; defaulted `==` covers them |
| `Product/src/test_environment_store.cpp` | `build_doc` emits `compiler`/`coverage`; `is_known_key` += both; `deserialize` reads both | medium | **Low–Med** — **must add to `is_known_key` in the same change** (else double-write vs extras) |
| `Product/src/test_environment_validation.cpp` | Tier-1 rules 0013–0016 (+ include the new headers) | small–med | **Low** |
| `Product/Product.vcxproj` | add the two new headers | trivial | Low |
| `NativeTests/NativeTests.vcxproj` + `src/main.cpp` | new P2 test files + `p2` tag | trivial | Low |

**No session, no engine, no adapter change.**

### 3.2 New files

| New file | Why necessary |
|---|---|
| `Product/include/product/compiler_config.h` | `CompilerConfiguration` + `TargetModel` value types (portable: profile name/flags/target, **no path**) |
| `Product/include/product/coverage_config.h` | `CoverageConfiguration` + coverage-kind constants + `is_valid_coverage_kind` |
| `NativeTests/src/test_p2_compiler.cpp` | compiler-config model/persistence/validation tests |
| `NativeTests/src/test_p2_coverage.cpp` | coverage-config model/persistence/validation tests |

New files kept minimal: two value-type headers (no `.cpp` — pure data + predicates, like `unit_role.h`/
`stub_decision.h`) + two test files.

---

## 4. Reuse Analysis

| Capability | Verdict | Basis |
|---|---|---|
| JSON serialize/parse, deterministic output | **Reuse unchanged** | `core::json`; `build_doc` fixed order |
| Diagnostics surface | **Reuse unchanged** | `core::DiagnosticSink`, `Category::Configuration` |
| Lifecycle (save/load/reload/clone/dirty) | **Reuse unchanged** | value-carried; the P1 Stage-2 result repeats |
| Preserve-unknown | **Reuse unchanged** | extras mechanism intact; add keys to `is_known_key` |
| Value-domain pattern (kinds/switches as validated strings) | **Reuse pattern** | `unit_role.h`/`stub_decision.h` templates |
| Model/store/validation | **Reuse with extension** | additive fields/keys/rules |
| `CompilerConfiguration` type | **New implementation** | **JUSTIFIED (rule 4):** the closest equivalent is `cdi::execution::BackendConfig`, but (a) it is an **engine** type (`cdi::execution`) Product may not reference, and (b) it holds `compiler_path` + `vcvars_path` — **machine-local toolchain paths P2 must NOT persist**. Product needs its own portable type (profile name, flags, target). |
| `CoverageConfiguration` type | **New implementation** | **JUSTIFIED (rule 4):** M13 defines the kinds as engine enums (`cdi::coverage`), unreferenceable by Product; Product needs a portable, validated string domain + exclusions list. |
| Build orchestrator / toolchain resolver | **New — but P3, not P2** | out of scope here |

---

## 5. Product ↔ Engine Build Boundary

**Verdict: the boundary is data, and P2 only defines the data side.** `CompilerConfiguration` /
`CoverageConfiguration` are Product-owned persisted intent. The engine's `cdi::execution::BackendConfig`
+ `BackendManager` (M17) and `cdi::coverage` instrumentor (M13) are the consumers — reached **later (P3)**
by an out-of-Product build orchestrator that reads the Product config and produces a `BackendConfig` +
coverage selection.

**The concrete translation (for P3 to honour; P2 does not implement it):**

| Product intent (persisted) | Engine runtime (P3) |
|---|---|
| `CompilerConfiguration.profile` (name) | resolved to `BackendConfig.compiler_path` via the machine-local registry (§6) |
| `CompilerConfiguration.flags` | `BackendConfig.extra_flags` |
| `CompilerConfiguration.target` (word sizes/dialect) | backend/compiler flags + type model |
| `CoverageConfiguration.kind` | M13 instrumentor coverage kind |
| `CoverageConfiguration.exclusions` | M13 instrumentation exclusions |

Direction of dependency (unchanged from P1): the orchestrator depends on Product (config types) and the
engine (M17/M13); **Product depends on neither**. Product includes no engine header. This is the P1
analysis-adapter shape, in the build direction — and, like the adapter, it is **not** part of Product.

---

## 6. Machine-local Compiler Resolution Survey

**The engine already models the machine-local part — which is exactly why Product must not.**
`cdi::execution::BackendConfig` carries `compiler_path` ("explicit compiler/toolchain path (else
discovered)") and `vcvars_path`. These are **machine-local, runtime** values:

- **Persisted in Product (portable):** `CompilerConfiguration.profile` (a name), `flags`, `target`.
- **Resolved machine-locally at build time (P3), never persisted:** `profile` → concrete
  `BackendConfig.compiler_path`. The engine backends already **discover** a toolchain when a path is not
  given, so the resolver can (a) look the profile up in a machine-local registry, or (b) let the backend
  discover — either way the path lives in the engine's runtime `BackendConfig`, not the environment.
- **This is what replaces `CDI_HOST_GCC`:** instead of a global env-var selecting one compiler for all
  runs, each environment names its profile and resolution is per-environment (P3). Until P3 wires it, an
  empty-`profile` environment may fall back to the existing global seam (surfaced as the 0013 Warning).

**P2 responsibility (this survey's scope):** ensure the persisted `CompilerConfiguration` schema has
**no path/vcvars field** (so paths cannot leak), and document that resolution is machine-local and
deferred to P3. The resolver itself is P3.

---

## 7. Implementation Order (small, reviewable stages)

P2 is small; two config-shaped stages, each complete (model + persistence + validation + tests), each
building green and single-review-sized.

- **Stage A — CompilerConfiguration.**
  New `compiler_config.h` (`CompilerConfiguration`, `TargetModel`, no path). Extend `TestEnvironment`
  (+`compiler`), `build_doc`/`is_known_key`/`deserialize` (add the `compiler` key), and Tier-1 validation
  (0013 missing/empty compiler → Warning; 0014 malformed). **Tests:** round-trip incl. compiler; P0/P1
  files load (empty compiler); determinism; preserve-unknown intact; **no path in the serialized form**;
  validation severities; dirty tracking; clone/reload.
- **Stage B — CoverageConfiguration.**
  New `coverage_config.h` (`CoverageConfiguration`, kind domain + `is_valid_coverage_kind`). Extend
  `TestEnvironment` (+`coverage`), persistence (add the `coverage` key), and Tier-1 validation (0015
  unknown kind → Warning; 0016 malformed exclusion). **Tests:** round-trip; P0/P1 files load (kind
  `None`); determinism; unknown-kind Warning; exclusions; preserve-unknown intact.

(These MAY be one stage; two keeps each config independently reviewable. No stage touches the session,
the engine, or the adapter.)

**Standing gate:** the full native suite after each stage, with `p0`/`p1` unchanged.

---

## 8. Risks & Mitigations

| Category | Risk | Mitigation |
|---|---|---|
| **Persistence** | Adding `compiler`/`coverage` to `build_doc` without adding to `is_known_key` in the same change → double-written (known + captured as extras). | Add both to `is_known_key` in the same edit; a round-trip test asserts the extras region excludes them. |
| **Architecture** | A toolchain path leaks into the persisted `CompilerConfiguration` (rule 4/7). | The schema has **no path field** by construction; a test asserts no path-shaped value appears in a saved environment; resolution is P3/machine-local (§6). |
| **Architecture** | Product tempted to reuse `cdi::execution::BackendConfig` (pulling the engine in). | Product defines its own portable type; the standing `Product → Core only` check is retained; BackendConfig is referenced only in P3's orchestrator. |
| **Compatibility** | P0/P1 files must still load. | Additive keys + defaults (empty compiler, coverage `None`); backward-compat tests over P0/P1-shape files. |
| **Determinism** | New nested objects (`TargetModel`, exclusions) reorder output. | Fixed key order + ordered lists; determinism tests. |
| **Scope** | Drift into P3 (resolving/building/instrumenting). | This survey scopes P2 = model + persistence + validation; §5/§6 place build/resolution in P3. |
| **Maintainability** | Coverage-kind / profile as strings → no compile-time exhaustiveness. | Deliberate forward-compat choice (consistent with P1 role/state); validation covers unknown values. |

---

## 9. Acceptance Checklist (engineer-facing, ordered as coding proceeds)

**Stage A — CompilerConfiguration**
1. [ ] New `product/compiler_config.h`: `CompilerConfiguration{profile, flags, target}`, `TargetModel`
   (word sizes + dialect switches); **no path/vcvars field**; defaulted `==`.
2. [ ] `TestEnvironment.compiler` added; `==`/dirty cover it automatically.
3. [ ] `build_doc` emits `compiler` (fixed order, after `stub_decisions`); `is_known_key` += `"compiler"`;
   `deserialize` reads it leniently.
4. [ ] Tier-1: 0013 (empty compiler → Warning), 0014 (malformed → Warning).
5. [ ] Tests: round-trip; P0/P1 file loads (empty compiler); determinism; **no path in serialized form**;
   preserve-unknown intact; dirty/clone/reload; validation severities. Full suite green.

**Stage B — CoverageConfiguration**
6. [ ] New `product/coverage_config.h`: `CoverageConfiguration{kind, exclusions}`, kind constants
   (None/Statement/Branch/Decision/Condition/MC-DC/combinations) + `is_valid_coverage_kind`.
7. [ ] `TestEnvironment.coverage` added; persistence extended (`coverage` key + `is_known_key`).
8. [ ] Tier-1: 0015 (unknown kind → Warning), 0016 (malformed exclusion → Warning).
9. [ ] Tests: round-trip; P0/P1 file loads (kind `None`); determinism; unknown-kind Warning; exclusions;
   preserve-unknown intact. Full suite green.

**Global (P2 done — Technical Design §11):** model carries `compiler`/`coverage`; no toolchain path
persisted; deterministic additive persistence with `is_known_key` updated; preserve-unknown intact;
P0/P1 files load; Tier-1 rules 0013–0016 present with correct severities; Tier-2 unchanged; no session/
engine/adapter change; `Product → Core only`; no derived state (paths/artifacts/coverage data) persisted;
full suite green.

---

**This is the final planning artifact.** Implementation may begin at Stage A immediately, gated
stage-by-stage exactly as P0 and P1 were, with the full test suite as the standing regression gate.
