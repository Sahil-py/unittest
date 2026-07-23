# P3 — Environment Ownership Architecture Review

**Review only. No code; no Product / Orchestrator / Engine changes.** One question: the previous
conformance review recommended formalizing **`Product::Environment → Engine::TestProject`**. Before
freezing, is that the correct long-term design — given our layering is **Product → Build Orchestrator →
Engine** and Product is constrained to reference **Core only**?

**Verdict up front:** the previous recommendation, *taken literally as an object reference from Product to
an Engine type*, is **wrong** — it would break the Product → Core invariant and couple Product to one
Engine's internal model. The **behaviour** VectorCAST implies (an Environment logically owns its tests) is
correct and should be preserved, but it must be represented by **identity, coordinated by the Build
Orchestrator** — not by a Product→Engine object reference. Recommended option: **D**.

---

## The principle that decides it: three different "ownerships"

The prompt's key instruction — separate **logical ownership**, **physical persistence**, and **runtime
representation** — is the whole answer. VectorCAST fuses all three into one `.env` directory. Our layered
architecture deliberately splits them, and that split is legitimate *as long as each is placed in the
right layer*:

| Aspect | Question it answers | Correct home in our architecture |
|---|---|---|
| **Logical ownership** | "Whose tests are these? What is the conceptual root?" | **Product `Environment`** — the Environment is the logical owner/root of its tests (its Units define the scope). |
| **Physical persistence** | "Where do the bytes live?" | **Engine `TestProject`** (per TU) persists test data; **Product** persists the definition. **Joined by TU identity.** |
| **Runtime representation** | "Who assembles 'the environment's tests' and drives build/exec?" | **Build Orchestrator** — materializes the association, presents the unified view, owns the join at runtime. |

VectorCAST's ownership *semantics* do **not** require identical *implementation*. The same behaviour
("open an environment, see its tests; delete it, its tests go; clone it, its tests come along") is fully
achievable across three layers **provided the join key exists and one layer owns coordination** — which is
exactly the composition-root role the Orchestrator already plays (P1 Analysis Adapter, P3 Build
Orchestrator).

**The join key already exists in both models:** `product::Unit.path` ↔ `testmodel::TestProject.source_unit`,
and test-case identity `(source_unit, cut, name)`. Nothing new must be *referenced*; the association is
already expressible by identity. What is missing is only a **documented convention** and a **designated
coordinator**.

---

## Options compared

| Criterion | **A** Product refs Engine `TestProject` | **B** Env owns logical intent; Orchestrator materializes TestProjects | **C** Neutral shared abstraction in Core | **D** Identity join, Orchestrator-coordinated *(recommended)* |
|---|---|---|---|---|
| **Layering** | ✗ breaks Product → Core (Product now → Engine) | ✓ preserved | ✓ preserved (both → Core) | ✓ preserved |
| **Separation of concerns** | ✗ Product knows Engine's internal test model | ✓ intent vs materialization split | ~ shared type risks a third owner | ✓ clean: logical / physical / runtime each in one layer |
| **Coupling** | ✗ tight, compile-time, to one Engine | ✓ loose (data) | ~ medium (shared contract can drift) | ✓ loosest (identity strings only) |
| **Ownership clarity** | Env owns objects (VectorCAST-like) but wrong layer | Env owns intent; Orchestrator owns objects | split across a shared type | Env = logical owner; Orchestrator = coordinator; Engine = store |
| **Persistence** | Product doc embeds Engine model → migration coupling | Product would need a test-intent model (Product change) | shared schema persisted by both | Product doc unchanged; join by identity; no embedding |
| **Scalability (100s of files)** | monolithic Product doc grows with all tests | good | good | good — per-TU TestProjects, associated by identity on demand |
| **Maintainability** | ✗ Engine model change ripples into Product | ✓ | ~ shared type is a coordination point | ✓ each layer evolves independently |
| **Multiple-Engine support** | ✗ Product bound to one Engine's types | ✓ Orchestrator adapts per engine | ✓ if abstraction is truly neutral | ✓ Orchestrator maps identity → any engine's store |
| **Future extensibility** | ✗ | ✓ | ~ | ✓ |
| **Consistency w/ Product→Orchestrator→Engine** | ✗ bypasses Orchestrator | ✓ | ~ | ✓ **exactly the composition-root pattern** |
| **Consistency w/ VectorCAST semantics** | ✓ (env owns tests) | ✓ (behaviourally) | ✓ | ✓ (behaviourally, via coordination) |

**Why not A.** It reproduces VectorCAST's *implementation* (one object owns the tests) at the cost of our
*architecture* (Product → Core). It hard-binds Product to one Engine's `TestProject` shape, so a second
backend or an Engine model change ripples into the persisted Product document. This is the classic mistake
of copying a monolith's structure into a layered system.

**Why not B (as the primary framing).** B is directionally right (Environment owns *intent*; Orchestrator
*materializes*), but "Environment owns logical test intent" implies **Product gains a test-case intent
model** it does not have today (tests live only in the Engine). That is a real, large Product change and is
not required to achieve the behaviour. B is the correct *eventual* picture **if** we ever move test
authoring into Product; it is not needed now.

**Why not C (as a general solution).** A shared Core abstraction is justified for **identity** (a tiny,
stable `(unit, function, name)` key — the same DTO-boundary pattern as P1's `DependencyFacts`). It is *not*
justified for the whole test model: a shared "test" type owned by neither Product nor Engine becomes a
third thing both must track, and it drifts. Use C **only** at the identity granularity, folded into D.

**Why D.** It preserves VectorCAST's ownership *semantics* (Environment is the logical owner) while keeping
every layer in place: Product persists definition, Engine persists test data, the Orchestrator owns the
identity join and the unified runtime view. It requires **no Product change, no Engine change** — only a
documented convention and the Orchestrator (which Stage 2 is building anyway) owning the association. It is
the lightest option that satisfies every criterion, and it is the only one fully consistent with
Product → Build Orchestrator → Engine.

---

## Deliverables

### 1. Recommended architecture — **Option D**
Logical ownership at **Product `Environment`** (the conceptual root of its tests); physical persistence
split — **Product** stores the definition, **Engine `TestProject`** stores test data — **joined by TU
identity**; runtime representation and the unified "environment's tests" view owned by the **Build
Orchestrator**. Product never names an Engine type.

### 2. Comparison of options
See the table above. Ranking: **D > B > C > A**. A is disqualified (layering violation); B is the correct
*future* shape only if test authoring moves into Product; C applies only at identity granularity (absorbed
into D); D is optimal now.

### 3. Should Product ever reference Engine model types?
**No.** Product must remain **Product → Core**. The only thing that may be shared is an
**architecture-neutral identity** (`unit / function / test-name`) at the Core level, if a concrete need
arises — never `TestProject`, `TestCase`, or any Engine model type. All Engine-model handling stays in the
Orchestrator (the composition root).

### 4. Representing VectorCAST's ownership semantics in our layers
- **Logical:** the Environment *is* the owner — the product treats an Environment as the root that
  conceptually contains its tests (delete cascades, clone copies, regression scopes to it).
- **Physical:** that ownership is recorded as an **identity association** (`Unit.path` ↔ `source_unit`),
  not as an embedded object — so the two persistence roots stay independent and migratable.
- **Runtime:** the **Orchestrator** realizes the semantics — it enumerates the TestProjects whose
  `source_unit` belongs to the Environment's Units, and presents/acts on them as "the Environment's tests."

VectorCAST's semantics are thus **fully preserved without its monolithic implementation.**

### 5. Refinement required before Stage 2
**Yes — but a smaller, corrected one than the conformance review stated.** Before Stage 2 freezes
ownership:
- **Document the identity-join convention** (`Environment.Unit.path` ↔ `TestProject.source_unit`; case
  identity `(source_unit, cut, name)`).
- **Designate the Build Orchestrator as the owner of the Environment↔TestProject association** (enumerate,
  cascade delete, clone, bundle for import/export, scope regression).
- **Do not** add a Product→Engine reference; **do not** change Product or Engine.

**This supersedes the prior D2 wording.** The previous conformance review's "formalize
`Product::Environment → Engine::TestProject`" is **withdrawn** insofar as it implied a Product-held
reference to an Engine type. The corrected recommendation: **logical ownership by the Environment,
expressed through identity, coordinated by the Orchestrator (Option D).** The *goal* of D2 (the Environment
is the owning root of its tests) stands; the *mechanism* changes from "Product references Engine" to
"identity join owned by the Orchestrator."

**Stop after review. Do not begin Stage 2.**
