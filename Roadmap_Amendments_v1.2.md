# Roadmap Amendments — v1.2

**Trigger:** The M3 design gate found that **M3's exit criteria are unreachable as written**, and that M3B would otherwise be built on unverified assumptions.
**Guard against:** milestone inflation. *One* new milestone is proposed, and only because the roadmap is **otherwise blocked**.

---

## Summary

| # | Amendment | Category |
|---|---|---|
| **R-01** | 🆕 Insert **M2C — Compiler Evidence Framework** before M3 | **Tooling** |
| **R-02** | Correct M3's exit criteria: *"byte-identical to TASKING"* is **not achievable on this machine** | **Testing** |
| **R-03** | M3C scope reduced — validation moves to M2C; M3C becomes the **conformance suite** | **Testing** |

---

## R-01 — 🆕 New milestone: **M2C — Compiler Evidence Framework**

### Previous
```
✅ M2A  Core foundation
✅ M2B  Core machinery
▶  M3   Profile  (M3A framework → M3B layout engine → M3C conformance)
```
Validation lived **inside M3C** — i.e. *after* the layout engine was written.

### Reason this became necessary

**Three independent blockers, all discovered at the M3 design gate:**

**1. ADR-013 has no mechanism.**
The new ADR says *"the compiler is the source of truth."* Without a way to **ask the compiler**, that is a slogan. Every layout rule would stay `documented` or `assumed` forever, and `verified` would be a level nothing could ever reach.

**2. M3B would be built on guesses — then asked to prove them.**
Five layout rules are `assumed` (KB-03): bit-field order, straddling, zero-width behaviour, halfword/word-packing edge cases. The sequence *"write the engine against assumptions → then check the assumptions"* means **rework of the highest-consequence module in the project** the moment an assumption is wrong.

Build the engine against **verified facts** instead. Ground truth first, engine second.

**3. M3's exit criteria are literally unreachable.**
> *"The layout engine must produce byte-identical results to TASKING."*

**The TASKING compiler is not installed** (see R-02). Without an evidence framework, M3 **cannot exit** — not because the engine is wrong, but because nothing can tell us whether it is right.

### Evidence (from implementation)

| Evidence | Source |
|---|---|
| `MISSING_INFORMATION.md` §3, §5 say bit-field and packing rules are **unspecified** and *"must be discovered experimentally (compile-and-inspect)"* | The frozen KB — **the KB's own authors asked for this framework** |
| `layout_rules.json` contained a **defect** and **four undeclared assumptions** | KB-01, KB-03 |
| `ctc.exe` **NOT INSTALLED**; AURIX Studio ships `tricore-elf-gcc 11.3.1` instead | Filesystem inspection |
| A single wrong offset **fails green** | M3 Design Review §4 |

### Decision — **M2C, and it is small**

> **M2C — Compiler Evidence Framework.** A CI harness that extracts **ground truth** from a real compiler and diffs it against a predicted layout.

```
predict → emit C probe → compile with the real cross-compiler (-g -c)
        → read DWARF   (DW_AT_byte_size, DW_AT_data_member_location,
                        DW_AT_data_bit_offset)
        → diff         → mismatch = FAILING TEST
```

**Scope — deliberately narrow:**
- probe-file generator (from an abstract `TypeDesc` — the same input M3B will take)
- cross-compiler driver (compiler-agnostic; `tricore-elf-gcc` today, `ctc` when licensed)
- DWARF reader → `(size, align, offset, bit_offset)` per member
- differ → a failing test on mismatch
- **output: a `verified` fact table** that promotes KB rules from `assumed` → `verified`

**Explicitly NOT in scope:** no layout engine, no parser, no `Profile` library. **This is tooling, not product code.**

**Why DWARF, and not `_Static_assert`:**
- **It covers bit-fields.** `_Static_assert` + `offsetof` cannot — *you cannot take the address of a bit-field*, and bit-fields are exactly where our assumptions are concentrated.
- **No target execution.** No board, no simulator, no launcher.
- **Compiler-agnostic.** TASKING emits ELF/DWARF too — the *same harness*, repointed, validates `TriCoreRecordLayout` the day a licence appears.

*(A `_Static_assert` gate is kept as a cheap secondary check: size/offset errors become **compile failures**. Both are used; DWARF is the authority.)*

### 🛡️ Why this is **not** milestone inflation

The bar: *"only introduce a new milestone if implementation genuinely requires it."* Applying it honestly:

| Test | Answer |
|---|---|
| Can M3 **exit** without it? | **No.** Exit demands compiler-verified layout. Nothing else can produce it. |
| Can M3B be **written correctly** without it? | Only by building on assumptions — the exact failure mode M3 exists to prevent. |
| Is it just **M3C moved earlier**? | **No.** M3C *consumes* it. M2C produces **ground truth**; M3C compares **the engine** against that truth. Different outputs, different dependencies. |
| Could it be **folded into M3A**? | It would silently make M3A a tooling milestone and hide the dependency. |
| Does it deliver **standalone value**? | **Yes.** It promotes `assumed` → `verified` in the KB — valuable even if the layout engine slipped. |
| Would omitting it **cost more later**? | **Yes** — rework of the highest-consequence module in the project. |

**It is required, it is small, and it unblocks the rest.** That is the definition of a justified milestone.

### Impact
- The roadmap gains **one** milestone. Effort: **S** (days).
- M3B is written against **verified** facts, not guesses.
- **De-risks the highest-consequence milestone in the plan.**
- Requires no change to `Core` (frozen — ADR-014 respected). It depends on `Core` only for `TypeDesc`-shaped test input, which M3B will define anyway.

### Migration
Roadmap only. Insert between M2B and M3A. No code moves.

### Category
**Tooling.**

---

## R-02 — M3's exit criteria are **not achievable as written**

### Previous
> *"Exit Criteria: The layout engine must produce **byte-identical results to TASKING** for the supported cases."*

### Reason
**The TASKING compiler is not on this machine.**

```
ctc.exe / cctc.exe        NOT FOUND
AURIX Studio 1.10.36      installed — ships tricore-elf-gcc 11.3.1, NOT TASKING
```

The criterion is unmeetable. It cannot be *satisfied*, and — worse — **it could be silently faked**: a suite comparing the engine against golden numbers *derived from the same manual the engine was built from* proves only that we read the manual consistently. **It would go green and mean nothing.**

That is the precise failure the whole M3 mandate exists to prevent, reproduced inside its own test suite.

### Evidence
Filesystem inspection (2026-07). AURIX Studio bundles a **GCC**-based TriCore toolchain (`tricore-elf-gcc-11.3.1.exe`), not TASKING's `ctc`.

### Decision — restate the criterion honestly

> **M3 exits when the layout engine is byte-identical to the compiler *it was validated against*, and the confidence level of every rule is *recorded and reported*.**

| Profile | Validation available **today** | Confidence achievable |
|---|---|---|
| **StandardCLayout** | ✅ Live DWARF diff vs `tricore-elf-gcc 11.3.1` (**a real TriCore compiler**) | **`verified`** |
| **TriCoreRecordLayout** (TASKING) | ⚠️ Golden values from the manual. Assumptions **tagged, not hidden**. | **`documented` / `assumed`** |

**M3 may complete with `TriCoreRecordLayout` at `documented`/`assumed`** — provided the report **says so**, prominently, and does not imply a confidence we have not earned.

**M3 may NOT complete with a green suite that implies TASKING verification we do not have.**

### 🙋 The ask
**Access to `ctc.exe`** — a trial, a colleague's machine, a floating licence. The harness is compiler-agnostic; this is a **configuration change, not a rewrite**. Until it runs, `TriCoreRecordLayout` stays **`documented`**, and the report will say so.

### Impact
- A second compiler profile (**GCC TriCore**) is now required — which **forces multi-profile coexistence from day one**. That is exactly M3A's stated requirement, and a second profile is the **only honest way to prove the first one isn't hard-coded.** An unintended benefit of an inconvenient truth.
- The M3C report gains a **confidence column**. Not decorative — it is the deliverable.

### Migration
Roadmap/exit-criteria wording. No code.

### Category
**Testing.**

---

## R-03 — M3C rescoped: validation → M2C; M3C becomes the conformance suite

### Previous
M3C owned **both** the conformance cases **and** the validation mechanism.

### Reason
The mechanism (DWARF harness) is a **prerequisite** of M3B, not a successor to it. Leaving it in M3C means writing the engine, then discovering the ground truth, then rewriting the engine.

### Decision

| | Owns | Produces |
|---|---|---|
| **M2C** | The **mechanism** — probe generator, compiler driver, DWARF reader, differ | **Ground truth** + KB rules promoted `assumed` → `verified` |
| **M3C** | The **conformance suite** — all 18 required case categories | **The engine, diffed against that ground truth** |

M3C keeps all 18 categories unchanged (primitives, nested, unions, arrays, packed, halfword packing, mixed/signed/unsigned/zero-width bit-fields, anonymous members, `__packed__`, `__align()`, `__unaligned`, `__sfr`, `__sfrbit`, `__near`, `__far`), plus the perf baseline (100k layouts: throughput, allocations, peak memory) and `LayoutEngine.md`.

**Plus one mandatory new case (from KB-05):** a struct whose layout differs **only** because TASKING alignment is non-natural (`int` aligns to **2**, `double` to **4**) — so that a natural-alignment regression **cannot** pass the suite.

### Impact
- No scope lost. Scope **re-sequenced** so the engine is built on facts.
- M3C shrinks (the mechanism is already there); M3B gets safer.

### Migration
Roadmap only.

### Category
**Testing.**

---

## Amended roadmap

```
✅ M0    Skeleton & Gates
✅ M1    First green P/Invoke
✅ M2A   Core foundation      (vocabulary)
✅ M2B   Core machinery       (arena, EntityId, ADR-011 traversal)
🔒 ---- Core FROZEN (ADR-014) ----

🆕 M2C   COMPILER EVIDENCE FRAMEWORK          [Tooling]  S
         probe gen -> cross-compile -> DWARF -> diff
         => promotes KB rules  assumed -> verified
         => makes ADR-013 operative rather than decorative

▶  M3A   Profile framework    (registry, ILayoutStrategy, resolve_abi — ADR-015)
   M3B   Layout engine        (StandardCLayout + TriCoreRecordLayout)
                              ...built against VERIFIED facts, not guesses
   M3C   Conformance suite    (18 categories, diffed vs M2C ground truth)
                              + perf baseline + LayoutEngine.md

   M4    Model  ·  M5/M6 Frontend  ·  M7 Analysis  ·  M8 Generation  ·  M9 End-to-end
```

**Net roadmap change: +1 milestone (M2C, size S).** Everything else is re-sequenced, not added.

---

## Traceability

| Amendment | Evidence | Would omitting it cost? |
|---|---|---|
| **R-01** (M2C) | KB defect + 4 undeclared assumptions + `MISSING_INFORMATION` §3/§5 explicitly requesting compile-and-inspect | **Rework of M3B**, the highest-consequence module |
| **R-02** (exit criteria) | `ctc.exe` not installed; AURIX ships GCC | A **green suite that proves nothing** |
| **R-03** (rescope) | Mechanism is a prerequisite of M3B, not a successor | Engine built on guesses, then rewritten |
