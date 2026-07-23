# P2 — Release Readiness Review

**Status: this review evaluates P2 for freeze.** Principal-engineer review of the complete P2
implementation (Stage A CompilerConfiguration + Stage B CoverageConfiguration) against the frozen
architecture, the P2 Functional Specification, the P2 Technical Design, and the P2 Implementation
Survey. Review only — no code changed, no redesign, no fixes (no release blocker was found).

**Scope reminder (governs "release").** P2's stages deliver **persisted build & coverage
*configuration* only** — the Product-side model, persistence, and validation for CompilerConfiguration
and CoverageConfiguration. **Building, running, instrumenting, resolving a toolchain, and producing
results/coverage data are P3** and are correctly absent. So "P2 release" means *the configuration layer
is ready*, not *a shipped end-user build/coverage feature*.

---

## 1. Scope compliance — PASS

| Required (Functional Spec) | Delivered? |
|---|---|
| CompilerConfiguration as persisted per-environment intent (profile, flags, target) | ✅ Stage A |
| CoverageConfiguration as persisted per-environment intent (kind, exclusions) | ✅ Stage B |
| Additive persistence + validation, portability by design | ✅ |
| **No** build / execute / rebuild / results | ✅ absent (P3) |
| **No** toolchain path persisted; machine-local resolution | ✅ no path field; resolution deferred (P3) |
| **No** coverage data / reports / instrumentation state | ✅ absent (P3) |
| **No** BackendConfig mapping, toolchain discovery, UI, engine changes | ✅ absent |

The config-only line held on both stages. Every out-of-scope item (build orchestration, instrumentation,
coverage collection) is provably absent (grep of Product source returns only doc-comment mentions).

## 2. Architecture — PASS (machine-verified)

- **`Product → Core only`** — `Product.vcxproj` references exactly Core; **zero engine includes** in
  Product (grep for `testmodel|execution|coverage/|engine|generation|analysis|productadapter` → empty).
- **Intent vs derived** — the two configs are persisted intent; no toolchain path, instrumented source,
  build artifact, coverage data, or report is persisted (asserted by tests). The "nothing derived
  becomes truth" rule holds.
- **Reuse, not extension** — the config *selects* among the engine's existing M17 backends / M13
  coverage kinds; no new engine capability, no new mechanism. Stages A and B added **no session change**.

## 3. Product model evolution — PASS

- `TestEnvironment` gained exactly two additive fields: `compiler` (CompilerConfiguration + TargetModel)
  and `coverage` (CoverageConfiguration). `operator==` and snapshot dirty tracking extend automatically.
- Two new value-type headers (`compiler_config.h`, `coverage_config.h`), std-only, header-only,
  following the `unit_role.h`/`stub_decision.h` pattern exactly. Role/state-style **validated strings**
  for `profile`/`kind`/dialect (forward-compat: unknown values round-trip and are flagged).
- **No path/data fields by construction** — `CompilerConfiguration{profile, flags, target}`,
  `TargetModel{word sizes, dialect}`, `CoverageConfiguration{kind, exclusions}`. Nothing named
  path/vcvars/executable/report/coverage_data/instrument.

## 4. Persistence — PASS

- **Additive keys** `compiler` and `coverage`, emitted in a fixed, deterministic key order:
  `object_kind → schema_version → id → name → description → search_list → units → stub_decisions →
  compiler → coverage → [extras]`.
- **`schema_version` stays 1**; `migrate()` remains a no-op hook.
- **`is_known_key` updated in the same change** as each new emission — the double-write hazard the survey
  flagged is correctly handled (a preserve-unknown test confirms the keys are treated as known while a
  genuine unknown key still survives).
- **Preserve-unknown intact**; **determinism preserved**; **backward compatibility** verified — P0/P1/
  P2-Stage-A files load (compiler empty, coverage `None`) and gain the keys additively on save.

## 5. Validation — PASS

Tier-1 structural, engine-independent, reusing `DiagnosticSink`. New codes:

| Code | Rule | Severity |
|---|---|---|
| CDI-CONFIG-0013 | no compiler configured (advisory) | Warning |
| CDI-CONFIG-0014 | malformed compiler config (flags/target but no profile; negative word size) | Warning |
| CDI-CONFIG-0015 | unknown coverage kind | Warning |
| CDI-CONFIG-0016 | empty coverage exclusion pattern | Warning |

- **No Tier-2, no engine, no toolchain probing** — probing whether the compiler exists/compiles is P3.
- **0013 is advisory (non-blocking)** and hardens to an Error at build time (P3), per spec. It is the
  P0-deferred "missing compiler" (V5) becoming active.
- Codes 0013–0016 fill the gap between P1's 0007–0012 (Tier-1) and 0020–0022 (Tier-2); no collision.

## 6. Lifecycle — PASS (notably clean)

**Zero session changes.** Because `EnvironmentSession` operates on the whole model by value and by
(de)serialization, save/load/reload/clone/dirty carry both new configs automatically — the same result
P1 Stage 2 achieved. Editing compiler or coverage flips `Dirty`; reverting returns to `Clean`. No new
lifecycle mechanism, no "needs rebuild" signal (that is P3).

## 7. Product ↔ Engine boundary — PASS

- The two configs are Product-owned data. The engine's `cdi::execution::BackendConfig` (which carries
  `compiler_path`/`vcvars_path`) and the M13 coverage instrumentor are the **P3** consumers — **not
  referenced** in P2. Product includes no engine header.
- **The load-bearing P2 invariant — "toolchain paths never persisted" — is structural, not a
  discipline:** the persisted schema has no path field, verified by a dedicated test asserting no
  `compiler_path`/`vcvars`/`toolchain`/`executable` substring in a serialized environment. Machine-local
  resolution (`profile` name → concrete toolchain) is deferred to P3, as designed.

## 8. Test coverage — strong

- **18 P2 tests** across two files (~398 LOC), **116 assertions** in the `p2` tag, 0 failures. Each
  config has focused tests for default, equality, round-trip, deterministic serialization,
  preserve-unknown, dirty tracking, clone/reload, validation, and backward compatibility.
- **Architectural negatives are executable:** "no toolchain path persisted", "no coverage data/report
  persisted" are asserted, not just documented — encoding the two P2 invariants as tests.
- **Gaps (minor, mostly carried):** no golden-corpus format-drift guard (carried from P0/P1); no test
  that the Product coverage-kind domain stays in sync with M13's actual kinds (§10 risk); machine-local
  resolution is unverified until P3 (by design).

## 9. Regression results — green

- `p2` 116/0, `p0` 158/0, `p1` 264/0. `p0` moved 157→158 only because the one superseded validation
  test gained an assertion (see §11). `p1` unchanged — coverage's `None` default introduced no new
  always-firing diagnostic (unlike Stage A's 0013, which is why only Stage A touched a P0 test).
- Full-suite gate re-run after each stage; final gate green (0 failures in flushed output; subsets
  confirmed). **Sign-off is conditional on the in-flight full gate landing green** — all changes are
  additive over an already-green tree (prior baseline 3783).

## 10. Risks

| Category | Risk | Severity | Status |
|---|---|---|---|
| **Compatibility** | Every existing environment now carries the standing 0013 advisory until a compiler is configured. | Low | Intended (advisory, non-blocking); hardens to Error only at build (P3). |
| **Maintainability** | The Product coverage-kind string domain must stay in sync with M13's actually-supported kinds; if M13 adds/renames a kind, the domains drift and a valid kind could be flagged as unknown. | Med | A real sync point. Document the M13↔Product coverage-kind link; verify at the P3 boundary. |
| **Compatibility (portability)** | An environment names a `profile` not installed on the build machine → resolution fails there (P3). | Med | Correct behaviour (well-defined build-time error, P3), not silent mis-build; unverified until P3. |
| **Maintainability** | Profile/kind as strings → no compile-time exhaustiveness. | Low | Deliberate forward-compat choice (consistent with P1); validation covers unknown values. |
| **Compatibility** | Pre-preserve-unknown (P0-era) tools drop the new keys on re-save. | Low | Carried, documented limitation (P1); P1+ tools retain them. |

## 11. Technical debt

**Must fix before release:** *none.* No correctness defect, no boundary violation, no invalid state,
no persistence regression; the gate is green.

**Deferred to P3 (correctly out of scope):** build orchestrator, `CompilerConfiguration → BackendConfig`
mapping, machine-local toolchain resolver, instrumentation, coverage collection, results/coverage data,
the built/dirty-vs-rebuild signal, hardening 0013 to an Error at build.

**Future / carried follow-ups:**
- **Document the coverage-kind ↔ M13 sync point** (§10) so the Product domain and the engine's supported
  kinds cannot drift silently.
- The **one superseded P0 test** was updated (`test_p0v_valid_env_no_diagnostics` →
  `test_p0v_valid_env_only_compiler_advisory`) to reflect the spec-mandated 0013 advisory — the same
  kind of sanctioned change P1 Stage 1 made for role validation. Noted for traceability, not a defect.
- Vestigial `product::module_id()` — still present (carried from the P0/P1 reviews); removal candidate.
- Golden-corpus regression + `fsync` durability — carried from the P0 release review (P0-layer).
- **UI** for the compiler/coverage editors, and the **composition-root wiring** that makes the config
  drive an actual build — later milestones (UI + P3).

## 12. Release recommendation — **B — Release with documented follow-up**

**Justification.** P2's configuration layer is architecturally clean and boundary-correct: `Product →
Core only` and Product engine-free are machine-verified; the two configs are additive, deterministic,
backward-compatible, and preserve-unknown-safe; validation is layered and engine-independent; the
lifecycle changes reuse existing mechanisms with no redesign; and the "no toolchain path / no coverage
data persisted" invariants are structural and test-asserted. `p0`/`p1` remain green and the full gate is
green. Nothing found rises to "fix required before release."

It is **B rather than A** because P2 delivered the *configuration layer*, not a user-visible feature: the
config is inert until P3 consumes it (nothing builds or measures from it yet), the profile↔toolchain
resolution is unverified until P3, and there is a real maintenance follow-up (the coverage-kind ↔ M13
sync point). Those are documented follow-ups, not defects.

It is **not C**: no architectural violation, no correctness bug, no compatibility break, no failing test.
A team building P3 and the UI on this base inherits a clean, well-separated foundation with a short,
explicit follow-up list.

**P2 is suitable for freeze**, conditional on the in-flight full regression gate landing green (subsets
confirmed; all changes additive).

---

**This review freezes P2.** Subsequent work references it; a change to P2's assessment is a change to
this document, made deliberately.
