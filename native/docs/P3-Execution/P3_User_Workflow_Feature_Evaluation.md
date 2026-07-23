# P3 — User Workflow & VectorCAST Feature Evaluation

**Review only. No code; no Product/Engine changes.** Evaluates our design from the **engineer's
productivity** perspective, not architectural purity. Priority order assumed: **(1) engineer productivity,
(2) test-authoring effort, (3) execution speed, (4) maintainability, (5) architecture.** Architecture is
worth changing only if it improves one of the first four.

---

# Part 1 — Does D2 (Environment ownership) matter to the user?

Recap: VectorCAST's Environment owns its tests; ours splits `product::Environment` (definition) from
`testmodel::TestProject` (tests, per TU), which share the TU-identity join
(`Unit.path` ↔ `source_unit`). The question here is **not** which is cleaner — it is whether the engineer
can *feel* the difference.

### Q1 — Does the current ownership model create any user-visible limitation?

**No — provided one layer coordinates the identity join (which is the Orchestrator's job in Stage 2).**
Walking the concrete workflows:

| Workflow | Does the split block it? | How it works under the split |
|---|---|---|
| Create Environment | No | Product creates the definition; tests attach later by TU identity. |
| Generate tests | No | Orchestrator generates a TestProject per UUT; `source_unit` = the Unit's path. |
| Edit a test | No | Test lives in its TestProject; edited by identity `(source_unit, cut, name)`. |
| Delete a test | No | Removed from its TestProject. |
| **Delete an Environment** | No* | Orchestrator enumerates TestProjects whose `source_unit` ∈ env Units and cascades. *Only fails if nothing owns the cascade — an internal coordination gap, not an architecture flaw.* |
| **Clone an Environment** | No* | Orchestrator copies definition + the associated TestProjects. *Same caveat.* |
| Import / Export | No | Orchestrator bundles definition + associated TestProjects as one unit. |
| Run one test | No | Identity dispatch (already supported). |
| Run regression | No | Orchestrator runs all TestProjects associated with the env. |
| Coverage | No | Per-test (M13), aggregated by unit/env at report time (M16). |
| Reporting / Traceability / Requirement linking | No | `requirement_ids`/registry already per test (M16); joined to units by identity. |
| CI integration | No | CI drives the Orchestrator, which resolves the association. |

**The concrete "limitation" only appears if the join is left uncoordinated** — e.g. an engineer clones an
environment and the tests *don't* come with it, or deletes one and test files are orphaned. That is an
**internal coordination requirement** (the Orchestrator must own the association), **not** a user-visible
consequence of the split itself. With that coordination in place, **there is no workflow where the engineer
sees the two-model split.**

### Q2 — Keeping the architecture as-is, does the engineer do any extra manual work vs VectorCAST?

**No — with Orchestrator coordination.** No extra clicks, no repeated configuration, no duplicated work, no
extra maintenance: the engineer addresses "the Environment and its tests," and the Orchestrator resolves
the identity join beneath the UI. **Without** that coordination the engineer *would* do extra work
(manually re-associating tests after a clone, cleaning orphans after a delete) — so the productivity
requirement is: **the Orchestrator must own the association.** That is an internal task, not an ownership
move to Product.

### Q3 — Does moving ownership to Product reduce engineer effort, or only change internals?

**Neither reduces engineer effort *nor* simplifies implementation — it makes both worse.**
- **User effort:** unchanged. The engineer never perceives which layer holds the association.
- **Developer effort:** moving ownership into Product (a Product→Engine reference) would **break the
  Product → Core invariant**, bind Product to one Engine's model, and complicate persistence/migration.
  That is *more* developer cost for *zero* user gain.

So the move is pure cost. The productivity-correct action is the internal one: let the **Orchestrator** own
the association by identity (no Product change).

### Q4 — Would an engineer notice `Environment → Orchestrator → Engine` vs `Environment → Tests`?

**No.** The difference is **purely internal**, as long as the UI presents a unified "Environment ▸ Unit ▸
Function ▸ Test" tree — which the Orchestrator assembles from the identity join. The layering is invisible
above the API line.

### Q5 — Final recommendation on D2

**C — Keep the current architecture; there is no user-visible benefit to moving ownership.**

Justified by workflow, not preference: every workflow in Q1 succeeds under the split, the engineer does no
extra work (Q2), moving ownership to Product helps no one and costs the layering (Q3), and the layer
boundary is imperceptible (Q4). The **only** thing to secure before Stage 2 is internal: **the Build
Orchestrator must own the Environment↔TestProject identity association** (enumerate, cascade-delete, clone,
bundle, scope regression). This is *not* the "Product references Engine" change the earlier conformance
review implied — that wording is withdrawn.

---

# Part 2 — VectorCAST features worth copying (productivity-ranked)

Ignoring architecture, judged purely on engineering time saved. Each: what VectorCAST does, why it helps,
whether we have it, and the adopt verdict.

### CRITICAL

**1. Data-driven harness (edit → run, no rebuild).**
*VectorCAST:* test inputs/expected live in **data files** the harness reads at run time (`VCAST_STDIN.DAT`
/ file I/O), so modifying a test and re-running needs **no recompile/relink**.
*Why:* in the author→run→inspect→adjust loop, compile+link (and on target, reflash) is the dominant cost.
Removing it turns a multi-second/minute cycle into a sub-second one — the single biggest productivity lever
for interactive test development.
*Us:* test data is **compiled into** the harness (`render_test`), so every data edit forces a rebuild.
*Verdict:* **Adopt — but it is an ENGINE change** (harness generation), out of P3 scope. Schedule as the
**top post-P3 Engine milestone.** P3 must not preclude it: keep the **code axis and test-data axis separate
in the Stage-2 build signature/cache key**, so the future data-driven harness drops test data from the key
with no cache rework. *Expected gain: very high (eliminates the per-edit build in the inner loop).*

**2. Change-Based Testing (run only tests affected by a code change).**
*VectorCAST:* analyzes each code change against all test cases, executes **only the affected subset**;
integrates with CI (e.g. Jenkins skips the rest).
*Why:* on large embedded codebases, full regression is minutes-to-hours; CBT gives immediate per-change
feedback and slashes CI time — directly serving execution-speed and CI priorities.
*Us:* we already have the *foundation* — dependency analysis (RDL1/RDL2 closure + facts) knows what each TU
touches; M15 selection can subset. The **impact→test selection wiring** is not yet built.
*Verdict:* **Adopt — high leverage on existing assets.** Largely an Orchestrator/analysis composition
(uses frozen engine primitives), so feasible without Engine changes. *Expected gain: very high for
regression/CI at scale.*

### HIGH

**3. Richer stub behaviour (return sequences, per-parameter returns, call-order/count expectations).**
*VectorCAST:* a stub can **return different values on successive calls**, vary return **by input
parameter**, and assert **call count/order**.
*Why:* without these, engineers write awkward user-code workarounds to test state-dependent dependents —
authoring friction and fragile tests.
*Us:* `StubConfig` has `configure_return`/`return_value` + `expect_called`/`expected_call_count`. We have
single-value returns and count expectations; **missing return-sequences and per-parameter returns.**
*Verdict:* **Adopt the sequence + per-parameter return model.** Some needs Engine (stub rendering) support;
the *intent* (Product/Orchestrator) can be modeled first. *Expected gain: high for stateful/interaction
testing.*

**4. Automatic Test Generation targeting a coverage metric (ATG / Basis-Path).**
*VectorCAST:* auto-inserts Basis-Path/ATG tests at env/unit/function nodes to drive coverage to a target
(incl. MC/DC).
*Why:* auto-generating the baseline suite is a large authoring-effort saving; targeting MC/DC directly
serves safety certification.
*Us:* we already have M8 strategy + M9 generation + **M14 coverage-driven expansion** (0%→100% proven).
The gap is **explicitly targeting MC/DC/basis-path completion** as a first-class goal.
*Verdict:* **Mostly have; refine expansion to target MC/DC/basis-path as an explicit objective.** *Expected
gain: high, mostly by tightening an existing capability.*

### MEDIUM

**5. Function & Function-Call coverage.**
*VectorCAST:* Statement/Branch/MC-DC **plus Function and Function-Call** coverage.
*Why:* several safety standards expect function/function-call coverage; without it we can't fully satisfy
those matrices.
*Us:* M13 covers Statement/Branch/Decision/Condition/MC-DC — **no function/function-call kind.**
*Verdict:* **Adopt later (additive).** Coverage-kind is a forward-compatible Product string + an Engine
measurement; add when the cert story needs it. *Not a Stage-2 concern.*

**6. Cross-environment execution history (trend DB).**
*VectorCAST:* project-level **historical SQL DB** aggregates results across environments/versions.
*Why:* regression trending, flakiness detection, and CI dashboards need cross-run/cross-env history.
*Us:* per-test `history[]` + `run_id` exist; **no cross-environment aggregation** (tied to the absent
Project root).
*Verdict:* **Adopt with the Project concept (deferred).** Additive; the per-test history model already
supports it.

**7. Environment Groups & Test Suites.**
*VectorCAST:* many-to-many grouping of environments/tests for structured regression & CI.
*Why:* at hundreds of files/many environments, engineers need "run the safety suite," "run group X" without
hand-listing.
*Us:* selection semantics exist (tags/`category`/`requirement_ids` + M15); **no persisted Project/group
objects.**
*Verdict:* **Adopt with Project (deferred, additive).** Model as selections, never as owners.

**8. Standards-compliant report templates + aggregate coverage.**
*VectorCAST:* management/full/aggregate + DO-178C/ISO 26262 report formats.
*Why:* cert evidence is a deliverable; canned standard templates save significant manual assembly.
*Us:* M16 produces traceability matrix + certification report (foundation present).
*Verdict:* **Extend M16 with standard templates + cross-env aggregate coverage (additive).** Medium — cert
market value.

### LOW

**9. Parameterized / range / iteration test cases (authoring form).**
*VectorCAST:* one case with ranges/iterations expands to many executions.
*Why:* compact authoring of boundary/equivalence sweeps.
*Us:* we **already produce the outcome** — M14 auto-generates discrete boundary/enum/null cases, and each
discrete case is individually addressable/traceable (arguably better for traceability).
*Verdict:* **Low — we already achieve the coverage benefit.** Add range-*authoring* only if manual sweep
authoring becomes a requested workflow. *Not weaker for execution/traceability.*

**10. Per-TU incremental compilation.**
*VectorCAST:* rebuilds only changed units.
*Us:* the engine harness is monolithic (one executable per env).
*Verdict:* **Low / Engine-dependent.** Our per-environment build signature already avoids rebuilding
*unchanged environments*; finer granularity needs Engine support. Revisit only if env build time becomes a
measured bottleneck.

**Coded Tests (author tests as versioned code).** *VectorCAST:* tests authorable as C++ code, diff-able in
SCM. *Us:* our tests persist as a **versioned, diff-able JSON model** (M10) that renders to C — we already
have the SCM/versioning *benefit*; "author-in-code" is an input-mode choice, not a capability gap.
**Verdict: Low (benefit already met).**

---

# Deliverables

## 1. User-visible limitations caused by our current architecture
**None**, given the Orchestrator owns the identity join. Every workflow (create, generate, edit, delete,
clone, import/export, run-one, regression, coverage, reporting, traceability, requirement-linking, CI)
completes under the split. The lone risk — orphaned/uncopied tests on delete/clone — is an **internal
coordination requirement** (the Orchestrator must own the association), not a limitation the engineer
experiences.

## 2. Recommendation regarding D2
**Keep the current architecture (no ownership move to Product).** Changing ownership provides **no
measurable user benefit** and would only change — indeed *worsen* — internal architecture (breaking
Product → Core). Secure the behaviour internally: **the Build Orchestrator owns the Environment↔TestProject
identity association.** (This withdraws the earlier "Product references Engine `TestProject`" wording.)

## 3. Prioritized features to adopt
- **Critical:** Data-driven harness (Engine milestone, post-P3; P3 must keep the code/data axis split);
  Change-Based Testing (leverages existing RDL + M15; high CI/regression payoff).
- **High:** Richer stub behaviour (return sequences + per-parameter returns + call-order/count);
  ATG/Basis-Path generation targeting MC/DC (mostly have via M14 — tighten the objective).
- **Medium:** Function/Function-Call coverage; cross-environment history DB (with Project); Environment
  Groups & Test Suites (with Project); standards report templates + aggregate coverage (extend M16).
- **Low:** Parameterized/range authoring (outcome already met by M14); per-TU incremental compilation
  (Engine-dependent); Coded Tests (versioning benefit already met by the JSON model).

## 4. Final recommendation — designing a VectorCAST competitor today
- **Deliberately COPY:** Environment as the build/execution unit; auto-generated SmartStubs; **data-driven
  test execution** (edit→run, no rebuild); **Change-Based Testing**; the full coverage-metric set
  (incl. MC/DC, function, function-call); standards-compliant reporting; incremental rebuild;
  many-to-many Groups/Suites; coverage-targeted automatic test generation.
- **Deliberately IMPROVE:** compiler configuration as **portable intent + machine-local resolution**
  (vs Vector's machine-bound `CCAST_.CFG`); a **single versioned, diff-able test MODEL** as source of truth
  that renders to C/reports (vs an opaque environment directory); a **layered Product → Orchestrator →
  Engine** design enabling **multiple toolchains/backends** behind one product model; **stable
  identity-based** test addressing (vs positional/compiled-in indices).
- **Deliberately LEAVE DIFFERENT:** do **not** adopt VectorCAST's monolithic environment object or force a
  Product→Engine coupling — keep logical ownership (Environment) separate from physical persistence
  (Engine) and runtime coordination (Orchestrator); model Groups/Suites as **selections, not owners**; and
  represent execution history in the **versioned model + `run_id`** rather than mandating an external SQL
  DB (add a trend DB later only for cross-environment analytics).

**Bottom line:** copy VectorCAST's *productivity behaviours* (data-driven execution, CBT, stubs, coverage,
reports), improve its *portability and model cleanliness*, and keep our *layering* — because none of the
layering is visible to, or costs, the engineer.

**Stop after review. Do not begin implementation.**

---

## Sources
- Data-driven harness / no recompile on data change:
  https://www.vector.com/int/en/products/products-a-z/software/vectorcast/vectorcast-c/ ·
  https://support.vector.com/kb/?id=kb_article_view&sysparm_article=KB0013585
- Change-Based Testing:
  https://cdn.vector.com/cms/content/products/VectorCAST/Docs/Whitepapers/English/Change_Based_Testing_For_Efficient_Software_Development.pdf ·
  https://www.vector.com/int/en/products/products-a-z/software/vectorcast/vectorcast-qa/
- Stub returning different values on multiple calls:
  https://support.vector.com/kb?id=kb_article_view&sysparm_article=KB0012488
- ATG / Basis-Path generation; parameterized iterations:
  https://support.vector.com/kb?id=kb_article_view&sysparm_article=KB0011583
- Coverage kinds (Statement/Branch/MC-DC/Function/Function-Call):
  https://manualzz.com/doc/28532580/compiling-the-instrumented-source-files
- Enterprise Project / Groups / Suites / history DB:
  https://cdn.vector.com/cms/content/products/VectorCAST/Docs/User_Guides/vcast_enterprise.pdf
