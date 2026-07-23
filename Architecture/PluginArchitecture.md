# Plugin Architecture

Everything variable is a **plugin**: compilers, coverage engines, exporters, target launchers, AI providers, and future MISRA/AUTOSAR packs. Plugins implement **L0 contracts**, are discovered and injected by the **Plugin Host**, and never depend on each other.

---

## 1. Plugin families & extension points

| Family | Contract | Adds | Examples |
|---|---|---|---|
| **Compiler** | `ICompilerPlugin` (`ICompilerProfile`+`IToolchainAdapter`+`ICompilerDetector`+`IEmitDialect`) | a supported compiler | TASKING, GCC, Clang, MSVC, IAR, TI, GHS, Keil |
| **Target Launcher** | `ITargetLauncher` | a way to run the executable | Host process, ISS/simulator, GDB/JTAG hardware, HIL agent |
| **Coverage** | `ICoverageProvider` | a coverage strategy/format | gcov-native, source-instrumentation, vendor |
| **Export** | `IExporter` | a report format | HTML, JSON, PDF, JUnit, Cobertura, CSV |
| **AI Provider** | `IAiProvider` | an AI backend (optional) | local model, hosted API, none |
| **Analysis (future)** | `IStaticAnalysisPlugin` | rule checkers | MISRA, CERT, custom |
| **Standards (future)** | `IStandardsPack` | traceability/report packs | ISO 26262, DO-178C, AUTOSAR |

Each family is an **independent extension point** (Interface Segregation): a coverage plugin need not know about compilers; an exporter need not know about launchers.

---

## 2. Plugin contract & lifecycle (L0)

```csharp
interface IPlugin {
    PluginManifest Manifest { get; }                 // id, version, family, capabilities, compat range
    void Initialize(IPluginContext context);         // receives config + service locator (read-only)
    HealthStatus Health();
    void Dispose();
}
interface IPluginHost {
    void Discover(IEnumerable<PluginSource> sources);      // dirs / packages / signed bundles
    ValidationReport Validate(PluginManifest m);           // schema + version + signature
    IReadOnlyList<T> Resolve<T>() where T : IPlugin;       // typed lookup by family
    void Register(IPlugin plugin);                         // into DI container
}
```

**Lifecycle:** discover → validate (schema, semver compatibility, optional signature) → load in an isolated context → register into DI → health-check → dispose. A bad plugin is quarantined, never crashes the host.

---

## 3. Discovery, isolation & versioning
- **Discovery:** scan plugin directories / signed package bundles / a manifest registry.
- **Isolation:** each plugin loads in its own load context (assembly/module boundary or subprocess for untrusted/native tools) so a faulty plugin cannot corrupt the core.
- **Versioning:** `PluginManifest` declares a **contract compatibility range**; the host refuses incompatible plugins with a clear error (no silent misbehavior).
- **Capability negotiation:** plugins advertise capabilities (e.g. coverage kinds, export formats, AI features); the core degrades gracefully when a capability is absent (ties into `ProfileCapabilities`/`missing_information.md`).

---

## 4. Injection & composition
The **Composition Root** (`ModuleDependency.md §7`) asks the Plugin Host to resolve the plugins the active project needs (its compiler, chosen launcher, coverage provider, exporters, and — only if enabled — an AI provider) and registers them **behind their interfaces** in the DI container. Domain modules receive interfaces; they never see plugin concretes.

```
PluginHost.Resolve<ICompilerPlugin>() ─▶ pick by ProfileRef ─▶ register ICompilerProfile / IToolchainAdapter / IEmitDialect
PluginHost.Resolve<ITargetLauncher>() ─▶ pick by target     ─▶ register ITargetLauncher
PluginHost.Resolve<ICoverageProvider>()─▶ pick by capability ─▶ register ICoverageProvider
PluginHost.Resolve<IExporter>()        ─▶ all requested      ─▶ register IExporter[]
PluginHost.Resolve<IAiProvider>()      ─▶ only if ai.enabled ─▶ register IAiProvider (optional)
```

---

## 5. Rules
- **PL1** Plugins depend on **L0 contracts only**; never on each other or on core internals.
- **PL2** The core depends on **contracts**, resolved via the host; no `new TaskingPlugin()` anywhere in the core.
- **PL3** Compiler variance = Compiler plugin (behavior) + Profile (data). Nothing else in the system carries a compiler name.
- **PL4** AI and Standards/MISRA plugins are **optional**; their absence must not break any core feature.
- **PL5** New capability = new plugin, **zero core change** (Open/Closed) — the central scalability lever (`FutureRoadmap.md`).
