# CDI Corpus "Beacon" — Ground Truth

**Written by hand from the source, BEFORE running the engine.** This is the falsification oracle:
point the CanDoIt engine at the `.i` files, and any figure it produces that disagrees with a number
here is a finding — classified as an engine defect or (rarely) a corpus ambiguity. A green suite
that agrees with the engine's *own* output proves nothing; agreement with THIS proves something.

Compiles clean: `gcc -std=c11 -Wall -Wextra -Iinclude -c` → 9 objects, **0 warnings, 0 errors**
(MinGW-W64 gcc 16.1).

Legend for the per-function tables:
- **Params** — count, then roles in parentheses: `s`=scalar, `e`=enum, `b`=bool, `p*`=pointer,
  `sp*`=struct-pointer, `fp`=function-pointer, `oup`=out-pointer.
- **G r/w** — file-scope globals read / written by the function.
- **Stub** — calls to undefined HAL externals (each forces a stub).
- **Dir / Ind** — direct / indirect (through a function pointer) calls.
- **Dec** — source-visible decision points: `if` conditions (counting each `||`/`&&` operand as its
  own condition), `switch` cases incl. `default`, and loop guards. This is what CFG/decision
  coverage should find.
- **Rec** — direct (D) or mutual (M) recursion.

---

## Corpus-level totals (the coverage matrix, with counts)

| Dimension | Count | Where |
|---|---|---|
| Translation units (`.c`) | 9 | `src/` |
| Public functions | 60 | headers |
| Static (internal) functions | 12 | command(4), graph(3: `dfs`,`walk_even`,`walk_odd`), state_machine(5 guards/actions) |
| **Total functions** | **72** | |
| Enums | 7 | `bcn_status`,`bcn_mode`,`bcn_dir`,`bcn_val_kind`,`sm_state`,`sm_event`,`cmd_opcode` |
| — with non-contiguous values | 2 | `bcn_mode`(0,10,20,30), `bcn_dir`(0,1,-1) |
| Structs | 17 | see below |
| — nested (struct within struct) | 3 | `bcn_descriptor`, `sensor`, `controller` |
| — self-referential | 2 | `bcn_node`, `pool_block` |
| Unions | 1 | `bcn_variant.as` (tagged/discriminated) |
| Bitfield records | 1 | `bcn_flags` (5 bitfield members) |
| Function-pointer typedefs | 5 | `bcn_predicate`,`bcn_transform`,`sm_guard`,`sm_action`,`cmd_handler` |
| — fn-ptr as struct member | 2 | `sm_transition.guard`, `sm_transition.action` |
| — fn-ptr dispatch table (array) | 2 | `k_handlers[CMD_COUNT]`, `k_table[]` (holds 2 fn-ptrs/row) |
| — fn-ptr as parameter | 1 | `controller_apply_transform(…, bcn_transform)` |
| Indirect call sites | 4 | `sm_dispatch`(guard+action), `cmd_execute`(handler), `controller_apply_transform` |
| File-scope globals RW | 4 | `g_last_value`,`g_total_executed`,`g_push_calls`,`g_step_count` |
| File-scope globals const RO | 4 | `k_default_cal`,`k_handlers`,`k_table`, (+ macros, not globals) |
| Block-scope static | 1 | `stats_push::s_local_seq` |
| Recursion — direct | 1 | `graph::dfs` |
| Recursion — mutual | 1 pair | `graph::walk_even` ⇄ `graph::walk_odd` |
| External (HAL) functions | 4 | `hal_read_raw`,`hal_now_ms`,`hal_set_output`,`hal_report_fault` |
| 2-D arrays | 1 | `graph.adj[8][8]` |

The 17 structs: `bcn_flags`, `bcn_vec3`, `bcn_descriptor`, `bcn_variant`, `bcn_node`,
`ring_buffer`, `sensor_calibration`, `sensor`, `sm_context`, `sm_transition`, `cmd_state`,
`command`, `pool_block`, `mem_pool`, `stats_acc`, `graph`, `controller`.

---

## ring_buffer.c (8 functions)

| Function | Params | G r/w | Stub | Dir/Ind | Dec | Notes |
|---|---|---|---|---|---|---|
| `rb_init` | 1 (sp) | – | – | 0/0 | 1 | null guard only |
| `rb_is_empty` | 1 (sp const) | – | – | 0/0 | 2 | null, `count==0` |
| `rb_is_full` | 1 (sp const) | – | – | 0/0 | 2 | null, `count>=CAP` |
| `rb_count` | 1 (sp const) | – | – | 0/0 | 1 | |
| `rb_push` | 2 (sp, s) | – | – | 0/0 | 2 | null, full; modular wrap |
| `rb_pop` | 2 (sp, oup) | – | – | 0/0 | 3 | `rb\|\|out` (2 conds), empty |
| `rb_peek` | 2 (sp const, oup) | – | – | 0/0 | 3 | null(2), empty |
| `rb_drain` | 3 (sp, p, s) | – | – | 1/0 | 3 | null(2), loop guard; calls `rb_pop` |

## fixed_point.c (9 functions) — pure, no globals/pointers; strong automatic-oracle targets

| Function | Params | G r/w | Stub | Dir/Ind | Dec | Notes |
|---|---|---|---|---|---|---|
| `fp_from_int` | 1 (s) | – | – | 0/0 | 0 | |
| `fp_to_int` | 1 (s) | – | – | 0/0 | 0 | |
| `fp_add` | 2 (s,s) | – | – | 0/0 | 2 | saturate hi/lo |
| `fp_sub` | 2 (s,s) | – | – | 0/0 | 2 | saturate hi/lo |
| `fp_mul` | 2 (s,s) | – | – | 0/0 | 2 | saturate hi/lo |
| `fp_div` | 2 (s,s) | – | – | 0/0 | 3 | div-by-zero, saturate hi/lo |
| `fp_clamp` | 3 (s,s,s) | – | – | 0/0 | 3 | lo>hi, v<lo, v>hi |
| `fp_lerp` | 3 (s,s,s) | – | – | 4/0 | 0 | calls `fp_clamp/sub/mul/add` |
| `fp_sign` | 1 (s) | – | – | 0/0 | 2 | v>0, v<0 |

## sensor.c (7 functions)

| Function | Params | G r/w | Stub | Dir/Ind | Dec | Notes |
|---|---|---|---|---|---|---|
| `sensor_init` | 2 (sp, s) | `k_default_cal` r / – | – | 0/0 | 1 | reads RO cal table |
| `sensor_set_calibration` | 3 (sp,s,s) | – | – | 0/0 | 1 | sets `calibrated` bit |
| `sensor_apply` | 2 (sp const, s) | – | – | 2/0 | 1 | calls `fp_from_int`,`fp_mul` |
| `sensor_read` | 2 (sp, oup) | – / `g_last_value` w | 1 (`hal_read_raw`) | 1/0 | 3 | null(2), not-ready; carried-state write |
| `sensor_is_ready` | 1 (sp const) | – | – | 0/0 | 3 | null, ready(2 conds) |
| `sensor_last_value` | 0 | `g_last_value` r | – | 0/0 | 0 | carried-state read |
| `sensor_self_test` | 1 (sp) | – | – | 2 (`hal_read_raw`×2)+1(`hal_report_fault`) | 0/0 | ~5 | null, switch(4 cases) |

## state_machine.c (5 public + 5 static = 10)

| Function | Params | G r/w | Stub | Dir/Ind | Dec | Notes |
|---|---|---|---|---|---|---|
| `sm_init` | 1 (sp) | – | – | 0/0 | 1 | |
| `sm_state_of` | 1 (sp const) | – | – | 0/0 | 1 | |
| `sm_is_terminal` | 1 (e) | – | – | 0/0 | 4 | switch: HALT/IDLE/RUN/default |
| `sm_dispatch` | 2 (sp, e) | reads `k_table` | – | 0/2 | ~5 | loop; guard+action **indirect calls** |
| `sm_run` | 3 (sp, p const, s) | – | – | 2/0 | ~4 | calls `sm_dispatch`,`sm_is_terminal` |
| `guard_always`(static) | 1 (sp const) | – | – | 0/0 | 0 | table target |
| `guard_not_faulted`(static) | 1 (sp const) | – | – | 0/0 | 2 | table target |
| `action_begin`(static) | 1 (sp) | – | – | 0/0 | 1 | table target |
| `action_tick`(static) | 1 (sp) | – | – | 0/0 | 1 | table target |
| `action_stop`(static) | 1 (sp) | – | – | 0/0 | 0 | table target |

## command.c (5 public + 4 static = 9)

| Function | Params | G r/w | Stub | Dir/Ind | Dec | Notes |
|---|---|---|---|---|---|---|
| `cmd_reset` | 1 (sp) | – | – | 0/0 | 1 | |
| `cmd_execute` | 2 (sp, sp const) | – / `g_total_executed` w | – | 0/1 | ~4 | null(2), range, table-hole; **indirect** handler |
| `cmd_run_program` | 3 (sp, p const, s) | – | – | 1/0 | ~3 | loop; calls `cmd_execute` |
| `cmd_accumulator` | 1 (sp const) | – | – | 0/0 | 1 | |
| `cmd_total_executed` | 0 | `g_total_executed` r | – | 0/0 | 0 | carried-state read |
| `handle_nop`(static) | 2 (sp,s) | – | – | 0/0 | 0 | table target |
| `handle_set`(static) | 2 (sp,s) | – | – | 0/0 | 1 | table target |
| `handle_add`(static) | 2 (sp,s) | – | – | 0/0 | ~3 | overflow guard (hi/lo) |
| `handle_clear`(static) | 2 (sp,s) | – | – | 0/0 | 1 | table target |

## mem_pool.c (5 functions) — pointer-heavy

| Function | Params | G r/w | Stub | Dir/Ind | Dec | Notes |
|---|---|---|---|---|---|---|
| `pool_init` | 1 (sp) | – | – | 0/0 | 2 | null, loop; threads free list |
| `pool_alloc` | 1 (sp) | – | – | 0/0 | 3 | null/uninit(2), exhausted; returns `void*` |
| `pool_free` | 2 (sp, p void) | – | – | 1/0 | ~4 | null(2), ownership; ptr arithmetic; calls `pool_owns` |
| `pool_in_use` | 1 (sp const) | – | – | 0/0 | 1 | |
| `pool_owns` | 2 (sp const, p void const) | – | – | 0/0 | 3 | null(2), range compare |

## stats.c (8 functions)

| Function | Params | G r/w | Stub | Dir/Ind | Dec | Notes |
|---|---|---|---|---|---|---|
| `stats_reset` | 1 (sp) | – | – | 0/0 | 1 | inverted min/max sentinels |
| `stats_push` | 2 (sp, s) | – / `g_push_calls` w | – | 0/0 | 3 | null, min, max; **block-static** `s_local_seq` w |
| `stats_mean` | 1 (sp const) | – | – | 0/0 | 2 | null, count==0 (div guard) |
| `stats_range` | 1 (sp const) | – | – | 0/0 | 2 | null, empty |
| `stats_accumulate` | 3 (sp, p const, s) | – | – | 1/0 | ~3 | loop; calls `stats_push` |
| `stats_max_of` | 3 (p const, s, oup bool) | – | – | 0/0 | ~4 | empty, loop, `ok` writes |
| `stats_push_calls` | 0 | `g_push_calls` r | – | 0/0 | 0 | carried-state read |
| `stats_saturating_sum` | 2 (p const, s) | – | – | 0/0 | ~4 | null, loop, saturate hi/lo |

## graph.c (6 public + 3 static = 9) — recursion

| Function | Params | G r/w | Stub | Dir/Ind | Dec | Rec | Notes |
|---|---|---|---|---|---|---|---|
| `graph_init` | 2 (sp, s) | – | – | 0/0 | ~2 | – | double loop, 2-D clear |
| `graph_add_edge` | 3 (sp,s,s) | – | – | 0/0 | 3 | – | null, range(2) |
| `graph_has_edge` | 3 (sp const,s,s) | – | – | 0/0 | ~3 | – | null/range(3 conds) |
| `graph_reachable` | 3 (sp const,s,s) | – | – | 1/0 | ~4 | – | sets visited, calls `dfs` |
| `graph_out_degree` | 2 (sp const, s) | – | – | 0/0 | ~3 | – | row-sum loop |
| `graph_path_even` | 3 (sp const,s,s) | – | – | 1/0 | ~3 | – | calls `walk_even` |
| `dfs`(static) | 4 (sp const,s,s,p) | – | – | 1/0 | ~4 | **D** | direct recursion |
| `walk_even`(static) | 4 | – | – | 1/0 | ~4 | **M** | calls `walk_odd` |
| `walk_odd`(static) | 4 | – | – | 1/0 | ~4 | **M** | calls `walk_even` |

## controller.c (7 functions) — integration, deep call chains

| Function | Params | G r/w | Stub | Dir/Ind | Dec | Notes |
|---|---|---|---|---|---|---|
| `controller_init` | 2 (sp, s) | – | – | 3/0 | 1 | fan-out: `sensor_init`,`cmd_reset`,`sm_init` |
| `controller_configure` | 3 (sp, e, s) | – | – | 0/0 | ~5 | switch: IDLE/ACTIVE/SLEEP/FAULT/default |
| `controller_step` | 1 (sp) | – / `g_step_count` w | 1 (`hal_set_output`) | 1/0 (→deep) | 3 | null, mode, read-fail; chain →`sensor_read`→`hal_read_raw`→`fp_*` |
| `controller_classify` | 2 (s, b) | – | – | 0/0 | ~7 | dense: faulted, mag==0, <10, <100(+sign), sign — pure |
| `controller_apply_transform` | 2 (s, **fp**) | – | – | 0/1 | 1 | **indirect** call through parameter |
| `controller_pipeline` | 3 (sp, p const, s) | – | – | 3/0 | 1 | calls `cmd_run_program`,`controller_step`,`cmd_accumulator` |
| `controller_healthy` | 1 (sp const) | – | – | 2/0 | ~4 | compound `&&` conditions; calls `sensor_is_ready`,`sm_state_of` |

---

## Oracle-classification expectations (what the engine's oracle stage should say)

- **AutomaticallyVerifiable** — the pure functions with no globals and no stubs: all of
  `fixed_point.*`, `controller_classify`, `stats_saturating_sum`, `stats_max_of`, `sm_is_terminal`,
  `rb_is_empty/is_full/count`, `graph_has_edge/out_degree`.
- **StubDriven** — anything calling the HAL: `sensor_read`, `sensor_self_test`, `controller_step`
  (transitively). The oracle must depend on the injected stub return.
- **UserAssertionRequired (carried state)** — functions that both READ and WRITE a global, or write
  one another reads: `sensor_read`/`sensor_last_value` (`g_last_value`),
  `cmd_execute`/`cmd_total_executed` (`g_total_executed`),
  `stats_push`/`stats_push_calls` (`g_push_calls`), `controller_step` (`g_step_count`).
  A golden baseline over these detects CHANGE, not correctness.

## Known deliberate traps (silent-absence probes)

1. **Non-contiguous enums** (`bcn_mode`, `bcn_dir`). An engine that assumes `0..N` will mis-enumerate
   `controller_configure` / `sensor_self_test` switch coverage.
2. **`switch` default that is unreachable given the enum** (`sensor_self_test`, `sm_is_terminal`).
   The plan should note it as defensive, not count it as a live behavioural branch.
3. **Indirect dispatch through a table** (`sm_dispatch`, `cmd_execute`). If the engine cannot resolve
   the function-pointer targets it must report the call as *unresolved*, not silently drop it.
4. **Block-scope static** (`stats_push::s_local_seq`). Must appear as a global/static with storage
   duration, distinct from the file-scope `g_push_calls`.
5. **`void*` payload recovered via `offsetof` pointer arithmetic** (`pool_free`). The points-to
   relationship is non-trivial; a shallow analysis will miss that `hdr` aliases pool storage.
6. **Out-pointer as the real result** (`rb_pop`, `stats_max_of`). The observable output is written
   through a pointer, not returned — the oracle must capture `*out`, not just the return code.
