# Contract: IPluginManager

| | |
|---|---|
| **Architecture module** | Plugin Host (**unchanged**) |
| **Layer** | L1 |
| **Binds to** | Architecture v1.1 `PluginArchitecture.md`, `CompilerIntegration.md` |
| **Key ADRs** | **ADR-005** (everything variable is a plugin), ADR-010 (`ILayoutStrategy`), ADR-004 (AI is a plugin, therefore removable) |

---

## 1. Purpose
Discover, validate, load, isolate, and serve every plugin. Plugins are how the product varies without the core changing: **compiler**, **layout strategy**, **target launcher**, **coverage provider**, **exporter**, **AI provider**, and future **MISRA/AUTOSAR** plugins. The Plugin Host is what makes the Open/Closed principle real (ADR-005).

## 2. Responsibilities
- Discover plugins; read each `PluginManifest` (id, kind, version, **contract compatibility range**, capabilities).
- **Validate** manifest + signature + contract-compat **before** loading. Reject incompatible plugins with a clear diagnostic.
- Load each plugin into an **isolated load context**; run untrusted/native plugins **out-of-process** where required.
- Maintain the **registries** the core resolves against: compiler plugins, `ILayoutStrategy` ids, launchers, coverage providers, exporters, AI providers.
- **Capability negotiation:** a consumer asks "who can do X?"; the host answers from declared capabilities, enabling **graceful degradation** when nobody can.
- **Quarantine** a faulting plugin: a plugin crash/hang **must never crash or hang the host**.

## 3. Non-Responsibilities
- **Does not implement any plugin's behavior** (no compiler logic, no coverage decoding, no AI calls).
- **Does not read the Compiler KB** — that is `ICompilerProfileManager` (though it *serves* plugin-supplied profiles to it).
- **Does not decide which** compiler/coverage/launcher a project uses (that is `ICompilerDetector` / configuration).
- **Does not own pipeline data.** It owns *registrations*, not entities.

## 4. Consumes
| Entity / input | Notes |
|---|---|
| Plugin binaries + `PluginManifest` | External; read-only |
| Contract version of the host (L0) | To evaluate compat ranges |

## 5. Produces
| Entity | Notes |
|---|---|
| *(registries — not IDM entities)* | Compiler plugins, layout strategies, launchers, coverage providers, exporters, AI providers |
| `Diagnostic` | Category `Plugin` |

## 6. Public Operations

### `Discover`
- **Purpose:** Enumerate candidate plugins and their manifests.
- **Inputs:** `DiscoverRequest { searchPaths[] }`
- **Outputs:** `PluginManifest[]` — sorted by `pluginId` (deterministic)
- **Errors:** `ManifestUnreadable` (Warning, per plugin)
- **Postconditions:** No plugin **code** has been executed yet. Discovery is inspection only.

### `Load`
- **Purpose:** Validate and activate a plugin in an isolated context.
- **Inputs:** `LoadRequest { pluginId, isolation: InProcess|OutOfProcess }`
- **Outputs:** `LoadResult { plugin: IPlugin, capabilities[], diagnostics[] }`
- **Errors:** `IncompatibleContract` (Error), `SignatureInvalid` (Error), `LoadFailed` (Error)
- **Preconditions:** Manifest validated; host contract version within the plugin's declared compat range.
- **Postconditions:** Plugin is registered in the relevant registry, or **not loaded at all** — never half-registered. A load failure **degrades** the product; it never aborts the host.

### `Resolve<T>`
- **Purpose:** Get the implementation(s) of a capability (e.g. `ILayoutStrategy` by id; `ICoverageProvider` by metric).
- **Inputs:** `ResolveRequest { capability, selector? }`
- **Outputs:** `T` or `T[]` (sorted deterministically)
- **Errors:** `NotRegistered` (caller decides severity — e.g. an unregistered layout strategy is **Fatal** to `ICompilerProfileManager`)
- **Postconditions:** Deterministic selection; never resolves by load order.

### `Unload`
- **Purpose:** Deactivate a plugin and release its context.
- **Inputs:** `pluginId`
- **Outputs:** `UnloadResult { diagnostics[] }`
- **Errors:** `UnloadFailed` (Warning)
- **Postconditions:** No stale registrations remain; in-flight work either completed or was cancelled cleanly.

### `Quarantine`
- **Purpose:** Isolate a plugin that crashed, hung, or violated its contract.
- **Inputs:** `QuarantineRequest { pluginId, reason }`
- **Outputs:** `QuarantineResult { diagnostics[] }`
- **Postconditions:** The plugin is deregistered; the host **remains alive**; dependent operations degrade with a diagnostic rather than failing silently.

## 7. Dependencies
- L0 Contracts (interface definitions + contract version)
- `IDiagnosticService`
- Process/assembly isolation facilities

## 8. Forbidden Dependencies
`IProjectScanner` · `ILexer` · `IParser` · `ISemanticResolver` · `IProjectKnowledgeModel` · `IInterfaceAnalyzer` · Generators · `ITestRunner` · `IReportGenerator`.
**The Plugin Host must not depend on any pipeline module** — pipeline modules depend on *it*. A dependency in the other direction would create the cycle the architecture forbids.

## 9. Thread Safety Requirements
- **Registries are read concurrently on hot paths** (every TU resolves a layout strategy / emit dialect) ⇒ reads must be **lock-free**; mutations (load/unload) are synchronized and publish atomically.
- A plugin's own thread-safety is declared in its manifest; the host **must honor** a `SingleThreaded` declaration by serializing calls to it, rather than assuming.
- Out-of-process plugins: one channel per invocation; no shared mutable state across invocations.

## 10. Determinism Requirements
- `Discover`/`Resolve` return **sorted, load-order-independent** results (D1). Shuffling plugin discovery order must not change any pipeline output.
- Plugin selection is by **declared capability + explicit selector**, never "first one that loaded".
- The active plugin set (id + version) is **recorded in the revision**, so a build is reproducible against the exact plugins that produced it.

## 11. Diagnostics Produced
| Code | Severity | Category | When |
|---|---|---|---|
| `CDI-PLUG-0001` | Warning | Plugin | Manifest unreadable/malformed; plugin skipped |
| `CDI-PLUG-0002` | Error | Plugin | Contract version incompatible with host |
| `CDI-PLUG-0003` | Error | Plugin | Signature/integrity check failed |
| `CDI-PLUG-0004` | Error | Plugin | Load failed |
| `CDI-PLUG-0005` | Error | Plugin | Plugin crashed → quarantined |
| `CDI-PLUG-0006` | Error | Plugin | Plugin exceeded its time budget → quarantined |
| `CDI-PLUG-0007` | Warning | Plugin | Capability requested but no provider registered (degrading) |
| `CDI-PLUG-0008` | Info | Plugin | Plugin loaded (id, version, capabilities — recorded for reproducibility) |

## 12. Performance Expectations
- Discovery+load at startup: **< 1 s** for a typical plugin set.
- `Resolve` on hot paths: **O(1)**, lock-free — called per TU / per record layout.
- Out-of-process call overhead must be amortized (reuse a channel; do not spawn per call).
- A hung plugin must be detected and quarantined within its declared timeout — **the host never blocks indefinitely**.

## 13. Definition of Done
- Acceptance Criteria pass.
- **AI-removal test (D2/L3):** unload the AI plugin ⇒ the entire deterministic pipeline still completes. This is the executable proof of ADR-004.
- Isolation test: a plugin that throws, crashes, or hangs is quarantined; the host survives and reports it.
- Determinism test: shuffle discovery order ⇒ identical registries and identical pipeline output.
- Compat test: a plugin declaring an out-of-range contract version is rejected with `CDI-PLUG-0002`, not loaded "hopefully".

---

## Data Ownership Statement
| | |
|---|---|
| **Consumes** | Plugin binaries, `PluginManifest`s, host contract version |
| **Produces** | Capability registries (compiler, layout, launcher, coverage, exporter, AI), `Diagnostic` (category `Plugin`) |
| **Never Modifies** | Any IDM entity; any plugin's internals; the Compiler KB |
| **Never Owns** | Any IDM entity. It owns *registrations*, not data. |
| **Never Depends On** | Any pipeline module (L2/L3/L4); the Project Database |

## Acceptance Criteria
- ✓ Discovers plugins and validates manifests **before executing any plugin code**
- ✓ Enforces contract-compatibility ranges; rejects incompatible plugins with a diagnostic
- ✓ Loads plugins into isolated contexts (in-process or out-of-process)
- ✓ Registers all six kinds: compiler, **layout strategy**, launcher, coverage, exporter, AI
- ✓ **A crashing/hanging plugin never crashes or hangs the host** — it is quarantined
- ✓ Capability negotiation enables **graceful degradation** when a provider is absent
- ✓ **Unloading the AI plugin leaves the product fully functional** (ADR-004)
- ✓ Deterministic: load order never affects results
- ✓ Thread safe: lock-free registry reads on hot paths
- ✓ Records the active plugin set in the revision for reproducibility

## Failure Scenarios
| Scenario | Expected behaviour | Diagnostics | Recovery |
|---|---|---|---|
| Plugin manifest malformed | Skip the plugin; continue | `CDI-PLUG-0001` | Product runs without it (degraded) |
| **Incompatible contract version** | **Refuse to load** — never "try anyway" | `CDI-PLUG-0002` | User updates the plugin or the host |
| Plugin crashes mid-operation | Quarantine; fail **that operation** with a diagnostic | `CDI-PLUG-0005` | Host alive; other plugins unaffected; user retries/reinstalls |
| Plugin hangs | Enforce timeout → quarantine | `CDI-PLUG-0006` | Host never blocks; operation reports failure honestly |
| Capability requested, none registered | Degrade gracefully (e.g. no MC-DC provider ⇒ MC-DC unavailable, clearly reported) | `CDI-PLUG-0007` | User installs a provider; **never silently produce a wrong result** |
| Layout strategy missing for a profile | Host reports `NotRegistered`; **`ICompilerProfileManager` escalates to Fatal** | `CDI-PLUG-0007` + `CDI-PROF-0003` | Install the compiler plugin. Never guess layout (D-07) |
| Two plugins claim the same capability+selector | Deterministic tie-break; warn | `CDI-PLUG-0007` | Explicit configuration resolves it |
| AI plugin absent or disabled | **Everything else works** | — | This is the *expected* offline mode, not a failure |

## Future Extension Points
- **New plugin kinds** (MISRA, AUTOSAR, requirements-traceability, new exporters) register through the same discovery/validation/registry mechanism. **No contract change.**
- **Out-of-process/sandboxed plugins** for untrusted third parties: already an isolation mode.
- **Plugin marketplace / versioned distribution:** manifest already carries id + version + compat range.
- **Hot reload** in development: `Unload` + `Load` already defined.
- *(Deferred, known)* **AR-19** — L0 interface evolution policy for external plugins, and per-invocation toolchain sandboxing. Escalate rather than improvising an ABI policy.

## References
- **Architecture:** `PluginArchitecture.md` (extension points, manifest, isolation, capability negotiation), `CompilerIntegration.md` (`ICompilerPlugin` bundling `Profile`/`Toolchain`/`Detector`/`Emit`/**`Layout`**), `AIIntegration.md` (AI as a removable plugin).
- **IDM entities:** `Diagnostic` (category `Plugin`). *(This module owns no IDM entity.)*
- **Compiler Profile elements:** plugin-supplied profiles are handed to `ICompilerProfileManager`; `layoutRules.strategy` ids are validated against this module's registry.
- **Engineering Decisions:** D-06 (`ILayoutStrategy` is a capability on the existing plugin, **not a new module**), D-08 (traversal is an L0 capability, likewise not a module).
- **ADR:** **ADR-005**, ADR-004, ADR-010, ADR-012 (AR-19 deferred).
