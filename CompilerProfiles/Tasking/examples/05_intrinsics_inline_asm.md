# Examples — Intrinsics & Inline Assembly

Machine-readable: `parser_test_cases.json` (`intr-*`, `asm-*`). Reference: `../intrinsic_functions.json`, `../parser_notes.md` §6–7.

---
## `__min` (simple intrinsic)
**Input**
```c
int x; void g(void){ x = __min(4,5); }
```
**Expected parser behaviour:** recognize `int __min(int,int)` as an intrinsic (no library symbol). Target inlines to `min`. **Host build:** provide a stub `int __min(int a,int b){return a<b?a:b;}`. Constant-fold if desired.
**Expected AST:** `Assign{x, CallIntrinsic{__min, [4,5]}:int}`

---
## `__mfcr` / `__mtcr` (Core SFR access)
**Input**
```c
#include "sfr/regtc49x.sfr"
int get_bhv(void){ return __mfcr(BHV); }
```
**Expected parser behaviour:** `__mfcr(int)->int` reads a CSFR; `BHV` resolves from the SFR header. **Host:** emulate a CSFR register file.
**Expected AST:** `FuncDef{get_bhv} > Return{CallIntrinsic{__mfcr,[BHV]}:int}`
**Note:** needs the SFR header for the `--cpu` in use (`include_search.md`).

---
## `__getbit` / `__putbit` (macros over intrinsics)
**Input**
```c
int * bw;
void foo(void){
    if(__getbit(bw,2)){ __putbit(0,bw,2); }
    __putbit(1,bw,0);
}
```
**Expected parser behaviour:** expand macros first — `__getbit(a,off)`→`__extru(*a,off,1)`, `__putbit(v,a,off)`→`__imaskldmst(a,v,off,1)` — then treat `__extru`/`__imaskldmst` as intrinsics. Operands must be word-aligned.
**Expected AST:** `If{CallIntrinsic{__extru,[Deref(bw),2,1]}} > Call{__imaskldmst,[bw,0,2,1]}; Call{__imaskldmst,[bw,1,0,1]}`
**Note:** these two are macros → redirectable via a header on host.

---
## `__asm()` inline assembly
**Input**
```c
int in1, in2, out;
void mul32(void){
    __asm("mul %0, %1, %2"
          : "=d"(out)
          : "d"(in1), "d"(in2));
}
```
**Expected parser behaviour:** parse template string `"mul %0, %1, %2"`, outputs `[{"=d", out}]`, inputs `[{"d", in1},{"d", in2}]`, clobbers `[]`. **Do not interpret** the assembly text. Record operand constraints and read/write effects (needed for register/codegen correctness).
**Expected AST:** `AsmStmt{template:'mul %0, %1, %2', outputs:[{constraint:'=d', expr:out}], inputs:[{constraint:'d', expr:in1},{constraint:'d', expr:in2}], clobbers:[]}`
**Note:** functions containing `__asm()` are non-portable; on a host build they typically need manual stubbing/isolation. Constraint chars: `a d e b q m i` + matching `number`, `&`=early-clobber; `%n.k` selects a sub-register of a pair.
