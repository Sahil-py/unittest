# RDL1 — Real Dependency Linkage, Part 1: DependencyClosureBuilder

**Status:** DependencyClosureBuilder implemented and validated. **Not integrated into the build.**
Stub policy, Generation, FixtureBuilder, KnowledgeExtractor unchanged. No commits.
Tags: **MEASURED**, **HYPOTHESIS**, **RECOMMENDATION**.

Follows the approved design decision (Option 1 — per-TU external dump). Engine exports facts; the
closure is computed outside the engine.

---

## 1. Engine changes

**MEASURED: no Engine (ABI/DLL) change was required.** The frozen ABI already exposes every fact the
closure needs:

| Fact needed | Already exposed by |
|---|---|
| symbol → defining TU | `cdi_project_get_function` → `cdi_function_info{ name[128], file[260] }` |
| TU → symbols it calls | `cdi_project_get_function_callee_count` / `cdi_project_get_function_callee` → `cdi_name_info` |

The only change is a **new read-only EngineCli command**, `deps <root>`
([native/EngineCli/src/main.cpp](../EngineCli/src/main.cpp) → `run_deps`), which prints those facts.
It contains **no closure logic, no linkage policy, and no domain knowledge** — two passes over the
existing call graph, emitted through `std::map`/`std::set` so output is sorted and deterministic.

**MEASURED: no hardcoding.** `list.c`, `queue.c`, `heap_4.c` and every FreeRTOS module name are
absent from both the exporter and the builder. Everything is derived from analysis facts.

## 2. Export format

Tab-separated, one fact per line, sorted:

```
DEF <tu> <symbol>     # <tu> defines <symbol>
REF <tu> <symbol>     # <tu> references <symbol> but does not define it
```

**MEASURED on the corpus** — `EngineCli deps <corpus>` → exit 0, 322 lines, **197 DEF / 123 REF**
across **8 TUs**:

| TU | DEF | REF |  | TU | DEF | REF |
|---|---:|---:|---|---|---:|---:|
| event_groups.i | 12 | 12 | | queue.i | 35 | 22 |
| heap_4.i | 11 | 5 | | stream_buffer.i | 27 | 15 |
| list.i | 5 | 0 | | tasks.i | 64 | 19 |
| port.i | 15 | 30 | | timers.i | 28 | 20 |

It captures the exact ADR-026 blocker edge as data:

```
REF  event_groups.i  vListInitialise
DEF  list.i          vListInitialise
DEF  heap_4.i        pvPortMalloc
```

## 3. Closure algorithm

[testmodel/dependency_closure.h](../TestModel/include/testmodel/dependency_closure.h) +
[dependency_closure.cpp](../TestModel/src/dependency_closure.cpp). Standard library only, **outside
the Engine**, language-agnostic — a reachability fixpoint over symbol facts, with nothing specific to
C or to FreeRTOS.

BFS from the entry TU: for each TU dequeued, walk its `referenced` symbols; look each up in
`defining_tu`; a symbol no project TU defines is recorded as **unresolved** (it stays stubbed);
otherwise the defining TU is enqueued **the first time only**.

| Requirement | How | Test |
|---|---|---|
| Transitive | BFS to fixpoint | `closure is transitive and minimal` |
| Minimal | only TUs reachable *from* the entry | same test (a TU that references the entry is excluded) |
| No duplicate traversal | `visited` set gates enqueue; each TU expanded once | `cycles terminate safely…` + real-facts uniqueness check |
| Cycle-safe | same `visited` set; A↔B terminates | `cycles terminate safely and each TU is expanded once` |
| Deterministic | BFS over `std::set` (sorted) edges; sorted unresolved/edges | `identical facts give identical closures` + re-build equality on real facts |

`Closure` also carries `edges` (`"<from> -> <symbol> -> <to>"`) so any linkage decision is
explainable back to the fact that caused it.

## 4. Example closures (MEASURED, from the real exported facts)

```
event_groups.i   n=7  [event_groups.i heap_4.i tasks.i list.i port.i timers.i queue.i]  unresolved=31
queue.i          n=6  [queue.i heap_4.i tasks.i list.i port.i timers.i]                 unresolved=31
tasks.i          n=6  [tasks.i heap_4.i port.i list.i timers.i queue.i]                 unresolved=31
stream_buffer.i  n=7  [stream_buffer.i heap_4.i port.i tasks.i list.i timers.i queue.i] unresolved=31
```

`event_groups.i` resolves 12 cross-TU edges, including the one ADR-026 traced:

```
vListInitialise                  -> list.i        <- the ADR-026 infinite loop
vTaskRemoveFromUnorderedEventList-> tasks.i       <- the stubbed no-op that never shrank the list
pvPortMalloc / vPortFree         -> heap_4.i
vPortEnterCritical / vPortExitCritical / vPortGenerateSimulatedInterrupt -> port.i
uxTaskResetEventItemValue, vTaskPlaceOnUnorderedEventList, vTaskSuspendAll,
xTaskGetSchedulerState, xTaskResumeAll                                  -> tasks.i
```

**MEASURED — the closure boundary lands exactly on the project boundary.** All 31 unresolved symbols
are Win32 host APIs (`CreateThread`, `CreateEventA`, `GetThreadContext`, `ReleaseMutex`, …). Every
symbol defined *inside the project* resolves; everything outside stays stubbed. That fell out of the
facts — no allow-list, no module names.

## 5. Performance (MEASURED)

| Step | Cost |
|---|---|
| `EngineCli deps <corpus>` (full analysis + export) | **1962 / 1850 / 1908 ms** (3 runs) |
| Parse 322 fact lines + build closures for **all 8 TUs** | **10.3 ms** total (Debug build) |

Negligible against the ~752 ms/harness measured in ADR-019. Closure computation is not a cost
concern at this corpus size.

## 6. Closure size (Task 5, MEASURED)

Over all 8 TUs: **average 5.62 TUs linked, maximum 7, largest = `event_groups.i`.**

**MEASURED, and the most important finding here:** the closure is **~70% of the project** (5.62/8).
FreeRTOS is densely interconnected — `tasks.i` ↔ `queue.i` ↔ `timers.i` are mutually recursive, so
almost any entry point drags in nearly the whole kernel. This is a correct closure, not a bug: the
algorithm returns what the code actually requires.

**HYPOTHESIS:** on a less interconnected codebase (typical automotive ECU modules) the closure will
be a small fraction of the project. The ~70% figure is a property of *this* corpus, not of the
method. Unverified — no second corpus measured.

**HYPOTHESIS (the trade-off, unresolved and deliberately not decided here):** linking ~70% of the
project real means stubs no longer intercept intra-kernel calls, so stub-based oracles over those
functions weaken, and unit isolation degrades toward integration testing. ADR-026 already flagged
this; the closure size makes it sharper than expected. **This must be decided explicitly, with the
isolation loss measured, before the stub policy changes.**

## 7. Regression status (MEASURED)

- Build: TestModel + NativeTests compile clean, x64 Debug, no new warnings.
- `NativeTests.exe rdl1` → **55 passed, 0 failed** (4 synthetic invariant tests + the real-facts
  corpus closure test).
- Full suite: see below.
- **Zero behaviour change** — nothing consumes the closure yet. `deps` is a new, opt-in, read-only
  command; `DependencyClosureBuilder` has no callers in Generation or the harness path.

## 8. Recommendation

**RECOMMENDATION:** accept RDL1 part 1 (facts export + closure builder) as validated, then treat the
stub-policy change as its **own gated milestone** — the closure being ~70% of this corpus means the
isolation trade-off is a real design decision, not a detail of wiring it up. The next step should
measure that: link the closure for a small set of CUTs (`xEventGroupClearBits` is the one ADR-026
already has a measured passing counterfactual for), and report both the execution gain **and** how
many stub-based oracles stop intercepting.

**Not done, by instruction:** no Generation change, no FixtureBuilder change, no stub-policy change,
no build integration, no commits.
