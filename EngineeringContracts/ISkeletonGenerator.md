# Contract: ISkeletonGenerator

| | |
|---|---|
| **Architecture module** | Skeleton Generator (**unchanged**) |
| **Layer** | L3 |
| **Binds to** | Architecture v1.1 `SkeletonGeneration.md`, `AIIntegration.md`; IDM v1.1 `SkeletonTest.md` |
| **Key ADRs** | **ADR-004** (AI is optional; this module is what keeps AI a pure data-filler), ADR-010 (boundaries from ABI) |

---

## 1. Purpose
Generate **empty, typed test scaffolds** from an environment's interface: input slots, expected-output slots, stub-programming slots, plus **deterministic boundary hints and equivalence partitions** derived from the *types*. A human or the AI Advisor then fills them.

> **This module is the seam that makes AI safe.** Because the skeleton is a **structured, typed target**, AI can only *propose values into slots* — it never parses C, never invents an interface, and never touches the deterministic pipeline. The skeleton itself is **100 % deterministic and AI-free** (`authoritative = true`).

## 2. Responsibilities
- Produce a `SkeletonTest` per entry point (plus boundary-derived variants).
- Emit **typed slots**: `inputSlots` (In/InOut params + input globals), `expectedSlots` (return + Out/InOut params + written globals), `stubSlots` (per stub return/out).
- Derive **deterministic `boundaryHints`** from the type system: min/max, zero, ±1, null pointer, empty/full array — **from `PrimitiveType.min/maxValue` and the ABI**, never from AI, never guessed.
- Derive **`suggestedPartitions`** (equivalence classes) — notably from `Enum.constants` (every enumerator is a natural partition).
- Link `SkeletonTest.filledInto → TestCase` when promoted.

## 3. Non-Responsibilities
- **Does not execute** anything — a skeleton is never run.
- **Does not author values** — it creates *empty typed slots* and *hints*. A human or AI fills them.
- **Does not call AI.** (AI *reads* skeletons; this module never calls `IAIProvider`.)
- **Does not promote** a skeleton to a `TestCase` — that is the test-authoring flow, requiring human acceptance.
- **Does not generate compilable code** (that is `IDriverGenerator`) — a skeleton is **data**.

## 4. Consumes
| Entity | Notes |
|---|---|
| `TestEnvironment` | `inputs`, `outputs`, `stubs`, `unitUnderTest` |
| `Function`, `Parameter` | Entry signature; `direction` |
| `Variable` | Input/output globals |
| `Type`, `PrimitiveType`, `Enum`, `ArrayType`, `Struct` | **Type facts for boundaries/partitions** |
| `Stub` | For `stubSlots` |
| `CompilerProfile` | `abi` (**for min/max boundary values**) |

## 5. Produces
| Entity | Notes |
|---|---|
| **`SkeletonTest`** | Typed empty scaffold + deterministic hints. `authoritative = true` (it is **not** AI-derived) |
| `Diagnostic` | Category `Generation` |

## 6. Public Operations

### `GenerateSkeleton`
- **Purpose:** Create an empty typed scaffold for an entry point.
- **Inputs:** `SkeletonRequest { environmentRef, entryPoint, profileRef, revision }`
- **Outputs:** `SkeletonResult { skeleton: SkeletonTest, diagnostics[] }`
- **Errors:** `InterfaceIncomplete` (Error), `UnrepresentableSlot` (Warning)
- **Preconditions:** Environment `Analyzed`; interface computed.
- **Postconditions:** **Every** `In`/`InOut` interface element ⇒ an `inputSlot`; **every** output element ⇒ an `expectedSlot` (IDM validation rule). Slots carry their `Type`. `authoritative = true`.

### `DeriveBoundaryHints`
- **Purpose:** Compute deterministic boundary values from the type system.
- **Inputs:** `{ slot, typeRef, profileRef }`
- **Outputs:** `BoundaryHint[]`
- **Errors:** none (an untypeable slot yields no hints).
- **Postconditions:** **Deterministic and derived from `Type`/ABI only** — `INT_MIN`/`INT_MAX` come from `PrimitiveType.min/maxValue` (which came from the profile's ABI), **never from AI and never hard-coded**. Hints are `authoritative = true`.

### `DerivePartitions`
- **Purpose:** Compute equivalence classes.
- **Inputs:** `{ slot, typeRef }`
- **Outputs:** `Partition[]`
- **Errors:** none.
- **Postconditions:** Deterministic. For an `Enum`, **every constant is a partition**. For pointers: null / non-null. For arrays: empty / partial / full.

### `GenerateAllSkeletons`
- **Purpose:** Produce the scaffold set for an environment (one per entry + boundary variants).
- **Inputs:** `{ environmentRef, policy: OnePerEntry|BoundaryVariants, revision, cancellation }`
- **Outputs:** `{ skeletons: SkeletonTest[], diagnostics[] }`
- **Errors:** as above.
- **Postconditions:** Deterministically ordered and identified.

## 7. Dependencies
- `IInterfaceAnalyzer` (`TestEnvironment` + interface)
- `IStubGenerator` (stubs → `stubSlots`)
- `ICompilerProfileManager` (`abi` for boundaries)
- `IProjectKnowledgeModel`
- **`IGraphTraversal`** (walking struct/array types to build nested slots — ADR-011)
- `IDiagnosticService`

## 8. Forbidden Dependencies
`IProjectScanner` · `ILexer` · `IParser` · `ISemanticResolver` · `IDriverGenerator` · `ITestRunner` · `ICoverageProvider` · `IReportGenerator` · **`IAIProvider`** ← **especially this one.**
**Hard rule (ADR-004):** this module **must never call AI**. AI *consumes* skeletons; the dependency must never point the other way, or the deterministic pipeline would acquire an AI dependency.

## 9. Thread Safety Requirements
- Skeletons for different environments/entries generate **in parallel**; each is independent.
- Read-only over the model + profile.
- No shared mutable state.

## 10. Determinism Requirements
- Same interface + same profile ⇒ **identical skeletons, slots, hints, partitions, and ids** (D1).
- **Boundary hints are derived, never invented** — the same type always yields the same hints on every machine.
- Slot order is stable (parameters by index; globals sorted) — the same ordering the driver uses.
- **No AI involvement whatsoever** ⇒ skeletons are reproducible offline (this is what `authoritative = true` asserts).

## 11. Diagnostics Produced
| Code | Severity | Category | When |
|---|---|---|---|
| `CDI-SKEL-0001` | Error | Generation | Interface incomplete — cannot scaffold |
| `CDI-SKEL-0002` | Warning | Generation | Slot type cannot be represented as a value (opaque/incomplete type) |
| `CDI-SKEL-0003` | Warning | Generation | No boundary hints derivable (type has no known range — e.g. a profile capability gap) |
| `CDI-SKEL-0004` | Warning | Generation | Deeply nested struct — slot tree truncated |
| `CDI-SKEL-0005` | Info | Generation | Enum partitions derived (one per constant) |

## 12. Performance Expectations
- Cheap: target **< 50 ms** per skeleton.
- Nested struct/array slot trees must be **depth-bounded** (via `IGraphTraversal`) — a self-referential struct must not generate an infinite slot tree.
- Cost proportional to interface size, not project size.

## 13. Definition of Done
- Acceptance Criteria pass.
- **Fixtures:** scalar params (INT_MIN/MAX hints from the ABI); enum param (one partition per constant); pointer param (null/non-null); array (empty/partial/full); struct param (nested slots); **self-referential struct (must terminate)**; stub slots.
- **Determinism test:** identical skeletons/hints across runs and machines.
- **AI-independence test:** generate all skeletons with the **AI plugin uninstalled** ⇒ identical output. This is the executable proof that the deterministic pipeline is AI-free (D2/ADR-004).
- **Architecture test:** no dependency on `IAIProvider`.

---

## Data Ownership Statement
| | |
|---|---|
| **Consumes** | `TestEnvironment`, `Function`, `Parameter`, `Variable`, `Type`/`PrimitiveType`/`Enum`/`ArrayType`/`Struct`, `Stub`, `CompilerProfile` (`abi`) |
| **Produces** | **`SkeletonTest`** (typed slots + deterministic hints; `authoritative = true`), `Diagnostic` |
| **Never Modifies** | `TestEnvironment`; `Type`; `Stub`; `TestCase` (**promotion is the authoring flow's job, requiring human acceptance**) |
| **Never Owns** | `TestCase`, `Driver`, `TestExecution`, `AIContext` |
| **Never Depends On** | **`IAIProvider`** (hard rule — ADR-004), `IDriverGenerator`, runner, coverage, reports, L2 modules |

## Acceptance Criteria
- ✓ Produces a typed slot for **every** interface input and output
- ✓ Produces `stubSlots` for every stub
- ✓ **Boundary hints derived deterministically from `Type`/ABI** (`INT_MIN`, `INT_MAX`, 0, null, empty/full) — **never from AI, never hard-coded**
- ✓ Partitions derived from types (**every enum constant is a partition**)
- ✓ Nested struct/array slot trees are **depth-bounded** and terminate on self-referential types
- ✓ Skeletons are `authoritative = true` (deterministic, not AI-derived)
- ✓ **Works identically with the AI plugin uninstalled** (ADR-004 / D2)
- ✓ **Never calls AI** (architecture test)
- ✓ A skeleton is **data**, never executed, never compiled
- ✓ Deterministic · Thread safe

## Failure Scenarios
| Scenario | Expected behaviour | Diagnostics | Recovery |
|---|---|---|---|
| Interface incomplete (unsatisfied deps) | Refuse to scaffold | `CDI-SKEL-0001` | Complete the interface first |
| **Self-referential struct param** | Slot tree **depth-bounded**; terminates | `CDI-SKEL-0004` | Normal (ADR-011). User fills the depth they need |
| Opaque/incomplete type | No value slot; warn | `CDI-SKEL-0002` | User supplies a custom setup |
| Type has no known range (profile capability gap) | **No hints** — do not invent bounds | `CDI-SKEL-0003` | Add the ABI fact to the KB; **never guess a boundary** |
| **Enum parameter** | One partition **per constant** | `CDI-SKEL-0005` (Info) | Strong default coverage of the value space |
| Pointer parameter | Partitions: null / non-null | — | User decides validity |
| **AI plugin uninstalled** | **Identical skeletons produced** | — | This is the *expected* offline mode — not a failure (D2) |
| AI proposes values | Values land in `AIContext` as **advice**, `authoritative=false` — the skeleton is untouched | — | Human accepts ⇒ a `TestCase` is created (`author=AIAccepted`) |

## Future Extension Points
- **Richer partition strategies** (pairwise/combinatorial, MC-DC-directed vectors): additive `suggestedPartitions`; **no contract change**.
- **Coverage-directed skeletons** (scaffold aimed at uncovered branches): a new generation policy consuming `CoverageResult.uncoveredSpans` — deterministic, still AI-free.
- **User-supplied hint providers** (domain ranges, e.g. "RPM ∈ [0, 8000]"): additive hint source.
- **AI fill remains an *external consumer***, never a dependency — this boundary must not move.

## References
- **Architecture:** **`SkeletonGeneration.md`**, **`AIIntegration.md`** (*AI reads a skeleton, proposes values; a human accepts them into a `TestCase`* — AI is a pure data-filler), `InterfaceAnalysis.md`.
- **IDM entities:** **`SkeletonTest`** (owns; `inputSlots`, `expectedSlots`, `stubSlots`, `boundaryHints`, `suggestedPartitions`, `filledInto`; *"hints come from `Type`/ABI (never AI)"*, `authoritative = true`), `TestCase` (`author=AIAccepted` on promotion), `AIContext` (reads skeletons — one-way), `PrimitiveType` (`minValue`/`maxValue`), `Enum` (`constants`), `Diagnostic`.
- **Compiler Profile elements:** **`data_types.json`** (`abi` — the source of `min`/`max` boundary values), `layout_rules.json` (indirectly, for nested struct slots).
- **Engineering Decisions:** the AI-optional law (**L3**); D-11 (report truncation honestly).
- **ADR:** **ADR-004** (AI never in the deterministic pipeline), ADR-011, ADR-010.
