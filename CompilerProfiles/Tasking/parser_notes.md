# Parser Implementation Notes (TASKING TriCore)

> The single most important file for the CAN Do It Parser and AST Builder. Written from the perspective of someone building a C parser/preprocessor that must accept TASKING TriCore source and produce a correct AST for stub/driver/skeleton generation. Cross-references: `keywords.json`, `pragmas.json`, `attributes.json`, `data_types.json`, `memory_qualifiers.json`, `intrinsic_functions.json`, `predefined_macros.json`.

## 0. Ground rules

- **All TASKING-specific keywords begin with `__` (two underscores).** A tokenizer can recognize the extension surface by this prefix (plus the ISO-spelled `inline`, `_Bool`, `_Atomic`, `_Float16`, `_Complex`, `_Imaginary`).
- Extensions are **disabled** by `--language` (C, no flags) or `--strict` (C++). **Attributes are not disabled by `--strict`.** If CAN Do It imports a project built with `--strict`, treat `__fract`/`__packb`/`__near`/... as ordinary identifiers/errors.
- The grammar is otherwise ISO C17 (default) — pick the standard from `--iso` and set `__STDC_VERSION__` accordingly.

## 1. Things the parser MUST understand (semantics change if wrong)

| Feature | Why it matters | Reference |
|---|---|---|
| ABI type sizes/alignment | `int` 32-bit/16-bit-aligned, `long long` 64-bit, pointers 32-bit, `char` signed | `data_types.json` |
| `char`/bit-field signedness options | `--uchar`, `--signed-bitfields` change value semantics | `data_types.json` |
| Extra arithmetic types | `_Float16`, `__fract/__sfract/__laccum`, `__packb/__packhw/__pack2hw` participate in typing and promotion | `data_types.json`, `keywords.json` |
| `__sat` qualifier | Changes arithmetic to saturating; propagates through expressions like `unsigned` | `keywords.json` |
| `__circ` | Circular pointers are **64-bit**; affects `sizeof`/layout; pointer arithmetic wraps | `keywords.json` |
| `__packed__` / `#pragma pack 2` / `__attribute__((packed))` | Struct layout (padding/sizeof/offsetof) | `data_types.json`, `pragmas.json` |
| `__unaligned` | 1-byte alignment; pointer compatibility warnings | `keywords.json` |
| `__at(addr)` | Absolute placement of globals/functions | `keywords.json` |
| `__stackparm` | Calling convention (all args on stack) + function-pointer type; **codegen/marshaling correctness** | `keywords.json`, `runtime.md` |
| `__attribute__((overloadable))` | Name is **no longer unique**; needs argument-based overload resolution | `attributes.json` |
| `__attribute__((alias(...)))` / `__attribute__((weak))` / `#pragma weak` / `#pragma alias` | Symbol identity and override — essential for stub/mock resolution | `attributes.json`, `pragmas.json` |
| `__syscallfunc(TIN)` | The *call site* becomes a trap, not a normal call | `keywords.json` |
| Predefined macros | Conditional compilation resolves differently if the seed set is wrong | `predefined_macros.json` |
| `_Atomic` + implicit `uncached` | C11 atomics supported; atomic vars imply `uncached` section prefix | `keywords.json` |

## 2. Things the parser MAY ignore (no effect on host functional behavior)

These are **placement / codegen / optimization / diagnostics** hints. Skip them (or record as metadata) without affecting the AST's observable semantics:

- Memory qualifiers `__near __far __a0 __a1 __a8 __a9 __mcsram` — pointers are 32-bit regardless, so pointer *types* are unaffected.
- Core-association qualifiers `__share __privaten __clone` and pragmas `code_core_association`/`data_core_association`.
- Interrupt/trap decoration for **host testing**: `__vector_table` `__vm` `__enable_` `__bisr_`, and (for the *call* semantics) the `__interrupt*/__trap*/__hvinterrupt*/__hvtrap` qualifiers — the function body is normal C; only prologue/epilogue and placement differ. (Keep the vector/class numbers as metadata.)
- `__indirect`, `#pragma indirect`, `#pragma switch`, `#pragma optimize/endoptimize`, `#pragma tradeoff`, `#pragma unroll_factor`, `#pragma loop_alignment`, branch/assume hints.
- `__align()` / `#pragma align` unless struct layout matters for the test.
- Most attributes tagged `unitTestingCanIgnore:true` in `attributes.json` (`const`, `pure`, `leaf`, `malloc`, `noreturn`, `used`, `unused`, `protect`, `flatten`, `format`, `section`, `uncached`, `jump`, `always_inline`, `noinline`).
- `#pragma message`, `#pragma warning`, `#pragma nomisrac`, `#pragma object_comment`, `#pragma profile/profiling`, `#pragma protect`.

> Rule of thumb: if the field says `unitTestingCanIgnore: true` and `mustPreserve: false` (pragmas) / `layoutAffecting: false` (attributes), the parser can drop it after recording metadata.

## 3. Things the parser SHOULD preserve (carry into the AST / regenerate)

- Struct/union layout modifiers: `__packed__`, `__unaligned`, `__align()`, `#pragma pack`, `__attribute__((packed/aligned))`.
- Absolute placement `__at()` (needed for memory-mapped register tests).
- Symbol binding/identity: `weak`, `alias`, `#pragma alias`, `#pragma weak`, `export`, `if_jump_tab`, `pic_call`.
- Type qualifiers that change results: `__sat`, `__circ`, `_Atomic`, `__no_qword` (pointer-conversion restriction).
- Interrupt/trap **metadata** (vector number, class, fast/8-byte, hypervisor) even when the qualifier itself is stripped from the driver.
- `#pragma pack`, `#pragma clear/noclear` (init semantics), `#pragma macro/nomacro`, `#pragma stdinc`, `#pragma extension isuffix`.

## 4. Things the parser SHOULD transform (rewrite to ISO C for a host build)

| From | To |
|---|---|
| `inline` (TASKING = always-inline) | ISO `inline` / drop when instrumenting for coverage |
| `__noinline` / `__attribute__((noinline))` | keep as `__attribute__((noinline))` or drop |
| `__align(n)` / `__attribute__((__align(n)))` | `_Alignas(n)` / `__attribute__((aligned(n)))` |
| `__packed__` | `__attribute__((packed))` |
| memory qualifiers `__near`/`__far`/`__aN` | delete (no host meaning) |
| interrupt/trap qualifiers | delete, expose function as plain `void f(void)` for the driver |
| intrinsics `__xyz(...)` | link against the **intrinsics emulation library** (see §6) |
| `_Float16` | host `_Float16` if available, else a 16-bit-storage shim promoting to `float` |
| `__fract/__sfract/__laccum`, `__packb/...` | fixed-point / packed-lane emulation types |

## 5. Conditional compilation & built-in macros

- Seed the preprocessor with the recommended set in `predefined_macros.json → recommendedSeedForParser`. At minimum: `__CTC__=1`, `__TASKING__=1`, `__CORE_TC18__`, `__STDC_VERSION__` matching `--iso`, `__STDC_HOSTED__=0`, `__STDC_NO_ATOMICS__=0`, `__STDC_NO_THREADS__=1`, `__DOUBLE_FP__=1`, `__DSPC__=1`, and `__FPU__` when the target has an FPU.
- `__CPU__` / `__CPU_<X>__` / `__SFRFILE__(...)` are only defined when a `--cpu` is supplied (i.e. via `cctc`). Do not seed them for bare `ctc` projects.
- `__PIC__=12` only for `--pic=A12` builds. `__PROF_ENABLE__` only under `--profile`.
- `__SFRFILE__(cpu)` is **function-like** and used as `#include __SFRFILE__(__CPU__)` → `<sfr/regtc49x.sfr>`. The parser must expand it to locate the SFR header.
- `--define`/`--undefine` on the command line and `#pragma macro/nomacro` alter the macro environment; honor them.
- Standard macros `__FILE__ __LINE__ __TIME__` cannot be `#undef`'d.

## 6. Intrinsics — the critical stub surface

- Intrinsics are recognized by the compiler and **inlined to instructions**; there is **no object file** to link for most of them.
- On the real TASKING toolchain, test harnesses compiled with `ctc` resolve intrinsics natively — nothing to do.
- On a **host (GCC/Clang) build**, every intrinsic used by the code under test is an **undefined symbol** and must be provided by a CAN Do It "intrinsics emulation" header/library. `intrinsic_functions.json` gives a `replacementStrategy` for each.
- A few are **macros** (`__getbit`, `__putbit`) or **library built-ins** (`__builtin_memcpy/memset/strcpy`) and can be redirected via headers.
- Alignment/immediate constraints (e.g. word-aligned operands, constant `bits`) are documented per-intrinsic; the parser should not reject them but the emulation must respect them for correct results.

## 7. Tokenization notes

- `__asm( "template" : outputs : inputs : clobbers )` — the template is a **string**; do **not** tokenize the assembly text. Capture the three optional colon-separated operand lists. Constraint chars: `a d e b q m i` and a bare `number` (matching operand). `&` marks early-clobber. Newlines/tabs (`\n`,`\t`) are literal in the template.
- `_Pragma("...")` is equivalent to `#pragma ...` and can carry a `label:` prefix.
- Label pragmas: `#pragma lab1:optimize P` attaches to the statement after `lab1:`.
- Shift-JIS Kanji in strings requires `--language=+kanji` (`-Ak`); without it, a `0x5c` second byte conflicts with `\`. Kanji in comments is always allowed. First byte `0x81-0x9f`/`0xe0-0xef`, second `0x40-0x7e`/`0x80-0xfc`.
- `__bitsizeof(obj|type)` is an operator (like `sizeof`) returning **bits**.
- Imaginary constants: with `#pragma extension isuffix`, a trailing `i` on a float constant makes it `_Imaginary` (e.g. `0.5i`).
- GNU C mode (`--language=+gcc`) enables `__FUNCTION__`, statement expressions and other GNU features; enable those grammar paths when the flag is set.

## 8. Function-related semantics for driver/skeleton generation

- **Calling convention** (see `runtime.md`): first args in `D4,D5,E4,D6,D7,E6,A4,A5,A6,A7` (≤4 arithmetic + ≤4 pointers); 64-bit args in even/odd data pairs; structs/unions ≤8 bytes in a data register/pair, larger via stack; returns in `D2`(≤32b)/`D2:D3`(≤64b)/`A2`(pointer); >64-bit returns via caller-allocated area whose address is passed in `A4`.
- `__stackparm` overrides all of the above (everything on the stack) and sets the LSB of the function pointer.
- Overloadable functions (`__attribute__((overloadable))`) require argument-based resolution; a normal same-named function wins.
- Class-6 `__syscallfunc` handlers may take args and return values (unlike other traps); route calls to the `__trap(6)` handler.
