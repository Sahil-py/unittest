# ADR-027 — Linkage Policy Framework (RDL2)

**Status:** Framework implemented. **Default behaviour unchanged — proven byte-identical.**
`DependencyClosurePolicy` is **analysis-only** and is consulted by nothing. No commits.
Tags: **MEASURED**, **HYPOTHESIS**, **RECOMMENDATION**.

**Context.** ADR-026 measured that stubbing a fixture's cross-TU constructor dependencies leaves the
object partially initialised (the `vEventGroupDelete` infinite loop). RDL1 built the closure that
would fix it and measured it at **~70% of this corpus** — so "link the closure" is a product
trade-off, not an obvious win. This ADR makes the choice an explicit policy so it can be measured
before anything changes.

---

## 1. Architecture

```
Analysis facts (EngineCli deps)            <- Engine exports facts only; no policy, no closure
        |
        v
DependencyFacts ──> DependencyClosureBuilder (RDL1)
        |                    |
        v                    v
   ILinkagePolicy ──> LinkagePlan { real_tus, stubbed_tus, decisions[reason] }
        |                    |
        |                    v
        |            measure_stub_impact()   <- reporting: counts functions, decides nothing
        v
   (no consumer)            <- Generation does NOT consult a policy. That is the whole point of RDL2.
```

`ILinkagePolicy` lives in [testmodel/linkage_policy.h](../TestModel/include/testmodel/linkage_policy.h),
outside the Engine, standard library only, no FreeRTOS knowledge.

## 2. Policy abstraction

A policy decides **exactly one thing: which TUs are real and which are stubbed.** It does not
generate code, choose fixtures, pick oracles, or know a module name. Stub *function* counts are
derived from a plan by the reporting layer, never decided by the policy.

| Member | Purpose |
|---|---|
| `name()` | identifies the policy in reports |
| `affects_build()` | **`false` ⇒ analysis-only.** `CurrentPolicy` = `true` (it describes the real build); `DependencyClosurePolicy` = `false` |
| `plan(entry_tu)` | `LinkagePlan` — real TUs (entry first), stubbed TUs (sorted), and a `reason` for **every** TU |

Every reason is derived from a fact, e.g. `"in the CUT's dependency closure, via event_groups.i ->
vListInitialise -> list.i"`. A plan is reviewable back to the edge that caused it.

**Task 4 — dry-run.** `DependencyClosurePolicy` is analysis-only by construction: no build path
consumes `ILinkagePolicy` at all, and `affects_build()` returns `false` so a future integration has to
decide explicitly rather than by accident.

## 3. Regression — current behaviour is unchanged (MEASURED)

| Check | Result |
|---|---|
| Harnesses regenerated for all 186 CUTs, **default** path, sha256 vs pre-RDL2 baseline | **186/186 byte-identical** |
| Same, **`CDI_FIXTURES=1`** (FB1) path | **186/186 byte-identical** |
| Execution sweep (186 CUTs) vs the FB1 baseline `fb1_final.tsv` | **186/186 rows identical** — same label and same `tot/pass/crash/timeout` for every CUT; only wall-clock `ms=` differs |
| Corpus outcome totals | EXEC_CLEAN 48, COMPLETED_TIMEOUT 88, COMPLETED_CRASH 39, COMPLETED_MIXED 11 — **unchanged from FB1** |
| `NativeTests.exe rdl2` | 83 passed, 0 failed |

The baseline was captured **before** any RDL2 code was written, so byte-identity is a measurement,
not an assertion. RDL2 only adds files; no existing generation code path was touched.

## 4. Dry-run comparison (Task 5, MEASURED — real corpus facts)

Differences only. `real`/`stub` are TUs; `fn_stub`/`fn_real` are functions.

| Entry TU | Policy | real | stub | fn_stub | fn_real | becomes-real TUs |
|---|---|---:|---:|---:|---:|---|
| event_groups.i | Current | 1 | 7 | 12 | 0 | — |
| | **Closure** | **7** | **1** | 31 | 45 | heap_4, tasks, list, port, timers, queue |
| queue.i | Current | 1 | 7 | 22 | 0 | — |
| | **Closure** | **6** | **2** | 31 | 42 | heap_4, tasks, list, port, timers |
| tasks.i | Current | 1 | 7 | 19 | 0 | — |
| | **Closure** | **6** | **2** | 31 | 42 | heap_4, port, list, timers, queue |
| stream_buffer.i | Current | 1 | 7 | 15 | 0 | — |
| | **Closure** | **7** | **1** | 31 | 47 | heap_4, port, tasks, list, timers, queue |

## 5. Measured stub interception impact (Task 6)

**These are counted, not modelled.** "Stubbed today" is `cdi_stub_get("…")` counted in the actual
generated harness.

| CUT | stubbed today | of those, still stubbed under closure | becoming real |
|---|---:|---:|---:|
| `xEventGroupCreate` | **12** | **0** | **12** |
| `xQueueGenericSend` | **21** | **0** | **21** |
| `xTaskCreate` | **18** | **1** (`vApplicationStackOverflowHook`) | **17** |
| `xStreamBufferSend` | **13** | **0** | **13** |

**MEASURED — the headline.** Under `DependencyClosurePolicy` **zero kernel functions remain
stubbed.** The only survivors are the host-OS boundary and one application hook. Total stubs per
harness would be **28**: 27 Win32 APIs (`CreateThread`, `WaitForSingleObject`, `SetThreadPriority`, …)
plus `vApplicationStackOverflowHook`. That is *more* stubs than today (12–21), but they are a
different kind — the simulator's OS boundary rather than the kernel under test.

**MEASURED — model vs generator, a real discrepancy.** The facts-derived model matches the generator
exactly except for libc:

| TU | model | emitted | difference |
|---|---:|---:|---|
| event_groups.i | 12 | 12 | — |
| queue.i | 22 | 21 | `memcpy` |
| tasks.i | 19 | 18 | `memset` |
| stream_buffer.i | 15 | 13 | `memcpy`, `memset` |

The generator links libc real (M6 external classification); the policy layer does not know that rule.
The offset is constant and identical under both policies, so the comparison above is unaffected — but
it is a **live integration risk**: a future integration must consume the *same* classification rather
than reimplement it, or the two will drift. See §8.

## 6. Trade-offs (Task 7)

| Dimension | A — Current | B — Dependency closure | C — Configurable per project |
|---|---|---|---|
| **Isolation** | **Strongest.** Every external is interceptable; a unit test tests one TU. | **Weakest here.** ~70% of this corpus links real (MEASURED); stub-based oracles over kernel calls stop intercepting. Closer to integration testing. | Per project, but the guarantee becomes conditional. |
| **Executability** | **Poor for stateful APIs.** 48/186 EXEC_CLEAN (MEASURED, FB1); ADR-026 root-caused the rest to partially-initialised objects. | **Better.** Measured counterfactual: the same fixture executes cleanly (`xEventGroupClearBits -> 0`, exit 0). Predicted gain ~26 immediate + unblocks ~62 (ADR-026 HYPOTHESIS, unverified). | Best of each, per module. |
| **Determinism** | High — stubs return fixed values. | **Lower (HYPOTHESIS).** Real kernel code brings real state, and the FreeRTOS sim port calls `CreateThread`/`WaitForSingleObject`. Unverified — no closure harness has been executed at scale. | Varies by project — the worst property for a test tool. |
| **Debuggability** | Failures are local to one TU. | Failures may originate several TUs away; but ADR-026 showed today's failures (an infinite loop in a stubbed dependency) are *already* hard to debug and actively misleading. | Depends on config. |
| **Maintenance** | Simple, one rule. | Closure derives from facts; no list to maintain. **HYPOTHESIS:** closure churns as code changes, so a harness's linked set can change under an unrelated commit. | Highest — two paths to support forever. |
| **CI suitability** | Fast, stable, but 74% of this corpus doesn't execute. | Larger builds (~70% of TUs per harness); real gain but unproven at scale. | Config drift between local and CI. |

## 7. Recommended default policy

**RECOMMENDATION: keep Policy A (current) as the default for now, and do not adopt B on this
evidence.** The measured case for B is real but narrow: one CUT (`xEventGroupClearBits`) with a
verified counterfactual. The case against it at this moment is that its two biggest risks —
determinism and CI cost — are **HYPOTHESES nobody has measured**, and this milestone was explicitly
scoped to not change behaviour.

**RECOMMENDATION: the eventual target is Policy C, but not yet.** C's cost (two supported paths,
config drift) is only worth paying once B is shown to work at scale. Shipping C now would ask users to
choose between a default that half-works and an option nobody has measured.

**RECOMMENDATION — the next milestone that would actually settle this:** execute a small set of CUTs
under a real closure link and measure (a) EXEC_CLEAN gain, (b) run-to-run determinism over repeated
runs, (c) build time per harness, and (d) how many stub-based oracles stop intercepting. That
converts every HYPOTHESIS in §6 into a measurement. Until then, adopting B would be a decision made
on one data point.

**MEASURED, and the strongest argument in B's favour when that milestone runs:** under B the stub
boundary lands on the *host OS* (27 Win32 APIs + 1 app hook) rather than in the middle of the kernel.
That is a defensible unit boundary for a simulator port — arguably more defensible than today's,
which stubs `vListInitialise` and leaves the object under test malformed. B may well be right; it is
not yet *shown* right.

## 8. Future extension points

- **Consume the generator's external classification.** The measured libc discrepancy (§5) is the
  seam: `measure_stub_impact` and Generation must agree on what is stubbable. A policy should ask M6
  rather than re-derive it. **This must be resolved before any policy influences a build.**
- **Per-CUT rather than per-TU granularity.** Today a policy plans for the entry TU; a CUT-level
  closure (via the call graph from the CUT, not the whole TU) would be smaller. Unmeasured.
- **Partial/depth-bounded closure.** "Link direct dependencies only" sits between A and B and is
  expressible in this interface without changing it.
- **Per-module policy (Policy C)** is a map from entry TU to policy — no interface change needed.
- **Oracle-aware policy:** keep a TU stubbed *because* an oracle asserts on its functions. Requires
  the oracle model; the interface admits it.

---

**Conclusion.** The system now supports multiple linkage policies; current behaviour is byte-identical
(MEASURED, 372/372 harnesses); the closure policy can be evaluated without touching a build; and the
comparison is measured rather than estimated. The recommendation is to **keep the current default**
and settle the remaining HYPOTHESES with an execution measurement before changing it.
