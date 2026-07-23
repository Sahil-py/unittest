# ADR-023 — Knowledge Architecture Review: Eliminate Hardcoded Runtime Knowledge

> **Numbering note:** the prompt requested "ADR-022". ADR-022 is already taken by
> *ADR-022-ConstructorResolver* (EM2b). This review is filed as **ADR-023** to avoid a collision.

**Status:** REVIEW / DESIGN ONLY. No source changed, nothing implemented, no commits. Evaluates
whether the curated `freertos_knowledge.cpp` provider is long-term architecture or a bootstrap, and
whether runtime knowledge should be *derived* from the frozen Analysis model. Tags: **MEASURED**,
**HYPOTHESIS**, **RECOMMENDATION**.

---

## Task 1 — Critical review of EM2a: bootstrap or long-term?

**Verdict: `freertos_knowledge.cpp` is (A) a temporary bootstrap for validation — not (B) long-term
architecture.** It validated the *shape* of the Constructor Knowledge Layer (index/roles/families/
lifecycle/factory), which was its job, and it did so well. But as a permanent mechanism it is a
liability.

The load-bearing reason (MEASURED, ADR-020 Task 2): **every fact in the curated file already exists
in the frozen Analysis model.** `xQueueCreate` *returns* `QueueHandle_t`; `vQueueDelete` *takes* it;
`vListInitialise` *takes* `List_t*`. Return types, parameter types, and signatures are all in the
model. So the curated provider **duplicates knowledge the compiler already gave us** and re-enters it
by hand. Duplicated, hand-maintained, per-platform knowledge is exactly what a code-analysis tool
should derive, not transcribe.

Challenging the assumptions a reviewer should push on:
- *"Each RTOS needs a curated provider."* — **False if the knowledge is derivable**, and ADR-020
  measured that the create/destroy pairing is derivable from return type + parameter type + naming.
- *"The index must be populated by explicit `register()`."* — EM2a chose "no inference yet," which
  was correct for EM2a's scope, but it is not the end state; the *population mechanism* is the thing
  under review, not the index shape.
- Of what the curated file actually encodes: **constructor/destructor/initializer/operation are
  derivable** (return-type / out-param / type-taking); only the **family label**, the **primary
  create-variant** choice, and **argument semantics** are not hard facts in the model.

---

## Task 2 — Scalability analysis

**MEASURED (by construction):** the current pattern is one `xxx_knowledge.cpp` per platform. For
FreeRTOS + AUTOSAR OS + Zephyr + RTX + ThreadX + a proprietary RTOS that is **six** curated files,
each re-listing dozens of APIs.

**HYPOTHESIS — maintenance risks, in order of severity:**
1. **Customer-proprietary code cannot be pre-curated at all.** We do not have the customer's RTOS or
   their wrappers (`myCreateQueue` around `xQueueCreate`) at build time. A shipped curated provider
   *by definition* cannot cover code we have never seen. This alone disqualifies curation as the
   primary mechanism for "arbitrary customer codebases."
2. **Combinatorial drift:** N platforms × M versions (APIs change across RTOS releases) × per-customer
   wrappers → hand-maintenance that never converges.
3. **Silent staleness:** a curated name that the customer renamed or wrapped goes quietly wrong.
4. **The 41-Unknown symptom (MEASURED, ADR-022):** the curated index keyed only public handles, so
   `Queue_t*`/`TCB_t*` internal aliases came back Unknown — a hand-curated list is inherently
   incomplete, whereas the model *knows* `Queue_t` is the inner type of `QueueHandle_t`.

Curation does not scale to the stated goal.

---

## Task 3 — What the frozen Analysis model already provides

**MEASURED (ADR-020 Task 5, re-confirmed):** the model already contains —

| Fact | In model? | Enables |
|---|---|---|
| Types / typedefs | **Yes** (Symbol→type, typedef resolution) | object-type identity, handle→struct |
| Function signatures (params) | **Yes** | operations, initializers, destructors-by-arg |
| Return types | **Yes** | **constructors** (function returns the type) |
| Out-parameter shape (`T*`) | **Yes** (param types) | constructors that fill an out-param (`xTaskCreate`) |
| Call graph | **Yes** | ownership, alloc/free reachability |
| Globals + read/write sets | **Yes** | kernel-state producers, initializers |
| External symbols / storage class | **Yes** | internal vs public, static vs dynamic |

**Derivable from these (HYPOTHESIS, grounded in ADR-020):**
- **Constructor** = function whose return type (or `T*` out-param) is the object type. Directly derivable.
- **Initializer** = function taking `T*` that writes it (`vListInitialise`) — derivable via the write set.
- **Destructor** = function taking `T` that frees it — derivable via free-reachability + naming (weaker).
- **Constructor↔destructor pairing** = create-returns-`T` matched to destroy-takes-`T`. Derivable.
- **Operations** = other functions taking `T`. Directly derivable.

**Still missing — NOT hard facts in the model (needs derivation policy or a hint):**
- **Family label** (that `QueueHandle_t` is a *Queue*) — a semantic grouping; derivable only by naming
  heuristic or a hint.
- **Primary create-variant** when several functions return the type (`xQueueCreate` vs
  `xQueueCreateStatic` vs `xQueueCreateMutex`) — the model lists all; choosing a default needs policy/hint.
- **Constructor-argument semantics** (`length`, `itemSize`) — types known, meanings not.
- **Destructor certainty** — "which function frees this" is not a typed fact; naming/free-analysis, not a guarantee.

**Summary:** the *pairing* (the bulk of EM2a's content) is derivable; the *labels/variant-choice/arg-
semantics* are the residual that genuinely needs a small amount of curation or heuristic.

---

## Task 4 — Knowledge-Extraction architecture (design only)

Replace the hardcoded provider as the **primary populator** of the index with a read-only extractor
over the model. The index shape (EM2a) is unchanged — only the source of its contents changes.

```
Analysis Model (frozen, read-only)
        │
        ▼
KnowledgeExtractor            (new; domain-agnostic; one read-only pass)
  • index functions by RETURN type            -> candidate constructors
  • index functions by T* OUT-PARAM + writes  -> candidate constructors / initializers
  • index functions TAKING T + free-reach/name -> candidate destructors
  • pair create/destroy by type
  • classify remaining functions taking T      -> operations
        │
        ▼
ConstructorIndex              (SAME EM2a type; populated, not hardcoded)
        │
        ▼
Environment Model / ConstructorResolver  (SAME EM2a/EM2b consumers, unchanged)
```

The extractor is generic: it runs on *any* C codebase — FreeRTOS, AUTOSAR, or a customer's
proprietary kernel — because it consumes only compiler facts. It naturally resolves the internal
struct aliases (`Queue_t`) that curation missed, so it is plausibly **more** complete than the curated
provider, not less.

---

## Task 5 — Hybrid architecture (recommended shape)

Because family labels / variant-choice / arg-semantics are not fully derivable, a *pure* extractor
cannot reach 100%. The scalable design is **extraction for the bulk + a tiny optional hint provider
for the residual.**

| Layer | Responsibility | Size / change |
|---|---|---|
| **Analysis** (frozen) | Raw program facts: types, signatures, return types, out-params, call graph, globals. | **No change.** |
| **KnowledgeExtractor** (new, generic) | Derive constructor / destructor / initializer / operation candidates + create-destroy pairing for **any** codebase. Produces the bulk of each `ConstructorInfo`. | New module (read-only over the model). |
| **Domain Hint Provider** (small, optional) | ONLY what cannot be derived: family labels (`QueueHandle_t→Queue`), primary-variant preference, argument semantics, and explicit overrides for oddities. Empty is a valid configuration. | `freertos_knowledge.cpp` **shrinks** from "every API" to a handful of hints. |
| **Environment subsystem** | `ConstructorIndex` + `ConstructorResolver` + `EnvironmentModel` consume the merged (extracted ⊕ hinted) knowledge. | **No change** (EM2a/EM2b as-is). |

**HYPOTHESIS (extraction share):** ADR-020/022 measured that create/destroy pairing — the bulk of
`ConstructorInfo` — is derivable, so ~80–90% of each entry is extractable; the hint provider carries
only the semantic residual. Customer-proprietary code runs through the extractor with **zero hints**
(working constructor pairing, degraded-but-present family labels from naming).

---

## Task 6 — Migration impact on EM2a/EM2b

| Component | Reuse |
|---|---|
| `ConstructorIndex`, `ApiRole`, `ObjectFamily`, `Lifecycle`, `ConstructorInfo` | **Reusable as-is** — the extractor populates this exact type. |
| `IObjectFactory` (extended) | **Reusable as-is** — a hint provider is one implementation among sources. |
| `ConstructorResolver` (EM2b) + its tests | **Reusable as-is** — it consumes the index regardless of who filled it. |
| `freertos_knowledge.cpp` | **Partially reusable** — demoted from "the knowledge" to a small Domain Hint Provider (family labels + variant preference) and/or a test fixture. Most of its body becomes derived. |

**Estimate (HYPOTHESIS):** the abstractions and consumers are **~80% reusable as-is**; the curated
data (~20%) is demoted to hints/tests. The genuinely new work is the **KnowledgeExtractor** (a
read-only pass over the frozen model). EM2a is therefore a **validated design, not a throw-away
prototype** — the interface it froze is exactly what the extractor targets.

---

## Task 7 — Recommendation

**Recommend option 4 — Hybrid extraction + optional hint providers.** (Option 2, "bootstrap only,"
is subsumed: keep `freertos_knowledge.cpp` now, then shrink it into the hint provider.)

Supported by measured evidence:
- **ADR-020 (MEASURED):** constructors/destructors are discoverable from the model (return type,
  out-param, type-taking, naming). Extraction is feasible for the bulk.
- **ADR-021 (MEASURED):** the index/roles/families/lifecycle **shape** is validated and consumer-
  ready — reuse it; change only the populator.
- **ADR-022 / EM2b (MEASURED):** the resolver, over the *curated* index, resolved 90/211 objects and
  fully-resolved 64 CUTs — and its 41 "Unknown" were internal struct aliases the model **does** know.
  The identical resolver over an *extracted* index would work unchanged and resolve more, because the
  index shape is the interface and the model is more complete than the hand list.

Decisive argument: **arbitrary customer codebases and proprietary RTOSes cannot be pre-curated** — the
tool must derive from the customer's own code. Pure curation (option 1) fails the core requirement;
pure extraction (option 3) cannot supply the non-derivable semantic labels. **Hybrid (4)** scales to
any codebase while keeping the small curated residual that genuinely needs a human.

**Concrete next step (RECOMMENDATION, design-only):** before EM2c/FixtureBuilder, insert an
**EM2x — KnowledgeExtractor** milestone: a read-only pass that populates the *existing*
`ConstructorIndex` from the frozen model, with `freertos_knowledge.cpp` reduced to a hint provider.
Validate by re-running the EM2b corpus measurement against the *extracted* index and comparing
resolution rates to ADR-022 (turning this review's HYPOTHESIS into MEASURED numbers). No Analysis,
Generation, or Execution change; the extractor is read-only and the downstream consumers are frozen.

---

**Bottom line:** the curated provider succeeded as a bootstrap and proved the layer's shape, but it is
not the long-term architecture. Derive runtime knowledge from the frozen Analysis model
(KnowledgeExtractor), keep a *small* optional hint provider for the non-derivable residual, and reuse
the EM2a/EM2b abstractions unchanged. This is how the Environment subsystem scales to arbitrary
customer codebases instead of accumulating one hardcoded provider per platform.
