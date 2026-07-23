# Examples — Functions, Interrupts & Traps

Machine-readable: `parser_test_cases.json` (`fn-*`). Reference: `../keywords.json`, `../runtime.md`.

---
## `inline` / `__noinline`
**Input**
```c
inline unsigned abs1(int v){ return v<0?-v:v; }   /* always-inline */
__noinline unsigned abs2(int v){ return v<0?-v:v; }
```
**Expected parser behaviour:** TASKING `inline` == always-inline (define in the calling module). `__noinline` never inlined. Both are normal functions in the AST.
**Expected AST:** `FuncDef{abs1, spec:[inline(always)]}; FuncDef{abs2, spec:[noinline]}`
**Testing note:** prefer `--optimize=-inline`/`__noinline` when instrumenting for coverage so functions stay addressable/interceptable.

---
## `__interrupt()` + `__vector_table()`
**Input**
```c
int c;
void __interrupt(0x30) __vector_table(1) transmit(void){ c = 1; }
```
**Expected parser behaviour:** ISR `void(void)`, vector `0x30`, core-1 vector table → section `.text.inttab1.intvec.030`; RFE epilogue, lower-context save. For a host driver, expose as plain `void transmit(void)`; keep vector/table as metadata.
**Expected AST:** `FuncDef{transmit, ret:void, isr:{kind:interrupt, vector:0x30, vectorTable:[1]}, section:'.text.inttab1.intvec.030'}`

Fast/8-byte/hypervisor variants (`__interrupt_fast`, `__interrupt8`, `__hvinterrupt*`) parse the same way with different `isr.kind`/section (`.intvec8`, hypervisor return RFH/RFE).

---
## `__trap(6)` + `__syscallfunc()` + `#pragma alias`
**Input**
```c
#pragma alias syscall_a=trap6
__syscallfunc(1) int syscall_a(int,int);

int __trap(6) trap6(int a,int b){
    int t = __get_tin();
    return (t==1) ? a+b : a-b;
}
/* calling syscall_a(1,2) raises trap class 6 (TIN=1) -> trap6 */
```
**Expected parser behaviour:** `syscall_a` is a class-6 syscall (TIN 1); a *call* to it becomes a trap routed (via alias) to `trap6`. Class-6 handlers may take args/return values; `__get_tin()` yields the TIN.
**Expected AST:** `AliasDecl{syscall_a->trap6}; FuncDecl{syscall_a, syscall:{tin:1}}; FuncDef{trap6, trap:{class:6}} > Call{__get_tin}`
**Testing note:** on host, redirect `syscall_a` calls to `trap6` and inject the TIN.

---
## `__stackparm`
**Input**
```c
void __stackparm stack_func(int);
typedef __stackparm void (*SFP)(int);
```
**Expected parser behaviour:** stack calling model (all args on stack); the function-pointer *type* carries `__stackparm`; `&stack_func` sets the pointer LSB. Not in the C++ compiler.
**Expected AST:** `FuncDecl{stack_func, callconv:stackparm}; TypedefDecl{SFP, ptr(func(int)->void){callconv:stackparm}}`
