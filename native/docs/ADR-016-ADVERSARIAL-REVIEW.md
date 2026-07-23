# ADR-016 — Adversarial Architecture Review

**Objective: falsify ADR-016.** Written against the ADR, not for it.
**Verdict: APPROVED WITH CHANGES** (3 required, 4 noted).
**Nothing implemented. ADR not modified.**

Date: 2026-07-15 · Reviewer's stance: assume the ADR is wrong.

---

## VERDICT SUMMARY

**The core thesis survives.** Facts-vs-spellings, host≠target, and "ABI under-determines
architecture" are **not falsifiable** — I tried and could not break them.

**The type model does NOT survive unchanged.** Three concrete defects, all found by testing against
**real data** rather than reasoning:

| # | Defect | Found by | Severity |
|---|---|---|---|
| **C1** | `--cpu` is modelled **twice** (§3.2 `variant` **and** §3.4 `BuildCapabilities`) | Part 1 | **Required** |
| **C2** | **Feature-test macros have NO source of truth** — 2 of TASKING's 10 real macros are unrepresentable | Part 6 / Part 8 | **Required** |
| **C3** | "Language standard" is ISO-centric — cannot express dialect extensions (DSP-C) | Part 6 | **Required** |

---

## PART 1 — Leaked responsibilities / ownership

### 🔴 C1 — `--cpu` / target variant is stored TWICE

**[FACT] The ADR contradicts itself.**
- §3.2 `TargetArchitecture` = `{family, variant, options}`, variant examples **`tc1.8`, `tc33x`**.
- §3.4 `BuildCapabilities` = "the customer's actual switches: `--uchar`, `--iso`, **`--cpu`** …".

**`--cpu=tc33x` and `TargetArchitecture::variant=tc33x` are the same fact in two places.** This
directly violates the ADR's own Engineering Rule 2 ("No duplicated architecture knowledge. A fact is
modelled once").

**[OPINION] Worse, it creates a consistency hazard.** Nothing prevents `caps.cpu = tc33x` with
`arch.variant = tc1.6`. Which wins? The ADR does not say. Silent disagreement between two copies of
one fact is *exactly* the failure class this ADR exists to prevent.

**Root cause of the error:** I mixed **input** and **resolved output** in one bundle.

**[OPINION] Resolution (and it makes the design better, not bigger):** `TargetArchitecture` must be
**derived**, exactly as the ABI is:
```
BuildCapabilities  --(profile.resolve_architecture)-->  TargetArchitecture
BuildCapabilities  --(profile.resolve_abi)          -->  TargetABI
```
This is **precisely ADR-015's existing pattern** ("a profile does not *have* an ABI, it *derives*
one"). A profile does not *have* an architecture either — `--cpu` selects it. This removes the
duplication, removes the ambiguity, and makes the model **more** consistent with the ADR it depends
on. **[OPINION]** That ADR-016 missed this is evidence it was written by analogy rather than by
following ADR-015 to its conclusion.

### Ownership matrix (corrected)

| Type | Genuinely owns | Owner (writes) | Derivable? | Duplicated? |
|---|---|---|---|---|
| `BuildCapabilities` | the user's switches — **the only true input** | M2 Import | ❌ input | no |
| `CompilerIdentity` | vendor/product/version | M2 config **or probe** | ❌ (version is not computable) | no |
| **`TargetArchitecture`** | family/variant/options | **should be `resolve_architecture(caps)`** | ✅ **YES — C1** | **YES — with caps** |
| `TargetABI` | widths/aligns | `resolve_abi(caps)` (ADR-015) | ✅ already derived | no |
| `CompilerEnvironment` | **nothing** — a tuple | assembled | ✅ trivially | — (see Part 9) |
| `CompilerProfile` | vocabulary + **spellings** | static | ❌ | no |

**[OPINION] `CompilerEnvironment` owns nothing.** It is a composition. It survives only on
ergonomics + cache-key grounds — see Part 9, where I attack it properly.

---

## PART 2 — Instantiate against all six compilers

| Compiler | Representable? | Problem found |
|---|---|---|
| **GCC** | ✅ | — |
| **TASKING** | ⚠️ | **C2, C3** — see Part 6 |
| **Clang** | ⚠️ | **N1 — dual identity** (below) |
| **MSVC** | ⚠️ | **N2 — version triple too narrow** |
| **IAR** | ✅ | `__IAR_SYSTEMS_ICC__`, `__VER__ 8040001` — an encoding of the triple. Renderable. |
| **Green Hills** | ✅ | `__ghs__`, `__GHS_VERSION_NUMBER` — same shape. |

### ⚠️ N1 — Clang has TWO identities (facts-vs-spellings edge case)

**[FACT]** Clang defines **both** `__clang_major__ 18` **and** `__GNUC__ 4`, `__GNUC_MINOR__ 2` — it
deliberately masquerades as GCC 4.2 for compatibility.

**[OPINION] This does not break the rule, but the ADR fails to name it.** `__GNUC__ 4` emitted from
`CompilerIdentity{Clang, 18}` is **not a derivation** — it is a **compatibility claim**. The ADR's
Part 5 test ("can every emitted macro be traced back to exactly one fact?") would answer *no* here:
`__GNUC__ 4` traces to no fact about Clang 18. It is a **spelling of a compatibility promise**.

**[OPINION]** Representable (a profile may emit whatever it likes), but the ADR should state that a
profile may emit **compatibility spellings** that are not derivations, and that these must carry
`confidence = Documented` (never `Verified` against Clang's own version).

### ⚠️ N2 — version triple cannot express `_MSC_FULL_VER`

**[FACT]** MSVC: `_MSC_VER 1939` (major·minor) but `_MSC_FULL_VER 193933519` needs a **build
number** — a **4th** component. ADR §3.1 defines only `major/minor/patch`.

**[OPINION]** Minor: add `build`, or accept `version_text` as the escape hatch. But it shows the
triple was chosen from GCC's shape, not from a survey — the same bias C1 came from.

---

## PART 3 — Cross-compilation (5 scenarios)

The invariant tested: *host may influence BUILD/RUN only; never PARSE/ANALYSE/LAYOUT.*

| # | Host | Target | Parse | Semantic | Layout | Execution | Verdict |
|---|---|---|---|---|---|---|---|
| 1 | Windows x64 | **TriCore TC33A** (SAS_ECU) | arch=TriCore ✓ | ✓ | TriCoreRecordLayout ✓ | MSVC host / `tricore-elf-gcc` build-only | ✅ **[MEASURED]** works today |
| 2 | Windows x64 | **x86-64** (FreeRTOS/MinGW) | arch=X86_64 ✓ | ✓ | ✓ | MinGW runs it | ⚠️ **coincidence** — see below |
| 3 | Linux x64 | TriCore | identical to #1 | ✓ | ✓ | different host paths only | ✅ |
| 4 | x64 | **RISC-V 64** | arch=RiscV64 ✓ | ✓ | ✓ | build-only | ✅ |
| 5 | **ARM64 host** | **x86 target** | arch=X86_32 ✓ | ✓ | ✓ | cannot exec | ✅ — inverted case still clean |

**[FACT] No path in the ADR lets the host reach parse/semantic/layout.** `HostEnvironment` (§5/§7)
has no consumers in M3/M4/M5/M6 in the ownership matrix (§10). **The invariant holds.**

### 🟡 The one live hazard — scenario 2

**[FACT]** For FreeRTOS/MinGW, host arch **==** target arch **by coincidence**.

**[OPINION] The ADR names this trap (§7.1) but provides no *mechanism* to enforce it.** Rule 3 ("no
host-derived target information") is a **comment**, not a compile-time barrier. A future engineer
"fixing" `__x86_64__` from the host would make scenario 2 pass and scenarios 1/3/4/5 silently wrong —
and **the FreeRTOS corpus would not catch it**.

**[OPINION] Recommendation (noted, not required):** the enforcement should be structural — e.g.
`TargetArchitecture` unconstructible from `HostEnvironment` because `Profile/` does not link
`Execution/`. The existing dependency direction (`Core → Profile → … → Execution`) already gives this
for free **if** `TargetArchitecture` lives in `Profile/` (as §16 Q4 proposes). **That is the real
argument for that placement — the ADR justifies it on "no new layers" grounds, which is the weaker
reason.**

---

## PART 4 — Cache collisions

**Proposed key:** `digest(CompilerEnvironment) + generator_version`, where env =
`{Identity, Arch, ABI, BuildCapabilities}`.

| Attempted collision | Result |
|---|---|
| same compiler, **different CPU** | ❌ no collision — arch.variant **and** caps.cpu both differ |
| same CPU, **different language standard** | ❌ no collision — caps differ |
| same profile, **different ABI** | ❌ no collision — ABI in key |
| same ABI, **different predefined macros** | ❌ no collision — identity/arch in key |
| **same everything except host** | ✅ **same key — CORRECT.** Host must not affect generated artefacts |

**[FACT] I could not construct a collision.** The key is the complete input set; that is the only
defensible rule, and it is sound.

### 🟡 But: the key contains redundancy (and C1 makes it worse)

**[OPINION]** `ABI = resolve_abi(profile, caps)` — so `{profile, caps}` **already determines** ABI.
Including ABI is redundant **today**. It becomes non-redundant **only once probes (§8) can override
documented values with measured ones** — at which point ABI is no longer a pure function of caps.

**[OPINION] So including ABI is *forward*-correct but *currently* redundant** — the ADR should say
so, because "we hash a derived value" looks like a mistake to the next reader. The same argument
applies to `TargetArchitecture` after C1 is fixed: it becomes `resolve_architecture(caps)`, i.e.
derived, and its presence in the key is likewise redundant-until-probed.

**Verdict: cache design SURVIVES.** No change required beyond C1's knock-on.

---

## PART 5 — Against real `gcc -dM -E -`

**[MEASURED]** GCC 16.1.0 emits **422** macros. The ADR proposes emitting the modelled subset only.

| Question | Answer |
|---|---|
| Can every **emitted** macro trace to exactly one fact? | ✅ **Yes** for the 4 modelled classes — **except N1** (Clang's `__GNUC__ 4` traces to no fact) |
| Can every **fact** explain every emitted macro? | ✅ Yes, by construction |
| Is any emitted macro **guessed**? | ⚠️ **One: `__STDC_HOSTED__`** — see below |

### 🟡 N3 — `__STDC_HOSTED__` is a guess for `standard-c`

**[FACT] Real evidence:** GCC emits `__STDC_HOSTED__ 1`; **TASKING emits `__STDC_HOSTED__ 0`**
(`tasking_macros.inc`). Hosted vs **freestanding** is a genuine, load-bearing difference — it changes
which standard headers must exist.

**[OPINION]** ADR §5 files `__STDC_HOSTED__` under "Language standard / source = BuildCapabilities".
But nothing in `BuildCapabilities` is stated to carry it, and for a bare `standard-c` profile we
would have to **pick** 1 or 0. **That is a guess**, and Rule 6 says unknown must remain unknown.
Sharpened by C2 below: hosted-ness is really an **environment capability**, not a language *version*.

**[OPINION] Not fatal** — it is one macro, and the fix is to source it explicitly rather than default
it. But per the ADR's own Part 5 criterion ("if any emitted macro is guessed, the architecture
fails"), this must be closed before Stage 4.

---

## PART 6 — TASKING (the most important review) 🔴

**[FACT] I read the real macro table.** `Profile/src/tasking_macros.inc` — **10 macros**:

| # | Macro | Value | ADR-016 category | Representable? |
|---|---|---|---|---|
| 1 | `__CTC__` | 1 | Compiler identity | ✅ |
| 2 | `__TASKING__` | 1 | Compiler identity | ✅ |
| 3 | `__CORE_TC18__` | 1 | **Target architecture** (core tc1.8) | ✅ |
| 4 | `__STDC_VERSION__` | 201710L | Language standard (C17) | ✅ |
| 5 | `__STDC_HOSTED__` | **0** | Language standard | ⚠️ **N3** — freestanding |
| 6 | **`__STDC_NO_ATOMICS__`** | 0 | **NONE** | 🔴 **C2** |
| 7 | **`__STDC_NO_THREADS__`** | 1 | **NONE** | 🔴 **C2** |
| 8 | `__DOUBLE_FP__` | 1 | Arch `options` ∧ caps | ✅ (see note) |
| 9 | **`__DSPC__`** | 1 | **NONE — dialect** | 🔴 **C3** |
| 10 | **`__DSPC_VERSION__`** | 200001L | **NONE — dialect** | 🔴 **C3** |
| 11 | `__FPU__` | 1 | Arch `options` | ✅ |

**[MEASURED] 3 of 11 macros (27%) cannot be expressed by ADR-016's six categories.** The ADR's own
Stage-3 gate demands TASKING render **byte-identically**. **On today's design it cannot.**

### 🔴 C2 — Feature-test / capability macros have no source of truth

**[FACT]** `__STDC_NO_ATOMICS__`, `__STDC_NO_THREADS__` state **which optional language features this
implementation supports**. That is:
- **not** architecture (TriCore hardware has nothing to say about `<threads.h>`)
- **not** ABI (no widths involved)
- **not** the language standard version (C17 *permits* both; the implementation chooses)
- **not** configured (the user did not ask)
- **not** opaque (they are meaningful and standardised)
- ⚠️ **arguably** compiler identity — but §3.1 defines `CompilerIdentity` as **vendor + product +
  version triple + text + id**. **There is no feature set.**

**[OPINION]** Deriving them from the version (`if TASKING ≥ 6.3 then no threads`) would be
**hardcoded compiler-specific logic in a table** — precisely Rule 1's prohibition, and unverifiable.

**These are exactly Part 8's "feature-test macros". ADR-016 does not support them.**

### 🔴 C3 — "Language standard" is ISO-version-centric

**[FACT]** `__DSPC__ 1` and `__DSPC_VERSION__ 200001L` declare **DSP-C**, an embedded-C dialect
extension — orthogonal to `__STDC_VERSION__ 201710L`, which TASKING emits **simultaneously**.

**[OPINION]** ADR §5's "Language standard → source: BuildCapabilities → `__STDC_VERSION__`" models a
**single ISO version scalar**. It cannot express "C17 **plus** DSP-C 2000.01". The concept must widen
from `LanguageStandard` to **`LanguageDialect { iso_version, extensions[] }`**.

**[OPINION]** This also cleanly rehomes `__STDC_NO_ATOMICS__`/`__STDC_NO_THREADS__` (C2): they are
*negative* dialect facts — "this dialect omits atomics". **C2 and C3 are the same wound**: the ADR
modelled *language version* where it needed *language dialect + implementation capabilities*.

### ✅ What TASKING proves the ADR got RIGHT

**[OPINION] Worth stating, because the design survives where it counts:**
- `__CORE_TC18__` is **architecture**, not compiler — **exactly** the facts-vs-spellings thesis, and
  independent confirmation from a second compiler that `TargetArchitecture` must exist.
- `__CPU__` "added once `--cpu` is known" is **[FACT]** the leak ADR §3.2 predicted — the ADR
  correctly diagnosed it, then **[OPINION]** re-committed the same error as C1.
- `__FPU__`/`__DOUBLE_FP__` land in `TargetArchitecture::options` — §3.2 explicitly listed
  "FPU present", so the design anticipated them.

---

## PART 7 — Future compilers

| Compiler | New arch? | New ownership? | New module? | Special case? |
|---|---|---|---|---|
| **ARMCLANG** | no (Arm32/AArch64) | no | no | **N1** (dual identity, like Clang) |
| **TI ARM CGT** | no | no | no | `__TI_COMPILER_VERSION__` — triple encoding ✅ |
| **Cosmic** | no | no | no | ✅ |
| **Keil (armcc)** | no | no | no | `__ARMCC_VERSION` ✅ |
| **ICCAVR** | **AVR family** | no | no | ⚠️ **N4** below |

### 🟡 N4 — AVR stresses the model, but does not break it

**[FACT]** AVR is **8-bit Harvard** with **separate code/data address spaces** (`__flash`, `__memx`).

- `int`=2 bytes → `TargetABI` ✅
- family=`Avr`, variant=`atmega328p` → `TargetArchitecture` ✅
- **Address spaces** → **NOT ADR-016**. They are *type qualifiers* → `find_attribute`/`find_keyword`
  (existing vocabulary) for parsing, and the **frozen Compat architecture** for host mapping
  (Placement class). **[OPINION] Correctly out of scope** — and reassuring: Compat already has a
  `Placement` classification for exactly this, so the two designs compose.

**[OPINION] No future compiler in this list requires a new module or new ownership.** Part 7
**passes**.

---

## PART 8 — Future features

| Feature | Supported without redesign? | Home |
|---|---|---|
| built-in functions (`__builtin_memcpy`) | ✅ | `find_intrinsic()` — exists |
| built-in types (`__fract`) | ✅ | `TypeInfo` / `find_type()` — exists |
| compiler attributes | ✅ | `find_attribute()` — exists |
| target intrinsics | ✅ | `find_intrinsic()` — exists |
| **calling conventions** (`__cdecl`, `__stdcall`, `__interrupt`) | ⚠️ **N5** | **nowhere** — `ResolvedAbiModel` has no calling convention |
| **feature-test macros** | 🔴 **NO — C2** | **nowhere** |

### 🟡 N5 — calling conventions are unmodelled

**[FACT]** `ResolvedAbiModel` models sizes/aligns/endianness/bitfields/enums — **not** parameter
passing, register assignment, or return conventions.

**[OPINION] Pre-existing gap, not caused by ADR-016, and arguably a legitimate non-goal** (§12 lists
harness generation as out of scope, and calling conventions only bite at the ABI boundary when
*linking* against real objects). **But the ADR claims to be "the authoritative design for all future
compiler profiles"** — and calling convention is unambiguously a compiler-profile fact. **[OPINION]**
It should be named as a **known gap** in §12 Non-Goals rather than silently omitted, so the next
engineer does not assume `TargetABI` covers it.

---

## PART 9 — Delete something

| Candidate | Can it disappear? | Verdict |
|---|---|---|
| `BuildCapabilities` | ❌ | Already exists; ADR-015 requires it. It is **the only true input**. |
| `TargetABI` | ❌ | Exists; empirically validated vs DWARF. |
| `TargetArchitecture` | ❌ | **§6.2 is unfalsifiable**: `ptr=8 ∧ little-endian` fits x86_64/aarch64/riscv64. **TASKING independently confirms** it (`__CORE_TC18__`). **Deleting it re-creates the original bug.** |
| `CompilerIdentity` | ❌ | `__GNUC__ 16` / `__CTC__` are not computable from anything else. |
| **`CompilerEnvironment`** | ⚠️ **YES — with loss** | **The genuine attack.** |

### The honest attack on `CompilerEnvironment`

**[FACT] It owns nothing.** It is a 4-tuple. `render_environment(identity, arch, abi, caps, sink)`
would work identically.

**[OPINION] It survives — but on weaker grounds than the ADR implies**, and the ADR should say so:
1. **The cache key needs a single hashable thing** (§9). A tuple hashed at each call site invites
   someone to omit a member — **which is the exact bug it exists to fix**.
2. **It is the extension point.** C3 adds `LanguageDialect` as a 5th fact; with a bundle that is one
   struct field, without it that is a signature change at every call site — and **the review just
   proved a 5th fact is needed**, so this is demonstrated, not hypothetical.
3. **[OPINION] Not over-design, but it is the thinnest type here.** It should be justified as *"the
   cache key and the extension point"*, not as a domain concept. ADR §3.5 slightly oversells it by
   calling it "the complete answer to what program are we analysing" — it is a tuple that *holds*
   that answer.

**Verdict: no type is deletable without losing capability. Part 9 passes** — with the caveat that
`CompilerEnvironment`'s justification is ergonomic, not ontological.

---

## FINAL VERDICT

# ⚠️ APPROVED WITH CHANGES

**Implementation may NOT begin until C1–C3 are resolved in the ADR.**

### What survived (I attacked these and failed)

- **Facts vs spellings** — TASKING's `__CORE_TC18__` independently confirms it from a second
  compiler.
- **ABI under-determines architecture** (§6.2) — unfalsifiable; the deletion test re-derives the
  original bug.
- **Host ≠ target invariant** — all 5 cross-compilation scenarios clean.
- **Cache key** — **no collision constructible**.
- **Future compilers** — none of 5 needs a new module or ownership.

### Required changes

| # | Change | Why | Evidence | Prevents |
|---|---|---|---|---|
| **C1** | **`TargetArchitecture` must be DERIVED** — `resolve_architecture(caps)`, not configured beside `caps` | `--cpu` currently modelled **twice** (§3.2 `variant` + §3.4 `--cpu`); violates the ADR's own Rule 2 | ADR §3.2 vs §3.4, self-contradiction | Two copies of one fact silently disagreeing — **the exact failure class this ADR exists to prevent** |
| **C2** | **Add implementation-capability facts** (feature set) | `__STDC_NO_ATOMICS__`, `__STDC_NO_THREADS__` map to **none** of the six categories; `CompilerIdentity` has no feature set | **[FACT]** `tasking_macros.inc` — real, shipping, 2 of 11 | Stage-3 gate ("TASKING byte-identical") **cannot pass**; feature-test macros (Part 8) have no home |
| **C3** | **`LanguageStandard` → `LanguageDialect {iso_version, extensions[]}`** | `__DSPC__` + `__DSPC_VERSION__` coexist **with** `__STDC_VERSION__ 201710L`; a scalar cannot express both | **[FACT]** `tasking_macros.inc` | TASKING unrepresentable; also rehomes C2 cleanly |

**[OPINION] C2 and C3 are one wound:** the ADR modelled *language version* where it needed *language
dialect + implementation capabilities*. Fixing C3 largely fixes C2 (`__STDC_NO_ATOMICS__` is a
negative dialect fact).

### Noted (not blocking)

- **N1** Clang dual identity — `__GNUC__ 4` from Clang is a **compatibility spelling**, not a
  derivation. Name it; force `confidence = Documented`.
- **N2** version triple cannot express `_MSC_FULL_VER` (needs a build component).
- **N3** `__STDC_HOSTED__` would be **guessed** for `standard-c` — violates the ADR's own Part 5
  criterion. Source it explicitly (TASKING=0, GCC=1 are **[FACT]** both real).
- **N4** AVR address spaces correctly out of scope — they compose with frozen Compat `Placement`.
- **N5** **calling conventions are unmodelled** and not listed as a non-goal. Name the gap.

### The meta-finding

**[OPINION] Every defect above was found by reading `tasking_macros.inc` — 10 lines of real data —
not by reasoning.** The ADR was written by analogy from GCC (a hosted, ISO-centric, mainstream
compiler) and the analogy silently failed on the one compiler we actually ship: TASKING is
**freestanding** (`__STDC_HOSTED__ 0`), has **dialect extensions** (DSP-C), and declares **absent
features** — none of which GCC exercises.

This is the **sixth** instance of this project's dominant failure mode
(`TASKING_ENGINE_SNAPSHOT.md` §9.3, §9.6): *validating against one exemplar and generalising*.
**[OPINION] The ADR's own Stage-3 gate — "TASKING must render byte-identically" — was correctly
chosen as the real test. This review just ran that gate on paper, and it FAILED. That is the gate
working exactly as designed, one implementation stage earlier than it would have.**
