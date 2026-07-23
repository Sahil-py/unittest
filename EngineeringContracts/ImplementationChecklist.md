# Implementation Checklist

The per-PR and per-module gate. **Print it, tick it, attach it to the PR.**

A module is **done** when every box below is ticked. "Mostly done" is not done — the boxes exist because each one, skipped, has a known failure mode.

---

## 1. Per-PR checklist (every single PR)

### Correctness
- [ ] Implements **only** what the contract specifies — no extra public surface.
- [ ] Every **Public Operation**'s preconditions/postconditions/errors are honored exactly.
- [ ] All **Failure Scenarios** from the contract have a test.
- [ ] All **Acceptance Criteria** for the module pass.

### The seven laws (`README.md §3`)
- [ ] **L1** No compiler name / raw flag in core code.
- [ ] **L2** AST does not escape L2; downstream reads the lowered model.
- [ ] **L3** No dependency on `IAIProvider`.
- [ ] **L4** Deterministic: sorted collections; no timestamps/paths/PIDs/hash-order in persisted data or generated source.
- [ ] **L5** No mutation of a published record.
- [ ] **L6** Errors are `Diagnostic`s via `IDiagnosticService` — **no bespoke error type**.
- [ ] **L7** Graph walks go through `IGraphTraversal` — **no hand-rolled recursion**.

### Data
- [ ] Uses **only** IDM v1.1 entity/field names — **no invented entities or fields**.
- [ ] Writes **only** entities this module **owns** (`OwnershipMatrix.md`).
- [ ] All `Ref<>` resolve within the revision.
- [ ] Entity ids follow the IDM scheme and are **deterministic**.

### Dependencies
- [ ] Every dependency is **injected** (DI) — no `new` of a collaborator, no service locator.
- [ ] **Zero** forbidden dependencies (`ModuleDependencyMatrix.md`).
- [ ] Architecture test added/passing for this module's forbidden edges.

### Concurrency
- [ ] Thread-safety requirements from the contract are met.
- [ ] Parallel execution produces **deterministically ordered** output (merge is sorted, not completion-ordered).
- [ ] No shared mutable state across units of work.

### Diagnostics
- [ ] Every failure path raises a `Diagnostic` with the **contract's code**, severity, and category.
- [ ] Messages are **normalized** (no path/timestamp/PID/hostname/locale text).
- [ ] `Fatal` aborts the stage; `Error` marks the owning entity's status.

### Tests
- [ ] Unit tests for each Public Operation.
- [ ] **Failure-scenario tests** (the contract's table is your test plan).
- [ ] **Determinism test:** run twice ⇒ byte-identical output.
- [ ] **Golden fixtures** committed where the contract requires them.
- [ ] Cycle fixtures, **if** this module walks any of the six graphs.

### Documentation
- [ ] Public API documented with a reference back to the contract.
- [ ] Any deviation from the contract is **impossible** — or it is an **RFC**, not a code comment.

---

## 2. Per-module completion gate

- [ ] **All** Acceptance Criteria ticked (`AcceptanceCriteria.md` Part B).
- [ ] **Definition of Done** from the contract satisfied.
- [ ] Architecture tests green.
- [ ] Determinism (D1) green — **including a cross-OS and cross-locale run**.
- [ ] Performance expectations met (or a documented, accepted variance).
- [ ] Integrated with real (not mocked) upstream dependencies.
- [ ] Contributes to at least one **system-wide** criterion (`AcceptanceCriteria.md` Part A).

---

## 3. Architecture tests (must exist; must be green)

These are not optional. Each corresponds to a forbidden edge that, once crossed, is extremely expensive to uncross.

| # | Test | Fails if… |
|---|---|---|
| **AT-1** | No compiler name outside `CompilerProfile`/KB/plugins | `"tasking"`, `"gcc"`, `"iar"`… appears in core source |
| **AT-2** | No raw compiler flag in any IDM field | `-D`, `--core=`, `/D`… reaches `BuildConfiguration`/`CompileCommand` |
| **AT-3** | Parser has no hard-coded extension keyword/pragma/attribute/intrinsic | `__near`, `__interrupt`… is literal in the parser |
| **AT-4** | **Semantic Resolver contains no layout arithmetic** | offset/padding/bit-field math outside an `ILayoutStrategy` (**ADR-010**) |
| **AT-5** | **No deterministic module imports `IAIProvider`** | any import outside the AI side-car (**ADR-004**) |
| **AT-6** | **No hand-rolled recursion over the six graphs** | a recursive walk of `CallSite`/`pointee`/`fields[].type`/`parent`/`operands`/`resolvedFile` bypassing `IGraphTraversal` (**ADR-011**) |
| **AT-7** | **No module defines its own error type** | any error/warning class that is not `Diagnostic` (**ADR-008**) |
| **AT-8** | AST does not escape L2 | an AST type referenced from L3+ (**ADR-003**) |
| **AT-9** | `IReportGenerator` does not depend on `CompilerProfile`/AST | reports acquire a compiler dependency |
| **AT-10** | Only `ICompilerProfileManager` reads KB JSON | any other module opens `CompilerProfiles/*.json` |
| **AT-11** | No mutation of a published record | an in-place write to a committed entity (**ADR-006**) |
| **AT-12** | No module writes an entity it does not own | ownership violation (OI1/OI6) |

---

## 4. Determinism checklist (**D1** — the keystone)

Tick these for **any** module that persists data or generates source:

- [ ] Every emitted collection is **sorted** by a stable key.
- [ ] **No** wall-clock timestamps in persisted data or generated source (report timestamps are **pinned to the revision**).
- [ ] **No** absolute paths (project-relative only).
- [ ] **No** PIDs, hostnames, usernames, temp-file names, or memory addresses.
- [ ] **No** hash-map / set iteration order leaking into output.
- [ ] **No** thread-completion order leaking into output.
- [ ] **No** locale-dependent behavior (case folding, number formatting, collation).
- [ ] Ids are **content/structure-derived**, stable across runs.
- [ ] Parallel merge is **order-independent** (sort, or use a commutative union).
- [ ] The **double-run test** (run twice, diff hashes) passes.
- [ ] The **cross-OS** and **cross-locale** determinism tests pass.

> ⚠️ **Known gaps you must NOT paper over:** float canonicalization (**AR-10**) and interning concurrency (**AR-05**) are **deferred with owners**. If D1 flakes and traces to one of these, **escalate** — do not add a local hack. A private fix here becomes the de-facto architecture.

---

## 5. Definition of "done" for the **product** (not just a module)

- [ ] The four **"stop everything"** tests pass (`AcceptanceCriteria.md` Part C):
  - [ ] AI uninstalled ⇒ full pipeline, byte-identical
  - [ ] Run twice ⇒ byte-identical
  - [ ] Cycle corpus ⇒ nothing hangs or overflows
  - [ ] **Add GCC ⇒ zero core change**
- [ ] End-to-end: a real TASKING project → UUT → stubs+driver → build → run → verdict → coverage → report.
- [ ] Works **offline / air-gapped**.
- [ ] All 12 architecture tests green.

---

## 6. When you are blocked

**Do not decide. Escalate.** (`README.md §6`)

1. Contract → 2. IDM v1.1 → 3. Architecture v1.1 → 4. ADR log / Engineering Decisions → 5. `MigrationNotes.md §5` → 6. **Raise an Architecture Question.**

> An undocumented decision made in code is exactly how compiler-independence, determinism, and AI-isolation erode. Every one of the 24 review findings was a decision someone *would* have made silently. **Escalating is the job, not a failure of it.**
