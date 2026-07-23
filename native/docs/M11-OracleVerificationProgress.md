# M11 Oracle & Verification Engine — Progress Report

M11 gives tests EXPECTED results and checks ACTUAL against them: golden (record/replay), user,
and specification oracles; a verification engine; stub and global-state expectations; regression
comparison; and per-test execution history. It EXTENDS `native/TestModel/` (no new module); it is
backend-independent via the M10b `IExecutionBackend`.

## Regression Oracle ≠ Correctness Oracle (stated, and enforced in code)
- A **golden** oracle records whatever the CURRENT code produced. It catches **changes
  (regressions)**, NOT specification violations — it assumes the code was correct when recorded.
- A **user / specification** oracle uses human-provided expected values — a **correctness**
  oracle.
The engine tracks which via `OracleSpec::Kind` (`Golden` vs `User` / `Specification`) and never
conflates them.

## Demonstrated end-to-end (host backend)
| Scenario | Result |
|---|---|
| Record golden, then verify (replay) | **13 / 13 pass, 0 regressions** |
| Change CUT `return 0` → `return 7` after recording, re-verify | **10 failed, 10 regressions** |
| User oracle with a wrong expected value | fails (correctness catch) |
| Execution history survives serialize/deserialize | ✔ |

Both configs `/W4 /WX` clean; **2,866 tests pass**.

## What was built
- **Oracle capture** — the rendered harness now prints machine-readable actuals per test
  (`CDI_TEST … ret=`, `CDI_REC … stub <name>=<count>`, `CDI_REC … global <name>=<val>`).
- **`OracleEngine::record_golden`** — runs the project, parses the actuals, and populates each
  `TestCase`'s `OracleSpec` (expected return, expected stub call counts, expected global
  post-state), marking `kind = Golden`.
- **`OracleEngine::set_user_return`** — a user/specification correctness oracle.
- **`OracleEngine::verify`** — re-renders with expected values asserted, runs, compares, appends
  an `ExecutionRecord` to each `TestCase.history` (backend, run id, result, actual return), sets
  `last_result`, and flags **regressions** (a failing test that had a baseline).
- **Stub expectations** — expected call counts recorded and asserted.
- **Global-state verification** — the CUT's written globals recorded and asserted.
- **History persistence** — `ExecutionRecord`s serialise/deserialise with the TestCase model.

## Design notes / honest limits
- Golden is a **regression** oracle by construction; it can only tell you behaviour CHANGED, not
  that it is CORRECT. Correctness requires a user/spec oracle (or an external reference). This is
  the central honesty point of the milestone and is surfaced in the model (`OracleSpec::Kind`).
- Expected values are captured for **scalar** returns, stub **call counts**, and **scalar**
  global post-state — the observable, comparable surface. Aggregate returns and deep object
  state are out of scope here (input-modelling / richer capture is a tracked extension).
- Verification uses the host backend today; the same engine drives any `IExecutionBackend`
  (native TASKING / target) unchanged once available.

## Next
The canonical model now carries oracles and history. **M12 (Native TASKING Validation)** runs in
parallel as a de-risking gate; the dependency-critical next step is **M13 (source-level coverage
instrumentation)** so coverage data attaches to each TestCase, feeding M14 coverage-driven
generation.
