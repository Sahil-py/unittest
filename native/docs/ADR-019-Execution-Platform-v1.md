# ADR-019 — Execution Platform v1 (Freeze)

**Status:** PROPOSED FREEZE. Measurement milestone before Environment Modeling.
**Scope:** the host execution platform delivered by E1 (link), E2 (crash isolation), E3
(timeout isolation). No code changed in this review — measurement and documentation only.
Every conclusion is tagged **MEASURED**, **HYPOTHESIS**, or **RECOMMENDATION**.

Corpus: FreeRTOS/MinGW, 186 CUTs. Compiler-driven path. MinGW GCC 16.1.0. Per-test deadline 1000ms
for the sweep (engine default 3000ms, configurable). Native suite 3184/0 at freeze.

---

## Task 1 — Final execution statistics

**MEASURED — final E3 distribution (full 186), vs each prior stage:**

| Metric | Pre-E1 | Post-E1 | Post-E2 | **Post-E3** |
|---|---:|---:|---:|---:|
| EXEC_CLEAN | 26 | 32 | 32 | **32** |
| BUILD_FAIL | 12 | 0 | 0 | **0** |
| Whole-harness CRASH (all results lost) | 46 | 51 | 0 | **0** |
| Whole-harness TIMEOUT (hangs forever) | 102 | 103 | 109 | **0** |
| COMPLETED_CRASH (crashes isolated per test) | — | — | 45 | **47** |
| COMPLETED_TIMEOUT (hangs isolated per test) | — | — | — | **93** |
| COMPLETED_MIXED (crash + hang isolated) | — | — | — | **14** |
| **Harnesses that RUN TO COMPLETION** | **26** | **32** | **77** | **186** |

The bottom row is the platform story: **26/186 → 186/186** run to completion and yield per-test
results. No harness is lost to a build failure, a crash, or an indefinite hang.

**MEASURED — E3 run (full 186, 1s deadline):**
- Executed tests: **1139** (passed 269, isolated crashes 257, isolated timeouts 613).
- Total sweep wall (gen+compile+link+execute, all 186): **853 s** (~14.2 min).
- Total per-test execution time (loops only): **661.7 s**.
- Average harness execution time (all): **3557 ms** — skewed by hangs. **By category:**
  - EXEC_CLEAN **236 ms**, COMPLETED_CRASH **225 ms**, COMPLETED_TIMEOUT **6027 ms**, COMPLETED_MIXED **5926 ms**.
- Fastest harness: `tasks.c/xTaskGetSchedulerState` **146 ms**. Slowest: `tasks.c/xTaskGenericNotifyFromISR` **23 587 ms** (~23 hanging tests × 1 s).
- Average compile time **~180 ms**; average link **~135 ms**; average analysis+generation **~201 ms** (per harness, from the phase breakdown).
- **A valid (non-hanging) harness completes end-to-end in ~752 ms** (gen+compile+link+startup+exec+parse).

**HYPOTHESIS — average execution-time improvement:** pre-E3 the engine waited on a hang
**indefinitely** (`WaitForSingleObject(INFINITE)`); ~59% of the corpus (the 109 hang harnesses)
was unrunnable without an external kill, and a crash lost *all* of a harness's results. Post-E3
every harness completes; valid harnesses run in ~236 ms and hangs are bounded. The E3 full sweep
(853 s) is ~2× faster than the E2-era external-timeout sweep (~30 min) *and* strictly more complete.

---

## Task 2 — Time breakdown

**MEASURED — phase breakdown (12-harness mixed sample incl. 4 hang harnesses, 37 973 ms total):**

| Phase | Time | % | Owner |
|---|---:|---:|---|
| **Timeout waiting** | 29 420 ms | **77.5%** | Execution (deadline on invalid-input hangs) |
| Analysis + generation (`gentests`) | 2 416 ms | 6.4% | Frontend/Semantic/Analysis + Strategy/TestModel |
| GCC compile | 2 160 ms | 5.7% | gcc (`-c`) |
| Link | 1 622 ms | 4.3% | gcc (`-o` + `-lwinmm`) |
| Process creation / startup | 1 619 ms | 4.3% | Execution (`CreateProcess`) + C runtime |
| Test execution (real work) | 675 ms | 1.8% | the CUT |
| Result parsing | 61 ms | 0.2% | Execution (`sscanf`) |

**MEASURED — dominant bottleneck: timeout waiting (77.5%).** But this is *not* an execution-platform
inefficiency — it is time spent waiting out the 613 invalid-input hangs (`configASSERT` `for(;;)`
spins, see the Root-Cause Analysis). The platform's own overhead (everything except timeout-waiting)
is ~22.5%, and for a valid harness the whole pipeline is ~752 ms, dominated by the inherent gcc
compile+link (~315 ms). **HYPOTHESIS:** with valid inputs (Environment Model), timeout-waiting drops
to ~0 and average harness time falls from 3557 ms toward ~236 ms.

---

## Task 3 — Execution architecture (pipeline + ownership)

```
Source (.c/.h)
   │
   ▼  MEASURED owner: Frontend (CompilerDriver/Preprocessor/Parser) + Semantic + Analysis
Analysis            program model (functions, externals, globals, attribution)
   │
   ▼  owner: Strategy (test plans) + TestModel builder (inputs) + TestModel renderer (harness text)
Generation          one self-contained harness.c per CUT (embedded runtime + per-test main dispatch)
   │
   ▼  owner: Execution / GccBackend  (invokes gcc)
Compile             gcc -std=c11 -w -c  → harness_gcc.o
   │
   ▼  owner: Execution / GccBackend  (invokes gcc + winmm)
Link                gcc harness.o -o harness_gcc.exe -lwinmm      [E1]
   │
   ▼  owner: Execution / GccBackend + TestModel::run_process_timeout
Execute             for each test index: spawn harness.exe <i> in its OWN process,     [E2]
                    bounded by a per-test deadline; terminate only that child on hang    [E3]
   │
   ▼  owner: Execution / GccBackend (reads the child's redirected stdout)
Collect Results     per-test: pass/fail from CDI_TESTS summary; crash = no summary;
                    timeout = deadline exceeded
   │
   ▼  owner: Execution / GccBackend
Aggregate Results   sum total/passed; count isolated crashes + timeouts; emit one
                    aggregate CDI_TESTS + ExecutionResult{status, totals, detail}
```

**MEASURED — modules involved:** Frontend, Semantic, Analysis (analysis); Strategy, TestModel
(generation); Execution/GccBackend + TestModel/proc (compile, link, execute, collect, aggregate);
BackendManager (backend selection). The renderer's only execution role is the additive per-test
`main` dispatch (E2). Timeout + process launch live in `TestModel::run_process_timeout`.

---

## Task 4 — Remaining execution limitations

| # | Limitation | Measured? | Correctness | Performance | Usability | Class |
|---|---|---|---|---|---|---|
| 1 | Per-test timeout exists only in **GccBackend**; `host_backend` (MSVC) still uses `run_hidden_bat` (INFINITE) | MEASURED | — | a hang there blocks | — | **Should fix** (when MSVC runs corpora) |
| 2 | Fixed per-test **deadline**: a legitimately slow test (> deadline) would be falsely timed out | HYPOTHESIS (none observed; all real tests < 236 ms) | marginal | — | tune per project | **Can defer** (configurable) |
| 3 | **Sequential** execution (no parallelism) | MEASURED | — | linear in #tests | — | **Out of scope** (excluded by directive) |
| 4 | CLI path re-analyses each CUT **cold** (~201 ms/harness) | MEASURED | — | batch overhead | — | **Can defer** (engine parses once per project) |
| 5 | Crashed/timed-out tests recorded with **synthesized names** (`cdi_test_i`), not the real test name | MEASURED | — | — | weaker reports | **Should fix** (reporting phase) |
| 6 | `TerminateProcess` reaps threads, not child **processes** | HYPOTHESIS (sim uses threads; no CUT spawns a process) | — | orphan risk | — | **Can defer** |
| 7 | Correct crash/timeout split depends on **WER suppression** (`SetErrorMode`) | MEASURED (fixed: crash 4 ms vs >5 s) | resolved | resolved | — | **Resolved in v1** |
| 8 | `kMaxTests = 512` safety bound on the per-test loop | MEASURED (never triggered) | — | — | — | **Can defer** |

**MEASURED — no Must-fix limitation remains** for the host execution of valid or invalid tests: the
platform builds, launches, isolates, bounds, and aggregates deterministically for all 186.

---

## Task 5 — Readiness review

1. **Is the execution platform production-ready for valid tests?**
   **YES — MEASURED.** All 32 no-precondition (valid-input) harnesses execute cleanly; a valid
   harness runs end-to-end in ~752 ms (~236 ms execution loop), deterministic and per-test isolated.
   Crashes fail in ~4 ms; hangs are bounded and isolated. 186/186 run to completion.

2. **Would additional execution work materially improve the Environment Model?**
   **NO — MEASURED.** Platform overhead is ~22.5% of runtime and ~752 ms per valid harness; the
   remaining 77.5% is waiting out invalid-input hangs, which Environment Modeling (valid objects +
   kernel init), not execution, removes. Execution is not the bottleneck for valid tests.

3. **Should Oracle wait?**
   **YES — RECOMMENDATION,** grounded in MEASURED data: only 269 of 1139 executed tests pass, and
   they pass on precondition-violating inputs; asserting expected values on invalid inputs is
   meaningless. Oracle needs valid inputs first.

4. **Should Coverage wait?**
   **YES — RECOMMENDATION,** grounded in MEASURED data: 613 hangs + 257 crashes die at the first
   `configASSERT`/deref and never reach the function's real logic; coverage would measure ~nothing.

5. **Is Environment Modeling now the highest-value capability?**
   **YES — MEASURED.** 154/186 harnesses (83%) fail for one reason — missing fixture (no valid object
   construction, no kernel init) — and it is 100% of the non-trivial failure population. It is the
   sole blocker to meaningful tests, meaningful oracles, and meaningful coverage.

---

## Freeze declaration

**Execution Platform v1 is FROZEN** at E1+E2+E3:
- **E1** host link provides platform libraries (`-lwinmm`).
- **E2** process-per-test crash isolation (harness `main` per-test dispatch + per-test process).
- **E3** per-test timeout (`run_process_timeout` + configurable `per_test_timeout_ms`, WER-suppressed
  so crashes stay crashes).

Frozen surface: `Execution/GccBackend` host build/execute path, `TestModel::run_process_timeout`,
the harness per-test `main` dispatch, and the aggregate result contract. Changes to these require a
measured execution defect from a real corpus. The Should-fix items (MSVC-backend timeout, per-test
names) are separately-scheduled follow-ups, not v1 blockers.

---

## Recommendation for next phase

**RECOMMENDATION:** begin **Environment Modeling** next. The measured data is unambiguous — the
execution platform is production-ready for valid tests (~752 ms/harness, 186/186 complete,
deterministic), and 83% of the corpus fails solely because no fixture constructs valid objects or
initialises kernel state. Do **not** invest further in execution, Oracle, Coverage, or UI yet: each
would sit on top of invalid inputs. Environment Modeling is the single capability that converts the
154 precondition-violations into real tests and unlocks Oracle and Coverage in turn.

*Evidence: full-186 E3 sweep + a 12-harness phase-timing breakdown + per-category timing, all
measured this milestone. No source modified; no commits.*
