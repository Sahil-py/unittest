# M3 — Design Review (pre-implementation)

**Status:** Design gate. **No code until this is accepted.**
**Mandate:** correctness-first. A single wrong struct offset silently invalidates every generated test.

---

## 0. Three findings from the frozen KB — each changes M3

I inspected the frozen TASKING KB before designing anything. Three things must be settled *before* implementation, not discovered during it.

### 🔴 FINDING 1 — A defect in the frozen KB. I put it there.

| Source | Says |
|---|---|
| `data_types.json` (transcribed from the manual) | plain `int` bit-fields are **unsigned** by default; `--signed-bitfields` makes them signed |
| `layout_rules.json` (**I authored this in v1.1**) | `"bitFieldPlainIntSignedness": "signed"` ❌ |
| `MISSING_INFORMATION.md` §3 | *"Signedness of plain int bit-fields is documented (**unsigned default**)"* |

**`layout_rules.json` is wrong.** Two independent sources say unsigned; I wrote signed.

This is not a typo — it is exactly the failure mode M3 exists to catch. A wrong bit-field signedness means every signed/unsigned bit-field comparison in every generated test is inverted, and **it compiles, runs, and produces a confident green result that means nothing.**

**Action:** fix `layout_rules.json` as the first act of M3A. The KB is data, not frozen `Core`.

### 🔴 FINDING 2 — Several `layout_rules.json` values are **assumptions presented as facts**

`MISSING_INFORMATION.md` §3 and §5 explicitly say these are **not documented**:

| Value I asserted | Reality |
|---|---|
| `bitFieldOrder: "LsbFirst"` | **assumed** (reasonable for little-endian — but unverified) |
| `bitFieldStraddling: "Forbidden"` | **assumed** — the manual does not say |
| `bitFieldZeroWidthBehavior: "AlignToNextUnit"` | **assumed** |
| `halfwordPacking` / `wordPacking` edge cases | manual calls these **"under-specified"**; depends on `--tradeoff` |

**Action:** every one of these gets an explicit `"confidence": "documented" | "assumed" | "verified"` tag in the KB, and M3C **must** move them to `verified` or leave them loudly `assumed`. Guessing an ABI fact is the one thing the architecture forbids (D-07: *never guess an offset*).

### 🔴 FINDING 3 — **The TASKING compiler is not on this machine.** The exit criterion cannot be met as written.

```
TASKING ctc / cctc         NOT INSTALLED
AURIX Studio 1.10.36       installed — but it ships tricore-elf-gcc 11.3.1, not TASKING
```

> **"The layout engine must produce byte-identical results to TASKING" cannot be verified here.** I will not pretend otherwise, and I will not hand you a green suite that proves nothing.

**But we are not blocked**, and the way through is better than it first looks — see §5.

---

## 1. Why parser independence matters

**Short answer: because layout is the one thing we cannot afford to test slowly, and cannot afford to couple to a component we intend to replace.**

**a) It is what ADR-010 actually requires.** Layout is a compiler-specific *algorithm*, living in a strategy. If a strategy needed AST nodes, every strategy would become a parser plugin — and swapping the parser in year 6 (libclang for C++) would break all of them. The `Model` seam exists precisely so `Frontend` is replaceable; a layout engine coupled to the parser would weld them back together.

**b) Testability, and this is the decisive one.** A conformance suite needs *thousands* of cases: every scalar, every nesting depth, every bit-field packing, every attribute combination. If each case requires parsing a C file, the suite runs in minutes and nobody runs it. Operating on abstract descriptions, **the same suite runs in milliseconds** — so it runs on every commit, and a regression is caught in the PR that caused it.

**c) It has *two* consumers, and only one of them has an AST.** The Semantic Resolver has an AST. The **Driver Generator does not** — it works from the lowered `Model` and still needs exact offsets to marshal a struct. A layout engine reachable only through the parser is unusable by half its callers.

**d) It lets us validate against the real compiler without a parser at all.** §5 depends on this entirely.

## 2. Why layout must consume *abstract* type descriptions

The input is a **self-contained, serializable description** — not an AST reference:

```
TypeDesc := Primitive(kind, size, align, signed)
          | Pointer(pointee)
          | Array(element, count)
          | Record(kind: struct|union, members[], attrs)
          | Enum(underlying)

Member   := name, TypeDesc, bit_width?, attrs (packed, aligned(n), unaligned, sfrbit16/32/64)
```

Four reasons:

1. **It is literally ADR-010's signature.** `ComputeLayout(recordShape, abi, layoutRules)` — `recordShape` *is* this. Anything else deviates from the frozen architecture.
2. **Hand-writable.** A conformance case is ~5 lines of test code, not a C file plus a parse. That is what makes a suite of thousands feasible.
3. **Serializable.** A layout bug can be captured as *data*, replayed, and pinned as a regression test forever. An AST-shaped input cannot be pasted into a bug report.
4. **It is the honest boundary.** Layout genuinely does not need to know about statements, expressions, macros, or comments. Taking an AST would let it *reach* for things it should not have, and in ten years it would.

The attributes (`packed`, `__unaligned`, `__sfrbit32`) arrive as **neutral, profile-resolved facts** — never as compiler keywords. The parser asks the profile *"what is `__packed__`?"*, gets back `LayoutAttr::Packed`, and hands *that* to the layout engine. The engine never sees a TASKING spelling. That is ADR-001, all the way down.

## 3. How future compilers plug in

Two registries. **Zero switch statements on compiler names, ever.**

```
ProfileRegistry     id -> CompilerProfile      (DATA: abi + layout_rules + registries)
StrategyRegistry    id -> ILayoutStrategy      (BEHAVIOUR: the algorithm)

profile.layout_rules.strategy = "TriCoreRecordLayout"    <-- a STRING, from JSON
                                      |
                                      v
                          StrategyRegistry.resolve(id)   <-- lookup, not a branch
```

The profile **names** its strategy in data. The registry **resolves** it. Adding a compiler adds a KB folder and (rarely) a strategy class — and touches **no existing code**.

| Compiler | What it needs | Strategy |
|---|---|---|
| **Standard C / GCC / Clang / IAR / GHS** | KB data only | `StandardCLayout`, **parameterised** by `layout_rules` |
| **MSVC** | KB data only | `StandardCLayout` — its bit-field difference (no straddling across allocation-unit type change) is *already* a `layout_rules` parameter |
| **TASKING TriCore** | KB data + a strategy class | `TriCoreRecordLayout` — halfword/word packing is a genuine algorithmic difference, not a parameter |

The design goal: **make the data-driven surface so wide that "needs a strategy class" is rare.** `StandardCLayout` is a *configurable* algorithm (allocation unit, straddling, zero-width, order, tail padding, packing semantics, min-alignment). Most compilers differ only in those knobs. TASKING genuinely does not — its halfword auto-packing has no equivalent knob — and that is exactly the case ADR-010 was written for.

> **⚠️ A constraint I must flag now: layout depends on compiler *options*, not just the compiler.**
> `--uchar` (char signedness) · `--signed-bitfields` · `--integer-enumeration` (enum sizing) · `--tradeoff` (**changes word packing!**) · `#pragma pack`.
> So the ABI is a function of **(compiler, options)** — not a constant. `CompilerProfile` must expose `resolve_abi(BuildCapabilities)`, or every layout is right for the default flags and wrong for the customer's.

## 4. How a wrong layout propagates — and where it actually bites

This question is the reason M3 is correctness-first, so let me answer it precisely rather than dramatically.

**The crucial subtlety, first.** Generated C source is compiled *by the real compiler*, which uses *its own* layout. So `s.field = 5;` in a generated driver is **safe even if our model is wrong** — the compiler resolves the offset, not us.

**The danger is wherever *we* reinterpret bytes, or reason about size.** There, our model *is* the authority, and a mistake is silent:

| Stage | Effect of a wrong layout | Silent? |
|---|---|---|
| **Parser** | Mostly immune — but `sizeof`/`offsetof`/`alignof` are **constant expressions**. Wrong values → wrong `_Static_assert`, wrong array bounds `int a[sizeof(T)]`, wrong `#if`-guarded code selection. The parsed model diverges from reality *at the source level*. | ✅ |
| **Semantic model** | Wrong `sizeof` on every type → wrong enum underlying type → wrong promotions. Poisons everything downstream, from one bad number. | ✅ |
| **Interface analysis** | TASKING passes structs **≤ 8 bytes in a data register (pair)**, larger ones **on the stack**. A wrong size flips that classification → the driver **invokes the UUT with the wrong calling convention**. | ✅ |
| **Stub generation** | A stub's struct must be ABI-identical to the UUT's. If we emit a stub whose layout assumptions differ (e.g. we chose the wrong `#pragma pack`), caller and callee disagree at the boundary. | ✅ |
| **🔥 Driver generation** | **The worst.** Marshalling test data to/from the neutral result buffer, `memcmp`-ing struct outputs, sizing byte buffers, skipping padding bytes in comparisons, and **reading a global's field at an offset over a debug probe on hardware**. Every one uses *our* offsets. Wrong offset ⇒ **we compare the wrong bytes**. | ✅ **and it fails GREEN** |
| **Coverage** | Largely immune — coverage maps to `SourceSpan`s, not layout. *(The honest answer; I will not inflate it.)* | — |
| **Reports** | Renders field-level expected/actual diffs by offset. A wrong offset labels the **right bytes with the wrong field name** — actively misleading the engineer trying to debug it. | ✅ |

**The compounding failure**, stated plainly:

> Everything compiles. Everything runs. The suite goes **green**. And it is measuring the wrong bytes.
>
> A test that fails loudly is a good day. **A test that passes for the wrong reason is a defect shipped to a customer's ECU**, with a certification report attesting to it.

**And it follows that we should minimise the surface where our layout is authoritative:**
- **Prefer symbolic generation.** Emit `s.field = 5;` (compiler resolves the offset) over `memcpy(&s, blob, n)` (we resolve it). Free correctness.
- **Use our layout only where we genuinely must**: result-buffer marshalling, byte-wise comparison, padding-skip, probe reads, calling-convention classification.
- **Never `memcmp` a struct** without skipping padding — padding is uninitialised, and comparing it produces false failures that look like real bugs.

That is a design principle that fell out of asking Q4 honestly, and it materially shrinks the blast radius of any residual layout error.

---

## 5. Validation strategy — how we get ground truth without `ctc`

Finding 3 says we cannot compare against TASKING here. So here is what we *can* do, and it is stronger than a golden-file suite.

### The technique: **compile-and-inspect via DWARF**

We do **not** need to *run* anything on a TriCore. We only need the compiler to *tell us what it decided*.

```
1. Our engine predicts:  sizeof(S)=12, offsetof(S,b)=4, bit_offset(S,f)=3
2. Emit a C probe file containing S.
3. Compile with the REAL cross-compiler:   tricore-elf-gcc -g -c probe.c
4. Read the DWARF debug info:              DW_AT_byte_size
                                           DW_AT_data_member_location
                                           DW_AT_data_bit_offset   <-- bit-fields!
5. Diff against our prediction. Any mismatch = a FAILING TEST.
```

**Why this is the right technique:**
- **No target execution.** No board, no simulator, no launcher.
- **It covers bit-fields**, which `_Static_assert`+`offsetof` cannot (you cannot take the address of a bit-field).
- **It is compiler-agnostic.** TASKING emits ELF/DWARF too. The *same harness*, pointed at `ctc`, validates `TriCoreRecordLayout` the day we have a licence.
- **Fully automated.** Exactly as the mandate requires: *no manual inspection*.

*(A secondary, cheaper gate — `_Static_assert(sizeof(S) == N)` compiled by the cross-compiler — catches size/offset errors as **compile failures**. We will use both: static asserts as a fast gate, DWARF as the authority.)*

### What this gives us, honestly

| Profile | Validation available **today** | Confidence |
|---|---|---|
| **StandardCLayout** | ✅ Live DWARF diff vs `tricore-elf-gcc 11.3.1` — a **real TriCore compiler** | **verified** |
| **TriCoreRecordLayout** (TASKING) | ⚠️ Golden values derived from the manual/KB. Assumptions **tagged, not hidden**. | `documented` / `assumed` |

And there is a real bonus: validating against `tricore-elf-gcc` **forces us to support two coexisting profiles from day one** — which is precisely M3A's requirement (*"multiple compiler profiles coexist… without changing existing code"*). A second profile is the only honest way to prove the first one isn't hard-coded.

### 🙋 What I need from you

**Can you get access to the TASKING toolset (`ctc.exe`)?** Even a trial or a colleague's licence, on any machine.

The harness is compiler-agnostic, so this is a *configuration* change, not a rewrite. But until it runs, **`TriCoreRecordLayout` remains "documented", not "verified"** — and I will label it that way in the report rather than let a green suite imply a confidence we have not earned.

---

## 6. Proposed M3 shape

| Phase | Deliverable |
|---|---|
| **M3A** | `Profile` static lib: `CompilerProfile` · `ProfileRegistry` · `ILayoutStrategy` + `StrategyRegistry` · `Abi` (with the **non-natural TASKING alignments**) · primitive catalogue · attribute/keyword/intrinsic registries · **`resolve_abi(options)`**. **Fix the KB defect + tag every assumption.** |
| **M3B** | `StandardCLayout` (configurable) + `TriCoreRecordLayout`. Abstract `TypeDesc` in, `RecordLayout` out. No parser, no AST, no Model. |
| **M3C** | Conformance suite: hand-written cases for all 18 listed categories + **live DWARF diff against `tricore-elf-gcc`** + `_Static_assert` gate. Perf baseline: 100k layouts (throughput, allocations, peak). `LayoutEngine.md`. |

**Architecture constraints honoured:** `Core` frozen and untouched · `Profile` depends only on `Core` · **no parser, no Model, no Analysis dependency** · registry-based, zero name-switching.

### The one number that will surprise everyone

TASKING alignment is **not natural alignment**:

| type | size | **align** |
|---|---|---|
| `int` | 4 | **2** ← not 4 |
| `long` | 4 | **2** |
| `float` | 4 | **2** |
| `double` | 8 | **4** ← not 8 |
| `long long` | 8 | **4** |

Any engine that assumes `align == size` — which is what a developer's intuition says, and what x86-64 trains you to expect — is **wrong on nearly every TASKING struct**. This is the single most likely source of a silent layout bug, and it is why the ABI must be *data*, never a default.
