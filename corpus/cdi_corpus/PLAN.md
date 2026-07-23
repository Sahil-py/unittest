# CDI Corpus — "Beacon" — plan

A purpose-built C codebase for validating the CanDoIt test-generation engine. **Every construct
the engine must analyse appears here in a form whose exact count is known in advance**, so the
engine's output can be *falsified* against `GROUND_TRUTH.md`, not merely inspected.

## Why this exists (vs FreeRTOS)

FreeRTOS is realistic but noisy: port-specific code, heavy conditional compilation, config macros.
When the engine reports "7 globals" on a FreeRTOS function you cannot cheaply say whether 7 is
right. Here you can: the ground truth is written by hand, before the engine runs. That is the whole
point — a corpus you cannot falsify against is a corpus that cannot catch a silent-absence defect.

## Ground rules

- **Compiles clean** with `gcc -std=c11 -Wall -Wextra -c` (MinGW-W64 gcc 16, the GCC corpus toolchain).
- **Self-contained**: only `<stdint.h>` / `<stddef.h>`. No libc calls in bodies (own `bcn_memset` etc.),
  so the units are pure and deterministic.
- **Deterministic**: no randomness, no real I/O, no UB. Golden/oracle testing must be stable.
- **Stub surface**: a HAL layer (`beacon_hal.h`) is *declared but never defined*, so any function that
  calls it forces the engine to generate a stub. `gcc -c` does not link, so this compiles fine.
- **One clear thing per function** where practical (VectorCAST's guidance), with a few deliberately
  branch-heavy functions for CFG/decision coverage.

## Feature coverage matrix (every row must be exercised)

| Construct | Where |
|---|---|
| Scalars incl. `stdint` widths, `float`, `double`, `_Bool` | fixed_point, stats, types |
| Enums: named, anonymous, explicit + non-contiguous values | types, state_machine, command |
| Structs: simple, nested, self-referential | types, sensor, graph, mem_pool |
| Unions: plain + tagged (discriminated) | types, sensor |
| Bitfields | types (Flags), sensor status |
| Arrays: 1D, 2D, of struct, of pointer, of function-pointer | ring_buffer, graph, command, state_machine |
| Pointers: `T*`, `struct*`, `void*`, `T**`, `const T*` | mem_pool, ring_buffer, stats |
| Function pointers: typedef'd, param, struct member, dispatch table, indirect call | state_machine, command, types |
| Typedefs of all of the above | types |
| Globals: file-scope RW, file-scope `const` RO, `static` file, `static` block-local | stats, sensor, mem_pool, command |
| Control flow: if/else chains, switch + fallthrough + default, for/while/do, break/continue, early return, defensive halting guard | every module; controller is the dense one |
| Call graph: direct depth ≥3, indirect, direct recursion, mutual recursion, external (stub) | controller, graph, sensor |
| Boundary: relational ops, saturation, clamp, range, null check | fixed_point, ring_buffer, stats |
| `const` correctness | throughout |

## Files (2 shared headers + 9 modules + build + docs)

| # | File(s) | Focus | ~funcs |
|---|---|---|---|
| — | `include/beacon_types.h` | typedefs, enums, structs, unions, bitfields, fn-ptr typedefs | 0 |
| — | `include/beacon_hal.h` | extern HAL (undefined → stubs) | 0 |
| 1 | `src/ring_buffer.{c,h}` | struct*, arrays, modular arithmetic, full/empty boundaries | 8 |
| 2 | `src/fixed_point.{c,h}` | Q16.16 scalars, saturation, clamp, lerp, relational branches | 9 |
| 3 | `src/sensor.{c,h}` | nested struct, tagged union, bitfield status, HAL stub, calibration globals | 7 |
| 4 | `src/state_machine.{c,h}` | enum states, transition table of {guard, action} fn-ptrs, indirect dispatch, switch | 8 |
| 5 | `src/command.{c,h}` | enum-indexed dispatch table (array of fn-ptrs), handlers, default/error | 8 |
| 6 | `src/mem_pool.{c,h}` | static byte pool, free list via `T**`, pointer arithmetic, null returns | 7 |
| 7 | `src/stats.{c,h}` | arrays, accumulation, min/max/mean, carried-state globals, overflow guard | 8 |
| 8 | `src/graph.{c,h}` | 2D adjacency matrix, direct recursion (DFS), mutual recursion | 7 |
| 9 | `src/controller.{c,h}` | integration: deep call chains mixing all modules, dense multi-branch fn | 8 |

Target: **~70 functions**, every matrix row covered, every count known.

## Deliverables

- The 20 source files above.
- `Makefile` + `compile_check.sh` — `gcc -std=c11 -Wall -Wextra -c` on every `.c`, zero warnings.
- `GROUND_TRUTH.md` — per-function manual analysis: exact counts of params (by role), globals
  (read/write/RO), pointers, function pointers, enums touched, branches/decisions, external calls,
  recursion. The falsification oracle.

## Validation flow (after build)

1. `gcc -E` each `.c` → `.i` (the tool consumes preprocessed units).
2. Point the engine at the `.i` files; generate tests per function.
3. Diff engine output against `GROUND_TRUTH.md`. Any mismatch is a finding, classified by origin
   (engine defect vs corpus ambiguity).

This plan is fixed. Build follows it exactly.
