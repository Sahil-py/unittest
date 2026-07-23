# Contract: IStubGenerator

| | |
|---|---|
| **Architecture module** | Stub Generator (**unchanged**) |
| **Layer** | L3 |
| **Binds to** | Architecture v1.1 `StubGeneration.md`, `CompilerIntegration.md` (`IEmitDialect`); IDM v1.1 `Stub.md` |
| **Key ADRs** | ADR-001 (spelling = plugin behavior), ADR-010 (layout via strategy), ADR-011 (type traversal) |

---

## 1. Purpose
Generate a **controllable and observable replacement** for every dependency that must be stubbed, so a UUT can build and run in isolation. It produces two things: the neutral **`Stub` model** (the control surface) and the **generated source artifact** (compiler-specific *spelling*, produced via the plugin's `IEmitDialect`).

> **The split that keeps this compiler-independent:** the `Stub` **model** contains no compiler syntax; **only the artifact does**, and the artifact is rendered by a plugin (`IEmitDialect`), never by this module's own string-building of compiler-specific text.

## 2. Responsibilities
- For each `Dependency` classified `MustStub` / `IntrinsicEmulate` / `IndirectStub`, produce a `Stub`.
- Define the **control surface** (`StubControlSurface`): return mode (`fixed`/`sequence`/`perCall`/`callback`), out-parameter programming, call recording, expected call count, argument matchers.
- **Render the stub source** via `IEmitDialect` (`RenderStubSignature`, `RenderIntrinsicStub`, `RenderInterruptShim`) and store it as an **`ArtifactRef`** in the Artifact Store.
- Use **`ILayoutStrategy` results** (already on `Struct`/`Union`) so struct-valued returns/params are laid out **exactly as the target compiler does** (ADR-010).
- Emulate intrinsics per the profile's **`replacementStrategy`** (data — never a hard-coded implementation).
- Support **partial mocks** (`isPartialMock`) where the real symbol may still be called.
- Link `Dependency.satisfiedBy → Stub`.

## 3. Non-Responsibilities
- **Does not decide what to stub** (`IDependencyAnalyzer`) — it consumes classified dependencies.
- **Does not spell compiler-specific syntax itself** — that is `IEmitDialect` (a plugin).
- **Does not compute layout** (ADR-010) — it *reads* the layout the Semantic Resolver stored.
- **Does not compile or link** (`ICompilerAdapter`, `ILinkerAdapter`).
- **Does not program stub behavior for a test** — a `TestCase` does that at run time (data, not regeneration).
- **Does not invent an intrinsic's semantics** when the KB does not document one.

## 4. Consumes
| Entity | Notes |
|---|---|
| `Dependency` | Classification + `replacementStrategy` carried from the profile |
| `TestEnvironment` | Scope, `isolationPolicy` |
| `Symbol`, `Function` | The symbol being replaced |
| `Type`, `Struct`, `Union`, `FunctionPointerType` | Signature + **layout already computed by the strategy** |
| `CompilerProfile` | **`intrinsics`** (`replacementStrategy`), `abi`, `keywords`/`attributes` (qualifiers to reproduce) |
| `IEmitDialect` | **Plugin** — how to spell it for this compiler |

## 5. Produces
| Entity | Notes |
|---|---|
| **`Stub`** | Neutral model: `signature`, `stubKind`, `controlSurface`, `emitDialectTag`, `sourceArtifact` |
| `ArtifactRef` | The generated stub source (in the Artifact Store) |
| `Diagnostic` | Category `Generation` |

## 6. Public Operations

### `GenerateStub`
- **Purpose:** Produce one stub for one dependency.
- **Inputs:** `StubRequest { dependencyRef, environmentRef, profileRef, emitDialect, revision }`
- **Outputs:** `StubResult { stub: Stub, artifact: ArtifactRef, diagnostics[] }`
- **Errors:** `UnstubbableDependency` (Error), `MissingReplacementStrategy` (Error — for an intrinsic), `SignatureUnresolved` (Error), `EmitFailed` (Error)
- **Preconditions:** Dependency classified as stubbable; signature types resolved **with layout computed**; an `IEmitDialect` is available.
- **Postconditions:** `Stub.sourceArtifact` set; `Dependency.satisfiedBy` linked; **the `Stub` model contains no compiler syntax** (only the artifact does). Struct-valued signatures use the **strategy-computed** layout (ADR-010) — offsets match the target exactly.

### `GenerateAllStubs`
- **Purpose:** Produce every stub an environment needs.
- **Inputs:** `{ environmentRef, profileRef, emitDialect, revision, cancellation }`
- **Outputs:** `{ stubs: Stub[], diagnostics[], outcome }`
- **Errors:** as above (per stub; one failure does not abandon the rest, but the environment is **not ready to build**).
- **Postconditions:** After success, **every** `MustStub`/`IntrinsicEmulate`/`IndirectStub` dependency has `satisfiedBy` (the `ValidateReadyToBuild` gate).

### `RegenerateIfStale`
- **Purpose:** Regenerate only when the dependency's **signature** changed (not when test data changed).
- **Inputs:** `{ environmentRef, changedEntities[], revision }`
- **Outputs:** `{ regenerated: Stub[], unchanged: Stub[] }`
- **Errors:** as above.
- **Postconditions:** **Test data never forces regeneration** — the control surface is data-parameterized. Stub artifacts are content-addressed, so an unchanged signature ⇒ identical hash ⇒ no rebuild.

## 7. Dependencies
- `IInterfaceAnalyzer` / `IDependencyAnalyzer` (the `Dependency` set)
- `IProjectKnowledgeModel` (read model; publish `Stub`)
- `ICompilerProfileManager` (`intrinsics`, `abi`)
- **`IEmitDialect`** (plugin — the spelling)
- **`IGraphTraversal`** (type closure for stub headers — ADR-011)
- Artifact Store
- `IDiagnosticService`

## 8. Forbidden Dependencies
`IProjectScanner` · `ILexer` · `IParser` · `ISemanticResolver` · `ICallGraphAnalyzer` *(reads dependencies, not the graph)* · `IDriverGenerator` · `ITestRunner` · `ICoverageProvider` · `IReportGenerator` · **`IAIProvider`**.
**Forbidden in source:** any compiler-specific syntax string (it belongs in `IEmitDialect`); any hard-coded intrinsic implementation (it is **profile data**); any layout arithmetic (ADR-010).

## 9. Thread Safety Requirements
- Stubs for different dependencies/environments generate **in parallel**; each is independent.
- `IEmitDialect` and `CompilerProfile` are immutable/shared (a dialect must be **stateless**).
- Artifact writes are content-addressed ⇒ concurrent identical writes are idempotent.

## 10. Determinism Requirements
- Same dependency + same profile + same dialect ⇒ **byte-identical generated source** and therefore an **identical artifact hash** (D1). This is what makes stub artifacts cacheable.
- No timestamps, absolute paths, hostnames, or generation-order markers in generated source (they would break the hash — a classic D1 leak in code generators).
- Emitted members/parameters/includes in a **stable, sorted-or-source order** — never hash-map order.

## 11. Diagnostics Produced
| Code | Severity | Category | When |
|---|---|---|---|
| `CDI-STUB-0001` | Error | Generation | Dependency cannot be stubbed (e.g. unresolved signature) |
| `CDI-STUB-0002` | Error | Generation | **Intrinsic has no `replacementStrategy`** in the profile — **not emulated** |
| `CDI-STUB-0003` | Error | Generation | `IEmitDialect` failed to render |
| `CDI-STUB-0004` | Warning | Generation | Indirect callee stubbed as a callback (target undecidable) |
| `CDI-STUB-0005` | Warning | Generation | Weak symbol stubbed — a real definition may override at link |
| `CDI-STUB-0006` | Warning | Generation | Variadic function stubbed with limited fidelity |
| `CDI-STUB-0007` | Warning | Generation | Stubbed symbol's type closure truncated |

## 12. Performance Expectations
- Generation is cheap relative to compilation: target **< 50 ms** per stub.
- **Content-addressed caching:** an unchanged signature ⇒ identical hash ⇒ **skip regeneration and rebuild entirely**.
- Regeneration triggered by **signature** changes only — never by test-data changes.

## 13. Definition of Done
- Acceptance Criteria pass.
- **Fixtures:** external function stub; struct-by-value return (layout matches the strategy exactly); out-parameter programming; intrinsic emulation from KB data; indirect/callback stub; variadic; weak symbol.
- **Architecture test:** no compiler-specific syntax in this module; no hard-coded intrinsic bodies; no layout arithmetic.
- **Determinism test:** identical generated bytes across runs/OSes ⇒ identical artifact hash.
- **Isolation test:** a UUT with all dependencies stubbed **builds and runs standalone**.
- ⚠️ **Intrinsic fidelity:** host emulation must be conformance-tested against the target (**deferred AR-24**) — a wrong emulation (e.g. wrapping instead of saturating) = green host, red hardware.

---

## Data Ownership Statement
| | |
|---|---|
| **Consumes** | `Dependency`, `TestEnvironment`, `Symbol`, `Function`, `Type`/`Struct`/`Union`/`FunctionPointerType` (**with layout already computed**), `CompilerProfile` (`intrinsics`, `abi`), `IEmitDialect` |
| **Produces** | **`Stub`** (neutral model), the stub **source artifact** (`ArtifactRef`), `Diagnostic` (category `Generation`) |
| **Never Modifies** | `Dependency` (except linking `satisfiedBy`); `Type`/`Struct` layout (read-only — the strategy computed it); `CompilerProfile` |
| **Never Owns** | `Driver` (Driver Generator), `SkeletonTest`, `TestCase`, the *decision* of what to stub (`IDependencyAnalyzer`), the *spelling* (`IEmitDialect` plugin) |
| **Never Depends On** | `IDriverGenerator`, runner, coverage, reports, L2 modules, **AI** |

## Acceptance Criteria
- ✓ Generates a stub for every `MustStub` / `IntrinsicEmulate` / `IndirectStub` dependency
- ✓ Stubs are **controllable** (programmable returns/out-params) and **observable** (call recording)
- ✓ The **`Stub` model contains no compiler syntax** — only the artifact does
- ✓ Spelling comes **exclusively** from `IEmitDialect` (plugin) — **no compiler syntax in this module**
- ✓ Intrinsics emulated from **`CompilerProfile.intrinsics.replacementStrategy`** — **never hard-coded**
- ✓ **Fails loudly** when an intrinsic has no documented replacement strategy — never invents semantics
- ✓ Struct-valued signatures use **strategy-computed layout** (offsets match the target)
- ✓ Indirect callees stubbed as callbacks
- ✓ Links `Dependency.satisfiedBy`; the environment becomes ready-to-build
- ✓ **Test-data changes never trigger regeneration** (data-parameterized control surface)
- ✓ Deterministic (byte-identical output ⇒ stable artifact hash) · Thread safe

## Failure Scenarios
| Scenario | Expected behaviour | Diagnostics | Recovery |
|---|---|---|---|
| **Intrinsic with no `replacementStrategy`** | **Do not emulate. Fail.** | `CDI-STUB-0002` (Error) | Add to KB. ⚠️ Guessing (e.g. wrap-instead-of-saturate) ships a defect that only appears on hardware (**AR-24**) |
| Unresolved signature type | Cannot stub | `CDI-STUB-0001` | Fix the missing include/type |
| `IEmitDialect` unavailable (no compiler plugin) | Cannot render | `CDI-STUB-0003` + `CDI-PLUG-0007` | Install the compiler plugin |
| **Indirect call** | Emit a callback-shaped stub against the `FunctionPointerType` | `CDI-STUB-0004` | Driver injects the callback |
| **Weak symbol** | Stub it; warn that a real definition may win at link | `CDI-STUB-0005` | User decides link order/policy |
| Variadic function | Stub with limited fidelity; warn | `CDI-STUB-0006` | User may hand-write a stub |
| Struct-by-value with exotic packing | Use the **strategy's** offsets — never a naive layout | — | Correct by construction (ADR-010) |
| Symbol both stubbed and really linked | Link-time duplicate | `CDI-STUB-0005` + linker diagnostic | Policy: stub wins (isolation) or library wins |
| Test data changed | **No regeneration** — stub is data-parameterized | — | Fast iteration; artifact hash unchanged |

## Future Extension Points
- **New stub kind** (e.g. a variable stub, a partial mock): `Stub.stubKind` / `isPartialMock` **already exist** in the IDM.
- **Richer matchers/expectations** (argument matchers, call-order): `StubControlSurface` is the extension point — **no contract change**.
- **New compiler:** ships its own `IEmitDialect` — stubs are spelled correctly with **no change here** (ADR-001).
- **Hand-written stub override:** a user-supplied stub can satisfy a `Dependency` via the same `satisfiedBy` link.

## References
- **Architecture:** **`StubGeneration.md`**, `CompilerIntegration.md` (**`IEmitDialect`**: `RenderStubSignature`, `RenderIntrinsicStub`, `RenderInterruptShim`), `InterfaceAnalysis.md` (the stub boundary), `CompilerProfileUsage.md` (`intrinsic_functions.json` → Stub Generator).
- **IDM entities:** **`Stub`** (owns; `StubControlSurface`, `emitDialectTag`, `sourceArtifact`), `Dependency` (`satisfiedBy`), `TestEnvironment`, `FunctionPointerType`, `Struct`/`Union` (**layout from the strategy**), `Symbol`, `Diagnostic`.
- **Compiler Profile elements:** **`intrinsic_functions.json`** (prototype, `stubRequired`, **`replacementStrategy`**), `data_types.json` (`abi`), **`layout_rules.json`** (indirectly — via the layout already stored on `Struct`), `keywords.json`/`attributes.json` (qualifiers to reproduce), `runtime.md` (library boundary).
- **Engineering Decisions:** D-06 (layout strategy ≠ `IEmitDialect` — *spelling* vs *ABI truth* are different concerns), D-07 (never guess), §2 deferred **AR-24** (intrinsic emulation conformance).
- **ADR:** ADR-001, **ADR-010**, ADR-011, ADR-005.
