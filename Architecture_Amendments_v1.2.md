# Architecture Amendments — v1.2

**Type:** Architecture Amendment Review (evidence-driven).
**Trigger:** Implementation of M0, M1, M2A, M2B, and the M3 design gate.
**Rule:** *Nothing here is rewritten. Everything is amended, dated, and traceable.* Original intent is preserved; where v1.1 was imprecise, the amendment says so and explains why the original was **not wrong, merely incomplete**.

> **The discipline applied throughout:** an amendment is **Architecture** only if a **responsibility changed**. If code merely moved, or a rule was written down, it is *not* architecture — and I have deliberately declined to promote three items that were tempting to call architectural.

---

## Summary

| # | Amendment | Category | New artifact |
|---|---|---|---|
| **A-01** | The **compiler** is the source of truth for the KB; documentation is supporting evidence | **Architecture** | **ADR-013** |
| **A-02** | The Profile Provider must **surface rule confidence** and may never present `assumed` as `verified` | **Architecture** | ADR-013 §consequences |
| **A-03** | 🔥 **The ABI is a function of (Profile, Build Options)** — not a constant | **Architecture** | **ADR-015** |
| **A-04** | `Core` becomes **frozen infrastructure** + governance rules | **Documentation** *(not Architecture — see §A-04)* | **ADR-014** |
| **A-05** | Frontend / parser compiler-independence | **CONFIRMED — no amendment** | — |
| **A-06** | `EntityId` two-level identity | **Implementation** *(not Architecture)* | — |
| **A-07** | DWARF validation framework | **Tooling** *(not Architecture)* | — |

**Three amendments. Two confirmations. Two deliberate refusals to inflate.**

---

## A-01 — The compiler is the source of truth *for the Knowledge Base*

> **New: ADR-013.**

### Previous
`Architecture/README.md` and `CompilerProfileUsage.md` both state:

> *"The **Compiler Knowledge Base** … is the **source of truth** and is consumed, never regenerated."*

### Reason this became necessary
That sentence answers the question *"where does the **engine** get compiler behaviour from?"* — and the answer, **"the KB, never hard-coded logic"**, is correct and remains correct.

But it silently answers a **second, different question** it was never meant to: *"where does the **KB** get compiler behaviour from?"* — and there it is dangerously wrong. The KB was transcribed from a **manual**. A manual is a *description* of a compiler, written by humans, sometimes incomplete, sometimes wrong, and always lagging the implementation.

**The two questions have different answers, and conflating them is what let a defect into the KB.**

### Evidence (from implementation)
1. **A real defect, found in the frozen KB.** `layout_rules.json` declared plain `int` bit-fields **signed**. `data_types.json` (transcribed from the manual) and the KB's own `MISSING_INFORMATION.md` §3 both say **unsigned**. *(Full analysis: `KnowledgeBase_Amendments_v1.2.md` KB-01.)*
2. **The manual itself admits it is incomplete.** `MISSING_INFORMATION.md` §3 and §5 state that bit-field allocation direction, straddling, zero-width behaviour, and struct halfword/word-packing edge cases are **not specified** and *"must be discovered experimentally (compile-and-inspect)"*. The KB's authors already knew documentation was insufficient — we simply had not made the architecture act on it.
3. The M3 design gate could not honestly certify layout correctness against a *document*.

### Decision — **ADR-013**

> **For the ENGINE, the Knowledge Base remains the single source of truth.** No module may hard-code compiler behaviour. **ADR-001 stands, unamended.**
>
> **For the KNOWLEDGE BASE, the COMPILER is the source of truth.** Documentation is *supporting evidence*, not proof.
>
> **When compiler behaviour and documentation disagree, the compiler wins — always, and without debate.**

### Why an **ADR**, not an RFC or a bare principle
- **Not an RFC.** An RFC proposes something not yet decided. This is decided, and it is decided by evidence.
- **Not merely a principle.** A principle is a value ("prefer composition"). This is a **decision with hard consequences**: it *mandates* confidence metadata (A-02), it *mandates* a verification mechanism (A-07 / M2C), and it *forbids* shipping an unverified rule as fact. Decisions with consequences are ADRs.
- **ADR, because it must be traceable and supersedable.** In five years someone will ask *"why do we run a compiler in CI just to check a struct offset?"* The answer must be one click away.

### Impact on architecture
- **ADR-001 is refined, not contradicted.** It answered *"data vs hard-coded logic"*. ADR-013 answers *"where does the data come from"*. **Two different questions; both answers stand.** The original intent is fully preserved.
- The KB's status changes from **"truth"** to **"a cache of compiler behaviour, of varying confidence"**. That is a *semantic* change to a core artifact — hence **Architecture**.
- The Compiler Profile Provider gains an obligation (A-02).
- A verification mechanism becomes **architecturally required** (its *implementation* is Tooling — A-07).

### Migration
- **No code change.** No module's interface changes.
- Documentation amendment: the *"KB is the source of truth"* sentence in `Architecture/README.md` and `CompilerProfileUsage.md` must be **qualified**, not deleted — see `ChangeLog_v1.2.md`.
- **Backward compatible.** Nothing built on v1.1 breaks.

### Category
**Architecture.** *(Responsibility changed: the KB now carries an epistemic status, and the Provider must honour it.)*

---

## A-02 — The Profile Provider must surface confidence, and may never equate `assumed` with `verified`

### Previous
`CompilerProfile` exposes `capabilities` — a **binary** known/unknown flag derived from `missing_information.md`. Every value inside `abi` and `layoutRules` is presented as **fact**, with no gradation.

### Reason
Binary is not enough. There are **three** epistemic states, and collapsing them is how a guess becomes indistinguishable from ground truth:

| | Meaning |
|---|---|
| `documented` | The manual says so. Probably right. Not proven. |
| `assumed` | **We guessed.** Reasonable, but nobody checked. |
| `verified` | **The compiler was asked, and it answered.** |

### Evidence
`layout_rules.json` asserted `bitFieldOrder: "LsbFirst"`, `bitFieldStraddling: "Forbidden"`, `bitFieldZeroWidthBehavior: "AlignToNextUnit"` — **as plain values, structurally identical to documented facts**. All three are *assumptions*; `MISSING_INFORMATION.md` §3 explicitly says the manual does not specify them.

An engineer reading that JSON has **no way to tell a guess from a fact.** That is a design flaw in the *shape of the data*, and it is exactly how D-07 (*"never guess an offset"*) gets violated by a well-meaning developer who trusted the file.

### Decision
1. **Every ABI and layout rule carries a `confidence` field.** Required. No default.
2. The Profile Provider **exposes confidence to consumers**.
3. A layout strategy **may consume an `assumed` rule** (we must ship) **but the fact must be reported**, not silently absorbed.
4. **No presentation — API, report, or JSON — may render an `assumed` value identically to a `verified` one.**

### Impact
- `ICompilerProfileManager` contract gains a confidence surface *(additive)*.
- `IReportGenerator` should mark results derived from `assumed` rules. *(Deferred to M3C; noted here so it is not forgotten.)*
- **This is what makes ADR-013 operative rather than decorative.** Without it, "the compiler wins" is a slogan with no mechanism.

### Migration
- KB schema change — additive, **KB v1.2** (see `KnowledgeBase_Amendments_v1.2.md`).
- A profile without `confidence` → treated as **`assumed`** (the safe default: it forces the question, and a wrong `assumed` label is harmless while a wrong `verified` label is a lie).

### Category
**Architecture.** *(A new, binding obligation on the Profile Provider and on every consumer of a layout rule.)*

---

## A-03 — 🔥 The ABI is a **function of (Profile, Build Options)**, not a constant

> **New: ADR-015.** *This amendment was not on the review list. It is the most consequential finding of the review.*

### Previous
IDM v1.1, `CompilerProfile.md`:

```
abi : AbiModel     — "Sizes/alignment/signedness/endianness/packing"     (a fixed value)
```

The architecture treats a profile's ABI as **one constant**, pinned by `profileRef`.

### Reason
**It isn't one constant.** For TASKING, ordinary compiler flags **change the ABI itself**:

| Option | Changes |
|---|---|
| `--uchar` | `char` becomes **unsigned** (default: signed) |
| `--signed-bitfields` | plain `int` bit-fields become **signed** (default: unsigned) |
| `--integer-enumeration` | every `enum` becomes **32-bit** (default: smallest suitable — 8/16/32/64!) |
| `--tradeoff={0..4}` | **changes struct word-packing** (LD.D/ST.D usage only at 0–2) |
| `#pragma pack` | changes record packing per-region |

An `enum` is **1 byte or 8 bytes** depending on a flag. A struct's size changes with `--tradeoff`. **These are not code-generation preferences; they are ABI changes**, and a layout computed for the wrong option set is wrong in exactly the silent, green-suite way M3 exists to prevent.

### Evidence
Straight from the frozen KB, `data_types.json`:
> `charSignedness`: *"signed by default… Option `--uchar` (-u) makes 'char' == 'unsigned char'."*
> `bitfieldPlainIntSignedness`: *"unsigned by default; option `--signed-bitfields` makes plain int bit-fields signed."*
> `enum`: *"smallest suitable (8/16/32/64)… unless `--integer-enumeration`."*

And `layout_rules.json`:
> `wordPacking.conditionalOnTradeoff`: *"appliesWhenTradeoffIn: [0,1,2]"*

### Decision — **ADR-015**

> **A `CompilerProfile` does not *have* an ABI. It knows how to *derive* one.**
>
> ```
> AbiModel = CompilerProfile.resolve_abi(BuildCapabilities)
> ```
>
> The ABI used for layout, marshalling, and calling-convention classification **must be resolved against the build configuration in force** — never taken as a profile constant.

### Impact on architecture — **this is a genuine responsibility change**
- **`ICompilerProfileManager`** gains `ResolveAbi(profileRef, capabilities) → AbiModel`. The Provider's job grows from *serving* an ABI to *deriving* one.
- **`ISemanticResolver`** and the layout strategies must consume the **resolved** ABI, not `profile.abi`.
- **`BuildConfiguration.capabilities`** becomes an **input to correctness**, not merely an input to flag translation. Its `extraNeutralOptions` bag must be able to carry ABI-affecting options.
- **The build cache key must include the resolved ABI**, not just the profile version — otherwise two builds with different `--tradeoff` would collide on one cache entry and one of them would be **silently wrong**. *(This is a false-cache-hit, the worst failure class in the product.)*

### Migration
- **Additive and backward compatible.** `CompilerProfile.abi` remains, and is redefined as *"the ABI resolved under the profile's **default** options"* — which is exactly what every v1.1 consumer already assumed. Nothing breaks.
- New: `resolve_abi(capabilities)` for anything that must be correct under non-default flags.
- **MINOR** schema bump (IDM v1.2).

### Category
**Architecture.** *(A module's responsibility genuinely changed, and a correctness-critical data dependency was missing.)*

---

## A-04 — `Core` is frozen infrastructure

> **New: ADR-014.** **Classified as Documentation, deliberately — see below.**

### Previous
No governance statement existed for `Core`.

### Reason
`Core` (M2A + M2B) is now the foundation for every other native library: `Profile`, `Model`, `Frontend`, `Analysis`, `Generation`. It carries the determinism substrate (hashing, ordering), the one error shape (`Diagnostic`), and the ADR-011 traversal contract. **A careless change to `Core` can silently break determinism across the entire engine** — and the failure would surface as an unreproducible CI flake, months later, in a module nobody connected to the change.

### Evidence
- 2193 tests, Debug and Release, `/W4 /WX`.
- All 4 CI gates green.
- The full ADR-011 cycle corpus passes — including the 100,000-node chain.
- **Every subsequent library depends on it.** `Profile` (M3) is the first, and it will not be the last.

### Decision — **ADR-014: `Core` is frozen infrastructure**

**Governance rules for future modification:**

| # | Rule |
|---|---|
| **G1** | **Change only on proven defect.** A failing test, a measured performance problem, or a demonstrated correctness gap. **Never on preference.** |
| **G2** | **Additive by default.** New capability = a new file. Never a change to an existing signature. |
| **G3** | **Determinism is untouchable.** Any change to `hash.h` (algorithm, seed, ordering) **re-keys every EntityId and invalidates every cached artifact.** It requires a `kHashAlgorithmVersion` bump and is a **MAJOR** event. |
| **G4** | **No new dependencies.** `Core` depends on nothing, and must continue to. That is a rule, not an accident. |
| **G5** | **The two-consumer rule.** Nothing enters `Core` unless **at least two** other libraries need it. "Common" libraries become junk drawers by default; this is the only thing that stops it. |
| **G6** | **Full suite green** — Debug **and** Release — before merge. |
| **G7** | **The ADR-011 cycle corpus may never be weakened**, only extended. |

### 🔍 Why this is **Documentation**, not **Architecture**

It is tempting to call a freeze "architectural". **It is not, and the review rule is explicit:**

> *"If responsibilities changed, then it IS an architecture change."*

**`Core`'s responsibilities did not change.** It owns exactly what it owned yesterday. What changed is **how we are permitted to modify it** — a *governance* constraint, recorded as an ADR for traceability.

Calling this "architecture" would be **milestone inflation applied to documents**, and it would dilute the category until "Architecture" means "anything important". It is Documentation, and saying so is the discipline working.

### Migration
None. No code, no interface, no data changes.

### Category
**Documentation.** *(Governance. Captured as ADR-014 for traceability — an ADR may record a governance decision.)*

---

## A-05 — Frontend / parser compiler-independence: **CONFIRMED**

### Finding
**No amendment required.** The constraint holds, and M3's design gate *strengthened* it.

### Evidence
- **CI Gate 2** (`native/ci/run_gates.bat`) mechanically enforces: **no target-compiler name** in `Core`, `Engine`, `EngineCli`, `NativeTests`, or `include/`. It passes.
- The gate correctly distinguishes **host** compiler (MSVC — what we build *with*, permitted) from **target** compilers (TASKING/GCC/IAR/Keil/GHS — what we *analyse*, forbidden). That distinction was validated when the gate flagged `MSVC` in a comment and we tightened it rather than weakening the rule.
- **M3's design reinforces it:** compiler-specific behaviour enters through **exactly two** doors — `CompilerProfile` (data) and `ILayoutStrategy` (a plugin-supplied, registry-resolved algorithm). **Zero switch statements on compiler names.**

### The one thing to watch (raised by A-03)
Compiler **options** now affect the ABI. Options must continue to arrive as **neutral `BuildCapabilities`** — *never* as raw flag strings, and never as a compiler-name branch. `resolve_abi(capabilities)` preserves independence precisely because `capabilities` is neutral data.

### Category
**Confirmation — no amendment.**

---

## A-06 — `EntityId` two-level identity: **CONFIRMED**

### The model
| Level | Representation | Where |
|---|---|---|
| **Internal** | `(EntityKind, uint64 hash)` | Hot path. One integer compare. **Zero allocation.** |
| **External** | canonical IDM string — `fn:src/util.c/checksum#a1b2c3d4e5f60718` | Boundary / lowering / persistence. Allocates — **once per entity, not once per token.** |

### Why the separation exists
An IDM `EntityId` is a **string**. If the lexer carried one in every token's `SourceSpan`, we would allocate and hash a string **millions of times per file** — and the >10 MB/s/core target would be unreachable. The engine would have been rewritten in C++ and then throttled by its own identity scheme.

So: **compact identity internally, canonical identity at the boundary.** The string is *composed on demand*, never stored — storing it would put a `std::string` in every entity reference, for a string almost nobody reads.

### Is this an architecture change? **No.**
The **IDM contract is unchanged**: `EntityId` is still the canonical string, and that string is still what crosses the ABI and reaches the database. The `(kind, hash)` pair is an **internal representation** of the same identity — an optimisation invisible to every consumer.

**Responsibilities did not change. Only the in-memory encoding did.** By the review's own rule, that is **Implementation**.

### Why it is recorded anyway
Because it is **load-bearing and non-obvious**. Without this note, a future engineer "fixing an inconsistency" would make `EntityId` carry its string everywhere — and quietly destroy the frontend's performance with a change that looks like a tidy-up.

### Category
**Implementation.**

---

## A-07 — DWARF validation framework: **Tooling, not Architecture**

### The question
ADR-013 says *"the compiler wins."* That is meaningless without a way to **ask the compiler**. Does the mechanism belong in the architecture?

### The mechanism
```
predict layout → emit C probe → compile with the REAL cross-compiler (-g)
               → read DWARF (DW_AT_byte_size, DW_AT_data_member_location,
                             DW_AT_data_bit_offset)
               → diff vs prediction → mismatch = FAILING TEST
```
No target execution. No board, no simulator. **Covers bit-fields**, which `_Static_assert` + `offsetof` cannot (you cannot take a bit-field's address). Compiler-agnostic — TASKING emits ELF/DWARF too.

### Decision: **Tooling.** Here is the reasoning, precisely.

| Test | Result |
|---|---|
| Does it run **in the product**? | **No.** It runs in CI. |
| Does it add a **module** to the runtime architecture? | **No.** |
| Does it change any module's **responsibility**? | **No.** |
| Does it enforce an **architectural rule**? | **Yes** — but so do the include-graph lint, the C99 ABI gate, and the D1 double-run. |

**The precedent is decisive.** Our existing CI gates *enforce* architectural rules (ADR-001, ADR-003, D1) and are unambiguously **Tooling**. The DWARF framework is the same kind of thing: **the enforcement arm of an architectural decision, not the decision itself.**

**The split, stated exactly:**
- **Architecture (ADR-013):** *"every layout rule must be verifiable against the compiler, and an unverified rule must be labelled as such."* ← a binding requirement
- **Tooling (M2C):** *"…and here is the DWARF harness that does it."* ← an implementation of that requirement, replaceable without touching the architecture

If we later swap DWARF for `_Static_assert` probes, or for a vendor API, **the architecture does not change**. That is the test of whether something is tooling, and it passes it.

### Category
**Tooling.**

---

## Appendix — What was deliberately **not** amended

Resisting inflation is half the job. These were considered and rejected:

| Considered | Rejected because |
|---|---|
| "Core freeze is an architecture change" | Core's **responsibilities are unchanged**. Governance ≠ architecture. → **Documentation** |
| "EntityId two-level model is an architecture change" | The **IDM contract is unchanged**. An in-memory encoding is not a responsibility. → **Implementation** |
| "The DWARF framework is an architecture change" | It runs in **CI, not the product**, and changes no module. Same class as the existing CI gates. → **Tooling** |
| "The KB bit-field defect is an architecture change" | The architecture **worked perfectly**: the blast radius was **one JSON value and zero lines of code**. That is the data-driven design *succeeding*, not failing. → **Knowledge Base** |

> **The last one deserves emphasis.** A specification defect that propagates through *correct* code and is fixed by editing *one data value* is the strongest possible evidence that ADR-001 (compiler knowledge = data) was the right call. Had that value been a hard-coded `if (tasking) signed = true;`, the fix would have touched code, required a rebuild, and — most likely — been duplicated in three places.

---

## New ADRs produced by this review

| ADR | Title | Status | Category |
|---|---|---|---|
| **ADR-013** | The compiler is the source of truth for the Knowledge Base; documentation is supporting evidence | Accepted | Architecture |
| **ADR-014** | `Core` is frozen infrastructure (governance rules G1–G7) | Accepted | Documentation |
| **ADR-015** | The ABI is a function of (Profile, Build Options), not a constant | Accepted | Architecture |

**No existing ADR is superseded. ADR-001 stands unamended** — ADR-013 refines *where the data comes from*, a question ADR-001 never asked.
