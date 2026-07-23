# Coverage

Instruments the build, collects raw coverage during execution, and maps it back to source. Deterministic, provider-pluggable, compiler-aware only through instrumentation constraints in the Profile. **Never uses AI.**

---

## 1. Responsibility

- **Instrument** — arrange for the build to emit coverage data (two strategies below).
- **Collect** — read the raw coverage stream from a run.
- **Map** — translate raw counters to source **statements, branches, decisions (MC-DC), functions, and calls** using the instrumentation map + source spans.
- **Aggregate** — merge across test cases/runs into a `CoverageModel` per UUT and per project revision.

Output: `CoverageModel` in the DB.

---

## 2. Two instrumentation strategies (chosen per compiler capability)

```
                     ┌─ Compiler-native coverage (e.g. gcov/--coverage) ── decode with provider
BuildRequest.cover ──┤
                     └─ Source instrumentation (CAN Do It inserts probes) ── compiler-agnostic fallback
```

| Strategy | When | How |
|---|---|---|
| **Compiler-native** | compiler exposes coverage (GCC/Clang gcov, some vendor tools) | Build Orchestrator adds the native flag via the Toolchain Adapter; a provider decodes the vendor format |
| **Source instrumentation** | embedded compilers without coverage (typical for TASKING/IAR/TI on target) | A neutral **probe-insertion pass** adds counters/hooks at statement/branch boundaries **before** compile; the driver's coverage runtime streams counters back. Uses `Profile` only to respect constraints (e.g. don't inline probes; `--optimize=-inline` for stable mapping) |

The **instrumentation map** (probe id → source span/decision) is produced deterministically at instrumentation time and stored as an artifact; mapping never needs the compiler again.

---

## 3. Coverage Provider plugin

```csharp
interface ICoverageProvider : IPlugin {
    CoverageKind Supported { get; }               // Statement | Branch | MCDC | Function | Call
    InstrumentationPlan Plan(BuildRequest req, ICompilerProfile profile);   // native flags or probe spec
    CoverageModel Decode(CoverageStream raw, InstrumentationMap map);
    CoverageModel Merge(IEnumerable<CoverageModel> perRun);
}
```
- Swappable: a native-gcov provider, a source-instrumentation provider, or a vendor-specific provider all satisfy the same contract.
- The Coverage Engine orchestrates; the provider does the format-specific work.

## 4. Metrics
Statement, Decision/Branch, **MC-DC** (for DO-178C / ISO 26262 rigor), Function, and Call coverage. Each metric is mapped to `SourceSpan`s so reports can show line/branch highlighting and coverage traces per test case.

## 5. Public API (L0)

```csharp
interface ICoverageEngine {
    InstrumentationPlan Instrument(BuildRequest req, ICompilerProfile profile, ICoverageProvider provider);
    CoverageModel Collect(CoverageStream raw, InstrumentationMap map, ICoverageProvider provider);
    CoverageModel Aggregate(IEnumerable<CoverageModel> models);
}
```

## 6. Determinism & rules
- **CV1** Same build + same vectors ⇒ same coverage (Invariant D1).
- **CV2** Instrumentation respects Profile constraints (inlining off, no-optimize-across-probe) so mapping is stable — this is the only Profile dependency.
- **CV3** No AI. AI may later *suggest vectors to raise coverage*, but only as accepted `TestVector`s; the coverage engine never consumes AI.
- **CV4** Coverage is revision-pinned and mergeable across runs for trend reporting.
