# Stage 10 — Production Readiness Review

Final architecture review before implementation. **No new architecture is invented here** except
where Parts 2–6 were genuinely absent from Stages 5–9 and were explicitly requested.

> ## Verdict: **YES** — ready to begin implementation
> Conditional on **six must-fixes** (§12.4), all of which are document hygiene, two schema
> decisions, and one live defect. None requires architectural invention. Justification in §12.

---

## Part 1 — Architecture Completeness Review

### 1.1 Stage-by-stage findings

| Stage | Missing | Duplicated | Contradictory | Two-developer risk |
|---|---|---|---|---|
| **5** Product Architecture | — | Workspace modes (2) | **Yes** — superseded by 5.2 (4 modes) then 8.1 (Default only) | **HIGH** |
| **5.1** Design System | AvalonDock chrome theming | — | FontAwesome named; vector icons shipped *(deviation documented)* | LOW |
| **5.2** UI Review | — | Source Viewer placement | **Yes** — Source as centre pane, reversed by Stage 8 | **HIGH** |
| **5.3** Test Editor | — | — | — | LOW *(model-verified; blocked on ABI 0a)* |
| **6** WPF Plan | — | Phase order | **Yes** — Stage 6 phases vs Stage 9 §13 build order | **MEDIUM** |
| **7** Audit | — | — | — | LOW *(B1/B2 open; B3/B4 resolved in 7.1 & 9)* |
| **7.1** ABI Spec | — | — | — | LOW *(complete; unimplemented)* |
| **8** UX Philosophy | — | — | — | LOW |
| **8.1** UX Contract | Search/palette/breadcrumb/history *(O1–O2)* | — | **Yes** — contains D1–D5, uncorrected | **CRITICAL** |
| **8.2** Stress Test | — | — | — | **Amendments never merged** |
| **9** Interaction Arch. | Feature modules, composition validation, persistence versioning, diagnostics, governance | — | — | MEDIUM |

### 1.2 The dominant finding — stale documents, not weak architecture

**The architecture is sound. The document set is not self-consistent.**

Three specifications describe workspace modes differently. Two describe Source Viewer's location
differently. Two describe build order differently. And **Stage 8.1 — the document explicitly
labelled "frozen contract" — still contains the five defects Stage 8.2 found**, because the
amendments were recommended and never merged.

A developer reading the frozen contract today builds the **wrong thing**. That is an
implementation-ambiguity defect of the highest severity, and it is also the cheapest to fix.

**This is the single largest risk in the project, and it is editorial, not architectural.**

---

## Part 2 — Feature Module Architecture

Absent from Stage 9; specified here.

### 2.1 What a Feature is

> A **Feature** is a cohesive vertical slice of product capability that registers itself into the
> shell and can be removed without breaking it.

Examples: *Test Authoring · Execution · Coverage · AI Assistant · Requirements Traceability.*
**Not** features: Explorer, Properties, Output — those are shell furniture (Stage 8.1 §2).

### 2.2 The registration contract

```
IFeatureModule {
    FeatureId  Id            // stable, unique, e.g. "candoit.execution"
    string     DisplayName
    Version    Version
    void Register(IFeatureRegistry registry)
}
```

| A Feature MAY register | A Feature MAY NOT |
|---|---|
| Document kinds (kind + factory + template) | Modify another Feature's registrations |
| Commands (ids namespaced by `FeatureId`) | Reference another Feature's assembly |
| Search providers | Touch AvalonDock |
| Document decorators | Alter the frame outside the edge budget |
| Panes — **subject to the edge budget and architect approval** | Open documents directly (must use `INavigationService`) |
| Menu / context-menu / toolbar contributions (by command id) | Persist outside its own settings namespace |
| Settings (namespaced) | Register at any time other than composition |
| Validation rules | Depend on registration order |

### 2.3 The four rules

1. **Features never depend on Features.** They depend only on Core contracts. If two need to share something, that something moves to Core. Feature-to-feature dependency creates a load-order graph and destroys optionality.
2. **Features are optional.** A feature that fails to register logs and is skipped; the shell still starts. Nothing in the shell may assume a feature exists.
3. **Registration is declarative and order-independent.** `Register` records intent; nothing is resolved during registration.
4. **Features are versioned with the application in V1.** True plugin versioning (independent load, ABI between features) is **V2+** and deliberately out of scope — there is no second-party consumer to justify it (Stage 7 R11).

---

## Part 3 — Registration & Composition

### 3.1 Startup sequence — deterministic, fail-fast

```
1. Host built            (DI, logging, configuration)
2. Core services         (no feature knowledge)
3. Feature discovery     (static list in V1 — no assembly scanning)
4. Feature registration  (declarative; no resolution)
5. Composition validation ← the gate
6. Command binding       (gestures bound centrally)
7. Search providers online
8. Workspace restore     (furniture, then pinned documents)
9. Shell ready
```

**Static feature list, not assembly scanning.** Scanning makes startup non-deterministic,
hides load failures, and makes "which features are active?" unanswerable without a debugger.

### 3.2 Composition validation (step 5) — the gate

Validated before any UI exists:

| Check | Failure |
|---|---|
| Duplicate command id | **Fatal** — two definitions of one action is the exact drift the registry prevents |
| Duplicate document kind | **Fatal** — identity collision |
| Duplicate feature id | **Fatal** |
| Pane exceeds edge budget | **Fatal** — the frame is a fixed resource |
| Command references an unregistered document kind | **Fatal** |
| Menu references an unregistered command id | **Fatal** — this is the dead-menu bug, caught at startup |
| Decorator targets an unknown kind | Warning — skip decorator |
| Search provider throws on construction | Warning — skip provider |

**Debug: fatal = crash with a precise message. Release: fatal = start with the offending feature
disabled, a persistent error notification, and a full Output entry.** The shell must never fail
to start because one feature is broken — but the failure must be impossible to miss.

### 3.3 Partial failure

A feature that throws during `Register` is rolled back atomically (its partial registrations are
discarded), disabled for the session, and reported. Other features are unaffected.

---

## Part 4 — Persistence & Versioning

### 4.1 The persisted set

| Artifact | Scope | Schema version | Migration | Corrupt |
|---|---|---|---|---|
| `settings.json` | Global | **Yes** (exists) | Additive; refuse newer | Defaults + report |
| `layout.xml` | Per project | **Yes — must be added** | See §4.2 | Factory layout + log |
| Pinned document keys | Per project | With layout | Drop unresolvable | Drop silently, one log line each |
| Recent projects | Global | With settings | Additive | Drop unparseable entries |
| Window placement | Global | With settings | Additive | Centre on primary |
| Theme | Global | With settings | Additive | Default |
| Search history | Global | With settings | Additive | Clear |
| Expanded tree paths (8.2) | Per project | With layout | Drop unresolvable | Clear |

### 4.2 The forward-compatibility rules

These are what make future features non-breaking:

| Situation | Required behaviour |
|---|---|
| **Unknown pane id** in a restored layout | **Drop it, keep the rest.** Never fail the whole layout |
| **Unknown document kind** in pinned keys | Drop that key, log once |
| **Removed feature** whose panes/documents are persisted | Same as unknown — drop silently, one log line |
| **New pane added** in a later version | Absent from old layouts → appears at its **factory position** |
| **New document kind** added later | Old layouts simply lack it — no migration needed |
| Layout written by a **newer** schema | Factory layout; **leave the file untouched** (do not overwrite a newer file) |

**Consequence:** a persisted layout is a *best-effort hint*, never a contract. Every restore path
must tolerate partial application. This is what allows features to be added and removed for ten
years without a migration script.

### 4.3 The two schema decisions that must land first

From Stage 8.2, and they are the reason persistence cannot ship before they are fixed:

- **D1 — all three edges are tab groups.** Converting a single pane to a group later invalidates every field layout.
- **D3 — identity is `(DocumentKind, SubjectKey, ViewIndex)`.** Adding `ViewIndex` later changes every persisted pinned key.

Both are free today and expensive after the first release.

---

## Part 5 — Diagnostics & Observability

At 30 services / 20 document types / 15 features, "read the code" stops working.

### 5.1 Built-in tracing — yes, structured, always compiled

Trace categories, each independently switchable at runtime: `Navigation` · `Selection` ·
`Documents` · `Workspace` · `Search` · `Commands` · `Notifications` · `BackgroundTasks` ·
`Engine`.

Every trace records **who caused it**: `Navigation: TestEditor(torque.c::Calc) opened Pinned by
QuickOpen`. Causality is the thing that is impossible to reconstruct afterwards, and it is the
first question asked in every bug report.

Emitted through `ILogger` with a category prefix — no parallel logging system.

### 5.2 Developer Diagnostics window — yes, Debug builds

A single tool window (`Ctrl+Alt+D`), off the main frame:

| Tab | Shows |
|---|---|
| Services | Registered services, lifetimes, resolution failures |
| Features | Registered features, contributions, disabled + reason |
| Documents | Open set, keys, preview/pinned, dirty, subscription counts |
| Navigation | History stack, current entry, forward stack |
| Events | Live event log with publisher and subscriber counts |
| Tasks | Background tasks, cancellation state |
| Workspace | Pane states, edge budgets, layout schema version |

**Cost is one feature module; value is every future bug report.**

### 5.3 Detectable architecture violations

Architecture tests (extending the existing suite):

| Rule | Test |
|---|---|
| Only the app project references AvalonDock | Assembly reference scan |
| ViewModels reference no WPF | Exists |
| No `DllImport` outside Interop | Exists |
| No `ServiceLocator` / static provider | Type scan |
| No `CommandManager.RequerySuggested` | IL/source scan |
| Every menu command id is registered | Composition validation (§3.2) |
| No `IWorkspaceService.Show*` outside command handlers | Call-graph scan — guards P2 |
| Every document ViewModel is `IDisposable` | Type scan |

**Runtime leak detection (Debug):** `IDocumentManager` asserts that a disposed document has zero
live subscriptions. This is the Stage 7 W1 leak, caught automatically.

---

## Part 6 — Architecture Governance

### 6.1 The Architectural Laws (non-negotiable)

1. The frame is user-owned; the application never changes geometry automatically.
2. Only `IDockingHost` touches AvalonDock; it contains no policy.
3. Only `INavigationService` opens documents or sets global selection.
4. Only `CanDoIt.Engine.Interop` contains `DllImport` *(Win32 windowing in the app project excepted, documented at the call site)*.
5. All project structure flows through the snapshot ABI; managed code never parses engine JSON.
6. One definition per command, in the registry.
7. Features depend on Core, never on each other.
8. Persistence is best-effort; unknown entries are dropped, never fatal.
9. No surface shows a capability the engine cannot perform.
10. Every subscriber disposes and unsubscribes.

### 6.2 "Does it belong?" — decision checklists

**Adding a pane** — the hardest bar, deliberately:
- [ ] Answers "where am I / what happened?" across many tasks (8.1 §1.3)
- [ ] Names the pane it tabs beside; edge budget not exceeded
- [ ] Would be *worse* as a document — justify
- [ ] Has a meaningful empty state
- [ ] **Requires architect approval** — the frame is a fixed resource

**Adding a document:** unique `SubjectKey` defined · preview or pinned decided against the browse/work rule · dirty + save semantics stated (or read-only with no save path) · disposal releases everything.

**Adding a service:** owns state nobody else owns · has a second consumer *(no speculative services — Stage 7 R11)* · WPF-free unless it is a declared view adapter · lifetime declared.

**Adding a command:** id namespaced by feature · gesture on the command, never in XAML · `CanExecute` depends only on `WorkspaceContext` · disabled state carries a reason (Stage 5 §12).

**Adding a search provider:** reads the immutable snapshot, never ViewModels · returns `NavigationTarget` · cancellable · bounded results.

**Adding a decorator:** targets a document kind, not an instance · degrades to nothing if data is unavailable · never mutates document state.

### 6.3 Review checklist (every PR)

- [ ] No new AvalonDock reference outside the app project
- [ ] No new `DllImport` outside Interop
- [ ] No ViewModel→ViewModel subscription
- [ ] Every new subscription has a matching unsubscribe
- [ ] No automatic geometry change
- [ ] New persisted field carries a schema decision
- [ ] Disabled UI states a reason
- [ ] Architecture tests pass

---

## Part 7 — Scalability Review

| Dimension | Verdict | Weakness |
|---|---|---|
| 3 → 10 developers | **Works** — with feature modules (Part 2). **Without them, the composition root is a permanent merge bottleneck** |
| 50 features | **Works** — registration is declarative and validated |
| 100 document types | **Works** — kinds are data; the well is agnostic |
| Enterprise customers | **Partial** — no telemetry, no crash reporting, no update channel. All V2; none is architectural |
| 400 units / 120k tests | **Works** — measured at 100k; search index is the enabler |
| 10-year maintenance | **Works** — provided the edge budget and the DockingHost seam hold |

**The one genuine scaling weakness:** the **bottom group caps at 4 tabs** (Output, Problems,
Results + one). Memory Viewer, Trace Viewer and Coverage all plausibly want a bottom tab. At the
fifth, someone must be displaced — and that decision has no owner. **Assign it to the architect
now**, or it will be settled by whoever ships last.

---

## Part 8 — Technical Debt Register

### Good debt — deliberate, bounded, documented

| Item | Why acceptable |
|---|---|
| ABI 0a/0b unimplemented | Specified in full (7.1); parallel native workstream |
| Test Editor blocked | Design complete (5.3); waits on 0a |
| Coverage / History / Execution Summary absent | No ABI; deliberately not designed as vapour |
| Workspace profiles = Default only | Recommended cut (8.1 §7); mechanism specified |
| Document splitting deferred | **Identity already correct (D3)** — the expensive part is done |
| Vector icons instead of FontAwesome | Documented deviation; one file to change |
| No plugin loading | No second-party consumer exists |
| Sample project source | Honest, labelled; exercises the real pipeline |

### Dangerous debt — fix or it compounds

| Item | Why dangerous |
|---|---|
| **Stage 8.2 amendments unmerged** | The "frozen" contract is wrong. Developers will build D1–D5 defects **and persist them** |
| **Superseded content unmarked** | Three specs describe workspace modes differently |
| **Reset Layout replays a full snapshot** | Live defect: rearranges documents, can discard unsaved work (8.2 D5) |
| **AvalonDock chrome unthemed** | Deferred twice. Ships looking unfinished; a full theme dictionary later is expensive |
| **No engine on developer machines** | Most developers cannot exercise the real path; sample-source divergence goes unnoticed |

---

## Part 9 — Risk Register

| # | Risk | P | I | Mitigation | Detection | Owner |
|---|---|---|---|---|---|---|
| R1 | **ABI 0a slips** → Test Editor blocked | High | High | Start today, parallel to UI; Phases 1–3 unblocked | Weekly milestone check | Native lead |
| R2 | **Stale documents cause divergence** | **High** | Med | Merge 8.2 into 8.1; mark superseded content | Review + onboarding feedback | Architect |
| R3 | **DockingHost seam erodes** | Med | **High** | Architecture test; policy-free host | Automated test | Architect |
| R4 | **Persistence schema changed post-release** | Med | **High** | Land D1 + D3 before first persistence ship | Schema review gate | Architect |
| R5 | **Composition root merge conflicts** | **High** | Med | Feature modules own their registration files | PR conflict rate | Tech lead |
| R6 | Test Editor is one large single-owner feature | Med | Med | Split by section VM (5.3 §1) | Milestone burn-down | Tech lead |
| R7 | Automatic geometry creeps in "helpfully" | Med | Med | Blank navigation cells binding; call-graph test | Automated test | Architect |
| R8 | AvalonDock upgrade breaks custom chrome | Low | Med | Style via setters, never replace templates *(twice-learned)* | Upgrade smoke test | WPF lead |
| R9 | Engine not thread-safe; concurrent entry | Low | **High** | Single serialized worker; debug thread assert | Assert + stress test | Native lead |
| R10 | Bottom group exceeds 4 tabs with no owner | Med | Low | Assign displacement authority now | Edge-budget check | Architect |

---

## Part 10 — Implementation Roadmap

Sequenced to **minimise merge conflict**, not to maximise parallelism.

### Milestone 1 — Document Core *(2 developers)*
**Goal:** `IDocumentManager` + `DocumentKey` + preview/pin policy as a pure model.
**Depends on:** nothing. **Deliverables:** document model, identity, policy, `IDockingHost`
adapter, furniture-only Reset (fixes D5). **Tests:** unit tests for every state transition and
every 8.2 edge case (E1–E9). **Exit:** documents open/close/preview/pin/dispose correctly with
**zero WPF in the model**; existing shell still runs. **Risk:** low — isolated.

### Milestone 2 — Navigation & Workspace *(2 developers)*
**Goal:** `INavigationService` + history; `IWorkspaceService` + edges-as-groups (D1); persistence
with schema version. **Depends on:** M1. **Deliverables:** navigation table implemented,
back/forward, panel strip, workspace/session split. **Tests:** navigation table row-by-row;
persistence round-trip; corrupt/unknown-entry recovery. **Exit:** every row of the Stage 8.1 §4
table verifiable by test. **Risk:** medium — persistence schema is permanent.

### Milestone 3 — Search & Commands *(1–2 developers)*
**Goal:** Quick Open, Command Palette, breadcrumb (closes 8.2 O1), `WorkspaceContext` +
CanExecute rework. **Depends on:** M1, M2. **Deliverables:** index, three providers, palette,
gesture binding. **Tests:** ranking, 18k-function index build time, cancellation. **Exit:**
search is a viable primary navigation path at scale. **Risk:** low.

### Milestone 4 — ABI 0a + Test Editor *(2 developers: 1 native, 1 managed)*
**Goal:** snapshot read + mutation ABI; Test Editor with rich stubs. **Depends on:** 7.1 spec;
M1–M3 for the shell. **Deliverables:** 0a exports, round-trip tests **including over-length
strings**, Test Editor sections, undo via inverse batches. **Exit:** author and save a test
against a real engine. **Risk:** **highest in the project** — start the native half at M1.

### Milestone 5 — ABI 0b + Execution *(2 developers)*
**Goal:** run, results, progress, cancellation, history, diff.
**Exit:** the full failure loop works end to end. **Risk:** medium — the contract is specified.

**Cross-cutting, continuous:** diagnostics window (M2), architecture tests (M1 onward),
AvalonDock chrome theming (M2–M3, before it calcifies).

---

## Part 11 — Multi-Developer Readiness

### 11.1 Five developers on Monday — yes, with these boundaries

| Dev | Area | Conflict exposure |
|---|---|---|
| A | Document core + DockingHost | Low — new files |
| B | Workspace, persistence, panel strip | Low |
| C | Search, commands, palette | Low |
| D | Project surfaces (Explorer, Properties, Overview) | Medium — shared resource dictionaries |
| E | **Native ABI 0a (C++)** | **None** — different language, different repo area |

### 11.2 Frozen contracts (change requires architect approval)

`DocumentKey` · `IDocumentManager` · `IDockingHost` · `NavigationTarget` · `ISelectionContext` ·
`IFeatureModule` / `IFeatureRegistry` · persisted schemas · `candoit_abi.h`.

### 11.3 Merge-conflict hotspots and their fixes

| Hotspot | Fix |
|---|---|
| `ServiceRegistration.cs` | **Feature modules own their registration files**; the root only lists modules |
| `Docking.xaml` (one shared dictionary) | **Split per feature**; merge at composition |
| `AppCommandId.cs` (one file, all ids) | **Per-feature id classes**, namespaced |
| `ShellWindow.xaml` | Freeze after M2; contributions arrive via registration, not markup |

**Without these four changes, every developer edits the same four files daily.** This is the
most practical finding in Part 11.

### 11.4 Under permanent architectural review

The frame, the DockingHost, the ABI header, persisted schemas, and any new pane.

---

## Part 12 — Final Verdict

### 12.1 Strengths

- **A UX contract with testable invariants** — rare, and it has already prevented three fake features
- **Seams that isolate the two riskiest dependencies** — AvalonDock behind `IDockingHost`, the engine behind `Interop` (the latter already proved itself: .NET 8 needed no port)
- **A document model with correct identity from day one**, including the split-view case
- **Capability honesty enforced by rule**, repeatedly caught real gaps
- **Phases 1–3 already built and running** — this is not a paper architecture
- **Every ABI gap found and specified before it blocked code**

### 12.2 Weaknesses

- The document set is **not self-consistent** (Part 1) — the dominant risk
- Feature-module architecture existed nowhere until this document
- No diagnostics or observability story until this document
- AvalonDock chrome theming deferred twice
- Bottom-group budget has no owner

### 12.3 Open risks

R1 (ABI schedule) · R2 (stale documents) · R3 (seam erosion) · R4 (schema) · R5 (merge
bottleneck). All have named mitigations and owners.

### 12.4 Must fix before implementation

| # | Fix | Cost |
|---|---|---|
| 1 | **Merge Stage 8.2 amendments into 8.1** — the frozen contract currently contains D1–D5 | Hours |
| 2 | **Mark superseded content** in Stages 5, 5.2, 6 (workspace modes, Source placement, build order) | Hours |
| 3 | **Land D1** (edges as tab groups) in the first persistence code | Small |
| 4 | **Land D3** (`ViewIndex` in identity) before any key is persisted | Small |
| 5 | **Fix Reset Layout** to furniture-only (live defect) | Small |
| 6 | **Adopt feature-module registration** before the second developer joins | Medium |

### 12.5 Nice to have

Diagnostics window (M2) · AvalonDock chrome theming · deep-link URIs · telemetry (V2).

### 12.6 Never revisit

Stable Frame / Fluid Documents · adapt-activation-never-geometry · Source as a document · the
engine behind one interop assembly · the status/diagnostic distinction · capability honesty.

### 12.7 Must stay frozen

The four UX principles · the eighteen invariants (as amended) · the layer map and its three seams
· document identity · the ABI's additive-only versioning rule.

### 12.8 May evolve

Pane membership (within the edge budget) · document kinds · search providers/ranking · workspace
profiles · theming · feature set.

---

## Is this architecture ready to begin implementation?

# YES

**Why:**

1. **Every layer is specified to the level where two developers land on the same design** — the layer map, the seams, document identity and policy, the navigation table, lifetimes, and disposal chains are all decided, not suggested.
2. **The two highest-risk dependencies are isolated behind single adapters.** The interop seam has already been proven in practice — Test Studio referenced the engine binding on .NET 8 with no port at all. That is evidence, not a promise.
3. **The riskiest policy is buildable and testable first, in isolation.** `IDocumentManager` is a pure model with no WPF; Milestone 1 de-risks the hardest part before anything depends on it.
4. **Phases 1–3 are already implemented and running** — 83 tests, clean build, a launching shell. The architecture has survived contact with code, including three bugs that produced permanent rules.
5. **The remaining unknowns are scheduled, not undiscovered.** The ABI gaps were found, specified in full (7.1), and are a parallel native workstream — not architectural risk.
6. **The must-fixes are bounded and cheap.** Four are editorial, two are schema decisions that are free today. **None requires inventing architecture**, which is the actual test of readiness.

**The honest caveat:** the largest risk to this project is not its architecture but its
**documentation drift**. Twelve specifications, several superseded in part, one labelled "frozen"
while containing five known defects. Fix items 1–2 in §12.4 *before* the second developer reads
anything, or the architecture will be correct while the software built from it is not.
