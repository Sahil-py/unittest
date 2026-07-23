# P2 — Technical Design (Implementation Blueprint)

**Status: FROZEN once accepted. Technical design, not code.** Translates the frozen *P2 Functional
Specification* into an implementation blueprint. It does not contradict the Canonical Architecture,
Product Object Model, Engine Responsibilities, Future Roadmap, the P0/P1 release reviews, or the P2
Functional Specification.

**Reading of "frozen."** P0/P1 architecture, public behaviour, file compatibility, and tests are
preserved. P2 extends the Product module **additively and backward-compatibly** — new fields default
cleanly, P0/P1 files load unchanged, existing tests stay green, and `Product → Core only` holds.

**The load-bearing scope line (from the Functional Spec).** P2 delivers **persisted build & coverage
*configuration* only**. It does **not** build, run, instrument, resolve a toolchain path, or produce
results/coverage data — all of that is P3. This blueprint therefore adds *intent* and *validation*, and
*specifies the data contract and resolution model* that P3 will consume, without implementing any of P3.

**File-change map (authoritative).**

| P0/P1 file (additively extended) | What is added |
|---|---|
| `Product/include/product/test_environment.h` | `compiler` + `coverage` fields; includes for the two new headers |
| `Product/src/test_environment_store.cpp` | serialize/parse of the `compiler` + `coverage` keys; `is_known_key` extended |
| `Product/src/test_environment_validation.cpp` (+ header if needed) | Tier-1 rules 0013–0016 (structural, engine-independent) |

| New file (new concept) | Purpose |
|---|---|
| `Product/include/product/compiler_config.h` | `CompilerConfiguration` value type + target model |
| `Product/include/product/coverage_config.h` | `CoverageConfiguration` value type + coverage-kind domain |
| *(P3, out of P2)* build orchestrator + machine-local toolchain resolver | consumes the config as data; **not built in P2** |

**No session change** (lifecycle reuse) and **no engine change** (M17/M13 reused unchanged).

---

## 1. Object Model Evolution

| Object | Status | Change |
|---|---|---|
| `TestEnvironment` | **Extended** | adds `compiler : CompilerConfiguration` and `coverage : CoverageConfiguration`, both optional/defaulted |
| `CompilerConfiguration`, `TargetModel` | **New** | build specification (§2) |
| `CoverageConfiguration`, coverage-kind domain | **New** | measurement specification (§3) |
| `Unit`, `SearchList`, `StubDecision`, DTO/view types | **Unchanged** | P1 untouched |

**Conceptual shape (representation only; strings/lists — same forward-compat rationale as P1's role/
state; a defaulted `operator==` extends equality and dirty tracking with no new mechanism):**

```
TestEnvironment            (extended)
  ... id, name, description, search_list, units, stub_decisions ...   [P0/P1, unchanged]
  compiler : CompilerConfiguration     [NEW - default empty/absent]
  coverage : CoverageConfiguration     [NEW - default kind = None]
```

**Why P0/P1 cannot already represent these** (Functional Spec §3): P0/P1 `TestEnvironment` has no
compiler or coverage member; build depended on the process-global `CDI_HOST_GCC` seam; P0 explicitly
deferred "missing compiler" to P2. Additive fields, defaulted so older files remain valid.

**Design note — optionality.** Represent "no compiler configured yet" as an *empty* CompilerConfiguration
(empty profile) rather than `std::optional`, mirroring how P0 fields default to empty; this keeps
serialization uniform (always-emit, like `units`) and the empty state is what validation flags (§6).
`coverage.kind` defaults to the string `"None"`.

---

## 2. Compiler Configuration Design

**Persisted (portable) intent only:**

```
CompilerConfiguration
  profile : string          # a PORTABLE reference to a compiler profile/family (e.g. "gcc-host",
                            #   "tasking-tc33"). NOT a toolchain path.
  flags   : [string]        # per-environment compiler flags, ordered
  target  : TargetModel      # the target type model (portable, semantic)

TargetModel
  int_bits / long_bits / pointer_bits / ... : integer word sizes
  dialect : [string]         # dialect switches (e.g. "has_long_long"), ordered
```

- **`profile` is a name, never a path.** It references one of the engine's existing compiler profiles
  (the CompilerProfiles the engine already ships: Tasking / StandardC / GCC families). The **concrete
  toolchain location is resolved machine-locally at build time (P3)** — see §8. This is what makes the
  environment portable and what keeps rule 4 ("toolchain paths never persisted") structural rather than
  a discipline someone must remember.
- **`flags` / `target` are the portable, semantic build settings** — the CCAST_.CFG analogue from
  `../vectorcast-research/Environment Configuration.md` (flags, word sizes, dialect switches like
  `VCAST_HAS_LONGLONG`). They travel with the environment under SCM.
- **Preprocessor defines are NOT duplicated here** — they remain in the P0 `SearchList.defines`.
  `CompilerConfiguration` holds compiler flags + the target model, disjoint from search-list defines.
- **Strings, not enums** for `profile`/`dialect` — an unknown future profile/switch round-trips and is
  flagged by validation, never dropped (the P1 forward-compat choice).

**What is deliberately absent from the persisted form:** the resolved toolchain path, the compiler
version, the profile's concrete command templates — all machine-local / engine-owned (§8), never in the
environment.

---

## 3. Coverage Configuration Design

```
CoverageConfiguration
  kind       : string        # one of the coverage-kind domain (below); default "None"
  exclusions : [string]      # optional file/region patterns excluded from instrumentation
```

- **Coverage-kind domain** (a defined value set + `is_valid_coverage_kind` predicate, exactly like
  `is_valid_role`): `None`, `Statement`, `Branch`, `Decision`, `Condition`, `MC-DC`,
  `Statement+Branch`, `Statement+MC-DC` — **the kinds M13 already supports** (`../vectorcast-research/
  Environment Configuration.md`). P2 adds **no new coverage kind**; `kind` merely *selects* among them.
- **`exclusions`** is a persisted list of file/region patterns (the `/*VCAST_DONT_INSTRUMENT*/`
  analogue expressed as configuration). How exclusions map to M13 instrumentation is a build-time (P3)
  concern; P2 persists the intent.
- **Default `None`** → a P0/P1 file (no coverage key) loads as "no coverage", fully backward compatible.

**Why P0/P1 cannot represent it:** no coverage setting existed; M13 was not selectable per-environment.

---

## 4. Persistence Evolution

- **New persisted keys (additive):** a `compiler` object and a `coverage` object, emitted in fixed key
  order **after** `stub_decisions`, before preserved-unknown extras. Always emitted (like `units` /
  `stub_decisions`) so output stays deterministic; empty/None defaults serialize as empty/`"None"`.
- **`is_known_key` extended** with `"compiler"` and `"coverage"` (so they are not double-captured as
  preserve-unknown extras — the exact change made for `stub_decisions` in P1 Stage 2).
- **Versioning:** `schema_version` stays **1** (additive). The `migrate()` hook remains a no-op reserved
  for a future non-additive change.
- **Preserve-unknown (Stage 0):** unchanged and intact — the P2 keys are added *after* the extras
  mechanism, which already protects future keys. The two new keys must be added to the known-key set in
  the **same change** they begin to be written, so a round-trip never both writes them *and* captures
  them as extras.
- **Determinism:** the two new objects serialize with fixed key order and ordered lists; `TargetModel`
  emits its scalar members in a fixed order.

**Backward compatibility:** a P0/P1 file without `compiler`/`coverage` loads as a valid P2 environment
(empty compiler, coverage `None`); it gains the keys on its next save (additive, lossless).

**Round-trip:** `deserialize(serialize(x)) == x` continues to hold for every valid model, now including
the two new members (defaulted `operator==` covers them). The parse path reads them leniently (element
must be an object; members via `str_at`/typed reads with defaults), consistent with P1's stub-decision
parse — malformed values load and are left to validation rather than failing the whole file.

---

## 5. Lifecycle Evolution

**Zero session changes** — the same result P1 Stage 2 achieved. Because `EnvironmentSession` operates on
the whole `TestEnvironment` by value and by (de)serialization:

- **save / save_as / reload / clone** carry `compiler` and `coverage` automatically.
- **Dirty tracking** — editing the compiler or coverage configuration flips `state()` to `Dirty` via the
  existing snapshot comparison (the new fields participate in `operator==`); reverting returns to
  `Clean`. No new dirty mechanism, no new "needs rebuild" signal (the built/dirty-vs-rebuild signal is
  P3).
- **Preserve-unknown extras** continue to thread through unchanged.

No new lifecycle operation. No redesign of `EnvironmentSession`.

---

## 6. Validation Evolution

Tier-1 (structural, engine-independent) only, reusing the existing `DiagnosticSink` surface. **No
Tier-2** is required — build/coverage config needs no dependency facts. **No toolchain probing** (does
the compiler exist / compile?) — that is a build-time engine/filesystem concern (P3).

**New Tier-1 rules [NEW]:**

| Code | Rule | Severity |
|---|---|---|
| CDI-CONFIG-0013 | missing / empty compiler configuration (empty `profile`) | **Warning** in P2 |
| CDI-CONFIG-0014 | malformed compiler configuration (e.g. flags/target present but `profile` empty; malformed `TargetModel`) | **Warning** |
| CDI-CONFIG-0015 | `coverage.kind` not in the defined domain (unknown kind) | **Warning** |
| CDI-CONFIG-0016 | malformed coverage exclusion (empty pattern) | **Warning** |

- **0013 is the P0-deferred "missing compiler" (V5) becoming active.** It is a **Warning** in P2 because
  P2 does not build — an environment is configurable-but-not-yet-buildable. It is documented to become a
  hard **Error at build time (P3)**; P2 must not block on it.
- **0015** mirrors the P1 role/state validity treatment: an unknown kind is preserved and flagged, never
  dropped or repaired.
- All are additive to the Tier-1 `validate(env, sink)`; the Tier-2 overload (`validate(env, facts,
  sink)`) is unchanged and continues to run Tier-1 first, so the new rules also appear there.

Codes `0013–0016` are free (P1 used `0007–0012` Tier-1 and `0020–0022` Tier-2), continuing the
`CDI-CONFIG-00NN` scheme with no collision.

---

## 7. Product ↔ Engine Build Boundary

**Principle (unchanged from P1): the boundary is data.** `CompilerConfiguration` and
`CoverageConfiguration` are Product-owned persisted intent. When a build eventually consumes them (P3),
an **out-of-Product build orchestrator** (the composition root — analogous to the P1 Analysis Adapter,
in the build direction) reads them from the environment and parameterizes the engine's existing M17
backends and M13 coverage. **Product includes no engine header and calls no engine function.**

**What P2 delivers vs P3:**
- **P2 (this milestone):** the config *types* (the data contract) + validation + persistence. The
  environment now *fully specifies* the build/measure inputs as portable data.
- **P3 (deferred):** the build orchestrator that maps `CompilerConfiguration → M17 backend selection +
  flags/target` and `CoverageConfiguration → M13 instrumentation`, resolves the toolchain (§8), runs the
  build, and surfaces results/coverage.

**Contract shape (conceptual, for P3 to honour):** the orchestrator receives the environment's
`compiler`/`coverage` values (plain data) plus the machine-local profile registry (§8), and produces a
concrete build invocation. This keeps the compiler config **authoritative** (replacing the global
`CDI_HOST_GCC` seam) while preserving `Product → Core only`: the config flows *out* of Product as data;
nothing flows *into* Product from the engine.

**Direction of dependency:** exactly as P1 — the orchestrator depends on Product (for the config types)
and on the engine (M17/M13); Product depends on neither. If a callback interface is ever used, it is
defined over Product-owned types and implemented in the orchestrator (dependency inversion), so the
compile-time edge points orchestrator → Product, never the reverse.

---

## 8. Machine-local Toolchain Resolution

**The mechanism that makes portability work and keeps toolchain paths out of persistence.**

- **Persisted (portable):** the `CompilerConfiguration.profile` *name*, plus `flags` and `target`.
- **Machine-local (never persisted):** the mapping *profile name → concrete toolchain* (compiler
  executable path, command templates, version). This lives in a **machine-local profile registry** —
  the engine's existing CompilerProfiles, installed per machine.
- **Resolution happens at build time (P3), not in P2.** The build orchestrator (§7) looks up the
  environment's `profile` name in the machine-local registry to obtain the concrete toolchain, then
  builds. If the named profile is **not installed** on that machine, resolution fails with a
  well-defined build-time error (P3) — the environment is not silently mis-built.
- **This replaces the global `CDI_HOST_GCC` env-var seam:** instead of an ambient variable selecting the
  compiler for *all* environments, each environment names its profile and resolution is per-environment.
  Until P3 wires this, the global seam may remain a **fallback default** for environments with an empty
  `profile` (surfaced as the 0013 Warning), preserving backward compatibility.

**P2's responsibility here is specification, not implementation:** P2 fixes that (a) the profile
*reference* is persisted and portable, (b) toolchain *paths* are never persisted, and (c) resolution is
machine-local and deferred to build time. The resolver itself is P3.

---

## 9. Migration Strategy (P0/P1 environment → valid P2 environment)

- **No version upgrade needed.** `schema_version` stays 1; the change is additive; `migrate()` remains a
  no-op hook.
- **Missing fields → defaults.** `compiler` absent → empty CompilerConfiguration (0013 Warning until a
  compiler is chosen / P3 requires one). `coverage` absent → `kind = "None"`, empty exclusions.
- **First P2 save** writes `compiler` and `coverage` (with defaults if untouched) plus any preserved
  extras — additive, lossless.
- **Preserve-unknown** protects P2 against later (P3+) keys, exactly as in P1.
- **Value drift** (unknown `profile` / `coverage.kind`) loads (value preserved) and is flagged (0014/
  0015), never dropped.
- **The global-seam fallback** (an empty-compiler environment falling back to `CDI_HOST_GCC`) is a
  transitional compatibility path, active only until P3 makes a compiler mandatory. Documented, not
  permanent.

---

## 10. Risks & Mitigations

| Category | Risk | Severity | Mitigation |
|---|---|---|---|
| **Architecture** | Toolchain path or resolved compiler leaks into the persisted config (violating rule 4). | High if it happens | The persisted `CompilerConfiguration` schema contains **no path field** by construction; resolution is machine-local (§8). A test asserts a saved environment contains no path-shaped compiler value. |
| **Architecture** | Product acquires an engine dependency to "just resolve the compiler". | Med | Resolution and build live in the P3 orchestrator (outside Product); the standing check that Product references only Core is retained. |
| **Compatibility (portability)** | An environment names a `profile` not installed on the target machine → cannot build there. | Med | This is *correct* behaviour (a well-defined build-time error in P3), not silent mis-build. Document the requirement that referenced profiles be installed; the profile *name* is portable, the machine provisioning is the user's. |
| **Compatibility** | Concurrent P0/P1 tools (no P2 keys) re-saving a P2 file — preserve-unknown was P1's, so P1 tools *keep* the P2 keys; only pre-preserve-unknown tools would drop them. | Low | P1 shipped preserve-unknown, so P1+ tools retain P2 keys. Only P0-era tools drop them (the documented P1 limitation), unchanged. |
| **Persistence** | Adding `compiler`/`coverage` to `build_doc` without adding them to `is_known_key` in the same change → they get double-written (once as known, once as captured extras). | Med | Add both keys to `is_known_key` in the same change that writes them (called out in §4). A round-trip test guards it. |
| **Maintainability** | Coverage-kind / profile as strings → no compile-time exhaustiveness. | Low | Deliberate forward-compat choice, consistent with P1; validation covers unknown values. |
| **Scope** | Implementation drifts into P3 (building, resolving, running). | Med | This blueprint fixes P2 = config + validation only; §7/§8 explicitly place build/resolution in P3. |

---

## 11. Acceptance Criteria (objective)

P2 is complete when **all** hold:

1. **Model:** `TestEnvironment` carries `compiler` (CompilerConfiguration + TargetModel) and `coverage`
   (CoverageConfiguration); equality and dirty tracking include them with no new mechanism.
2. **Compiler config persists intent only:** `profile` (name), `flags`, `target` are persisted; **no
   toolchain path** appears anywhere in the persisted form (asserted by test).
3. **Coverage config:** `kind` (from the defined domain, default `None`) + `exclusions` persist; P2 adds
   no new coverage kind.
4. **Persistence:** `compiler` and `coverage` serialize/deserialize deterministically; `schema_version`
   stays 1; `is_known_key` includes both; preserve-unknown remains intact (a file with both new keys and
   unknown keys preserves all).
5. **Backward compatibility:** every P0/P1 file loads as a valid P2 environment (empty compiler, coverage
   `None`) with no rewrite; the full P0/P1 test suite stays green.
6. **Lifecycle:** save/load/reload/clone carry the new config; editing it flips dirty and reverting
   returns to clean — **no session code change**.
7. **Validation:** Tier-1 rules 0013–0016 exist with the specified severities (missing compiler =
   Warning in P2); Tier-2 is unchanged; validation remains structural and engine-independent (no
   toolchain probing).
8. **Boundary:** `Product → Core only` verified; zero engine includes in Product; the config is
   consumable as plain data by an out-of-Product orchestrator (no build performed in P2).
9. **No derived state persisted:** no toolchain path, instrumented source, build artifact, coverage
   data, or report appears in the environment (asserted).
10. **Migration:** documented defaults applied on load; unknown `profile`/`kind` preserved and flagged;
    global-seam fallback behaviour documented as transitional.
11. **Regression:** the full native suite is green, including new P2 tests and the unchanged P0/P1 suite.

An engineer can determine P2 completeness by checking these eleven criteria; each is objectively
verifiable.

---

**Acceptance freezes this blueprint.** P2 implementation references it without further technical
redesign; a change to P2's technical approach is a change to this document, made deliberately. It
generates no implementation tasks and no code — those follow, gated, after acceptance, exactly as P0 and
P1 were sequenced.
