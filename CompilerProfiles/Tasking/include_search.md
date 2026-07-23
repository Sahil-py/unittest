# Include Search (TASKING TriCore)

Drives CAN Do It **Project Import** (reconstructing include paths) and the **Parser** (resolving `#include`). Cross-references: `compiler_flags.json` (`--include-directory`, `--include-file`, `--no-stdinc`), `executables.json` (env vars).

## C compiler (ctc) search order

For `#include "file"` and `#include <file>`, the compiler searches in this order and stops at the first hit:

1. **Quoted includes only** (`#include "file"`): if the path is absolute, use it; otherwise look **relative to the directory of the current source file** (and any relative path given). *This step is skipped for `<...>` includes.*
2. Directories from **`--include-directory (-I)`** (C/C++ Compiler → Include Paths in Eclipse), in the order specified.
3. Directories in the environment variable **`CTCINC`**.
4. The **default include directory** relative to the installation directory — **unless `--no-stdinc`** is given.

### Worked example
```c
// test.c
#include <stdio.h>
#include "myinc.h"
```
Invoked as `ctc -Imyinclude test.c`:
- `stdio.h` (`<>`): search `myinclude` → `CTCINC` → default include dir.
- `myinc.h` (`""`): search directory of `test.c` → `myinclude` → `CTCINC` → default include dir.

## C++ compiler (cptc)
Same algorithm; environment variable is **`CPTCINC`**. C++ standard headers add the C++ include tree (`libc++` for C++11/14).

## Assembler (astc)
For `.INCLUDE 'file'` / `--include-file`:
1. Path in the assembly file and the directory of the assembly source.
2. `--include-directory (-I)` paths.
3. Environment variable **`ASTCINC`**.

## Pre-include files
- `--include-file=file,... (-H)` includes files at the **beginning of each source** before any other includes — equivalent to `#include "file"` at the top. Used e.g. to auto-include the SFR file.
- `--include-sfr-file` (control program) auto-includes `regCPU.sfr` (compiler) / `regCPU.def` (assembler) for the selected `--cpu`.

## Pragmas / options that change search behavior
- `#pragma stdinc` — while set, `#include` **ignores** `--include-directory` and `--no-stdinc`.
- `--no-stdinc` — do not search the default installation include directory (only your `-I`/env paths).

## SFR file location
- SFR files live in the `sfr` subdirectory of the standard include directory, named `regCPU.sfr` (e.g. `sfr/regtc49x.sfr`).
- Include via `--include-file=sfr/regtc49x.sfr`, or from source with `#include __SFRFILE__(__CPU__)` (expands to `<sfr/regtc49x.sfr>`), or include a peripheral-specific header (e.g. `sfr/tc49x/IfxWtu_reg.h`) for faster compilation.

## Guidance for CAN Do It
- During Project Import, collect `-I` paths (order-sensitive), `CTCINC`/`CPTCINC`/`ASTCINC` values, `--include-file` pre-includes, `--no-stdinc`, and the toolset default include dir (`$(PRODDIR)/...`).
- The parser must replicate the exact ordered search (including the "current source directory first, only for quoted includes" rule) so header resolution matches the real compiler — otherwise conditional code and type definitions can diverge.
