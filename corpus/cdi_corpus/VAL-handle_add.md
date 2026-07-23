# Validation run — `handle_add()` (command.c)

Engine run against the manual analysis, which was frozen first. ABI 1.22, `EngineCli gentests`.
Evidence is quoted from the CLI plan/gentests output and the rendered harness.

## Engine output (all 8 generated cases + their real stimuli, from the harness)

| # | name | `st` | `arg` | path actually taken |
|---|---|---|---|---|
| 1 | `test_1_null_handling_NULL` | NULL | 0 | `BCN_ERR_NULL` |
| 2 | `test_2_null_handling_valid` | valid (zeroed) | 0 | `BCN_OK`, 0+0=0 |
| 3 | `test_3_equivalence_class_0` | **NULL** (`{0}`) | 0 | `BCN_ERR_NULL` (arg unused) |
| 4 | `test_4_equivalence_class_1` | **NULL** (`{0}`) | 1 | `BCN_ERR_NULL` (arg unused) |
| 5 | `test_5_equivalence_class__1` | **NULL** (`{0}`) | -1 | `BCN_ERR_NULL` (arg unused) |
| 6 | `test_6_null_handling_NULL` | NULL | 0 | **duplicate of #1** |
| 7 | `test_7_null_handling_valid` | valid | 0 | **duplicate of #2** |
| 8 | `test_8_nominal` | **NULL** (`{0}`) | 0 | `BCN_ERR_NULL` (arg unused) |

Harness evidence for the dead cases: tests 3/4/5/8 render `cmd_state *cdi_p0 = {0};` (a NULL
pointer), so the `if (st == 0)` guard short-circuits and `arg` is never reached. Only #2 and #7
take a non-error path, and both are `0 + 0`.

**Distinct meaningful stimuli: 2** (`ERR_NULL`; and `OK` with 0+0). Everything else is a duplicate
or a null short-circuit.

## Coverage vs the frozen manual cases

| Manual TC | Covered? | Evidence |
|---|---|---|
| TC1 NULL | ✅ | #1/#6 |
| TC2 Normal add (10+5) | ❌ | engine's "nominal" is 0+0; accumulator never set to 10 |
| TC3 Positive overflow | ❌ | never generated |
| TC4 Negative overflow | ❌ | never generated |
| TC5 Upper boundary (INT32_MAX) | ❌ | accumulator never set to INT32_MAX |
| TC6 Lower boundary (INT32_MIN) | ❌ | accumulator never set to INT32_MIN |

1 of 6. **All 5 misses share one root cause: `st->accumulator` is never driven.**

## Findings

### F1 — Struct member not exposed as an input *(= WI-08)* — **SPIKE LANDED, PARTIAL**

**Update.** A one-level member spike now makes scalar struct members drivable. `st->accumulator` and
`st->executed` appear as inputs; the renderer materialises a real object
(`cmd_state cdi_p0_obj = {0}; cdi_p0_obj.accumulator = (2147483647); cmd_state *cdi_p0 = &cdi_p0_obj;`)
rather than passing NULL-or-zeroed. Generated cases went **8 → 14**, and two of the frozen manual
cases are now produced: **TC5** (accumulator = INT32_MAX, arg = 0 → OK) and **TC6** (INT32_MIN → OK).
Coverage of the manual set: **1/6 → 3/6**.

Implementation: `ParamSig.pointee_type_text` (additive, absent-defaults-empty in JSON) +
`StrategyEngine::scalar_members_of()` + member-path handling in `renderer.cpp`.
`TestRequirement.target` already documented member paths, and the builder already passed them
through — only the strategy never emitted them. Guard:
`test_struct_member_is_a_drivable_input`. Native **4655/0**.

**Still missing — TC3/TC4 (the actual overflow).** Every generated case drives exactly ONE target
and leaves the rest at defaults. Reaching `BCN_ERR_RANGE` needs `accumulator = INT32_MAX` **and**
`arg = 1` in the *same* test. That is an input-COMBINATION gap, distinct from member exposure, and it
is what the derived boundary (`r = accumulator + arg`) actually requires. Deliberately out of scope
for the spike; the boundary requirement still reports `target: (none - NOT drivable)`.

**Scope of the spike (deliberate).** One level, scalar members only. Nested structs, arrays, unions
and bitfields are skipped rather than half-supported — a member the harness cannot assign correctly
is worse than one it does not offer. Those need the real `ValueNode` tree (WI-08 proper).

*Original finding follows.*

The plan's `ARGUMENTS` lists only `st  cmd_state*  [pointer]  try: NULL, valid pointer` and
`arg  bcn_i32  [scalar]`. `accumulator` appears nowhere. `st` is driven as a bare pointer (NULL or a
zeroed buffer), so `accumulator` is always 0. The overflow computation `accumulator + arg` therefore
cannot be pushed to its limits. **Severity: high** — it is the difference between exercising the
function and not.

### F2 — Single-variable variation without holding co-parameters valid *(dead tests)*
The `equivalence-class` tests that vary `arg` (#3,4,5,8) leave `st = NULL`, so they all collapse to
the same `BCN_ERR_NULL` and never exercise `arg`. When a strategy targets one parameter it must hold
the others at valid values. **Severity: high** — makes the arg-focused tests worthless.

### F3 — Return value never captured: typedef returns treated as aggregate *(systemic)* — **FIXED**
Both `handle_add` (returns `bcn_status`, an enum typedef) and `fp_sign` (returns `bcn_i32`, a typedef
of `int32_t`) render `printf("CDI_TEST … ret=aggregate")` — i.e. no scalar return is captured, so the
"automatically-verifiable" oracle has nothing to assert on the return.

Root cause, `native/Generation/src/harness_generator.cpp:15-22`:
```cpp
bool scalar_returnable(const Type* t) {
    switch (t->kind) {
        case TypeKind::Pointer: return true;
        case TypeKind::Builtin: return (t->builtin & BT_void) == 0;
        default: return false;   // typedef (could be anything), struct, enum, extension
    }
}
```
Typedefs are not resolved to their underlying type (`Type::resolved` is ignored), so every
typedef'd return — `uint32_t`, a status enum, `TickType_t`, `BaseType_t` — is classed non-scalar.
**Severity: high, wide blast radius**: essentially all embedded code returns typedef'd types, so the
automatic return oracle was silently disabled almost everywhere. A textbook silent-absence defect.

**FIX (landed).** There were TWO copies of the scalar test and the primary one was in
`TestModel/src/builder.cpp::is_scalar` (it sets `CutInfo.returns_scalar`, which `renderer.cpp` reads
to decide capture); the `harness_generator.cpp` pair is the M7 path. Both now call a new
`strip_typedefs()` that follows `Type::resolved` through the typedef chain, and both accept enums
(int-compatible). Re-run: `handle_add` (enum) and `fp_sign` (`bcn_i32`) render `ret=%lld`;
`cmd_reset` (void) still renders `ret=void`. Regression-guarded by
`test_typedef_and_enum_returns_are_captured_not_aggregate` — **falsified** (fails on the pre-fix
code). Native suite **4649/0**.

### F4 — Boundary extracted for only one side of the compound condition
The plan raises `boundary around if condition 'expr > 2147483647'` (values 2147483646/647/648) but
**no** boundary requirement for the `< INT32_MIN` operand. One of two overflow conditions got a
boundary. **Severity: medium.**

### F5 — Duplicate tests
`test_6 == test_1` and `test_7 == test_2` (identical stimuli). **Severity: low** (waste, not wrong).

## What the engine got RIGHT (no regression here)
- Identified the **static** function and its signature.
- `oracle: automatically-verifiable` — correct classification.
- `GLOBALS in=0 out=0`, `STUBS NEEDED (0)` — correct; `accumulator` is a struct member, not a global.
- Recognised the pointer parameter, the NULL guard, the scalar parameter, the error path, and the
  overflow as **one compound decision with two conditions** (`decisions=2, conditions=2`).
- **Did not** expose the local `int64_t r` — correct.
- **Honestly** marked the overflow boundary `target: (none - NOT drivable)` instead of silently
  dropping it — the engine admits it cannot connect the derived boundary back to inputs. Good; that
  honesty is what makes F1 fixable rather than hidden.

## Note (not an analysis finding)
Execution reported `[build-failure] cl.exe compilation failed` — the MSVC host backend could not
build this GCC-oriented harness, so no verdicts ran. Separate from test *generation*; tracked apart.
