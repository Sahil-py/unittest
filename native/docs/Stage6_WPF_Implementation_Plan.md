# Stage 6 — WPF Implementation Plan

Converts the frozen Stage 5 / 5.1 / 5.2 / 5.3 product design into an implementation-ready engineering
architecture. **No redesign. No code. No XAML.**

**Readiness verdict: READY TO IMPLEMENT** — Phases 1–4 may start immediately; Phase 5 depends on a native
workstream that must start in parallel on day one (§14, §16).

---

## 0. Key finding — the migration problem is already solved

`managed/CanDoIt.Engine.Interop/CanDoIt.Engine.Interop.csproj` **already multi-targets `net48;net8.0`**, is
`x64`, deterministic, warnings-as-errors, and is documented as *"THE ONLY PROJECT IN THE PRODUCT THAT MAY
CONTAIN DllImport"* — enforced by an architecture test.

**Consequence:** a .NET 8 WPF application can reference the existing interop assembly **today, unchanged**.
There is no P/Invoke to rewrite, no marshalling to re-derive, no ABI binding to port. The insurance policy
written into that csproj has now paid out exactly as intended.

Three constraints follow and are non-negotiable:

1. **Test Studio targets `x64`**, never `AnyCPU` — `Engine.dll` is x64; a 32-bit host fails with
   `BadImageFormatException`.
2. **The DllImport rule extends unchanged.** Test Studio adds no P/Invoke of its own; all native access goes
   through `CanDoIt.Engine.Interop`.
3. **The ABI version check stays.** `AbiVersion.IsCompatible` is already the pattern (see
   `BackendGateway.Engine()`); Test Studio reuses it and fails *informatively*, never with a crash.

---

## 1. Solution architecture

```
        ┌──────────────────────────────────────────────┐
        │  CanDoIt.TestStudio            (WPF WinExe)  │  Views · Controls · Themes · App
        └───────────────┬──────────────────────────────┘
                        │ references
        ┌───────────────▼──────────┐   ┌──────────────────────────┐
        │ ...TestStudio.ViewModels │──▶│ ...TestStudio.Core       │  models · contracts
        └───────────────┬──────────┘   └───────────▲──────────────┘
                        │                          │
        ┌───────────────▼──────────────────────────┴──┐
        │ CanDoIt.TestStudio.Services                 │  implementations
        └───────────────┬─────────────────────────────┘
                        │
        ┌───────────────▼─────────────┐
        │ CanDoIt.Engine.Interop      │  EXISTING — net48;net8.0, the only DllImport
        └───────────────┬─────────────┘
                        │
                   Engine.dll  (flat C ABI)  →  Native Engine
```

**Dependency rule (enforced by test):** arrows point one way only. `Core` references nothing.
`ViewModels` never references `PresentationFramework` or `Services` implementations. `Services` never
references `Views`.

---

## 2. Project structure

**Five new projects, not eight.** The brief warned against unnecessary fragmentation, and three of the
suggested projects earn their keep only as folders.

| Project | Target | Contains | Why it exists |
|---|---|---|---|
| **CanDoIt.TestStudio** | `net8.0-windows`, `UseWPF=true`, WinExe, x64 | `App`, Views, Controls, Themes, composition root | Views, Controls and Themes are all XAML, change together, and cross-assembly `pack://` ResourceDictionary URIs add real friction for no benefit. **Merged deliberately.** |
| **CanDoIt.TestStudio.ViewModels** | `net8.0-windows`, **`UseWPF=false`** | All ViewModels, commands | **The critical separation.** `UseWPF=false` gives `ICommand`/`INotifyPropertyChanged` without controls, so a ViewModel *structurally cannot* reference a View. Testability becomes a compile-time property, not a convention. |
| **CanDoIt.TestStudio.Core** | `net8.0` | Domain models, service *interfaces*, `DocumentId`, `CommandIds`, validation types | Zero dependencies. Shared contract between ViewModels and Services; the seam that lets either be faked. |
| **CanDoIt.TestStudio.Services** | `net8.0-windows` | Backend gateway, persistence, layout, settings, search, validation | Implementations behind Core interfaces. Separate so ViewModel tests never load the engine. |
| **CanDoIt.TestStudio.Tests** | `net8.0-windows` | xUnit — ViewModel, service and **architecture** tests | Architecture tests preserve the rules above, matching existing repo discipline. |

**Rejected as separate projects:** `Views`, `Controls`, `Themes` (folded into the app — XAML cohesion),
`Infrastructure` (indistinguishable from Services in practice; two vague names invite arbitrary placement).

**Carried forward from Stage 4 P1** (validated, WinForms-free, retarget only): `WorkspaceModel`,
`UserSettings`, `WorkspaceStore` (atomic writes, corrupt→reported), `AppCommands`, `BackendGateway`
capability reporting.

---

## 3. MVVM architecture

**Library: `CommunityToolkit.Mvvm`.** Source-generated observables and commands, no framework lock-in, no
ReactiveUI concept load. `ObservableObject`, `[ObservableProperty]`, `[RelayCommand]` with built-in async +
cancellation.

**Rules**
- A ViewModel never references a View, `Dispatcher`, `MessageBox`, or a WPF control type.
- A ViewModel never calls `CanDoIt.Engine.Interop` directly — only Core service interfaces.
- User interaction goes through `IDialogService`; there is no other route to a dialog.
- ViewModels are constructor-injected; document ViewModels come from factories.

---

## 4. ViewModel hierarchy

| ViewModel | Responsibility | Explicitly **not** its job |
|---|---|---|
| `ApplicationViewModel` | App lifetime, theme, global commands, ABI/engine availability, exit | Holding selection or documents |
| `WorkspaceViewModel` | Panel composition, workspace modes (`Ctrl+1..4`), layout save/restore | Panel contents |
| `ExplorerViewModel` | Domain tree (Project→Environment→Unit→Function→Test), lazy children, filter, badges | Owning selection — it *sets* and *observes* `ISelectionContext` |
| `BreadcrumbViewModel` | Five-segment path + sibling dropdowns | Independent state — pure projection of `ISelectionContext` |
| `DocumentHostViewModel` | Open documents, tab order, activation, pinned/preview, close/save prompts | Document content |
| `TestEditorViewModel` | Stage 5.3 sections; child VMs: `InputsVM`, `StubBehaviourVM` (+ `StubRowVM`), `CallOrderVM`, `ExpectedVM`, `RequirementsVM` | Rendering; validation *rules* (delegates to `IValidationService`) |
| `EnvironmentEditorViewModel` | Units/roles, includes, defines, toolchain, stub policy, live validation | Wizard steps — there are none |
| `SourceViewerViewModel` | Read-only source, scroll-to-CUT, search, bookmarks | Editing |
| `GeneratedCodeViewModel` | Read-only artefact, banner, link to owning test | Editing — enforced by type (§9) |
| `ResultsViewModel` | Current run outcomes, failures-first, filter, `F8` walk | Running tests |
| `HistoryViewModel` | Run timeline, trends, run-vs-run compare | Storage |
| `DiffViewModel` | Expected vs actual, run vs run | Diff algorithm (delegates to DiffPlex) |
| `PropertiesViewModel` | Read-mostly metadata for `ISelectionContext` | Being an editing surface (Stage 5 forbids it) |
| `ProblemsViewModel` | Aggregated diagnostics, severity, navigate-to-source | Producing diagnostics |
| `OutputViewModel` | Append-only log, virtualized, filter | Interpreting output |
| `RunProgressViewModel` | Phase/progress/cancel | Execution |
| `StatusBarViewModel` | Ambient state projection | Owning any of it |
| `CommandPaletteViewModel` / `QuickOpenViewModel` | Fuzzy search over `ICommandRegistry` / `ISearchService` | Executing work directly |

**God-object avoidance:** `TestEditorViewModel` is the largest risk. It is decomposed into five child VMs by
Stage 5.3 section, each independently testable; the parent only coordinates and owns dirty state.

---

## 5. Service architecture

All interfaces in `Core`; implementations in `Services`.

| Service | Responsibility | Lifetime |
|---|---|---|
| `IEngineGateway` | **The single door to native.** Wraps `CanDoIt.Engine.Interop`; async, cancellable; reports capabilities with reasons | Singleton |
| `IProjectService` | Open/create/save `.cdiproj`; environments; derived-root management | Singleton |
| `ISelectionContext` | **The single source of current Project/Environment/Unit/Function/Test** + change events | Singleton |
| `INavigationService` | Navigate-to (any node), back/forward history, reveal-in-explorer | Singleton |
| `IDocumentService` | Open/close/activate/save; preview & pinned tabs; dirty tracking | Singleton |
| `ILayoutService` | Docking layout persistence, workspace modes, reset | Singleton |
| `ISettingsService` | Theme, MRU, window state, preferences, search history | Singleton |
| `IThemeService` | Dark/light switching over token dictionaries | Singleton |
| `IDialogService` | The **only** route to modals and OS pickers | Singleton |
| `ISearchService` | Quick Open index over functions/tests/files | Singleton |
| `IValidationService` | Live + deferred validation → `IProblemSink` | Singleton |
| `ICommandRegistry` | One definition per command; feeds menu, toolbar, palette, shortcuts | Singleton |
| `INotificationService` | Toasts, progress, inline messages | Singleton |

**Post-ABI additions** (interfaces defined in Phase 1, implementations in Phase 5):
`IRunService`, `IHistoryService`, `ISelectionStrategyService` (CBT), `ICoordinatorService`.

Defining those interfaces early is what makes Phase 5 an *implementation swap* rather than a redesign — the
ViewModels, empty states and commands are written against them from Phase 1.

---

## 6. Navigation design

All four mechanisms — Explorer, breadcrumb, Quick Open, Command Palette — resolve to **one operation**:

```
INavigationService.NavigateTo(NavigationTarget)   // {Project, Environment, Unit, Function, TestCase}
        │
        ├─▶ ISelectionContext.Set(...)      ← the single source of truth
        ├─▶ IDocumentService.OpenOrActivate(...)
        └─▶ push onto navigation history    (Alt+←/→)
```

No navigation path mutates selection directly. This is the structural answer to Stage 5's requirement that
selection be global and single-sourced — two panels *cannot* disagree, because neither owns the state.

---

## 7. Docking architecture

**Framework: AvalonDock (`Dirkster.AvalonDock`).** Mature, actively maintained, XML layout serialization
built in, supports dock/float/auto-hide/tabbed-documents natively. Building this is weeks of work for a
solved problem; the alternatives (custom, or a paid suite) are worse on cost or licensing.

| Concern | Approach |
|---|---|
| Tool windows vs documents | AvalonDock's `LayoutAnchorable` (tools) / `LayoutDocument` (documents); bound to `WorkspaceViewModel` collections |
| **Workspace modes** | A mode = a **named layout snapshot** applied by `ILayoutService`. Modes only show/hide; no functional change (Stage 5.2 §6) |
| Manual adjustment | Persisted **per project, per mode**; `Reset Layout` restores the mode default |
| Layout persistence | Serialized XML + a **layout schema version**; on version mismatch or parse failure, fall back to the default layout and log — never crash on a stale layout file |
| Panel bar | Custom 24px strip bound to the same collections; not an AvalonDock feature |

---

## 8. State management

| State | Sole owner | Observers |
|---|---|---|
| Current Project | `IProjectService` | everything |
| Selected Environment/Unit/Function/Test | `ISelectionContext` | Explorer, breadcrumb, Properties, run target, status bar |
| Open documents, pinned, preview, dirty | `IDocumentService` | DocumentHost, title bar, close prompts |
| Workspace layout & mode | `ILayoutService` | Workspace, panel bar |
| Theme, MRU, window state, prefs, search history | `ISettingsService` | App, Welcome, Quick Open |
| Diagnostics | `IValidationService` | Problems, editors, Explorer badges |
| Last run results | `IRunService` *(Phase 5)* | Results, status bar, Explorer badges |

**Rule: no ViewModel stores a copy of state it does not own.** It holds a reference and observes change
notifications. Every "the two panels disagree" bug traces back to a violation of this line.

---

## 9. Document management

- **`DocumentId` has value equality** ⇒ opening an already-open document **activates** it rather than
  duplicating. (Validated in the P1.6 spike; carried forward.)
- **Preview tabs** — single-click from Explorer opens *italic preview*, reused by the next preview;
  double-click or edit promotes to permanent. Prevents 40 stale tabs during exploration.
- **Pinned tabs** — pinned documents sort first and are exempt from preview reuse and Close-All.
- **Read-only is structural** — `GeneratedDocumentViewModel` is `sealed` and exposes no mutation API.
  Editing generated code is *unrepresentable*, not merely disabled (Stage 5.1 §8 signal 3).
- **Unsaved changes** — dirty dot in the tab (never `*`, which collides with C identifiers); prompt on close
  with Save / Discard / Cancel; Save All is one command.
- **Async load** — every document renders its loading state first; nothing blocks the UI thread.

---

## 10. Backend integration plan

```
ViewModel ──async──▶ Core interface ──▶ Service impl ──▶ CanDoIt.Engine.Interop ──▶ Engine.dll
   (no engine types)      (contract)        (marshalling,        (DllImport)
                                             error mapping)
```

**Rules**
1. Engine types never appear above `Services`. ViewModels see Core models only.
2. Every engine call is `Task<T>` + `CancellationToken`, even where the native call is currently synchronous
   — so Phase 5's real cancellation needs no signature churn.
3. `IEngineGateway` reports capability with a **reason** when unavailable (existing `BackendGateway` pattern).
   The UI asks before offering an action; an action that fails on click is worse than one visibly unavailable.
4. **Pre-ABI**, `IRunService`/`IHistoryService`/CBT/Coordinator implementations return
   `Unavailable(reason)`; panels render Stage 5.1 §12 empty states. **No fake data, no inert controls.**
5. **Post-ABI**, only the implementations change. Interfaces, ViewModels, commands and empty states are
   already correct.

---

## 11. Threading strategy

| Concern | Design |
|---|---|
| **Engine calls are never free-threaded** | `CandoItEngine` wraps a native `SafeHandle`; the engine is **not documented thread-safe**. All engine access is serialized through a **single dedicated worker** (a one-at-a-time scheduler inside `IEngineGateway`). Concurrent native entry is the fastest way to produce irreproducible crashes — this is the most important rule here. |
| UI thread | Only rendering and VM property updates. **No engine call, no file I/O, no parsing.** |
| Long operations | Analysis, build, run — background, cancellable, with progress. Analysis is deliberately slow (it probes toolchains); it must never look like a hang. |
| Progress | `IProgress<T>` captured on the UI `SynchronizationContext`; ViewModels update directly. Phase 5 maps native `ProgressCallback` onto this — already shaped for it. |
| Cancellation | `CancellationToken` end-to-end from Phase 1. Pre-ABI: cooperative at the service boundary. Post-ABI: native cancellation flag (ADR-029 shape). |
| Async commands | `[RelayCommand]` async with `CanExecute` gating re-entry; busy state per operation, not global. |
| Errors | Never swallowed; mapped (§12) and surfaced. `async void` is banned outside event handlers. |

---

## 12. Validation architecture

Two tiers, one sink (Stage 5.3 §10):

| Tier | Runs | Examples | Latency |
|---|---|---|---|
| **Live (structural)** | In-ViewModel, on every edit | missing input, `min_calls > max_calls`, duplicate arg rule, call order naming an unconfigured stub | instant |
| **Deferred (engine-backed)** | Debounced ~300ms, cancellable, background | C type validity, `CDI-CONFIG-*` environment validation, oracle classification | sub-second |

Both publish to `IValidationService` → `IProblemSink`, producing one diagnostic stream with
`{Code, Severity, Message, Target, QuickFix?}`.

**Consumers:** inline field markers → section banners → Problems panel → Explorer badges. Every diagnostic
navigates to its exact field. Severity is glyph + colour, never colour alone. A collapsed section still shows
its worst severity, so collapsing can never hide a problem.

---

## 13. Persistence strategy

| Data | Location | Format | Failure policy |
|---|---|---|---|
| Project (`.cdiproj`) | user's project folder | JSON, versioned | corrupt → **reported**, never silently replaced |
| Derived artefacts | `<project>/.candoit/` | engine-owned | git-ignored; safe to delete |
| Workspace layout | `.candoit/layout.xml` | AvalonDock XML + schema version | mismatch → default layout, logged |
| Theme, MRU, window state, prefs, search history | `%APPDATA%/CanDoIt/` | JSON | corrupt → defaults, never throws |

**All writes are atomic** (temp + move), reusing the P1 `WriteAtomic` pattern. Intent (project) and derived
state (`.candoit/`) stay separated — the rule that makes the project folder safe to commit.

---

## 14. Dependency injection

**Yes — `Microsoft.Extensions.DependencyInjection`.** Standard for modern .NET, minimal ceremony, brings
`ILogger` and options without a heavyweight framework. Prism/Autofac add concepts this app does not need.

| Lifetime | Applies to |
|---|---|
| **Singleton** | All services in §5; shell ViewModels (`Application`, `Workspace`, `Explorer`, `StatusBar`, `Properties`, `Problems`, `Output`) |
| **Transient** | Document ViewModels (one per open document), dialog ViewModels |
| **Factory** | Document VMs needing runtime arguments — inject `Func<DocumentId, TDocumentViewModel>` |

**Composition root: `App.xaml.cs` only.** Constructor injection everywhere; **no service locator**, no
`ServiceProvider` static. Registration is grouped per layer (`AddCore()`, `AddServices()`, `AddViewModels()`)
so the graph stays readable as it grows.

---

## 15. Incremental development plan

**Phase 0 — ABI Extension (NATIVE, parallel, starts day one).** Export BuildApi, History, CBT, Coordinator:
opaque session handles, progress callback, cancellation flag, Product-safe results (ADR-029 §M1). **This is
the critical path for Phase 5 and is not UI work.** If it starts when Phase 5 starts, Phase 5 stalls.

| Phase | Delivers | Usable outcome |
|---|---|---|
| **1 — Shell** | Solution, DI, token dictionaries (Stage 5.1 §14), control catalogue (§6), AvalonDock, panel bar, four workspace modes, layout persistence, menus, command registry, palette, theme switching | An app that opens, docks, themes and switches layouts |
| **2 — Project & Navigation** | Project open/create/save, `ISelectionContext`, Explorer (domain-model tree per Stage 5.2 §2.4), breadcrumb, Quick Open, navigation history, MRU, settings persistence | **Open a real project and navigate it** |
| **3 — Viewers** | Source Viewer (AvalonEdit, read-only), Generated Code Viewer (three read-only signals, correct per-unit naming), Properties, Output, document management (preview/pinned/dirty) | **Read source and generated artefacts** |
| **4 — Test Editor** | All Stage 5.3 sections; Inputs (all types incl. globals), Rich Stub editor (all six capabilities), Call Order, Expected (return + globals), Requirements, Rationale, Environment Editor, full validation, Problems | **Author tests and generate harnesses — genuinely useful without Run** |
| **5 — Execution** *(needs Phase 0)* | `IRunService`/`IHistoryService`/CBT/Coordinator implementations, run bar, Results, Run Progress, History, Diff, cancellation, progress | **The complete edit→run→inspect→fix loop** |
| **6 — Hardening** | Accessibility audit (greyscale, DPI 125/150/200%, screen reader), performance (10k-test synthetic project), light-theme contrast pass on hardware, error-path testing | Release quality |

**Ordering correction:** the brief placed project loading in Phase 4, after the Explorer. The Explorer cannot
populate without a loaded project, so loading moves to Phase 2. This is a dependency fact, not a preference.

---

## 16. Risk assessment

| # | Risk | Sev | Mitigation |
|---|---|---|---|
| R1 | **Phase 0 (ABI) slips** → Phase 5 blocked | **High** | Start day one, parallel to Phase 1. Phases 1–4 ship without it; empty states already specified. Track as the programme's critical path |
| R2 | **Native engine not thread-safe** → sporadic crashes | **High** | Serialize all engine access through one worker in `IEngineGateway` (§11). Never call concurrently, even when it appears to work |
| R3 | x64/AnyCPU mismatch → `BadImageFormatException` | Medium | `PlatformTarget=x64` on every project; architecture test asserts it |
| R4 | `Engine.dll` / ABI version drift | Medium | Reuse the existing `AbiVersion.IsCompatible` check; fail informatively at startup, never crash |
| R5 | AvalonDock layout schema drift across releases | Medium | Version the layout file; on mismatch fall back to default and log |
| R6 | DataGrid/tree performance at 5–10k tests | Medium | Virtualization from day one; measure against a synthetic 10k-test project **in Phase 2**, not Phase 6 |
| R7 | `TestEditorViewModel` becomes a god object | Medium | Decomposed into five section VMs by design (§4); enforce by test |
| R8 | Layer erosion (engine types leaking upward) | Medium | Architecture tests: Core references nothing; ViewModels reference no WPF controls; only Interop may `DllImport` |
| R9 | Two apps (WinForms + WPF) sharing Interop | Low | Already solved by multi-targeting (§0); `Engine.dll` must be built per configuration |
| R10 | Team WPF/MVVM ramp-up | Medium | CommunityToolkit keeps the pattern small; Phase 1 is deliberately low-risk shell work |
| R11 | Over-abstraction | Low | Introduce a service on the second consumer, not speculatively |
| R12 | Light-theme contrast unverified | Low | Explicit Phase 6 hardware pass (flagged in Stage 5.1 §18) |

---

## 17. Implementation readiness report

| Criterion | Status |
|---|---|
| Product design frozen and complete | ✅ Stages 5, 5.1, 5.2, 5.3 |
| Every element traces to a backend concept | ✅ verified field-by-field in Stage 5.3 §0 |
| Interop layer available for .NET 8 | ✅ **already multi-targeted — no port required** |
| Project structure decided | ✅ five projects + existing Interop (§2) |
| Layer rules enforceable | ✅ architecture tests (§16 R8) |
| Service contracts defined, incl. post-ABI | ✅ §5 — interfaces in Phase 1, implementations in Phase 5 |
| Threading model decided | ✅ §11, incl. the serialized-engine rule |
| Phasing produces usable software each phase | ✅ §15 |
| Open architectural decisions remaining | ✅ **none** |

### Verdict

> **READY TO IMPLEMENT.** Phases 1–4 may begin immediately and require no further architectural decisions.
> Phase 5 is gated on Phase 0 (ABI extension), which is native work and **must start in parallel on day one**
> — it is the single largest schedule risk in the programme.

### Three decisions I recommend committing to now

1. **Start Phase 0 today.** It gates a third of the product and is entirely independent of UI work. Every day
   it waits is a day added to the end of the schedule.
2. **Write the architecture tests in Phase 1, not Phase 6.** The layer rules in §1 are what keep this design
   intact under delivery pressure, and the repo already proves the pattern works — the DllImport rule is the
   reason this plan needed no interop port at all.
3. **Move the 10k-test performance measurement into Phase 2.** Virtualization decisions are cheap to make
   early and expensive to retrofit; discovering a tree/grid limit in Phase 6 would invalidate Explorer and
   Results design simultaneously.

### Deferred model decisions (do not block implementation)

From Stage 5.3 — float expectations + tolerance, tags-as-widened-`category`, and the recorded non-integer
stub-return gap. Each is an additive slot in the editor; if any is rejected the corresponding control simply
does not render, and nothing else in this plan moves.
