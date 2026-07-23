# Build Process (TASKING TriCore)

How source becomes an executable. Drives the CAN Do It **Compiler Launcher** and **Linker** modules. Cross-references: `executables.json`, `compiler_flags.json`, `linker_flags.json`, `assembler_flags.json`, `include_search.md`, `runtime.md`, `linker.md`.

## Overall pipeline

```
 .c ──ctc──▶ .src ──astc──▶ .o ─┐
 .cc ─cptc─▶ .ic ──ctc──▶ .src ─┤
 .asm ─────────────────────────▶ astc ─▶ .o ─┤
                                              ├─ ltc (link) ─▶ .out ─ ltc (locate) ─▶ .elf (+ .map)
 .a (libraries) ──────────────────────────────┘
 .lsl (linker script) ────────────────────────▶ ltc
```

The **control program `cctc`** orchestrates this. Verbose (`cctc -v test.c`) reveals the real invocations:
```
+ path/ctc  -o cc3248a.src test.c
+ path/astc -o cc3248b.o cc3248a.src
+ path/ltc  -o test.elf -dextmem.lsl -ddefault.lsl --map-file cc3248b.o "-Lpath/lib/tc1" -lc -lfp -lrt
```
Intermediate files get unique names and are deleted unless `--keep-temporary-files (-t)`.

## Compilation (ctc) — phases

**Frontend** (runs per module, in memory; single pass over input → fast):
1. **Preprocessor** — includes files, expands macros (string manipulation, ISO C preprocessor).
2. **Scanner** — tokens.
3. **Parser** — syntactic + semantic analysis → **MIL** (Medium-level Intermediate Language).
4. **Frontend optimizer** — target-independent transforms on MIL.

**Backend** (runs after a whole module/set is processed → better optimization):
1. **Instruction selector** — MIL → **LIL** (Low-level IL; ~1 op per instruction).
2. **Peephole / scheduler / software pipelining** — replace/rearrange/delete instructions.
3. **Register allocator** — assign physical registers; spill to stack when needed.
4. **Backend optimizer** — target-independent + dependent optimizations on LIL.
5. **Code generation/formatter** — LIL → assembly (`.src`).

### MIL linking (whole-program)
- `--mil` writes optimized MIL to `.mil`; `--mil-split` also writes per-input `.ms` files. `ctc` accepts `.mil`/`.ms` as input.
- `cctc --mil-link` links MIL of all inputs + MIL libraries into one module, re-optimized. Enables stronger cross-module optimization and type checking (interacts with `--uchar`, `--global-type-checking`).

## Assembly (astc)
- Translates `.src`/`.asm` → relocatable ELF `.o`.
- Compiler-generated `.src` is **always assembled case-sensitive**.
- Uses the TASKING assembler preprocessor by default (`--preprocessor-type`).
- Optimizations: generic-instruction selection, instruction-size optimization (`--optimize=gs` default).

## Linking + locating (ltc) — two phases
- **Phase 1 (Link):** combine `.o` + libraries into one relocatable `.out` (resolve symbols, select library members).
- **Phase 2 (Locate):** assign absolute addresses per the **LSL** script → absolute `.elf`. Can link/locate all cores of a board at once.
- Incremental: `--incremental (-r)` stops after linking (produces `.out`); re-link later; final pass without `-r` locates.
- Startup extraction: if startup is in a library, force it with `--extern=_START`.
- See `linker.md` for LSL, copy tables, veneers, linker labels.

## Libraries (see runtime.md)
`cctc` auto-selects `libc[w][_fpu].a`, `libfp[t][_fpu].a`, `librt.a`, plus profiling libs, based on options (`--fp-model`, `--c++`, `--profile`). `--no-default-libraries` suppresses this. Library search: `--library-directory (-L)` paths, then `LIBTC1V1_8`, then default `$(PRODDIR)/lib/tc18` (unless `-L`/`--ignore-default-library-path`).

## Dependency generation
- `--preprocess=+make (-Em)` — emit make dependencies to stdout instead of compiling.
- `--dep-file[=file]` — emit dependencies **in addition** to normal output (default `.d` per input; combined if a file is named).
- `--dep-format={amk|gnu}` — escaping style. `--make-target=name` overrides the target name.

## Executable / output formats
- Default output: ELF/DWARF `.elf`.
- Additional formats via linker `--output` / `--chip-output (-c)`: Intel Hex (`IHEX`), Motorola S-records (`SREC`), Binary (`BIN`), with address-size options. `--format` on `cctc` selects the driver output format.

## Recommended CAN Do It invocation pattern
For a self-contained test build, prefer the control program and pass tool-specific options through:
```
cctc --core=tc1.8 --cpu=<cpu> -g -O0 --tradeoff=0 \
     -D<seed macros> -I<paths> \
     <unit>.c <test_main>.c <stubs>.c \
     -o <test>.elf -d<board>.lsl --map-file
```
Use `--pass-c=`, `--pass-assembler=`, `--pass-linker=` (`-Wc`, `-Wa`, `-Wl`) to inject options the driver does not expose. Use `-O0 --tradeoff=0` and `--optimize=-inline` when instrumenting for coverage so functions stay independently addressable/interceptable.
