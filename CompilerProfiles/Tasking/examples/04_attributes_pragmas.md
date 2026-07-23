# Examples — Attributes & Pragmas

Machine-readable: `parser_test_cases.json` (`attr-*`, `prag-*`). Reference: `../attributes.json`, `../pragmas.json`.

---
## `__attribute__((weak, alias))` — stub/mock enabler
**Input**
```c
void __f(){ /* real */ }
void f() __attribute__((weak, alias("__f")));
```
**Expected parser behaviour:** `f` is a weak alias of `__f`; resolves to `__f` unless overridden; weak binding lets user/test code override without duplicate-symbol errors.
**Expected AST:** `FuncDef{__f}; FuncDecl{f, attrs:[weak, alias('__f')], binding:weak, aliasTarget:'__f'}`
**Testing note:** weak + alias are the primary mechanism for overriding a function with a test double.

---
## `__attribute__((section))`
**Input**
```c
void foobar(void) __attribute__((section(".text.foobar")));
int  baz         __attribute__((section(".zbss.baz")));
```
**Expected parser behaviour:** verbatim GNU-style placement (no EABI prefix added). You supply the correct prefix yourself.
**Expected AST:** `FuncDecl{foobar, section:'.text.foobar'}; VarDecl{baz, section:'.zbss.baz'}`

---
## `__attribute__((overloadable))`
**Input**
```c
int f(int)    __attribute__((overloadable));
int f(double) __attribute__((overloadable));
int g(void){ return f(1) + f(1.0); }
```
**Expected parser behaviour:** allow two `f`s with different prototypes; resolve each call by best argument match (`f(1)`→`f(int)`, `f(1.0)`→`f(double)`); ambiguity/no-match → error. A normal same-named function would take precedence.
**Expected AST:** `OverloadSet{f} > FuncDecl{f(int)} FuncDecl{f(double)}; Call{f,[1]}->f(int); Call{f,[1.0]}->f(double)`

---
## `#pragma pack 2`
**Input**
```c
#pragma pack 2
typedef struct { unsigned char uc1; unsigned int ui1; unsigned short us1; } P;
#pragma pack 0
```
**Expected parser behaviour:** halfword-pack (disable LD.D/ST.D copy optimization); members at minimum halfword alignment; compute reduced padding for `sizeof`/`offsetof`. `#pragma pack 0` restores default.
**Expected AST:** `RecordDecl{P, pack:2} > FieldDecl{uc1,off:0} FieldDecl{ui1,off:2} FieldDecl{us1,off:6}`

---
## `#pragma section` renaming
**Input**
```c
#pragma section all "rename_1"
int x;                 /* .zdata.rename_1 */
#pragma section code "rename_2"
void fn(void){}        /* .text.rename_2 */
```
**Expected parser behaviour:** apply per-type section renaming; module/symbol names dropped unless `section_name_with_module`/`section_name_with_symbol`.
**Expected AST:** `VarDecl{x, section:'.zdata.rename_1'}; FuncDef{fn, section:'.text.rename_2'}`

---
## `__align(n)`
**Input**
```c
__align(4) int gv;    /* default would be 2 */
```
**Expected parser behaviour:** raise alignment to 4 (power of two; lower-than-default ignored with warning).
**Expected AST:** `VarDecl{gv, int, align:4}`
