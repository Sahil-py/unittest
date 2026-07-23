# P1 — Release Readiness Review

**Status: this review freezes P1.** Principal-engineer review of the complete P1 implementation (Stages
0–6) against the frozen architecture, the P1 Functional Specification, the P1 Technical Design, and the
P1 Implementation Survey. Review only — no code changed, no fixes applied, no redesign.

**Scope reminder (important for interpreting "release").** P1's implementation stages deliver the
**Product-layer capability and the engine bridge** for Editable Isolation — the model, persistence,
validation, the Dependency-View *projection*, the facts DTO, and the Analysis Adapter. Every stage was
explicitly scoped "no UI". The **rendered Dependency-View surface and the interactive composition-root
wiring** (run analysis → adapter → view → display; user edits → decisions → save) are, by design, a
later UI milestone. So "P1 release" here means *the product/adapter layer is ready*, not *a shipped
end-user feature*. This is consistent with the Future Roadmap and each stage's stated boundary.

**Stages reviewed.** 0 preserve-unknown · 1 unit roles · 2 stub decisions · 3 DependencyFacts DTO · 4
Dependency View · 5 Tier-2 validation · 6 Analysis Adapter.

---

## 1. Architecture conformance

**Boundary preservation — PASS (machine-verified).** `Product` includes **zero** engine headers
(`grep` over `Product/` for `testmodel|analysis|generation|engine|frontend|semantic|candoit_abi` →
empty). The Analysis Adapter (`ProductAdapter/…`, `cdi::adapter`) is the **only** non-engine-module
code that includes `testmodel/*`, and it lives outside Product. The Product↔Engine seam is realized as
**data** (the adapter hands Product a plain `DependencyFacts` value); there is no compile-time edge from
Product to the engine.

**Dependency directions — PASS.** `Product → Core` only (`Product.vcxproj` references exactly Core).
`Adapter → Product + TestModel + Core` (the sanctioned composition root). No cycles; no back-edge from
Product to the adapter or engine.

**Layering — PASS.** Model (`test_environment.h`) → persistence (`test_environment_store`) →
lifecycle (`environment_session`) → validation, with the derived facts DTO and view as leaf projections.
Each stage touched only its layer (verified per-stage: Stage 3/4 added leaves without touching
store/session; Stage 5 touched only validation; Stage 6 touched no Product source).

**Ownership — PASS.** Intent (roles, stub decisions) lives in `TestEnvironment` (persisted). Derived
data (facts, view, proposal) is never in the model and never persisted. Unknown-key extras live in the
**session**, not the model. The engine owns analysis; the adapter owns translation; Product owns intent.
No overlaps found.

---

## 2. Public API review

**New public surface (by stage):** role vocabulary (`kRole*`, `kDefaultRole`, `is_valid_role`);
state vocabulary (`kState*`, `is_valid_state`); `StubDecision`; `TestEnvironment.stub_decisions` field;
store extras overloads (`serialize/deserialize` with a `core::json::Value` extras carrier); DTO types
(`ReasonEdge`, `FunctionRef`, `IsolationProposal`, `DependencyFacts`); view types (`FunctionNode`,
`UnitNode`, `DependencyView`) + `build_dependency_view`; Tier-2 `validate(env, facts, sink)`; adapter
`cdi::adapter::translate` / `translate_from_deps`.

- **Stability — good, with expected extension.** The value structs (`TestEnvironment`, `Unit`,
  `StubDecision`, the DTO) will **extend additively** in P2 (compiler config, coverage). This is
  designed-for (additive schema + defaulted `operator==`), so extension is non-breaking. The adapter and
  validation entry points are stable shapes.
- **Unnecessary exposure — two minor items.**
  - `product::module_id()` remains a **vestigial** Stage-1(P0) compile-marker — dead public API,
    flagged in the P0 release review, still present. Removal candidate.
  - `FunctionRef` is public because it is the key type of `IsolationProposal.function_states`; that is a
    justified exposure (a map-key type must be visible), not accidental.
- **Future-proofing — strong.** Role/state are validated **strings, not enums**, so an unknown future
  value round-trips and is flagged rather than dropped — the same forward-compat choice P0 made for
  `role`. Trade-off: no compile-time exhaustiveness on role/state switches (acceptable, consistent).

---

## 3. Product review

- **Model — PASS.** `TestEnvironment` gained exactly one field (`stub_decisions`); `Unit.role` gained a
  defined domain with no shape change. `operator==` is defaulted, so equality and snapshot dirty tracking
  cover the additions with no new mechanism.
- **Persistence — PASS.** Additive `stub_decisions` key + meaningful `role` values; `schema_version`
  stays 1; deterministic key order preserved; preserve-unknown intact (§5).
- **Lifecycle — PASS, notably clean.** Stage 2 added stub decisions with **zero session changes** —
  because the session operates on the whole model by value, save/load/reload/clone/dirty carried the new
  field for free. Preserve-unknown (Stage 0) added a session-held extras value threaded through the same
  operations. No new lifecycle mechanism, no redesign.
- **Validation — PASS.** Tier-1 grew rules 0007–0012 (role validity, stub-decision structure); Tier-2
  added 0020–0022 (§6). Fact-free tier stays engine-independent.
- **Dependency View — PASS.** A pure `build_dependency_view(env, facts)` projection: units → functions
  with effective isolation (role + override), reason-for-dependency, and a prototype-only group. It is
  self-contained (copies, never holds the facts), transient, never persisted, rebuildable. The one thing
  it is *not* is a rendered UI — by design (see scope note).

---

## 4. Adapter review

- **Translation only — PASS.** The adapter reshapes existing engine output; it runs no dependency
  algorithm and no graph traversal. `reason_edges` are a **direct join** of `referenced` + `defining_tu`
  (a reference whose symbol is defined in a different unit), not a closure traversal.
- **No policy — PASS.** The isolation proposal is **representation-mapping**, not generation: the adapter
  renames an engine-computed `LinkagePlan`'s `Real`/`Stubbed` into role vocabulary (entry→UUT, other
  real→DontStub, stubbed→StubbedDependent). No policy logic lives in the adapter; the plan is produced by
  the engine's RDL2.
- **No analysis leakage — PASS.** The adapter includes engine headers but contains no analysis; it
  reuses `parse_dependency_facts` for the DEF/REF export and consumes `testmodel::DependencyFacts` /
  `LinkagePlan`. Malformed/inconsistent engine data (empty unit/symbol, a plan naming an unknown unit)
  returns `core::Status::MalformedInput` — it **invents nothing** ("do not silently invent facts").

---

## 5. Persistence review

- **Backward compatibility — PASS.** P0 files load as valid P1 environments (roles default `UUT`,
  `stub_decisions` empty). Dedicated tests assert P0-shape files load and round-trip; a P0 file
  re-serializes byte-consistently through the current serializer.
- **Preserve-unknown — PASS, and model-agnostic.** Unknown top-level keys are captured into a
  **session-held** `core::json::Value` and re-emitted (sorted, after known keys). The domain model never
  sees them. Implemented in Stage 0 *before* any new field (rule honored). Tests confirm a file carrying
  both stub decisions and unknown keys preserves both.
- **Migration — PASS.** No version bump (additive); the `migrate()` hook remains a no-op reserved for a
  future non-additive change. No rewrite on load.
- **Determinism — PASS.** Fixed key order + Core JSON ordered members + sorted extras. Verified by
  byte-stability tests across stages.

**One documented limitation (carried from the Technical Design §9, not a defect):** a *shipped P0 tool*
(frozen, without preserve-unknown) that re-saves a **P1** file drops `stub_decisions`. P0/P1 are the same
tool upgraded, so exposure is concurrent P0/P1 use on shared files — a known, accepted window that cannot
be repaired retroactively in P0.

---

## 6. Validation review

- **Tier-1 (structural, fact-free) — PASS, unchanged in character.** 0001–0006 (P0) preserved; 0007
  redefined per Functional Spec §6.1 (unknown role → Warning; valid roles clean); 0008–0012 added for
  stub decisions (unit-in-environment, DontStub conflict, duplicate identity, invalid state, malformed).
  Still filesystem-free and engine-independent.
- **Tier-2 (fact-aware) — PASS, precise.** A new `validate(env, facts, sink)` overload runs Tier-1 then
  0020 (dangling decision), 0021 (UUT defines nothing), 0022 (unresolved reference → Info). It **only
  asserts about units analysis actually covered** (`facts.units`), so absence of a fact is never treated
  as a defect — a genuine correctness guard against false positives, with a dedicated test. Empty facts →
  Tier-2 is a no-op (behaves as Tier-1).
- **Diagnostics — PASS.** All rules reuse `core::DiagnosticSink` with `Category::Configuration`; Error
  blocks, Warning/Info advise; deterministic via `sorted()`/`content_hash()`. No mutation, no repair, no
  proposal — diagnostics only.

---

## 7. Testing review

- **Unit coverage — strong.** ~64 P1 tests across 7 files (1,256 LOC), 264 assertions in the `p1` tag,
  0 failures. Every stage has focused tests for its happy path, error paths, determinism, and the
  architectural negatives (no persistence, no lifecycle interaction, no model mutation).
- **Architectural tests — present and load-bearing.** Multiple tests assert *absence*: facts/view never
  appear in a serialized environment; building facts/views leaves a session `Clean`; the adapter's output
  feeds Product with no back-edge. These encode the boundary as executable checks, not just prose.
- **Regression — green.** `p0` 157/0 unchanged (the one superseded P0 role test was updated to the P1
  semantics the spec mandated). Full-suite gate re-run at every stage; final gate green (0 failures).
- **Gaps (minor, mostly carried).** No **golden-corpus** format-drift guard (carried from the P0 release
  review). No test for **unit-path spelling mismatch** between adapter output and `env.units` (the
  integration risk in §9). No **large-facts** performance test for the view/adapter (low risk at expected
  sizes). None are correctness gaps in shipped behaviour.

---

## 8. Technical debt

**Must fix before release:** *none.* No correctness defect, no boundary violation, no invalid state, no
persistence regression. Every change is additive and backward-compatible; the full gate is green.

**P2 work (the roadmap's next milestone, appropriately deferred):**
- **Per-environment CompilerConfiguration + coverage** (Future Roadmap P2). P1's analysis relies on the
  engine's existing config seam, not per-environment build config.
- **Unit-path reconciliation at the boundary.** Tier-1 normalizes duplicate UUT paths (case/slash); the
  stub-decision and Tier-2 rules (0008/0020) and the adapter use **exact** `unit_path` matching. If the
  adapter's engine-emitted paths ever differ in spelling from user-entered `units[].path`, edges/rules can
  miss. Reconcile spelling (normalize) where the adapter output meets the environment. Flagged twice
  across stages.
- **Composition-root + UI wiring** to make P1 a shipped user feature: run RDL2 to produce the plan, call
  the adapter, render the `DependencyView`, and route view edits back into `stub_decisions`. Out of P1's
  implementation scope by design.

**Future enhancements:**
- Remove the vestigial `product::module_id()` (carried from the P0 release review).
- Nested-within-known-object preserve-unknown (Stage 0 covers top-level keys only).
- Golden-corpus regression + `fsync` durability in atomic save (both carried from the P0 release review;
  P0-layer, not P1).
- Optional intelligence overlays (impact estimation, one-click recommended environment) — Roadmap P7.

---

## 9. Risks

| Category | Risk | Severity | Mitigation / status |
|---|---|---|---|
| **Architecture** | The adapter include dir is on the global `NativeIncludeDirs`, so Product *could* `#include` it and pull the engine in. | Low | Product does not; the boundary is enforced by the standing grep/CI check (Product includes no engine header). Consider a dedicated include-graph lint if desired. |
| **Compatibility** | Concurrent P0 (no preserve-unknown) and P1 tools on shared files drop P1 fields. | Low–Med | Documented limitation (§5); recommend upgrading, discourage mixed use. Unfixable retroactively in P0. |
| **Compatibility** | Unit-path spelling mismatch (adapter vs `units[].path`) causes missed edges/rules. | Med | Real integration risk when facts meet real environments; reconcile at the boundary (P2 item). Currently untested. |
| **Performance** | View build + adapter translation are O(facts); Tier-2 is O(decisions+refs). | Low | Ordered-container operations; fine at expected sizes. No per-keystroke rebuild (view rebuilt on refresh). |
| **Maintainability** | Role/state as strings → no compile-time exhaustiveness. | Low | Deliberate forward-compat choice, consistent with P0; validation covers unknown values. |

---

## 10. Release recommendation

**B — Release with documented follow-up.**

**Justification.** P1's product/adapter layer is architecturally clean and boundary-correct: `Product →
Core only` and Product engine-free are **machine-verified**; the adapter is the single, translation-only
bridge; persistence is additive with preserve-unknown landed first and full backward compatibility;
validation is layered (fact-free Tier-1 mandatory, fact-aware Tier-2 opt-in and false-positive-guarded);
the model/lifecycle changes reuse existing mechanisms with no redesign; and the full regression gate is
green with `p0` unchanged. Nothing found rises to "must fix before release" — every finding is additive
follow-up.

It is **B rather than A** for two honest reasons, neither a defect:
1. **P1 delivered the layer, not the shipped feature.** The rendered Dependency View and the
   composition-root wiring that make Editable Isolation *user-visible* are a later UI milestone (by
   design). What ships now is a correct, tested product/adapter capability other layers build on.
2. **Two catalogued follow-ups matter before the feature reaches users:** unit-path reconciliation at the
   adapter boundary (currently exact-match, untested against spelling drift), and the vestigial
   `module_id` cleanup — plus the carried P0-layer items (golden corpus, fsync).

It is **not C**: there is no architectural violation, no correctness bug, no compatibility break, and no
failing test. A team building the P1 UI and P2 on this base inherits a clean, well-separated foundation
with a short, explicit follow-up list rather than hidden risk.

**Sign-off is conditional on the in-flight full-regression gate landing green** (0 failures in flushed
output; all changes additive over an already-green tree). The `p1` (264/0) and `p0` (157/0) subsets are
confirmed green.

---

**This review freezes P1.** Subsequent work references it; a change to P1's assessment is a change to
this document, made deliberately.
