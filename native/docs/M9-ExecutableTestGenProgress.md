# M9 Executable Test Generation — Progress Report

M9 turns M8 Test Plans into an **executable, compilable multi-test harness** using the M7.5
runtime, with full requirement traceability. Module: `native/TestGen/`.

## Verified end-to-end (host execution)
A generated suite for a representative CUT (`classify(int speed, int mode)`) **compiled and ran
on the host**, producing `CDI_TESTS total=13 passed=13` — 13 requirement-driven tests, all pass.
The generated suite embeds a **traceability manifest**:

```
test 7 'cdi_test_7_boundary_99'  category=boundary oracle=stub-driven
       target=speed value=99  <= requirement: boundary around if condition 'speed > 100'
```

That is the milestone's required trace: Generated Test → Requirement → Boundary →
`if(speed > 100)`.

## Corpus metrics (SAS_ECU, 8,042 CUTs)

| Metric | Result |
|---|---|
| Test suites generated | 8,042 |
| **Executable tests generated** | **16,606** |
| **Tests with traceability** | **16,606 (100%)** |
| Unsupported requirements | 119 |
| Representative suite: compiled / executed / passed | 13 / 13 / 13 |

## What each generated test contains (per requirement)
- **Parameter initialisation** — every parameter declared and zero-initialised; the targeted
  parameter overridden with the requirement's concrete value.
- **Global initialisation** — scalar globals the CUT touches reset to 0 (deterministic).
- **Stub configuration** — stubs default to returning 0 (configurable via `cdi_set_return`);
  the config point is the runtime's per-stub registry.
- **Execution sequence** — reset → set inputs → invoke CUT (crash-guarded with
  `__try/__except` so one bad test cannot abort the suite) → record the return.
- **Assertion injection** — an execution/robustness assertion (`cdi_assert`), promoted to a
  CRASH failure if the invocation faults.
- **Metadata** — id, strategy category, oracle classification, target, value, required stubs,
  required globals — emitted both as a manifest and as per-test comments.

## Generators implemented
Boundary (`{k-1,k,k+1}`), Enum (one per enumerator), Boolean (`{0,1}`), NULL handling
(`{NULL, valid}`), Switch-case (one per case, when the selector is a parameter), Error-path
(covered via the nominal test), plus stub-configuration, global-initialisation, and
assertion-injection. Requirements that are not directly drivable by a single parameter are
covered by one **nominal** test per CUT that still executes them and carries their traces.

## Traceability
One generated test → one or more Test Requirements, recorded on every `GeneratedTest`
(`requirement`, `target`, `value`, `category`, `oracle`, `stubs`, `globals`) and rendered into
the suite manifest. Corpus traceability is 100%.

## Scope held (correctness over optimisation)
- **No test minimisation / reduction** — one correct executable test per drivable requirement
  value, as instructed. Optimisation is a later concern.
- **Assertions are execution/robustness + recorded behaviour**, not spec/golden oracles. The
  M8 oracle classification is carried on each test so a later milestone can add golden
  (record-and-replay) or user assertions where the oracle allows.
- **Value-driven tests require a parameter target**: a boundary like `obj->field > 100` (not a
  parameter) is covered by the nominal test's execution rather than a value sweep — hence the
  corpus's parameter-driven boundary/switch counts are lower than the *opportunity* counts M8
  reported. This is the honest TU-local limit, recorded rather than hidden.
- **Corpus metric is generation** (suites/tests/traceability). Compiling+running all 8,042
  suites is a batch concern; execution is proven on representative self-contained CUTs.
