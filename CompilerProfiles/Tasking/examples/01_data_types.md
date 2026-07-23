# Examples — Data Types

Machine-readable versions in `parser_test_cases.json` (ids `dt-*`). ABI facts in `../data_types.json`.

---
## `__fract` (Q31 fractional)
**Input**
```c
__fract f, f1, f2;
void g(void){ f1 = 0.5; f2 = 0.242; f = f1 * f2; }
```
**Expected parser behaviour:** `__fract` = 32-bit, Q31, always saturated. `0.5`/`0.242` typed `__fract`. `*` = saturating fractional multiply. `sizeof(__fract)==4`, align 4.
**Expected AST:** `VarDecl{f,__fract} ...; BinOp{*, f1, f2}:__fract(saturating)`

---
## `__packb` (4×char SIMD)
**Input**
```c
__packb add4(__packb a, __packb b){ return a + b; }
```
**Expected parser behaviour:** `__packb` = 32-bit, 4 signed-char lanes. `+` is lane-wise (target `add.b`). `sizeof==4`, align 2.
**Expected AST:** `FuncDef{add4, ret:__packb} > Return{BinOp{+,a,b}:__packb(lanewise)}`

---
## `_Float16` (half precision, storage-only)
**Input**
```c
_Float16 h; float f;
void g(void){ f = h; h = 1.0f; }
```
**Expected parser behaviour:** 16-bit storage; promotes to `float` in expressions; float↔_Float16 are explicit conversions (runtime `__f_hptof`/`__f_ftohp` or HW). `sizeof==2`. Not in C++ compiler.
**Expected AST:** `Assign{f, Convert(_Float16->float, h)}; Assign{h, Convert(float->_Float16, 1.0f)}`

---
## `__bitsizeof`
**Input**
```c
int n = __bitsizeof(int);   /* 32 */
```
**Expected parser behaviour:** unary `sizeof`-like operator returning **bits**.
**Expected AST:** `VarDecl{n, init: BitSizeOf(int)=>32}`

---
## `__unaligned` and `__packed__`
**Input**
```c
struct __packed__ { char c; int * i; } s1;   /* sizeof 5, no padding */
struct { char c; __unaligned int i; } s2;     /* i at offset 1 */
```
**Expected parser behaviour:** `__packed__` marks every member `__unaligned` (1-byte align, no gaps); model reduced layout for `sizeof`/`offsetof`.
**Expected AST:** `RecordDecl{s1, attrs:[packed]} > FieldDecl{c:char,off:0} FieldDecl{i:ptr(int),quals:[__unaligned],off:1}`

---
## `__sat`
**Input**
```c
__sat int si = 0x7FFFFFFF; int i = 0x12345;
/* si + i -> saturated int */
```
**Expected parser behaviour:** `__sat` only on `int`; propagates like `unsigned`; result type is saturating.
**Expected AST:** `BinOp{+, si, i}:__sat int (saturating)`

---
## `__circ`
**Input**
```c
static __fract __circ buf[10];
__fract __circ * p = buf;   /* p is 64-bit */
```
**Expected parser behaviour:** circular buffer (base aligned to access width); `p` is a **64-bit** circular pointer; pointer arithmetic wraps, integer indexing does not. Auto circular buffers illegal (use `static`).
**Expected AST:** `VarDecl{buf, array[10] __fract, quals:[__circ], static}; VarDecl{p, circptr(__fract), sizeof:8}`
