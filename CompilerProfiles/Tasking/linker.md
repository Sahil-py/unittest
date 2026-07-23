# Linker & Locating (TASKING TriCore)

Drives the CAN Do It **Linker** module. Cross-references: `linker_flags.json`, `runtime.md`, `build_process.md`, `executables.json`.

## The linker is a combined linker/locator (`ltc`)

- **Phase 1 — Link:** combine relocatable `.o` files + libraries into a single relocatable `.out` (resolve references, select library members).
- **Phase 2 — Locate:** assign absolute addresses using the **LSL** (Linker Script Language) file → absolute `.elf`.
- Can link *and* locate all programs for all cores of a board in a single run (multi-core/multi-processor "mpe").

Key terms: *absolute object file* (fixed addresses, loadable), *address space* (a core may have several, e.g. Harvard code/data), *architecture* (LSL description of a core's address spaces and buses).

## Library handling

- Search order: `--library-directory (-L)` paths → `LIBTC1V1_8` env → default `$(PRODDIR)/lib/tc18` (skipped with bare `-L` / `--ignore-default-library-path`).
- `--library=name (-l)` links `libname.a`.
- Extraction: the linker extracts a member only if it resolves a currently-unresolved reference. `--first-library-first`, `--no-rescan`, and `--whole-archive` change this. `--whole-archive=file` loads **all** members regardless of references.
- Force a symbol as unresolved (to pull in startup) with `--extern=_START (-e)`.
- Incremental linking: `--incremental (-r)` → `.out`; final pass without `-r` locates.

## LSL — Linker Script Language (structure)

An LSL file (`.lsl`, passed with `--lsl-file (-d)`) describes hardware and placement. It is C-preprocessed (`--define (-D)` for `#if`/`#ifdef`). Structure:

1. **Architecture definition** — a core's address spaces and internal bus structure (logical→physical translation).
2. **Derivative definition** — a specific chip built from architecture(s) + on-chip memory.
3. **Processor definition** — instantiates a derivative; for multi-core chips TASKING defines a `processor mpe { derivative = <chip>; }`.
4. **Memory definition** — physical memories: `memory name { mau=8; size=16k; type=rom|ram|nvram; map(dest=bus:mpe:fpi_bus, dest_offset=0x..., size=...); }`. External memory extends the on-chip memory from the architecture LSL.
5. **Section layout definition** — how input sections are placed in address spaces, their relative order, and run-time/load-time addresses. Includes multi-core locating, locating private code in ROM, and stack-size estimation.

Editing on-chip memory in Eclipse copies it into the project LSL and adds `#define __REDEFINE_ON_CHIP_ITEMS`.

The control program passes the correct LSL + core with `--lsl-core={tcn|vtc|tccs}`; the linker selects the core for a task with `--core=mpe:tcn|mpe:vtc|mpe:tccs (-C)`. Multiple tasks (one per core, or referencing MCS/8051 cores) via `--new-task`.

## Copy tables & initialization

- The linker generates a **copy table** listing source (ROM) → destination (RAM) address pairs of sections to copy at startup, plus entries to clear BSS. Startup code (`cstart*.c`) walks it.
- `_lc_cp` = start of copy table (only generated if referenced).
- Controls: `--no-rom-copy (-N)` (clear BSS but do not ROM-copy data), `--non-romable` (locate all ROM sections incl. copy table in RAM), `--user-provided-initialization-code (-i)` (no copy table; you init via linker labels — mutually exclusive with TASKING init).
- Section startup copy is also influenced by `#pragma section code_init/const_init/vector_init`.
- Long calls out of range: `--long-branch-veneers` inserts trampolines (veneers) in the `abs24` space.

## Linker labels (`_lc_*`)

The linker creates labels the application can reference; some are real section-boundary labels, others trigger data generation only when referenced. **Replace dots in section names with underscores** to reference them from C.

| Label | Meaning |
|---|---|
| `_lc_ub_name` / `_lc_b_name` | Begin of section `name` (also lowest address of stack/heap/copy-table). |
| `_lc_ue_name` / `_lc_e_name` | End of section `name` (first MAU past the section; highest stack/heap address). |
| `_lc_cb_name` / `_lc_ce_name` | Start / end address of an overlay section in ROM. |
| `_lc_gb_name` / `_lc_ge_name` | Begin / end of group `name` (emitted even if unreferenced). |
| `_lc_s_name` | Variable `name` mapped through memory in shared-memory situations. |
| `_lc_t_core_name` | Variable/linker-label `name` in a specific core, mapped to that core's address space (cross-core reference). Note: `__mcsram` externs get the `_lc_t_` prefix. |
| `_lc_cp` | Start of copy table (= `_lc_ub_table`). |
| `_lc_bh` / `_lc_eh` | Begin / end of heap (= `_lc_ub_heap` / `_lc_ue_heap`). |

Stack/heap space is only allocated when a corresponding `_lc_*` label is referenced by an input object.

## Output formats & map files

- Output: `--output (-o) [file][:format[:addr_size][,space]]` — `ELF` (default), `IHEX`, `SREC`, `BIN`. `--chip-output (-c)` produces one hex/bin file per ROM memory (used for PROM programmers / PIC modules); `--binfill`, `--hex-format`, `--hex-record-size` tune it.
- Map file: `--map-file (-M)` (`.map`, or `.mapxml` for Eclipse viewer); `--map-file-format (-m)` selects sections (call graph, removed sections, cross-refs, locate rules, memory usage, etc.). `--global-map-file` for a multi-task global map. `--lsl-dump` dumps the LSL part.

## Section naming reference (compiler → linker)

`section_type_prefix[.uncached][.core_association].module.symbol`. Prefixes: `.text` (code), `.zdata/.zrodata/.zbss` (near data/rom/bss), `.data/.rodata/.bss` (far), `.data_aN/.rodata_aN/.bss_aN` (aN). Interrupt/trap vectors: `.text[.inttabN].intvec.VEC`, `.text[.traptabN].trapvec.CLASS`, `.text[.hvtraptabN].hvtrapvec.CLASS`. See `memory_qualifiers.json` and `keywords.json`.

## Guidance for CAN Do It
- For on-target test executables, always supply a board LSL (or let `cctc` pick the derivative LSL) and the libraries; the copy table + startup handle `.data`/`.bss` init.
- Use `elfpatch` (see `executables.json`) for stub injection via section/symbol/data-reference rewriting when recompiling the module under test is undesirable.
- `--global-type-checking` at link time replicates the C compiler's cross-module type checking (like MIL linking) — useful for catching stub/prototype mismatches.
