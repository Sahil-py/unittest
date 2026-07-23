# Stage 9 — Interaction & Navigation Architecture

The runtime architecture that delivers the frozen Stage 8 / 8.1 UX Contract, incorporating the
Stage 8.2 amendments. **Implementation-ready specification. No code.**

**Governing rule:** the UX Contract says *what* the user experiences; this document says *which
component is allowed to make it happen*. Where a feature could be built two ways, this document
picks one.

---

## 1. Runtime Architecture

### 1.1 The layer map

```
        VIEWS  (WPF, AvalonDock)          ← the ONLY layer that knows AvalonDock exists
             │  IDockingHost  ▲ user gestures
             ▼                │
        VIEWMODELS            │            ← presentation state; no WPF, no docking
             │  service contracts (Core)
             ▼
        SERVICES                           ← behaviour; WPF-free, testable
             │
        ENGINE GATEWAY → Interop → Engine
```

**Three inviolable seams:**

1. **ViewModels never touch AvalonDock.** They ask `IDocumentManager` / `IWorkspaceService`.
2. **Services never touch WPF.** They raise events; the view layer reflects them.
3. **`IDockingHost` is the only adapter between the document/workspace model and AvalonDock.** It is implemented once, in the view layer, and is the single file that changes if the docking library is ever replaced.

### 1.2 The service set — consolidated from the proposed eleven

Stage 7 (A3) flagged service explosion as a live risk. Three of the proposed services are
removed and one is split, for reasons given.

| Service | Verdict | Reasoning |
|---|---|---|
| `CommandPaletteService` | **Removed** | Not a service — it is a ViewModel over `ICommandRegistry` + `ISearchService`. A service here would own no state |
| `StatusBarService`, `NotificationService`, `ProgressService` | **Merged → `INotificationService`** | All three answer "tell the user something." Three services means three places to decide *where a message goes*, and they will drift |
| `HistoryService` | **Split — naming collision** | "History" means two unrelated things: **navigation** back/forward, and **run history** from the engine. One name for both guarantees a wrong wiring. → `INavigationService` owns navigation history; `IRunHistoryService` owns engine data |

### 1.3 Final service inventory

| Service | Purpose | Lifetime | Depends on | Owns |
|---|---|---|---|---|
| `IProjectService` | Open/close project, Recent | Singleton | Snapshot source, settings | Current `ProjectSnapshot` |
| `ISelectionContext` | **Global domain selection** | Singleton | — | Current selected entity |
| `IDocumentManager` | Document model: identity, open/close, preview/pin, dirty, active | Singleton | — | Open-document set |
| `INavigationService` | `NavigateTo` + back/forward history | Singleton | DocumentManager, SelectionContext | Navigation history |
| `IWorkspaceService` | Furniture state: show/hide, profile, reset | Singleton | — | Pane visibility model |
| `IWorkspacePersistence` | Save/load workspace vs session state | Singleton | Settings, layout store | Persisted layout |
| `ISearchService` | Aggregates `ISearchProvider`s | Singleton | Project, commands | Search index |
| `INotificationService` | Status line, toasts, progress | Singleton | UI dispatcher | Ambient message state |
| `ICommandRegistry` | One definition per command | Singleton | — | Command set |
| `IRunHistoryService` | Engine run history / trends | Singleton | Engine gateway | *(0b — deferred)* |
| `IEngineGateway` | Single door to native | Singleton | Interop | Engine handle, serialized worker |

**View-layer adapters** (implemented in the app project, contracts in Core):
`IDockingHost` · `IUiDispatcher` · `IDialogService` · `IFileDialogService` · `IThemeApplier`

---

## 2. Document Management Architecture

### 2.1 Identity — the contract

Per Stage 8.2 (D3), identity is a **triple**, correct from day one so splitting is not a
breaking change:

```
DocumentKey = (DocumentKind, SubjectKey, ViewIndex)
```

| Kind | SubjectKey | Notes |
|---|---|---|
| Welcome | `""` | Singleton |
| ProjectOverview | project path | Singleton per project |
| TestEditor | `unit + "::" + function` | One per function; a test case is a *position*, not identity |
| FunctionSource | source file path | Position is not identity (Stage 8.2 E5) |
| GeneratedHarness / Stub / Driver | unit path | |
| Diff | comparison id | |
| ExecutionSummary | run id | |
| RunHistory | subject id | |

**Rules:** `ViewIndex = 0` in V1, always. Equality is by value. **Position is never part of
identity** — navigating to the same file at a different line activates the existing document and
scrolls it.

### 2.2 State model

Every document has exactly these states; implementations may add none.

```
Created → Activated ⇄ (Preview | Pinned) → Closing → Disposed
```

| Aspect | Contract |
|---|---|
| **Creation** | `IDocumentManager.Open(DocumentKey, OpenMode)` where `OpenMode ∈ {Preview, Pinned}`. If the key is already open → **activate**, never duplicate |
| **Preview** | **One preview slot per tab group** (8.2, invariant 8). Opening a preview evicts the current preview *in that group* |
| **Promotion** | Preview → Pinned on double-click, explicit open, or **the first edit — promotion is applied BEFORE the edit** (8.2 E1). This ordering is mandatory; the reverse loses data |
| **Dirty** | Only documents declaring `CanSave` participate. Read-only kinds expose no save path (invariant 12) |
| **Closing** | Dirty → prompt Save/Discard/**Cancel**. Cancel aborts. Project close prompts **once, before** closing any document (8.2 E8) |
| **Disposal** | Immediately after close, in the same UI operation: unsubscribe all events, release content (Stage 7 W1) |
| **Restore** | Pinned keys persist per project; unresolvable keys are dropped with one Output line each |

### 2.3 The docking seam

`IDocumentManager` owns the **model**. `IDockingHost` reflects it into AvalonDock.

| Direction | Flow |
|---|---|
| **Model → View** | DocumentManager raises `DocumentOpened/Closed/Activated/PreviewChanged`; DockingHost adds/removes/activates `LayoutContent` |
| **View → Model** | User closes a tab or drags a document; DockingHost calls `DocumentManager.NotifyClosedByUser(key)` |

**The DockingHost never decides anything.** It translates. All policy — reuse, preview eviction,
dirty prompts — lives in `IDocumentManager`, where it is testable without WPF.

**This is the most important decision in this document.** If policy leaks into the DockingHost,
document behaviour becomes untestable and AvalonDock becomes unremovable.

### 2.4 Groups and splitting (post-V1, designed now)

`IDocumentManager` models **tab groups** as a list, with exactly one in V1. `Open` takes an
optional target group; preview slots are per group. Splitting later adds group creation only —
no identity, persistence or event change.

---

## 3. Navigation Service

### 3.1 The single entry point

Every navigation — Explorer click, breadcrumb, Quick Open, failure jump, back/forward — resolves
to one call:

```
INavigationService.NavigateTo(NavigationTarget)

NavigationTarget = { Entity?, DocumentKey?, Position?, OpenMode }
```

It performs, in order:

1. Set `ISelectionContext` (if `Entity` present)
2. Open or activate the document (if `DocumentKey` present)
3. Scroll to `Position` (if present)
4. Push onto navigation history
5. Raise `Navigated`

**No other component may open a document or set global selection.** That is what prevents the
four navigation mechanisms from diverging (Stage 5 §3).

### 3.2 Navigation history (Stage 8.2 O2)

Global, owned here — **never per document**. Each entry records
`(DocumentKey, Position, Entity, WasPreview)`.

| Case | Behaviour |
|---|---|
| Back to an open document | Activate + restore position |
| Back to a **closed preview** | Reopen **as preview** (evicting the current preview) |
| Back to a closed pinned document | Reopen **pinned** |
| Back to an unresolvable target | Skip it, continue back, log one Output line |
| New navigation after Back | Truncates the forward stack (browser semantics) |

Depth is bounded (recommend 50). Consecutive navigations to the same key with the same position
collapse into one entry.

### 3.3 The navigation table (authoritative — extends Stage 8.1 §4)

| Trigger | Entity | Document | Mode |
|---|---|---|---|
| Open Project | project | ProjectOverview | Pinned |
| Close Project | none | Welcome | Pinned |
| Explorer single click / arrow | node | — | — |
| Explorer double-click / Enter (function) | function | TestEditor | Pinned |
| Go to Source | function | FunctionSource | **Preview** |
| Quick Open result | entity | per kind | **Preview** |
| Breadcrumb segment | entity | — | — |
| Failure jump (F8 / click failure) | test | **TestEditor** | Pinned |
| **Build failure** (8.2 O3) | unit | **FunctionSource at error line**; activates **Problems** | Preview |
| Run completes | — | — | activate Results tab *if visible* |
| Back / Forward | restored | restored | restored |

**Deep linking** (post-V1): a `DocumentKey` + `Position` is serialisable to a URI, making
"open this test" shareable. The identity model above already supports it; no new work is needed
beyond a parser.

---

## 4. Workspace Service & Ownership

### 4.1 Who may change what

| Domain | Owner | May be changed by | Persisted by |
|---|---|---|---|
| **Furniture** (pane visibility, edge, size, float, auto-hide) | `IWorkspaceService` | **User only** — View menu, panel strip, drag, Reset, profile | `IWorkspacePersistence` (workspace) |
| **Documents** (open set, pin, active) | `IDocumentManager` | User, and `INavigationService` | Pinned keys only (workspace) |
| **Global selection** | `ISelectionContext` | `INavigationService` only | **Not persisted** (session) |
| **Window placement / theme / MRU** | `ISettingsService` | User | Global settings |
| **Scroll, caret, tree expansion, Results contents** | Owning document/pane | User | **Not persisted** (session) — except expansion, §4.3 |

**No service may write another's domain.** A feature that needs a pane shown asks
`IWorkspaceService`; it never reaches into the DockingHost.

### 4.2 Reset Layout is furniture-only (Stage 8.2 D5 — fixes a live defect)

`IWorkspaceService.ResetLayout()` restores **furniture** to factory: edges, sizes, visibility,
bottom-tab selection. It **must not** close, reorder or reactivate documents, and must never
discard unsaved work.

> Today's implementation replays a full AvalonDock snapshot, which *includes the document well*.
> That is a defect, not a design choice, and this contract supersedes it.

The DockingHost therefore needs a furniture-scoped restore path, not a whole-layout deserialize.

### 4.3 Workspace vs session (amending Stage 8.1 §6)

**Workspace (persisted):** pane geometry/visibility/edge assignment · active profile ·
bottom-tab selection · **pinned document keys** · window placement · theme · MRU ·
**expanded Explorer node paths, bounded to 200** *(amendment — at 400 units, re-expanding every
launch is a genuine daily cost, and expansion is navigation scaffolding rather than stale
content)*.

**Session (never persisted):** preview document · scroll/caret · selection · Results contents ·
Output buffer · in-flight progress · notification queue.

---

## 5. Event Architecture

### 5.1 No event bus — a deliberate rejection

A global event aggregator is rejected. It makes data flow untraceable (you cannot find a
handler without full-text search), it invites accidental coupling between unrelated features,
and it defeats compile-time refactoring.

**Instead: typed events on the owning service, subscribed explicitly through DI.** The dependency
is visible in the constructor, which is the point.

### 5.2 Publisher → subscriber table

| Event | Publisher | Subscribers |
|---|---|---|
| `ProjectOpened` / `ProjectClosed` | `IProjectService` | Explorer, DocumentManager, Search, Workspace, StatusBar, CommandRegistry (CanExecute) |
| `SelectionChanged` | `ISelectionContext` | Properties, Breadcrumb, CommandRegistry, context-sensitive features |
| `DocumentOpened/Closed/Activated` | `IDocumentManager` | DockingHost, NavigationService, StatusBar |
| `Navigated` | `INavigationService` | Breadcrumb, Recently-Viewed |
| `RunStarted` / `RunProgress` / `RunFinished` | `IRunService` *(0b)* | Results, StatusBar, RunBar, Explorer badges, RunHistory |
| `ValidationCompleted` | `IValidationService` | Problems, Explorer badges, Overview, Test Editor banners |
| `PaneVisibilityChanged` | `IWorkspaceService` | Panel strip, View menu, DockingHost |

### 5.3 Subscription rules (mandatory — Stage 7 W1)

1. Every subscriber implements `IDisposable` and **unsubscribes on dispose**.
2. Singleton → transient subscriptions (a long-lived service to a document) use **weak events** or explicit teardown. This is the primary WPF leak in the audit.
3. Handlers marshal to the UI thread via `IUiDispatcher` — **events may arrive on a background thread** (the open path uses `ConfigureAwait(false)`; this has already caused one live bug).
4. No ViewModel subscribes to another ViewModel. Ever.

---

## 6. Selection Architecture (resolves Stage 8.2 D4)

### 6.1 Two selections, deliberately distinct

| | **Global selection** | **Local selection** |
|---|---|---|
| What | The current *domain entity* (Project/Environment/Unit/Function/Test) | A caret, a grid row, a text range inside one surface |
| Owner | `ISelectionContext` | The owning document/pane |
| Written by | **Only** Explorer, breadcrumb, Quick Open, failure navigation — all via `INavigationService` | The surface itself |
| Read by | Properties, breadcrumb, command CanExecute, run target | That surface only |
| Persisted | No | No |

**The rule that resolves the ambiguity:**

> Document-internal selection **never** writes to the global selection context.

Without this, moving a caret in Source would rewrite global selection and make Properties flicker
— and "single source of truth" would become "constant noise."

### 6.2 Workspace context

Commands evaluate against a composed, read-only view:

```
WorkspaceContext = { Project?, Selection?, ActiveDocument?, IsRunning }
```

Published by a thin composer over the three owning services. Commands depend on **this**, not on
three services each.

---

## 7. Search Architecture

Stage 8.2 (O1) made search primary. At 18,000 functions it must be an index, not a scan.

### 7.1 Providers

```
ISearchProvider { Name, Order, Search(query, limit, ct) → IEnumerable<SearchHit> }
```

| Provider | Source | Available |
|---|---|---|
| Functions | Snapshot | Now |
| Tests | Snapshot | Now |
| Units / Environments | Snapshot | Now |
| Commands | `ICommandRegistry` | Now |
| Recent documents | DocumentManager MRU | Now |
| Files | Project sources | Now |
| Requirements, History | later | 0b |

New providers register with `ISearchService` at composition; **`ISearchService` never changes**.

### 7.2 Index

- Built **once per snapshot load**, off the UI thread, from the immutable snapshot — never by walking the ViewModel tree.
- Rebuilt on `ProjectOpened`; discarded on `ProjectClosed`.
- Entries: display name, container path, kind, `NavigationTarget`, ranking keys.
- Memory at 120k tests: tens of MB — acceptable; measure, do not pre-optimise.

### 7.3 Ranking and activation

Ranking order: exact match → prefix → camel-hump/subsequence → substring; ties broken by kind
priority (Function > Test > Unit), then MRU, then alphabetical. Query is debounced ~100ms,
scored off-thread, top N (~50) marshalled once.

**Activation:** a search hit yields a `NavigationTarget` and goes through
`INavigationService.NavigateTo` — search never opens documents itself. Quick Open opens in
**Preview** (searching is browsing); the Command Palette executes commands, never navigates.

---

## 8. Command Architecture

### 8.1 Structure

`ICommandRegistry` remains the single definition point (Stage 5.1 §6). Extended with:

| Concept | Contract |
|---|---|
| **Scope** | `Global` (always evaluable) or `Contextual` (evaluated against `WorkspaceContext`) |
| **Keyboard** | Gestures declared **on the command**, bound centrally at shell start. Never in XAML — a gesture in markup is a second definition |
| **Context menus** | Built from registry ids, exactly like menus and the palette |
| **CanExecute** | See §8.2 |
| **Undo** | See §8.3 |

### 8.2 CanExecute evaluation — do not use `CommandManager.RequerySuggested`

WPF's ambient requery fires on nearly every input event and re-evaluates **every** command. With
a large registry that is a measurable, permanent cost.

**Instead:** commands re-evaluate only when `WorkspaceContext` changes — project opened/closed,
selection changed, active document changed, run started/finished. The composer raises one
`ContextChanged`; the registry notifies affected commands.

### 8.3 Undo/redo readiness (Stage 7 B3)

Two categories, never mixed:

| | **Document edits** | **Application commands** |
|---|---|---|
| Example | Change an input value | Open Project, Run, Toggle pane |
| Undoable | **Yes** | **No** |
| Stack | **Per document**, disposed with it | None |

Aligning with Stage 7.1 §5.3: an edit is an **atomic batch** with a computable inverse; undo
pushes the inverse. The command layer needs only to route `Undo`/`Redo` to the **active
document's** stack. That is the whole readiness requirement — no global undo, ever.

### 8.4 Scripting (future)

Because every action is a registry id with typed parameters, a script host becomes "resolve id,
supply parameters, execute." No new abstraction is required — but scripts must go through
`INavigationService`/`IDocumentManager` like any other caller.

---

## 9. Status & Notifications

One service, three channels — chosen by **persistence and urgency**, not by caller preference.

| Channel | Use | Lifetime | Blocking |
|---|---|---|---|
| **Status line** | Ambient truth: project, counts, "Opening…" | Until replaced | No |
| **Progress** | Long operation with cancellation | Duration of the operation | No — never modal |
| **Toast** | Transient outcome needing acknowledgement | 5s; **errors persist** | No |
| **Inline** (banner in a document/pane) | Contextual validation and failure detail | Until the condition clears | No |

**Rules:** expected failures never use a modal (invariant 17). Every long operation is
cancellable and reports progress. Background tasks register with the service so the status bar
can show a single aggregate indicator. Errors always also reach the **Output** pane, so there is
a durable record after a toast disappears.

---

## 10. Extensibility Model

The test: **can each future feature be added without modifying an existing ViewModel?**

| Extension point | Mechanism | Enables |
|---|---|---|
| **Document kinds** | Register `DocumentKind` + factory + template | Call Graph, Trace Viewer, Coverage Report |
| **Furniture** | Register pane + edge, subject to the §11 edge budget | AI Assistant, Review Comments, Memory Viewer |
| **Search providers** | `ISearchProvider` | Requirements, symbols, history |
| **Commands** | `ICommandRegistry` | Everything |
| **Document decorators** | `IDocumentDecorator` contributed per document kind | **Coverage Heatmap** |
| **Explorer contributions** | Node badge/context-menu providers | Coverage badges, review markers |
| **Status contributions** | Status segment providers | Background indicators |

**`IDocumentDecorator` is the important one.** The Coverage Heatmap must render in the Source
document's gutter **without the Source document knowing coverage exists**. A decorator attaches
to a document kind and contributes gutter marks, adornments and context items. Without it,
every new feature edits `FunctionSourceViewModel` and that class becomes the god object Stage 7
warned about.

### Edge budget (Stage 8.2 D2)

> Left ≤ 2 panes · Right ≤ 2 panes · Bottom ≤ 4 tabs.
> All three edges are **tab groups from day one** (D1), each with one member in V1.

A new pane must pass the Stage 8.1 §1.3 test **and** name the pane it tabs beside. Exceeding a
budget requires displacing a member — never widening the frame.

---

## 11. Lifetime Model

| Scope | Begins | Ends | Owner | Disposal |
|---|---|---|---|---|
| **Application** | Process start | Exit | DI container | Host stops → all singletons disposed |
| **Project** | `OpenAsync` succeeds | Close / replace | `IProjectService` | Snapshot released; search index discarded; project documents closed |
| **Workspace** | First layout applied | Exit | `IWorkspaceService` | Persisted on close |
| **Session** | Launch | Exit | — | Never persisted |
| **Document** | `Open` | `Close` | `IDocumentManager` | **Unsubscribe + release in the same operation** |
| **Selection** | Set | Replaced / project close | `ISelectionContext` | Cleared on project close |
| **Run** | `RunStarted` | Finished / cancelled | `IRunService` (0b) | Results retained until next run |
| **Background task** | Scheduled | Completed / cancelled | `INotificationService` registry | Cancelled on project close and app exit |
| **Search index** | Snapshot loaded | Project closed | `ISearchService` | Discarded with the project |
| **Notification** | Raised | Dismissed / timeout | `INotificationService` | Auto-expire, errors persist |
| **Navigation history** | Launch | Project close | `INavigationService` | **Cleared on project close** — entries reference a project that is gone |

**Disposal chain on project close:** cancel background tasks → prompt once for dirty documents →
close and dispose project documents → clear navigation history → clear selection → discard search
index → release snapshot → raise `ProjectClosed`.

**Application exit** additionally: persist workspace → stop host (bounded) → dispose singletons →
shut down engine only after the serialized worker drains (Stage 7 N1).

---

## 12. Anti-Patterns

| # | Anti-pattern | Why it is harmful |
|---|---|---|
| A1 | **ViewModel opens a document directly** | Bypasses navigation history, preview policy and identity — four navigation paths immediately diverge |
| A2 | **Anything but `IDockingHost` touches AvalonDock** | Docking policy becomes untestable and the library becomes unremovable. This is the seam that matters most |
| A3 | **Policy inside `IDockingHost`** | The inverse of A2. The host must translate, never decide |
| A4 | **ViewModel-to-ViewModel subscription** | Creates a hidden graph nothing owns and leaks on close |
| A5 | **Global event bus** | Untraceable flow; handlers become unfindable and coupling accidental (§5.1) |
| A6 | **Duplicating snapshot data in a ViewModel** | Two sources of truth; the copy silently goes stale |
| A7 | **Document-internal selection written to global selection** | Properties flickers on caret movement; the single source becomes noise (§6) |
| A8 | **`CommandManager.RequerySuggested` for CanExecute** | Re-evaluates every command on nearly every input event — permanent, growing cost (§8.2) |
| A9 | **Static/singleton access (`ServiceLocator.Get<T>()`)** | Hides dependencies, defeats testing, and is how the composition root erodes |
| A10 | **Automatic geometry change** | Violates the frozen P2. The most likely rule to be broken "just this once" |
| A11 | **Reading engine JSON in managed code** | Duplicates the schema; guarantees drift (Stage 7.1 §3) |
| A12 | **A pane that is also a document** | Breaks P4; the surface then needs two persistence models and two lifetimes |
| A13 | **Blocking the UI thread on engine work** | Freezes the shell; the engine is slow by design (toolchain probing) |
| A14 | **Undo spanning documents** | A global undo stack makes "undo" unpredictable — users cannot reason about what reverts (§8.3) |

---

## 13. Final Implementation Recommendations

**Build in this order** — each layer is testable before the next exists:

1. `IDocumentManager` + `DocumentKey` + preview/pin policy — **pure model, no WPF, fully unit-testable.** Build and test this *first*; it is the highest-risk policy in the system.
2. `IDockingHost` adapter — the thinnest possible translation.
3. `INavigationService` + history, over both.
4. `IWorkspaceService` + furniture-only reset (**fixes the live D5 defect**).
5. `ISearchService` + the first three providers.
6. `WorkspaceContext` + CanExecute rework.
7. `INotificationService` consolidation.
8. Decorator and pane-registration extension points, when the second consumer appears — **not before** (Stage 7 R11).

**Three decisions that will be quietly reversed under pressure unless guarded by tests:**

- **A2/A3 — the DockingHost seam.** An architecture test should assert that no assembly except the app project references AvalonDock, and that `IDockingHost` implementations contain no policy branches.
- **A8 — CanExecute strategy.** Easy to "fix" a stale button by reaching for `RequerySuggested`. Guard with a review rule and a comment at the call site.
- **A10 — automatic geometry.** The rule most likely to be broken with good intentions ("just bring Results up so they see it"). The Stage 8.1 navigation table's **blank cells are binding**; a test can assert that no service calls `IWorkspaceService.Show*` outside user-initiated command handlers.

**The single most important thing in this document:** `IDocumentManager` owns policy,
`IDockingHost` owns translation. Every other decision here can be revised later at moderate cost.
If those two blur, document behaviour becomes untestable, AvalonDock becomes permanent, and the
UX Contract cannot be enforced by anything except review.
