# Contract: IDriverGenerator

| | |
|---|---|
| **Architecture module** | Driver Generator (**unchanged**) |
| **Layer** | L3 |
| **Binds to** | Architecture v1.1 `DriverGeneration.md`, `CompilerIntegration.md` (`IEmitDialect`, `CallingConventionPlan`); IDM v1.1 `Driver.md` |
| **Key ADRs** | ADR-001, **ADR-010** (layout via strategy — critical for marshaling), ADR-011 |

---

## 1. Purpose
Generate the **test harness** that actually runs a UUT: arrange inputs, invoke the entry point, capture outputs, program stubs, hook the coverage runtime, and emit results through the neutral result protocol. Like the Stub Generator, it produces a neutral **`Driver` model** plus a **generated source artifact** rendered by the plugin's `IEmitDialect`.

> **The performance-critical design rule (IDM `Driver.md`): the driver is *data-parameterized*.** New test vectors must **not** require regeneration. The driver reads `TestCase` data at run time. Regeneration happens only when the **interface or stub set** changes.

## 2. Responsibilities
- Build the **input binding plan** (how each `In`/`InOut` parameter and input global is set per case) and the **output capture plan** (return value, `Out`/`InOut` params, written globals), with **compare rules** (exact, struct member-wise, array, float tolerance).
- **Marshal correctly for the target ABI** — using `CompilerProfile.abi` and the **strategy-computed struct layout** (ADR-010). Offsets must match the target compiler **exactly**, or on-target comparisons read the wrong bytes.
- Obtain the **`CallingConventionPlan`** from `IEmitDialect.PlanCall` for on-target invocation.
- **Program stubs** per test case (wire `Stub.controlSurface` to the case's `stubProgramming`).
- Embed **coverage hooks** when the build config requests coverage.
- Emit results via the **neutral result protocol** (`Stdout` / `MemorySection` / `Socket` / `DebuggerProbe`) that `ITestRunner` decodes.
- Render the driver source via `IEmitDialect`; store as an `ArtifactRef`.

## 3. Non-Responsibilities
- **Does not author test cases** (user/AI-accepted) — it consumes them as **data at run time**.
- **Does not spell compiler-specific syntax itself** — `IEmitDialect` does.
- **Does not compute layout** (ADR-010) — it *reads* the strategy's result.
- **Does not compile, link, or run** (`ICompilerAdapter`, `ILinkerAdapter`, `ITestRunner`).
- **Does not decide coverage instrumentation** — it *hosts the hooks* the Coverage Engine specifies.
- **Does not embed test vectors into generated code** (that would force regeneration per data change).

## 4. Consumes
| Entity | Notes |
|---|---|
| `TestEnvironment` | `inputs`, `outputs`, `unitUnderTest`, `stubs`, `buildConfig` |
| `Function`, `Parameter` | Entry signature, directions |
| `Variable` | Input/output globals |
| `Type`, `Struct`, `Union`, `ArrayType` | **Layout already computed by `ILayoutStrategy`** |
| `Stub` | Stubs to program |
| `CompilerProfile` | **`abi`** (marshaling), `keywords`/`attributes` (e.g. exposing an ISR as a callable shim) |
| `IEmitDialect` | **Plugin** — spelling + `PlanCall` (`CallingConventionPlan`) |
| `BuildConfiguration` | `capabilities.coverage`, `targetKind` |

## 5. Produces
| Entity | Notes |
|---|---|
| **`Driver`** | Neutral model: `entryPoints`, `inputBindingPlan`, `outputCapturePlan`, `stubBindings`, `callConventionPlan`, `resultProtocol`, `coverageHooks`, `sourceArtifact` |
| `ArtifactRef` | Generated driver source |
| `Diagnostic` | Category `Generation` |

## 6. Public Operations

### `GenerateDriver`
- **Purpose:** Produce the harness for an environment.
- **Inputs:** `DriverRequest { environmentRef, profileRef, emitDialect, coverageRequirements?, resultProtocol, revision, cancellation }`
- **Outputs:** `DriverResult { driver: Driver, artifact: ArtifactRef, diagnostics[] }`
- **Errors:** `InterfaceIncomplete` (Error), `UnmarshalableType` (Error), `EmitFailed` (Error), `NoCallingConventionPlan` (Error — required when `targetKind ≠ Host`)
- **Preconditions:** Environment `Analyzed`; **all stubs generated**; layouts computed.
- **Postconditions:** `inputBindingPlan`/`outputCapturePlan` **cover every** environment input/output (IDM validation). **No test vectors are embedded** — the driver reads `TestCase` data at run time. `callConventionPlan` present when the target is not the host.

### `RegenerateIfStale`
- **Purpose:** Regenerate only on interface/stub-set change.
- **Inputs:** `{ environmentRef, changedEntities[], revision }`
- **Outputs:** `{ regenerated: bool, driver: Driver }`
- **Errors:** as above.
- **Postconditions:** **Adding/editing/removing a `TestCase` must NOT regenerate the driver** (the key performance property). Only signature/interface/stub changes do.

### `PlanMarshaling`
- **Purpose:** Compute how a value of a given type is laid out/passed for this target.
- **Inputs:** `{ typeRef, profileRef, emitDialect }`
- **Outputs:** `MarshalPlan { layout, passingMode, compareRule }`
- **Errors:** `UnmarshalableType` (Error)
- **Postconditions:** Uses the **strategy-computed layout** (ADR-010) and `abi` — **never a naive/assumed layout**. A type that cannot be marshaled is an **explicit error**, never a silent memcpy.

## 7. Dependencies
- `IInterfaceAnalyzer` (`TestEnvironment` + interface)
- `IStubGenerator` (`Stub`s to bind)
- `IProjectKnowledgeModel`
- `ICompilerProfileManager` (`abi`)
- **`IEmitDialect`** (plugin: spelling, `PlanCall`)
- `ICoverageProvider` (**coverage hook requirements only** — not the decoding)
- **`IGraphTraversal`** (walking struct/array type graphs for marshaling — ADR-011)
- Artifact Store · `IDiagnosticService`

## 8. Forbidden Dependencies
`IProjectScanner` · `ILexer` · `IParser` · `ISemanticResolver` · `ITestRunner` *(the runner runs what this produces; no back-edge)* · `IReportGenerator` · **`IAIProvider`**.
**Forbidden in source:** compiler-specific syntax (belongs to `IEmitDialect`); layout arithmetic (ADR-010); **embedding test data into generated code**.

## 9. Thread Safety Requirements
- Drivers for different environments generate **in parallel**.
- `IEmitDialect`, `CompilerProfile`, and layout results are immutable/shared.
- Content-addressed artifact writes are idempotent.

## 10. Determinism Requirements
- Same environment + same profile + same dialect ⇒ **byte-identical driver source** ⇒ identical artifact hash (D1).
- **No timestamps, absolute paths, hostnames, or generation counters** in generated code (a classic D1 leak).
- Input/output binding order is **stable** (parameters by index; globals sorted by `EntityId`) — this order *is* the on-wire data layout, so instability would silently corrupt result decoding.
- ⚠️ **Float compare tolerances** and any emitted float literals must use the canonical numeric form (**deferred AR-10** — escalate rather than inventing a float format).

## 11. Diagnostics Produced
| Code | Severity | Category | When |
|---|---|---|---|
| `CDI-DRV-0001` | Error | Generation | Interface incomplete (unsatisfied dependency / missing stub) |
| `CDI-DRV-0002` | Error | Generation | Type cannot be marshaled |
| `CDI-DRV-0003` | Error | Generation | `IEmitDialect` render failed |
| `CDI-DRV-0004` | Error | Generation | No `CallingConventionPlan` for a non-host target |
| `CDI-DRV-0005` | Warning | Generation | Union output compared byte-wise (active member undefined) |
| `CDI-DRV-0006` | Warning | Generation | Float output compared with a default tolerance |
| `CDI-DRV-0007` | Warning | Generation | UUT is an ISR/trap — invoked via an `IEmitDialect` shim |
| `CDI-DRV-0008` | Warning | Generation | Coverage requested but no provider registered — hooks omitted |

## 12. Performance Expectations
- Generation: target **< 200 ms** per environment.
- **The critical property:** adding 1,000 test cases ⇒ **zero** regeneration and **zero** recompilation. Data-parameterization is what makes test iteration fast.
- Content-addressed: an unchanged interface ⇒ identical hash ⇒ skip rebuild.

## 13. Definition of Done
- Acceptance Criteria pass.
- **Fixtures:** scalar in/out; pointer out-param; **struct by value with exotic packing** (offsets must match the strategy exactly); array; union; float with tolerance; global in/out; a stubbed callee programmed per case; an ISR UUT invoked via a shim.
- **Data-parameterization test:** adding a test case ⇒ **driver artifact hash unchanged**.
- **Architecture test:** no compiler syntax; no layout arithmetic; no embedded test data.
- **Determinism test:** byte-identical driver source across runs/OSes.
- **On-target test:** a driver built for the real target marshals a packed struct correctly (the payoff of ADR-010).

---

## Data Ownership Statement
| | |
|---|---|
| **Consumes** | `TestEnvironment`, `Function`, `Parameter`, `Variable`, `Type`/`Struct`/`Union`/`ArrayType` (**layout from the strategy**), `Stub`, `BuildConfiguration`, `CompilerProfile` (`abi`), `IEmitDialect` |
| **Produces** | **`Driver`** (neutral model), the driver **source artifact**, `Diagnostic` (category `Generation`) |
| **Never Modifies** | `TestEnvironment`; `Stub` (it *binds* them); layouts (read-only); `TestCase` (**read at run time as data — never rewritten**) |
| **Never Owns** | `Stub` (Stub Generator), `TestCase` (authoring), `TestExecution` (Test Executor), `CoverageResult` (Coverage Engine), the *spelling* (`IEmitDialect`) |
| **Never Depends On** | `ITestRunner`, `IReportGenerator`, L2 modules, **AI** |

## Acceptance Criteria
- ✓ Arranges inputs, invokes the UUT, captures outputs (return, out-params, written globals)
- ✓ **Marshals using the strategy-computed layout** — struct offsets match the target compiler exactly (**ADR-010**)
- ✓ Obtains `CallingConventionPlan` from `IEmitDialect` for on-target runs
- ✓ Programs stubs per test case
- ✓ Embeds coverage hooks when requested
- ✓ Emits results via the neutral result protocol
- ✓ **Data-parameterized: adding test cases requires NO regeneration and NO recompile**
- ✓ Spelling comes exclusively from `IEmitDialect` — **no compiler syntax in this module**
- ✓ Compare rules per output (exact / member-wise / array / float tolerance)
- ✓ Deterministic (byte-identical ⇒ stable hash) · Thread safe

## Failure Scenarios
| Scenario | Expected behaviour | Diagnostics | Recovery |
|---|---|---|---|
| Unsatisfied dependency / missing stub | **Refuse to generate** | `CDI-DRV-0001` | Generate stubs first (`ValidateReadyToBuild`) |
| **Packed/bit-field struct in the interface** | Marshal via the **strategy's** offsets | — | Correct by construction. A naive layout here = false pass/fail on target |
| Type cannot be marshaled (opaque/incomplete) | **Error — never a blind memcpy** | `CDI-DRV-0002` | User provides a compare rule or excludes the output |
| Union output | Compare byte-wise; warn (active member undefined) | `CDI-DRV-0005` | User names a member explicitly |
| Float output | Default tolerance; warn | `CDI-DRV-0006` | User sets an explicit tolerance |
| **UUT is an ISR/trap** | Invoke via an `IEmitDialect` shim (exposing it as a plain function) | `CDI-DRV-0007` | Profile-driven; **no core change** |
| Non-host target, no calling-convention plan | **Refuse** | `CDI-DRV-0004` | Compiler plugin must supply `PlanCall` |
| Coverage requested, no provider | Omit hooks; warn clearly | `CDI-DRV-0008` | Install a coverage plugin — **never silently report 0 % as if measured** |
| **1,000 test cases added** | **No regeneration** | — | Fast iteration (the data-parameterization payoff) |

## Future Extension Points
- **New result protocol** (e.g. RTT, semihosting): additive `Driver.resultProtocol` enum + a launcher that decodes it.
- **New compare rule** (custom comparator, epsilon per field): `outputCapturePlan`'s `CompareRule` is the extension point.
- **New target kind** (simulator/hardware/remote): `CallingConventionPlan` + launcher plugin; **no contract change**.
- **Parameterized/data-driven test expansion** (combinatorial vectors): all data-side — the driver already reads vectors at run time.

## References
- **Architecture:** **`DriverGeneration.md`**, `CompilerIntegration.md` (**`IEmitDialect`**: `PlanCall` → `CallingConventionPlan`, `RenderInterruptShim`), `TestExecution.md` (the result protocol the runner decodes), `Coverage.md` (hook requirements).
- **IDM entities:** **`Driver`** (owns; `inputBindingPlan`, `outputCapturePlan`, `stubBindings`, `resultProtocol`, `coverageHooks`; *"data tables are **not** embedded here — they come from `TestCase`s at run time"*), `TestEnvironment`, `Stub`, `TestCase`, `Parameter`, `Struct`/`Union` (**strategy layout**), `Diagnostic`.
- **Compiler Profile elements:** **`data_types.json`** (`abi` — sizes/alignment/endianness for marshaling), **`layout_rules.json`** (indirectly, via stored layout), `keywords.json`/`attributes.json` (ISR/qualifier handling), `runtime.md` (startup/CRT expectations).
- **Engineering Decisions:** D-06/D-07 (layout strategy; never guess), §2 deferred **AR-10** (float canonicalization — do not invent a float format).
- **ADR:** ADR-001, **ADR-010**, ADR-011, ADR-005.
