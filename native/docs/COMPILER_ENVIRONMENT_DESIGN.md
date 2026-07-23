# COMPILER_ENVIRONMENT_DESIGN.md

**Design for CompilerProfile's compiler environment — extending M1 once, correctly.**

**DESIGN ONLY. Nothing implemented.**

Date: **2026-07-15** · Driven by evidence in `COMPILERPROFILE_EQUIVALENCE_REPORT.md`
(GCC predefines **422** macros; `standard-c` predefines **0**; `BaseType_t` analysed at the wrong
width).

Tags: **[FACT]** · **[MEASURED]** · **[HYPOTHESIS]** · **[OPINION]**

---

## 0. The governing insight

**[OPINION] The whole design falls out of one distinction that the current code does not make:**

> **A predefined macro is not a fact. It is a compiler's *spelling* of a fact.**

Evidence:

| The fact | GCC spells it | MSVC spells it | TASKING spells it |
|---|---|---|---|
| target is x86-64 | `__x86_64__` | `_M_X64` | — |
| target is TriCore | — | — | `__TRICORE__`, `__CPU__` |
| compiler is GCC v16 | `__GNUC__ 16` | — | — |
| compiler is MSVC 19.39 | — | `_MSC_VER 1939` | — |
| `int` is 4 bytes | `__SIZEOF_INT__ 4` | *(not defined)* | `__SIZEOF_INT__ 4` |
| language is C23 | `__STDC_VERSION__ 202311L` | `__STDC_VERSION__` | `__STDC_VERSION__` |

**[FACT]** `__x86_64__` is not a *GCC* macro. Clang defines it too. It is an **architecture** fact
that GCC and Clang happen to spell identically and MSVC spells differently.

**[OPINION] Therefore:** facts must be modelled **once**, compiler-neutrally, and each profile must
**render** them into its own spellings. This is exactly the pattern already proven by
`standard_headers.cpp` (§8): the ABI holds the fact; the profile renders `typedef unsigned short
uint16_t;`. **We should extend that pattern, not invent a second one.**

**[FACT] Today the code conflates the two.** `predefined_macros()` returns a flat
`std::vector<MacroDef>` of `{name, value}` strings with **no notion of what fact the macro
expresses**. TASKING populates it from a JSON blob; `standard-c` leaves it empty. There is nowhere to
put "the target is 64-bit" as a *fact* that a profile could then spell.

---

## 1. What belongs to CompilerProfile?

**[OPINION] CompilerProfile is BEHAVIOUR and VOCABULARY. It should own no facts about a particular
project.**

It keeps (all of this exists today and is correct):

- **Identity of the dialect** — `id()`, and the vocabulary functions
  `find_keyword` / `find_type` / `find_attribute` / `find_intrinsic` / `find_pragma`.
- **Derivation** — `resolve_abi(BuildCapabilities) -> ResolvedAbiModel` (**ADR-015**: a profile does
  not *have* an ABI, it *derives* one from options).
- **Layout behaviour** — `layout_rules()`, `layout_strategy_id()`.
- **Rendering** — the **new** responsibility: given environment facts, produce
  (a) the standard headers (already exists as `standard_headers()`, currently mis-parameterised —
  see §8.3) and (b) the predefined macro set.

**[FACT] ADR-002 already names this: CompilerProfile is "the single door for compiler-specific
knowledge", and `predefined_macros()` is explicitly listed as part of that door.** The design below
does not add a new door; it puts a proper handle on the existing one.

**What CompilerProfile must NOT own:**
- The **project's** `-D` flags (that is M2 Project Import).
- Anything about the **host** (§5).
- A hardcoded list of 422 macros.

**[OPINION] Key invariant to add:** *the profile is the only code allowed to know a spelling. No
engine module may branch on `__GNUC__`, `_MSC_VER`, or any compiler-specific name.* If the engine
ever tests a spelling, the abstraction has failed.

---

## 2. What belongs to CompilerIdentity?

**[FACT] This does not exist today, and its absence is a root cause.** `CompilerProfile::id()`
returns an opaque string (`"standard-c"`, `"tasking/tc1.8"`). **There is no version number anywhere
in the profile.** `__GNUC__ = 16` is therefore **underivable** from what we model.

Proposed value object:

| Field | Purpose | Example (GCC) | Example (TASKING) |
|---|---|---|---|
| `vendor` | who makes it | `Gnu` | `Tasking` |
| `product` | which toolchain | `gcc` | `VX-toolset` |
| `major` / `minor` / `patch` | version triple | 16 / 1 / 0 | 6 / 3 / 1 |
| `version_text` | display/provenance | `"16.1.0"` | `"6.3r1"` |
| `id` | stable key (existing `id()`) | `"gcc/16.1"` | `"tasking/tc1.8"` |
| `confidence` | **ADR-013** | `Verified` (probed) vs `Assumed` (configured) | |

**Macros this and only this can produce:** `__GNUC__`, `__GNUC_MINOR__`, `__GNUC_PATCHLEVEL__`,
`__VERSION__`, `__clang_major__`, `_MSC_VER`, `_MSC_FULL_VER`, `__TASKING__`, `__CTC__`,
`__IAR_SYSTEMS_ICC__`.

**[OPINION]** Version must be **data, not code**. `__GNUC__` differing between 11 and 16 is a
configuration difference, not a new profile class. Modelling it as an integer means one GccProfile
serves every GCC version — which is the "future profiles inherit the design" goal.

---

## 3. What belongs to TargetABI?

**[FACT] This already exists and is the strongest part of M1: `ResolvedAbiModel`.** No redesign.

Owns: per-`ScalarType` `{size, align, is_signed, confidence}`; `endianness()`; `pointer_size()` /
`pointer_align()`; `char_is_signed()`; `plain_bitfield_is_signed()`; `enum_uses_smallest()`;
`layout_strategy()`; `overall_confidence()`.

**Macros derivable *purely* from it:** `__CHAR_BIT__`, `__SIZEOF_INT__`, `__SIZEOF_LONG__`,
`__SIZEOF_LONG_LONG__`, `__SIZEOF_SHORT__`, `__SIZEOF_POINTER__`, `__SIZEOF_FLOAT__`,
`__SIZEOF_DOUBLE__`, `__CHAR_UNSIGNED__`, `__BYTE_ORDER__` / `__ORDER_LITTLE_ENDIAN__` /
`__ORDER_BIG_ENDIAN__`, and the limit family (`__INT_MAX__`, `__LONG_MAX__`, `__SCHAR_MAX__` …).

**[FACT] Critical consequence of ADR-015 that the design must respect:** the ABI is **per
`BuildCapabilities`**, not per profile. `--uchar` flips `char_is_signed()`, which flips
`__CHAR_UNSIGNED__`. **Therefore ABI-derived macros are also per-capabilities and must never be
cached by profile id alone.**

> **[FACT] ⚠ LATENT BUG this exposes in already-shipped code.**
> `Engine/src/engine_facade.cpp: profile_include_dir(prof)` caches the generated standard headers in
> a `map<profile_id, dir>`. But the headers are generated from `prof.default_abi()`. Two projects
> using the **same profile** with **different `BuildCapabilities`** (e.g. `--uchar`, a different
> `--cpu`) would derive **different ABIs** but **share one cached header directory** — and the
> second project silently gets the first project's `stdint.h`. It has not bitten us because nothing
> yet varies capabilities. **The cache key must be the resolved environment, not the profile id.**
> The same mistake must not be repeated for macros. *(Reported, not fixed — no implementation in
> this document.)*

---

## 4. What belongs to TargetArchitecture?

**[OPINION] This is the genuinely new concept, and the evidence demands it.**

**[FACT] Architecture identity is NOT derivable from the ABI.** `pointer_size = 8` +
`little-endian` is equally true of **x86_64**, **aarch64**, and **riscv64**. No combination of
scalar widths distinguishes them. Yet `portmacro.h` branches on `__x86_64__` and gets a **different
`BaseType_t`**. **This is precisely the information the current model cannot express.**

Proposed value object:

| Field | Purpose | Examples |
|---|---|---|
| `family` | nominal ISA | `X86_64`, `X86_32`, `AArch64`, `Arm32`, `TriCore`, `RiscV32/64` |
| `variant` / `core` | sub-target | `tc1.8`, `tc33x`, `cortex-m4f`, `armv7e-m` |
| `options` | ISA features | FPU present, DSP, MPU, thumb |
| `confidence` | ADR-013 | |

**Macros this and only this can produce:** `__x86_64__`, `__i386__`, `__aarch64__`, `__arm__`,
`__ARM_ARCH`, `__TRICORE__`, `__CPU__`, `__CPU_TC33X__`, `_M_X64`, `_M_IX86`, `_M_ARM64`.

**[FACT] This is not speculative — TASKING already needs it.** `tasking_profile.cpp` says
`__CPU__`/`__CPU_<X>__`/`__SFRFILE__` "are added once the project's `--cpu` is known." That is
**TargetArchitecture leaking into BuildCapabilities** because there is nowhere else to put it. Both
compilers need the same concept; only TASKING hacked around its absence.

**[OPINION] Family and variant should be an enum + string, not a free string.** A free string invites
each profile to invent its own naming and re-creates the problem one layer up.

---

## 5. What belongs to HostEnvironment?

**[OPINION] HostEnvironment is the machine we run ON. It must have ZERO influence on analysis.**

Owns: host OS/arch; paths to host toolchains (`cl.exe`, `gcc.exe`, `objdump`, `gcov`,
`tricore-elf-gcc`); scratch/temp directories; backend availability + capabilities.

**[FACT] It already exists in spirit** — `GccDwarfConfig{compiler_path, objdump_path, target_flag,
temp_dir, compiler_id}` and M17's backend registry are HostEnvironment concerns.

### 🔴 The trap this section exists to prevent

**[FACT]** For the FreeRTOS/MinGW corpus, **target arch == host arch** (both x86-64). **That is a
coincidence.** For SAS_ECU, target is TriCore and host is x86-64.

**[OPINION] It would be very easy — and catastrophic — to "fix" the `__x86_64__` bug by defining it
from the host.** That would produce a correct answer for FreeRTOS and silently corrupt every
cross-compilation target, including the entire TASKING corpus. **`__x86_64__` must come from
TargetArchitecture, never from HostEnvironment.**

**Invariant:** *HostEnvironment may influence how a harness is BUILT and RUN. It may never influence
how source is PARSED, ANALYSED, or LAID OUT.* This is the same boundary the frozen Host Compatibility
Architecture draws — Compat answers "how do we run this on the host"; everything in §2–§4 answers
"what does the target mean". **Nothing here modifies the frozen Compat design.**

---

## 6. Macro taxonomy

Proposed classification, with the **source of truth** for each. This table is the deliverable.

| Class | Source of truth | Derived? | Examples |
|---|---|---|---|
| **ABI-derived** | `ResolvedAbiModel` (§3) | **Fully derived** | `__CHAR_BIT__`, `__SIZEOF_INT__`, `__SIZEOF_POINTER__`, `__CHAR_UNSIGNED__`, `__BYTE_ORDER__`, `__INT_MAX__` |
| **Architecture-dependent** | `TargetArchitecture` (§4) | Derived **once arch is modelled** | `__x86_64__`, `__aarch64__`, `__TRICORE__`, `__CPU__`, `_M_X64` |
| **Compiler-version dependent** | `CompilerIdentity` (§2) | Derived **once identity is modelled** | `__GNUC__`, `__GNUC_MINOR__`, `__GNUC_PATCHLEVEL__`, `_MSC_VER`, `__TASKING__`, `__CTC__` |
| **Language-standard dependent** | `BuildCapabilities` / `LanguageStandard` | **Fully derived** | `__STDC__`, `__STDC_VERSION__`, `__STDC_HOSTED__` |
| **Configured** | **M2 Project Import** (the project's `-D` flags) | **Not derivable — user input** | `NDEBUG`, `__SFRFILE__`, project switches |
| **Opaque / vendor internal** | — | **Not modelled — deliberately** | the long tail of GCC's 422 (`__SEG_FS`, `__GCC_ATOMIC_*`, …) |

**[MEASURED] Justification for the last row.** GCC predefines **422**; the FreeRTOS corpus branches
on **2** (`__GNUC__`, `__x86_64__`). **[OPINION] Modelling all 422 would be exactly the "hardcode GCC
assumptions" the M20 principles forbid.** Model the classes that carry *meaning*; treat the rest as a
compatibility tail to be added **only when a corpus proves it is needed** — and, when added, added as
data.

**[OPINION] Some macros are legitimately multi-sourced.** `__STDC_VERSION__` depends on the language
standard **and** on whether the compiler supports it (GCC 16 defaults to C23 → `202311L`; TASKING
tracks `--iso`). The resolver must combine `CompilerIdentity` + `LanguageStandard`, which is an
argument for a **single render step that sees all facts at once** (§7) rather than four independent
generators.

---

## 7. Supporting GCC / Clang / MSVC / TASKING / IAR without hardcoding

### The mechanism: **neutral facts → per-profile spelling**

```
        ┌──────────────── CompilerEnvironment (FACTS — compiler-neutral) ───────────────┐
        │  CompilerIdentity   TargetArchitecture   ResolvedAbiModel   LanguageStandard  │
        │  (§2)               (§4)                 (§3)               (§6)              │
        └───────────────────────────────┬──────────────────────────────────────────────┘
                                        │  (assembled per project from BuildCapabilities)
                                        ▼
                         CompilerProfile::render_environment(env, sink)      ← THE ONLY PLACE
                                        │                                       SPELLINGS EXIST
                    ┌───────────────────┼───────────────────┬───────────────────┐
                    ▼                   ▼                   ▼                   ▼
              GccProfile          MsvcProfile        TaskingProfile        IarProfile
              __GNUC__ 16         _MSC_VER 1939      __TASKING__ 1         __IAR_SYSTEMS_ICC__
              __x86_64__ 1        _M_X64 100         __CPU__ tc33x         __ICCARM__
              __SIZEOF_INT__ 4    (omits SIZEOF)     __SIZEOF_INT__ 4      ...
                    │                   │                   │                   │
                    └───────────────────┴─────────┬─────────┴───────────────────┘
                                                  ▼
                                    MacroSink → Preprocessor::seed_predefined()
```

**[OPINION] Why this is not "hardcoding compiler-specific logic":**

1. **The engine never sees a spelling.** M4/M5/M6 receive a seeded macro table and never ask "is this
   GCC?". Knowing spellings **is the profile's entire job** — ADR-002 says the profile is *the single
   door* for compiler-specific knowledge. Compiler-specific knowledge inside a compiler profile is
   the design working, not leaking.
2. **Adding IAR adds no engine code.** A new profile supplies identity + arch mapping + its spelling
   table. Zero changes to Frontend/Semantic/Analysis/Generation.
3. **Shared machinery is inherited, not copy-pasted.** Provide a reusable
   `gnu_family_macros(env, sink)` helper emitting the GNU-compatible spellings
   (`__SIZEOF_*__`, `__BYTE_ORDER__`, `__CHAR_UNSIGNED__`). **GCC, Clang, TASKING (GCC-compatible
   mode) and IAR (GNU mode) can all call it; MSVC deliberately does not** (it defines none of them).
   **[OPINION] This is the concrete answer to "future profiles inherit the design rather than
   reimplement it"** — the helper is opt-in per profile, because macro sets are genuinely not
   universal.
4. **Confidence travels (ADR-013).** Each emitted macro carries `Verified` / `Documented` / `Assumed`.
   A macro probed from a real compiler outranks one we assumed.

### 🔬 Empirical verification — the design's best property

**[OPINION] This is the strongest argument for the whole approach, and it mirrors something already
proven in M3.**

`GccDwarfBackend` already compiles a probe with a real compiler and reads back DWARF to **derive the
ABI empirically** rather than trusting documentation — and that is exactly how we discovered
`tricore-elf-gcc` is not a natural-alignment compiler. **The same trick applies to macros:**
`gcc -dM -E -` prints the compiler's real predefined set in one command (**[MEASURED]** 422 lines,
already run for the equivalence report).

**[OPINION] So a `MacroProbeBackend` could promote predefined macros from `Assumed` to `Verified` for
any compiler we can execute** — GCC, Clang, MSVC (`/EP /Zc:preprocessor`), and `tricore-elf-gcc`
today. **[FACT]** TASKING `ctc` remains unavailable and must **never** be faked; its macros stay
`Documented` until a licence exists — identical to the existing M3 situation where TASKING scalar
facts cannot be promoted.

**[OPINION] This closes the loop that caused this whole investigation:** the equivalence bug existed
because nothing ever compared our environment to the real one. A probe backend makes that comparison
a **test**, not an archaeology exercise.

---

## 8. Can predefined macros be generated the way `stdint.h` is?

### **Partially. Two of the four classes can; two cannot — and the reason is fundamental, not incidental.**

| Class | Generable from what M1 models **today**? |
|---|---|
| ABI-derived (`__SIZEOF_INT__`, `__CHAR_BIT__`, `__BYTE_ORDER__`) | ✅ **YES** — `ResolvedAbiModel` already has every input. Identical to `standard_headers.cpp`. |
| Language-standard (`__STDC__`, `__STDC_VERSION__`) | ⚠️ **PROBABLY** — **[HYPOTHESIS]** `BuildCapabilities` carries the language standard (`tasking_profile.cpp` says `__STDC_VERSION__` tracks `--iso`). **Verify before relying on it.** |
| **Compiler-version (`__GNUC__ 16`)** | ❌ **NO** |
| **Architecture (`__x86_64__`)** | ❌ **NO** |

### 8.1 Why compiler version cannot be derived

**[FACT]** M1 models the *dialect* but not the *version*. `id()` is an opaque string. Nothing in
`CompilerProfile` or `ResolvedAbiModel` holds `16`. **`__GNUC__` is not computable from any existing
input.**

**Fundamentally required:** a **version triple** on `CompilerIdentity` (§2).

### 8.2 Why architecture cannot be derived — **the deep one**

**[FACT] The ABI *under-determines* the architecture.**

```
pointer_size = 8, little-endian, int = 4, long = 8
   ⇒ consistent with x86_64  AND  aarch64  AND  riscv64  AND  ...
```

**No function of scalar widths can recover `__x86_64__`.** The information is not compressed or
hidden — **it was never in the model.** ABI describes *how big things are*; architecture describes
*what machine it is*. Those are different facts, and only the first is modelled.

**[OPINION] This is why the `stdint.h` analogy breaks here, and it is worth being precise about it,
because the analogy is seductive.** `standard_headers.cpp` works because `uint16_t` **is** purely a
statement about widths — the ABI genuinely contains the answer. `__x86_64__` is **not** a statement
about widths. Trying to derive it from the ABI would mean guessing, and guessing an architecture is
how you get a 4-byte `BaseType_t` where the compiler has 8.

**Fundamentally required:** a **nominal `TargetArchitecture`** (§4) — `{family, variant, options}` —
supplied as configuration, not inferred.

### 8.3 A related defect this analysis exposes

**[FACT]** `standard_headers(const ResolvedAbiModel& abi)` takes **only the ABI**. That was
sufficient for `stdint.h`, but it is the wrong parameter for the general case: `stdint.h` is
*already* arguably compiler-flavoured (`__INT32_TYPE__`-style definitions), and any future header
needing arch or version has nowhere to get it.

**[OPINION] The signature should become `render_environment(const CompilerEnvironment&, …)`** — one
fact bundle, one render step, for both headers and macros. Same inputs, same cache key (§3), same
confidence trail. **This is the "extend once, correctly" the goal asks for**: `standard_headers` was
the first instance of the pattern and was parameterised too narrowly; do not repeat that with macros.

---

## 9. Summary of what must be added

| # | Addition | Why | New concept? |
|---|---|---|---|
| 1 | **`CompilerIdentity`** with a version triple | `__GNUC__ 16` is underivable today (§8.1) | **Yes** |
| 2 | **`TargetArchitecture`** `{family, variant, options}` | ABI under-determines arch (§8.2); already hacked around by TASKING's `--cpu` | **Yes** |
| 3 | **`CompilerEnvironment`** = Identity + Arch + ABI + LanguageStandard | one fact bundle, one render step, one cache key | **Yes** (composition) |
| 4 | **`render_environment(env, sink)`** on CompilerProfile | the only place spellings exist (§7) | replaces flat `predefined_macros()` |
| 5 | **`gnu_family_macros()` shared helper** | GCC/Clang/TASKING/IAR inherit; MSVC opts out (§7.3) | **Yes** |
| 6 | **`MacroProbeBackend`** (`gcc -dM -E`) | promotes `Assumed` → `Verified`; mirrors `GccDwarfBackend` (§7) | **Yes**, optional |
| 7 | Re-key the generated-include cache on the **environment**, not `profile.id()` | latent bug (§3 ⚠) | fix |

**[OPINION] Nothing here contradicts the frozen architecture.** ADR-002 (profile = single door),
ADR-013 (confidence on every fact), ADR-015 (ABI derived per capabilities), and the frozen Host
Compatibility Architecture (host ≠ target) are all **reinforced** by this design. §4 and §5 are the
only genuinely new concepts, and both exist to prevent the specific silent-wrong-data failure already
measured.

**[OPINION] Recommended scope for the first implementation:** items 1–4, with **exactly the two
macros the corpus proves are needed** (`__GNUC__`, `__x86_64__`) plus the ABI-derived family. Then
**re-run Phase 3** and confirm `BaseType_t` becomes 8 bytes. Items 5–7 follow once a second real
profile (Clang or MSVC) exists to prove the abstraction — **[OPINION]** designing the sharing
mechanism against a single profile is how you get an abstraction that fits exactly one case.
