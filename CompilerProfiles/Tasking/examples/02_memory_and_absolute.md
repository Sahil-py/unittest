# Examples — Memory Qualifiers, Absolute Placement, SFRs

Machine-readable: `parser_test_cases.json` (`mem-*`). Reference: `../memory_qualifiers.json`, `../keywords.json`.

---
## `__near` / `__far` (placement, not type)
**Input**
```c
int __near v;
__far int * g;
int __near * p;
void main(void){ g = p; }   /* legal: pointers are 32-bit */
```
**Expected parser behaviour:** attach placement metadata (near/far) to the *definition* / pointer target space. Qualifiers are **not** part of the type (illegal in typedef/cast/struct-member/return). All pointers 32-bit, so cross-space assignment is allowed.
**Expected AST:** `VarDecl{v, int, placement:near}; VarDecl{g, ptr(int){targetSpace:far}, size:4}; VarDecl{p, ptr(int){targetSpace:near}, size:4}; Assign{g,p}`

---
## `__at()` absolute address
**Input**
```c
unsigned char Display[80*24] __at(0x2000);
void f(void) __at(0xa0001000){ __nop(); }
```
**Expected parser behaviour:** place `Display` at `0x2000`, `f` at `0xa0001000` in absolute sections (default section name). Constant address; globals/functions only (not params/autos/struct-members/externs; overlaps rejected by assembler/linker).
**Expected AST:** `VarDecl{Display, array[1920] uchar, placement:{absolute:0x2000}}; FuncDef{f, placement:{absolute:0xa0001000}}`

---
## `__sfrbit32` SFR bit-fields
**Input**
```c
typedef struct {
    unsigned __sfrbit32 LCK  : 1;
    unsigned __sfrbit32 PW   : 15;
    unsigned __sfrbit32 TCVI : 16;
} Ifx_WTU_CTRLA_Bits;
```
**Expected parser behaviour:** `__sfrbit32` forces 32-bit access; valid only on `int` bit-fields. Struct zero-padded to a full word and word-aligned.
**Expected AST:** `RecordDecl{...,align:4,size:4} > BitField{LCK:1,acc:32} BitField{PW:15,acc:32} BitField{TCVI:16,acc:32}`

---
## Core association (multi-core)
**Input**
```c
#pragma data_core_association clone
__near int var_1;   /* .zbss.clone.<mod>.var_1 */
#pragma data_core_association default
__near int var_2;   /* .zbss.<mod>.var_2 (no .share) */
```
**Expected parser behaviour:** record `clone`/`default` association as metadata and section naming; not part of the type. Ignore for host functional tests.
**Expected AST:** `VarDecl{var_1, int, placement:near, coreAssoc:clone}; VarDecl{var_2, int, placement:near, coreAssoc:default}`
