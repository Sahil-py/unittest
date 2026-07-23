# ADR-016 — Compiler Environment Architecture

**Status: ACCEPTED — FROZEN (2026-07-15)**
**Date: 2026-07-16** · **Revision 3** — §3.4 `BuildCapabilities` charter corrected.
Rev 2 incorporated the review series (adversarial, minimality, `MacroDef`); see §17 for the
disposition of every review comment.

> **FROZEN.** Changes to this architecture require **evidence from implementation or a corpus**,
> not design speculation.
>
> **Revision 3 is such a change.** T2 implementation proved §3.4 described a struct that does not
> exist: it claimed `BuildCapabilities` carries `--cpu`; the real type has four ABI-only fields.
> This is the sanctioned path — *implementation exposed a contradiction, so stop, document it, and
> make the smallest change* — executed **between tasks with implementation paused**, never mid-task.
>
> **Rev 3 changes ONE section (§3.4) and adds ZERO concepts.** No type, no field, no engine code is
> modified. T1 and T2 are unaffected and remain accepted. The domain model (§3.1–§3.7), the
> facts-vs-spellings principle (§4), the macro model (§5), host≠target (§7), probes (§8), the cache
> key (§9) and the roadmap (§18) are **untouched**.
**Supersedes:** nothing. **Amends:** ADR-002 (extends the "single door"). **Depends on:** ADR-013
(confidence), ADR-015 (ABI is derived, not owned).
**Must be reviewed against:** ADR-002, ADR-013, ADR-015, and the frozen Host Compatibility
Architecture (`TASKING_ENGINE_SNAPSHOT.md` §3.4).

**No production code may be written until this ADR is accepted.**

Tags used throughout: **[FACT]** observable now · **[MEASURED]** produced by a run ·
**[HYPOTHESIS]** unverified · **[OPINION]** judgement.

---

## 1. Background

**[MEASURED]** Validation against the FreeRTOS kernel proved the engine **did not analyse the same
translation unit that GCC compiled**.

**[FACT] Root cause.** `Profile/include/profile/compiler_profile.h:144`:
```cpp
virtual const std::vector<MacroDef>& predefined_macros() const noexcept {
    static const std::vector<MacroDef> kNone;   // "default to none, so a minimal profile
    return kNone;                               //  (StandardCProfile) need not implement them"
}
```
`standard_c_profile.cpp` never overrides it. **[MEASURED]** GCC predefines **422** macros;
`standard-c` predefines **0**.

**[MEASURED] Consequence.** `__GNUC__` and `__x86_64__` were absent, so the preprocessor selected
different `#if` branches — 11 of them in this corpus. In `portmacro.h:50`:

```c
#if defined( __x86_64__ ) || defined( _M_X64 )
    typedef long long BaseType_t;      /* GCC takes this  -> 8 bytes */
#else
    typedef long      BaseType_t;      /* WE took this    -> 4 bytes */
#endif
```

`BaseType_t` is the return type or a parameter of much of the FreeRTOS API. **[MEASURED]** All 195
analysed functions were analysed against a type of the wrong width, and `portBYTE_ALIGNMENT` was 4
where GCC has 8.

**[MEASURED] The failure shape is what makes this architectural.** The run reported **9/9 TUs, 195
functions, 0 parse failures, 0 unresolved symbols**. Nothing disappeared. No error was raised. The
engine produced **internally consistent analysis of a different program**.

**[OPINION]** This is not a parser bug (the parser parsed what it was given, correctly), not a
semantic bug (M5 resolved what existed), and not a Strategy bug (it reasoned faithfully over the
wrong types). **It is an architectural gap: the model had nowhere to state which program we are
analysing.** No amount of correctness in M4–M9 can compensate for that, which is precisely why it
warrants an ADR rather than a defect ticket.

---

## 2. Objective

Model the compiler environment so that **TASKING, GCC, Clang, MSVC, IAR and Green Hills** are all
supported **without changing the architecture** and **without hardcoding compiler-specific behaviour
into the engine**.

**Success criterion.** Adding a new compiler requires: a new profile + configuration data. It must
require **zero** changes to Frontend, Semantic, Analysis, Strategy, Generation, TestModel, Coverage,
or Execution.

---

## 3. The domain model

Six concepts. **[OPINION]** They are separate because they have **different lifetimes and different
sources of truth**; collapsing any two is what produced the bug in §1.

### 3.1 `CompilerIdentity` — *which compiler, which version*

| | |
|---|---|
| **Purpose** | Name and version the compiler as a **fact**: vendor, product, `major/minor/patch`, display text, stable id. |
| **Ownership** | Configuration (project setup) or a **probe** (§8). Never inferred from the host. |
| **Lifetime** | Immutable for a project. Outlives any single analysis. |
| **Dependencies** | None. It is a leaf. |
| **Consumers** | `CompilerProfile` (to render `__GNUC__`), M16 reporting (provenance), M17 (backend selection). |
| **Why independent** | **[FACT]** Nothing in M1 holds a version today; `id()` is an opaque string (`"tasking/tc1.8"`). `__GNUC__ = 16` is therefore **underivable**. **[OPINION]** Version must be *data*, not a subclass — otherwise GCC 11 and GCC 16 become two profiles, which is absurd. |

### 3.2 `TargetArchitecture` — *which machine* **(DERIVED — C1)**

| | |
|---|---|
| **Purpose** | Nominal target identity: `family` (X86_64, AArch64, TriCore, RiscV…), `variant`/core (`tc1.8`, `cortex-m4f`), ISA `options` (FPU, MPU, thumb). |
| **Ownership** | **DERIVED, never stored: `CompilerProfile::resolve_architecture(BuildCapabilities)`.** Same pattern as `resolve_abi()` (ADR-015). **Never** the host (§7). |
| **Lifetime** | **Per `BuildCapabilities`**, immutable, returned by value. |
| **Dependencies** | `CompilerProfile` + `BuildCapabilities`. |

> **C1 — a profile does not HAVE an architecture; it RESOLVES one.**
> `BuildCapabilities` holds the **request** (`--cpu=tc33x`); `TargetArchitecture` is the **answer**
> (`family=TriCore, variant=tc1.8-core, options={FPU}`). Storing both was **the same fact twice** and
> violated Rule 2. This finishes ADR-015 rather than extending it: *"a profile does not HAVE an ABI —
> `resolve_abi(capabilities)` DERIVES one."* The identical reasoning applies here.
>
> **No information is lost; two facts that had no home are gained.** The mapping
> `tc33x ⇒ TC1.8 core` (`__CORE_TC18__`) and `tc33x ⇒ has FPU` (`__FPU__`) is compiler-specific
> knowledge that belongs to the profile by ADR-002 and existed nowhere before.
>
> **If `caps` states no target, `family = Unknown` and no architecture macro is emitted** (Rule 6).
> The default target of an installed toolchain is a property of **that toolchain**, not of our host,
> and its clean source is a probe (`gcc -dumpmachine` → `x86_64-w64-mingw32`). **This strengthens the
> §7 host≠target invariant: `__x86_64__` is measured from the compiler, never inferred from us.**
| **Consumers** | `CompilerProfile` (renders `__x86_64__` / `_M_X64` / `__CPU__`), M3 layout strategy selection, M17. |
| **Why independent** | **[FACT] The ABI under-determines the architecture.** `pointer=8 ∧ little-endian` is equally true of x86_64, aarch64 and riscv64. No function of scalar widths recovers `__x86_64__`. **[FACT]** TASKING already needed this and hacked around its absence — `tasking_profile.cpp` says `__CPU__`/`__SFRFILE__` "are added once the project's `--cpu` is known", i.e. architecture leaking into `BuildCapabilities` because there was nowhere to put it. |

### 3.3 `TargetABI` — *how big things are* **(exists today: `ResolvedAbiModel`)**

| | |
|---|---|
| **Purpose** | Per-`ScalarType` `{size, align, is_signed, confidence}`; endianness; pointer size/align; `char_is_signed`; bit-field signedness; enum sizing; layout strategy; `overall_confidence()`. |
| **Ownership** | **Derived**, never stored: `CompilerProfile::resolve_abi(BuildCapabilities)` (**ADR-015**). |
| **Lifetime** | **Per `BuildCapabilities`.** A profile does not *have* an ABI. |
| **Dependencies** | `CompilerProfile` + `BuildCapabilities`. |
| **Consumers** | M3 layout, `standard_headers()`, macro rendering, M7/M10. |
| **Why independent** | **[FACT]** Already the strongest part of M1 and empirically validated against real DWARF. **No redesign.** |

### 3.4 `BuildCapabilities` — *which options* **(charter clarified — Revision 3)**

| | |
|---|---|
| **Purpose** | **The customer's neutral build configuration: the single INPUT to every `CompilerProfile::resolve_*`.** Not "ABI options" — *build* options. It answers "what did the user select?", and everything else in §3 is derived from it. |
| **Ownership** | M2 Project Import. **It is the ONLY true input in this architecture** (§3.1 identity is the only other configured fact). |
| **Lifetime** | Per project/configuration. Immutable value. |
| **Dependencies** | None. A leaf. |
| **Consumers** | `resolve_abi()` · `resolve_architecture()` (§3.2) · `resolve_language()` (§3.7) · configured `-D` macros. |
| **Why independent** | **[FACT]** ADR-015 exists precisely so layout is correct under the customer's real flags, not the defaults. The same argument extends unchanged to architecture and dialect. |

#### 3.4.1 Charter correction (the T2 contradiction)

**[FACT] Revision 2 of this ADR described a struct that does not exist.** It listed `--cpu` and
`--iso` as members of `BuildCapabilities`. The real type carries **four** fields —
`char_unsigned`, `signed_bitfields`, `integer_enumeration`, `tradeoff` — and its own documentation
scopes it to *"neutral, **ABI-affecting** build options"*.

**[FACT] Two charters wore one name:**

| | Code (today) | This ADR (Rev 2) |
|---|---|---|
| Scope | options that **change the ABI** | the customer's **actual switches** |
| Input to | `resolve_abi()` only | `resolve_abi` + `resolve_architecture` + `resolve_language` |

**[MEASURED] The narrow charter is genuinely correct for the code as it stands:**
`resolve_abi()` never consults core or cpu — every `core`/`cpu` occurrence in `tasking_profile.cpp`
is a comment or a fixed `rules_.tricore.*` constant. **As modelled, the TriCore ABI is
core-invariant**, so cpu really is *not* an ABI-affecting option. Adding it under the old charter
would have violated the struct's own documented scope.

**[FACT] But this ADR makes `caps` the input to three resolvers, and the type's own NAME already
says "Build", not "Abi".** The defect is therefore **the charter, not the struct**.

> **DECISION (Revision 3).** `BuildCapabilities` represents **user-selected build configuration** —
> every neutral option a profile needs in order to derive anything. Its scope is no longer limited
> to ABI-affecting options.

#### 3.4.2 Inputs this charter admits (declared now, implemented later)

**[FACT] NOT IMPLEMENTED. No field is added by this revision.** Listed so the charter is
unambiguous and so T3 makes the widening **once**:

| Input | Neutral form | Consumed by | Status |
|---|---|---|---|
| ABI options | `char_unsigned`, `signed_bitfields`, `integer_enumeration`, `tradeoff` | `resolve_abi` | ✅ **exists** |
| **Target selection** | a free-text **target selector** (`"tc33x"`, `"x86_64-w64-mingw32"`, `"Cortex-M4"`); **empty ⇒ not stated ⇒ `ArchFamily::Unknown`** | `resolve_architecture` | ⏳ **T3** |
| **Language selection** | ISO version + dialect/extension switches | `resolve_language` | ⏳ **T3** |

**[FACT] Both are added in T3, together.** **[OPINION]** `--iso` is absent from the real struct for
exactly the same reason `--cpu` is, so this is one widening serving two resolvers. Adding a target
selector alone would touch the same struct twice **and** ship a field nothing can consume — the KB
publishes no `cpu → core` table, so a selector cannot change behaviour today. `resolve_language`
consumes `--iso` immediately.

#### 3.4.3 Neutrality is preserved (ADR-001)

ADR-001: *"The engine must never see `--uchar`. It sees `BuildCapabilities.char_unsigned`."* The
widened charter **does not weaken this**:

1. **The flag never enters.** M2 maps `--cpu=tc33x` → `caps.target_selector = "tc33x"`, exactly as it
   maps `--uchar` → `char_unsigned = true`. The *value* is carried; the *flag spelling* is not.
2. **The engine never reads it.** Only `CompilerProfile::resolve_*` interprets a target selector.
   No engine module branches on a compiler or device name (**INV-4**).
3. **Free text is already the accepted answer for device vocabulary.** §16 Q2 decided
   `TargetArchitecture::variant` is free text precisely because device names are irreducibly
   vendor-specific. **[OPINION] If free text is right for the *answer*, it is right for the
   *question*. `"tc33x"` is a proper noun, not a flag; there is no neutral device taxonomy to invent,
   and enumerating the world's devices in our enum would be worse than carrying the name.**

#### 3.4.4 How ADR-015's derivation pattern is preserved

**[OPINION] The widening strengthens ADR-015 rather than straining it.**

ADR-015 says a profile does not *have* an ABI — `resolve_abi(caps)` **derives** one. That pattern
requires **every input a resolver needs to be reachable from `caps`**. Rev 2 broke that: it demanded
`resolve_architecture(caps)` and `resolve_language(caps)` while `caps` carried neither input. The
widening **completes** the pattern:

```
BuildCapabilities  ── profile.resolve_abi(caps)          ──►  TargetABI           ┐
   (THE QUESTION)  ── profile.resolve_architecture(caps) ──►  TargetArchitecture  ├─► CompilerEnvironment
                   ── profile.resolve_language(caps)     ──►  LanguageDialect     ┘
```

**Unchanged by this revision:**
- `caps` stays a **pure input**. No derived value is ever written back into it.
- Each `resolve_*` stays a **pure function of (profile knowledge, caps)** returning an **immutable
  value** (**INV-2**).
- Profiles stay immutable and thread-shared: **nothing is cached** on them.
- Unknown stays unknown: an empty selector yields `ArchFamily::Unknown`, which renders **no**
  architecture macro (**INV-6**). **[FACT] T2's behaviour is unaffected under either outcome.**

#### 3.4.5 Why this does not duplicate ownership (C1 stays fixed)

**[OPINION] This is the subtle part, and it is what C1 got wrong.** The rule is not *"cpu must not be
stored twice"* — it is **question and answer are different facts with different owners**:

| Fact | Owner | Kind |
|---|---|---|
| *"the user selected processor `tc33x`"* | **`BuildCapabilities`** (only) | the **question** — input |
| *"the target core is `tc1.8`"* | **`TargetArchitecture::variant`** (only) | the **answer** — derived |

They are **not the same fact**, so this is not duplication. **[FACT] The vendor mapping between them
(`cpu → core`) is compiler-specific knowledge and lives in the profile — ADR-002.**

**C1's original error was different and remains fixed:** Rev 2 put the **answer** (`variant=tc33x`) in
a *configured* `TargetArchitecture` **while** the **question** (`--cpu=tc33x`) sat in `caps` — the
same fact, twice, with nothing reconciling them. **Storing the question in `caps` is correct;
storing the answer anywhere but the derived value is not.**

**Invariant (restated):** *never store an answer in `BuildCapabilities`; never store the question in a
derived fact.*

**[FACT] Known divergence until T3.** `build_capabilities.h` still documents the narrow charter.
**No engine code is modified by this revision** — T3 aligns the code and its comment with §3.4.

### 3.5 `CompilerEnvironment` — *the complete fact bundle*

| | |
|---|---|
| **Purpose** | `{ CompilerIdentity, TargetArchitecture, TargetABI, LanguageDialect, BuildCapabilities }` — a **tuple** holding the complete, compiler-neutral answer to "what program are we analysing?". **It owns nothing.** Its justification is ergonomic, not ontological: it is **the cache key (§9) and the extension point**. (The review added `LanguageDialect` as a field — proving the extension point real, not hypothetical.) |
| **Ownership** | Assembled per project by M2 + M1; immutable once assembled. |
| **Lifetime** | Per project **per capabilities**. **This is the cache key (§9).** |
| **Dependencies** | §3.1–§3.4. |
| **Consumers** | `CompilerProfile::render_environment()`; anything needing generated headers/macros. |
| **Why independent** | **[OPINION]** Because `__STDC_VERSION__` needs identity **and** language standard together, and `stdint.h` needs the ABI. A single bundle means **one render step, one cache key, one confidence trail** — instead of four generators that can silently disagree. **[FACT]** `standard_headers(const ResolvedAbiModel&)` is already parameterised too narrowly; this prevents repeating that. |

### 3.6 `CompilerProfile` — *behaviour and spelling*

| | |
|---|---|
| **Purpose** | The dialect: keyword/type/attribute/intrinsic/pragma vocabulary; `resolve_abi()`; layout rules; **and the new responsibility: render an environment into spellings.** |
| **Ownership** | One per compiler dialect (not per version). |
| **Lifetime** | Process-wide, immutable, shared across threads. **[FACT]** Already guaranteed. |
| **Dependencies** | Core + profile value types only. |
| **Consumers** | M4 (seeding + keywords), M3 (layout), M7 (headers), M17. |
| **Why independent** | **[FACT] ADR-002: the profile is *the single door* for compiler-specific knowledge, and `predefined_macros()` is already named as part of that door.** This ADR does not add a door; it puts a working handle on the existing one. |

**Structural change:** replace the flat `predefined_macros()` accessor with
`render_environment(const CompilerEnvironment&, MacroSink&) const` — a **function of the facts**,
not a stored list.

### 3.7 `LanguageDialect` — *which language variant* **(NEW — C2/C3)**

| | |
|---|---|
| **Purpose** | The language variant in force: `iso_version` (201710L), `extensions[]` (DSP-C + its version, GNU), `hosted` (bool), `absent[]` (optional features the implementation does **not** provide). |
| **Ownership** | **DERIVED: `CompilerProfile::resolve_language(BuildCapabilities)`.** Same pattern as `resolve_abi()` / `resolve_architecture()`. |
| **Lifetime** | **Per `BuildCapabilities`**, immutable, returned by value. |
| **Dependencies** | `CompilerProfile` + `BuildCapabilities`. |
| **Consumers** | `render_environment()` (`__STDC_VERSION__`, `__STDC_HOSTED__`, `__DSPC__`, `__STDC_NO_*`); **`standard_headers()` — `hosted` governs whether hosted-only headers exist**. |
| **Why independent** | ISO version and dialect are **orthogonal axes that every compiler has**. GCC proves it: `-std=c17` vs `-std=**gnu**17` is the *same ISO version, different dialect*, and GCC signals it with a *separate* macro (`__STRICT_ANSI__`). MSVC has `/Za`; IAR has `-e`. TASKING merely made it loud (`__DSPC__` **alongside** `__STDC_VERSION__ 201710L`). **A single ISO scalar is under-modelled for every compiler, not just TASKING.** |

> **C2 is subsumed by C3 — there is no `CompilerFeatureSet`.** `__STDC_NO_THREADS__` is not a
> separate "feature" concept; it is a **negative conformance statement about the language variant**,
> and ISO C defines it in exactly those terms. `__STDC_HOSTED__ 0`, `__STDC_NO_THREADS__` and
> `__DSPC__` are one fact family: *which variant of C, with which optional parts, is in force*.
>
> **`CompilerIdentity` remains immutable and carries NO feature set.** Feature availability depends
> on `BuildCapabilities` (`--iso=c99` ⇒ atomics do not exist), and identity is defined as a **leaf,
> immutable per project**. A compiler's identity cannot change because the user passed `--iso=c99`.
> **Feature-test macros are renderings of `LanguageDialect`, never of identity.**

---

## 4. Architectural principle: facts vs spellings

> ### **A predefined macro is not a fact. It is one compiler's spelling of a fact.**

**[MEASURED] Evidence:**

| The fact | GCC | Clang | MSVC | TASKING | Where the fact LIVES |
|---|---|---|---|---|---|
| target is x86-64 | `__x86_64__` | `__x86_64__` | `_M_X64` | — | **`TargetArchitecture`** |
| target is TriCore | — | — | — | `__TRICORE__`, `__CPU__` | **`TargetArchitecture`** |
| compiler is GCC 16 | `__GNUC__ 16` | — | — | — | **`CompilerIdentity`** |
| compiler is MSVC 19.39 | — | — | `_MSC_VER 1939` | — | **`CompilerIdentity`** |
| `int` is 4 bytes | `__SIZEOF_INT__ 4` | `__SIZEOF_INT__ 4` | *(not defined)* | `__SIZEOF_INT__ 4` | **`TargetABI`** |
| language is C23 | `__STDC_VERSION__ 202311L` | same | same | same | **`BuildCapabilities`** |

**[FACT] `__x86_64__` is not a GCC macro.** Clang defines it identically. MSVC expresses the same
fact as `_M_X64`. **The fact is shared; only the spelling differs.**

**Where the fact lives:** §3.1–§3.4 — modelled **once**, compiler-neutrally.
**Where the spelling is rendered:** `CompilerProfile::render_environment()` — **the only place in the
system where a spelling may exist.**

```
   FACTS (neutral, modelled once)                    SPELLINGS (per profile, rendered)
   ┌───────────────────────────────┐
   │ CompilerIdentity   {Gnu,16,1} │──┐
   │ TargetArchitecture {X86_64}   │  │   render_environment(env, sink)
   │ TargetABI          {int:4,…}  │  ├──►  GccProfile      → __GNUC__ 16, __x86_64__ 1, __SIZEOF_INT__ 4
   │ BuildCapabilities  {C23,…}    │  ├──►  MsvcProfile     → _MSC_VER 1939, _M_X64 100
   └───────────────────────────────┘  ├──►  TaskingProfile  → __TASKING__ 1, __CPU__ tc33x
                                      └──►  IarProfile      → __IAR_SYSTEMS_ICC__ …
                                                    │
                                                    ▼
                                       MacroSink → Preprocessor::seed_predefined()
```

**[OPINION] Why this is not "hardcoding compiler-specific logic":** the engine never sees a spelling.
M4/M5/M6 receive a seeded table and never ask "is this GCC?". **Knowing spellings is the profile's
entire job (ADR-002).** Compiler-specific knowledge *inside a compiler profile* is the design
working; the same knowledge anywhere else is the design failing.

**Invariant (new):** *no module outside `Profile/` may reference `__GNUC__`, `_MSC_VER`, `_M_X64`,
`__TRICORE__`, or any other spelling. If the engine branches on a spelling, this ADR has been
violated.*

---

## 5. Predefined macro model

Every predefined macro belongs to **exactly one** source of truth.

| Category | Source of truth | Rendering rule | Examples | Probeable? | Generable? |
|---|---|---|---|---|---|
| **Architecture-derived** | `TargetArchitecture` | profile maps `family`/`variant` → its spelling | `__x86_64__`, `__aarch64__`, `__arm__`, `__TRICORE__`, `__CPU__`, `_M_X64` | **Yes** (`-dM`) | **Yes — once arch is modelled**; ❌ **not from ABI** (§6.2) |
| **ABI-derived** | `TargetABI` | pure function of scalar facts | `__CHAR_BIT__`, `__SIZEOF_INT__`, `__SIZEOF_POINTER__`, `__CHAR_UNSIGNED__`, `__BYTE_ORDER__`, `__INT_MAX__` | **Yes** (`-dM`, and cross-checkable vs DWARF) | ✅ **Yes, today** |
| **Compiler identity** | `CompilerIdentity` | version triple → spelling | `__GNUC__`, `__GNUC_MINOR__`, `__GNUC_PATCHLEVEL__`, `_MSC_VER`, `__TASKING__`, `__CTC__`, `__IAR_SYSTEMS_ICC__` | **Yes** (`-dM`) | **Yes — once identity is modelled**; ❌ not today |
| **Language dialect** (was "Language standard") | **`LanguageDialect`** (§3.7) — derived from `BuildCapabilities` | dialect → spelling | `__STDC__`, `__STDC_VERSION__`, **`__STDC_HOSTED__`**, **`__DSPC__`**, **`__DSPC_VERSION__`**, **`__STDC_NO_THREADS__`**, **`__STDC_NO_ATOMICS__`**, `__STRICT_ANSI__` | **Yes** | ✅ **Yes — once `LanguageDialect` is modelled**. Resolves N3: `__STDC_HOSTED__` is now **sourced** (`dialect.hosted`), never guessed |
| **Configured** | **M2 Project Import** (`-D` flags) | passed through verbatim | `NDEBUG`, `__SFRFILE__`, project switches | No (they *are* input) | ❌ **Not derivable — user input** |
| **Opaque / compiler internal** | *(not modelled)* | **only** via probe, as an unmodelled tail | `__SEG_FS`, `__GCC_ATOMIC_*`, `__FLT_EVAL_METHOD__` | **Yes** | ❌ **Deliberately not modelled** |

**[MEASURED] Justification for the last row.** GCC predefines **422**; the FreeRTOS corpus branches
on **2**. **[OPINION] Modelling all 422 would be exactly the "hardcode GCC assumptions" the
engineering rules forbid.** Model the classes that carry *meaning*; admit the tail exists; add to it
**only when a corpus proves a specific macro is needed**, and then as **data**, never as code.

### 5.1 `MacroDef` — the artifact record (minimal extension)

```cpp
struct MacroDef {
    std::string              name;
    std::vector<std::string> params;   // EMPTY  => object-like;  populated => function-like
    std::string              value;
};
```

**Rules (all three settled by measurement — see `ADR-016-MACRODEF-REVIEW.md`):**

1. **`MacroDef` stays an ARTIFACT. It is NOT promoted to a domain concept.** Facts (ABI,
   Architecture, LanguageDialect, Identity) are **rendered** into artifacts (the macro set,
   generated headers). Promoting `MacroDef` would invert the architecture — macros would become
   inputs, i.e. a hand-maintained list, which is the design being replaced.
2. **Definedness is presence in the collection. There is NO `is_defined` flag.**
   *not defined* = **absent**; `#define X` = `{name, {}, ""}`; `#define X 0` = `{name, {}, "0"}`.
   All three are already representable. **[MEASURED]** `gcc -dM -E -` maps onto them **losslessly**
   (undefined ⇒ absent — confirmed for `__STDC_NO_ATOMICS__`/`__STDC_NO_THREADS__`/`__STDC_NO_VLA__`;
   2 real empty-bodied macros exist: `__REGISTER_PREFIX__`, `__USER_LABEL_PREFIX__`). An
   `is_defined` flag would create **two ways to say "undefined"** — the C1 error again.
3. **`params` is required, and is the ONLY addition.** **[MEASURED]** GCC emits **11** function-like
   predefined macros (`__INT8_C(c)`, `__INTMAX_C(c) c ## LL`, …); **[FACT]** TASKING's KB records
   `__SFRFILE__(cpu)` as `functionLike: true` **and** `usedForParser: true`, used as
   `#include __SFRFILE__(__CPU__)` — **a TU using it cannot be preprocessed at all without this.**

**[OPINION] Rendering-order rule:** Configured (user `-D`) must be applied **last** and must be able
to **override** derived macros — that is what a real `-D` does. But an override of a *derived* macro
should be **recorded as a provenance conflict** (ADR-013), because it means our model and the user
disagree about a fact.

---

## 6. Standard headers and the environment

### 6.1 Why `stdint.h` / `stddef.h` / `stdbool.h` **were** derivable

**[FACT]** They are *purely statements about widths*, and the ABI genuinely contains the answer:
```
uint16_t  ⟺  "the unsigned type whose size is 2"  ⟸  ResolvedAbiModel::scalar(UnsignedShort).size
size_t    ⟺  "the unsigned type whose size == pointer_size"
```
`Profile/src/standard_headers.cpp` therefore renders them **from the ABI**, with the honesty rule
that an unrepresentable width is **omitted, not approximated**, and `wchar_t` is left undefined
because the ABI does not state its width. **[OPINION] That shipped and is correct.**

### 6.2 Why `__GNUC__` **was not** derivable — and why the analogy breaks

**[FACT]** Two independent reasons:

1. **`__GNUC__ 16` — the version is not modelled.** `id()` is an opaque string. There is no `16`
   anywhere. Not derivable because **the input does not exist**.
2. **`__x86_64__` — the ABI *under-determines* the architecture.** `pointer=8 ∧ little-endian` fits
   x86_64, aarch64 and riscv64 alike.

**[OPINION] This distinction is the heart of the ADR, and the `stdint.h` analogy is seductive enough
to state the limit explicitly:** `uint16_t` **is** a width fact — the ABI has the answer.
`__x86_64__` is **not** a width fact — the ABI has no answer, and never did. Deriving it anyway would
be **guessing an architecture**, which is exactly how a 4-byte `BaseType_t` appears where the
compiler has 8.

**Rule:** *derive when the fact is genuinely present; configure when it is not; never guess.*

### 6.3 Relationship

**Generated headers and predefined macros are the same operation** — rendering a
`CompilerEnvironment` into a compiler-visible artefact. They must share inputs, cache key, and
confidence trail. **[FACT]** `standard_headers(const ResolvedAbiModel&)` is parameterised too
narrowly (no arch, no identity). It should become part of `render_environment(env, …)`.

---

## 7. Target vs Host — **an invariant**

| Concept | Definition | Example (FreeRTOS) | Example (SAS_ECU) |
|---|---|---|---|
| **Host machine** | the box running the engine | Windows x64 | Windows x64 |
| **Host compiler** | builds/runs the harness | MinGW GCC 16.1 / MSVC | MSVC (`exec`), `tricore-elf-gcc` (build-only) |
| **Target compiler** | the compiler being **modelled** | GCC | TASKING `ctc` |
| **Target architecture** | the machine the code is **for** | **x86-64** | **TriCore TC33A** |
| **Target ABI** | widths/alignments of the target | `BaseType_t` = 8 | TriCore EABI |

### 7.1 Why *Host x64 ≠ Target x64*

**[FACT]** For FreeRTOS/MinGW the target arch **happens** to equal the host arch. **This is a
coincidence of that corpus**, not a rule.

**[OPINION] The trap this section exists to prevent:** it would be easy — and catastrophic — to
"fix" the `__x86_64__` bug by defining it **from the host**. That yields the right answer for
FreeRTOS and **silently corrupts every cross-compilation target**, including the entire TASKING
corpus. The bug would be invisible on the corpus we happened to test.

### 7.2 Why *Host x64 ≠ ARM target*

**[FACT]** SAS_ECU is TriCore analysed on an x64 host; FreeRTOS ships 58 GCC ports (ARM_CM4F,
RISC-V, TriCore_1782…) all cross-compiled. **[MEASURED]** Our own `gcc` backend reports
`build=1 exec=0` — it *is* a cross compiler. Host-derived target facts are wrong by construction for
every one of these.

### 7.3 The invariant

> **`HostEnvironment` may influence how a harness is BUILT and RUN.**
> **It may NEVER influence how source is PARSED, ANALYSED, or LAID OUT.**

**[FACT]** This is the same boundary the frozen Host Compatibility Architecture already draws: Compat
answers *"how do we run this on the host"*; §3.1–§3.4 answer *"what does the target mean"*.
**This ADR does not modify the frozen Compat design; it names the other half of the same line.**

---

## 8. Probe architecture

**[OPINION] Generalising a pattern that already exists and has already earned its keep.**

**[FACT] Precedent.** `GccDwarfBackend` compiles a probe with a real compiler, dumps DWARF, and
**derives the ABI empirically** instead of trusting documentation. That is how we learned
`tricore-elf-gcc` is **not** a natural-alignment compiler (`double` aligns to 4 per the TriCore
EABI). **[FACT]** The seams already exist: **`IValidationBackend`** and **`IProbeGenerator`** are
named plug-in interfaces in the frozen architecture.

### 8.1 Probe family

| Probe | Asks the compiler | Produces | Status |
|---|---|---|---|
| **ABI probe** | compile + read DWARF | scalar sizes/aligns, layout | **[FACT] exists** (`GccDwarfBackend`) |
| **Macro probe** | `gcc -dM -E -` (MSVC: `/EP /Zc:preprocessor`) | the real predefined set | **proposed** — **[MEASURED]** already run manually: 422 macros |
| **Compiler probe** | `--version` | `CompilerIdentity` triple | proposed |
| **Capability probe** | does flag X exist? | `BuildCapabilities` validation | future |

### 8.2 Assumed → Verified, without changing the abstraction

```
   Configured / documented           Probe (IValidationBackend)          Promoted
   CompilerIdentity{Gnu,16}   ──►    gcc --version  says 16.1.0   ──►   confidence = Verified
   TargetABI{int:4,ptr:8}     ──►    DWARF says 4/8               ──►   confidence = Verified
   Macro __GNUC__=16          ──►    gcc -dM says __GNUC__ 16     ──►   confidence = Verified
   Macro __CPU__=tc33x        ──►    ctc UNAVAILABLE              ──►   stays Documented
```

**[FACT] ADR-013 already requires a `Confidence` on every ABI fact.** This ADR extends the same
discipline to identity, architecture, and macros. **The `CompilerProfile` abstraction does not
change**: a probe writes *facts* into the environment; the profile still merely renders them. Probes
are optional; absence degrades confidence, never correctness.

**[FACT] Standing constraint, unchanged.** TASKING `ctc` is licence-gated. Its facts stay
`Documented`. **A probe must never fake a `ctc` run** — the backend returns structured errors when
unavailable, exactly as today.

**[OPINION] This closes the loop that caused this entire investigation.** The equivalence bug existed
because **nothing ever compared our environment to the real one**. A macro probe turns that
comparison into a **test** rather than an archaeological dig. **[OPINION]** That test is arguably the
single highest-value artefact this ADR enables.

---

## 9. Cache design

**[FACT] Current key is `profile.id()`** — `engine_facade.cpp: profile_include_dir(prof)` caches
generated headers in `map<profile_id, dir>` while generating them from `prof.default_abi()`.

**[FACT] This is a latent bug.** ADR-015 says the ABI is derived **per `BuildCapabilities`**. Two
projects with the **same profile** but different capabilities (`--uchar`, a different `--cpu`) derive
**different ABIs** yet **share one cached header directory**: the second silently receives the
first's `stdint.h`. It has not bitten only because nothing yet varies capabilities.

### Evaluation

| Candidate key component | Include? | Why |
|---|---|---|
| `profile.id()` | **Yes** | different dialects → different spellings |
| `CompilerIdentity` (version) | **Yes** | `__GNUC__` differs; GCC 11 vs 16 must not share |
| `TargetArchitecture` | **Yes** | `__x86_64__` vs `__TRICORE__`; **`BaseType_t` width depends on it** |
| `TargetABI` | **Yes** (or its digest) | `--uchar` flips `__CHAR_UNSIGNED__` **and** `stdint.h` |
| `BuildCapabilities` | **Yes** | language standard → `__STDC_VERSION__`; `-D` flags |
| Generated-environment **version** | **Yes** | our generator changes → stale artefacts must not survive |

### Decision

> **The cache key is a digest of the entire `CompilerEnvironment` plus a generator version.**

**[OPINION]** Since `CompilerEnvironment` is *defined* as the complete fact bundle (§3.5), this is
just "key the cache on the inputs" — which is the only defensible rule. Keying on a *subset* is how
the current bug exists.

**Consequences:**
- **Correctness:** distinct environments can never alias. The §9 latent bug disappears **by
  construction**, not by patching.
- **Cost:** more directories. **[OPINION]** Irrelevant — they are a few KB of text.
- **Debuggability:** a content-addressed directory per environment is *inspectable* — a real,
  diffable artefact of what we think the compiler is. **[OPINION]** Given that this bug survived
  because the environment was invisible, making it a file on disk is a feature.
- **Invalidation:** bumping the generator version invalidates everything. No staleness.

---

## 10. Ownership matrix

| Concept | **Owner** (writes) | Readers | Never touches |
|---|---|---|---|
| `CompilerIdentity` | M2 Import (config) / probe | M1 render, M16 report, M17 | Frontend, Semantic, Strategy |
| `TargetArchitecture` | M2 Import (config) / probe | M1 render, M3 layout, M17 | Frontend, Semantic, Strategy |
| `TargetABI` | **M1 `resolve_abi()` only** (derived) | M3, M1 render, M7, M10 | anyone writing it |
| `BuildCapabilities` | M2 Import | M1, M3 | Frontend, Semantic |
| `CompilerEnvironment` | M2 + M1 (assembled) | M1 render, cache | mutated by anyone |
| **Spellings (macros)** | **M1 `render_environment()` — ONLY** | M4 (seed only) | **every other module** |
| Generated headers | M1 render | M4 (include path), M17 (build) | — |
| `HostEnvironment` | M17 / Execution | M17, Compat, Host backends | **M4, M5, M6, M3 — INVARIANT §7.3** |

| Module | May read | May write | Must never know |
|---|---|---|---|
| **Frontend (M4)** | seeded macro table, include paths | nothing | any spelling; the host |
| **Semantic (M5)** | — | — | compiler identity; the host |
| **Analysis (M6)** | — | — | compiler identity; the host |
| **Generation (M7)** | env (for headers/compat) | — | the host's arch |
| **Execution (M17)** | `HostEnvironment`, env | run records | **may not feed host facts back into analysis** |

---

## 11. Validation strategy

**[OPINION] The architecture must be falsifiable. Each item below is a test, not a hope.**

| # | Validation | Method | Oracle | Status |
|---|---|---|---|---|
| 1 | **Macro equivalence** | our rendered set vs `gcc -dM -E -` | real GCC (422 macros) | **[MEASURED]** divergence proven; becomes a regression test |
| 2 | **Preprocessor equivalence** | our `-E` output vs `gcc -E` on one TU | real GCC | **[FACT] not yet possible — no preprocess-dump command.** Needed. |
| 3 | **ABI equivalence** | `StandardCLayout` vs DWARF | `GccDwarfBackend` | **[FACT] already passing** |
| 4 | **Generated headers** | compile a probe using our `stdint.h` | real compiler | partially exists |
| 5 | **FreeRTOS** | `BaseType_t` must be **8 bytes**; re-run Phase 3 | GCC | **the acceptance test for this ADR** |
| 6 | **TASKING (regression)** | canary **9**, `sccm_assignDefaultValues` **28**, suite **3143/0** | existing baselines | must not move |
| 7 | **Future compilers** | add Clang; prove **zero** engine changes | — | the real test of §2 |

**[OPINION] Item 6 is the one to watch.** TASKING already seeds macros from JSON; this refactor must
leave its behaviour byte-identical. **[HYPOTHESIS]** If migrating TASKING to `render_environment()`
changes its macro set, the abstraction is wrong — that is a stop-and-report condition, not a
"fix the test" condition.

---

## 12. Non-goals

This ADR does **not** solve, and must not be extended to solve:

- **Execution** — no harness has ever run against real ECU code. Untouched.
- **Coverage** — M13 vs `gcov` unmeasured. Untouched.
- **Harness generation** — B1 (stub signatures) and B2 (`const` params) are separate defects with
  separate root causes. **This ADR is a prerequisite for measuring them correctly, not a fix for
  them.**
- **Oracle** — the `volatile ⇒ hardware` defect (O1) is M8 domain-assumption, unrelated.
- **Host compatibility** — the frozen Compat architecture is **unchanged**. §7 names the same
  boundary from the other side; it does not redesign it.
- **M-1 (`string.h`)** — still valid, still queued, still blocked behind this.
- **M4 declaration spans** — unrelated; M4 stays frozen.
- **Modelling all 422 GCC macros** — explicitly rejected (§5).
- **Calling conventions** (`__cdecl`, `__stdcall`, `__interrupt`) — **N5, named not solved.**
  `ResolvedAbiModel` models sizes/alignments/endianness/bit-fields/enums — **not** parameter passing,
  register assignment or return conventions. This is a **pre-existing gap**, not introduced here, and
  it is recorded so the next engineer does not assume `TargetABI` covers it.
- **`__STDC_NO_ATOMICS__ 0` in the TASKING KB** — a **data** defect, not an architecture defect.
  Unverifiable without a licensed `ctc`, which must never be faked. Tracked outside this ADR.

---

## 13. Migration plan

**[OPINION] Every stage must leave the engine compiling and the suite green (3143/0). No stage may
be skipped; stages 1–3 are inert refactors that ship no behaviour change.**

| Stage | Content | Gate |
|---|---|---|
| **1** | Introduce `CompilerIdentity` (value type). Populate for `standard-c` + `tasking/tc1.8`. **Nothing consumes it.** | builds; **3143/0**; no behaviour change |
| **2** | Introduce `TargetArchitecture`. Populate both profiles. **Nothing consumes it.** | builds; **3143/0**; no behaviour change |
| **3** | Introduce `CompilerEnvironment` (bundle) + `render_environment()` **alongside** the existing `predefined_macros()`/`standard_headers()`. Re-key the cache (§9). **Migrate TASKING to render the *identical* macro set it renders today.** | builds; **3143/0**; **TASKING macro set byte-identical** ← the real gate |
| **4** | Render predefined macros for `standard-c`/GCC: ABI-derived family + `__GNUC__` + `__x86_64__` **only** (the 2 the corpus proves). Retire the flat accessor. | builds; **3143/0**; **`gcc -dM` equivalence test passes for the modelled subset** |
| **5** | **Re-run FreeRTOS Phase 3.** | **`BaseType_t` == 8 bytes**; re-measure 195 / 1,123 / 97.3% / 42.5% |
| **6** | Resume **M-2 re-check** → **M-1** (`string.h`) → **B2** (`const` params). | per their own reports |

**[FACT]** Stage 5 is the acceptance test. **[OPINION]** If `BaseType_t` is still 4 bytes after
stage 4, the model is wrong and implementation must stop rather than be patched.

**[OPINION] Stage 3's gate is the one that will actually catch a bad abstraction**, because TASKING is
the only profile with a real, working macro set today. If it cannot be expressed through
`render_environment()` unchanged, the design is inadequate — stop and revise the ADR.

---

## 14. Engineering rules (binding)

1. **No hardcoded compiler facts.** Versions and architectures are **data**, not code, not subclasses.
2. **No duplicated architecture knowledge.** A fact is modelled **once**; profiles render spellings.
3. **No host-derived target information.** §7.3 is an invariant, not a guideline.
4. **Facts modelled once; profiles render spellings.** Only `Profile/` may know a spelling.
5. **Prefer derivation over configuration** — *where the fact is genuinely present*. `uint16_t`:
   derive. `__x86_64__`: configure. **Deriving an absent fact is guessing.**
6. **Unknown must remain unknown rather than guessed.** Precedent: `wchar_t` is deliberately
   undefined; an unrepresentable width is omitted, not approximated. Code that needs it fails
   **visibly**.
7. **Every fact carries a Confidence (ADR-013).** `Assumed` → `Verified` only via a probe.
8. **Never fake a licence-gated compiler.** TASKING `ctc` facts stay `Documented`.

---

## 15. Review against existing ADRs and the frozen architecture

| Authority | Consistent? | Reasoning |
|---|---|---|
| **ADR-002** — CompilerProfile is the single door for compiler-specific knowledge | ✅ **Reinforces** | `predefined_macros()` is **already** named as part of that door. This ADR makes the door functional. Spellings are confined to `Profile/`; the engine never sees one. |
| **ADR-013** — every ABI fact carries a Confidence | ✅ **Extends** | Confidence now also attaches to identity, architecture and macros. Probes (§8) are the promotion path, mirroring the existing DWARF flow. |
| **ADR-015** — a profile does not *have* an ABI; it **derives** one per capabilities | ✅ **Reinforces, and fixes a violation** | `CompilerEnvironment` is per-capabilities by construction. The current cache (`profile.id()`) **violates ADR-015 today**; §9 restores it. |
| **Frozen Host Compatibility Architecture** | ✅ **Untouched** | Compat owns *"how do we run this on the host"*; this ADR owns *"what does the target mean"*. §7.3 draws the same line from the other side. No Compat class, table, or ownership changes. |
| **M4 frozen** | ✅ **Untouched** | M4 consumes a seeded macro table — an existing mechanism (`seed_predefined()`). No parser/semantic/span change. |
| **"Extend, don't add layers"** | ⚠️ **Judgement call** | This adds **two value types** and **one bundle** — no new module and no new layer. `Compat` was a new peer module; this is strictly smaller. **[OPINION]** Justified: §6.2 shows the information is **fundamentally absent**, not merely unplumbed. Without it, `__x86_64__` cannot be produced by any means other than guessing. |

**[OPINION] Recommendation: ACCEPT.** The alternative — leaving the model unable to state which
program is being analysed — means every measurement the engine produces is unfalsifiable, which is
precisely the failure this project has now hit **five times** and catalogued in
`TASKING_ENGINE_SNAPSHOT.md` §9.3: *a module that reports success while operating on wrong data.*

---

## 17. Review disposition

### Revision 3 (2026-07-16) — found by IMPLEMENTATION, not review

| Ref | Finding | Disposition |
|---|---|---|
| **T2-1** | §3.4 claimed `BuildCapabilities` carries `--cpu`. **[FACT]** It has four ABI-only fields. | ✅ **INCORPORATED** — §3.4 charter corrected: *user-selected build configuration*, the input to every `resolve_*`. **No field added.** |
| **T2-2** | Contract gate `--cpu=tc33x ⇒ {TriCore, tc1.8, FPU}` unmeetable | ✅ **ACCEPTED as a KB gap, not an architecture defect.** **[FACT]** The KB says the toolset *"derives the core from the processor"* but **never publishes the table**; `__FPU__` additionally needs `--fp-model`. Deriving either would violate **Rule 6**. T2 correctly returns the documented default (`tc1.8`) and leaves FPU unstated. **The gate needs a verified source, not a workaround.** |
| **T2-3** | Contract gate self-contradicts: *"3143/0 unchanged"* **and** *"add unit tests"* | ⚠️ **OPEN — contract defect, not an ADR defect.** Adding a test necessarily changes the count. **[OPINION]** Re-baseline to `3143 + N` so tasks can ship tests; `resolve_architecture`/`resolve_language` are otherwise untestable. **Owner decision required before T3.** |
| **T2-4** | `--iso` is **also** absent from `BuildCapabilities` | ✅ **INCORPORATED** — §3.4.2: target **and** language selection are declared inputs; T3 makes the widening **once**. |
| **T1-1** | KB says `product: "SmartCode"`, `version: "10.2r1"`, `vendor: "TASKING BV"`; code says `"VX-toolset"` | ⚠️ **OPEN — pre-existing code/KB divergence.** Different TASKING product lines. **[OPINION]** T1's *numeric version stays unknown* regardless (`__VERSION__` is documented by example as `"6.3r1 => 6003"` — a **different numbering line** from SmartCode 10.2r1, so rendering it from `10.2r1` would be a guess). Needs an owner ruling on **which source is authoritative when code and KB disagree**. |

### Revision 2 — every review comment incorporated or rejected

| Ref | Comment | Disposition |
|---|---|---|
| **C1** | `--cpu` modelled twice (§3.2 `variant` + §3.4) | ✅ **INCORPORATED** — §3.2: `resolve_architecture(caps)` |
| **C2** | Feature-test macros have no source of truth | ✅ **INCORPORATED via C3** — `LanguageDialect.absent[]`. **`CompilerFeatureSet` REJECTED** (over-design: one fact family, not two) |
| **C3** | "Language standard" is ISO-centric | ✅ **INCORPORATED** — §3.7 `LanguageDialect` |
| **MacroDef `params`** | fn-like macros unrepresentable | ✅ **INCORPORATED** — §5.1 |
| **MacroDef `is_defined`** | proposed in an earlier round | ❌ **REJECTED** — set membership already encodes it; would create two ways to say "undefined" |
| **MacroDef → fact-peer** | should it join `TargetABI`? | ❌ **REJECTED** — category error; macros are artifacts (§5.1 rule 1) |
| **N1** | Clang emits `__GNUC__ 4` — traces to no fact | ✅ **ACCEPTED as wording**: a profile MAY emit **compatibility spellings** that are not derivations; they carry `confidence = Documented`, never `Verified` |
| **N2** | `_MSC_FULL_VER` needs a build component | ✅ **ACCEPTED**: `CompilerIdentity` carries `build` (4th component); `version_text` is the escape hatch |
| **N3** | `__STDC_HOSTED__` would be guessed | ✅ **RESOLVED by C3** — now `LanguageDialect.hosted` |
| **N4** | AVR address spaces | ❌ **REJECTED as out of scope** — type qualifiers → existing `find_keyword`/`find_attribute` + frozen Compat `Placement` |
| **N5** | Calling conventions unmodelled | ✅ **ACCEPTED as a NON-GOAL** — added to §12. Named, not solved |
| **Q4 data** | `__STDC_NO_ATOMICS__ 0` self-contradictory | ⚠️ **DATA defect, not architecture.** KB `meaning` contradicts its own `example`. **Unverifiable — `ctc` licence-gated, must never be faked.** Tracked outside this ADR; `confidence = Documented` |
| **Cache redundancy** | ABI is `f(profile, caps)` | ✅ **ACCEPTED as wording** — including ABI is *forward*-correct (probes may override documented values); redundant only until then |
| **`CompilerEnvironment` owns nothing** | over-designed? | ✅ **ACCEPTED as wording** — §3.5 now states its justification is **ergonomic** (cache key + extension point), not ontological |

### Architecture verification

| Check | Result |
|---|---|
| Every review comment incorporated or explicitly rejected | ✅ — table above; 4 rejected **with reasons** |
| **No duplicated ownership** | ✅ — C1 removed the only instance (`--cpu`). `caps` holds requests; `resolve_*` produce answers |
| **Every fact has exactly one owner** | ✅ — Identity (config/probe) · Architecture (`resolve_architecture`) · ABI (`resolve_abi`) · Dialect (`resolve_language`) · caps (M2). `CompilerEnvironment` owns **nothing** — by design |
| **Every artifact is rendered from facts** | ✅ — macro set **and** generated headers both emitted by `render_environment(env, …)`. No hand-maintained lists survive |
| **No host information influences parsing** | ✅ — `HostEnvironment` has no consumer in M3/M4/M5/M6 (§10). C1 **strengthens** this: arch comes from `--cpu`/`-dumpmachine`, never from us |
| **No guessed information exists** | ✅ — N3 was the only guess; C3 sources it. Unknown target ⇒ `family = Unknown` ⇒ **no macro emitted** (Rule 6) |

---

## 18. Implementation roadmap (implementation tasks only — no design remains)

**Invariant: every task leaves the engine compiling and the suite at 3143/0.**
Rollback = revert that commit; all predecessors remain green.

| # | Task | Module | Files | Cx | Depends | Validation gate | Rollback |
|---|---|---|---|---|---|---|---|
| **T1** | `CompilerIdentity` value type (+`build`, `confidence`). Populate both profiles. **Nothing consumes it.** | M1 | `+profile/compiler_identity.h`, `standard_c_profile.*`, `tasking_profile.*`, `Profile.vcxproj` | **S** | — | builds; **3143/0**; **zero behaviour change** | revert |
| **T2** | `TargetArchitecture` value type + `resolve_architecture(caps)` virtual (default → `Unknown`). Implement for both profiles. **Nothing consumes it.** | M1 | `+profile/target_architecture.h`, `compiler_profile.h`, both profiles | **M** | T1 | builds; **3143/0**; zero behaviour change; **unit test: `--cpu=tc33x` ⇒ `TriCore/tc1.8/FPU`** | revert |
| **T3** | `LanguageDialect` value type + `resolve_language(caps)` virtual. Implement for both profiles. **Nothing consumes it.** | M1 | `+profile/language_dialect.h`, `compiler_profile.h`, both profiles | **M** | T1 | builds; **3143/0**; **unit test: TASKING ⇒ `iso=201710L, hosted=false, ext={DspC}, absent={Threads}`** | revert |
| **T4** | Extend `MacroDef` with `params`. Existing call sites pass `{}`. | M1 | `compiler_profile.h`, `tasking_profile.cpp` | **S** | — | builds; **3143/0**; **TASKING macro set byte-identical** | revert |
| **T5** | `CompilerEnvironment` bundle + `render_environment(env, sink)` **alongside** the existing `predefined_macros()`. Nothing calls it yet. | M1 | `+profile/compiler_environment.h`, `compiler_profile.h` | **M** | T1–T4 | builds; **3143/0** | revert |
| **T6** | **Migrate TASKING to `render_environment()`.** Retire `tasking_macros.inc` as a hand list. | M1 | `tasking_profile.cpp`, `-tasking_macros.inc` | **M** | T5 | 🔴 **THE GATE: TASKING renders byte-identically, OR every difference is explained and justified in writing** (see note) | revert to T5 |
| **T7** | Render for `standard-c`/GCC: ABI-derived family + `__GNUC__` + `__x86_64__` **only**. | M1 | `standard_c_profile.cpp` | **M** | T6 | **`gcc -dM` equivalence test passes for the modelled subset** | revert |
| **T8** | Re-key the generated-include cache on `digest(environment) + generator_version`. Fixes the ADR-015 violation (§9). | Engine | `engine_facade.cpp` | **S** | T5 | builds; **3143/0**; **two capability sets ⇒ two dirs** | revert |
| **T9** | Retire the flat `predefined_macros()`; `seed_predefined()` consumes the rendered set. | M1/M4 | `compiler_profile.h`, `preprocessor.*` (**seeding path only — M4 stays frozen**) | **M** | T6,T7 | builds; **3143/0** | revert |
| **T10** | **Re-run FreeRTOS Phase 3.** | — | — | **S** | T7,T9 | 🔴 **ACCEPTANCE: `BaseType_t` == 8 bytes**; re-measure 195 / 1,123 / 97.3% / 42.5% | n/a (measurement) |
| **T11** | `MacroProbeBackend` (`gcc -dM -E`, `gcc -dumpmachine`) → `Assumed` → `Verified`. **Optional.** | M1 | `+profile/macro_probe_backend.*` | **M** | T7 | probe agrees with rendered set | revert |

> **T6 gate wording (deliberate).** "Byte-identical" may be **unmeetable as literally stated**: our
> recorded `__STDC_NO_ATOMICS__ 0` may itself be a KB defect and `ctc` cannot arbitrate. The gate is
> therefore *"byte-identical, or every difference explained and justified in writing"* — otherwise
> the incentive is to **reproduce a bug in order to pass a gate**.

**Deferred until after T10 (unchanged, per their own reports):** M-2 re-check → M-1 (`string.h`,
which now has its missing input: `LanguageDialect.hosted`) → B2 (`const` params).

### First implementation — start here

> ## **T1 — `CompilerIdentity`**

- **Smallest:** one header, one value type, two profiles populate it.
- **Green:** compiles; suite untouched at **3143/0**.
- **Zero behaviour change:** nothing consumes it. Pure addition.
- **Establishes the architecture:** it is the one fact that is **configured, not derived** (§8.1 —
  `__GNUC__ 16` is underivable), so it anchors the fact/spelling split before any rendering exists.

---

## 16. Open questions — CLOSED at freeze

1. ✅ **CLOSED (implementation detail, not design).** Does `BuildCapabilities` already carry the
   language standard? `tasking_profile.cpp` implies yes (`__STDC_VERSION__` tracks `--iso`).
   **Verify during T3.** If absent, add the field to `BuildCapabilities` — it is a build switch, and
   this requires no architectural decision.
2. ✅ **CLOSED — DECIDED:** `TargetArchitecture::family` is a **closed enum**; `variant` is free
   text. Rationale: an open family string invites each profile to invent its own naming and
   re-creates the duplication problem one layer up.
3. ✅ **CLOSED — OUT OF SCOPE.** Should M2 ingest `compile_commands.json` to *observe* the
   environment rather than have it *declared*? **[FACT]** Include dirs are currently guessed by
   directory scan. This is a genuine, separate M2 gap and the natural future source of identity,
   arch and `-D` flags — but it is **not required by this ADR** and needs corpus evidence, not
   design speculation. Recorded, not scheduled.
4. ✅ **CLOSED — DECIDED:** `TargetArchitecture`, `CompilerIdentity` and `LanguageDialect` live in
   **`Profile/`**. They are leaf value types with no dependencies; a new module would violate
   "extend, don't add layers" for no benefit. **This also structurally enforces §7.3**: `Profile/`
   does not link `Execution/`, so a target fact **cannot** be constructed from the host.

---

## 19. FREEZE

**This architecture is FROZEN as of 2026-07-15.**

Three review rounds (adversarial → minimality → `MacroDef`) converged. The final round found **one**
defect, **one field** wide. Net cost over the original proposal: **one concept** (`LanguageDialect`),
**one field** (`MacroDef::params`), **one ownership correction** (C1) — and the model became **more
uniform**, since three facts now derive from `BuildCapabilities` through the single pattern ADR-015
established:

```
BuildCapabilities ──► profile.resolve_abi(caps)          ──► TargetABI          ┐
                  ──► profile.resolve_architecture(caps) ──► TargetArchitecture ├─► CompilerEnvironment
                  ──► profile.resolve_language(caps)     ──► LanguageDialect    ┘        │
CompilerIdentity  ─────────────────────────────────────────────────────────────►        │
                                                                                         ▼
                                                    profile.render_environment(env, sink)
                                                                 │
                                            ┌────────────────────┴────────────────────┐
                                            ▼                                         ▼
                                    predefined macros                       generated headers
                                       (ARTIFACTS — not facts)
```

**From this point onward, all changes to this architecture require evidence from a corpus, not
design speculation.**

**[OPINION] The precedent for that rule is this ADR's own history:** every defect in the review
series was found by **reading real data** — `tasking_macros.inc` (10 lines), `predefined_macros.json`,
`gcc -dM -E -` (422 macros) — and **not one** was found by reasoning. Revision 1 was written by
analogy from GCC and silently failed on the only compiler we ship. That is the sixth instance of the
failure mode recorded in `TASKING_ENGINE_SNAPSHOT.md` §9.3 — *validating against one exemplar and
generalising* — and it is precisely why the freeze rule is "corpus evidence, not speculation".

**Next action: implement T1 (`CompilerIdentity`).**
