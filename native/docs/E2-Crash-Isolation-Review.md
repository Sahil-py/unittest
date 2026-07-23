# Phase 2 — E2 Execution Architecture Review: Host Crash Isolation

**Objective:** a crashing test must never terminate the entire execution process. Investigation
only — no code. E3 (timeouts) deliberately out of scope.

---

## STEP 1 — How a harness is executed today

Traced path: `BackendManager` → `GccBackend::run(source)` → writes `harness.c` → builds+runs a
`.bat` → `run_hidden_bat` → `CreateProcessA("cmd /c harness.bat")` → parse stdout.

- **Process lifetime — one OS process per HARNESS (per CUT).** `run_hidden_bat`
  (`TestModel/src/proc.cpp`) launches `harness_gcc.exe` once and
  `WaitForSingleObject(pi.hProcess, INFINITE)`. All of a CUT's tests live in that single process.

- **Test lifetime — a plain C function call inside `main()`.** The rendered `main()`
  (`TestModel/src/renderer.cpp:168`) runs tests sequentially, no boundary between them:
  ```c
  total++; { int f = test_1(); if (f == 0) passed++; printf("CDI_RESULT test_1 %s\n", ...); }
  total++; { int f = test_2(); ... }
  ...
  printf("CDI_TESTS total=%d passed=%d\n", total, passed);   // the ONLY summary line
  ```

- **Crash propagation — a fault kills the whole process.** The only per-test guard is
  `#if defined(_MSC_VER)` `__try { CUT(...) } __except(1) { cdi_assert(0, "...CRASHED"); }`
  (`renderer.cpp:83-91`). `_MSC_VER` is **undefined under MinGW/GCC** (the corpus compiler), so on
  this path there is **no guard at all**. A SIGSEGV in `test_i` terminates the process; `main()`
  never reaches `test_{i+1}` and never prints `CDI_TESTS`. One crashing test loses **all N tests**
  of that CUT.

- **Result collection — all-or-nothing on the final summary line.** `parse_test_summary`
  (`host_backend.cpp:26`) scans stdout for the single `CDI_TESTS total=.. passed=..` line. If the
  process dies first, that line is absent and **every** result is lost — including the per-test
  `CDI_RESULT` lines that printed *before* the crash (they are not parsed). Status becomes
  `Crash` ("harness exited abnormally without a summary").

- **Timeout ownership — none in the engine.** `WaitForSingleObject(..., INFINITE)`. The engine has
  no timeout; the 10s ceiling in the bring-up measurement is purely external to the engine. (Noted
  for E3; not addressed here.)

**Root architecture:** tests share one process; nothing between a hardware fault and the process
boundary. Crash isolation does not exist on the GCC/MinGW path.

---

## STEP 2 — First module that owns crash isolation

A hardware fault (SIGSEGV) cannot be *reliably* contained inside the faulting process — after the
fault the process state is undefined. Therefore the only layer that can guarantee "a crash does not
take down the remaining tests" is the layer that **owns the process boundary**.

Tracing outward, the first module on the execution path that controls process creation — and thus
could keep a crash from ending the run — is the **Execution layer** (`GccBackend`, via
`run_hidden_bat`). The harness's `main()` (rendered by `TestModel/renderer.cpp`) owns the *test
sequence* but runs entirely inside one process, so it cannot survive a hard fault on its own.

Conclusion: **crash isolation is owned by the Execution layer** (it owns processes), and it
requires the **harness runner** (`TestModel/renderer.cpp` `main()`) to expose a per-test entry so
the Execution layer can place the process boundary between tests. This is a distinct concern from
the frozen **Generation** module (`native/Generation`, which prints stubs/declarators) and from the
frozen frontend — it is the same TestModel renderer that was additively changed in M10.

---

## STEP 3 — Approaches evaluated (correctness · cross-platform · future architecture)

| Approach | Correctness | Cross-platform | Future architecture | Verdict |
|---|---|---|---|---|
| **SEH `__try/__except`** | Catches faults, but MSVC semantics only | **No** — MinGW/GCC (the corpus compiler) doesn't support it; already dead on this path | Dead end off-MSVC | Reject |
| **Signal handler (SIGSEGV) + `setjmp/longjmp`** | Catches common faults, but `longjmp` out of a SIGSEGV handler is fragile/UB: **cannot** recover from stack overflow/heap corruption, and the CUT's half-mutated globals/heap **leak into later tests** (cross-test contamination) | Portable-ish (C `signal`/`setjmp`) | In-process shortcut; does **not** generalize to timeouts or target/remote backends | Reject (not robust) |
| **`fork()` per test** | Fully robust (fresh address space) | **No** — `fork()` absent on Windows/MinGW | The *pattern* is right, the primitive isn't portable | Reject as-is |
| **Process-per-test / child runner** (harness runs ONE test by index; Execution invokes it once per test and collects each result) | **Fully robust** — isolates every fault class (segv, stack overflow, abort, heap corruption); each test gets a clean process/global state | **Yes** — pure process spawning, which every backend already does (`CreateProcess` now; `posix_spawn`/target-flash later) | **Best** — the same boundary yields per-test **timeout** (E3), per-test resource limits, parallelism, and matches how target/simulator backends inherently run one test per invocation | **Recommend** |
| **Watchdog** | Kills a hung process | Portable | Solves *timeouts*, not crashes | Out of scope (E3) — subsumed by process-per-test |

---

## STEP 4 — Recommendation

**1. Root cause.** All of a CUT's tests execute in a single process with no boundary between them,
and the only crash guard is MSVC-SEH which is compiled out under the corpus's MinGW/GCC. A hardware
fault in one test therefore terminates the process and discards every result for that CUT.

**2. Owning module.** **Execution layer** (`Execution` — `GccBackend`/`BackendManager`), which owns
process creation. Enabled by a minimal, additive per-test entry in the **harness runner**
(`TestModel/src/renderer.cpp` `main()`). Neither the frozen Generation module, nor the frontend, nor
coverage is involved.

**3. Smallest correct implementation** (for when implementation is authorized — not now):
- *Harness runner (TestModel renderer), additive:* `main()` accepts an optional test selector
  (e.g. `argv[1]` = test index, or `CDI_ONLY=<n>`). With a selector it runs exactly that one test
  and exits with its status; with no selector it behaves exactly as today (full backward
  compatibility, existing MSVC/host tests unaffected).
- *Execution layer:* run the harness once per test (`harness.exe <i>`), each in its own process;
  collect each per-test result (exit status + its `CDI_RESULT`/`CDI_TESTS` line). A crash kills only
  that one invocation and is recorded as a per-test crash; the remaining tests still run.
- Test count per harness is already known to the backend from the model, so enumeration needs no new
  discovery mechanism.

**4. Why this layer owns it.** A crash cannot be reliably contained within the process it occurs in;
only a separate process boundary guarantees isolation, and process creation is owned solely by the
Execution layer. The harness runner must merely *expose* per-test granularity; the Execution layer
*enforces* the boundary. This also keeps the harness itself simple (no fragile in-process fault
recovery) and puts isolation where it can later also enforce per-test timeouts (E3) and run on
target/simulator backends.

**5. Expected execution distribution after E2.**
The E2 goal is "no harness is killed wholesale by a crash." After the fix, the **51 whole-harness
CRASHes → 0**: each of those harnesses runs to completion and reports per-test results, with the
faulting test(s) recorded as a per-test crash rather than a process-fatal event.
- `CRASH` (whole-harness) 51 → **0** (converted to completed runs with per-test crash records).
- `EXEC_CLEAN` stays ~**32** in the strict "all tests passed" sense — a harness containing a
  genuinely crashing test is not *clean*, but it now *completes* instead of dying. (A modest rise is
  possible where a crash was masking otherwise-passing tests.)
- `TIMEOUT` **103 — unchanged** (E3, not addressed here; the process-per-test structure is the
  enabler for it).
- `BUILD_FAIL` **0 — unchanged**.

The precise, honest success metric for E2 is a **shift from whole-harness crash accounting to
per-test crash accounting**: 0 harnesses lost to a crash; every harness completes and reports each
test's outcome.

---

## One scope decision to confirm before implementing

The recommended fix requires an **additive change to the harness runner** (`TestModel/renderer.cpp`
`main()` — a per-test entry point). This is the same TestModel renderer additively modified in M10,
and is **distinct from the frozen `native/Generation` module** and the frozen frontend. Since the E2
directive says "do not modify generation," this should be confirmed as in-scope (TestModel renderer,
not the Generation module) before implementation begins.

**No implementation performed. Investigation only — stopping here.**
