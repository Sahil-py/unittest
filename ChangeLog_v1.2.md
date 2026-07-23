# ChangeLog — v1.2

**Type:** Architecture Amendment Review.
**Trigger:** Implementation of M0, M1, M2A, M2B + the M3 design gate.
**Principle:** *Architecture evolves from evidence, not opinion.*

> **Nothing was rewritten. Nothing was deleted. No historical decision was lost.**
> Every amendment below is **additive**, **traceable to implementation evidence**, and **classified into exactly one category**.

---

## 1. Master amendment table

| ID | Amendment | **Category** | Doc affected | Architectural? | Migration |
|---|---|---|---|---|---|
| **A-01** | Compiler = source of truth for the KB; docs = supporting evidence → **ADR-013** | **Architecture** | `Architecture/README.md`, `CompilerProfileUsage.md`, ADR log | ✅ **Yes** | None (docs) |
| **A-02** | Profile Provider must surface **confidence**; `assumed` ≠ `verified` | **Architecture** | `ICompilerProfileManager.md`, IDM `CompilerProfile.md` | ✅ **Yes** | Additive |
| **A-03** | 🔥 **ABI = f(Profile, BuildOptions)**, not a constant → **ADR-015** | **Architecture** | `ICompilerProfileManager.md`, IDM `CompilerProfile.md`, `ITestEnvironmentBuilder.md` | ✅ **Yes** | Additive |
| **A-04** | `Core` is frozen infrastructure (G1–G7) → **ADR-014** | **Documentation** | ADR log, `DeveloperGuide.md` | ❌ **No** | None |
| **A-05** | Frontend/parser compiler-independence | **Confirmation** | — | ❌ No change | None |
| **A-06** | `EntityId` two-level identity | **Implementation** | (recorded here) | ❌ **No** | None |
| **A-07** | DWARF validation framework | **Tooling** | (M2C) | ❌ **No** | New tool |
| **KB-01** | 🔴 Bit-field signedness `signed` → **`unsigned`** | **Knowledge Base** | `layout_rules.json` | ❌ No | 1 JSON value |
| **KB-02** | Every rule gains `confidence` | **Knowledge Base** | `layout_rules.json`, `data_types.json` | ❌ No | Additive schema |
| **KB-03** | 5 rules reclassified → **`assumed`** | **Knowledge Base** | `layout_rules.json` | ❌ No | Data only |
| **KB-04** | Option-dependent ABI facts made machine-readable | **Knowledge Base** | `data_types.json` | ❌ No | Additive |
| **KB-05** | Non-natural alignment warning (data already correct) | **Documentation** | `data_types.json`, `LayoutEngine.md` | ❌ No | None |
| **R-01** | 🆕 **M2C — Compiler Evidence Framework** | **Tooling** | `ROADMAP.md` | ❌ No | +1 milestone |
| **R-02** | M3 exit criteria corrected (`ctc` unavailable) | **Testing** | `ROADMAP.md` | ❌ No | Wording |
| **R-03** | M3C rescoped: mechanism → M2C | **Testing** | `ROADMAP.md` | ❌ No | Re-sequence |

**15 amendments. 3 architectural. 12 not.**

---

## 2. Category totals — and what they tell us

| Category | Count | |
|---|---|---|
| **Architecture** | **3** | A-01, A-02, A-03 |
| **Knowledge Base** | **4** | KB-01…KB-04 |
| **Testing** | **2** | R-02, R-03 |
| **Tooling** | **2** | A-07, R-01 |
| **Documentation** | **2** | A-04, KB-05 |
| **Implementation** | **1** | A-06 |
| **Confirmation (no change)** | **1** | A-05 |

> **The signal: 4 of 5 implementation milestones produced only *3* architectural changes.**
>
> That is the architecture doing its job. The overwhelming majority of what implementation discovered was **data** (KB), **process** (governance), or **tools** — exactly where a good architecture pushes volatility. Had the count been reversed, the design would have been wrong.

---

## 3. The three genuine architecture changes

Everything else was tempting to promote. These three earned it, because **a responsibility changed**.

### A-01 — ADR-013: the compiler is the source of truth *for the KB*

**Previous:** *"The Compiler Knowledge Base is the source of truth."*
**Reason:** That sentence answers *"where does the **engine** get compiler behaviour?"* — correctly. It silently also answered *"where does the **KB** get it?"* — and there it is wrong. The KB was transcribed from a **manual**, and manuals are incomplete, lag the implementation, and are sometimes simply wrong.
**Evidence:** A real defect in the frozen KB (KB-01), plus `MISSING_INFORMATION.md` §3/§5 stating the manual *does not specify* bit-field and packing behaviour.
**Decision:** **For the engine, the KB remains the source of truth (ADR-001 stands, unamended). For the KB, the compiler is the source of truth.** When they disagree, **the compiler wins.**
**Impact:** The KB's status changes from *truth* → *evidence of varying confidence*. Mandates A-02 and M2C.
**Migration:** None. Documentation qualification only.

> **ADR-001 is refined, not contradicted.** It answered *"data vs hard-coded logic"*. ADR-013 answers *"where does the data come from"*. **Two different questions. Both answers stand. Original intent fully preserved.**

### A-02 — Confidence must be visible

**Previous:** Every ABI/layout value was a bare fact. A guess and a documented rule were **structurally identical**.
**Reason:** ADR-013 makes the KB *evidence*. Evidence has strength; the data must express it, or the distinction lives only in an ADR nobody reads while writing code.
**Evidence:** `layout_rules.json` asserted `bitFieldStraddling: "Forbidden"` as plain fact — while `MISSING_INFORMATION.md` §3 says the manual *does not specify it*.
**Decision:** `confidence ∈ {documented, assumed, verified}` on every rule. Required. **No renderer may display `assumed` identically to `verified`.**
**Impact:** New obligation on the Profile Provider and every layout-rule consumer. **This is what makes ADR-013 operative rather than decorative.**
**Migration:** Additive. Missing `confidence` ⇒ **`assumed`** (the safe failure).

### A-03 — 🔥 ADR-015: the ABI is a **function**, not a constant

*Not on the review list. The most consequential finding.*

**Previous:** `CompilerProfile.abi` — a fixed `AbiModel`, pinned by `profileRef`.
**Reason:** **It is not fixed.** `--uchar` changes `char` signedness. `--signed-bitfields` changes bit-field signedness. `--integer-enumeration` makes **every enum 32-bit** (default: *smallest suitable* — **8/16/32/64 bits**). `--tradeoff` **changes struct word-packing**. These are **ABI changes**, not code-gen preferences.
**Evidence:** `data_types.json` (`charSignedness`, `bitfieldPlainIntSignedness`, `enum` sizing) and `layout_rules.json` (`wordPacking.conditionalOnTradeoff: [0,1,2]`) — all in the **frozen KB**.
**Decision:** `AbiModel = CompilerProfile.resolve_abi(BuildCapabilities)`. The Provider's job grows from **serving** an ABI to **deriving** one.
**Impact:**
- `ICompilerProfileManager` gains `ResolveAbi(profileRef, capabilities)`.
- `BuildConfiguration.capabilities` becomes an **input to correctness**, not just to flag translation.
- **The build cache key must include the resolved ABI.** Two builds differing only in `--tradeoff` have **different struct layouts** — colliding on one cache entry would make one of them **silently wrong**. That is a false cache hit, the worst failure class in the product.

**Migration:** Additive. `CompilerProfile.abi` remains, redefined as *"the ABI under the profile's **default** options"* — exactly what every v1.1 consumer already assumed. **Nothing breaks.**

---

## 4. The three we deliberately did **not** promote

Refusing to inflate is half the discipline. The review's own rule was applied to itself:

> *"If responsibilities changed, then it IS an architecture change."*

| Item | Tempting label | **Actual** | Why |
|---|---|---|---|
| **`Core` freeze** (A-04) | Architecture | **Documentation** | Core's **responsibilities are unchanged.** What changed is *how we may modify it* — governance, not architecture. Calling it architecture would dilute the category until it means "anything important". |
| **`EntityId` two-level** (A-06) | Architecture | **Implementation** | The **IDM contract is unchanged** — `EntityId` is still the canonical string at the boundary. `(kind, hash64)` is an **in-memory encoding**. An encoding is not a responsibility. |
| **DWARF framework** (A-07) | Architecture | **Tooling** | It runs **in CI, not the product**, and changes no module. Same class as the include-graph lint and the C99 ABI gate — which *enforce* architecture but **are not** architecture. |

**And the most important refusal:**

| **The KB bit-field defect** (KB-01) | Architecture failure | **Knowledge Base** |
|---|---|---|

> The architecture **worked exactly as designed.** The blast radius of a genuine specification defect was **one JSON value and zero lines of code.**
>
> Had it been `if (compiler == TASKING) bitfield_signed = true;` — the design ADR-001 explicitly forbids — the same defect would have been scattered across the layout engine, the semantic resolver, and the driver generator, and fixing it would have meant finding all three.
>
> **A defect that is fixable by editing one data value is the strongest possible evidence that ADR-001 was right.**

---

## 5. Why KB-01 is a **specification defect**, not an implementation bug

The distinction the review specifically asked for.

| Question | Answer |
|---|---|
| Was any **code** wrong? | **No.** A layout engine reading `layout_rules.json` would have been *correct* — it would faithfully produce signed bit-fields, exactly as instructed. |
| Would **code review** have caught it? | **No.** The code is right. |
| Would **tests** have caught it? | **No.** Tests assert code matches spec — and it would. |
| Would the **determinism gate** have caught it? | **No.** It would produce the same wrong answer, reproducibly, forever. |
| **Blast radius of the fix?** | **One JSON value. Zero lines of code.** |

> **A specification defect propagates through *correct* code and produces *confidently wrong* results.**
> An implementation bug is code that fails to do what the spec says. **This is the opposite: code that would have succeeded perfectly at doing the wrong thing.**

That last row — *one data value, no code* — is the diagnostic. **A defect fixable by editing data is, by definition, a defect in the data.**

---

## 6. New ADRs

| ADR | Title | Category | Supersedes |
|---|---|---|---|
| **ADR-013** | The compiler is the source of truth for the KB; documentation is supporting evidence | Architecture | **Nothing.** Refines ADR-001 by answering a *different* question. |
| **ADR-014** | `Core` is frozen infrastructure (governance G1–G7) | Documentation | Nothing |
| **ADR-015** | The ABI is a function of (Profile, Build Options), not a constant | Architecture | **Nothing.** Extends IDM `CompilerProfile.abi`, additively. |

**No existing ADR is superseded, weakened, or deleted. ADR-001 through ADR-012 stand exactly as written.**

---

## 7. Documents to amend (none overwritten by this review)

The review **produces** amendments; it does not **apply** them. Applying them is a separate, reviewable act.

| Document | Amendment | Type |
|---|---|---|
| `Architecture/README.md` | **Qualify** *"KB is the source of truth"* → *"…for the engine. For the KB, the compiler is."* (ADR-013) | Wording |
| `Architecture/CompilerProfileUsage.md` | Same qualification + `confidence` surface + `ResolveAbi` | Additive |
| `ArchitectureDecisionLog.md` | Append **ADR-013, ADR-014, ADR-015** | Append-only |
| `EngineeringContracts/ICompilerProfileManager.md` | `ResolveAbi(profileRef, capabilities)`; confidence surface | Additive |
| `InternalDataModel/CompilerProfile.md` | `abi` = *default-option ABI*; `layoutRules[].confidence` | Additive (IDM **1.2**) |
| `EngineeringContracts/ITestEnvironmentBuilder.md` | Cache key **must include the resolved ABI** | Additive |
| `EngineeringContracts/DeveloperGuide.md` | Core freeze governance (G1–G7) | Additive |
| `native/docs/ROADMAP.md` | Insert **M2C**; correct M3 exit criteria | Additive |
| `CompilerProfiles/Tasking/layout_rules.json` | **KB-01 fix** + `confidence` on every rule | **KB v1.2** |
| `CompilerProfiles/Tasking/data_types.json` | `confidence` + `optionDependent` + alignment warning | **KB v1.2** |

---

## 8. Success criteria — self-check

| Criterion | Status |
|---|---|
| Every amendment traceable to **implementation evidence** | ✅ All 15 cite a file, a gate, or a filesystem fact. **Zero are opinion.** |
| Every architectural change **justified** | ✅ 3 of 15. Each changed a **responsibility**. 12 were *considered* and correctly declined. |
| KB corrections distinguish `documented` / `assumed` / `verified` | ✅ KB-02 makes it structural, not merely stated. |
| **No historical decision lost** | ✅ Nothing rewritten, nothing deleted. ADR-001…012 intact. ADR-013 **refines** ADR-001 by answering a different question. |
| Architecture docs remain **stable** | ✅ 3 additive amendments across 5 completed milestones. |

---

## 9. The open question that gates M3

> **Can you get access to `ctc.exe`?** (Trial, a colleague's machine, a floating licence — anything.)

The DWARF harness is **compiler-agnostic**. This is a **configuration change, not a rewrite**.

Until it runs, **`TriCoreRecordLayout` remains `documented`, never `verified`** — and the M3 report will say so, plainly, rather than let a green suite imply a confidence we have not earned.

**That is ADR-013 applied to ourselves.**
