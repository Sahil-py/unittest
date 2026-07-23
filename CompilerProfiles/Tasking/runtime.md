# Runtime, CRT & Startup (TASKING TriCore)

Drives CAN Do It **Driver Generator** (calling convention, `main`, varargs), **Linker** (library selection), and **Stub Generator** (which symbols exist). Cross-references: `runtime`/`intrinsic_functions.json`, `executables.json`, `linker.md`.

## Runtime libraries

`cctc` / Eclipse auto-select libraries by options. Search order: `--library-directory (-L)` → `LIBTC1V1_8` → default `$(PRODDIR)/lib/tc18`.

| Library | Description |
|---|---|
| `libc[w].a`, `libc[w]_fpu.a` | C libraries. `w` = wide-char support (C++ with `--c++=11/14`); `_fpu` = with FPU instructions (default; `--fp-model=-soft`). |
| `libfp[t].a`, `libfp[t]_fpu.a` | Floating-point libraries (FP functions needed by the compiler). `t` = trapping (`--fp-model=+trap`); `_fpu` = FPU instructions. |
| `librt.a` | Run-time library (other run-time functions needed by the compiler). |
| `libpb.a` / `libpc.a` / `libpct.a` / `libpd.a` / `libpt.a` | Profiling libs: block/function counter / call graph / call graph+timing / dummy / function timing. |

- MIL library variants exist as `.ma` (for C and profiling libraries) — used with `--mil-link`.
- Library sources ship as self-extracting executables in `lib/src`, `lib/src.*`.
- **Trapping FP** (`libfpt*`): floating-point exceptions can be handled by an app trap handler; `except.h` defines the interface. `except.c` aliases `fegetenv/fesetenv/feclearexcept/feraiseexcept/fetestexcept` to `_fp_*` functions.
- **PIC/PID** (`--pic=A12`): only a limited set of libraries/functions is available.

## Standard headers (C11/C17 library)

`assert.h cinit.h clock.h complex.h cstart.h ctri.h ctype.h wctype.h dbg.h errno.h etsimath.h except.h fcntl.h fenv.h float.h inttypes.h stdint.h io.h iso646.h limits.h locale.h malloc.h math.h tgmath.h setjmp.h sevt.h signal.h stdalign.h stdarg.h stdatomic.h stdbool.h stddef.h stdio.h stdlib.h stdnoreturn.h string.h time.h typeinfo.h uchar.h unistd.h vt100.h wchar.h wctype.h` — plus wide-char parallels in `wchar.h`.

TASKING-specific headers of note for testing:
- `cstart.h` / `cstart_tcx.h` — startup configuration macros (see below).
- `cinit.h` — copy-table / initialization structures.
- `ctri.h` — TriCore-specific declarations.
- `sevt.h` — Single Entry Vector Table support (`_sevt_isr_install`, etc.).
- `dbg.h` — File System Simulation / debug I/O.

## C startup code (CRT)

Required to build a runnable executable. Provided as `cstart.c`/`cstart.h` (core 0) and `cstart_tcn.c`/`cstart_tcn.h` (core n). Copies of `lib/src/cstart*.c` and `include/cstart*.h` are added to the project.

Startup responsibilities:
1. **Initialization** — before `main()`: initialize processor registers and C variables (copy `.data` from ROM to RAM via the copy table; clear `.bss`/near-BSS).
2. **Exit** — controls shutdown after `main()` returns.
3. **Trap vector table** — default trap vectors.

Multi-core: startup for core 0 calls each additional core's start symbol via a cross-task linker symbol. Entry point for core n is `_start_tcn` (or `__lc_t_tcn___start_tcn_no_vtc` when `__NO_VTC` is defined). Core 0's `_start` is declared `static void __noinline__ __noreturn__ __jump__ _start(void);` — the compiler generates `j _start`.

### Startup configuration macros (in cstart.h)
- `__BIV_8BYTE_INIT` — configure 8-byte interrupt vector spacing in the Base Interrupt Vector (per core). Must match the spacing implied by `__interrupt8*` usage (compiler cannot check).
- `__BIV_SINGLE_INIT` — enable Single Entry Vector Table (SEVT).
- Startup registers are configured on the *Startup Registers* Eclipse page (write-access to other cores' DSPR/PSPR/DLMU/LMU, etc.).

## Calling convention (for Driver Generator)

**Parameter registers:** `D4, D5, E4, D6, D7, E6, A4, A5, A6, A7` — up to 4 arithmetic types and 4 pointers passed in registers.
- 64-bit args go in an even/odd data register pair (E-register). Registers skipped for alignment are reused by later 32-bit args.
- Structs/unions ≤ 8 bytes → a data register or data pair; larger → stack.
- Remaining args on the stack, pushed in reverse (first at lowest address; first stack param at `SP+0`). All stack args aligned to 4 bytes.

**Return values:**
| Return type | Register |
|---|---|
| Arithmetic/struct/union ≤ 32 bits | `D2` |
| Arithmetic/struct/union ≤ 64 bits | `D2:D3` (`E2`) |
| Pointer | `A2` |
| Circular pointer | `A2:A3` |
| > 64 bits | caller-allocated "return area"; its address passed implicitly in `A4` |

**`__stackparm`** overrides all of this: every argument passed via the stack; taking a `__stackparm` function's address sets the pointer LSB (hardware ignores it) so such pointers are identifiable at runtime. Needed for indirect calls without a valid prototype. (Not in the C++ compiler.)

**Register roles:** `D0/D1/D3` scratch, `D2` arith return, `D4-D7` params, `D8-D15` saved; `A0/A1/A8/A9` global (system), `A2` pointer return, `A3` scratch, `A4-A7` params, `A10` stack pointer, `A11` link register, `A12-A15` saved. Stack pointer alignment 8 bytes; stack grows downward.

## Varargs
`va_start` uses the intrinsic `__dotdotdot__()` (returns the stack offset to the variadic list). On a host build, use the host `<stdarg.h>` machinery.

## Interrupt/trap runtime
- ISR ends with `RFE` (vs `RET`); lower context saved/restored via `SVLCX`/`RSLCX` when needed. Hypervisor ISR returns via `RFH`/`RFE`.
- Trap entry places the Trap Identification Number (TIN) in `d15`; read anywhere with `__get_tin()`.
- `__enable_`/`__bisr_()` re-enable interrupts at ISR entry (ENABLE/BISR).
- SEVT: `_sevt_isr_install(irpn, &fn, core)`; SEVT ISR handler at vector entry 64; per-core arrays `_sevt_isrs_tcN[]`.

## Guidance for CAN Do It
- To run tests **on target**, link `cstart*.c`, the appropriate libraries, and a board LSL — `cctc` does this automatically; do not hand-roll unless suppressing with `--no-default-libraries`.
- To run tests **on host**, replace CRT/startup entirely with the host runtime; provide the intrinsics emulation library (`intrinsic_functions.json`) and shim any TASKING-only headers (`ctri.h`, SFR files, `sevt.h`).
- The Driver Generator does not need to model the register-level convention for a **host** build (host ABI applies) but **must** for on-target indirect calls and for any `__stackparm` function.
