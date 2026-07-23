# Future Roadmap & Scalability Strategy

How CAN Do It grows — more compilers, C++, more targets, safety standards, scale — **without redesign**, because variance is isolated behind plugins + profiles and the core is deterministic and compiler-agnostic.

---

## 1. Scalability levers (already built into the architecture)

| Lever | Mechanism | Payoff |
|---|---|---|
| **New compiler** | add a Compiler plugin + Profile (KB) | no core change (Open/Closed) |
| **New target** | add a Target Launcher plugin | host → simulator → hardware → HIL |
| **New coverage** | add a Coverage provider | native or source-instrumented |
| **New report format** | add an Exporter | HTML/PDF/JUnit/Cobertura/standards packs |
| **New language (C++)** | add a front-end reusing AST/DB contracts | Interface/Generators extend, not rewrite |
| **Scale-out** | Workflow Engine + content-addressed artifacts | parallel/distributed builds & runs |
| **AI** | swap `IAiProvider`; stays optional | local or hosted, air-gap safe |

---

## 2. Compiler support rollout

Order suggested by market + reuse:
1. **TASKING** (done — KB exists, reference implementation).
2. **GCC / Clang** — native coverage (gcov/llvm-cov), rich intrinsics; validate the host-launcher path.
3. **IAR / TI / Keil / Green Hills** — vendor toolchains + simulators/debuggers; exercise the Emit-dialect + calling-convention surface.

Each is a plugin + a KB authored to the **same schema** as the TASKING KB (`CompilerProfiles/<Compiler>/*.json`). A **Profile Conformance Test Kit** (shared) validates every new KB against required fields and cross-references, and each `missing_information.md` becomes explicit `ProfileCapabilities` gaps.

---

## 3. Language expansion: C++
- Reuse `IAstNode`/`IAstVisitor` with added node kinds (classes, templates, namespaces, overloads).
- Interface Analysis and Generators gain incremental handling (name mangling via the compiler plugin's Emit dialect; overload resolution already contemplated in the parser hook points).
- DB model extends with class/method/template entities; downstream reporting is unchanged.

---

## 4. Standards & quality plugins
- **MISRA / CERT** as `IStaticAnalysisPlugin`s feeding diagnostics + a report pack — deterministic, offline, no core change.
- **ISO 26262 / DO-178C** as `IStandardsPack` exporters producing traceability/qualification evidence from the neutral `ReportModel`. Because AI is never in the evidence chain, qualification artifacts stay AI-free.
- **AUTOSAR** support (RTE/component test harnessing, ARXML import as a Project Scanner source) as a Scanner/Importer plugin + generator profiles.

---

## 5. Scale & performance
- **Incremental everything** — the DB impact graph (`ProjectDatabase.md §6`) keeps edit-build-test loops proportional to the change, not the project.
- **Content-addressed artifacts** — build/coverage caching keyed by (source hash, profile version, options) enables cache reuse across machines/CI.
- **Distributed execution** — the Workflow Engine can shard builds/runs across a farm; the neutral result protocol + `RemoteAgent` launcher make HIL/CI farms first-class.
- **Determinism as a feature** — reproducible artifacts enable safe caching and trustworthy CI gating.

---

## 6. Extension-point summary (the public "surface for growth")

```
ICompilerPlugin   → new compilers            IExporter            → new report formats
ITargetLauncher   → new run targets          IStaticAnalysisPlugin→ MISRA/CERT (future)
ICoverageProvider → new coverage strategies  IStandardsPack       → 26262/DO-178C/AUTOSAR (future)
IAiProvider       → new/optional AI backends  IProjectImporter     → new project formats (ARXML, CMake, …)
```

Every arrow is an **Open/Closed** extension: add an implementation, register it via the Plugin Host, ship — **no modification** to the deterministic core, the parser, or the data model.

---

## 7. Guardrails to preserve as the system grows
- Keep the **forbidden edges** (`ModuleDependency.md §3`) enforced by architecture tests as new modules land.
- Keep the **parser compiler-blind** — resist the temptation to special-case a compiler in code; push it into the Profile.
- Keep **AI optional and out of the evidence chain** — every new feature must work with `ai.enabled=false`.
- Keep **one KB schema** across compilers — divergence there would leak compiler-specificity upward.
