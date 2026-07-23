# Phase 2 — Execution Bring-up Report

**Objective:** make Generate → Build → **Execute** work on all 186 validated GCC-corpus
harnesses. Not coverage, not reporting — execution to completion.

**Measurement:** every harness re-measured from scratch (not trusting the syntax-only
numbers). Corpus: FreeRTOS/MinGW, 9 TUs, 186 CUTs. Compiler-driven path (`CDI_HOST_GCC`
set). Build+run mirrors `GccBackend` exactly: `gcc -std=c11 -w <inc> harness.c -o exe`
(compile **and link**), run the exe with a 10s hang-ceiling, classify by whether stdout
contains the `CDI_TESTS total=.. passed=..` summary.

> This build differs from the earlier 186/186 result, which used `-fsyntax-only` (no link,
> default dialect). Under the real execution build (`-std=c11` + link + run) the numbers
> are very different — which is exactly why STEP 1 re-measures.

---

## STEP 1 — Measured outcomes (all 186)

| Outcome | Count | Meaning |
|---------|------:|---------|
| **EXEC_CLEAN** | **26** | built, launched, ran to completion, all tests passed |
| TIMEOUT | 102 | built, launched, **hung** (killed at 10s) |
| CRASH | 46 | built, launched, died with no `CDI_TESTS` summary (host segfault) |
| BUILD_FAIL | 12 | fails to compile/link under `-std=c11 -w` + link |
| TEST_FAIL | 0 | (none: every harness that ran to completion passed all its tests) |
| EXEC_FAIL | 0 | (none) |

**Execution-green today: 26 / 186.**

### Failures grouped by identical cause

**BUILD_FAIL (12) — one cause, all `port.c`:**
`undefined reference to __imp_timeGetDevCaps` (and `__imp_timeBeginPeriod`,
`__imp_timeEndPeriod`). The FreeRTOS Windows-simulator port calls Win32 multimedia-timer
APIs that live in `winmm`, which MinGW does not link by default. All 12 `port.c` CUTs share
this single link failure.
CUTs: vPortEndScheduler, pxPortInitialiseStack, vPortEnterCritical, vPortExitCritical,
vPortSetInterruptHandler, xPortStartScheduler, vPortCloseRunningThread, vPortDeleteThread,
prvProcessSimulatedInterrupts, prvProcessTickInterrupt, vPortGenerateSimulatedInterrupt,
vPortGenerateSimulatedInterruptFromWindowsThread.

**CRASH (46) — one structural cause:** the harness drives parameters with `{0}`/NULL, so a
CUT that dereferences a pointer (list/queue/task/timer/stream-buffer operations) faults. The
process-level crash guard in the harness is `#if defined(_MSC_VER)` `__try/__except`, which
**compiles out under MinGW** — so a single faulting test kills the whole process and every
result for that CUT is lost (exit code not even retrievable). Spread: tasks.c 15, queue.c 10,
timers.c 8, stream_buffer.c 5, list.c 5, heap_4.c 2, event_groups.c 1.

**TIMEOUT (102) — one structural cause:** a CUT driven with invalid inputs loops forever
(list traversals over self-referential/garbage pointers, scheduler/queue wait loops). There
is **no per-test time guard** on the host, so the process hangs until externally killed.
Spread: tasks.c 33, queue.c 23, stream_buffer.c 22, timers.c 14, event_groups.c 9, heap_4.c 1.

Note CRASH and TIMEOUT are the same structural gap seen twice: **the host harness has no
per-test isolation** — one bad test (fault or hang) takes down the whole process instead of
being recorded and skipped.

---

## STEP 2 — Dependency-ranked blocker list

Ranked strictly by dependency (what must work before the next can even be observed), not by
count or importance.

```
E1  Build: unresolved host system library at link  (12, all port.c)
      │   a harness that will not link cannot launch
      ▼
E2  Execute: no host per-test CRASH isolation       (46)
      │   a built harness must survive a faulting test to run to completion
      ▼
E3  Execute: no host per-test TIMEOUT isolation      (102)
      │   a built, fault-isolated harness must survive a hanging test
      ▼
   (execution green) → Oracle → Coverage → …   [OUT OF SCOPE THIS PHASE]
```

- **E1 — Build** blocks everything: 12 CUTs never produce an executable.
- **E2 — Crash isolation** and **E3 — Timeout isolation** both require a built harness and
  share one root (no per-test isolation on the host). They are ranked E2 then E3 because a
  subprocess/guard mechanism that isolates a *crash* is the foundation a *timeout* watchdog
  builds on; a single "run each test in a guarded, time-limited context" capability may
  resolve both, but they are listed separately and taken one at a time.

Regression status: no engine code changed this session — the fix has not been implemented.
Native suite last measured 3184/0 (unchanged; no code touched).

---

## STEP 3 — First blocker investigation: E1 (no implementation)

**Blocker E1 — the host link line does not provide the platform system libraries the CUT
calls (`winmm`).**

**1. Root cause.**
The harness embeds the CUT's source, which calls Win32 multimedia-timer APIs
(`timeGetDevCaps`, `timeBeginPeriod`, `timeEndPeriod`) from `winmm.dll`. These are
toolchain/system functions — correctly **not** stubbed (M6.5 Declaration Attribution drops
toolchain-origin declarations; they are not the user's code) and correctly **not** treated
as project externals. But they live in `winmm`, which MinGW/GCC does **not** link by
default (unlike the C runtime, which links automatically). The link therefore fails with
`undefined reference to __imp_timeGetDevCaps` (the `__imp_` prefix is the dllimport thunk).

**2. Owning module.**
**Execution / `GccBackend`** — specifically the host-exec build+link command
(`Execution/src/gcc_backend.cpp`, the `-o harness_gcc.exe` line). It is the sole constructor
of the link command and the only place that decides which libraries the host harness links
against.

**3. Smallest correct fix.**
Append the host platform's standard system library/libraries to the **host-exec** link line
in `GccBackend`. For the MinGW/Windows host that is `winmm` (the Windows-sim port's timer
dependency): `... harness.c -o harness_gcc.exe -lwinmm`. Verified: adding `-lwinmm` resolves
all three symbols and produces the executable. (The cross-target branch, which only compiles
to an object, is unaffected and needs no change.)

**4. Why this module owns it.**
The unresolved symbols are real system functions — not user code (so Analysis/Attribution,
which is frozen, correctly excluded them) and not stubs (so TestModel correctly did not
synthesize them, exactly as B1 established that system functions link their real
implementation). The only remaining way to resolve them is to **link the platform library**,
and the link command is owned entirely by the Execution backend. E1 is the direct completion
of the B1 policy for a library that is not linked by default.

**5. Expected impact.**
All 12 `port.c` BUILD_FAILs → build succeeds (verified on vPortEndScheduler; the missing set
is exactly the `winmm` trio for all 12). Execution-green does not necessarily rise by 12
immediately: once these link, they will *launch* and likely surface E2/E3 (the port does real
threading/timer work), i.e. they move from "cannot build" to "builds and runs." No effect on
the other 174 harnesses; no risk to non-host/cross targets (the change is host-exec-only).
A more general future option is to source the link-library set from the compiler profile
rather than the backend — noted, not required for the minimal fix.

**No implementation performed.** Investigation only, per instruction. Stopping after E1.

---

## Running status (updated each blocker)

| Metric | Value |
|--------|-------|
| Execution green (EXEC_CLEAN) | 32 / 186 |
| E1 (host link / winmm) | **DONE** — BUILD_FAIL 12 → 0 |
| E2 (host crash isolation) | **DONE** — whole-harness CRASH 51 → 0 |
| Remaining blocker | E3 (timeout isolation, 109) |
| Regression | none — native suite 3184 / 0 |
| Native suite | 3184 / 0 |

### E2 result (implemented) — process-per-test crash isolation

- **Files changed:** `TestModel/src/renderer.cpp` (harness `main` gains single-test-by-index),
  `Execution/src/gcc_backend.cpp` (host path spawns one process per test).
- **Whole-harness CRASH: 51 → 0** across all 186. The 51 crash harnesses became **45**
  COMPLETED_CRASH (run to completion, each crash isolated to its own process) + **6** that revealed
  a *hidden hang* once the crash was isolated (→ E3).
- **Full 186 distribution:**

  | Outcome | Before E2 | After E2 |
  |---|---:|---:|
  | EXEC_CLEAN | 32 | 32 |
  | CRASH (whole-harness) | 51 | **0** |
  | COMPLETED_CRASH (isolated) | — | 45 |
  | TIMEOUT | 103 | 109 |
  | BUILD_FAIL | 0 | 0 |

- Regression: native suite **3184 / 0** (M17 backend tests pass; no-argument harness behaviour
  unchanged for the other backends).

### E1 result (implemented)

- **File changed:** `Execution/src/gcc_backend.cpp` (host-exec link line only).
- **Change:** appended `-lwinmm` to the host link command
  (`... harness.c -o harness_gcc.exe -lwinmm`). Cross-target branch untouched.
- **Before → after (full 186 re-measure):**

  | Outcome | Before | After |
  |---|---:|---:|
  | EXEC_CLEAN | 26 | **32** |
  | CRASH | 46 | 51 |
  | TIMEOUT | 102 | 103 |
  | **BUILD_FAIL** | **12** | **0** |

  The 12 `port.c` CUTs redistributed to 6 EXEC_CLEAN, 5 CRASH, 1 TIMEOUT — i.e. they now
  build and run; 6 pass outright, 6 hit the downstream E2/E3 isolation gaps. No non-`port.c`
  harness changed. Nothing but the host link line was modified — stub generation, frontend,
  analysis, generation, and execution logic are untouched.
