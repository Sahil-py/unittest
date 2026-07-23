# M6 Program Analysis — Progress Report

M6 builds graphs ON TOP of the M5 semantic model — call graph, CFGs, global read/write,
indirect-call analysis, reachability, and external-dependency classification — the inputs stub
and unit-test generation will consume. Module: `native/Analysis/` (depends on Core + Frontend +
Semantic). SAS_ECU remains the standing regression suite.

## Primary metrics (SAS_ECU, 154 TUs)

| Metric | Result |
|---|---|
| **TUs analyzed** | **154 / 154 (100%)** |
| Functions defined / declared | 8,042 / 36,644 |
| Call sites | 10,410 |
| **Direct call resolution** | **100.0%** (7,906 / 7,906) |
| **Indirect call sites** | 2,504 — with candidates **8.3%** (208) |
| Address-taken functions | 101 |
| **CFG generation coverage** | **100.0%** (8,042 / 8,042 defined) — 45,846 blocks, 46,358 edges |
| Globals | 5,914 — refs 4,714 (reads 2,880, writes 1,834) |
| Reachable functions | 2,559 |
| **External dependencies** | **7,352** — stdlib 8, toolchain 3,846, project 3,498 |

## Deliverables (all implemented)
- **Call graph** — direct call edges resolved 100% via the semantic ref bindings; unique
  callee sets per function; every call site recorded.
- **Control-flow graph** — per-function CFG built for 100% of defined functions: basic blocks
  with successor edges for if/else, while, do-while, for, switch, break/continue, return, and
  goto/label (two-pass label resolution). 45.8k blocks, 46.4k edges.
- **Global variable analysis + read/write** — file-scope variables, and per function the sets
  it reads and writes (LHS-of-assignment and `++`/`--` are writes; base object of `g.f`/`a[i]`
  writes inherit the context).
- **Function-pointer / indirect-call analysis** — indirect sites identified (calls through a
  pointer variable, a member, or an unresolved name); address-taken functions collected from
  both bodies AND global initialisers (function-pointer tables); candidates matched by arity.
- **Dependency graph** — each `FunctionInfo` carries its callees, the globals it reads/writes;
  each `GlobalInfo` carries its readers/writers.
- **Reachability** — BFS over the call graph from exported (non-static) defined roots.
- **External dependency classification** — everything referenced-but-not-defined-here, split
  into StdLib / Toolchain (`Ifx*`, `__*`) / Project. This is the stub-generation worklist.

## Semantic layer extended by analysis need (as directed)
A function Symbol now points at its **definition** (not an earlier prototype) so analysis can
reach the body — the only semantic change, driven by an analysis requirement, not a separate
optimization phase.

## Honest limits
- **Indirect candidates 8.3%** is a TU-LOCAL ceiling: most indirect calls in this corpus are
  through struct-member function pointers (driver callback tables) whose targets are wired
  across translation units or at runtime. Whole-program (link-time) analysis would raise this;
  it is deliberately out of scope for per-TU analysis.
- Direct call resolution is 100% of calls whose callee binds to a function symbol; calls whose
  callee does not bind (macro remnants, member callees) are counted as indirect, not inflated
  into the direct figure.

The graphs are correct and complete enough to drive the next milestone: stub generation (from
the external worklist) and unit-test generation (from the call graph + CFG + read/write sets).
