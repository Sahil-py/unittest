# M18A - Landing Page ↔ Engine Integration

M18A connects the existing CanDoIt landing page (the WinForms **Start Center**) to the completed
native engine through the **Public Engine API**, and turns the Unit Testing entry into the **gateway**
into the engine. It displays real engine information and provides project **create / open** entry
points. It deliberately does **not** integrate the parser, test generation, execution, coverage, or
reporting — that is the later full-M18 workflow. The goal is to validate the UI↔engine architecture
before building the workflow on it.

## The path (existing UI reused, not redesigned)
```
Start Center  ->  Tools tile  ->  Unit Test tile  ->  Engine Gateway  ->  [Enter Workspace] classic UnitTestForm
                                   (OpenInline "UnitTestHome")   (real engine info + New/Open)
```
The only landing-page changes are: route the Unit Test tile + "Unit Testing" nav item to the new
gateway (`UnitTestHome`), a cached `EngineGatewayForm` in `Form1.CreateFeatureForm`, and a one-line
hook so the gateway can hand off into the pre-existing workspace. Nothing in the existing forms was
redesigned.

## Public Engine API (the ABI facade, minor 1.0 → 1.1, additive)
Exposed from `Engine.dll` (`native/include/candoit_abi.h`), all additive — an old consumer keeps
working; the version handshake refuses an engine that is too old to have these functions.

| Function | Purpose |
|---|---|
| `cdi_engine_get_info` | readiness, engine version, ABI, profile/backend counts |
| `cdi_engine_get_profile(index)` | a compiler profile (id + name) |
| `cdi_engine_get_backend(index)` | an execution backend (id, name, version, availability, capability bits) |
| `cdi_project_create(name, source)` | new project handle (entry point only — no parsing/generation) |
| `cdi_project_open(path)` | open a persisted `.json` project (deserialise only) |
| `cdi_project_get_info` | project summary (name, source, case/requirement counts, schema) |
| `cdi_project_close` | release the project handle |

Design follows the frozen ABI rules: **opaque handles for lifetimes** (`cdi_engine`, new
`cdi_project`), **size-prefixed POD structs** with **inline fixed char arrays** (no pointers inside),
and **indexed getters** for the small profile/backend lists (no per-entity handles). The ABI file
stays a thin boundary; the real enumeration lives in `Engine/src/engine_facade.cpp`, which uses the
actual **Profile** module (compiler profiles) and **Execution** module (M17 backends) and **TestModel**
(projects). Backend discovery (which probes toolchains) runs once, lazily, and is cached.

## Managed interop (what the UI calls)
`CanDoIt.Engine.Interop` was extended with the raw P/Invoke surface (`NativeMethods` + POD structs
matching the ABI) and a safe, typed façade on `CandoItEngine`:
`GetInfo()`, `GetCompilerProfiles()`, `GetExecutionBackends()`, `CreateProject()`, `OpenProject()`,
plus `EngineProject` (an `IDisposable` handle) and DTOs (`EngineInfo`, `CompilerProfile`,
`ExecutionBackend`, `ProjectInfo`). No pointer or status code escapes the interop assembly.

## What the gateway shows (all real, from the engine)
- **Readiness** badge + **engine version** + **ABI**.
- **Compiler profiles**: `standard-c`, `tasking/tc1.8`.
- **Execution backends** with availability + capabilities: `host-msvc` (build/execute/oracle/coverage),
  `gcc` = tricore-elf-gcc (build/coverage), `tasking-ctc` (unavailable — license-gated M12).
- **New Project / Open Project** buttons calling the create/open entry points, then a project summary.

## Verification
1. **Native ABI** — `test_m18_abi.cpp` in the engine test suite: **all 3120 tests pass**. It exercises
   the exported functions exactly as the interop does, asserting real data (2 profiles, 3 backends
   with correct capability bitmasks, create → named project, open → a persisted project's real counts),
   and that bad args/handles/indexes return structured statuses, not crashes.
2. **Managed ↔ native** — `managed/EngineGatewayCheck` is a small console harness that drives the
   *same interop the UI uses* against the freshly built `Engine.dll`. Its output:
   ```
   ABI reported by Engine.dll : 1.1  (compatible: True)
   Engine ready               : True
   Engine version             : 0.1.0 (release)   ABI 1.1   Profiles/Backends 2/3
   Compiler profiles:  standard-c ; tasking/tc1.8
   Execution backends: host-msvc [Build,Execute,Oracle,Coverage] ; gcc [Build,Coverage] ; tasking-ctc (unavailable)
   Project entry points: create -> 'Steering_Angle_Sensor' ; open -> 'Opened_Project' (2 cases, 1 requirement)
   OK: the UI managed layer communicated with the native engine.
   ```
3. **Landing page** — the WinForms app (`can_do_it.sln`) **compiles** with the gateway wired in; the
   native build drops `Engine.dll` next to the app so P/Invoke resolves at runtime. (Launching the
   desktop GUI is a manual step; the UI↔engine communication itself is verified by (1) and (2).)

## Persisted-schema impact
**None.** The ABI structs are transient marshaling, not persisted `TestProject` fields; `open` reuses
the existing TestModel serialization. `DataDictionary.md` is unchanged.

## Is the Engine API sufficient for the future screens?
**Yes — additively, without a breaking change.** The two ABI shapes chosen here are exactly the ones
the rest of M18 needs:
- The **opaque `cdi_project` handle** is the anchor every future screen populates: Import/Analyze will
  attach parsed functions to it, Generate will attach test cases, Run will attach results, Coverage and
  Reports will read them back — each as **new minor-versioned functions** on the same handle, never a
  reshape of what exists.
- The **size-prefixed struct + indexed-getter** pattern already carries lists (profiles, backends) and
  will carry functions, test cases, results, and coverage rows the same way; for the large model data
  (per the ABI's own rule) a single flat buffer addressed by EntityId is the growth path, not
  per-entity handles.
- Readiness/handshake, structured status codes, and the exception firewall are in place, so every new
  entry point inherits the same safety.

The gateway therefore validates the architecture end to end: the landing page reaches the engine, reads
real capabilities, and establishes a project — the foundation the Import → … → Reports screens will
extend in the next M18 phases.
