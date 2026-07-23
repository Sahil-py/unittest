# M17 Execution Platform

M17 turns "run a harness" into a **platform**: any execution backend (Host, GCC, TASKING, simulator,
hardware, Docker, CI) can execute the *same* canonical `TestProject`, selected by **capability** and
managed through one `BackendManager`. The `TestProject` stays completely backend-independent;
switching backends is **configuration, never test regeneration**. Backends are replaceable plugins
behind the frozen contract in `ExecutionBackendContract.md`.

Module: `native/Execution/` (new). The interface + Host backend live in `TestModel` (data contract,
migrated in place). Nothing above the seam was redesigned.

## Architecture (what sits where)
```
Oracle (M11) · Coverage (M13) · Selection (M15) · Reporting (M16)   <- consume raw stdout as evidence
        |
   BackendManager (M17)   register / discover / select / execute (retry, cancel, timeout, diagnostics)
        |  IExecutionBackend  (Build -> Execute -> return evidence)
   +----+--------------------+------------------------+
 HostMsvcBackend        GccBackend               TaskingBackend
 (build+exec+            (build [+exec if a       (skeleton; discovery +
  oracle+coverage)        host gcc]; coverage)     license detection; M12)
```
A backend receives only a harness **string** and returns an `ExecutionResult`. It references nothing
above the seam (no Strategy/Oracle/Reporting/Coverage-calc/Parser/Semantic) — enforced by the
interface header including `<string>` only. Oracle/coverage evidence is parsed **above** the backend
from the same stdout, which is exactly why evidence is identical across backends.

## Capability model (discovered, not hard-coded)
`BackendCapabilities { build, execute, oracle, coverage }` — the engine asks, it does not branch on
compiler type. Live discovery on this machine:

| Backend | Build | Execute | Oracle | Coverage | Available | Discovered as |
|---|:---:|:---:|:---:|:---:|:---:|---|
| **host-msvc** | ✓ | ✓ | ✓ | ✓ | ✓ | MSVC cl.exe via vcvars64 |
| **gcc** | ✓ | ✗ | ✗ | ✓ | ✓ | tricore-elf-gcc 11.3.1 (AURIX) — cross-target |
| **tasking-ctc** | ✓ | ✓ | ✗ | ✗ | ✗ | not found → structured unavailable (M12) |
| _simulator_ (future) | | ✓ | | | | executes a prebuilt image |
| _hardware_ (future) | | ✓ | | | | executes on target |

The GCC backend auto-discovers a gcc-family compiler (`CDI_GCC`, then `g++/gcc/clang/cc`, then a
TriCore cross-gcc). A **host** gcc would advertise execute+oracle too; the installed **cross** gcc
advertises build+coverage and reports host execution as a target/simulator concern — discovered from
the toolchain, no compiler `if`-statements.

## Backend Manager responsibilities
Registration · discovery · selection (by id or required capability) · execution lifecycle (retries on
*transient* failures only, cooperative cancellation at attempt boundaries, timeout budget with
measured `duration_ms`, an ordered diagnostics log). The rest of the engine never constructs a
backend directly — it registers plugins and calls `execute()`.

## Error model (structured; never fake, never bypass)
`ExecStatus { Ok, BuildFailure, ExecutionFailure, Crash, Timeout, Unavailable, InvalidConfiguration }`
on every `ExecutionResult`, with `error_detail`, `stderr_text`, `backend_id`, `cancelled`,
`duration_ms`. A backend that cannot legitimately run returns `Unavailable` — it does not fabricate
output. The **TASKING backend never bypasses licensing and never forges the run stamp**: absent a
validated license it is `Unavailable`, and that is validated (unchanged) under **M12**.

## Migration (Phase 3)
`HostMsvcBackend` is the first implementation of the extended interface: it now reports `name`,
`version`, `capabilities`, `diagnostics`, and a structured `status`/`backend_id` on every result. Its
`run()` behaviour is unchanged, so Oracle/Coverage/Selection/Reporting kept working with zero edits.

## Persisted-schema impact
**None.** `ExecutionResult` is a transient run output, not persisted. `ExecutionRecord` already has
`backend` + `metadata` (added in M16), which is where a backend's run is recorded above the seam.
M17 introduces **no** new persisted fields, so `DataDictionary.md` is unchanged (its reserved row
"ExecutionRecord.metadata population = M17" now applies).

---

## Validation report (Phase 6)

**Claim:** the identical canonical `TestProject` runs through interchangeable backends, changing only
the selected backend, with no test regeneration. **All 3079 tests pass, both configs `/W4 /WX`.**

One project (`classify`), built once, instrumented once, rendered to **one** harness string, then fed
to multiple backends via the manager:

| Evidence | host-msvc | gcc (tricore-elf-gcc 11.3.1) |
|---|---|---|
| Same `TestProject` (serialized) | identical | identical (byte-for-byte before == after) |
| Same harness string | identical | identical |
| Build | ✓ | ✓ **compiled the identical harness** |
| Execute | ✓ 9/9 passed, status=ok | n/a — cross-target (build-only; host exec needs sim/target) |
| Oracle evidence | produced (`CDI_TEST`/`CDI_REC`) | produced above the seam from the executor's stdout |
| Coverage evidence | produced (`CDI_COV`) | probes compiled (survive the build) |
| Backend id on result | `host-msvc` | `gcc` |

Additional proofs in the suite:
- **Capability selection:** `select({execute, coverage})` returns `host-msvc` without naming it (the
  cross gcc is correctly *not* selected for execution).
- **Manager fidelity:** manager-mediated execution equals a direct backend run (same total/passed).
- **TASKING never fakes:** `run()` → `Unavailable`, `ran=false`, diagnostics cite the missing
  compiler/license; `build_command()` exists (architecture complete).
- **Lifecycle:** unknown backend id → structured `Unavailable`; a cancelled token → `cancelled=true`,
  not run, with a diagnostics trail.

**Honest status of the interchangeability claim:**
- **Live-proven:** identical project + identical harness accepted by **two independent toolchains**
  (MSVC and the AURIX TriCore GCC); MSVC executed end-to-end with oracle + coverage evidence;
  switching backends required only a different id passed to the manager.
- **Deferred (documented, not faked):** *host execution* on the GCC path needs a host gcc (set
  `CDI_GCC` and it lights up execute unchanged) or, for the TriCore output, a **simulator/target
  backend**. *TASKING execution* is the license-gated **M12** milestone. These are capability/tooling
  gaps, not architecture gaps — the platform routes to them the moment they are available.

## Deliverables
- `docs/ExecutionBackendContract.md` (Phase 0, frozen contract)
- `docs/M17-ExecutionPlatform.md` (this file, incl. capability matrix + validation report)
- Host backend migrated; GCC backend implemented (live cross-build); TASKING backend skeleton
- `native/Execution/` (BackendManager, GccBackend, TaskingBackend); `TestModel` interface extended
- No `DataDictionary.md` change (no new persisted fields)
