# Skeleton Generation

Generates **empty test-case scaffolds** (one per entry function) for a human — or the optional AI Advisor — to fill with concrete inputs and expected outputs. Deterministic, compiler-light. **Never depends on AI** (AI may *fill* skeletons, but the generator does not call AI).

---

## 1. Responsibility

From the `InterfaceModel`, emit a structured, ready-to-complete scaffold per UUT entry:
- **Input slots** — one per parameter and per global input (typed, with unit/range hints from the model).
- **Expected-output slots** — return value, out-parameters, global outputs.
- **Boundary/partition placeholders** — min/max/zero/null suggestions derived *deterministically* from types (e.g. `INT_MIN/0/INT_MAX`, null pointer, empty array) — from `Abi`, **not** from AI.
- **Stub-programming slots** — one per `StubbableDependency` (what each stub should return for this case).
- **Metadata** — UUT ref, revision, author placeholder.

Output: `TestCaseSkeleton[]` persisted in the DB (+ optional source/JSON scaffold artifacts).

---

## 2. Inputs / outputs

```
Input:  InterfaceModel + ICompilerProfile (Abi for boundary hints)
Output: TestCaseSkeleton[] (DB) + skeleton artifacts
```

## 3. Public API (L0)

```csharp
interface ISkeletonGenerator {
    IReadOnlyList<TestCaseSkeleton> Generate(InterfaceModel model, SkeletonOptions options, ICompilerProfile profile);
}
record TestCaseSkeleton(SymbolId Uut, IReadOnlyList<InputSlot> Inputs,
                        IReadOnlyList<OutputSlot> Expected,
                        IReadOnlyList<StubSlot> Stubs, BoundaryHints Hints);
```

## 4. Relationship to AI (the clean seam)
- The skeleton is the **structured target** the AI Advisor fills. AI reads the skeleton (read-only) and proposes values → `AdviceRecord`. A user **accepts** advice → it becomes a `TestVector` on a `TestCase`.
- With AI disabled, skeletons are filled manually or via deterministic boundary generation — **the product is fully functional offline** (AI-Optional principle).

## 5. Rules
- **SK1** Deterministic boundary hints come from types/`Abi`, never AI.
- **SK2** No dependency on Executor/Coverage/Report (generation precedes running).
- **SK3** The skeleton schema is the *contract* between deterministic generation and optional AI filling — keeping AI strictly a data consumer.
