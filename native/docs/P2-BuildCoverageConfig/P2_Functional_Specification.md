# P2 — Per-Environment Build & Coverage Configuration: Functional Specification

**Status: FROZEN once accepted. Functional specification, not implementation.** Defines the
user-visible functionality and the additions to the product object model, persistence, validation, and
workflow for P2. It preserves all frozen architecture (P0/P1), builds only on existing Product and
Engine capabilities, and does not redesign P1. No code, no implementation planning, no architecture
redesign.

**Authority.** Scope is fixed by `../architecture/Future Roadmap.md` **P2** ("Per-Environment Build &
Coverage Configuration"): *bind a CompilerConfiguration into each environment (replacing the global
env-var/profile seam) and make coverage kind a persisted per-environment setting; reuse the M17
execution backends and the M13 coverage engine unchanged.* Anything the roadmap assigns to a later
phase is out of scope here (§10).

**The P2/P3 line (decisive for scope).** P2 delivers **persisted configuration only** — the environment
*fully specifies* how it is built and measured, and that specification travels with it under SCM.
**Actually building, running, instrumenting, and surfacing results/coverage data is P3.** P2 stores and
validates intent; it does not execute.

**Convention.** Every addition is tagged **[NEW]** or **[EXTENSION]**, and each states **why P0/P1
cannot already represent it**.

---

## 1. Scope

### 1.1 In scope (P2, per the roadmap)

- **CompilerConfiguration** — a per-environment, persisted specification of *how this environment is
  built*: which compiler (a portable profile/family reference), per-environment compiler flags, and the
  target model (word sizes, dialect switches). It **replaces reliance on the global `CDI_HOST_GCC`
  env-var / process-global compiler seam** as the authoritative build configuration.
- **CoverageConfiguration** — a per-environment, persisted setting of *what is measured*: the coverage
  kind (None / Statement / Branch / Decision / Condition / MC-DC / combinations) and optional
  instrumentation exclusions.
- **Portability** — the environment becomes self-describing: moving it to another machine or CI
  reproduces the same build and coverage configuration without external/global state.
- **Validation** of the new configuration (Tier-1 structural), including activating the "missing
  compiler" concern that P0 explicitly deferred to P2.

### 1.2 Explicitly OUT of scope (deferred, with the phase that owns each)

| Capability | Owner | Why not P2 |
|---|---|---|
| Actually building, executing, or rebuilding an environment | **P3** | Roadmap P3 ("Execution, Results & Evidence"). P2 specifies the build; it does not perform it. |
| Coverage **data** / measurement results (running instrumentation, collecting coverage) | **P3** | P2 stores the coverage *kind* (intent); producing coverage *data* is runtime evidence (P3). |
| Built / dirty-vs-rebuild-needed status surfaced to the user, reopen-reuses-results | **P3** | Roadmap P3. |
| ExecutionConfiguration (host/target run mode, timeouts, backend run options) | **P3** | Execution options are a run-time concern, distinct from build/measure config. |
| Multi-environment Project + project-level compiler templates | **P5** | Roadmap P5. P2 configuration is strictly per-environment. |
| User code / custom stubs | **P4** | Roadmap P4. |
| DataAPI, optional intelligence overlays | **P6 / P7** | Roadmap. |
| Rendered UI (compiler editor, coverage picker as pixels) | later UI milestone | P2 defines the *functional* interactions; rendering is a UI concern, as with the P1 Dependency View. |

### 1.3 Guiding constraints (inherited, non-negotiable)

1. **Product → Core only.** The new configuration is persisted **intent** owned by Product. When a
   build eventually consumes it (P3), it is passed to the engine **as data** by the composition root —
   Product never calls the engine. No `Product → Engine` edge is introduced.
2. **Intent vs derived.** CompilerConfiguration and CoverageConfiguration are **persisted user intent**.
   Build products (harness, executable, instrumented source, coverage data) are **derived** and are
   **never persisted** in the environment.
3. **Additive persistence + preserve-unknown.** P0/P1 files load unchanged; new keys are additive; the
   Stage-0 preserve-unknown mechanism carries any unknown keys.
4. **Reuse the engine unchanged.** The configuration *parameterizes* the existing M17 execution backends
   and M13 coverage engine. P2 introduces **no new engine algorithm, backend, or coverage kind** — only
   the per-environment selection of what already exists.
5. **Do not redesign P1.** Roles, stub decisions, the facts DTO, the Dependency View, validation tiers,
   and the adapter are unchanged.

---

## 2. User-visible functionality

A P2 user, working on an existing (or new) environment, can now:

1. **Choose the compiler for this environment.** Select a compiler profile/family (e.g. a host GCC, or
   a cross-target TASKING/Infineon profile) from the compiler profiles the engine provides. The choice
   is stored *in the environment*, not taken from an ambient env-var.
2. **Set per-environment build flags and target model.** Add compiler flags and target settings (word
   sizes, dialect switches such as long-long support) specific to this environment.
3. **Choose what is measured.** Pick a coverage kind (None, Statement, Branch, Decision, Condition,
   MC-DC, or a documented combination) and, optionally, exclude files/regions from instrumentation.
4. **Rely on portability.** Save the environment, move it to another machine or CI, reopen it — the
   compiler and coverage configuration are exactly as specified, with no dependence on global state.
   (Provided the referenced compiler profile is installed on that machine; the concrete toolchain
   *location* is resolved machine-locally, so no absolute toolchain path is baked into the SCM'd
   environment.)
5. **See the configuration participate in dirtiness.** Changing the compiler or coverage configuration
   marks the environment dirty (reusing the existing snapshot mechanism); once building exists (P3),
   such a change is what "needs rebuild" means.
6. **See structural validation of the configuration.** An incomplete or malformed compiler/coverage
   configuration surfaces as diagnostics (reusing the existing validation surface).

**What the user still cannot do in P2** (expectations): build, run, see coverage *data*, or review
results. P2 makes an environment *fully build-specifiable and measure-specifiable*; turning that into a
built, run, measured result is P3.

---

## 3. New Product concepts (object model)

Both are **persisted user intent**, stored *in* the TestEnvironment (like `units`, `stub_decisions`).

### 3.1 CompilerConfiguration **[NEW]**

Per-environment build specification. Conceptual shape (representation only; strings/lists, forward-
compatible like P1's role/state):

```
CompilerConfiguration
  profile   : string        # portable reference to a compiler profile/family (e.g. "gcc-host")
  flags     : [string]      # per-environment compiler flags, ordered
  target    : { word sizes / dialect switches (e.g. has_long_long), ... }   # the target type model
```

- **Why P0/P1 cannot already represent it:** P0/P1's `TestEnvironment` has **no compiler field**; the
  build depends on a **process-global `CDI_HOST_GCC` env-var / profile seam** — not per-environment, not
  persisted, not portable. P0's Validation Spec explicitly marked "missing compiler" as *N/A in P0,
  deferred to P2*. This is genuinely new intent.
- **Portability note:** the *selection* (profile + flags + target) is persisted and portable; the
  concrete toolchain path is resolved from the machine-local profile at build time (P3), so paths are
  not hard-coded into the environment. (VectorCAST compiler-template analogue; see
  `../vectorcast-research/Environment Configuration.md`.)
- **Search-list defines are not duplicated here** — preprocessor defines remain in the P0 `SearchList`;
  `CompilerConfiguration` holds compiler flags and the target model.

### 3.2 CoverageConfiguration **[NEW]**

Per-environment measurement specification.

```
CoverageConfiguration
  kind       : string       # None | Statement | Branch | Decision | Condition | MC-DC | combinations
  exclusions : [string]     # optional files/regions excluded from instrumentation
```

- **Why P0/P1 cannot already represent it:** P0/P1 has **no coverage setting**. The M13 coverage engine
  exists but is not selectable per-environment. Default is `None` (backward compatible).
- **Reuse:** `kind` selects among the coverage kinds M13 already supports; P2 adds no new kind.

### 3.3 TestEnvironment gains two optional members **[EXTENSION]**

`TestEnvironment` gains `compiler : CompilerConfiguration` and `coverage : CoverageConfiguration`
(both optional/defaulted). `operator==` and snapshot dirty tracking extend automatically, as they did
for `stub_decisions` — no new lifecycle mechanism.

- **Why P0/P1 cannot already represent it:** the model had no place for build/measure intent; these are
  additive fields, defaulted so P0/P1 environments remain valid.

---

## 4. Engine capabilities (reused, not extended)

P2 introduces **no new engine capability**. It *selects and parameterizes* existing ones:

- **M17 execution backends (Host-MSVC / GCC / TASKING)** — the `CompilerConfiguration.profile` selects
  which backend/toolchain a build (P3) uses, replacing the global env-var selection. No backend changes.
- **M13 coverage engine** — the `CoverageConfiguration.kind` selects the instrumentation M13 already
  performs. No new coverage algorithm.
- **Compiler profiles** — the engine's existing compiler-profile knowledge is the source of the
  selectable profiles/families and the machine-local toolchain resolution.

**Boundary (unchanged from P1).** The configuration is Product-owned data. When a build consumes it (P3),
the **composition root** passes the configuration to the engine as data — the same data-oriented seam
P1 used for facts, in the build direction. Product includes no engine header and calls no engine
function in P2.

---

## 5. Persistence changes

- **New persisted keys (additive):** a `compiler` object and a `coverage` object in the environment
  document. **[NEW]**
- **Versioning:** `schema_version` stays 1 (additive), consistent with P1. The `migrate()` hook remains
  reserved for a future non-additive change.
- **Backward compatibility:** a P0/P1 file without `compiler`/`coverage` loads as a valid P2 environment —
  `coverage.kind` defaults to `None`; `compiler` is absent/empty (see §7 for the validation consequence).
- **Preserve-unknown:** unchanged and intact — the P2 keys are added *after* the Stage-0 preserve-unknown
  mechanism, which already protects any future keys.
- **Determinism:** the new objects serialize in fixed key order with ordered lists, preserving the
  deterministic-output guarantee.

**Why P0/P1 cannot already represent it:** the environment schema had no `compiler`/`coverage` keys;
these are additive schema elements defaulting cleanly for older files.

---

## 6. Validation changes

All reuse the existing Tier-1 (structural, engine-independent) validation surface. No new tier; no
fact-aware validation is required for build/coverage config.

**New Tier-1 rules [NEW]:**
- **Missing / incomplete compiler configuration** → **Warning** in P2 (the environment is
  configurable-but-not-yet-buildable). This is the P0-deferred "missing compiler" (V5) becoming active.
  It becomes a **hard requirement (Error)** only when building is introduced (P3) — P2 does not build,
  so it does not block.
- **Unknown coverage kind** (a `kind` outside the defined set) → **Warning** (unknown value), mirroring
  the P1 role/state validity treatment (values preserved, flagged, never dropped).
- **Malformed compiler configuration** (e.g. empty profile with non-empty flags, or a malformed target
  entry) → **Warning/Error** per the structural severity model.
- **Malformed exclusion entry** → **Warning**.

**Explicitly NOT in P2 validation:** probing whether the toolchain actually exists or compiles (a
build-time, engine/filesystem concern → P3), and any coverage-data consistency (P3). P2 validation stays
structural and engine-independent.

**Why P0/P1 cannot already represent it:** there was no compiler/coverage intent to validate.

---

## 7. Workflow changes

The mandatory workflow is unchanged in shape; two configuration steps become meaningful:

```
... Configure Environment (compiler, search list, units)   [P0 - now includes CompilerConfiguration]
        +
    Configure Coverage (coverage kind, exclusions)          [P2 - now persisted per-environment]
        ...
    (Analyze / Dependency View / stub decisions - P1, unchanged)
        ...
    Save  ->  Reopen anywhere: build & coverage config reproduced   [P2 portability]
```

- Choosing/editing the compiler configuration and the coverage kind are **persisted-intent edits** that
  mark the environment dirty (reused mechanism) and, once build exists (P3), require rebuild.
- The compiler configuration is now the **authoritative** build input, superseding the global env-var
  seam. (Backward compatibility: an environment with no compiler configuration may fall back to the
  existing global/default seam until P3 makes a compiler mandatory — surfaced as the §6 Warning.)

**Why P0/P1 cannot already represent it:** the P0/P1 workflow had no per-environment build or coverage
configuration step; build behaviour depended on ambient global state.

---

## 8. UI interactions (functional; rendering deferred)

Described functionally; pixels are a later UI milestone (as with the P1 Dependency View):

- **A compiler-configuration editor** — choose a compiler profile/family, edit per-environment flags,
  and set the target model.
- **A coverage selector** — pick the coverage kind from the supported set and manage exclusions.
- Both surfaces edit **persisted intent** and mark the environment dirty; neither builds nor runs.

---

## 9. Intent vs derived (the required distinction, restated for P2)

| Persisted user intent (owned by TestEnvironment) | Derived / runtime (never persisted) |
|---|---|
| CompilerConfiguration (profile, flags, target) | the resolved toolchain path (machine-local) |
| CoverageConfiguration (kind, exclusions) | instrumented source, coverage **data**/results |
| — | the built harness / executable, build logs |

P2 adds only to the left column. Everything on the right is regenerated by a build/run (P3) and must
never enter the environment definition — the same "nothing derived becomes truth" rule P0–P1 enforced.

---

## 10. Deferred to later milestones (explicit)

- **Actually building / running / rebuilding**, the built/dirty status signal, and **execution results,
  oracle verdicts, coverage data, reports** → **P3**.
- **ExecutionConfiguration** (host/target run mode, timeouts, run options) → **P3**.
- **Multi-environment Project** and **project-level compiler templates** → **P5**.
- **User code / custom stubs** → **P4**.
- **DataAPI** → **P6**; **optional intelligence overlays** → **P7**.
- **Rendered UI** for the compiler/coverage editors → later UI milestone.
- **Toolchain-existence / compile probing** and **coverage-data validation** → **P3** (build-time).

---

## 11. New vs Extension — summary & justification

| Addition | Kind | Why P0/P1 cannot represent it |
|---|---|---|
| CompilerConfiguration (profile/flags/target) | **NEW** | No compiler field in P0/P1; build used a process-global env-var seam; P0 deferred it to P2 |
| CoverageConfiguration (kind/exclusions) | **NEW** | No coverage setting in P0/P1; M13 not selectable per-environment |
| `TestEnvironment.compiler` / `.coverage` fields | **EXT** | Additive model fields; equality/dirty extend automatically; older files default cleanly |
| `compiler` / `coverage` persisted keys | **NEW** | Schema had no such keys; additive, preserve-unknown-safe |
| Missing-compiler validation (V5 activated) | **NEW** | P0 explicitly deferred it; now a Warning (Error at build, P3) |
| Coverage-kind / malformed-config validation | **NEW** | No such intent existed to validate |
| Compiler config as authoritative build input | **EXT** | Replaces the global env-var seam; same data-oriented Product↔Engine boundary |

---

## 12. Architectural guardrails P2 must preserve

1. **Product → Core only** — the configuration is Product-owned data; the engine consumes it as data via
   the composition root (at build time, P3). No `Product → Engine` edge.
2. **Nothing derived becomes truth** — toolchain paths, instrumented source, and coverage data are never
   persisted.
3. **Reuse, don't extend, the engine** — the config selects among existing M17 backends and M13 coverage
   kinds; no new engine capability.
4. **Additive persistence + preserve-unknown first** — P0/P1 files load unchanged.
5. **Do not redesign P1** — roles, stub decisions, facts, view, validation tiers, and the adapter are
   untouched.

---

**Acceptance turns this document frozen.** Subsequent P2 technical design and implementation reference it
without further functional redesign; a change to P2's functionality is a change to this document, made
deliberately. It generates no implementation planning and no code — those follow, gated, after
acceptance, exactly as P0 and P1 were sequenced.
