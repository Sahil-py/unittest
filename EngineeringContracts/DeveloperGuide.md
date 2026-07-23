# Developer Guide

How to build a module in CAN Do It without ever making an architectural decision.

**Audience:** implementation engineers and AI coding agents.
**Prerequisite:** read `README.md` (the seven laws) and your module's contract. That is genuinely all you need.

---

## 1. The one thing to understand

> **The contracts define WHAT. You define HOW.**

Everything about *what* your module guarantees — its data, its errors, its concurrency, its determinism, its forbidden dependencies — is already decided and written down. Your job is to make it true, in whatever language and with whatever algorithm you judge best.

If you find yourself asking *"how should the system behave here?"*, that is an **architecture question, not an implementation question**. Stop and escalate (§8). If you find yourself asking *"what data structure is fastest here?"*, that is **yours to decide** — go.

**Why this matters:** all 24 findings in the architecture review were decisions that *someone would have made silently in code*. A missing entity, a project-scoped build config, a hard-coded layout algorithm, an unguarded graph walk. Each looked like an implementation detail. Each was architecture.

---

## 2. Your first day on a module

1. **Read your contract, end to end.** All 13 sections. The Failure Scenarios table is your test plan; the Acceptance Criteria are your definition of done.
2. **Read the IDM entities you consume and produce.** Field names, ids, validation rules — use them **verbatim**. Never invent an entity or a field.
3. **Read `ModuleDependencyMatrix.md`** for your row. Note your **forbidden** dependencies. Write the architecture test for them **first** — before any feature code.
4. **Write the tests from the contract.** You can do this before a single dependency exists.
5. **Mock every dependency.** They are all injected interfaces (ADR-005). You are never blocked on someone else's implementation — only on their *interface*, which is already frozen in L0.
6. **Now implement.**

---

## 3. The seven laws, in practice

| Law | What it means when you are typing |
|---|---|
| **L1 — No compiler name** | If you are about to write `if (compiler == "tasking")`, stop. The answer is **data** from `CompilerProfile`, or **behavior** in a plugin. There is no third option. |
| **L2 — AST stays in L2** | If you are in L3 and reaching for an AST node, stop. Read the **lowered model** from the Project Database. |
| **L3 — No AI dependency** | If you are about to `import IAIProvider`, stop — unless you *are* the AI side-car. The product must work with AI uninstalled. |
| **L4 — Determinism** | Before you emit a collection: **is it sorted?** Before you write a string: **does it contain a path, a timestamp, a PID?** |
| **L5 — Immutable after publish** | Never update a committed record. Produce a new one, in a new revision. |
| **L6 — One error shape** | Never create an exception/error class for a domain failure. Raise a **`Diagnostic`**. |
| **L7 — Traverse via the contract** | If you are about to write a recursive function that follows `callee`, `pointee`, `fields[].type`, `parent`, `operands`, or `resolvedFile` — **stop**. Use `IGraphTraversal`. |

---

## 4. The five mistakes that will be caught in review

### 4.1 Hand-rolling a graph walk
```
❌  void Walk(Function f) { foreach (c in f.callSites) Walk(c.callee); }   // hangs on recursion
✅  var result = traversal.Walk(entry, options);   // visited set, bounds, iterative, deterministic
```
`void a(){b();} void b(){a();}` is **legal C** and extremely common. Your naive walk will hang on a customer's code. This is finding **AR-08**; the contract (ADR-011) exists because of it.

### 4.2 Leaking nondeterminism into output
```
❌  report.generatedAt = DateTime.Now;          // two runs ⇒ two different files
❌  foreach (var x in dictionary) emit(x);      // hash order ⇒ different every run
❌  message = $"error in {absolutePath}";       // machine-specific
✅  sorted, revision-pinned, project-relative
```
D1 (byte-identical re-runs) is what caching, CI gating, and certification evidence all rest on. One `DateTime.Now` breaks it.

### 4.3 Guessing when the data does not say
```
❌  if (!profile.HasLayoutRules) offset = NaiveLayout(fields);   // silently wrong on target
✅  raise Diagnostic(CDI-SEM-0003, Error);                       // fail loudly
```
A guessed struct offset produces tests that **pass on host and are wrong on hardware**. Never guess an ABI fact, a layout, or an intrinsic's semantics. If the KB does not document it, it is a **capability gap** — report it (D-07).

### 4.4 Inventing an error type
```
❌  throw new StubGenerationException("...");
✅  diagnostics.Raise(CDI-STUB-0002, Error, Generation, ...);
```
`Diagnostic` is the only error shape (ADR-008). This is finding **AR-15** — in v1.0 there was no `Diagnostic` entity at all, and every module would have invented its own.

### 4.5 Silently truncating
```
❌  return slice.Take(1000);                                   // caller thinks it's complete
✅  return { nodes, outcome: NodeBudgetExceeded };             // caller must handle it
```
A silently-truncated call graph ⇒ an incomplete stub set ⇒ a link failure, or worse, a test that passes for the wrong reason. **The most dangerous failure is the one that looks like success** (D-11).

---

## 5. Working with the Compiler Profile

**You never read the KB JSON.** Only `ICompilerProfileManager` does. You receive an immutable `CompilerProfile` by injection.

| You need… | You ask… | You never… |
|---|---|---|
| Is `__near` a qualifier? | `profile.Keywords.Classify("__near")` | hard-code `__near` |
| How big is `int`? | `profile.Abi` | assume 4 |
| Where do struct fields sit? | `ILayoutStrategy.ComputeLayout(...)` | compute offsets yourself (**ADR-010**) |
| What flag turns off inlining? | `ICompilerAdapter.TranslateCapabilities(...)` | write `-Oinline` anywhere |
| How do I spell a stub? | `IEmitDialect.RenderStubSignature(...)` | build compiler-specific strings |
| What does `__min` do? | `profile.Intrinsics` → `replacementStrategy` | implement it from memory |
| The manual doesn't say | `profile.Capabilities` → **gap** ⇒ raise a `Diagnostic` | invent a default |

That last row is the important one. **A known-unknown is a first-class result.** The KB's `missing_information.md` exists precisely so that undocumented behavior is *visible* rather than silently guessed.

---

## 6. Writing tests from a contract

The contract already contains your test plan:

| Contract section | Becomes |
|---|---|
| **Public Operations** (pre/post/errors) | Unit tests per operation |
| **Failure Scenarios** table | One test per row — **all of them** |
| **Acceptance Criteria** | Your definition-of-done suite |
| **Forbidden Dependencies** | An architecture test |
| **Determinism Requirements** | The double-run test |
| **Thread Safety** | A concurrency test with deterministic-merge assertion |

**Mandatory fixture corpora:**
- **Cycles** (if you touch any of the six graphs): direct recursion, mutual recursion, self-referential struct, mutually-recursive structs, typedef cycle (**must error**), mutually-including headers.
- **Determinism:** run twice, diff. Also cross-OS and **cross-locale** (a Turkish-locale run catches the classic case-folding bug).
- **Golden fixtures:** commit expected outputs; a schema/behavior change must show a **reviewed diff**.

---

## 7. Performance: what to optimize, and what not to

**Do:**
- Parallelize per-TU and per-environment work (they are independent by design).
- Cache by **content hash** (the whole artifact/build model is built for it).
- Make hot-path profile lookups **O(1)**.
- Keep memory bounded and streaming in the frontend.

**Do not:**
- Optimize by weakening determinism (an unsorted collection is not a performance win; it is a D1 breach).
- Add a cache whose key omits an input (a **false cache hit** means you test a stale binary and *believe* it — the worst bug class in this product).
- Invent a retention/GC policy because the database is growing (**AR-01** is deferred **with an owner** — escalate).

---

## 8. When you are blocked — the escalation ladder

Stop at the first hit:

1. **Your contract** (including Failure Scenarios and Extension Points)
2. **Internal Data Model v1.1** — entity shape, ownership, validation, ids
3. **Architecture v1.1** — boundaries, layering, plugins, determinism
4. **`ArchitectureDecisionLog.md` / `EngineeringDecisions.md`** — the *why*, and the disposition of known risks
5. **`MigrationNotes.md §5`** — the v1.1 implementation obligations
6. **Raise an Architecture Question.** Do not decide. Do not "just pick something."

**Known-deferred items are not open questions.** AR-01 (retention/GC), AR-02 (coverage storage), AR-05 (interning concurrency), AR-06 (DB concurrency), AR-10 (float canonicalization), AR-13 (version matrix), AR-16 (timeouts), AR-19 (plugin ABI/sandboxing), AR-20 (AI snapshot allow-list), AR-22 (instrumentation), AR-24 (intrinsic emulation fidelity) each have an **owner and a home** (`EngineeringDecisions.md §2`). If your module is blocked on one, **escalate** — a local workaround becomes the de-facto architecture, and nobody will ever revisit it.

---

## 9. For AI coding agents specifically

- **Use IDM v1.1 names verbatim.** Do not paraphrase an entity or a field. If a name is not in the IDM, it does not exist.
- **Do not invent an entity, a field, an enum value, or a module.** Additive changes are governed by `VersioningStrategy.md`, not by convenience.
- **Do not add a dependency** that is not in your contract's Dependencies list.
- **Never write compiler-specific logic** outside a plugin — including in a comment that "we'll generalize later."
- **When the contract is silent, escalate.** Silence is not permission; it is a gap to be surfaced.
- **Cite the contract section** you are implementing in your PR description, and the ADR it upholds.

---

## 10. Quick reference

| I need to… | Read |
|---|---|
| Know what my module guarantees | `I<Module>.md` |
| Know what I may depend on | `ModuleDependencyMatrix.md` |
| Know when to build it | `ImplementationOrder.md` |
| Know when I am done | `AcceptanceCriteria.md` + `ImplementationChecklist.md` |
| Know an entity's exact shape | `../InternalDataModel/<Entity>.md` |
| Know why a rule exists | `../ArchitectureDecisionLog.md` |
| Know what is deliberately unsolved | `../EngineeringDecisions.md §2` |
| Know a compiler fact | `../../CompilerProfiles/Tasking/*.json` (**via `ICompilerProfileManager` only**) |

---

## 11. The four things that must always be true

Whatever you build, these must remain true. They are the product.

1. **Uninstall AI ⇒ everything still works, byte-identically.**
2. **Run it twice ⇒ byte-identical output.**
3. **Recursive code ⇒ nothing hangs, nothing overflows.**
4. **Add a new compiler ⇒ zero core change.**

If your change breaks one of these, it is not a bug in your module. It is a **breach of the architecture** — and it is far cheaper to catch it in your PR than in a customer's safety-critical build.
