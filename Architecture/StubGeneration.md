# Stub Generation

Generates **stub/mock source** for every external symbol in the `InterfaceModel` so the UUT can be built and run in isolation. Deterministic, template-driven, compiler-aware **only through the Profile's `IEmitDialect`**. **Never uses AI.**

---

## 1. Responsibility

For each `StubbableDependency`, emit source that:
- **Satisfies the link** — provides a definition for the missing symbol.
- **Is controllable** — programmable return values, out-parameter values, and per-call behavior.
- **Is observable** — records call count, argument captures, call order.
- **Emulates intrinsics** — for intrinsics the Profile marks `stubRequired`, emit the `replacementStrategy` from `intrinsic_functions.json`.
- **Handles special functions** — weak/alias symbols, interrupt handlers (exposed as plain callables), syscall functions (routed to their handler).

Output: stub source artifacts + a `StubModel` (the control/observation surface the driver and test cases bind to).

---

## 2. Inputs / outputs

```
Input:  InterfaceModel + ICompilerProfile (Abi, Intrinsics, Attributes, IEmitDialect)
Output: StubArtifact[] (source) + StubModel (in DB)
```

## 3. How compiler-specificity stays out

The generator builds a **neutral stub model** (symbol, signature, return type, params, capture plan) and asks `IEmitDialect` to **render** it in the target compiler's spelling:

```csharp
interface IStubGenerator {
    StubGenResult Generate(InterfaceModel model, StubOptions options,
                           ICompilerProfile profile, IEmitDialect dialect);
}
```
- Argument widths/alignment come from `profile.Abi`.
- Intrinsic bodies come from `profile.Intrinsics[x].ReplacementStrategy`.
- Attribute/qualifier spellings (`weak`, `packed`, calling convention) come from `IEmitDialect`.
- The generator itself contains **no** compiler name.

## 4. Stub capabilities (the control surface `StubModel`)
- **Return control:** fixed value, sequence per call, or a user/driver-provided callback slot.
- **Out-params:** programmable values written back through pointer params (widths from `Abi`).
- **Recording:** call count, captured arguments (deep-copied per `Abi` layout), invocation order.
- **Assertions hooks:** expected-call expectations checked at teardown.
- **Pass-through / partial mock:** optionally call the real symbol when present (integration mode).

## 5. Determinism & policy
- Templates + neutral model ⇒ byte-identical output for identical inputs (Invariant D1).
- Unknown intrinsic (Profile gap from `missing_information.md`) ⇒ emit a **compilable weak stub with a `TODO` marker + diagnostic**, never a guessed behavior.
- Stubs are regenerated incrementally only for changed dependencies.

## 6. Rules
- **SG1** No AI. AI may *suggest* stub return values later, but only as `AdviceRecord`s a user accepts into `TestVector`s — the generator never consumes AI.
- **SG2** All compiler spelling via `IEmitDialect`; all sizes via `Abi`.
- **SG3** Output is a source artifact in the Artifact Store; the `StubModel` is the DB-side contract used by driver + test binding.
