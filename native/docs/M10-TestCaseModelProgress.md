# M10 Test-Case Model & Persistence — Progress Report

M10 makes the **TestCase the canonical source of truth**. Generated C, reports, execution
metadata, and future UI state/exports are all *renderings* of a TestCase — never independent
representations. Module: `native/TestModel/` (extends the frozen pipeline; adds no new
architectural layer — a new module for the genuinely new concern of persistence).

## The five accepted decisions — all satisfied
1. **Architecture frozen (M0–M9).** M10 is a new module for a new concern; it reopens no frozen
   module. It consumes the pipeline's output and produces the canonical model.
2. **TestCase is the canonical source of truth.** Proven end-to-end: build → serialize →
   **reload** → render C → execute → **13/13 tests pass**. The C is generated from the *reloaded*
   model, so the model — not the C — is authoritative.
3. **Schema versioned from day one + migration.** Every document carries `schema_version`; a
   pre-versioned (v0) document migrates forward and loads (tested). Fields for capabilities not
   yet built (coverage, oracle expected-values, execution history) are *defined now* so later
   milestones extend the model without breaking persisted projects.
4. **Execution stays backend-independent** via `IExecutionBackend` (M10b, pulled forward from
   M17). Host (MSVC) is the first implementation; GCC / native-TASKING / target / simulator slot
   in later with no change above the interface.
5. **Native TASKING stays a parallel track.** M10 runs on the host backend; `ctc` is not a
   dependency here.

## What was built
- **Canonical model** (`test_case.h`): `TestCase` (id, name, CUT, category, inputs, stub config,
  oracle spec, requirement links, coverage placeholder, execution history, result) and
  `TestProject` (versioned collection + CUT signatures + stub signatures + extern-global storage
  as render context). The test *semantics* live in `TestCase`; compilation context is stored
  alongside so a loaded project renders standalone.
- **Persistence** (`json` + `serialization`): a small dependency-free JSON writer/parser and a
  versioned serialize/deserialize with a forward-migration hook. Round-trip is stable
  (`serialize(deserialize(x)) == x`).
- **Execution seam** (`execution_backend.h` + `host_backend`): `IExecutionBackend` +
  `HostMsvcBackend` (compile with `cl.exe` via vcvars, run, parse the `CDI_TESTS` summary).
- **Builder** (`builder`): pipeline (TestPlan + analysis + semantics) → `TestProject` (cases +
  signatures). This is where requirement-driven tests become *data*.
- **Renderer** (`renderer`): `TestProject` (+ profile-driven compat/runtime) → the executable
  multi-test harness. C is a deterministic rendering of the model.

## Validation
| Check | Result |
|---|---|
| Builder produces a canonical project (cases, signatures, oracle) | ✔ |
| JSON serialize → deserialize identical; re-serialize stable | ✔ |
| Pre-versioned (v0) document migrates forward and loads | ✔ |
| `IExecutionBackend` (host) compiles + runs through the seam | ✔ |
| **Reloaded model renders C that runs green** | ✔ 13/13 |
| Both configs, `/W4 /WX` clean; total tests | **2,841 pass** |

## Design notes / honest limits
- The model stores CUT/stub **signatures + embedded CUT source** as render context so a loaded
  project is self-contained to render and compile. For a real project these would reference the
  translation unit; embedding is the self-contained choice for host validation.
- `OracleSpec` currently carries the M8 *classification* + reason; **expected values are M11**
  (the fields exist, unpopulated). Coverage and execution-history fields are likewise defined
  now, populated by M13 / M11.
- JSON is the persistence format; a future C#-facing export is itself a *rendering* of the same
  model (consistent with decision 2).

## Next
M10b's `IExecutionBackend` is in place. **M11 (Oracle & Verification Engine)** is next: populate
`OracleSpec` expected values via golden (record/replay) and user/spec oracles, add the
verification/regression comparison, and record results into the TestCase `history` — keeping the
**Regression-oracle ≠ Correctness-oracle** distinction explicit.
