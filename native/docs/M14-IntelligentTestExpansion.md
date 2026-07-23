# M14 Intelligent Test Expansion — Progress Report

M14 adds an iterative, coverage-driven expansion engine that generates ONLY additional tests
that measurably increase verification value, justifies each one, and never regenerates an
equivalent test. It orchestrates the frozen modules (Strategy, TestModel, Coverage, an execution
backend); it introduces no new architectural layer. Module: `native/Expansion/`.

## Inputs consumed
TestCase model (M10) · Coverage evidence (M13) · Test Strategy (M8) · CFG / Program Analysis
(M6) · Oracle classification (M8/M11). The engine builds the initial requirement-based tests,
instruments the CUT, and then closes coverage gaps.

## The loop
```
Generate (requirement-based initial set)
  -> Instrument (M13) + Execute (backend) + Measure coverage
     -> For each uncovered DECISION outcome, determine WHY:
          * parameter-vs-constant condition  -> derive the flipping value, add a justified test
          * non-parameter / complex condition -> record "requires symbolic reasoning"
     -> Dedup: never add a test whose (parameter=value) already exists
     -> Repeat
        until  coverage target reached
           or  no new useful tests can be produced
```

## Validation (host backend)
| Scenario | Result |
|---|---|
| **Improvement** — weak initial suite on `classify(speed)` | initial decision **0%** -> final **100%**, **+4 tests**, 2 iterations |
| Stop reason | "coverage target reached" |
| **Termination** — suite already at target | **0 tests added**, "coverage target reached" |
| **No duplicates** — unique (param=value) across all tests | ✔ |
| **Symbolic** — decision on a local (`y > 1000000`, y not a parameter) | recorded "requires symbolic reasoning"; not force-generated |

Both configs `/W4 /WX` clean; **2,936 tests pass**.

## Every added test justifies itself (the M14 recording requirement)
Each generated `TestCase` records, and each `AddedTest` in the report carries:
- **which requirement/goal it satisfies** — "branch/decision coverage";
- **which coverage gap it closes** — e.g. "decision 'speed > 100' true at line 2";
- **why existing tests were insufficient** — "no existing test made 'speed > 100' evaluate true".
The justification is stored on `TestCase.justification` and persists with the model.

## Determining WHY an element is uncovered
For each uncovered decision outcome the engine parses the decision's condition text (carried on
the coverage `DecisionPoint`):
- **parameter `op` constant** (`speed > 100`) -> derivable: it computes the value that flips the
  outcome (`> k` true -> `k+1`, false -> `k`; `>=`, `<`, `<=`, `==`, `!=` handled; operands in
  either order) and emits one targeted test.
- **not parameter-vs-constant** (local, computed, or multi-variable) -> not derivable ->
  recorded as an `UncoveredItem` with reason "requires symbolic reasoning".

## Stop reasons (recorded)
- `coverage target reached`
- `no further parameter-driven opportunities`
- `remaining gaps require symbolic reasoning or are unreachable`
- `iteration limit reached`
- `harness did not run (backend/compile failure)`

## Coverage is a driver, not the only driver
Expansion works ON TOP of the requirement-based strategy (boundaries, enums, NULL, switch) — it
does not replace it. It only fills decision-outcome gaps the requirement set left open, and each
fill is measured (re-run) before the next iteration. Requirement-linked and boundary tests are
never dropped.

## Honest limits
- Expansion currently drives **decision outcomes** whose condition is parameter-vs-constant.
  Gaps behind computed locals, aliased pointers, or multi-variable predicates are correctly
  classified as needing symbolic reasoning rather than being force-generated — that is the M14
  contract ("generate only when it increases measurable value").
- Full **MC/DC-directed** expansion and **switch-selector** driving are natural next increments
  on the same loop (the condition/case points already exist from M13).
- Validated on the host backend; the same loop drives any `IExecutionBackend` (native TASKING /
  target) unchanged.
