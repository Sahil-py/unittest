# Execution Backend Contract (M17)

**Status: FROZEN.** Every execution backend — Host MSVC, Host GCC, TASKING, simulator, hardware
ECU, Docker, CI — MUST satisfy this contract. Backends are replaceable plugins behind
`cdi::testmodel::IExecutionBackend`. Nothing above this seam may branch on a concrete backend type;
the engine discovers capabilities instead.

## The one job of a backend
```
Build  ->  Execute  ->  Return evidence
```
A backend receives a **self-contained harness source string** (already rendered from the canonical
`TestProject`) and returns a structured `ExecutionResult`. That is all it does.

## What a backend MUST NOT know about
A backend is strictly below the engine and may not reference, include, or depend on:
Requirement Registry · Test Strategy · Reporting · Coverage *calculations* · Oracle *implementation*
· Parser · Semantic Analysis · `TestProject`/`TestCase` semantics.

It only sees: a harness string in, an `ExecutionResult` out. The header
`testmodel/execution_backend.h` includes `<string>` only — this is enforced by construction.

Consequences:
- The backend does **not** parse `CDI_COV`/`CDI_REC` lines into coverage/oracle *meaning*; it returns
  raw stdout. Coverage roll-up (M16) and oracle comparison (M11) happen ABOVE the backend, from the
  same stdout regardless of which backend produced it. This is exactly why the evidence is identical
  across backends.

## Input

| Input | Type | Meaning |
|---|---|---|
| Harness source | `std::string` | The single-file, host-compatible C harness rendered from the `TestProject`. Backend-independent — never regenerated per backend. |
| Execution configuration | `ExecutionConfig` | Per-run policy: `timeout_ms`, `max_retries`, `working_dir`, `capture_stderr`. Not backend-specific. |
| Backend configuration | `BackendConfig` | Backend-specific: `compiler_path`, `extra_flags`, `vcvars_path`. Supplied at construction/registration. |

The canonical `TestProject` is **never** an input to a backend. The harness string is the only test
payload, which is what keeps switching backends a matter of *configuration, never regeneration*.

## Output

`ExecutionResult` (fields added additively to the M10b struct; existing fields unchanged):

| Field | Meaning |
|---|---|
| `status` | `ExecStatus`: Ok / BuildFailure / ExecutionFailure / Crash / Timeout / Unavailable / InvalidConfiguration |
| `available` | Toolchain reachable at run time |
| `compiled` | Build succeeded |
| `ran` | Harness executed and emitted its `CDI_TESTS` summary |
| `exit_code` | Process exit code |
| `total_tests` / `passed_tests` | Parsed from the harness `CDI_TESTS total=N passed=M` line |
| `stdout_text` | Raw stdout (carries `CDI_TESTS`, `CDI_TEST`, `CDI_REC`, `CDI_COV`, `CDI_RESULT`) |
| `stderr_text` | Raw stderr (diagnostics) |
| `compile_log` | Build log |
| `error_detail` | Human-readable reason when `status != Ok` |
| `backend_id` | Which backend produced this result |
| `cancelled` | The run was cancelled before/So it did not complete |
| `duration_ms` | Wall time the manager measured for the attempt |

**Evidence produced (all derived ABOVE the backend, from `stdout_text`):**
- **ExecutionRecord(s):** the Oracle (M11) writes one per test (`backend`, `run_id`, `result`,
  `is_regression`, `metadata`) — the backend supplies the raw output, not the record.
- **Logs / Diagnostics:** `stdout_text`, `stderr_text`, `compile_log`, `error_detail`,
  `BackendDescriptor.diagnostics`.
- **Coverage evidence:** raw `CDI_COV` lines in stdout; parsed/rolled-up by Coverage (M13/M16).
- **Oracle evidence:** raw `CDI_TEST`/`CDI_REC`/`CDI_RESULT` lines in stdout; compared by Oracle (M11).

Because the backend returns only raw output, two backends that run the same harness yield the same
oracle and coverage evidence by construction.

## Error model
A backend never throws across the seam and never fakes success. Every failure is a `status` plus
`error_detail`:

| `ExecStatus` | When |
|---|---|
| `Ok` | Built and ran; `CDI_TESTS` present |
| `BuildFailure` | Compilation failed (`compile_log` has detail) |
| `ExecutionFailure` | Built but the harness did not run to a valid summary |
| `Crash` | Process terminated abnormally (non-zero/signal, no clean summary) |
| `Timeout` | Exceeded `timeout_ms` (see Timeout handling) |
| `Unavailable` | Toolchain/compiler/license not present or not validated |
| `InvalidConfiguration` | `BackendConfig`/`ExecutionConfig` is inconsistent (e.g. missing compiler path) |

**Golden rule:** a backend that cannot legitimately run (e.g. TASKING with no licensed `ctc.exe`)
returns `Unavailable` with a diagnostic. It does **not** return `Ok`, does **not** fabricate output,
and does **not** bypass licensing.

## Cancellation model
Callers pass an optional `CancellationToken` (thread-safe flag). The manager checks it **before each
attempt** and between retries; a cancelled run returns `cancelled = true`, `ran = false`, and is not
retried. Backends that support in-flight process control may also observe the token during a run;
synchronous backends (Host/GCC via a child process) honor cancellation at attempt boundaries. No
partial evidence is reported as success.

## Timeout handling
`ExecutionConfig.timeout_ms` (0 = none) bounds a single attempt. The manager measures `duration_ms`
for every attempt. A backend that advertises the `timeout` capability enforces it preemptively (kills
the child); a backend that does not runs to completion and the manager records the elapsed time and
marks `status = Timeout` if it exceeded the budget (post-hoc). Preemptive kill for the synchronous
Host/GCC backends is a documented future increment; the contract and plumbing exist today.

## Logging model
- **Per attempt:** `stdout_text`, `stderr_text`, `compile_log` on the `ExecutionResult`.
- **Per backend:** `BackendDescriptor.diagnostics` (why unavailable, discovered version/path).
- **Per manager run:** an ordered diagnostics log (`BackendManager::log()`) recording discovery,
  selection, each attempt, retries, and final status — for reproducible triage.

## Capability model
Backends advertise capabilities; the engine **discovers** them instead of using compiler-specific
`if` statements.

```
struct BackendCapabilities { bool build; bool execute; bool oracle; bool coverage; };
```
Plus discovery metadata via `BackendDescriptor { id, name, version, available, capabilities,
diagnostics }`. Selection is by id or by *required capabilities* (e.g. "give me an available backend
that can build+execute+coverage").

Meaning of each capability:
- **build** — can compile the harness from source.
- **execute** — can run a built harness and capture stdout/stderr/exit.
- **oracle** — can produce oracle evidence (assertions run and report). Any executing backend can, but
  the flag lets a backend declare it is trusted for oracle verdicts on this platform.
- **coverage** — the harness's plain-C coverage probes survive its build (they are ISO C, so they do).

A simulator or hardware backend may advertise only `execute` (it runs a prebuilt image); a
build-only cross-compiler may advertise only `build`. The manager routes accordingly.

## The interface (frozen surface)
```cpp
class IExecutionBackend {
public:
    virtual ~IExecutionBackend() = default;
    virtual std::string          id() const = 0;            // "host-msvc", "gcc", "tasking-ctc", ...
    virtual bool                 available() const = 0;     // toolchain reachable NOW
    virtual ExecutionResult      run(const std::string& harness_source) = 0;   // Build->Execute->evidence
    // Discovery (default implementations provided; backends override):
    virtual std::string          name() const;              // human label
    virtual std::string          version() const;           // discovered toolchain version
    virtual BackendCapabilities  capabilities() const;      // advertised capabilities
    virtual std::string          diagnostics() const;       // why unavailable / discovery notes
};
```
`run()` is the frozen core (unchanged since M10b, so Oracle/Coverage/Selection/Expansion keep
working). The discovery methods are additive with defaults, so pre-existing backends compile
unchanged.

## Compliance checklist (every future backend)
1. Implements `id`, `available`, `run`; overrides `name`/`version`/`capabilities`/`diagnostics`.
2. Returns a structured `ExecutionResult` with an accurate `status`; never throws across the seam.
3. Returns `Unavailable`/`InvalidConfiguration` instead of faking when it cannot run.
4. References nothing above the seam (no Strategy/Oracle/Reporting/Coverage-calc/Parser/Semantic).
5. Emits raw stdout untouched so oracle/coverage evidence is backend-independent.
6. Honors the cancellation token at attempt boundaries; records `duration_ms`.
