# Missing Information Report — TASKING TriCore KB

Compiler behaviour that CAN Do It needs but that the *TASKING SmartCode – TriCore User Guide* (v10.2r1) does **not** fully specify. These must be discovered experimentally (compile-and-inspect, read generated `.src`/`.o`/map files) or from other TASKING documents (EABI, LSL Reference, Instruction Set Manual, C Library / `List of Error Messages`). Prioritized for MVP.

## A. Must discover experimentally (P1 — blocks correct parsing/ABI)

1. **Exact default `--cpu`/`--core` predefined-macro matrix.** The guide gives the pattern (`__CORE_<X>__`, `__CPU_<X>__`) and the tc1.8 default, but not the complete list of supported CPUs/cores and which macros/`__FPU__`/silicon-bug flags each implies. → Enumerate via `cctc --cpu-list` and `processors.xml`; capture per-CPU macro set with `ctc -E -dM`-style dumps.
2. **Full predefined-macro dump.** The manual lists the documented macros but a real compiler defines more (feature/limit macros, `__SIZEOF_*__`-style, GNU macros under `--language=+gcc`). → Capture with an empty-file preprocess showing all defined macros.
3. **Bit-field allocation order & straddling rules.** Signedness of plain `int` bit-fields is documented (unsigned default) but exact allocation direction (LSB-first for little-endian assumed), straddling across storage units, and zero-width behaviour are not spelled out. → Verify with `offsetof`/`__bitsizeof` probes.
4. **`enum` underlying-type selection precedence.** "Smallest suitable" is stated but tie-breaking (signed vs unsigned when values fit both) and negative-value handling need confirmation. → Probe `sizeof`.
5. **Struct halfword/word packing edge cases.** Auto-halfword-packing depends on member set and `--tradeoff`; exact padding for mixed types, nested structs, and arrays of packed structs is under-specified. → Generate `.src`/HLL dump and compare `sizeof`/offsets.
6. **Default `--default-near-size` value across configs.** Documented default is 8 for the compiler, but Eclipse/board defaults and interaction with `--immediate-in-code` thresholds should be confirmed per project template.

## B. Should discover (P2 — affects stubs/drivers/linking)

7. **Complete intrinsic list & exact prototypes.** The guide covers most intrinsics but says to use `ctc --help=intrinsics` for the authoritative list. Several families are summarized ("+ many *vm variants"). → Dump `--help=intrinsics` and reconcile with `intrinsic_functions.json`.
8. **Name mangling scheme (C++).** The linker "decodes symbols conform the IA64 ABI"; the exact mangling for TASKING C++ (and any TASKING-specific decorations, `__stackparm` pointer LSB) is not documented here. Needed for C++ stub/driver symbol matching. → Inspect `.o` symbol tables.
9. **`asm`/inline-asm register-pair and constraint corner cases.** Behaviour when a `.regnum` index is invalid, or when `m`/`i` constraints interact with optimization, is only partially described. → Empirical.
10. **Copy-table binary format & startup contract.** `cinit.h`/`_lc_cp` exist but the on-disk copy-table record format and the exact startup walk are in `cstart*.c`, not the guide. Needed to emulate init on host or to relocate. → Read `lib/src/cstart*.c` and `cinit.h`.
11. **LSL grammar details.** The guide teaches LSL by example; the full grammar (all keywords, `map` options, section-layout selectors, `group`/`cluster`/`select` semantics) is in the separate *Linker Script Language* reference. Needed only if CAN Do It parses LSL rather than reusing vendor files. → Obtain LSL Reference.
12. **Diagnostic message catalogue.** Error/warning numbers (e.g. `W594`, `E289`, `F105`) are referenced but the full list is in a separate *List of Error Messages*. Needed to classify tool output. → Obtain that document or scrape `--diag=all`.
13. **Exact library reentrancy & heap/`__alloc` semantics.** Section 14.2 (C Library Reentrancy) exists in the manual but was not extracted here; needed for multi-threaded/interrupt-safe stub decisions. → Read §14.2; also `malloc.h`/`__alloc`/`__free` heap layout.
14. **`va_arg`/varargs stack layout.** `__dotdotdot__` returns a stack offset, but the precise varargs ABI (alignment, promotion of small types, struct-by-value) needs the EABI. → EABI §2.2, empirical.
15. **`_Float16`/fractional/packed exact rounding & saturation semantics.** Enough is given to model roughly; exact rounding modes for conversions and saturation boundaries (esp. `__laccum`) need EABI/DSP-C confirmation for bit-accurate emulation.

## C. Nice to have (P3 — completeness)

16. **Section attribute full set** (`concat`, `clustered`, `protect`, `overlay`, `romdata` flags) and how the assembler `.sdecl`/`.sect` attributes map to linker behaviour — partly in the assembler-directives chapter (not fully extracted).
17. **Assembler directives & controls catalogue.** Chapter 3.9 (§Assembler Directives and Controls) lists ~40 directives and controls; only option-level detail was extracted. Needed if CAN Do It generates or parses `.asm`. → Extract Chapter 3.9.
18. **amk/mktc makefile language.** Rule/macro/function/conditional syntax is in Chapter 8.2/8.3; only summarized here. Needed only if CAN Do It integrates with TASKING make.
19. **Debugger / FSS interface** (Chapter 9) — relevant only for on-target execution and I/O capture during test runs.
20. **PIC/PID descriptor-table layout** (Chapter 13) — needed only if supporting position-independent test modules.
21. **CPU silicon-bug list** (Chapter 19) — the concrete `CPU_TC.nnn` numbers and their codegen impact; only the option/pragma mechanism was captured.
22. **CERT C / MISRA C rule-to-check mapping** (Chapters 20 / §4.7) — needed if CAN Do It surfaces static-analysis results; the guide defers to `--diag=cert`/`--diag=<mnemonic>`.

## How to close these gaps (recommended procedure)

- **Macro/typedef discovery:** `ctc --help=typedefs`, `ctc --help=pragmas`, `ctc --help=intrinsics`, and preprocess an empty TU to dump predefined macros for each `--cpu`/`--iso`/`--fp-model` combination CAN Do It supports.
- **ABI/layout discovery:** compile probe files exercising every type/struct/bit-field and read the generated `.src` and `hldumptc` HLL dump; compare `sizeof`/`__bitsizeof`/`offsetof`.
- **Symbol/mangling discovery:** assemble and inspect `.o` symbol tables (`hldumptc`, `artc -t -s1`).
- **Runtime discovery:** read the shipped `lib/src/cstart*.c`, `cinit.h`, `ctri.h`, and SFR headers directly.
- **Reference docs to acquire:** TriCore EABI, TASKING *Linker Script Language*, *List of Error Messages*, *TriCore Instruction Set Manual*, and the C Library reference.

> None of these gaps block the P1 knowledge base already delivered (types, keywords, qualifiers, attributes, pragmas, macros, intrinsics, flags, build/link/runtime model). They are refinements required for **bit-accurate emulation, C++ symbol matching, and full static-analysis/diagnostic integration.**
