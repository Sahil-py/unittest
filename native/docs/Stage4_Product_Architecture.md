# Stage 4 — Product Architecture (Architecture Freeze)

**Design only. No implementation, no UI code, no mockups.** This is the single Stage-4 document: it defines
the product, its users, principles, workspace model, information architecture, workflows, application
architecture, technology decisions, V1 scope, and the roadmap. The backend (ADR-028 / ADR-029 / ADR-030) is
frozen and is **not** redesigned here.

**Success test for this document:** *could a new engineer build the desktop application using only this
document and the existing backend?* Section 10 lists the exact backend contract they consume, so the answer
should be yes.

---

## 1. Product vision

**CanDoIt is a professional desktop application for embedded C unit testing.** Not "a UI for the backend" —
a workbench where an embedded engineer writes, runs, and evidences unit tests against real target code, and
where the toolchain machinery is *invisible*.

The vision rests on one observation: **the backend's frozen domain model is already the user's mental
model.**

```
Environment  →  Unit (source file)  →  Function  →  Test Case
```

That is exactly how an embedded engineer thinks ("I'm testing `CalculateTorque()` in `torque.c`"), and it is
exactly what D2 froze. The product therefore does not need to invent a mental model — it needs to *expose
the existing one faithfully* and hide everything else.

**Invisible by construction.** The user must never see, name, or reason about: generated harnesses,
`BuildSignature`, `DataFingerprint`, the build cache, work directories, `cdi_config.dat`, dispatch indices,
render requests, or toolchain resolution. These are the machinery that makes the product *fast* and
*correct*; exposing them would make it feel like a build system instead of a test tool.

**But invisible ≠ silent.** Hiding implementation must never mean hiding *diagnostics*. When a build fails,
the engineer gets the real compiler error. When a stub override cannot be honoured, they are told. This
distinction — *hide the machinery, surface the meaning* — is the single most important product rule.

**Competitive frame.** VectorCAST/Tessy/LDRA define the category. CanDoIt's differentiation is not feature
count: it is **speed of the inner loop** (build-once/run-many + change-based selection are already in the
backend) and **a modern, discoverable UX** in a category known for dated, configuration-heavy tools.

---

## 2. Users

### 2.1 Embedded Software Engineer — *primary*
- **Daily workflow.** Edits C in their IDE; switches to CanDoIt to test a function they just changed; runs
  one test, reads the failure, fixes, re-runs. Dozens of times a day.
- **Goals.** Prove the function behaves; catch regressions before the target; do it without leaving flow.
- **Frustrations.** Slow rebuilds for a one-line change; hand-writing stubs for every dependency; cryptic
  cross-compiler errors; tools that demand configuration before they do anything useful.
- **Expectations.** Sub-second re-run of a single test. Edit-and-run without thinking about builds. The tool
  should feel like an IDE, not a build server.
- **Design consequence.** The inner loop (select test → run → read result) must be the fastest, most
  keyboard-driven path in the app.

### 2.2 Test Engineer
- **Daily workflow.** Works through a unit systematically — boundaries, equivalence classes, error paths;
  authors many cases per function; organises them into suites; runs the whole suite.
- **Goals.** Systematic, complete, maintainable coverage of behaviour.
- **Frustrations.** Repetitive authoring; no bulk operations; suites that are hard to organise; stub setup
  that needs code.
- **Expectations.** Efficient multi-case authoring, duplication of a case as a starting point, table-like
  editing, suite-level runs.
- **Design consequence.** The Test Editor must support fast repetition (duplicate, edit, next) and the
  SmartStub Designer must make stub behaviour configurable **without writing code**.

### 2.3 Safety / Certification Engineer
- **Daily workflow.** Periodically needs evidence: what was tested, what passed, when, against which code.
- **Goals.** Auditable, reproducible evidence.
- **Frustrations.** Assembling evidence by hand; results that cannot be reproduced; no history.
- **Expectations.** Durable run history, stable test identity over time, exportable results.
- **Design consequence.** History is a first-class product surface (not a debug log), and test **identity**
  must be stable and human-meaningful.

### 2.4 Team Lead
- **Daily workflow.** Checks status; asks "what's failing and since when?"; runs the full suite before a
  milestone.
- **Goals.** Confidence and trend visibility.
- **Frustrations.** No overview; no sense of direction of travel.
- **Expectations.** An at-a-glance summary across environments; failure trends.
- **Design consequence.** A project-level results summary and per-test history trend.

---

## 3. Product principles

Every future UI decision must satisfy these. Each earns its place.

1. **Project-first.** The user opens a *project*, not a file or a compiler. All state hangs off it.
2. **Test-centric.** The **test case** is the unit of work, addressed by stable identity
   (`unit → function → name`), never by index or path.
3. **Fast feedback.** Running one test must feel instant. The backend already builds once and runs many;
   the UI must never squander that (no gratuitous full-suite runs, no blocking dialogs).
4. **Zero generated-code editing.** Generated harnesses are *derived*. They may be **viewed read-only**
   (trust), never edited. The model is the only source of truth.
5. **Hide machinery, surface meaning.** Never expose signatures/caches/harnesses; *always* expose real
   compiler errors, validation problems, and unsupported configurations.
6. **Progressive disclosure.** A simple test needs a value and an expected result. Sequences, argument
   rules, and call-order expectations are one level deeper — present but not in the way.
7. **Non-destructive.** Editing changes intent; running never mutates intent. History is append-only.
   Nothing the user typed is lost by a run.
8. **Deterministic.** The same project and the same data produce the same results. No hidden state, no
   "works after a restart."
9. **Scales to real projects.** Hundreds of files, thousands of tests. Virtualised trees and lists; nothing
   loads the world.
10. **Keyboard-first.** Run, re-run, next-failure, navigate — all reachable without the mouse.
11. **One home per fact.** Every piece of information lives in exactly one place (§5).

*Deliberately excluded as a principle:* "configurable everything." Configuration is a cost; defaults that
work are the product.

---

## 4. Workspace model

### 4.1 Definitions
- **Workspace** — *machine-local, per-user session state*: which projects are open, window/dock layout,
  recent projects, preferences, toolchain profiles. **Never source-controlled. Never shared.**
- **Project** — *the shareable, source-controlled unit*: a named set of Environments plus their test data.
  This realises the "Project" concept ADR-029 reserved as a future parent of Environment.
- **Environment** — the frozen backend concept: units (with roles), stub policy, compiler configuration,
  coverage configuration — plus the tests belonging to its units.
- **Test data** — the test cases for a unit (inputs, expected results, stub configuration).

### 4.2 What is saved, and where

**Persisted and source-controlled (user intent):**
| Artefact | Content |
|---|---|
| Project manifest | name, environment list, project settings |
| Environment definition | units + roles, search list (include dirs, defines), stub policy, compiler **profile name**, coverage config |
| Test data | test cases: inputs, expected results, stub + SmartStub configuration |

**Persisted but derived (evidence — git-ignored by default, exportable):**
| Artefact | Content |
|---|---|
| Run history | sessions, per-test outcomes, statistics |

**Never persisted (machine-local or regenerable):**
build cache, generated harnesses, work directories, compiled executables, runtime configuration files,
resolved toolchain paths, window layout, recent list, user preferences.

> **Toolchain paths are never in the project.** This is a frozen backend decision (P2/P3): the project
> stores a *portable profile name*; the machine resolves it. It is what makes a project check out and build
> on a colleague's machine. The UI must honour it: toolchain locations live in **user settings**, never in
> the project file.

### 4.3 Recommended on-disk format

**JSON, text, diffable, deterministic key order** — the backend already serialises this way, and it makes
projects review-able in a pull request.

```
MyProject/
  MyProject.cdiproj                  # project manifest (JSON)
  environments/
    EngineControl/
      environment.json               # environment definition (intent)
      tests/
        torque.tests.json            # test data, one file per unit
        limiter.tests.json
  .candoit/                          # DERIVED - git-ignore by default
    history/                         # run history (evidence; exportable)
    cache/                           # build cache, work dirs, executables
    logs/
```

Workspace state (recent projects, layout, preferences, toolchain profiles) lives per-user under
`%APPDATA%/CanDoIt/`. **Rationale:** one folder to commit, one folder to ignore, and the boundary between
*intent* and *derived* is visible in the directory structure itself.

---

## 5. Information architecture

Each fact has exactly one home. The recurring duplication risk in this domain is **stub configuration**,
which genuinely has two different meanings; the backend already separates them, and so must the UI:

| Concept | Meaning | Single home |
|---|---|---|
| **Stub policy** | *which* functions are stubbed (per environment) | Environment → Stub Configuration |
| **Stub behaviour** | *what a stub does in one test* (returns, sequences, expectations) | Test Case → SmartStub Designer |

Surfaces:

- **Project Explorer** (primary navigation tree)
  `Project → Environment → Unit → Function → Test Case`, plus per-environment nodes for
  *Stub Configuration* and *Environment Settings*.
- **Test Editor** — the selected test case: inputs, expected results, its stub behaviour.
- **SmartStub Designer** — deeper stub behaviour authoring for the selected test.
- **Run & Results** — live progress and per-test outcomes of the current run.
- **History** — runs over time; per-test trend; run comparison.
- **Problems** — validation issues, unsupported configurations, build failures (actionable, navigable).
- **Output** — the raw build/run log (the escape hatch, deliberately not the primary surface).
- **Settings** — preferences and machine-local toolchain profiles.
- **Generated Harness (read-only)** — an on-demand, non-editable view for trust and debugging.

---

## 6. User workflows

Described from the user's point of view. No implementation appears in any of them — that is the test of a
correct workflow.

**Create a project.** Choose *New Project*, give it a name and a folder. The project opens empty with a
single prompt: *add an environment*.

**Add an environment / import existing code.** Point at the source folder; select the files to test; add
include directories and preprocessor defines if the code needs them; pick a toolchain. CanDoIt analyses the
code and shows the units and the functions it found. If something is wrong (a missing include path, an
unconfigured toolchain), the engineer sees exactly what and why, with a fix.

**Create a test.** Select a function; choose *New Test*. Name it. Fill in parameter values and the expected
result. Save. Nothing is built and nothing is compiled *as far as the user is concerned* — the test simply
exists.

**Edit a test.** Select it, change a value, save. Then run it. The change takes effect immediately; the user
never learns whether that required a rebuild. (It does not — stub behaviour is data — but that is the
backend's business.)

**Configure a stub.** For a test whose function calls a dependency, set what that dependency returns. The
simple case is one value.

**Configure a SmartStub.** For richer behaviour: return a *different value on each call*; return a value
*only when an argument matches*; require a dependency to be called a certain number of times, or in a
certain order. All of this is filled in, never coded.

**Run a single test.** Select and run. Progress appears immediately; the result appears in the results
surface and against the test in the tree. This is the fastest path in the product.

**Run a suite / environment / project.** Same gesture at a higher node. Progress is per-test and
cancellable; partial results are kept if cancelled.

**Run changed tests.** Choose *Run Impacted*. CanDoIt selects the tests affected by what changed — and
**explains why each test was selected** (changed unit, failed last time, never executed). The engineer can
preview the selection before running it.

**View results.** Pass/fail per test, filterable to failures only; failure count and duration at a glance.

**Investigate a failure.** Open the failing test to see expected versus actual, how many times each
dependency was called, and the raw output if wanted. Navigate to the function under test.

**View history / compare runs.** For any test: its outcome over time, and when it changed from passing to
failing. For a project: how the last runs compare.

---

## 7. Desktop application architecture

```
┌─────────────────────────────────────────────────────────────┐
│ Presentation      Views (XAML) + ViewModels (MVVM)          │  no business logic
├─────────────────────────────────────────────────────────────┤
│ Application       Use-case services: Project, Authoring,    │  orchestrates; owns
│                   Run, Selection, History, Diagnostics      │  cancellation + progress
├─────────────────────────────────────────────────────────────┤
│ Workspace         persistence: project load/save, settings, │
│ Services          recent, layout, toolchain profiles        │
├─────────────────────────────────────────────────────────────┤
│ Backend Gateway   the ONLY door to native code              │
└─────────────────────────────────────────────────────────────┘
                              │  (flat C ABI, handles + JSON/DTOs)
                              ▼
        BuildApi  →  Build Orchestrator  →  Engine        [FROZEN]
        History, Cbt, Coordinator
```

**Rules.**
- The app consumes **BuildApi and its siblings only** (History, Cbt, Coordinator). It **never** reaches past
  them into the Orchestrator or the Engine — the boundary that Wave A established exists precisely so the
  product can be built without touching the platform.
- **No engine types cross the boundary.** The gateway exchanges opaque session handles and Product-safe data
  (identities, results, statuses as text) — exactly what the M1 API was designed to expose.
- **Presentation holds no business logic.** ViewModels bind to Application-layer services; they do not call
  the gateway directly. This keeps ViewModels unit-testable with no UI and no backend.

**State management.** One in-memory source of truth per open project. ViewModels observe it; every edit goes
through the Application layer as a command (which gives undo/redo and a dirty-tracking point for free).
Results and history are read models — never edited.

**Threading and responsiveness.** Every build/run happens on a background worker. Progress events are
marshalled to the UI thread and applied incrementally, so results stream in rather than appearing at the
end. Cancellation is cooperative and always available; a cancelled run keeps its partial results. **The UI
thread never blocks on the backend** — this is the single hardest rule to retrofit later, so it is
architectural, not a nicety.

**Long-running session model.** A session (which owns the build cache) is kept alive per environment for the
lifetime of the open project. This is what makes the second and subsequent runs instant; closing the project
disposes it.

---

## 8. Technology decisions

Each is a recommendation with the reason it beats the alternatives *for this product*.

**Desktop framework — WPF (.NET, Windows).**
*Why.* This application is tree-heavy, state-heavy, and document-oriented; WPF's data binding and templating
are what make such UIs maintainable, and WinForms' lack of them is what makes them decay. It has mature
docking, theming, and DPI support that this class of tool needs. **Windows-only is acceptable for V1**: the
embedded toolchains this product targets (TASKING, and the MSVC/GCC host backends) are Windows-centric.
*Alternatives.* **Avalonia** if cross-platform becomes a requirement — the MVVM split below keeps that
migration to a view-layer rewrite rather than a rewrite. **Qt/C++** would remove the managed boundary but
costs the productivity of the .NET UI ecosystem and abandons the existing managed shell.
*On the existing WinForms Start Center (M18A):* recommend **porting it into the WPF shell** rather than
maintaining two UI stacks. It is a launcher page; the cost of porting is small and the cost of a split stack
is permanent.

**Pattern — MVVM.**
*Why.* It is WPF's grain (fighting it is expensive), and it makes the *interesting* logic — selection,
run orchestration, result aggregation — testable without a UI or a backend. Given how much this product's
value lives in workflow logic, that testability is the point.

**Docking — AvalonDock.**
*Why.* Engineers expect a VS-like layout they can rearrange and that persists. Docking is deceptively hard to
build; AvalonDock is the mature WPF option and layout persistence is built in.

**Code editor — AvalonEdit.**
*Why.* Needed for read-only source viewing and the read-only generated-harness view (and later, user code).
It is the proven WPF editor (SharpDevelop/ILSpy lineage) with syntax highlighting, folding, and large-file
performance. A full editor control is far too costly to write.

**Trees and lists — WPF `TreeView`/`DataGrid` with UI virtualisation, mandatory.**
*Why.* Principle 9. A project with thousands of tests must not realise thousands of controls. Virtualisation
must be designed in from P2, because retrofitting it after the tree is built is a rewrite.

**Logging — Serilog.**
*Why.* Structured, rolling-file logging for support and diagnosis. Diagnostics from the backend (build logs,
progress traces) are *product surfaces*; the app's own log is separate and for support.

**Theming — light and dark via resource dictionaries, following the Windows theme by default.**
*Why.* Table stakes for a tool engineers stare at all day; cheap if designed at shell level, expensive if
retrofitted through hard-coded colours.

**Plugin extensibility — NOT in V1.**
*Why.* A plugin surface is a permanent API and support burden, and no V1 user needs it. What V1 *does* is
structure the Application layer as services behind interfaces, so a future plugin host can attach without
redesign. **Deferring the mechanism while preserving the seam** is the correct trade.

---

## 9. Version 1 scope

**In scope.**
- Workspace and project: create, open, save, recent projects, preferences, machine-local toolchain profiles.
- Environments: create, import source, configure units/roles, include paths and defines, choose toolchain;
  validation and problem reporting.
- Test authoring: create, edit, duplicate, delete test cases (inputs, expected results).
- Stub configuration: per-environment stub policy; per-test stub behaviour.
- SmartStub Designer: single return, return sequence, argument rules, call-count and call-order expectations.
- Run experience: run one test / function / unit / environment / project; **run impacted (change-based)**
  with explanation; live progress; cancellation; partial results.
- Results: pass/fail, filtering, failure detail (expected vs actual, dependency call counts, raw output).
- History: per-test trend, run list, run comparison, regression highlighting.
- Diagnostics: validation problems, unsupported configuration notices, real compiler errors.
- Read-only generated-harness viewer.

**Explicitly excluded from V1** — each is deferred for a reason, not an oversight:

| Excluded | Why |
|---|---|
| Force-Real / selective linkage | Not implemented in the backend; needs multi-source harness composition |
| Parallel execution | Backend is sequential by design; V1 speed comes from caching + selection |
| Coverage visualisation | Backend supports coverage, but visualisation is a substantial product surface of its own — V1 does not surface coverage at all |
| Mutation testing | A different product capability; no backend support |
| AI assistance | Would define the product before the product exists |
| Requirements traceability | Model supports requirement links, but the workflow (import, matrix, reporting) is a milestone in itself |
| Remote / distributed execution | No backend support; changes the session model |
| CI integration | Needs a headless entry point and a stable result format — a deliberate Stage-5 item |
| Plugin system | Permanent API burden with no V1 user need (seam preserved) |
| Cross-platform | Toolchain reality is Windows-first |

**The discipline:** V1 is the *complete inner loop* — author, run, read, investigate, and trust the history.
Anything that does not serve that loop waits.

---

## 10. The backend contract the application consumes

This is the section that makes the document buildable. The app uses these and nothing below them.

**Build & run (BuildApi).** Open a session for a toolchain profile and a working location, optionally with a
history location. Against a session: **build** an environment; **run** all of its tests; or **run a selected
set** of tests identified by `(unit, function, name)`. Every call takes a **cancellation token** and a
**progress callback**, and returns a Product-safe report: whether the build succeeded (with failure stage,
message, and log when it did not), and per-test results (identity, status text, passed, duration, detail).
Sessions own the build cache, so keeping one alive is what makes re-runs fast.

**History.** An append-only store: sessions with their per-test records; queries for a test's history, its
latest and previous execution, pass/fail counts, and aggregate statistics; pruning. The session records
history automatically when given a history location.

**Change-based selection (Cbt).** Given the universe of test identities, a dependency graph, a change set,
and history, it returns a **selection plus the reason each test was selected**. Strategies (all, changed,
impacted, failed-last-time, never-executed, by identity/unit/function) compose; policies (conservative,
balanced, aggressive, always-run sets) configure them. It never builds or executes — the app feeds its
selection to *run a selected set*.

**Multi-environment (Coordinator).** Environment and project groups, execution plans, sequential scheduling
with per-environment sessions, and an aggregate report.

**Environment definition (Product model).** Units with roles, search list (source dirs, include dirs,
defines), per-function stub policy, compiler profile name and target model, coverage configuration — plus
validation that yields coded, human-readable problems.

**Test data (test model).** Test cases with inputs, expected results, and stub configuration including the
rich behaviours (sequences, argument rules, call-count bounds, call order).

---

## 11. Stage 4 roadmap

Six milestones, each independently deliverable and demonstrable.

**P1 — Workspace Foundation.** Shell, docking, theming, settings, toolchain profiles, project open/save,
recent projects, and the backend gateway with session lifecycle.
*Done when:* a project opens, its structure is visible, and the app reports a working (or missing) toolchain.

**P2 — Project Explorer.** The navigation tree; environment creation and source import; discovered units and
functions; validation surfaced in Problems.
*Done when:* an engineer can define a real environment from real source and see its functions.
*Design note:* tree virtualisation lands here, not later.

**P3 — Test Editor.** View, create, edit, duplicate and delete test cases; inputs and expected results;
dirty-tracking, save, undo.
*Done when:* an engineer can author a test and it persists in a diffable file.

**P4 — Run Experience.** Run at any level; live streaming progress; cancellation; results with pass/fail;
failure detail; Output log; **Run Impacted** with preview and reasons.
*Done when:* the complete inner loop works end-to-end and a single-test re-run feels instant.
*This is the milestone the product lives or dies on.*

**P5 — Results & History.** Run history, per-test trend, run comparison, regression highlighting, export.
*Done when:* an engineer can answer "when did this start failing?"

**P6 — SmartStub Designer.** Rich stub authoring: sequences, argument rules, call-count and order
expectations, with progressive disclosure from the simple case.
*Done when:* a stateful dependency can be tested without writing a line of code.

*Ordering rationale:* P1–P2 make the product navigable, P3–P4 make it useful (the inner loop), P5 makes it
trustworthy over time, P6 makes it differentiating. Each milestone is shippable on its own.

---

## 12. Architecture freeze

This document is the Stage-4 freeze. It defines the product, its users and principles, the workspace and
information architecture, the workflows, the application architecture and technology, the V1 boundary, the
backend contract, and the roadmap.

**No new ADR is required.** Every architectural concern raised here is either a product decision (recorded
above) or already governed by ADR-028/029/030. The one concept that is genuinely *new* — the **Project** as
a source-controlled parent of Environments — was explicitly reserved by ADR-029 as a future parent, so it
extends the frozen model rather than altering it. Should implementation reveal that Project needs behaviour
beyond grouping and persistence, that would warrant its own ADR at that time.

**Changes to this document follow the established rule:** justified by an implementation finding, a defect,
or a new requirement — never by speculative improvement.
