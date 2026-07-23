# GT-02 — Construct specimens outside `timers.c`

`timers.c` (see [GT-timers.md](GT-timers.md)) covers most of the taxonomy but not all of it. This
file pins each **remaining** construct to a named function, so no construct is validated by
assumption.

**Method:** specimen locations were confirmed by searching the source. Detailed per-function
ground truth is written **only when that specimen is actually used** — writing exhaustive analysis
for functions nobody has compared yet would be measurement for its own sake.

**Status:** `AWAITING HUMAN REVIEW`.

---

## Constructs missing from `timers.c`, and where they live

| Construct | Taxonomy | Specimen | Why `timers.c` cannot cover it |
|---|---|---|---|
| Sorted doubly-linked-list insertion with a search loop | D6, C13 | `list.c:139 vListInsert` | timers.c only *calls* list ops |
| Pointer-to-pointer traversal | C5 | `list.c:139` | – |
| `memcpy` / raw byte copy into a buffer | H1 | `queue.c:2423 prvCopyDataToQueue` | no buffer copying |
| Array indexing by a computed variable | C14 | `queue.c` (9 sites) | timers.c indexes only `[0]` |
| Circular-buffer wrap arithmetic | C1, D10 | `queue.c prvCopyDataToQueue` / `stream_buffer.c` | – |
| `do { } while` | D6 | `queue.c`, `stream_buffer.c`, `tasks.c` | **absent from timers.c** |
| Bitmask predicates over a value set | C16 | `event_groups.c:78 prvTestWaitCondition` | timers.c has flag tests but not combinational logic |
| Multi-outcome bit logic (`WaitForAllBits`) | C16, D2 | `event_groups.c:312 xEventGroupWaitBits` | – |
| `void *` param reinterpreted as a handle | C7 | `event_groups.c:748 vEventGroupSetBitsCallback` | – |
| `size_t` arithmetic with deliberate wrap | C1 | `stream_buffer.c` | – |
| Function whose *only* caller is a function pointer | F4 | `event_groups.c:748/764` (posted to the timer daemon) | timers.c has one (`prvTimerTask`) — this is a second, independent instance |

## Constructs confirmed ABSENT from the entire GCC corpus

Recorded so that untested is never later read as supported:

| Construct | Evidence | Consequence |
|---|---|---|
| `goto` | no `.c` file has a non-zero `goto ` count | engine behaviour **unvalidated** |
| Ternary `?:` | zero matches in `list.c`, `queue.c`, `event_groups.c`, `stream_buffer.c` | **unvalidated** |
| Bit shifts `<<` / `>>` | zero in `list.c`, `queue.c`, `event_groups.c` | **unvalidated** |
| Recursion | no cycle in the `timers.c` call graph | **unvalidated** |
| Variadic definitions | `...` appears only in `stream_buffer.c`, not as a definition | **unvalidated** |

> These absences are a **corpus limitation, not an engine result.** If support for any of them is
> ever claimed, a new specimen must be written first — FreeRTOS will not supply one. This is
> deliberately the same trap WI-37 fell into: the construct was present but its *handling* was
> absent, and nothing failed.

---

---

## RESULTS — Tier 2 run

Three specimens exercised. **The most consequential result in the whole validation effort is here:
WI-32 does not exist.**

### T2-A — `prvCopyDataToQueue` (queue.c:2396): member access WORKS

`branches=7`, 12 requirements. Decisively:

```
[boundary]      boundary around if condition 'pxQueue->uxItemSize == 0'
     target   : pxQueue->uxItemSize          <-- DRIVABLE, a member path
[null-handling] null check on 'pxQueue->pcHead'
     target   : pxQueue->pcHead              <-- DRIVABLE
```

**The engine derives boundary values from `ptr->member` predicates and drives them.** That is
precisely what WI-32 says it cannot do.

### T2-B — `vListInsert` (list.c:139): VAL-01 re-examined, root cause was wrong

VAL-01 concluded the engine was "blind to" `pxNewListItem->xItemValue == portMAX_DELAY` and
attributed it to **missing member-access analysis (WI-32)**, calling that "the single highest-value
generation fix". Re-run today:

```
[boundary] boundary around if condition 'expr == 4294967295'
     inputs   : value in {4294967294, 4294967295, 4294967296}
     target   : (none - NOT drivable)
```

Two corrections follow:

1. **The requirement now EXISTS.** It did not before, because `portMAX_DELAY` is
   `( TickType_t ) 0xffffffffUL` — a **cast-wrapped constant**. That was **WI-37**, and fixing
   WI-37 retroactively closed the half of VAL-01 that mattered most.
2. **It is still not drivable, and the reason is not member access.** `list.c:143` reads
   `const TickType_t xValueOfInsertion = pxNewListItem->xItemValue;` and the predicate at `:161`
   tests **the local copy**, not the member. That is **WI-35**.

### T2-C — `prvTestWaitCondition` (event_groups.c:778): bitmask combinations — NEW GAP

The function's whole purpose is `( uxCurrentEventBits & uxBitsToWaitFor )`, tested two ways
(ANY vs ALL). The engine treats both bitmask parameters as plain scalars:

```
inputs : uxCurrentEventBits = {0, nominal, TYPE_MIN, TYPE_MAX}
inputs : uxBitsToWaitFor    = {0, nominal, TYPE_MIN, TYPE_MAX}
```

**Those values cannot distinguish the two paths.** `0 & x` is always 0 and `TYPE_MAX & x` is always
`x`, so "some bits set but not all" — the single case separating ANY from ALL — is unreachable.
Coverage of the `xWaitForAllBits` branch is achieved while the logic it guards is never actually
tested. Taxonomy **C16**, predicted; recorded as **WI-42**.

Also visible: `( uxCurrentEventBits & uxBitsToWaitFor ) != 0` reports `expr != 0`, not drivable —
a predicate over an **expression of two drivable parameters**. Distinct from WI-35 (no local copy
involved); recorded under WI-42.

### FIXES APPLIED after these findings

| WI | Fix | Evidence after |
|---|---|---|
| **WI-35** | Const-alias propagation: a predicate on `const T x = <drivable>;` resolves to what it aliases | `vListInsert` → `'pxNewListItem->xItemValue == 4294967295'`, **target drivable**. `xStreamBufferSetTriggerLevel` → null-check on `xStreamBuffer`, **drivable** |
| **WI-36** | Structural halting-guard detection (no macro names) | timers.c: **31 authored / 17 defensive** branches, **4 authored / 17 defensive** loops — the 17 exactly match the ground truth's assert count. `prvTimerTask`'s task loop stays **authored**, not defensive |
| **WI-40** | Fall-through labels grouped by shared body | `prvProcessReceivedCommands`: 9 labels → **5 outcomes**, grouped labels disclosed in the rationale |
| **WI-42** | Mask predicates request bit combinations | `prvTestWaitCondition` → `[boundary] bit combinations for 'uxCurrentEventBits & uxBitsToWaitFor'`, target drivable |

**Still open after this pass:** the `xTriggerLevel < pxStreamBuffer->xLength` boundary. Both operands
are now drivable, but the comparison is against a **member rather than a constant**, and boundary
values are only derived from constants. Recorded as **WI-43** — relational boundaries against a
drivable non-constant operand (set `xLength = N`, then test `xTriggerLevel ∈ {N-1, N, N+1}`).

### Consequence for the roadmap

| Item | Was | Now |
|---|---|---|
| **WI-32** member-aware boundary strategy | "highest-value fix" | **CLOSED — the capability already exists** (T2-A) |
| **WI-35** copy/alias propagation | High | **Confirmed as the real blocker in BOTH VAL-01 and VAL-02** |
| **WI-42** bitmask combinations | — | **New**, from T2-C |

Both VAL-01 and VAL-02 blamed member access. Both were actually WI-37 (cast) plus WI-35 (local
copy). The same misattribution twice, from the same instinct: *a missing requirement was explained
rather than reproduced.* Tier 2 existed to catch exactly that, and did.

---

## Priority order for use

1. **`vListInsert`** — already analysed as VAL-01; reuse rather than redo.
2. **`prvTestWaitCondition`** (`event_groups.c:78`) — small, pure, no globals, bitmask-driven.
   The cleanest available test of whether the engine derives *combinations* rather than ranges,
   and the cheapest specimen to check next.
3. **`prvCopyDataToQueue`** (`queue.c:2423`) — the hardest: `memcpy`, pointer arithmetic, wrap,
   and a union member. Expect the most findings; attempt after 1 and 2.
