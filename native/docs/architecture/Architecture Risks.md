# CanDoIt — Architecture Risks

**Task 7.** Architectural risks to guard against *before* implementation of the product layer begins, each
with a concrete mitigation. These are the failure modes that would erode the boundaries defined in
*Canonical Architecture.md*. Each risk names an **invariant** it threatens so the mitigation is checkable.

Severity = how much damage if it lands and is discovered late. All are cheap to prevent now, expensive to
unwind later.

---

## R1 — Duplicated state (Severity: High)

- **Risk.** The same fact is stored in two places that can disagree — e.g. a unit's stub state held both
  in StubConfiguration and cached in a generated harness descriptor; or coverage kind stored on both the
  Environment and a build record.
- **Invariant threatened.** Single-writer / single-source-of-truth (*Canonical Architecture.md* §4–5).
- **Consequence.** Silent divergence: the harness reflects one value, the UI another; "why did my change
  not take effect" bugs that are hard to trace.
- **Mitigation.** Every datum has exactly one owning object (see *Product Object Model.md* §3). Derived
  and generated layers may *hold copies for performance* but must be **recomputable and marked derived**,
  never authoritative. When in doubt, recompute rather than store.

## R2 — Generated/derived artifacts leaking into persistence (Severity: High)

- **Risk.** A dependency graph, a harness fragment, or a results snapshot gets written into the saved
  environment definition "so we don't recompute it" — and then something starts trusting it.
- **Invariant threatened.** *Nothing generated, derived, or runtime may become a source of truth*
  (*Canonical Architecture.md* §5, the load-bearing rule).
- **Consequence.** The definition stops being reproducible; environments no longer diff cleanly; stale
  cached facts drive real builds; SCM merges corrupt state.
- **Mitigation.** The persistence layer serialises **only** the Persistent category (project, environment
  definition, decisions, user code, test cases). Derived/generated/runtime data lives in separate,
  clearly-disposable locations that can be deleted without losing intent. A concrete test: *deleting every
  non-definition file and rebuilding must reproduce identical harness + results.* (RDL2 already
  demonstrated the generator is deterministic; this makes it a standing invariant.)

## R3 — Mixing analysis with configuration (Severity: High)

- **Risk.** Analysis starts making isolation decisions (deciding what to stub), or the Environment starts
  computing dependency facts. The "policy proposes / environment stores / generation consumes" split
  collapses into one blurred component.
- **Invariant threatened.** *Analysis discovers; Environment decides; Generation consumes*
  (*Engine Responsibilities.md* §2).
- **Consequence.** Decisions become non-persistent (recomputed each run, so user overrides are lost), or
  facts become user-editable (so they drift from the code). Either way the ownership map breaks.
- **Mitigation.** Keep RDL2 `LinkagePolicy` strictly a **proposer** (it already declares
  `affects_build() == false`). The proposal flows *into* StubConfiguration once, as a default; thereafter
  StubConfiguration is the truth. Analysis outputs stay **derived and read-only** to the product layer.

## R4 — Overloading the existing `Environment` subsystem (Severity: Medium-High)

- **Risk.** The product `TestEnvironment` is built by extending the existing fixture-construction
  `Environment` subsystem (EnvironmentModel/ObjectInstance/Fixture), conflating "construct objects for a
  test" with "define the whole test configuration."
- **Invariant threatened.** Naming/scope discipline (*Canonical Architecture.md* §3).
- **Consequence.** A god-object that owns both fixture construction and product configuration; tangled
  responsibilities; the fixture service can no longer be reasoned about in isolation.
- **Mitigation.** Treat the product `TestEnvironment` as a **new, larger container** at the product layer;
  the fixture `Environment` subsystem remains **one engine service it uses**, not its base. Different word
  scopes, kept separate (this document always disambiguates "Environment subsystem" vs product
  "TestEnvironment").

## R5 — Coupling the UI to analysis internals (Severity: Medium-High)

- **Risk.** The Dependency View (or any UI) binds directly to internal analysis structures (raw call-graph
  nodes, parser AST) instead of a stable service/ABI output.
- **Invariant threatened.** *UI consumes service outputs only; never subsystem internals*
  (*Engine Responsibilities.md* §4).
- **Consequence.** Every engine refactor breaks the UI; the frozen-engine guarantee becomes worthless
  because callers depend on internals, not contracts.
- **Mitigation.** The UI consumes only the frozen ABI / declared service outputs (e.g. the `deps` fact
  export, the closure result), never engine internals. The DataAPI-equivalent (Roadmap P6) exists partly
  to give external consumers a sanctioned, stable surface so they never reach inward.

## R6 — Non-deterministic or hidden-input generation (Severity: Medium)

- **Risk.** Generation depends on something outside the persisted definition — an env var, wall-clock,
  ambient include path, machine state — so the same definition yields different harnesses on different
  machines.
- **Invariant threatened.** *Generation is a pure function of the definition + derived facts*
  (*Canonical Architecture.md* §6).
- **Consequence.** "Works on my machine"; CI and local diverge; the persistence guarantee (definition
  reproduces the harness) silently fails.
- **Mitigation.** All generation inputs come from the persisted definition (which is why CompilerConfig
  must be **per-environment**, Roadmap P2, not a global env-var seam). Keep the RDL2 byte-identity check as
  a regression guard: a no-op change must reproduce byte-identical harnesses.

## R7 — Stale-build ambiguity (Severity: Medium)

- **Risk.** The system can't tell whether the built harness reflects the current definition (a setting
  changed but no rebuild happened), so users execute against a stale harness and misread results.
- **Invariant threatened.** Definition ⇄ generated-artifact consistency (*Product Workflow.md* §2, Build).
- **Consequence.** False confidence — results attributed to the current configuration actually came from a
  previous one.
- **Mitigation.** A built/dirty status signal: a built-marker (VectorCAST's `UNITDATA.VCD` analogue) plus
  a dirty flag set whenever a build-affecting setting changes. Execution against a dirty environment warns.
  Keep "is-built" a **derived** signal read from disk, not stored intent.

## R8 — Premature Project ossification (Severity: Low-Medium)

- **Risk.** The multi-environment Project (P5) is built before the single Environment is stable, freezing
  the Project's shape around an immature Environment model.
- **Invariant threatened.** Roadmap sequencing (*Future Roadmap.md* §sequencing).
- **Consequence.** Rework of the Project layer when the Environment inevitably changes; two coupled
  redesigns instead of one.
- **Mitigation.** Hold the Project layer until P0–P3 are solid. The architecture already defers it
  explicitly; this risk is about resisting the temptation to pull it forward.

## R9 — Overlays leaking into the primary path (Severity: Low-Medium)

- **Risk.** The optional intelligence overlays (impact estimation, recommendations, health checks) become
  mandatory steps or auto-apply changes, making the workflow unfamiliar to VectorCAST users or surprising
  them with automatic edits.
- **Invariant threatened.** *Optional overlays never intrude* (*Product Workflow.md* §4).
- **Consequence.** Loss of the familiarity that is the product's compatibility promise; automatic changes
  to user intent (a boundary violation in disguise).
- **Mitigation.** Overlays are read-only advisories reachable only on demand; they may *propose* but never
  *auto-apply* to StubConfiguration or any persisted intent. The mandatory workflow must be complete and
  correct with every overlay disabled.

---

## Risk-to-invariant map (checklist form)

| Risk | Invariant to verify | Cheap check |
|---|---|---|
| R1 Duplicated state | one owner per datum | grep for a value stored in two owners |
| R2 Generated→persistence leak | only Persistent category serialised | delete-derived-and-rebuild reproduces identical output |
| R3 Analysis/config mixing | policy proposes, env stores, gen consumes | policy stays `affects_build()==false`; decisions persist |
| R4 Env-subsystem overload | product TestEnvironment ≠ fixture Environment | fixture subsystem still standalone |
| R5 UI↔internals coupling | UI reads service/ABI outputs only | UI has no include of analysis internals |
| R6 Hidden generation inputs | generation pure over the definition | no-op change → byte-identical harness |
| R7 Stale build | built/dirty signal exists | changing a setting flips the dirty flag |
| R8 Project ossification | sequence P0–P3 before P5 | Project work not started early |
| R9 Overlay intrusion | overlays are opt-in, non-mutating | workflow complete with overlays off |

**Overarching mitigation.** Every risk above is a boundary erosion. The single defence is that the four
categories (Persistent / Derived / Generated / Runtime) and the ownership map are treated as *invariants
to be checked*, not aspirations. If a future change requires crossing one of these boundaries, that is a
deliberate amendment to *Canonical Architecture.md* — never an incidental implementation choice.
