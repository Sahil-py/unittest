# CDI Corpus — "Beacon"

A purpose-built C codebase for validating the CanDoIt test-generation engine, compilable with GCC.

It exists so the engine's analysis can be **falsified** against a known answer. Every construct the
engine must model — enums (incl. non-contiguous), nested/self-referential structs, a tagged union,
a bitfield record, arrays (1-D, 2-D, of struct, of pointer, of function-pointer), pointers (incl.
`void*` and pointer arithmetic), function pointers (typedef'd, as struct members, in dispatch
tables, as parameters, with indirect calls), typedefs, all four global storage classes, the full
range of control flow, direct + mutual recursion, and stubbed external calls — appears here in a
form whose **exact count is written down in [`GROUND_TRUTH.md`](GROUND_TRUTH.md)** before the engine
ever runs.

## Layout

```
cdi_corpus/
├── PLAN.md            the design + coverage matrix this corpus was built to
├── GROUND_TRUTH.md    per-function exact counts — the falsification oracle
├── include/           ALL headers live here - one include dir resolves every #include:
│   ├── beacon_types.h shared enums, structs, unions, bitfields, fn-ptr typedefs
│   ├── beacon_hal.h   external HAL (declared, never defined -> forces stubs)
│   └── <module>.h     the 9 module headers (ring_buffer.h, command.h, ...)
├── src/               the 9 module .c files: ring_buffer, fixed_point, sensor,
│                      state_machine, command, mem_pool, stats, graph, controller
├── Makefile           make / mingw32-make (from a POSIX shell)
└── compile_check.sh   shell-free build + warning gate (the canonical check)
```

Headers and sources are separated on purpose: every `.h` in `include/`, every `.c` in `src/`, so a
single `-I include` builds anything. (Co-locating a module's header next to its source is also valid
C, but it would need the source directory on the include path too - one more thing to declare.)

72 functions across 9 translation units.

## Build

```sh
bash compile_check.sh        # canonical: gcc -std=c11 -Wall -Wextra, 0 warnings expected
# or
make                         # objects into build/  (HAL is undefined; -c does not link)
make pre                     # preprocessed .i units — what the CanDoIt engine consumes
```

Verified clean with MinGW-W64 gcc 16.1: **9/9 objects, 0 warnings, 0 errors.**

## How to use it against the engine

1. `make pre` → `build/*.i`.
2. Point the engine at the `.i` files; generate tests per function.
3. Diff the engine's per-function output (globals, params + roles, pointers, function pointers,
   external/stub calls, decisions, recursion) against `GROUND_TRUTH.md`.
4. Any disagreement is a finding. `GROUND_TRUTH.md` also lists six **deliberate traps** — silent-
   absence probes the engine must not quietly drop (non-contiguous enums, unreachable `default`,
   table-driven indirect dispatch, block-scope statics, `offsetof` pointer aliasing, out-pointer
   results).

The HAL is intentionally undefined, so any function that calls it forces a stub — which is how the
corpus exercises the engine's isolation, return-injection and call-count machinery.
