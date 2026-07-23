# Engineering Decision Report — Target Selection Ownership

**Question.** ADR-016 requires `resolve_architecture(BuildCapabilities)`, yet `BuildCapabilities`
contains no target selector. Where does the selected CPU belong?

**Investigation only. Nothing implemented. No redesign. T3 not started.**

Date: 2026-07-16

---

## Verdict

> **`BuildCapabilities` is not missing a field — its *charter* is too narrow.**
> **Smallest fix: widen the charter to its own name and add one neutral field. NO new concept.**
> **Do it once, as part of T3, because T3 needs the identical widening for `--iso`.**

---

## Evidence

### E1 — `resolve_abi()` does **not** consult core or cpu

**[MEASURED]** `tasking_profile.cpp`: every `core`/`cpu` hit is a **comment** or a fixed
`rules_.tricore.*` layout constant. `resolve_abi(caps)` reads only `char_unsigned`,
`signed_bitfields`, `integer_enumeration`, `tradeoff`.

**⇒ As modelled, the TriCore ABI is core-invariant.** Therefore **cpu/core is NOT an ABI-affecting
option**, and `BuildCapabilities` — whose documented charter is *"the compiler options that CHANGE
THE ABI"* — **correctly excludes it today.**

### E2 — the target-selection concept already exists, homeless

**[FACT]** `gcc_dwarf_backend.h:39`:
```cpp
std::string target_flag;     // e.g. "-mtc18" (may be empty)
```
A target selector, living in a **validation-backend config** — i.e. HostEnvironment territory.

**[FACT]** `compiler_profile.h:105`: *"a build may override some (e.g. `__CPU__`) once the project's
`--cpu` is known."* **[FACT]** `tasking_profile.cpp:199`: same.

**⇒ The code has anticipated target selection three times and never modelled it.** It is scattered
into a backend config and two comments.

### E3 — TASKING has **two** distinct flags, and one derives the other

**[FACT]** `compiler_flags.json`: `--core` (default **`tc1.8`**) → `__CORE_TC18__`. `--cpu` is a
*control-program* (`cctc`) option naming a **processor**.

> *"If you use Eclipse or the control program option `--cpu`, the TriCore toolset **derives the core
> from the processor** you selected."*

**⇒ The chain is `cpu (device) → core (architecture) → macros/instructions`.**
`cpu` is the **question**; `core` is the **answer** — and `core` is already `TargetArchitecture::variant`.
**[FACT]** The cpu→core table is **not published in our KB**, so the mapping remains unknowable
regardless of where the field lives. *(Confirmed in T2; unchanged.)*

### E4 — ADR-016 §3.4 already widened the charter; the code never did

**[FACT]** ADR-016 §3.4 defines `BuildCapabilities` as *"the customer's actual switches: `--uchar`,
`--iso`, **`--cpu`**, `--signed-bitfields`, language standard, `-D` flags."*
**[FACT]** The code defines it as *"neutral, **ABI-affecting** build options."*

**⇒ The contradiction is not "a missing field". It is two different charters wearing one name.**

### E5 — 🔴 **This is not a cpu problem. T3 hits it identically.**

**[FACT]** `BuildCapabilities` has **four** fields: `char_unsigned`, `signed_bitfields`,
`integer_enumeration`, `tradeoff`. **`--iso` is not among them.**

**⇒ `resolve_language(caps)` (T3) cannot derive `__STDC_VERSION__` either.** The same wall, one task
early. **[OPINION] Treating this as a cpu issue would fix it twice and badly.**

---

## Answers

### 1. Where should the selected CPU logically live?

**As an input, alongside the other build switches — i.e. in `BuildCapabilities`.** It is a *selection
the customer made*, not a fact we derived. Its neutral form is a **target selector** whose vocabulary
is the profile's own (`tc33x`, `x86_64-w64-mingw32`, `Cortex-M4`).

### 2. Is `BuildCapabilities` missing information?

**No — it is correctly complete for its *current* charter (ABI-affecting options), per E1.**
It is missing information **for the charter ADR-016 assigns it** (universal resolver input, E4).
**The defect is the charter, not the struct.**

### 3. Does ADR-015 already define this elsewhere?

**No.** ADR-015 defines only the *pattern* — *"a profile does not HAVE an ABI; `resolve_abi(caps)`
DERIVES one"* — and is silent on target selection. **[OPINION] But ADR-015 implies the rule that
settles this:** every `resolve_*` takes `caps`, so **`caps` must carry every input those resolvers
need.** ADR-016 made `caps` the input to three resolvers while the code still scopes it to one. E2's
`target_flag` is the concept leaking into a backend for want of a home.

### 4. Should cpu selection become part of `BuildCapabilities` — or is that architecturally wrong?

**It should — but only if the charter widens with it.** Adding `cpu` under the *current* charter
would be **wrong**: E1 proves cpu is not ABI-affecting, so it would violate the struct's own
documented scope.

**On ADR-001 ("never raw flag strings, never a compiler-name branch") — this does NOT violate it:**
- The engine never sees `--cpu`; **M2 maps `--cpu=tc33x` → `caps.target_selector = "tc33x"`**, exactly
  as `--uchar` → `char_unsigned`. The *flag* stays out; the *value* comes in.
- The engine never **reads** the selector — only profiles interpret it. No compiler-name branch.
- **[FACT] Precedent already accepted:** ADR-016 §16 Q2 decided `TargetArchitecture::variant` is
  **free text** precisely because device vocabulary is irreducibly vendor-specific. If free text is
  acceptable for the *answer*, it is acceptable for the *question*.
- **[OPINION] There is no neutral device taxonomy to invent.** "tc33x" is not a flag; it is a
  proper noun. Any attempt to enumerate the world's devices in our enum would be worse.

### 5. If a new concept is required, prove existing concepts cannot own it

**No new concept is required.** Each alternative fails against an existing rule:

| Candidate owner | Verdict | Why |
|---|---|---|
| **`BuildCapabilities`** | ✅ **correct**, once the charter widens | It is *the customer's switches*. `--cpu` is a switch. Its own **name** already says "Build", not "Abi". |
| `TargetArchitecture` | ❌ | That is the **answer**. Storing the question there is **exactly C1** — the duplication we just removed. |
| `CompilerIdentity` | ❌ | Compiler ≠ target. Identity is **caps-independent and immutable per project**; a target selection is neither. |
| `CompilerEnvironment` | ❌ | It is a *bundle*, owns nothing (ADR §3.5). It already **contains** `caps` — putting the selector beside caps rather than *in* it invents a second input for no gain. |
| `HostEnvironment` | ❌ **forbidden** | ADR-016 §7. Deriving the target from the host passes FreeRTOS and silently corrupts every cross target. |
| **A new `TargetSelection` type** | ❌ **over-design** | It would hold **one string**, live beside `caps`, be passed to all three resolvers with `caps`, and be part of the cache key with `caps`. **A type that always travels with another type, and is never used without it, is a field.** |

### 6. Smallest change that restores consistency

**One change, no new type, no change to T1 or T2 code:**

1. **Widen `BuildCapabilities`' documented charter** from *"neutral, ABI-affecting build options"* to
   *"the customer's neutral build options — the input to every `CompilerProfile::resolve_*`"*.
   Its name already says this.
2. **Add `std::string_view target_selector = {}`** — empty ⇒ not stated ⇒ `resolve_architecture`
   returns `ArchFamily::Unknown` (INV-6 preserved; T2's behaviour unchanged).
3. **ADR-016 §3.4 then matches reality** rather than describing a struct that never existed.

`constexpr defaults()` and the defaulted `operator==` both survive a `string_view` member, so the
cache key (§9) keeps working unchanged.

---

## Recommendation

**Fold this into T3, do not make it a separate task.**

**[OPINION] Rationale:** E5 shows T3 needs the *identical* widening for `--iso`. Doing it now for
`--cpu` alone would touch the same struct and the same charter twice, and would add a field **nothing
can consume** — the KB publishes no cpu→core table (E3), so `target_selector` cannot change any
behaviour today. Adding an inert field now is speculation; adding it alongside `--iso`, which
`resolve_language` **will** consume immediately, is one honest change that serves both.

**T2 stands unmodified.** Its `Unknown` / documented-default behaviour is correct under either
outcome.

### Two pre-existing inconsistencies found (report only — T1 is accepted and unmodified)

**[FACT]** `CompilerProfiles/Tasking/compiler_profile.json` states:
```json
"name": "TASKING SmartCode - TriCore C/C++ Toolset",
"vendor": "TASKING BV",  "product": "SmartCode",  "version": "10.2r1",
"documentReference": "MA260-800 (v10.2r1) November 29, 2023"
```
But **[FACT]** `tasking_profile.h::display_name()` says **"TASKING VX-toolset"**, and my T1 identity
used `product = "VX-toolset"`. **SmartCode and VX-toolset are different TASKING product lines.**
The code and the KB disagree, and this **pre-dates T1** — I inherited the code's vocabulary.

**[OPINION] My T1 "version is unknown" decision still stands, and this evidence *supports* it.** The
KB gives the **toolset** version (SmartCode **10.2r1**) while `predefined_macros.json` documents
`__VERSION__` by example as **"6.3r1 => 6003"** — a *different numbering line*. So the KB states a
product version but **not** the `ctc` `__VERSION__` value. Rendering `__VERSION__` from `10.2r1`
would be a guess.

**[HYPOTHESIS]** `vendor`/`product`/`version_text` could legitimately be corrected from
`compiler_profile.json` (`TASKING BV` / `SmartCode` / `10.2r1`), leaving the numeric
`CompilerVersion` unknown. **Not proposed as an action** — T1 is accepted and frozen, and this needs
a decision about which source is authoritative when code and KB disagree.
