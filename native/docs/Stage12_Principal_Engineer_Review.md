# Stage 12 — Principal Engineer Design Review

Final engineering review before coding. **No architecture is proposed or changed.** This
identifies implementation traps, hidden coupling, and the places where a competent developer will
violate the architecture by accident.

Perspective: someone who will maintain this WPF application for ten years.

---

## Part 1 — Contract Audit

| Contract | Implementable? | Two devs diverge? | God-object risk | Verdict |
|---|---|---|---|---|
| `IDocumentManager` | Mostly | **Yes** — dirty-prompt policy | **HIGH** — 6 responsibilities | Needs §1.1 |
| `INavigationService` | Mostly | **Yes** — async position | **MEDIUM** — coupling hub | Needs §1.2 |
| `IWorkspaceService` | Yes | Low | Low | OK |
| `ISelectionContext` | Yes | No | None | **Best contract in the set** |
| `ISearchService` | **No** — ranking underspecified | **Yes** | Low | Needs §1.3 |
| `INotificationService` | Yes | **Yes** — channel choice | **MEDIUM** — dumping ground | Needs §1.4 |
| `ICommandRegistry` | Yes | No | Low | OK |
| `IEngineGateway` | **No** — queue semantics absent | **Yes** | Low | Needs §1.5 |

### 1.1 `IDocumentManager` — six responsibilities in one type

It owns identity, preview policy, pin policy, dirty/save prompting, group membership, and pinned-key
persistence. In five years this becomes the largest class in the codebase.

**Underspecified:** "project close prompts once, before closing any document" (8.2 E8). Two valid
readings — (a) one dialog listing all dirty documents, or (b) prompt per document with Cancel
aborting the whole operation. **Pick (a) and write it down**; (b) produces a modal storm.

**Also unspecified:** `Close(key)` and `NotifyClosedByUser(key)` are two closing entry points. If
a user closes a tab while a programmatic close is in flight, both run. **Rule needed:** closing is
idempotent and guarded by a per-key in-progress flag.

**Preventative:** keep identity/state in `DocumentManager`; put prompt orchestration in a separate
collaborator it calls. Cap the public surface at ~10 members and review any addition.

### 1.2 `INavigationService` — the async-position trap

`NavigateTo` performs: set selection → open document → **scroll to position**. Documents load
**asynchronously**. As written, the scroll fires before content exists and silently no-ops — the
user lands at line 1 and blames the jump-to-failure feature.

**Rule needed:** `Position` is applied *after* the document reports ready; documents expose a
readiness signal and navigation queues the position against it. This is a guaranteed bug
otherwise, and an intermittent one, which is worse.

### 1.3 `ISearchService` — ranking is not a specification

Stage 9 §7.3 gives an ordering *category* (exact → prefix → subsequence → substring) but no
scoring function. Two developers will produce visibly different result orders, and neither will
be "wrong."

**Needed before implementation:** a single `ISearchScorer` used by every provider, with a fixed
scoring table and unit tests over a frozen query/result corpus. Otherwise ranking becomes
un-reviewable and every provider re-invents it.

### 1.4 `INotificationService` — do not expose a channel enum

"Choose the channel by persistence and urgency" is a judgment call. With an enum parameter,
callers will choose inconsistently and everything will drift toward toasts.

**Preventative:** expose **distinct methods** — `SetStatus`, `ReportProgress`, `Notify`,
`ShowInline` — with no channel parameter. The API should make the wrong choice hard to express.

### 1.5 `IEngineGateway` — the most dangerous under-specification

Missing: queue depth and backpressure · whether cancellation applies to *queued* work not yet
started · behaviour when a call is issued during shutdown · whether serialization is per-handle or
global.

**Needed:** unbounded queue is wrong (a stuck engine grows memory silently); cancellation must
remove queued items *without* starting them; **after shutdown begins the gateway rejects new work
and awaits in-flight** (Stage 7 N1). All four are cheap to state and expensive to discover.

---

## Part 2 — Hidden Coupling

### 2.1 The three feedback loops that will produce infinite recursion

**C1 — Navigation ↔ DocumentManager (history).** Navigation calls `Open`; DocumentManager raises
`DocumentActivated`; Navigation pushes history. Now press **Back** → Navigation activates a
document → `DocumentActivated` fires → Navigation pushes history → the Back stack never drains.

*Required:* a `_navigating` suppression flag around history-driven activation. This is not
hypothetical — it is the same shape as the re-entrancy bug already fixed in `SelectionContext`.

**C2 — Workspace ↔ DockingHost (visibility echo).** WorkspaceService sets visible → DockingHost
calls `Show()` → AvalonDock raises `IsVisibleChanged` → DockingHost writes back to
WorkspaceService → repeat.

***This already happened in this codebase*** (the pane-visibility sync). *Required:* echo
suppression on the view→model path while a model→view update is in flight.

**C3 — Command context.** The `WorkspaceContext` composer subscribes to four services and notifies
every command. A command whose `CanExecute` touches context state re-enters. *Required:*
`WorkspaceContext` is an **immutable snapshot** recomputed on change, never a live-reading facade.

### 2.2 Other coupling risks

| Pair | Risk | Preventative |
|---|---|---|
| Selection ↔ Properties | Properties gaining a "click to navigate" link would close a loop | Properties is read-only; navigation only via `INavigationService` |
| Search ↔ Navigation (MRU) | MRU is a search provider *and* mutated by navigation → index changes mid-query | Search reads an immutable index snapshot per query |
| Engine ↔ Notifications | Progress raised on the engine worker while it holds its lock; a UI thread blocked on the engine deadlocks | **Never** raise notifications while holding the gateway lock |
| Feature ↔ Composition | A feature reading another's registration at registration time creates load-order dependence | The registry is **write-only during registration**; reads only after validation |

---

## Part 3 — Concurrency Review

| # | Hazard | Scenario | Required behaviour |
|---|---|---|---|
| **R1** | **Stale project load wins** | Open A, then B before A completes; A finishes last and overwrites `Current` | **Generation token** per open; discard results whose generation is superseded |
| **R2** | Dispatcher post after disposal | `Post(() => Rebuild())`, pane disposed before the callback runs | **Every posted callback checks a disposed flag first.** This is the most common WPF crash of its kind |
| **R3** | Deadlock via sync-over-async | `.Result` / `.Wait()` on the UI thread while an engine callback marshals to the UI | **Ban `.Result`/`.Wait()` outright** in UI-thread code paths — analyzer-enforceable |
| **R4** | Shutdown during in-flight engine work | Dispose while a call is queued or executing | Gateway rejects new work; shutdown drains then disposes (N1) |
| **R5** | Late progress after cancel | Native emits progress after managed observed cancellation | Handlers tolerate late events; document/pane may already be gone |
| **R6** | Index build outlives project | Project closed mid-build | Cancel on `ProjectClosed`; discard results |
| **R7** | Collection mutated off-thread | Bound `ObservableCollection` updated from a background continuation | **Already bit this project once**; all mutations via `IUiDispatcher` |
| **R8** | Reentrant close | Programmatic close races user close | Idempotent close guarded per key (§1.1) |

**The single most valuable guard:** R2. A disposed-check helper used by every posted callback
eliminates an entire recurring crash class for the life of the product.

---

## Part 4 — Memory Review

| # | Leak | Mechanism | Preventative |
|---|---|---|---|
| M1 | Singleton → transient subscription | Service outlives document | Weak events or disposal — already the known W1 |
| M2 | **DockingHost key→LayoutContent map** | Entry not removed on close → document never collected | Remove on close; assert map size == open count in Debug |
| M3 | **Undo stack pins the snapshot** | Inverse batches reference snapshot data; project close does not free memory | Batches store **values, not references**; stacks die with the document |
| M4 | Search index outlives project | Index holds derived strings | Discard on `ProjectClosed` (explicit, not GC hope) |
| M5 | Decorator holds a document instance | Registered globally, captures an instance | Decorators are **stateless factories**; per-document state lives on the document |
| M6 | Parameterised command captures a document | `RelayCommand<Document>` closure retains it | Commands capture **keys**, never instances |
| M7 | Static WPF events | `SystemParameters`, `CompositionTarget.Rendering` | Forbidden outside the shell; unsubscribe explicitly |
| M8 | Background task captures a ViewModel | Task outlives the VM | Tasks capture data, not VMs |

**Debug assertion worth building once:** after closing all documents, live document count is zero
and the DockingHost map is empty. It catches M2 and M1 automatically.

---

## Part 5 — Performance Review

### 5.1 The finding that matters — 500,000 tests breaks the whole-project snapshot

Stage 9 assumes one immutable `ProjectSnapshot` loaded per project. At the stated scale:

> 500k `TestSnapshot` records × (3 strings + 4 scalars) ≈ **150–250 MB** before overhead.

My earlier "tens of MB" estimate was calibrated to 120k tests and does **not** hold here. This is
not a rendering problem — it is resident memory for a project the user may only browse.

**The architecture already accommodates the fix without change:** the ABI is *per-unit*
(`cdi_project_read_tests(cut_name)`). So load a lightweight project **skeleton** (environments,
units, function names, counts) eagerly, and materialise a unit's tests **on demand** — the same
laziness already proven in the Explorer tree.

**Recommendation:** treat whole-project snapshot loading as viable to ~150k tests and implement
per-unit materialisation before exceeding it. Measure at M1; do not pre-optimise below the
threshold.

### 5.2 Other hot paths

| Path | Risk | Preventative |
|---|---|---|
| Search per keystroke | Scoring 500k entries and sorting | **Bounded top-N heap**, never sort-all; debounce; cancel prior query |
| Command `CanExecute` fan-out | Every context change notifies every command | Commands **declare** their context dependencies; notify only affected ones |
| Startup | Registration + validation + index build | Index build is **background, post-shell-ready**; never blocks first paint |
| Explorer expand | Node VM allocation | Already lazy + recycling — verified |
| Results grid | 500k rows possible | Virtualized; failures-first filter is the **default**, not an option |
| Problems pane | One diagnostic per test on a config error | **De-duplicate by code**; group with counts, or the pane becomes 500k rows |

---

## Part 6 — Maintainability Review

### 6.1 The switch-on-kind smell — already present, already caused a bug

Three parallel switches on `ContentId` exist today: the template selector, `PaneContentFor`, and
`TitleFor`. **A fourth kind added to two of the three is exactly how the Welcome document rendered
in the Source Viewer.**

**This is the highest-value refactor available before feature work starts:** one registration
table mapping `ContentId → { ViewModel, Title, Template }`, consulted by all three call sites. It
converts a silent mismatch into an impossible state.

### 6.2 God-object candidates, ranked

| Class | Why | Preventative |
|---|---|---|
| `DocumentManager` | Six responsibilities (§1.1) | Extract prompt orchestration; cap surface |
| `ShellViewModel` | Already accumulating menu, panes, status, presets, commands | Menu building moves to a builder, as commands did |
| `ServiceRegistration` | Registration dumping ground | Feature modules own their registration |
| `DockingHost` | Policy will drift in under pressure | Architecture test: no conditionals beyond null checks |
| `NavigationService` | Coupling hub | Resist "reveal in X" additions; they belong to targets |

### 6.3 Coding limits worth enforcing

Constructor parameters ≤ 7 *(`ShellViewModel` is already at 11 — the warning is live)* · public
interface members ≤ 10 · file length ≤ 400 lines · no `switch` on a type discriminator where a
registration table exists.

---

## Part 7 — Failure Scenarios

| Scenario | Expected behaviour |
|---|---|
| **Corrupt workspace** | Factory layout, one Output warning, corrupt file preserved as `.bad`, never crash |
| **Project upgrade** (newer schema) | Refuse to read, factory layout, **leave the file untouched** |
| **Engine crash** | Gateway detects a dead handle; all pending calls fail with `EngineUnavailable`; capabilities re-report as unavailable; shell stays alive; one persistent error notification |
| **Native timeout** | Bounded wait; cancel; surface as a failure with a reason; **never block the UI** |
| **Search cancellation** | Prior query cancelled on each keystroke; late results discarded by generation token |
| **Project close during run** | Run cancelled first, awaited, then documents prompted once, then close proceeds (Stage 9 §11 chain) |
| **Duplicate registration** | **Startup fails** in Debug; in Release the feature is disabled with a persistent error |
| **Unknown document type** in a restored layout | Key dropped, one Output line, rest of layout applied |
| **Unknown feature** in a layout | Its panes dropped; layout otherwise intact |
| **Workspace migration** | Additive only; unknown fields ignored; version bump on breaking change |

**The uniform rule:** *degrade, report, continue.* A corrupt file or an absent feature must never
prevent the shell from starting.

---

## Part 8 — Architecture Enforcement (CI rules)

| # | Rule | Method |
|---|---|---|
| E1 | Only the app assembly references AvalonDock | Assembly reference scan |
| E2 | `Core` references nothing | Reference scan *(exists)* |
| E3 | `Core`/`Services`/`ViewModels` target `net8.0` | csproj scan — this is what makes WPF impossible |
| E4 | No `DllImport` outside Interop (app-project Win32 windowing allow-listed) | IL scan *(exists)* |
| E5 | No `Feature.X` → `Feature.Y` reference | Reference scan |
| E6 | No `CommandManager.RequerySuggested` | Source/IL scan |
| E7 | No `.Result` / `.Wait()` in app or ViewModels | Analyzer |
| E8 | Every `ControlTemplate` override reviewed | Fails CI unless the PR carries an `approved-template-override` label |
| E9 | Constructor parameters ≤ 7 | Roslyn analyzer, warning → error after M2 |
| E10 | Public interface members ≤ 10 | Analyzer |
| E11 | Every menu command id resolves | Composition validation at startup + test |
| E12 | Every document VM is `IDisposable` | Type scan |
| E13 | `DockingHost` contains no policy branches | Complexity threshold on the type |
| E14 | No literal colour/size outside `Themes/` | XAML scan *(partially exists)* |

**E8 is the most valuable rule in the table.** Template replacement has broken this application
**twice** — docking and the View menu — and both were invisible until manual testing. A CI gate
that forces an explicit approval is proportionate to that history.

---

## Part 9 — Long-Term Evolution

| Pressure at v5 | Difficulty | Why |
|---|---|---|
| 200 features, static module list | **Low** | One line each; validation catches conflicts |
| **`Core` becomes the god assembly** | **HIGH** | "Features never depend on features" forces every shared type into Core. At 200 features Core accretes indefinitely — this is the rule's real cost, and it is worth paying now, but **monitor Core's growth as a health metric** |
| Plugin loading | Medium | Static list → discovery is additive; `IFeatureModule` is already the seam |
| Remote / cloud execution | **Low** | `IEngineGateway` is already the abstraction; a remote implementation slots in |
| Multi-user / synced workspaces | Medium | `layout.xml` is per-project on disk; sync needs a store abstraction |
| 100 developers | Medium | Feature isolation holds; **the shell and Core become review bottlenecks** |
| Startup with 200 features | Medium | Validation is O(registrations); keep it linear and measured |

**The one thing I would watch from day one:** `Core`'s member count. It is the pressure-release
valve for feature isolation, and nothing in the current rules limits it.

---

## Part 10 — Things That Should Make A Reviewer Immediately Suspicious

1. A ViewModel references AvalonDock, `Dispatcher`, or any WPF control type
2. A feature edits `ShellWindow.xaml`
3. A feature references another feature
4. A command opens a document directly instead of via `INavigationService`
5. A service references a View or a ViewModel
6. `ServiceLocator` / any static service accessor
7. `DocumentManager` calling a WPF API
8. A new `ControlTemplate` replacing a framework one *(twice-burned)*
9. `.Result`, `.Wait()`, or `GetAwaiter().GetResult()` outside a test
10. `CommandManager.RequerySuggested`
11. A constructor with more than seven parameters
12. `+=` on an event with no matching `-=` in `Dispose`
13. A `switch` on `ContentId` / `DocumentKind` where a registration table exists
14. `ObservableCollection` mutated in an `async` continuation without a dispatcher hop
15. A posted callback with no disposed-guard
16. A new pane added without architect approval or an edge-budget entry
17. A document opened without a defined `SubjectKey`
18. Engine access not routed through `IEngineGateway`
19. Managed code parsing engine JSON or file formats
20. A hard-coded colour, size, or font outside `Themes/`
21. A disabled control with no reason string
22. A modal dialog for an expected failure
23. New persisted state with no schema decision in the PR description
24. `catch (Exception)` that neither logs nor rethrows
25. A background task capturing a ViewModel
26. A parameterised command capturing a document instance rather than a key
27. Automatic geometry change — any `Show`/`Hide`/resize outside a user command handler
28. A bound collection built by incremental `Add` in a loop
29. An unvirtualized `ItemsControl` over an unbounded collection
30. A test asserting a UI-visual property instead of ViewModel state
31. A `DataTemplateSelector` returning `null`
32. A new interface with more than ten members
33. A feature writing to another feature's settings namespace
34. Any change to `candoit_abi.h` without architect approval
35. A "temporary" workaround comment with no linked issue

---

## Part 11 — Engineering Scorecard

| Dimension | Score | Reasoning |
|---|---|---|
| **Architecture** | **9** | Seams are real and compiler-enforced where possible. Loses a point for `IDocumentManager`'s six responsibilities |
| **Maintainability** | **7** | Strong rules and rationale-rich code, but the switch-on-kind smell is already present and already caused a bug |
| **Scalability** | **7** | Excellent to ~150k tests; the whole-project snapshot needs per-unit loading beyond that. `Core` growth is unbounded by rule |
| **Performance** | **7** | Virtualization and laziness proven; search scoring, command fan-out and the 500k snapshot are unmeasured |
| **Testability** | **9** | `net8.0` targeting makes the layer seam a compile error; the document model is testable without WPF. Docking remains manual by necessity |
| **Extensibility** | **8** | Feature modules + decorators are genuinely additive; Coverage lands with zero shell edits. `Core` is the pressure point |
| **Parallel development** | **8** | Ownership is clean and native is fully independent; the shell and Core remain bottlenecks |
| **Developer experience** | **6** | **Lowest score.** Twelve specification documents, several partly superseded; onboarding depends on document hygiene that is not yet done |
| **Risk** | **7** | Principal risks are scheduled and owned; the ABI remains the long pole |

**Overall: 7.6 / 10** — strong for a pre-implementation architecture. The two weakest scores
(developer experience, maintainability) are both fixable with work already identified.

---

## Part 12 — Final Engineering Verdict

### Where I would spend my first week

**Days 1–2 — document hygiene, personally.** Merge the 8.2 amendments and mark superseded
content. Every day this waits, someone codes from a specification that is knowingly wrong. It is
the cheapest, highest-leverage work available.

**Day 3 — the three feedback loops (§2.1).** Write the suppression rules for navigation history,
visibility echo, and context recomputation *before* anyone implements them. All three are
infinite-recursion bugs; two are re-runs of bugs this project already had.

**Day 4 — `IEngineGateway` queue semantics (§1.5) and the disposed-guard helper (R2).** Both are
small, both prevent whole classes of intermittent failure.

**Day 5 — the ContentId registration table (§6.1).** One refactor that removes a live bug pattern
before four more document kinds are added on top of it.

### What I would review first
The `IDocumentManager` contract, then `IDockingHost`'s first implementation — in that order,
before either merges.

### PRs I would inspect personally
Anything touching `candoit_abi.h` · `IDockingHost` · `DocumentKey` or persisted schemas · any new
pane · any `ControlTemplate` override · the composition root · anything adding a member to `Core`.

### Strictest review
`DocumentManager` (highest coupling), `EngineGateway` (thread safety and shutdown), and the
persistence schema (unrecoverable after ship).

### Never modify casually
`candoit_abi.h` · `DocumentKey` · the layer TFMs in `Directory.Build.props` — **widening
`ViewModels` to `net8.0-windows` silently deletes the strongest architectural guarantee in the
codebase** · the interop assembly's multi-targeting.

---

## If this were my product, would I approve implementation?

# Yes.

**Engineering reasoning:**

1. **The seams are real, not aspirational.** WPF is excluded from three assemblies by target framework, `DllImport` by architecture test, and AvalonDock by a single adapter. Rules enforced by the compiler survive delivery pressure; rules enforced by review do not.

2. **The highest-risk component is isolated and testable first.** `IDocumentManager` is a pure model with no WPF, and Milestone 1 builds nothing else. The riskiest thing is also the most verifiable — that is the correct ordering.

3. **The architecture has already survived contact with code.** Phases 1–3 run, 83 tests pass, and three real bugs produced three permanent rules. An architecture that has been hit and adjusted is worth more than one that has only been reviewed.

4. **Every finding in this review is a coding practice, not a redesign.** Twelve traps, three loops, eight leaks, and thirty-five smells — and not one requires changing a contract, a service, or a UX decision. **That is the actual test of whether an architecture is ready**, and it passes.

5. **The unknowns are scheduled, not hidden.** The ABI gap is specified in full and owned; the 500k-test snapshot limit has a threshold, a measurement point, and a fix that needs no architectural change.

**The one condition I would attach:** items 1 and 2 of my first week — the document hygiene — are
**not optional and must precede the first feature commit**. The architecture is sound; the risk
is that developers build from the parts of the record that are stale. That is a governance
failure waiting to happen, and it is two days of work to prevent.
