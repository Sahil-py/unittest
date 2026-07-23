# M8 Test Strategy Engine — Progress Report

M8 teaches the engine HOW to design unit tests before generating them. Its output is a **Test
Plan** per function — what to test and WHY — not test code. Module: `native/Strategy/`.

## Corpus results (SAS_ECU, 8,042 defined functions)

| Metric | Result |
|---|---|
| Functions analyzed | 8,042 |
| **Test Plans generated** | **8,042 (100%)** |
| Test requirements | 28,737 |
| Branches identified | 5,668 |
| **Boundary opportunities** | 6,235 |
| Switch statements | 193 |
| Loops | 2,693 |
| Enum-case requirements | 1,829 |
| Null-handling requirements | 4,784 |
| Unsupported cases | 119 |
| **Oracle: automatically-verifiable** | 2,538 |
| **Oracle: stub-driven** | 2,452 |
| **Oracle: user-assertion-required** | 3,052 |
| **Oracle: unknown** | 0 |

## The Test Plan (what each plan describes)
For every CUT: input parameters (with roles + interesting values), global inputs/outputs,
external dependencies (stubs), branch/loop/switch/boolean-expression counts, error paths, an
oracle classification with a reason, and a list of classified test **requirements** — each with
a description (what it covers), a rationale (why it exists), the inputs it needs, the stubs it
needs, and the assertion it expects.

## Strategy extraction (implemented, unit-tested)
- **Boundaries** — `if (speed > 100)` → a Boundary requirement with inputs `{99, 100, 101}`
  (const-1, const, const+1). Works for `< <= > >= == !=` against integer/char/enum constants.
- **Switch** — `switch(mode)` → a Switch requirement listing each case label + `default`.
- **Null handling** — `ptr == 0` / `if (ptr)` where the operand is a pointer parameter → a
  NullHandling requirement `{NULL, valid}`.
- **Enum** — an enum parameter → one EnumCase per enumerator (`{RED, GREEN, BLUE}`).
- **Boolean** — a `_Bool` parameter → a BooleanValue requirement `{0, 1}`.
- **Loops** — each loop → cover {0, 1, N} iterations.
- **Scalars / pointers / structs / function pointers** — nominal+range / null+valid /
  zeroed+populated / stub-callback+null respectively.
- **Error paths** — a `return` of a negative literal or an error-named constant → an ErrorPath
  requirement.
- **Dependencies & global state** — each external call → a Dependency (stub) requirement; each
  global write → a GlobalState requirement.

## Requirement classification
Every requirement carries one of: Boundary, EquivalenceClass, NullHandling, Range, ErrorPath,
Branch, Loop, Switch, Dependency, GlobalState, FunctionPointer, EnumCase, BooleanValue.

## Oracle classification (with an explained WHY — the milestone's hard requirement)
The engine does **not** assume an expected result can always be produced. Each function is
classified and the reason is recorded:
- **Automatically verifiable** — no external deps and a deterministic observable output; a
  record-and-replay (golden) assertion can be generated.
- **Stub-driven** — output depends on external calls; deterministic once the stubs are
  configured, so assertions are parameterised by stub returns.
- **User assertion required** — reads/writes volatile (hardware/SFR) state, or has no
  observable output (void, no global writes); the expected value needs domain knowledge.
- **Unknown** — could not be analysed. (Zero on this corpus.)

## Scope held
No test-case values are enumerated into thousands of tests, no C is generated. The Test Plan is
the deliverable. The next milestone turns selected requirements into executable tests by
injecting inputs/config into the M7.5 runtime harness's `CDI_CONFIG_SECTION` /
`CDI_ASSERT_SECTION` hook points.

## Honest notes
- Boundary extraction handles constant thresholds; comparisons between two variables become a
  generic Branch requirement (both outcomes) rather than a numeric boundary.
- The 119 unsupported cases are parameters whose role could not be determined (unresolved
  types). They are recorded on the plan, never silently dropped.
- Oracle heuristics are conservative and explained; they classify *how* a test can be checked,
  not whether the function is correct.
