# Knowledge Base Amendments — v1.2

**Scope:** `CompilerProfiles/Tasking/*` — specifically `layout_rules.json` and `data_types.json`.
**Trigger:** The M3 design gate inspected the frozen KB before writing layout code, and found a defect plus four undeclared assumptions.
**Governing decision:** **ADR-013** — *the compiler is the source of truth for the KB; documentation is supporting evidence.*

> **KB schema version: 1.1 → 1.2.** Additive. No consumer breaks.

---

## Summary

| # | Amendment | Category | Severity |
|---|---|---|---|
| **KB-01** | Plain `int` bit-field signedness: `signed` → **`unsigned`** | Knowledge Base | 🔴 **Defect** |
| **KB-02** | Every ABI/layout rule gains **`confidence`** (`documented` / `assumed` / `verified`) | Knowledge Base | 🟠 Schema |
| **KB-03** | Five rules reclassified from *implied fact* → **`assumed`** | Knowledge Base | 🟠 Honesty |
| **KB-04** | ABI facts that depend on **compiler options** made explicit | Knowledge Base | 🟠 Correctness |
| **KB-05** | Non-natural alignment — **confirmed correct**, elevated to a warning | Documentation | ℹ️ Note |

---

## KB-01 — 🔴 Plain `int` bit-field signedness: `signed` → `unsigned`

### Previous
`CompilerProfiles/Tasking/layout_rules.json`:
```json
"bitFieldPlainIntSignedness": "signed"
```

### Reason
**It is wrong.** Two independent sources in the same frozen KB say the opposite:

| Source | Says |
|---|---|
| `data_types.json` — transcribed directly from the manual | *"**unsigned by default**; option `--signed-bitfields` makes plain int bit-fields signed"* |
| `MISSING_INFORMATION.md` §3 — written by the KB's own authors | *"Signedness of plain int bit-fields is documented (**unsigned default**)"* |
| `compiler_flags.json` — the flag exists precisely because the default is the other way | `--signed-bitfields` : *"Treat 'int' bit-fields as signed"* |

Three sources, one conclusion. `layout_rules.json` — **authored by me during the v1.1 amendment** — contradicts all three.

### Evidence
```
data_types.json      : "unsigned by default; option --signed-bitfields makes plain int bit-fields signed."
layout_rules.json    : "signed"                                              <-- WRONG
MISSING_INFORMATION  : "Signedness of plain int bit-fields is documented (unsigned default)"
```

### Decision
```json
"bitFieldPlainIntSignedness": {
  "value": "unsigned",
  "confidence": "documented",
  "source": "smartcode_ctc_user_guide_v10.2r1, data_types.json",
  "optionDependent": "--signed-bitfields makes plain int bit-fields signed",
  "note": "Corrected in KB v1.2. The v1.1 value ('signed') was a transcription defect."
}
```

### 🔍 Why this is a **specification defect**, not an implementation bug

This distinction is the whole point of the review, so let me be precise.

**Nothing in the code was wrong.** No layout engine existed yet — but even if one had, it would have been *correct*: it would have faithfully read `layout_rules.json` and faithfully produced signed bit-fields. The code would have done **exactly what it was told**. Every unit test would pass. Every architecture test would pass. The determinism gate would pass — it would produce the same wrong answer, reproducibly, forever.

> **A specification defect propagates through *correct* code and produces *confidently wrong* results.**
>
> An implementation bug is code that fails to do what the spec says. **This is the opposite: code that would have succeeded perfectly at doing the wrong thing.**

The three diagnostic questions, applied:

| Question | Answer |
|---|---|
| Would a code review have caught it? | **No.** The code is right. |
| Would a test have caught it? | **No.** The tests assert the code matches the spec — and it does. |
| What is the blast radius of the fix? | **One JSON value. Zero lines of code.** |

That last answer is the tell. **A defect fixable by editing one data value, with no rebuild of logic, is by definition a defect in the data — i.e. in the specification.**

### 🎯 And it is evidence the architecture is *correct*

This deserves to be said plainly, because it is easy to read a KB defect as an architectural failure. It is the reverse.

**ADR-001** says compiler knowledge is **data**, never hard-coded logic. Because of that decision:
- the defect lives in **one place**;
- the fix is **one line of JSON**;
- **no code changes**, no rebuild of logic, no risk of a missed duplicate.

Had this been `if (compiler == TASKING) bitfield_signed = true;` — the design ADR-001 explicitly forbids — the same defect would have been **scattered across the layout engine, the semantic resolver, and the driver generator**, and fixing it would have meant finding all three.

**The architecture contained the blast radius exactly as designed.**

### Impact
- **None on code** — no consumer of this value exists yet. Caught at the design gate, *before* M3B was written. This is precisely why M3 was made correctness-first.
- **Had it survived**: every signed/unsigned bit-field comparison in every generated test would be inverted — and would compile, run, and report **green**.

### Migration
Edit one value. No migration. No version break.

### Category
**Knowledge Base.**

---

## KB-02 — Every ABI and layout rule gains `confidence`

### Previous
Every value in `layout_rules.json` and `data_types.json` is a **bare value**:
```json
"bitFieldStraddling": "Forbidden"
```
A documented fact and an outright guess are **structurally identical**. An engineer reading the file cannot tell them apart — and will reasonably assume both are true.

### Reason
**ADR-013** makes the KB *evidence*, not truth. Evidence has strength. The schema must express it, or the distinction exists only in the ADR and never in the data anybody actually reads.

### Decision — the three-level scale
```json
"<rule>": {
  "value":      <the rule>,
  "confidence": "documented" | "assumed" | "verified",
  "source":     "<manual section, or the compiler probe that proved it>",
  "verifiedBy": "<toolchain + version>"      // required iff confidence == "verified"
}
```

| Level | Meaning | Trust |
|---|---|---|
| **`documented`** | The manual says so. | Probably right. **Not proven.** Manuals lag implementations. |
| **`assumed`** | **We guessed.** Reasonable inference, nobody checked. | **Treat as suspect.** |
| **`verified`** | The **compiler was asked** and answered (DWARF / probe). | **Ground truth.** ADR-013's gold standard. |

**Rules:**
1. `confidence` is **required**. No default in the data.
2. A missing `confidence` is read as **`assumed`** — the safe failure. A wrongly-labelled `assumed` is harmless; a wrongly-labelled `verified` **is a lie the whole system will believe.**
3. `verified` **requires** `verifiedBy` (which compiler, which version). "Verified" without saying *by what* is not verification.
4. **No renderer — API, report, log, or JSON — may display `assumed` identically to `verified`.**

### Impact
- KB schema 1.1 → 1.2 (additive).
- `ICompilerProfileManager` exposes confidence (Architecture amendment **A-02**).
- Layout strategies **may** consume `assumed` rules — we have to ship — **but must report** that they did.

### Migration
Additive. A v1.1 profile (bare values) loads, with every rule defaulting to **`assumed`** — which is honest: nothing in v1.1 was ever compiler-verified.

### Category
**Knowledge Base.**

---

## KB-03 — Five rules reclassified from *implied fact* to `assumed`

### Previous
`layout_rules.json` (v1.1) asserted these as plain values, indistinguishable from documented facts:

```json
"bitFieldOrder":              "LsbFirst",
"bitFieldStraddling":         "Forbidden",
"bitFieldZeroWidthBehavior":  "AlignToNextUnit",
"strategyParameters.halfwordPacking": { ... },
"strategyParameters.wordPacking":     { ... }
```

### Reason
**The manual does not say any of this.** The KB's own gap register says so explicitly:

> **`MISSING_INFORMATION.md` §3:** *"exact allocation direction (LSB-first for little-endian **assumed**), **straddling** across storage units, and **zero-width behaviour** are **not spelled out**. → Verify with `offsetof`/`__bitsizeof` probes."*
>
> **`MISSING_INFORMATION.md` §5:** *"Auto-halfword-packing depends on member set and `--tradeoff`; exact padding for mixed types, nested structs, and arrays of packed structs is **under-specified**. → Generate `.src`/HLL dump and compare `sizeof`/offsets."*

**The KB's authors already knew these were unknown.** They wrote it down. The v1.1 `layout_rules.json` then presented the guesses as facts — losing that warning entirely.

**That is the failure this amendment repairs: not a wrong guess, but a guess that stopped looking like one.**

### Evidence

| Rule | v1.1 status | Truth | New |
|---|---|---|---|
| `bitFieldOrder: LsbFirst` | bare value | MISSING_INFO §3: *"assumed"* | **`assumed`** |
| `bitFieldStraddling: Forbidden` | bare value | MISSING_INFO §3: *"not spelled out"* | **`assumed`** |
| `bitFieldZeroWidthBehavior: AlignToNextUnit` | bare value | MISSING_INFO §3: *"not spelled out"* | **`assumed`** |
| `halfwordPacking` edge cases | bare value | MISSING_INFO §5: *"under-specified"* | **`documented`** (rule) + **`assumed`** (edge cases) |
| `wordPacking` + `--tradeoff` | bare value | MISSING_INFO §5: *"under-specified"* | **`documented`** (rule) + **`assumed`** (edge cases) |

### Decision
Tag all five. **They remain in the KB and remain usable** — we cannot ship without a bit-field order — but they are now **visibly guesses**, and **M2C must promote them to `verified` or leave them loudly `assumed`.**

Nothing is deleted. The values stay; only their honesty changes.

### Impact
- `TriCoreRecordLayout` will be built on rules that are **partly `assumed`**. That is acceptable **only because it is now visible.** The M3C report must say so, and must not imply a confidence we have not earned.
- **Direct consequence: this is why M2C (Evidence Framework) must exist** — see `Roadmap_Amendments_v1.2.md`.

### Migration
Data-only. No code.

### Category
**Knowledge Base.**

---

## KB-04 — ABI facts that depend on **compiler options** made explicit

### Previous
`data_types.json` records option-dependence **in prose, inside a free-text string**:
```json
"charSignedness": "signed by default; 'char' == 'signed char'. Option --uchar (-u) makes 'char' == 'unsigned char'."
```
A human reads that and understands. **A layout engine reads it and sees an opaque string.** The dependency is real, load-bearing, and machine-invisible.

### Reason
These options **change the ABI**, not merely the generated code (see Architecture amendment **A-03 / ADR-015**):

| Option | ABI effect |
|---|---|
| `--uchar` | `char` becomes unsigned |
| `--signed-bitfields` | plain `int` bit-fields become signed |
| `--integer-enumeration` | **every `enum` becomes 32-bit** (default: *smallest suitable* — **8/16/32/64 bits!**) |
| `--tradeoff={0..4}` | **changes struct word-packing** (LD.D/ST.D only at 0–2) |

An `enum` that is **1 byte or 8 bytes depending on a flag** is not a code-gen preference. It is the ABI.

### Decision
Make the dependency **structured and machine-readable**:
```json
"charSignedness": {
  "value": "signed",
  "confidence": "documented",
  "optionDependent": {
    "option": "--uchar",
    "capability": "charUnsigned",     // the NEUTRAL BuildCapabilities key
    "whenSet": "unsigned"
  }
}
```

Note `capability` — the **neutral** key. The engine never sees `--uchar`; it sees `BuildCapabilities.charUnsigned`. **Compiler independence is preserved** (ADR-001), and `resolve_abi(capabilities)` (ADR-015) has something to resolve *against*.

### Impact
- Feeds directly into `CompilerProfile.resolve_abi(BuildCapabilities)` (ADR-015).
- **The build cache key must include the resolved ABI.** Two builds differing only in `--tradeoff` have **different struct layouts**; if they collided on one cache entry, one would be silently wrong. That is a false cache hit — the worst failure class in the product.

### Migration
Additive. Absent `optionDependent` ⇒ the value is option-independent (the v1.1 assumption, made explicit).

### Category
**Knowledge Base.**

---

## KB-05 — ℹ️ Non-natural alignment: **confirmed correct**, elevated to a warning

### Finding
**No defect. `data_types.json` is right.** But the fact it records is so counter-intuitive that it deserves a prominent warning in the KB and in `LayoutEngine.md`.

**TASKING alignment is NOT natural alignment:**

| Type | size | **align** | What a developer expects |
|---|---|---|---|
| `int` | 4 | **2** | 4 ❌ |
| `long` | 4 | **2** | 4 ❌ |
| `float` | 4 | **2** | 4 ❌ |
| `double` | 8 | **4** | 8 ❌ |
| `long long` | 8 | **4** | 8 ❌ |
| `short` | 2 | 2 | 2 ✅ |
| `char` | 1 | 1 | 1 ✅ |

### Reason it matters
**Every developer's intuition — and every habit x86-64 has trained into them — says `align == size`.** It is wrong on **five of the seven** common scalar types here.

A layout engine that defaults to natural alignment produces the wrong offset for **nearly every TASKING struct containing an `int`** — and, per the M3 design review, that error is **silent**: it compiles, it runs, the suite goes green, and it is comparing the wrong bytes.

**This is the single most likely source of a silent layout bug in the entire project.**

### Decision
- Add an explicit `"_warning"` block to `data_types.json`.
- `LayoutEngine.md` must state it in the first screen.
- **The conformance suite must include a struct whose layout differs *only* because of non-natural alignment** — so that a natural-alignment regression **cannot** pass the suite.

### Impact
Documentation and test coverage. **No data change** — the data was already correct.

### Category
**Documentation.**

---

## What was deliberately **not** changed

| Considered | Rejected because |
|---|---|
| Rewrite `layout_rules.json` from scratch | Rule 1: **never rewrite history.** It is amended, and the correction is recorded — not erased. |
| Delete the `assumed` rules until verified | We cannot ship a layout engine with **no** bit-field order. Ship them, **label them**, verify them in M2C. Honesty beats absence. |
| Reclassify the whole KB as untrusted | Most of it *is* documented, and documented is a legitimate confidence level. **Not everything needs a compiler probe** — `sizeof(char)` does not. |

---

## Traceability

| Amendment | Evidence | Found by |
|---|---|---|
| KB-01 | `data_types.json` + `MISSING_INFORMATION.md` §3 + `compiler_flags.json` all contradict `layout_rules.json` | M3 design gate (pre-implementation KB inspection) |
| KB-02 | `layout_rules.json` renders guesses and facts identically | M3 design gate |
| KB-03 | `MISSING_INFORMATION.md` §3, §5 explicitly name these as unspecified | M3 design gate |
| KB-04 | `data_types.json` prose + `layout_rules.json` `conditionalOnTradeoff` | M3 design gate |
| KB-05 | `data_types.json` scalar table | M3 design gate |

**Every amendment traces to a document already in the frozen KB.** Not one is opinion. The KB contained the evidence to correct itself — it simply had no mechanism to surface it. **That mechanism is `confidence` (KB-02), and it is the durable fix.**
