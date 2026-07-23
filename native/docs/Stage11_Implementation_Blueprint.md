# Stage 11 — Implementation Blueprint

Executable engineering plan for the frozen Stages 5–10 architecture. **No architecture, UX,
services or patterns are introduced here.** Everything below implements what is already approved.

Assumes: five developers, starting tomorrow, on the existing codebase (5 projects, 83 tests
passing, Phases 1–3 running).

---

## Part 1 — Repository Structure

### 1.1 Target layout

The current five projects stay. Feature assemblies are added — the approved Stage 10 Part 2
module pattern — because they are what make five developers possible (§2.4).

```
candoit/
├── native/                                   C++ engine (unchanged)
│   ├── include/candoit_abi.h                 ← FROZEN contract, architect-only
│   └── docs/                                 ← specifications (canonical set, §10)
├── managed/
│   ├── CanDoIt.Engine.Interop/               ← the ONLY DllImport assembly (unchanged)
│   └── TestStudio/
│       ├── Directory.Build.props             ← house rules, one place
│       ├── CanDoIt.TestStudio.sln
│       ├── src/
│       │   ├── CanDoIt.TestStudio.Core/          net8.0 · zero dependencies
│       │   ├── CanDoIt.TestStudio.Services/      net8.0 · Core only
│       │   ├── CanDoIt.TestStudio.ViewModels/    net8.0 · SHELL ViewModels only
│       │   ├── CanDoIt.TestStudio/               net8.0-windows · shell, DockingHost,
│       │   │                                      themes, composition root
│       │   └── features/
│       │       ├── …Feature.ProjectExplorer/     net8.0-windows
│       │       ├── …Feature.TestAuthoring/
│       │       ├── …Feature.Execution/
│       │       └── …Feature.Search/
│       └── tests/
│           ├── CanDoIt.TestStudio.Tests/             unit + architecture
│           └── CanDoIt.TestStudio.Tests.Integration/ cross-layer, no UI automation
```

### 1.2 Dependency rules (compiler-enforced where possible)

| Assembly | TFM | May reference | Enforcement |
|---|---|---|---|
| `Core` | `net8.0` | **nothing** | Architecture test |
| `Services` | `net8.0` | Core | TFM makes WPF impossible |
| `ViewModels` | `net8.0` | Core | TFM makes WPF impossible |
| `Feature.*` | `net8.0-windows` | Core **only** | Architecture test — **never another Feature** |
| `TestStudio` (app) | `net8.0-windows` | everything + AvalonDock | The **only** AvalonDock reference |
| `Interop` | `net48;net8.0` | — | The **only** `DllImport` |

**The TFM is the enforcement mechanism.** `net8.0` cannot reference WPF, so Commandment 1 is a
compile error rather than a review comment. This pattern is already proven in the codebase.

### 1.3 Where new code belongs

| Adding | Goes in |
|---|---|
| A service **contract** | `Core/<Area>/I*.cs` |
| A service **implementation** | `Services/<Area>/` |
| A **shell** ViewModel (frame, menu, status) | `ViewModels/Shell/` |
| A **feature** ViewModel, view, template | `features/Feature.X/` |
| A document kind | The feature that owns it |
| A design token | `TestStudio/Themes/` — **only** here |
| Anything touching AvalonDock | `TestStudio/Views/DockingHost.cs` — **only** here |
| A native ABI export | `native/include/candoit_abi.h` — architect approval |

### 1.4 Resource dictionaries — split by owner (fixes a merge bottleneck)

`Themes/Tokens.Shared.xaml` · `Theme.Dark.xaml` · `Theme.Light.xaml` · `Icons.xaml` ·
`Controls.xaml` stay central and change rarely. **Each feature ships its own
`FeatureResources.xaml`**, merged at composition. Today's single `Docking.xaml` is split
accordingly — it is currently edited by everyone.

### 1.5 Internal vs public

Feature assemblies expose **only** their `IFeatureModule`. Everything else is `internal`. Core
contracts are public. `Services` implementations are public only where DI requires it, `internal`
otherwise. This makes "can I call this from my feature?" answerable by the compiler.

---

## Part 2 — Team Ownership

### 2.1 Areas

| Area | Owner | Responsibilities | Allowed deps | Forbidden | Merge risk |
|---|---|---|---|---|---|
| **Native / ABI** | Dev E | `candoit_abi.h`, 0a/0b exports, engine | — | Managed code | **None** (different language) |
| **Core & Infrastructure** | Architect | Contracts, DI, threading, persistence, logging | — | Any feature | Low — but every change is a contract change |
| **Shell & Docking** | Dev A | `IDocumentManager`, `IDockingHost`, window chrome, themes | Core | Features | **High** — freeze after M2 |
| **Workspace** | Dev B | `IWorkspaceService`, persistence, panel strip, View menu | Core | AvalonDock | Medium |
| **Explorer & Project** | Dev D | Explorer, Properties, Overview, snapshot binding | Core | Other features | Low |
| **Testing (authoring)** | Dev C→ | Test Editor, stubs, validation | Core | Other features | Low |
| **Search** | Dev C | Index, providers, Quick Open, palette | Core | Other features | Low |

### 2.2 Shared contracts (architect approval to change)

`DocumentKey` · `IDocumentManager` · `IDockingHost` · `NavigationTarget` · `ISelectionContext` ·
`IFeatureModule`/`IFeatureRegistry` · persisted schemas · `candoit_abi.h`.

### 2.3 Forbidden dependencies — the four that matter

1. Feature → Feature
2. Anything except the app → AvalonDock
3. `Core` → anything
4. Anything except `Interop` → `DllImport` *(Win32 windowing in the app excepted, documented at the call site)*

### 2.4 Merge-conflict elimination

| Hotspot today | Fix | When |
|---|---|---|
| `ServiceRegistration.cs` | Root lists modules only; each feature owns `FeatureModule.cs` | Sprint 1 |
| `Docking.xaml` | Split per feature | Sprint 2 |
| `AppCommandId.cs` | Per-feature id class, namespaced | Sprint 1 |
| `ShellWindow.xaml` | Frozen after M2; contributions via registration, never markup | M2 |

**Without these four, all five developers edit the same four files daily.**

---

## Part 3 — Milestone Breakdown

### M0 — Document Hygiene & Foundations *(3 days, whole team)*
**Objective:** remove the Stage 10 §12.4 blockers before anyone builds on them.
**Deliverables:** Stage 8.2 amendments merged into 8.1 · superseded content marked in Stages 5, 5.2, 6 · `IFeatureModule`/`IFeatureRegistry` + composition validation · CI pipeline (Part 8) · repository restructure (Part 1).
**AC:** a developer reading only the canonical set (§10) can state the correct workspace-mode, Source-Viewer and build-order answers.
**DoD:** CI green; solution restructured; existing 83 tests pass.
**Risk:** low. **Parallel:** Dev E starts ABI 0a on day 1.

### M1 — Document Core *(2 weeks · Dev A + Architect)*
**Objective:** `IDocumentManager` as a pure model; `IDockingHost` as pure translation.
**Deliverables:** `DocumentKey` **with `ViewIndex`** (D3) · open/activate/preview/pin/dirty/close/dispose · one preview slot per group · promotion-before-edit (E1) · `IDockingHost` · **furniture-only Reset** (fixes D5).
**Depends on:** M0.
**AC:** every Stage 8.2 edge case E1–E9 has a passing test; **zero WPF in the model**; documents open/close correctly in the running shell.
**DoD:** 100% of the document state machine unit-tested without WPF.
**Risk:** **highest managed risk** — this is why it is first and isolated.

### M2 — Navigation & Workspace *(2 weeks · Dev A + Dev B)*
**Objective:** navigation table implemented; workspace persistence with schema version.
**Deliverables:** `INavigationService` + history (O2 semantics) · **edges as tab groups** (D1) · panel strip · workspace/session split · schema-versioned `layout.xml` with best-effort restore.
**AC:** every row of the Stage 8.1 §4 table is verified by a test; unknown pane ids and unresolvable document keys are dropped without failing the layout.
**DoD:** `ShellWindow.xaml` frozen. **Risk:** medium — persistence schema is permanent after ship.

### M3 — Search & Commands *(2 weeks · Dev C)*
**Objective:** close Stage 8.2 O1.
**Deliverables:** search index from the snapshot · Function/Test/Unit/Command providers · Quick Open · Command Palette · breadcrumb · `WorkspaceContext` + CanExecute rework (no `RequerySuggested`).
**AC:** index builds for 18k functions within budget; ranking verified; palette enumerates the registry.
**Risk:** low.

### M4 — ABI 0a + Test Editor *(4 weeks · Dev E native, Dev C managed)*
**Objective:** the product's primary workspace.
**Deliverables:** 0a exports (snapshot read incl. rich stubs, mutation, persistence) · round-trip tests **including over-length strings** · Test Editor sections · rich stub editor · undo via inverse batches.
**AC:** author, save and reload a test against a real engine; byte-identity gates hold.
**Risk:** **highest overall.** Native half starts at M0, not M4.

### M5 — ABI 0b + Execution *(4 weeks · Dev E + Dev B)*
**Deliverables:** run/progress/cancel, Results, Execution Summary, History, Diff, failure navigation.
**AC:** the complete failure loop with **no frame geometry change** throughout.
**Risk:** medium — contract fully specified in 7.1.

**Parallelism:** M1→M2 are sequential (Dev A). M3 runs parallel from week 3. Native (Dev E) runs
independently from day 1. Dev D works Explorer/Properties/Overview continuously against Core.

---

## Part 4 — Feature Delivery Workflow

Adding **Coverage** (representative; identical for Trace Viewer, AI Assistant, Call Graph):

| Step | Action | Gate |
|---|---|---|
| **1. Requirements** | State the user question answered. Confirm engine capability exists (Coverage = M13 native, **not exported** → blocked) | **Capability honesty (Law 9)** — if unexported, stop or specify the ABI first |
| **2. Design** | Classify: furniture or document? Coverage Report = **document**; the heatmap = **decorator** on Source | Stage 8.1 §1.3 test; architect sign-off if a pane |
| **3. Registration** | New `Feature.Coverage` assembly with `CoverageFeatureModule` registering: document kind, `IDocumentDecorator` for `FunctionSource`, commands, Explorer badge provider | Composition validation passes |
| **4. Implementation** | VM + view + templates inside the feature. Core contracts only. **No existing ViewModel is modified** | Architecture test: no Feature→Feature reference |
| **5. Testing** | Unit: VM logic, decorator contribution. Integration: registration + document open/close. **No UI automation** | Coverage targets §6 |
| **6. Integration** | Feature added to the static module list — **one line in the composition root** | CI green |
| **7. Review** | Part 7 checklist | Two approvals; architect if a contract changed |
| **8. Deployment** | Ships with the app (no plugin loading in V1) | Quality gates (Part 8) |

**The test of success:** the diff touches only `features/Feature.Coverage/**` plus one line in
the module list. If it touches `FunctionSourceViewModel`, the decorator seam has failed and the
PR is rejected.

---

## Part 5 — Coding Standards (architecture-enforcing only)

| # | Rule | Enforces |
|---|---|---|
| S1 | Namespace mirrors assembly + folder, exactly | Navigability |
| S2 | Constructor injection only; **no static/service-locator access** | A9 |
| S3 | `Core`/`Services`/`ViewModels` target `net8.0` — never widen to `-windows` without architect approval | Layer seam |
| S4 | Every subscription has a matching unsubscribe in `Dispose`; every document VM is `IDisposable` | W1 leak |
| S5 | Services use `ConfigureAwait(false)`; **any event that may reach the UI is marshalled via `IUiDispatcher`** | Already caused one live bug |
| S6 | Engine calls only via `IEngineGateway`, always `async` + `CancellationToken`, never on the UI thread | A13, N9 |
| S7 | **Never replace a `ControlTemplate` that carries behaviour.** Restyle with setters | **Learned twice** — AvalonDock pane, MenuItem |
| S8 | Command gestures declared on the command; never in XAML | One definition |
| S9 | No `CommandManager.RequerySuggested` | A8 |
| S10 | Colours/sizes/fonts referenced by design-token key; no literals outside `Themes/` | Design system |
| S11 | Expected failures return typed results; exceptions are for faults only | Error model |
| S12 | Every disabled control carries a reason string | Stage 5 §12 |
| S13 | Collections >200 items are virtualized; bound collections are built off-thread and assigned once | Perf |
| S14 | Persisted fields require a schema decision in the PR description | Part 4 versioning |

---

## Part 6 — Testing Strategy

| Layer | Test | Never test | Target |
|---|---|---|---|
| **Core** | Models, identity, value equality, result types | Nothing to mock — it is data | **95%** |
| **Services** | Policy, state machines, failure paths, cancellation | Real engine, real filesystem beyond temp dirs | **90%** |
| **ViewModels** | Presentation logic, command enablement, empty states | Rendering, visual tree | **85%** |
| **Features** | Registration, VM logic, decorator contribution | Other features | 80% |
| **Docking host** | That it translates model→AvalonDock calls | AvalonDock's own behaviour | Smoke only |
| **Architecture** | Dependency rules, DllImport, WPF references, template-replacement, `RequerySuggested` | — | **All laws** |
| **Native** | Existing engine suite; **ABI round-trip incl. over-length strings** | — | Maintained |
| **Integration** | Open→Explorer→select→Properties; run→results→failure→test | Anything needing a mouse | Key flows |
| **Performance** | 18k-function index; 100k-node tree; 120k-test snapshot | Micro-benchmarks | Budgeted |
| **UI automation** | **Smoke only**: launches, opens sample, no crash | Drag/drop, docking, layout | 1 test |

**Explicitly never automated:** drag-docking, float, auto-hide, maximize. These are verified by a
**manual checklist per release** (Stage 8.2). Attempting to automate them produces flaky tests
that get disabled, which is worse than an honest manual step.

---

## Part 7 — Code Review Checklist

**Architecture**
- [ ] No new AvalonDock reference outside the app project
- [ ] No new `DllImport` outside Interop
- [ ] No Feature→Feature reference
- [ ] No `Core` dependency added
- [ ] No service locator / static state

**Documents & Navigation**
- [ ] Documents opened only via `INavigationService`
- [ ] `DocumentKey` used for identity; no duplicate-document path
- [ ] Preview/pinned decided by the browse/work rule
- [ ] Every document VM is `IDisposable` and unsubscribes

**Workspace & UX**
- [ ] **No automatic geometry change**
- [ ] Global selection written only by navigation
- [ ] Disabled controls give a reason
- [ ] No capability shown the engine lacks
- [ ] No `ControlTemplate` replaced (setters only)

**Threading & Lifetime**
- [ ] No engine call on the UI thread
- [ ] Background→UI events marshalled via `IUiDispatcher`
- [ ] `CancellationToken` accepted and honoured

**Quality**
- [ ] Tests added at the layer's target
- [ ] Persisted change carries a schema decision
- [ ] Architecture tests pass
- [ ] Collections >200 virtualized

---

## Part 8 — CI/CD Pipeline

```
1  Restore            managed + native
2  Build managed      /warnaserror  (Directory.Build.props)
3  Build native       MSBuild x64 Debug+Release
4  Static analysis    analyzers, nullable, style
5  ARCHITECTURE TESTS ← runs early: fails fast and cheap
6  Unit tests         managed
7  Native tests       existing engine suite
8  Integration tests  managed, temp dirs only
9  Performance gates  index build, snapshot load, tree build
10 Smoke test         launch app, open sample, exit cleanly
11 Package            app + Engine.dll (matched configuration)
12 Artifact           versioned, with the manual docking checklist attached
```

**Quality gates (block merge):** any build warning · any architecture-test failure · any test
failure · coverage below layer target · performance regression >20% · **native/managed
configuration mismatch** (x64 Debug app with Release engine is the classic packaging failure).

**Agent requirement:** Windows with a desktop session — the smoke test launches a real window.
Headless agents cannot run step 10.

---

## Part 9 — Risk-Based Implementation Order

| Component | Risk | Complexity | Coupling | Value | Order |
|---|---|---|---|---|---|
| **ABI 0a** | **Highest** | High | Low | **Highest** | **Start day 1** (parallel) |
| **DocumentManager** | High | High | **Highest** | High | **M1 — first managed work** |
| DockingHost | Medium | Medium | High | High | M1 |
| Workspace persistence | Medium | Medium | Medium | Medium | M2 |
| Navigation | Low | Medium | High | High | M2 |
| Search | Low | Medium | Low | High | M3 — parallelisable |
| Test Editor | Medium | **Highest** | Low | **Highest** | M4 (needs 0a) |
| Execution | Medium | High | Medium | High | M5 (needs 0b) |
| Diagnostics window | Low | Low | Low | Medium | Alongside M2 |
| AvalonDock theming | Low | Medium | Low | Medium | M2–M3, **before it calcifies** |

**First:** ABI 0a (longest pole, zero merge conflict) and DocumentManager (highest coupling, so
every later component depends on it being right).
**Delayed deliberately:** decorators and pane registration until a second consumer exists;
profiles beyond Default; document splitting.

---

## Part 10 — Developer Onboarding

### 10.1 Canonical reading (in order, ~1 day)

1. **Stage 8** — UX philosophy (*why* the app behaves as it does)
2. **Stage 8.1 + 8.2 merged** — the UX contract and invariants
3. **Stage 9** — interaction architecture (services, seams, anti-patterns)
4. **Stage 11** (this) — where code goes, how to ship a feature
5. `candoit_abi.h` header comments — the ABI doctrine
6. `Directory.Build.props` + `ServiceRegistration.cs` — house rules and the object graph

### 10.2 Read only when relevant

Stage 5.1 (design tokens) · Stage 5.3 (Test Editor) · Stage 7.1 (ABI spec) · Stage 10 (governance).

### 10.3 Historical — **do not implement from**

Stage 5, 5.2, 6, 7 contain superseded decisions (workspace modes, Source Viewer placement, build
order). They record *how* decisions were reached. **They must carry a superseded banner** (M0)
or they will be read as current.

### 10.4 Exemplars to copy

- Service + contract: `SettingsService` / `ISettingsService` (failure handling, atomic writes)
- ViewModel: `ExplorerPaneViewModel` (subscription + disposal)
- Tests: `DesignTokenTests` (source-level enforcement), `DockingIntegrityTests` (regression guard)
- Immutable model: `ProjectSnapshot`

### 10.5 Expected ramp

Day 1 canonical docs · Day 2 build, run, tests, walk the shell · Days 3–5 a small scoped change
with review · **Week 2 productive in one area** · Week 4 cross-area. First PR should be small and
touch one area.

---

## Part 11 — Sprint 1 (two weeks, five developers)

**Sprint goal:** *remove every blocker to parallel work, and land the document model.*

| # | Story | Owner | Tasks | AC |
|---|---|---|---|---|
| S1 | Merge Stage 8.2 amendments into 8.1 | Architect | Fold D1–D5, O1–O4; renumber invariants | The frozen contract contains no known defect |
| S2 | Mark superseded content | Architect | Banners on Stages 5, 5.2, 6, 7 | No document asserts a superseded decision without saying so |
| S3 | Repository restructure | Dev B | `src/`+`tests/`; feature assembly template; split `AppCommandId` | Solution builds; 83 tests pass |
| S4 | Feature module contract | Dev B | `IFeatureModule`, `IFeatureRegistry`, composition validation | Duplicate command id fails startup with a precise message |
| S5 | CI pipeline | Dev B | Steps 1–10, quality gates | PR blocked on any gate failure |
| S6 | **DocumentManager model** | Dev A | `DocumentKey` (+`ViewIndex`), states, preview slot, promotion-before-edit, dispose | Every E1–E9 edge case tested; zero WPF |
| S7 | **DockingHost skeleton** | Dev A | Model→AvalonDock translation; no policy | Documents open/close in the running shell |
| S8 | **Fix Reset Layout** (live defect) | Dev A | Furniture-only restore | Reset leaves documents and dirty state untouched |
| S9 | **ABI 0a — snapshot read** | Dev E | `cdi_project_read_tests`, `cdi_str` pool, rich stub fields, capability flags | Round-trip test incl. over-length strings |
| S10 | Explorer/Properties against Core | Dev D | Detach from ad-hoc wiring; align to contracts | No behaviour change; tests pass |
| S11 | Diagnostics window skeleton | Dev D | Services + Documents tabs | `Ctrl+Alt+D` shows live document state |

**Dependencies:** S6→S7→S8 (sequential, Dev A). S3→S4→S5 (Dev B). S9 fully independent.
S1/S2 must complete in week 1 — everything else reads them.

**Expected output at sprint end:** restructured repo with CI and quality gates; a fully
unit-tested document model driving the shell; Reset Layout fixed; the snapshot half of ABI 0a
round-tripping; no developer blocked on another's files.

**Not in Sprint 1:** navigation history, search, Test Editor, execution, theming.

---

## Part 12 — Final Readiness

### Can implementation begin immediately?
**Yes** — Sprint 1 is the answer, with S1/S2 (document hygiene) as its first task.

### Before the first commit
Canonical docs read (§10.1) · repository restructured (S3) · CI green (S5).

### Before the first merge
Architecture tests passing · Part 7 checklist applied · S1/S2 complete, so no one is coding from
a superseded specification.

### Never change during implementation
The four UX principles · the invariants · the layer map and its three seams · `DocumentKey` ·
`candoit_abi.h` compatibility rule (MAJOR never increments) · the status-vs-diagnostic
distinction.

---

## The Ten Commandments of CanDoIt Implementation

Each is drawn from a rule that has already been broken, or a seam whose loss would be
unrecoverable.

1. **Never replace a `ControlTemplate` that carries behaviour.** Restyle with setters. *(Broken twice: the AvalonDock pane style killed docking; the MenuItem template killed the View menu.)*
2. **Only `IDockingHost` touches AvalonDock — and it decides nothing.** Policy lives in `IDocumentManager`.
3. **Only `INavigationService` opens documents or sets global selection.** Four navigation paths, one implementation.
4. **The application never changes geometry automatically.** Adapt activation, never geometry — blank cells in the navigation table are prohibitions.
5. **No `DllImport` outside `CanDoIt.Engine.Interop`.** It is the ten-year insurance policy, and it has already paid out once.
6. **Managed code never parses engine data formats.** If the ABI cannot do it, extend the ABI.
7. **Every subscription has a matching unsubscribe; every document disposes.** The primary WPF leak.
8. **Engine calls are serialized, asynchronous and cancellable — never on the UI thread.** The engine is not thread-safe.
9. **Never show a capability the engine cannot perform.** Unavailable means visible, disabled, and *explained*.
10. **Persistence is best-effort.** Unknown panes and documents are dropped, never fatal — this is what lets features come and go for a decade without migrations.
