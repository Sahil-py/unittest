---
name: feedback-tasking-first-priority
description: TASKING is the product; StandardC/GCC are infrastructure/validation only. Direct implementation effort toward TASKING.
metadata: 
  node_type: memory
  type: feedback
  originSessionId: 8da3a320-3c2e-46f7-b0ea-62b4512fac00
---

The user issued an explicit M3 implementation-priority directive (2026-07-14): **CAN Do It is a TASKING-first compiler platform**, not a generic C compiler.

- **StandardCProfile** = reference architecture. Exists only to validate architecture, validate generic algorithms, provide compiler-independent behaviour, and enable GCC/DWARF verification. Do NOT polish it beyond that.
- **tricore-elf-gcc** = *validation backend only*, NOT the reference compiler. The implementation must NEVER evolve toward GCC compatibility — only toward TASKING compatibility. GCC exists solely because it's an executable compiler that can verify compiler-independent behaviour today.
- **TASKING** = the production compiler profile. The product.

Priority order for effort: (1) compiler infrastructure *only enough to support TASKING* → (2) TASKING implementation → (3) Standard C → (4) future compilers.

TASKING work queue (customer-facing features): keywords, builtin types, attributes, pragmas, memory qualifiers, intrinsics, ABI resolution, record layout, semantic behaviour, parser integration. Goal: parse real TASKING production projects. Decision test: "Does this move us closer to parsing a TASKING project?" not "Does this improve Standard C?"

Compiler-knowledge source priority: (1) Architecture v1.2 KB → (2) previously-extracted TASKING manuals → (3) official TASKING docs → (4) official silicon-vendor docs → (5) community → (6) internet. If behaviour unknown: implement the documented interpretation, mark **Pending Compiler Verification**, continue — do NOT block.

**Why:** Effort was drifting toward GCC/StandardC polish; the product value is TASKING.
**How to apply:** When allocating a day, prefer improving TASKING over completing StandardCProfile. See the flashing project context (an automotive OEM, a Tier-1 supplier, TriCore/TASKING) and [[project_tasking_compiler_kb]].
