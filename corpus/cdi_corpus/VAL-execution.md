# End-to-end execution run — `handle_add()` via the GCC backend

Full pipeline exercised through the engine (not by hand): generate → render harness → **compile with
gcc → run → record golden → verify**. Function chosen because it exercises both recent fixes at once
(enum `bcn_status` return = F3; `st->accumulator` member input = WI-08 spike).

## The run

```
EngineCli gentests <corpus> src/command.c handle_add -I <corpus>/include \
          --record --backend gcc
```

- `--backend gcc` — a flag added for this: `cdi_project_run_tests` / `record_golden` already accept a
  backend id; the CLI just never surfaced it. The MSVC (cl.exe) default cannot build the
  GCC-oriented corpus, so the backend must be selectable.
- **A single `-I include`** — all headers (module and shared) live in `include/`, so one include dir
  resolves every `#include` in the embedded CUT source. `pick_backend` maps each `-I` dir into the
  compiler's flags. (An earlier layout kept module headers in `src/` and needed a second `-I src`;
  consolidating them into `include/` removed that, and with it the need to declare two include dirs.)

## Result

```
GENERATED 14 test case(s)
--- GOLDEN BASELINE ---  backend: gcc   recorded: 14/14 case(s) now carry expected values
--- EXECUTION ---        backend: gcc   RESULT: 14/14 passed
```

Real return values in the raw harness output confirm both fixes at runtime:
- `ret=2` = `BCN_ERR_NULL`, `ret=0` = `BCN_OK` — the **enum return is captured as a value**, not
  `aggregate` (F3). Without F3 the golden could record nothing to assert.
- `test_4` (`st->accumulator = INT32_MAX`) and `test_5` (`INT32_MIN`) executed and computed on the
  member (WI-08 spike) — `ret=0`, correctly in range for `+0`.

## The oracle is REAL — and its limit is the headline finding

Two regressions were injected into `handle_add` and verified against the saved golden:

| Injected bug | Path | Golden verdict |
|---|---|---|
| Null guard returns `BCN_OK` instead of `BCN_ERR_NULL` | **reached** (6 tests pass NULL) | **6 FAILED, 6 REGRESSIONS** ✅ caught |
| Overflow guard removed (always succeeds) | **not reached** by any test | **0 failures** — invisible |

The first proves the golden oracle genuinely asserts and detects change — it is not smoke.

The second is the important one, and it is not a bug in the oracle: **no generated test reaches the
overflow path.** Every boundary case drives `accumulator` to its limit but leaves `arg = 0`, so
`accumulator + 0` never overflows in either the correct or the broken code. Triggering the removed
guard needs `accumulator = INT32_MAX` **and** `arg = 1` in the *same* test — exactly the TC3/TC4
input-COMBINATION case that is still unbuilt (see VAL-handle_add.md F1/F2).

So the suite is **14/14 green over a real defect.** That is the silent-absence theme made concrete
at the execution level: a green certification suite that does not touch the buggy line. It is the
strongest possible motivation for the input-combination work — the WI-08 spike made the member
*drivable*, but until members and parameters are driven *together* at their boundaries, derived-value
bugs like signed overflow stay outside the suite's reach.

## What this run establishes

- The execution pipeline is whole and works on real GCC-compiled, executed binaries.
- F3 and the WI-08 spike are correct at runtime, not just in rendering.
- The golden oracle detects reached-path regressions and honestly reports unreached ones as
  unchanged — which quantifies exactly what the missing input-combination capability would buy.
