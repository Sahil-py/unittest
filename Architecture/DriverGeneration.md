# Driver Generation

Generates the **test harness (driver)** that sets up inputs, invokes the UUT, captures outputs, and reports results to the execution runtime. Deterministic, template-driven, compiler-aware only via the Profile's ABI + `IEmitDialect`. **Never uses AI.**

---

## 1. Responsibility

Produce driver source that, per test case:
1. **Arranges** — set global inputs, parameter values, and stub programming (bind to `StubModel`).
2. **Acts** — call the UUT entry point with correctly marshaled arguments.
3. **Asserts/Captures** — capture return value, out-parameters, and global outputs; compare to expected.
4. **Reports** — emit a structured result record to the execution channel (stdout protocol, memory buffer, or debugger probe — chosen by the Target Launcher).
5. **Lifecycle** — per-test setup/teardown, suite ordering, stub-expectation verification, coverage-runtime hooks.

Output: driver source artifacts + a `DriverModel`.

---

## 2. Inputs / outputs

```
Input:  InterfaceModel + StubModel + TestCase[]/skeletons + ICompilerProfile (Abi, runtime, calling conv) + IEmitDialect
Output: DriverArtifact[] (source) + DriverModel (in DB)
```

## 3. Public API (L0)

```csharp
interface IDriverGenerator {
    DriverGenResult Generate(InterfaceModel iface, StubModel stubs, IReadOnlyList<TestCaseSpec> cases,
                             DriverOptions options, ICompilerProfile profile, IEmitDialect dialect);
}
```

## 4. Marshaling & ABI (why the Profile matters here)
- **On host runs:** the host ABI applies; the driver is ordinary C calling the UUT directly.
- **On target runs:** the driver must honor the compiler's **calling convention** (from `runtime.md`: parameter registers, struct-by-value rules, return registers, oversized-return area, and special conventions like `__stackparm`). `IEmitDialect.PlanCall(function)` returns a `CallingConventionPlan` so the driver marshals arguments correctly.
- **Types & widths** come from `profile.Abi`; **interrupt/trap entry points** are invoked as plain functions with any TIN/vector context simulated per the Profile metadata.

## 5. Test data binding
- The driver is generated **around a test-vector shape**, not hard-coded values: vectors (from skeletons/user/AI-accepted) are injected as data tables so re-running new vectors needs **no regeneration** (see `DataFlow.md §3`).
- Expected-value comparison supports scalars, structs (member-wise per `Abi` layout), arrays, floating tolerance, and out-param/globals.

## 6. Determinism & rules
- **DG1** No AI. Vectors may originate from AI *suggestions the user accepted*, but the generator only consumes deterministic `TestVector` data.
- **DG2** Identical (interface+stubs+cases+profile) ⇒ identical driver source (Invariant D1).
- **DG3** Compiler spelling via `IEmitDialect`; ABI via `Abi`; nothing compiler-named in the generator.
- **DG4** The driver emits results via a **neutral result protocol** so the Test Executor stays launcher-agnostic (`TestExecution.md`).
