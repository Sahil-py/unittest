# Interface Analysis

Computes the **testable interface** of a Unit Under Test (UUT): what to call, what to feed, what to observe, and what to stub. Pure, deterministic, compiler-agnostic (reads the DB model; reads the Profile only for type facts). **Never uses AI.**

---

## 1. Responsibility

Given a selected UUT (one or more functions), produce an `InterfaceModel`:
- **Entry points** — functions to be invoked by the driver.
- **Inputs** — parameters (with resolved types/directions) + global variables read by the UUT.
- **Outputs** — return values, out-parameters (pointer/reference params written), globals written.
- **Stub set** — external symbols the UUT depends on that must be replaced (functions not in scope, library calls, intrinsics needing host emulation).
- **Call graph slice** — the reachable call tree (bounded depth) that defines the isolation boundary.
- **Boundary classification** — each dependency tagged `internal | stub | library | intrinsic | indirect`.

---

## 2. Inputs / outputs

```
Input:  UnitUnderTest (from DB) + ProjectSnapshot + ICompilerProfile (Abi, Intrinsics)
Output: InterfaceModel  → persisted in DB, consumed by Stub/Driver/Skeleton generators
```

## 3. Algorithm (deterministic)

1. **Resolve UUT symbols** from the DB.
2. **Parameter analysis:** for each param, resolve type via the model; infer **direction**:
   - value / `const*` ⇒ *in*; non-const pointer/array ⇒ *out* or *inout* (heuristic + user override); struct-by-value uses `Abi` size to decide register vs memory (for on-target marshaling).
3. **Global analysis:** from `Reference` edges, collect globals **read** (inputs) and **written** (outputs) within the UUT's call-graph slice.
4. **Dependency/stub discovery:** walk `CallEdge`s from the UUT to a configurable depth; any callee that is (a) outside the UUT scope, (b) a library symbol, or (c) an **intrinsic** (from `Profile.Intrinsics`) becomes a `StubbableDependency`. Indirect calls are flagged for pointer-based stubbing.
5. **Isolation boundary:** decide which reachable functions are *included* (tested together) vs *stubbed* (replaced) — user policy: strict-unit (stub everything external) vs integration (include internal callees).
6. **Emit `InterfaceModel`** + `StubbableDependency[]` to the DB.

## 4. Public API (L0)

```csharp
interface IInterfaceAnalyzer {
    InterfaceModel Analyze(UnitUnderTest uut, AnalysisOptions options, ProjectSnapshot db, ICompilerProfile profile);
}
record InterfaceModel(
    IReadOnlyList<EntryPoint> Entries,
    IReadOnlyList<ParameterSpec> Inputs,
    IReadOnlyList<GlobalRef> GlobalInputs,
    IReadOnlyList<GlobalRef> GlobalOutputs,
    IReadOnlyList<StubbableDependency> Stubs,
    CallGraphSlice Boundary);
```

## 5. Rules
- **IA1** Reads the Profile **only** for type sizes/ABI and the intrinsic catalog — never for behavior.
- **IA2** Fully deterministic; identical DB + options ⇒ identical `InterfaceModel`.
- **IA3** No AST access (uses the lowered DB model), no build, no AI.
- **IA4** Direction inference and isolation policy are user-overridable; overrides are stored in the DB so results stay reproducible.
