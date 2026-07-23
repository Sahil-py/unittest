# M7.5 Harness Execution & Validation — Progress Report

M7 proved the generated harness *compiles*. M7.5 proves it *executes correctly*: the driver
runs automatically, the CUT runs, and the stub runtime is observable and configurable — the
runtime foundation the next milestone (automatic test generation) builds on.

## Demonstrated end-to-end (host execution, MSVC `cl.exe`)

A generated harness for a representative CUT was **compiled and run on the host**, producing:

```
CDI_CUT_RETURN=43
CDI_HARNESS_RESULT begin
  stub clamp_ext calls=1 args=0,0,0
  assert_failures=0
CDI_HARNESS_RESULT end
```

Every required capability is shown by that run (`test_harness_executes`):

| Requirement | Evidence |
|---|---|
| Harness **builds** | `cl.exe` compiled + linked the single-file harness |
| Harness **executes** | process ran, exit 0 |
| **CUT executes** | `process()` ran and returned |
| **Stub interactions observable** | `stub clamp_ext calls=1` |
| **Parameters captured** | `args=0,0,0` (the three ints passed to `clamp_ext`) |
| **Return values configurable** | driver set `cdi_set_return("clamp_ext", 42)` → CUT result `43` (= 42 + global) |
| **Globals initialised deterministically** | `g_counter` reset to 0 by the driver; result reproducible |

A second test (`test_harness_default_returns_are_deterministic`) confirms that with **no**
configuration the run is deterministic (stubs return 0, globals start at 0 → fixed result).

## Runtime infrastructure built (into the generated harness)
- **Stub runtime** (`cdi_runtime.h`, generated): a per-stub record (call count, recorded scalar
  arguments, configurable return) with a small name-keyed registry.
- **Stub call counters + parameter recording**: every generated stub increments its counter and
  records its scalar/pointer arguments.
- **Configurable stub returns**: `cdi_set_return(name, value)`; a stub returns the configured
  value when set, else a default. (Scalar/pointer returns; aggregates return a zero object.)
- **Configurable / deterministic global initialisation**: the driver resets every scalar global
  the CUT reads or writes to a known value before invoking.
- **Result reporting**: `cdi_report()` prints stub call counts, captured arguments, and the
  assertion-failure count; the driver prints `CDI_CUT_RETURN=…`.
- **Assertion hook infrastructure**: `cdi_assert(cond, msg)` accumulates failures; the driver
  exits non-zero if any assertion failed. A marked `CDI_ASSERT_SECTION` / `CDI_CONFIG_SECTION`
  in the driver is where the next milestone injects generated configuration and assertions.
- **Host compatibility**: the profile-driven compat header now neutralises `__attribute__` under
  `_MSC_VER`, so the same generated source compiles with the host compiler for *execution*
  (in addition to `tricore-elf-gcc` for the Validation-Level-1 build).

## Validation gates (updated)
- **Validation Level 1** (compiles, GCC compatibility): PASSED (M7).
- **Validation Level 1-Exec** (compiles *and runs* on the host, MSVC): **PASSED (M7.5)** — the
  harness executes and its runtime is observable/configurable.
- **Validation Level 2** (compiles unmodified with native TASKING `ctc.exe`): still the standing
  target, gated on licensed `ctc.exe`. Not attempted; no licence bypass.

Note: host execution runs the *neutralised* harness (extensions `#define`d away, externals
stubbed). This validates the runtime and the CUT's logic on the host — it is not execution on
the TriCore target, which would require the target toolchain and a simulator.

## Scope held
No intelligent test-case generation, coverage, or boundary analysis — those are M8. M7.5
delivers the production-quality **runtime harness capable of executing generated tests**, with
hook points (`CDI_CONFIG_SECTION`, `CDI_ASSERT_SECTION`) ready for M8 to populate.
