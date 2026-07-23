# Test Execution

Builds and runs the generated harness on a **target**, feeds vectors, and captures results. Split into the **Build/Toolchain Orchestrator** ("Compiler Manager") and the **Test Executor**, with the actual run delegated to a pluggable **Target Launcher**. Deterministic. **Never uses AI.**

---

## 1. Two responsibilities, two modules

```
sources(UUT+stubs+driver) ─▶ Build Orchestrator ─▶ BuildArtifact(exe+map) ─▶ Test Executor ─▶ ExecutionResult[]
                                │ IToolchainAdapter (plugin)                     │ ITargetLauncher (plugin)
                                │ + Profile.Flags/Toolchain                      │ host / simulator / hardware
```

### Build Orchestrator (M13)
- Turns compiler-neutral **capabilities** into a build via `IToolchainAdapter` (see `CompilerIntegration.md §4`).
- Injects **coverage instrumentation** intent (native compiler coverage or CAN Do It source instrumentation — see `Coverage.md`).
- Produces a `BuildArtifact` (executable + map + normalized diagnostics) in the Artifact Store.

### Test Executor (M14)
- Loads vectors, drives the executable through a `ITargetLauncher`, captures the **neutral result protocol** emitted by the driver, decodes actual vs expected, and records `ExecutionResult[]` + the raw coverage stream ref.

---

## 2. Target Launcher plugin family (where execution variety lives)

```csharp
interface ITargetLauncher : IPlugin {
    TargetKind Kind { get; }                 // HostProcess | Simulator | Hardware/Debugger | RemoteAgent
    LaunchSession Start(BuildArtifact exe, LaunchOptions o);
    RunResult Run(LaunchSession s, TestVectorBatch vectors);   // feed vectors, collect result protocol
    CoverageStream ReadCoverage(LaunchSession s);
    void Dispose(LaunchSession s);
}
```

| Launcher | Use | Notes |
|---|---|---|
| **HostProcess** | fast host-compiled unit tests (GCC/Clang/MSVC build of the harness) | default; no hardware; requires intrinsic emulation from the Profile |
| **Simulator** | instruction-set simulator for the real target (e.g. TriCore ISS) | cycle/behavior fidelity without hardware |
| **Hardware/Debugger** | on-target via debug probe (GDB/JTAG, vendor debugger) | true ABI, real peripherals |
| **RemoteAgent** | HIL/CI farm | network-detached execution |

The Executor is **launcher-agnostic**: it speaks only the neutral result protocol + `CoverageStream`. Adding a target = adding a launcher plugin.

---

## 3. Public APIs (L0)

```csharp
interface IBuildOrchestrator {
    BuildArtifact Build(BuildRequest req, ICompilerProfile profile, IToolchainAdapter adapter);
}
interface ITestExecutor {
    IReadOnlyList<ExecutionResult> Execute(BuildArtifact exe, TestSuite suite, ITargetLauncher launcher, ExecOptions o);
}
record ExecutionResult(TestCaseId Case, RunStatus Status, ValueMap Actuals,
                       ValueMap Expected, ArtifactRef Logs, ArtifactRef CoverageRaw, RevisionId Revision);
```

## 4. Result protocol (driver ⇄ executor)
- The driver writes a **structured, framed result stream** (per-test: id, status, captured values, timing, stub-expectation outcomes) over a transport the launcher exposes (stdout/FSS, memory section read by the debugger, or a socket for remote).
- The protocol is **compiler- and launcher-neutral**, so the same Executor decodes host, simulator, and hardware runs identically.

## 5. Determinism & isolation
- **TE1** Given fixed vectors + fixed target + fixed build, results are reproducible; runs are revision-pinned in the DB (Invariant D1).
- **TE2** No AI anywhere in build or execution. AI cannot generate compiler/linker commands (that's the Toolchain Adapter's job) nor influence pass/fail.
- **TE3** Build capabilities are neutral; only the adapter+profile know flags.
- **TE4** Timeouts, crash capture, and sandboxing are launcher responsibilities; a crashing UUT yields a `RunStatus.Crashed` result, never a pipeline abort.
