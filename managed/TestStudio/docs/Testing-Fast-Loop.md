# Testing — the fast loop and the full gate

Measured 2026-07-21, not estimated. Per-test costs came from a `trx` run; suite costs from
`Measure-Command`.

## Where the time went

| | Before | After |
|---|---|---|
| Managed suite (no build) | **509 s** | **~20 s** (11 s before the engine collection; see below) |
| Managed build + test | ~520 s | **~30 s** |
| Native suite (full) | 120 s | 120 s (use a filter) |
| Native no-op build | 5 s | 5 s |

Four managed tests cost 509 of the 520 seconds. The other 244 cost about eleven **combined**:

| Test | Cost |
|---|---|
| `IncludeCausalityTests.Does_resolving_includes_remove_the_parser_diagnostics` | 195 s |
| `IncludeCausalityTests.The_same_holds_on_a_GCC_corpus_that_shares_nothing_with_SAS` | 145 s |
| `RealProjectObservationTests.Observe_analysis_of_a_real_ECU_project` | 135 s |
| `IncludeCausalityTests.On_GCC_the_cause_is_port_selection_not_includes` | 82 s |

All four analyse a **real corpus**. They re-derive the same answer on every iteration, and that
answer only changes when the engine's analysis changes — so paying eight minutes per feature edit
buys nothing until the analysis is what you edited.

## The fix, and its one real risk

They are marked `[CorpusFact]`, which runs them only when `CDI_CORPUS=1`.

This mirrors a decision the native suite already made — its SAS_ECU sweeps are opt-in behind
`--sas`. Same reasoning, same default, now on both sides of the seam.

**The risk is not speed, it is silence.** A corpus test that simply disappeared from the default run
would be indistinguishable from one that passed, and "produces less than it should, quietly" is this
project's characteristic failure. So `[CorpusFact]` **skips with a reason** rather than filtering the
test out: the summary reads `Passed: 244, Skipped: 4, Total: 248`. A fast-loop run is visibly a
partial run.

> **UNVERIFIED (2026-07-21):** the default-skip is measured. The `CDI_CORPUS=1` path is *not* — it
> has never been executed since the attribute was added. Until it is, "gated" and "deleted" are
> indistinguishable from the fast loop. **Confirm this at the next milestone gate before trusting
> the corpus result.**

## Commands

Fast loop — during feature work:

```
dotnet test                                   # managed, ~30 s
build\Debug\NativeTests.exe m10               # native, one suite, ~5 s
```

Native tags are **lowercase** (`m10`, `m13`, `p3`) and matched case-sensitively. `M10` silently
matches nothing and reports success — a trap worth knowing about.

Full gate — before calling any milestone done, and before merging:

```
set CDI_CORPUS=1 && dotnet test              # managed incl. corpus, ~9 min
build\Debug\NativeTests.exe                   # native, all suites, ~2 min
build\Debug\NativeTests.exe --sas             # native corpus sweeps
```

## Native suite: the expensive suites

The native suite is 120 s because several suites shell out to a real compiler:

`m3` 16 s · `p3` 15 s · `m11` 12 s · `m15` 11 s · `m18` 7 s · `m14` 7 s · `m13` 6 s · `m16` 6 s ·
`m7` 6 s

Pure-analysis suites are effectively free (`m4` 0.1 s, `m8` <0.1 s). Filter to the suite you are
editing; run the whole thing before you hand anything over.

## The intermittent failure — mechanism found (2026-07-21)

**Ten test classes each construct their own `EngineGateway`, and xunit runs test classes in
parallel by default.** There was no `CollectionDefinition` and no parallelisation setting anywhere
in the suite.

The gateway serialises access to the engine per INSTANCE. The native engine is process-global and
single-threaded — its own source says so. Nothing serialised ten gateways driving one engine.

Observed directly: `TestExplorerPaneTests.Generating_populates_the_tree_grouped_by_function` failed
in a full run and passed in isolation, five times consecutively.

### The earlier investigation reached the wrong conclusion

A previous pass tested "is it parallelism?" by measuring **run duration spread** with parallelism on
and off, found variance in both, and ruled parallelism out. That was the wrong measurement. Duration
variance and a data race are different phenomena, and a race can occur in runs of identical length.
The mechanism was visible in the source the whole time.

### The fix, and what it costs

`[Collection(EngineCollection.Name)]` with `DisableParallelization = true`, applied to the ten
engine-touching classes only. The other ~250 tests still run in parallel.

**Cost: the suite goes from ~8 s to ~20 s.** That is the price of serialising the engine classes,
and it is worth paying — for a certification tool, a suite that fails intermittently devalues every
green result it ever produces.

> **NOT PROVEN BY ABSENCE.** Six green runs followed this change. Five green runs also preceded it.
> The failure was always intermittent, so no number of passing runs demonstrates the race is gone.
> What justifies the change is the mechanism, not the runs.
