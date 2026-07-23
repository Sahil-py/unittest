# TASKING SmartCode — TriCore Compiler Knowledge Base

> Source of truth for TASKING TriCore support in **CAN Do It**.
> Derived from *TASKING SmartCode – TriCore User Guide*, MA260-800 (v10.2r1), Nov 29 2023.
> This is a **reverse-engineered compiler database**, not a manual summary. Machine-readable data lives in the JSON files; prose context lives in the `.md` files.

## What this compiler is

| Property | Value |
|---|---|
| Product | TASKING SmartCode, TriCore C/C++ toolset |
| Vendor | TASKING BV |
| Version | 10.2r1 |
| Target | Infineon TriCore (TC1.8 / AURIX), little-endian |
| Default core | `tc1.8` (defines `__CORE_TC18__`) |
| C standards | C90 / C99 / C11 / C17 (**default C17**) |
| C++ standards | C++11 / C++14 (**default C++14**) |
| Object format | ELF/DWARF |
| Non-standard keyword prefix | `__` (double underscore) |

## Toolchain executables (see `executables.json`)

| Exe | Role | Input → Output |
|---|---|---|
| `cctc` | **Control program** (recommended entry point) | `.c/.cc/.asm` → `.elf` |
| `ctc` | C compiler | `.c` → `.src` |
| `cptc` | C++ compiler | `.cc/.cpp` → `.ic` |
| `astc` | Assembler | `.src/.asm` → `.o` |
| `ltc` | **Linker/locator** (combined) | `.o/.a/.lsl` → `.elf` |
| `artc` | Archiver | `.o` → `.a` |
| `amk` / `mktc` | Make utilities | — |
| `hldumptc` | HLL object dumper | `.elf` → text |
| `elfpatch` | Section/symbol/data-ref patcher | `.o/.out/.a` |
| `elfstrip` | Strip debug/note sections | `.elf/.o` |

The default compile pipeline is **C → .src (ctc) → .o (astc) → .elf (ltc)**. Note that `ctc` emits *assembly*, not objects.

## File map of this knowledge base

| File | Powers | Contents |
|---|---|---|
| `compiler_profile.json` | Project Import, Compiler Launcher | identity, extensions, defaults |
| `executables.json` | Compiler Launcher, Linker | every tool, invocation, env vars |
| `compiler_flags.json` | Compiler Launcher | all 86 `ctc` options, categorized, UT-tagged |
| `linker_flags.json` | Linker | all 52 `ltc` options |
| `assembler_flags.json` | Compiler Launcher | all 38 `astc` options |
| `predefined_macros.json` | Parser, Preprocessor | predefined macros + parser seed set |
| `keywords.json` | Parser, AST Builder | every `__` keyword + parser rules |
| `pragmas.json` | Parser | every pragma + ignore/preserve flags |
| `attributes.json` | Parser, AST Builder | every `__attribute__` |
| `data_types.json` | AST Builder, Stub/Driver Gen | ABI sizes/alignment/limits |
| `memory_qualifiers.json` | Parser, Stub Gen | near/far/aN, core association |
| `intrinsic_functions.json` | Stub Generator | every intrinsic + host emulation strategy |
| `language_extensions.md` | Parser, AI Assistant | narrative of non-ISO features |
| `build_process.md` | Compiler Launcher | phase-by-phase build flow |
| `include_search.md` | Project Import, Parser | include search algorithm |
| `runtime.md` | Driver Gen, Linker | CRT, startup, libraries |
| `linker.md` | Linker | LSL, locating, linker labels |
| `parser_notes.md` | **Parser (most important)** | must-understand / may-ignore / preserve / transform |
| `unsupported_features.md` | Roadmap | hard-for-MVP features + priority |
| `examples/` | Parser tests, AI Assistant | input → expected behavior per feature |
| `MISSING_INFORMATION.md` | Roadmap | behavior the manual does not specify |

## The five facts that most affect a parser/ABI model

1. **`int` is 32-bit but only 16-bit aligned.** `long` is 32-bit; `long long` is 64-bit. Do not assume host `int` alignment. (`data_types.json`)
2. **Pointers are always 32-bit**, regardless of `__near`/`__far`/`__aN`. The one exception is circular pointers (`__circ`), which are **64-bit**.
3. **`char` is signed by default** (`--uchar` flips it). Plain `int` bit-fields are **unsigned** by default (`--signed-bitfields` flips them).
4. **Memory qualifiers are not part of the type** — they cannot appear in typedefs, casts, struct members, or function return types. They are placement metadata on the *definition*.
5. **Intrinsics have no linkable definition.** On the real toolchain they inline to instructions; on a host build they are undefined and must be stubbed (`intrinsic_functions.json`).

## Extension surface at a glance

- **Extra types:** `_Float16`, `__fract`/`__sfract`/`__laccum`, `__packb`/`__packhw`/`__pack2hw`, `_Complex`/`_Imaginary`.
- **Type qualifiers:** `__sat`, `__circ`, `__no_qword`, `__unaligned`, `__sfrbit16/32/64`, `_Atomic`.
- **Memory qualifiers:** `__near`, `__far`, `__a0/__a1/__a8/__a9`, `__mcsram`, `__share/__privaten/__clone`.
- **Function qualifiers:** `inline`, `__noinline`, `__indirect`, `__stackparm`, interrupt/trap family, `__syscallfunc`, `__vector_table`, `__vm`, `__enable_`, `__bisr_`.
- **Placement/attributes:** `__at()`, `__align()`, `__packed__`, full `__attribute__` set.
- **Inline asm:** `__asm()` with GCC-style constraints.
- **~250 intrinsic functions** across min/max, fractional, packed/SIMD, interrupt, register, bit-field, atomic, CRC, cache and misc categories.
