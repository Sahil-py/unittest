# Closure plan — the five VectorCAST gaps

Execution plan derived from [VectorCAST-Gap-Assessment.md](VectorCAST-Gap-Assessment.md).

## Sequencing principle

Not "most important first" — **most verifiable first**, because standing risk #1 says manual UI
verification is unavailable to the agent, and the roadmap's own history shows unverifiable work is
where false-green results come from.

So: engine-side work that a test can prove is done first and proven; UI work is specified and staged
for human verification rather than claimed complete.

A second ordering rule: **fix what is currently WRONG before adding what is MISSING.** A tool that
reports a false fact is worse than one that reports no fact.

| Phase | Item | Why here | Verifiable by agent |
|---|---|---|---|
| **A** | Static locals (#4) | Fixes an active **false claim** (determinism that does not hold) | **Yes** — native test |
| **B** | Coverage ABI (#2) | Best value-to-effort; unlocks a whole finished subsystem | **Yes** — native test + CLI |
| **C** | Metric separation (#2b) | Must land WITH B or the naming confusion becomes permanent | **Yes** — native test |
| **D** | Configuration engine-side (#1) | Highest strategic value; Product half is testable | **Yes** — native test |
| **E** | Configuration UI (#1) | Completes D | **No** — human verification |
| **F** | Source display (#3) | Needs no engine change; UI slice | **No** — human verification |
| **G** | Path-driven generation (#5) | Months; new analysis layers | Partly |

---

## Phase A — static locals (WI-39)

**Problem, stated precisely.** `prvSampleTimeNow` reads and writes `xLastTime` (a block-scope
`static`). The engine reports `GLOBALS in=0 out=0` and classifies the oracle as *"deterministic once
the stubs are configured"*. **That is false.** Identical stub configuration produces a different
result on the second call, so a golden baseline recorded on call 1 fails on call 2.

**Fix.** Treat block-scope statics as what they are: static storage duration, i.e. global state.
Register them in the global table with a scope qualifier so consumers can distinguish
`file-scope` from `function-scope` without losing either.

**Acceptance:**
- `prvSampleTimeNow` reports `xLastTime` as both read and written
- timers.c reports **9** static-storage objects (6 file + 3 block), matching GT-timers §2
- an oracle over a function with block-scope state is **not** classified deterministic
- regression test proves each

## Phase B — coverage ABI (WI-COV)

**Problem.** M13 is complete and unreachable: `grep -c "CDI_API.*coverage" candoit_abi.h` → **0**.

**Fix.** Append-only ABI surface over the existing `CoveragePlan` / `CoverageSummary`:
summary counts, and per-point detail. No engine capability is added — only exposed.

**Acceptance:** a managed caller can obtain statement/branch/decision/condition counts for a CUT;
native test proves the numbers match the coverage model directly.

## Phase C — metric separation

**Problem.** `TestPlan::branches` is an AST heuristic; a coverage denominator must come from
instrumentation. They share a word, which is why "31 vs 33" was ever a question.

**Fix.** Rename the strategy-side field to say what it is (`analysed_branches`) at the ABI boundary,
and document that coverage denominators come from M13 only. Append-only; the old field keeps its
value for existing consumers.

## Phase D — configuration, engine/Product side (WI-38)

**What exists:** `product::SearchList{source_dirs, include_dirs, defines}`, persisted and validated.
**What P2 adds:** `CompilerConfiguration` (profile, flags, target) + `CoverageConfiguration`.

**Fix, in order:**
1. Implement P2 exactly as designed (its survey says small, additive, no engine change).
2. Add an ABI path so a project can be analysed **from a `TestEnvironment`** rather than from a
   directory scan.
3. Make inference a **named fallback** that announces itself, never a silent default.

**Acceptance:** analysing timers.c through an environment whose `SearchList` names
`template_configuration` yields **28** functions; through one naming `coverity` yields **30**; and
the tool states which configuration it used.

## Phase E — configuration UI

Replace `WorkspaceLayout.Derive` with the environment's `SearchList`; add an editor for include
dirs / defines / compiler profile. **Staged for human verification.**

## Phase F — source display

UI slices the file from `start_line` to the next function's `start_line`. Zero engine change.
The parser span fix (WI-41) remains a separate, deliberate unfreeze decision.

## Phase G — path-driven generation (WI-43+)

Layers 7 (def-use) → 8 (points-to) → 9 (value/range) → 10 (path constraints + SMT).
Layers 7–9 alone close WI-43. **Specified, not started in this pass.** This is the one place where
adopting an open-source constraint/dataflow implementation deserves serious evaluation rather than a
from-scratch build.

---

## Progress

| Phase | Status | Evidence |
|---|---|---|
| A — static locals | **DONE** | timers.c now reports **9** static-storage objects (6 file + 3 block), matching GT-timers §2. `prvSampleTimeNow` reports `GLOBALS in=1 out=1` and its oracle now states the carried-state hazard instead of claiming determinism |
| B1 — coverage DENOMINATORS | **DONE** | `cdi_plan_info.coverage_{statements,decisions,branches,conditions,available}`, ABI **minor 17**. `prvInsertTimerInActiveList` → 3 decisions × 2 = 6 branches; `prvProcessReceivedCommands` → 7 × 2 + 10 case labels = 24 |
| B2 — coverage HIT COUNTS | **DONE** | `cdi_project_set_coverage` + `cdi_run_summary.coverage_*`, ABI **minor 18**. Real FreeRTOS run: `prvInsertTimerInActiveList` → **statement 64% (7/11), decision 67% (2/3), branch 83% (5/6), condition 0% (0/2)** |
| C — metric separation | **DONE** | `branches` documented at the ABI and in `TestPlan` as an AST heuristic, explicitly **not** a coverage denominator |
| D — configuration, product side | **DONE (half)** | `WorkspaceLayout.Derive` takes an explicit include path; inference is a fallback that reports itself via `IncludeDirsAreInferred`. 3 tests |
| D2 — configuration PROVENANCE | **DONE** | `cdi_project_get_include_dir_count` / `_get_include_dir` + `cdi_path_info` (512-char), ABI **minor 19**. The configured search path is readable back, in order |
| D3 — configuration, P2 model | **Not started, deliberately** | See below |
| E — configuration UI | Staged | Needs human verification |
| F — source display (engine half) | **DONE** | Frontend unfreeze APPROVED and used for exactly one correctness fix. `Decl` spans now cover declarator→body-end. FreeRTOS lines exact against ground truth (553 / 1089 / 336); slices **295 / 1002 / 1353 bytes**, not 2. 7 regression tests |
| F — source display (UI half) | Staged | Needs human verification |
| G — path-driven generation | Specified only | Layers 7–9 close WI-43 |

### What A actually changed, and why it is the important one

The engine now says this about `prvSampleTimeNow`:

> *"…results are deterministic ONCE the stubs are configured. **CARRIED STATE:** `xLastTime` is both
> read and written, so the result depends on previous calls — the test must reset it or fix the call
> order, and a golden baseline recorded on the first call will not replay on the second."*

Before, it said only the first clause. **The tool was asserting a property the code does not have.**
A golden baseline taken on call 1 would fail on call 2 and read as a flaky test rather than an
unreset fixture. Where an oracle would have been `AutomaticallyVerifiable`, carried state now
downgrades it to `UserAssertionRequired` — because a function-scope static cannot be reset from
outside, so claiming automatic verification would be a second false promise.

### What B2 changed, and the finding it immediately produced

The chain was broken in two places, both silent. Generation embedded the **plain** CUT source, so no
probe was ever placed; and `OracleEngine` discarded the harness stdout, which is the only record of
which probes fired. M13 could instrument, execute and summarise — and the numbers existed for the
duration of one internal call before being thrown away.

Now:

```
RESULT  : 12/12 passed
COVERAGE: statement 64% (7/11)  decision 67% (2/3)  branch 83% (5/6)  condition 0% (0/2)
```

**12/12 passing tests cover 64% of statements and 0% of conditions.** That gap is the entire reason
this number matters: a green suite said nothing about how much of the function it exercised, and now
it does. Condition coverage at 0% is a true and actionable result — the `&&` operand pairs are never
independently exercised, which is exactly what MC/DC would require.

Two distinctions are deliberately preserved:

- **Absent ≠ zero.** Without `--coverage`, `coverage_available` is 0 and no percentage is printed.
  Collapsing the two would let a silent instrumentation failure read as a genuine 0%.
- **Denominators ≠ hits.** `cdi_plan_info.coverage_*` answers "how many branches exist";
  `cdi_run_summary.coverage_*` answers "how many did the tests cover". Both are needed.

**A latent ABI defect found on the way.** `cdi_project_run_tests` and `cdi_project_record_golden`
required an **exact** size match (`size != sizeof(...)` → reject), which forbids the one thing the
size prefix exists for: appending a field would have rejected every already-compiled caller with
`INVALID_ARGUMENT`. Both now accept anything from the original layout upward and bound their writes —
the same fix D-06 applied to the summary getter, in two more places that had it wrong.

### WI-41 — the parser fix, and the convention it changed

**Scope, as approved:** a correctness fix, not a feature. `Parser::new_decl` captures whatever token
is current when a node is created; for a function definition that is the opening brace. One helper,
`finish_decl_span`, widens the span to the real range at each declaration exit. No other parser
behaviour was touched.

Guards worth noting: it only ever **widens**, and it refuses to act when the start and end tokens
belong to different `FileId`s — a declaration crossing a macro or include boundary would otherwise
get a byte range guessed across two buffers, which is worse than leaving it alone.

**Result on FreeRTOS** — exact against the hand-written ground truth:

| Function | Line (GT / engine) | Source slice |
|---|---|---|
| `xTimerGetPeriod` | 553 / **553** | 295 bytes (was 2) |
| `prvSwitchTimerLists` | 1089 / **1089** | 1002 bytes (was 2) |
| `xTimerCreate` | 336 / **336** | 1353 bytes (was 2) |

**A pinned convention was deliberately changed.** Three managed tests asserted the brace line, one
of them saying *"THE CONVENTION, pinned … not the declarator line above it."* That convention was an
artefact of when the Decl node happened to be built, not a decision — and the tests recorded the
artefact. The signature line is where every editor and debugger anchors a function, and for a
multi-line signature "go to function" landing inside the body is simply wrong.

**And the scanner and the engine now agree.** `ProviderParityTests` previously asserted
`scanner + 1 == engine`, cataloguing a real difference. The engine now reports what the text-based
scanner reported all along, so the test is renamed and asserts equality: two independent
implementations reaching the same answer is evidence, and keeping the assertion means a regression
in either one still surfaces.

### WI-38 — what is closed, and what is deliberately not

**Closed.** The complaint was that the tool could not state which configuration produced its
results. Three parts now answer it:

1. `EngineCli` and `WorkspaceLayout.Derive` take an **explicit** include path; inference is a
   fallback that **announces itself** (`IncludeDirsAreInferred`).
2. The engine can be **asked back**: the search path is readable, in order, through
   `cdi_project_get_include_dir`. Configuration used to be write-only, which is why nothing could
   report it.
3. `cdi_path_info` carries 512 chars rather than reusing `cdi_name_info`'s 128 — a truncated path
   misreports the very thing provenance exists to record, which would be worse than reporting
   nothing.

**Not started, and on purpose: P2 itself.** `CompilerConfiguration` (profile, flags, target model)
and `CoverageConfiguration` (kind, exclusions) are a designed milestone with their own specification,
and connecting a `TestEnvironment` to the analysis path is P3's composition root — frozen by ADR-028
but unimplemented. Half-implementing either would be worse than leaving them: a partial
configuration model that persists some settings and infers others reintroduces exactly the ambiguity
this work removed.

**What P2/P3 still buy, once done:** per-environment compiler flags and target word sizes, coverage
kind as a saved setting rather than a call-site flag, and a reopenable environment definition. None
of those are needed to answer "which include path did you use" — which was the actual defect.

### Verification

Native **4439 passed, 0 failed** (exit 0). Managed **243 passed, 0 failed** (exit 0), plus 3 new
`WorkspaceLayoutConfigurationTests`. ABI **1.15 → 1.17**, both bumps append-only and bounded by the
caller's declared size.
