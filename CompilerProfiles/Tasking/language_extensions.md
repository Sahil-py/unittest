# Language Extensions (TASKING TriCore C)

Narrative companion to `keywords.json`, `data_types.json`, `memory_qualifiers.json`, `attributes.json`, `pragmas.json`, `intrinsic_functions.json`. The compiler fully supports ISO C99 and all mandatory C11/C17 features (default **C17**), plus the extensions below. All non-standard keywords start with `__`.

## Standard conditional features supported
- Atomic types + `_Atomic` qualifier + `<stdatomic.h>` (`__STDC_NO_ATOMICS__ == 0`).
- Complex types + `<complex.h>`.
- Variable length arrays and variably modified types.
- **Not** supported: threads (`__STDC_NO_THREADS__ == 1`).

## Extra data types
- **Half precision:** `_Float16` (binary16, IEEE 754-2008). Storage-only: promoted to `float` in expressions. Runtime conversions `__f_ftohp`/`__f_hptof` (or HW with FPU). Not in the C++ compiler.
- **Fractional (DSP-C):** `__sfract` (Q15), `__fract` (Q31), `__laccum` (17i.46). `__accum` is an alias for `__laccum`. Always saturated; fractional promotion rules mirror integer ones. `__lfract`/`__saccum` exist but are not in the C++ compiler.
- **Packed/SIMD:** `__packb` (4×char), `__packhw` (2×short), `__pack2hw` (4×short), signed/unsigned. Arithmetic (`+`, `-`, `abs`, `min`, …) maps to TriCore SIMD instructions; lane access via intrinsics.
- `__bitsizeof(obj|type)` operator returns size in **bits** (`sizeof` returns bytes).

## Alignment & packing
- `__unaligned` — suppress alignment (1 byte). On the left of a pointer decl marks the pointee as potentially unaligned.
- `__packed__` after `struct` marks all members `__unaligned`; equals `__attribute__((packed))`.
- `__align(n)` / `__attribute__((__align(n)))` / `aligned(n)` — increase alignment (power of two ≥2). Lower-than-default ignored (warning). No effect on inlined code.
- `#pragma pack {0|2}` — halfword packing (2) disables the LD.D/ST.D copy optimization; 0 restores default.

## Accessing memory
- **Memory qualifiers** (placement, not type): `__near`, `__far`, `__a0/__a1/__a8/__a9`. See `memory_qualifiers.json`. Compiler auto-places by size using `--default-near-size`/`-a0-size`/`-a1-size` when unqualified.
- **Absolute address:** `type x __at(0x2000);` and functions `void f(void) __at(0xa0001000){...}`. Globals/functions only; constant address; creates an absolute section with the default name.
- **Bit access:** masking/shifting, `__getbit()`/`__putbit()` macros (over `__extru`/`__imaskldmst`), or struct/union bit-field overlays.
- **SFRs:** register files `sfr/regCPU.sfr` provide names; bit-fields declared with `__sfrbit16/32/64` force 16/32/64-bit access. `__mcsram` references external MCS-core RAM (extern, 32-bit only).

## Data type qualifiers
- `__circ` — circular buffers/pointers (64-bit pointers; wrap on arithmetic; `__initcirc()` for runtime init; auto circular buffers illegal — use `static`).
- `__sat` — saturating arithmetic on `int` (fractional types are always saturated); propagates like `unsigned`.
- `__no_qword` — prevent 128-bit quad access (e.g. EEPROM/DFLASH); no qualifier-stripping pointer conversions.

## Multi-core support
- Two configurations: one application per core (separate code/data/main/heap/aN areas) or one application for all cores (shared).
- **Compile-time core association**: data/code is `share` (default), `__privaten` (core n), or `__clone` (per-core copy) — via qualifiers, `#pragma code_core_association`/`data_core_association`, or `--code/--data-core-association`. Controls section naming (`.share/.privaten/.clone`) and scratchpad allocation.
- Combine with addressing modes: qualify cloned/private near data as `__near`; other cores reach it via mirror pages using `__far`.
- Cross-task entry points `_start_tcn`; vector tables per core (`.inttabN`, `.traptabN`, `.hvtraptabN`).

## Inline assembly `__asm()`
- `__asm("template" : outputs : inputs : clobbers)` with GCC-style constraints: `a` addr reg, `b` addr pair, `d` data reg, `e` data pair, `q` data quad, `m` memory, `i` immediate, `number` (same reg as output `number`), `&` early-clobber. `%parm_nr[.regnum]` selects operands/sub-registers.
- Body is opaque to the compiler — you must declare all read/written/clobbered registers. Whole loops/jumps must live in a single `__asm()`. Combine with `inline` to build custom intrinsics.

## Functions
- **Inlining:** `inline` (forces), `__noinline` (prevents), plus `#pragma inline/noinline/smartinline`; `--optimize=+inline` for smart auto-inline.
- **Call encoding:** `__indirect` (far call), `__stackparm` (stack calling model; LSB-tagged pointer). `--indirect`, linker `--long-branch-veneers` for out-of-range calls.
- **Interrupts/traps:** `__interrupt(vector)` and fast/8-byte/hypervisor variants; `__trap(class)`/`__trap_fast`; `__hvtrap(class)`; `__syscallfunc(TIN)` (class-6 system calls); modifiers `__vector_table(n,...)`, `__vm(n,...)`, `__enable_`, `__bisr_()`. See `keywords.json` and `runtime.md`.
- **Sections:** compiler generates `section_type_prefix[.uncached][.core_association].module.symbol`. Rename via `#pragma section` / `--rename-sections`; startup-copy via `#pragma section code_init/const_init/vector_init`.

## Attributes
Full `__attribute__` set in `attributes.json` — includes GNU-compatible (`aligned`, `packed`, `section`, `weak`, `alias`, `const`, `pure`, `noreturn`, `format`, `malloc`, `leaf`, `used`, `unused`, `flatten`) and TASKING-specific (`abs_addr`, `if_jump_tab`, `jump`, `overloadable`, `pic_call`, `protect`, `export`, `uncached`).

## C++ specifics
- `cptc` accepts ISO/IEC 14882:2011/2014 plus the C extensions, with exceptions:
  - **Not supported in C++:** `__lfract`, `__saccum`, `__mcsram`, `__unaligned`, `__share`, `__privaten`, `__clone`, `__share_pcp`, `__stackparm`, and `_Float16`.
  - Attributes: a **subset** only (see `attributes.json → cppSubset`); use `--g++` to enable GNU `__attribute__` syntax.
- Additional C++ macros (`__cplusplus`, `__EXCEPTIONS`), namespaces, templates (instantiation modes `used`/`all`/`local`), precompiled headers, `libc++` for C++11/14.
