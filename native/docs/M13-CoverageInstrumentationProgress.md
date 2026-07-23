# M13 Source-Level Coverage Instrumentation — Progress Report

M13 adds compiler-independent **source-level** coverage: it rewrites the CUT source to insert
plain-C probes, runs the instrumented harness, and measures statement / branch / decision /
condition coverage per test and in aggregate. Module: `native/Coverage/`. Probes are plain C
(no compiler extensions) so the instrumented source compiles with ANY compiler, including
TASKING `ctc` (validated on host now; `ctc` survival is by construction + the M12 gate).

## Demonstrated (host)
| Check | Result |
|---|---|
| Instrumented CUT + coverage runtime compile & run | ✔ |
| Instrumentation does NOT change test outcomes | ✔ (total == passed) |
| Coverage measured on a boundary-tested CUT | **statement 100% (3/3), decision 100% (2/2), branch 100%** |
| Compound `&&`/`||` decisions get per-condition points | ✔ (2 for `x>0 && y>0`) |
| Coverage is monotonic (single test ⊆ aggregate) | ✔ |
| Per-test coverage attaches to each TestCase and persists | ✔ |

Both configs `/W4 /WX` clean; **2,913 tests pass**.

## How it works (source-to-source, AST-driven)
- **Statement** — a `cdi_cov_mark(id)` probe before each block-item statement (reliable insert;
  no brace surgery).
- **Decision** — each `if`/`while`/`for`/`do` condition is found by paren-matching from the
  keyword and wrapped `cdi_dec(idTrue, idFalse, (cond))`, which records the TRUE/FALSE outcome
  and returns the value. Branch coverage = decision-outcome coverage.
- **Condition** — a compound decision's atomic operands (split on top-level `&&`/`||`) are each
  wrapped `cdi_cond(idT, idF, (atom))`, recording each condition's TRUE/FALSE.
- **Case** — a probe at each `switch` case.
- **Runtime** — a bit array + `cdi_cov_mark/dec/cond/reset/report`, all plain C. The renderer
  (behind `TestProject::coverage_enabled`) resets coverage before each test and reports the
  fired ids after, so coverage is attributed PER TEST.
- **Measurement** — `parse_coverage` reads `CDI_COV <test> <id>` lines; `summarize(plan, fired)`
  computes statement/branch/decision/condition percentages.

## Attach to TestCase (as required)
Per-test fired ids are stored in `TestCase.coverage.covered_blocks` and serialise/deserialise
with the model — so coverage travels with the canonical test asset (feeding M14).

## Honest limits
- **Condition coverage, not full MC/DC.** M13 records each condition observed both TRUE and
  FALSE. Full **MC/DC independence** (each condition shown to independently affect the outcome)
  needs recording the whole condition vector + outcome per decision *evaluation* and an
  independence analysis — the documented next increment on top of this instrumentation.
- **Statement probes cover block-item statements.** A single-statement branch body
  (`if (c) return x;`, not a compound) is not statement-probed; its execution is captured by the
  decision/branch outcome instead. Bracing non-compound bodies is a follow-up.
- **`ctc` survival is by construction** (plain-C probes) and is confirmed by the parallel M12
  native-TASKING validation gate; M13 itself is validated on the host backend.

## Next
Coverage now attaches to each TestCase. **M14 (Coverage-Driven Generation)** uses it to close
gaps: measure coverage, find uncovered decisions/statements, and generate targeted tests —
coverage augmenting (not replacing) the requirement-based tests from M8/M9.
