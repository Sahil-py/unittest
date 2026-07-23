# Final Architecture Review & Implementation Readiness Audit

Adversarial panel review of Stages 5, 5.1, 5.2, 5.3 and 6. **No praise. Findings only.**

**Verdict: CONDITIONAL GO — Readiness 68/100.** Four blockers, all closable without redesign. Stage 6's
"READY TO IMPLEMENT" verdict was **too optimistic** and is corrected in §1.

---

## 0. Headline finding — Stage 6 mis-scoped the ABI gap

Stage 6 listed the **Test Editor as immediately available** and placed it in Phase 4, pre-ABI. I read
`native/include/candoit_abi.h` (50 exports, all enumerated). That is **wrong**, in two independent ways.

### 0.1 There is no mutation API. At all.

Every export is `create / add_source / add_include_dir / analyze / generate_tests / save_tests / open / close`
plus **read-only getters**. There is not one `set_`, `add_test`, `update_test`, `delete_test`, or
`set_input` in the entire ABI.

**The Test Editor can display a test case. It cannot save a single edit.** The primary workspace of the
product — the subject of all of Stage 5.3 — is ABI-blocked end to end. `cdi_project_save_tests` persists the
*engine's* in-memory tests, which managed code has no way to modify.

### 0.2 The rich stub surface is not in the ABI either

```c
typedef struct cdi_test_stub {
    uint32_t size;  uint32_t configure_return;  int64_t return_value;
    uint32_t expect_called;  int64_t expected_call_count;  char name[96];
} cdi_test_stub;
```

No `return_sequence`. No `arg_rules`. No `min_calls`/`max_calls`. And `cdi_test_info` has no
`expected_call_order`.

**Stage 5.3 §3 — the rich stub editor, which existed specifically to close blocker B-1 — cannot read the data
it edits.** M5 shipped, is fully tested, and is invisible across the ABI. This is the same failure mode as
the BuildApi gap, found a second time: engine capability that was never bridged.

### 0.3 Corrected scope and critical path

The ABI workstream is roughly **twice** what Stage 6 assumed, and gates ~two-thirds of the product:

| Workstream | Contents | Gates |
|---|---|---|
| **Phase 0a — Test Model ABI** | Rich-stub read fields, `expected_call_order`, full test-case **mutation + persistence** (create/update/delete test, set inputs/stubs/expected/requirements) | **Phase 4 (Test Editor)** |
| **Phase 0b — Execution ABI** | BuildApi, History, CBT, Coordinator (ADR-029 §M1) | **Phase 5 (Run)** |

**0a must precede 0b.** Phase 4 is the largest UI workstream in the programme and is gated by 0a; Phase 5 is
smaller and gated by 0b. Stage 6 had this backwards by treating the ABI as one undifferentiated block.

### 0.4 The fixed-buffer trap in any future write API

`char value[96]`, `type_text[96]`, `name[96]`, `justification[192]`. Read-only today, so over-length content
is a display bug. **The moment a symmetric write API reuses these structs, truncation becomes silent data
loss** — a C initializer or long macro expression >95 chars would be read truncated, then written back
truncated, destroying the user's test. Real embedded code hits this.

**Requirement for 0a:** the write path must either use length-delimited strings or return an explicit
truncation status. Never silently truncate on a round trip.

---

## 1. Architecture audit

| # | Finding | Sev |
|---|---|---|
| A1 | **Selection ↔ Navigation cycle.** `INavigationService` sets `ISelectionContext`; Explorer observes selection and sets selection on click. Re-entrant loop / infinite recursion on first integration. **Fix:** one-way flow — views *request* navigation, never write selection; `ISelectionContext` raises change events with a re-entrancy guard. | High |
| A2 | **Open documents persisted twice.** AvalonDock's `layout.xml` serializes document panes; `IDocumentService` also owns open-document identity. Two owners, guaranteed drift. **Fix:** layout owns *placement only*; DocumentService owns *identity + dirty*; on restore, DocumentService re-opens and layout positions. | High |
| A3 | **17 singleton services approaches service explosion.** `IThemeService` is a property of `ISettingsService`; `INotificationService` and `IDialogService` overlap. **Fix:** merge Theme into Settings; keep Notification (non-modal) and Dialog (modal) separate but document the boundary — modal vs non-modal is the only distinction. | Med |
| A4 | **`TestEditorViewModel` remains the god-object risk** even decomposed — it owns dirty state, coordinates five children, and will attract undo, validation and save. **Fix:** dirty/undo belongs in a `TestCaseEditSession` model object, not the VM. | Med |
| A5 | **No undo/redo anywhere in any Stage 5.x document.** Structured-data editing without `Ctrl+Z` is not acceptable in an engineering tool, and undo is architectural — retrofitting it after Phase 4 means rewriting every section VM. **Fix:** decide now (§9 Missing Decisions). | **High** |
| A6 | **Test CRUD beyond create is undesigned.** Rename, delete, reorder, and `TestCase.id` allocation (who assigns? collision on merge?) appear nowhere. | Med |
| A7 | **Multi-select contradiction.** Stage 5.2 specifies a "Run Selected" command; `ISelectionContext` is single-valued. | Med |
| A8 | **The ABI is chatty by construction** — one P/Invoke per input, per stub, per requirement. A 16k-test project is ~100k transitions if loaded eagerly. **Fix:** load lazily per function, never eagerly per project. Make this a rule, not a hope. | Med |

---

## 2. Native integration audit

| # | Finding | Sev |
|---|---|---|
| N1 | **Shutdown ordering undefined.** If a background engine call is in flight at app exit, disposing the engine mid-call is a crash. **Fix:** drain queue → cancel outstanding → await → dispose, with a bounded timeout. | **High** |
| N2 | **SafeHandle is being relied on for the wrong guarantee.** It prevents handle *recycling*, not logical concurrency. It will not save you from a concurrent or mid-call dispose. | **High** |
| N3 | **Callback delegate lifetime (Phase 0b).** A managed `ProgressCallback` passed to native and not rooted will be collected → hard crash, intermittent, load-dependent. **Fix:** `GCHandle` root for the callback's whole lifetime; never pass a lambda directly. | **High** |
| N4 | **Callback deadlock.** Progress arrives on the *engine's* thread. If the handler marshals synchronously (`Dispatcher.Invoke`) while the UI thread awaits the engine call, it deadlocks. **Fix:** post asynchronously only — `IProgress<T>`/`BeginInvoke`. Never `Invoke` from a native callback. | **High** |
| N5 | **Managed exceptions must not escape into native.** An exception thrown inside a callback unwinds into C++ — undefined behaviour. **Fix:** every callback body wrapped in `try/catch`-all that swallows and records. | **High** |
| N6 | **Cancellation flag semantics unspecified.** A bool marshalled by value is a copy; setting it managed-side does nothing. **Fix:** pinned shared memory or an explicit `cdi_*_cancel(handle)` export. Decide in Phase 0. | **High** |
| N7 | **`noexcept` at the boundary unverified.** A C++ exception crossing a flat C ABI is UB. **Fix:** every Phase 0 export must be `noexcept` and translate to `cdi_status`. Add an ABI test. | High |
| N8 | **Memory ownership convention undocumented for 0a.** Reads use caller-allocated fixed structs (fine). Writes and variable-length data (sequences, arg rules) need an explicit rule: caller-provides-buffer with a two-call size query, or native-allocates + explicit free. Do not invent per-export. | High |
| N9 | **Engine is not documented thread-safe** — Stage 6 §11 mandates serialization; nothing enforces it. **Fix:** make the serialized worker the *only* access path; assert on the calling thread in debug. | Med |

---

## 3. WPF audit

| # | Finding | Sev |
|---|---|---|
| W1 | **Event-subscription leaks — the #1 WPF leak, and this design is maximally exposed to it.** Singleton services (`ISelectionContext`, `IValidationService`) raise events; *transient* document VMs subscribe. With preview tabs churning constantly, every closed document leaks. **Fix:** `IDisposable` on document VMs, `IDocumentService` disposes on close, weak events for singleton→transient subscriptions. Enforce with a leak test. | **High** |
| W2 | **Virtualization is silently disabled** by placing an `ItemsControl`/`DataGrid` inside a `ScrollViewer`, a `StackPanel`, or an auto-sized grid row. It fails open — the app works, just slowly, and nobody notices until 10k rows. **Fix:** an automated check plus a review rule. | **High** |
| W3 | **`ObservableCollection.Add` in a loop.** Each add raises `CollectionChanged` → layout pass. Populating 16k results one at a time will freeze the UI for many seconds. **Fix:** build off-thread, assign once; or a bulk-add collection. | **High** |
| W4 | **AvalonDock caches closed document views** in some configurations — views outlive their VMs. **Fix:** explicit teardown on document close; verify with the leak test. | Med |
| W5 | `async void` outside event handlers swallows exceptions into the void. **Fix:** ban by analyzer rule. | Med |

---

## 4. Performance audit

**First: 1M is not a real scenario.** The production corpus (SAS_ECU) is 61k LOC, 154 TUs, **16,606 tests**,
186k stubs. Realistic ceilings: ~20k tests and ~5k functions per project; ~100k tests across a multi-project
workspace. Designing for 1M would be speculative work. Designing for 100k is not.

| # | Hidden cost | Sev |
|---|---|---|
| P1 | **Explorer badge computation is O(n²).** If each function node scans results for its status, 5k functions × 16k results = 80M ops **on every run completion**. **Fix:** build a `Dictionary<TestIdentity, Result>` once per run; nodes do O(1) lookups. Same pattern for Problems badges. | **High** |
| P2 | **`TestCase.history` is embedded in the model** (`std::vector<ExecutionRecord>` per test). 16k tests × 100 runs = 1.6M records loaded at project open, and the project file grows without bound. This is a **backend** scaling defect the UI merely exposes. **Fix:** cap retained records or externalise to `HistoryStore` (which already exists — the duplication is the smell). | **High** |
| P3 | **Eager ABI population** (A8): ~100k P/Invokes to load a full project. **Fix:** lazy per-function. | High |
| P4 | **Quick Open re-scoring on every keystroke** with full re-sort and collection rebuild. **Fix:** score off-thread, debounce ~100ms, take top 50, replace the collection once. | Med |
| P5 | **DiffPlex on a large generated harness** is O(n×m) worst case; harnesses for large TUs are big. **Fix:** size cap with a "too large to diff" state. | Med |
| P6 | **AvalonEdit syntax highlighting on multi-MB generated files.** Stage 5.1 mandated a threshold but never set one. **Fix:** highlighting off above ~2MB; folding off above ~50k lines. | Med |

---

## 5. UX audit

| # | Finding | Sev |
|---|---|---|
| U1 | **No undo/redo** (A5). The single largest UX gap in the design. | **High** |
| U2 | **No autosave / crash recovery.** Long authoring sessions with no save prompt on crash = lost work. Decide: autosave to `.candoit/`, or explicit save with a dirty-close prompt. | High |
| U3 | **Error recovery undesigned for the common case:** engine unavailable at startup is *the* most-hit path in developer environments, and the design only says "report it". What is the app's degraded mode? Currently unspecified. | Med |
| U4 | **Multi-monitor:** floating panels' positions must be validated against current monitor geometry on restore, or panels restore off-screen when a monitor is disconnected. A very common real-world failure. | Med |
| U5 | Workspace-mode switching does not define what happens to *unsaved* editor state or scroll position. Specify: modes change visibility only, never document state. | Low |

---

## 6. Security audit

**Threat model must be stated explicitly, because it is unusual:** this product's *function* is to compile
and execute code derived from project files. A project file is therefore **trusted input, equivalent to a
Makefile**. That must be written down, or reviewers will keep re-raising it.

| # | Finding | Sev |
|---|---|---|
| S1 | **Command injection.** Defines and include paths from `.cdiproj`/environment config flow into a compiler command line (`msvc_compiler.h`). Unquoted/unvalidated values allow arbitrary flag or command injection. Within the trust model this is "expected", but a *shared* project file from a colleague is a real vector. **Fix:** quote and validate; reject shell metacharacters in defines. | High |
| S2 | **Path traversal.** `.cdiproj` stores relative paths; `../../..` escapes the project root on load. **Fix:** canonicalise and reject paths outside the project root unless explicitly absolute-and-confirmed. | High |
| S3 | **Predictable temp paths** in the work root permit symlink/pre-creation attacks on multi-user machines. **Fix:** per-session randomised subdirectory. | Med |
| S4 | **DLL loading.** `Engine.dll` resolved by default probing order is hijackable. **Fix:** load from an application-relative absolute path. | Med |
| S5 | **Logging leaks IP.** Serilog capturing source paths, defines and code excerpts into support bundles. **Fix:** documented redaction policy. | Low |

---

## 7. Testing strategy

| Layer | Approach | Note |
|---|---|---|
| ViewModel unit tests | **The bulk of the suite.** Enabled structurally by `UseWPF=false` | The payoff of the layering |
| Service tests | Against fakes; real engine only in integration | |
| **ABI round-trip tests** | For 0a especially: write → read → compare. **Must include over-length strings** to catch §0.4 truncation | Highest-value new tests |
| Architecture tests | Phase 1, not Phase 6: no DllImport outside Interop; Core references nothing; ViewModels reference no WPF controls; x64 everywhere | Cheap, preserves the design |
| Golden-master | Model → rendered C. UI edits data; data drives rendering. Catches unintended rendering changes | Reuses existing engine discipline |
| **Leak tests** | Open/close 1000 documents; assert no unbounded growth. Directly targets W1/W4 | Non-optional given W1 |
| Performance benchmarks | Synthetic 10k-test project **in Phase 2**, not Phase 6 | Targets P1/P3 |
| UI automation | **Smoke only** — launches, opens project, no crash. A large WinAppDriver suite is a maintenance sink with poor defect yield | Deliberately thin |
| Crash/robustness | Corrupt `.cdiproj`, missing `Engine.dll`, ABI mismatch, missing generated files, engine unavailable | U3's degraded mode |

---

## 8. Technical debt assessment — what developers will actually do

| Predicted shortcut | Likelihood | Damage | Prevention |
|---|---|---|---|
| **Read/write the `TestProject` JSON directly to work around the missing write API** | **Near-certain** while 0a is incomplete | **Severe** — duplicates the schema in managed code, guarantees drift, breaks the ABI-only rule permanently | Deliver 0a *before* Phase 4 starts. This is the strongest argument for the §0.3 reordering |
| Call the engine on the UI thread "just this once" | High | Freezes, then crashes | Debug-mode thread assert inside `IEngineGateway` |
| Add `ServiceLocator.Get<T>()` when constructor injection is awkward | High | Hidden dependencies, untestable VMs | Architecture test; no static provider exists to reach |
| Subscribe to singleton events without unsubscribing | **Near-certain** | Leaks (W1) | Leak test + `IDisposable` documents |
| Inject `Dispatcher` into a ViewModel | Med | Breaks testability | Architecture test |
| Disable virtualization to fix a layout bug | Med | Silent O(n) rendering | Automated check (W2) |
| Widen `TestEditorViewModel` instead of adding a section VM | High | God object | Line-count guard + review rule |

---

## 9. Missing decisions

| # | Decision | Class | Blocks coding? |
|---|---|---|---|
| D1 | **Test-model mutation ABI** (§0.1) | **Critical** | **Yes — Phase 4** |
| D2 | **Rich-stub ABI read fields** (§0.2) | **Critical** | **Yes — Phase 4** |
| D3 | **Undo/redo model** — command pattern vs snapshot; scope (field/section/test) | **Critical** | **Yes — Phase 4 architecture** |
| D4 | **Callback / cancellation / shutdown contract** (N1, N3, N4, N6) | **Critical** | Yes — Phase 0b design |
| D5 | Autosave vs explicit save + crash recovery | Important | No — Phase 4 |
| D6 | Test CRUD + `TestCase.id` allocation | Important | No — Phase 4 |
| D7 | Multi-select model for "Run Selected" | Important | No — Phase 5 |
| D8 | Open-documents ownership (A2) | Important | No — Phase 3 |
| D9 | `TestCase.history` retention policy (P2) | Important | No — but sooner is cheaper |
| D10 | Degraded mode when engine unavailable | Important | No — Phase 1 |
| D11 | String truncation policy for writes (§0.4) | Important | Yes — with D1 |
| D12 | Fixed-buffer sizes / variable-length convention (N8) | Important | Yes — with D1 |
| D13 | Theme service merge (A3) | Minor | No |
| D14 | Diff/highlighting size thresholds (P5, P6) | Minor | No |
| D15 | Log redaction policy (S5) | Minor | No |
| D16 | 1M-object support | **Ignore** | Not a real scenario (§4) |

**Phases 1, 2 and 3 are unblocked by all of the above** and can start immediately.

---

## 10. Roadmap review

**Corrected critical path:**

```
Phase 0a (Test Model ABI) ──────────────▶ Phase 4 (Test Editor)   ← LONGEST PATH
Phase 0b (Execution ABI) ───────────────────────▶ Phase 5 (Run)
Phase 1 (Shell) ▶ Phase 2 (Project/Nav) ▶ Phase 3 (Viewers) ──────▶ Phase 6 (Hardening)
```

| Question | Answer |
|---|---|
| Can workstreams run in parallel? | Yes — native (0a→0b) and UI (1→2→3) are fully independent until Phase 4 |
| Is the critical path correct? | **No.** Stage 6 treated the ABI as one block gating only Phase 5. It is two blocks, and 0a gates the *larger* UI phase |
| Can anything be reordered? | **Yes, and must be: 0a before 0b.** Phase 4 is bigger than Phase 5 and starts sooner |
| Can idle time be reduced? | Yes — UI team runs 1→2→3 (≈ the duration of 0a) with zero native dependency. Correctly sequenced, there is **no idle time** |
| Can it finish sooner? | Yes — start 0a **now**. It is currently the whole programme's long pole and nothing has begun on it |

---

## 11. Architecture Commandments

**Layering**
1. No ViewModel references a View, `Dispatcher`, `MessageBox`, or any WPF control type.
2. No `DllImport` outside `CanDoIt.Engine.Interop`.
3. `Core` references nothing. `Services` never references Views. Dependencies point one way, always.
4. All native access goes through `IEngineGateway`. No exceptions, no "temporary" direct calls.
5. **The UI never reads or writes engine-owned file formats directly.** If the ABI cannot do it, the ABI gets extended — the schema is never duplicated in managed code.
6. No service locator. Constructor injection only. The composition root is `App.xaml.cs` and nowhere else.

**Native**
7. The engine is single-threaded from the application's perspective. One serialized worker, always.
8. Shutdown order is: stop accepting work → cancel outstanding → await completion → dispose.
9. Every ABI export is `noexcept` and returns a status. C++ exceptions never cross the boundary.
10. Every managed callback is GC-rooted for its native lifetime, wrapped in catch-all, and posts asynchronously — never `Invoke`.
11. String round-trips never truncate silently. Truncation is an error, not a rounding.

**Threading**
12. The UI thread never blocks on engine work, file I/O, or parsing.
13. Every engine operation takes a `CancellationToken`, from day one, even when the native side ignores it.
14. `async void` exists only in event handlers.

**Data & correctness**
15. Generated code is never editable — enforced by type, not by a flag.
16. Backend terminology is the only terminology. New UI nouns require a backend concept first.
17. One home per fact. No state is owned by two components.
18. No capability is shown that the backend cannot perform; unavailable capabilities state **why**.

**Performance**
19. Any collection that can exceed 200 items is virtualized, and virtualization is verified by test.
20. Collections are built off-thread and assigned once — never incrementally added to a bound collection.
21. Project data loads lazily per function. Nothing loads the whole project eagerly.

**UI**
22. Nothing is conveyed by colour alone.
23. Every component references design tokens; no literal colours, sizes or fonts.
24. Every document ViewModel is `IDisposable` and unsubscribes on close.

---

## 12. Readiness score

| Dimension | Score | Note |
|---|---|---|
| Product design completeness | 95 | Stages 5–5.3 are thorough and internally consistent |
| Backend alignment | **40** | Two capability gaps found; the primary workspace is unimplementable today |
| Architecture soundness | 80 | Layering is right; A1/A2/A5 need closing |
| Native integration readiness | **45** | Callback, cancellation and shutdown contracts all undefined |
| Performance design | 65 | Real O(n²) risks identified but unmitigated |
| Testability | 85 | Layering makes it structural |
| Security | 60 | Threat model unstated; injection/traversal unaddressed |
| DevOps readiness | 70 | `Engine.dll` deployment and CI desktop-session needs unresolved |
| **Overall** | **68 / 100** | |

---

## 13. Final recommendations & verdict

### Four blockers

| # | Blocker | Closes by |
|---|---|---|
| **B1** | Test-model mutation ABI absent (§0.1) | Specify and build Phase 0a |
| **B2** | Rich-stub fields absent from ABI (§0.2) | Include in 0a |
| **B3** | Undo/redo undesigned (A5/D3) | One design decision, before Phase 4 |
| **B4** | Callback / cancellation / shutdown contract undefined (N1–N6) | Specify with Phase 0b |

None requires product redesign. All are specification-and-build work.

### Do these before a line of UI code

1. **Start Phase 0a today.** It is the programme's long pole, nothing has begun, and until it exists the team will be *strongly* incentivised to bypass the ABI and write the JSON directly — which would permanently break Commandment 5.
2. **Write the architecture tests in Phase 1.** They are what make the commandments real.
3. **Decide undo/redo now.** It is architectural; retrofitting it means rewriting every section ViewModel.
4. **Move performance measurement to Phase 2** — P1 and P3 invalidate Explorer and Results design if found late.
5. **Write the threat model down.** "A project file is trusted input, like a Makefile" — one paragraph that prevents this being re-litigated every review.

### Verdict

> **CONDITIONAL GO.** Phases 1, 2 and 3 are approved to begin immediately — shell, docking, theming,
> navigation, project loading and viewers are unblocked and carry no unresolved decisions. **Phase 4 is not
> approved** until B1, B2 and B3 close. **Phase 5 is not approved** until B4 closes.

### The ten-year question

**Not yet — and the reason is specific, not general.**

I would maintain this architecture willingly: the layering is correct, the interop isolation has already
proven itself, and the design system and product docs are more rigorous than most shipped products ever get.

But I would not begin Phase 4 against the ABI as it stands. The gap between what the engine can do and what
the ABI exposes has now produced **two** capability blind spots — BuildApi in Stage 5.2, the entire test-model
write path and rich stubs here. Both were invisible from the design documents and only appeared on reading
the header. That pattern is the real risk over ten years: an engine that outgrows its own boundary, with the
UI team quietly routing around it.

**Close B1–B4 and the answer becomes yes.** Until then the honest statement is CONDITIONAL GO, and the single
most valuable action available is to start Phase 0a today.
