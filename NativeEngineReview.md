# Native Engine — Architecture Review (pre-implementation)

**Reviewer:** Lead Software Architect, CAN Do It
**Scope:** the proposed `CanDoIt.Engine.dll` + static-library architecture, reviewed **before** any C++ project is created.
**Binds to (frozen):** Architecture v1.1 · Internal Data Model v1.1 · Engineering Contracts v1.0 · ADR-001…012.
**Deliverable:** exactly how many C++ projects to create, and what each owns.

---

## 0. Verdict

**The proposal is fundamentally sound. One DLL + static libraries is the correct commercial architecture.** Keep it.

But there are **three corrections** and **two additions** that must happen before the first project is created, because each is expensive to retrofit:

| # | Change | Why it cannot wait |
|---|---|---|
| **C1** | **Drop per-entity opaque handles** (`FunctionHandle`, `TypeHandle`) for bulk data | It is a chatty-ABI trap that destroys the performance you are doing this for, and creates a second identity system that will drift from `EntityId`. **This is the most important correction in this document.** |
| **C2** | **Remove `Execution` from the native engine** | Build/link/run is process orchestration, not computation. Native buys nothing and makes timeouts/cancellation/async painful across the ABI. |
| **C3** | **Rename `Compiler` → `Profile`** and confine it to compiler knowledge *as data* | As proposed it will silently absorb toolchain invocation, violating ADR-001. |
| **A1** | **Add `Model`** (the program representation) | This is the ADR-003 seam expressed in C++. It is what lets you swap the parser in year 6 without touching Analysis. |
| **A2** | **Add `Abi`** (a thin exported-surface library) | Keeps the ABI a boundary rather than a mirror of your internals — the difference between an ABI you can live with for 10 years and one that ossifies you. |

Net result: **7 static libraries + 1 DLL + 1 native test/CLI exe.**

---

## 1. Review — weaknesses in the proposal

### W1 — Per-entity opaque handles are a performance and correctness trap ⛔ **Critical**
The proposal names `ProjectHandle`, `FunctionHandle`, `TypeHandle`. The first is right; the last two are dangerous.

If C# holds a `FunctionHandle` and calls `GetName(h)`, `GetParamCount(h)`, `GetParam(h,i)`, `GetType(h)`… then every property of every entity becomes a P/Invoke transition. For a 100k-function project that is **millions of managed↔native transitions**, and marshalling will cost you more than you saved by leaving C#. You would have built a native engine and then throttled it through a straw.

It is also a **second identity system**. Your IDM already defines identity: `EntityId`. Two identity systems will drift — and native handles dangle the moment a revision is superseded (ADR-006 makes records immutable *per revision*, so a re-parse invalidates every handle C# is holding).

**The rule:**
> **Handles are for *lifetimes*. Buffers are for *data*. `EntityId` is for *identity*.**

- ✅ `EngineHandle`, `ProjectHandle`, `SessionHandle` — long-lived, few, own resources.
- ❌ `FunctionHandle`, `TypeHandle`, `SymbolHandle` — per-entity, millions of them, no.
- ✅ Bulk model data crosses **once**, as a flat POD arena; C# addresses entities by **`EntityId`**, exactly as the IDM already specifies.

### W2 — `Execution` does not belong in native ⛔ **High**
Per the frozen contracts, `ITestEnvironmentBuilder`, `ICompilerAdapter`, `ILinkerAdapter`, and `ITestRunner` are **process orchestration**: spawn `ctc.exe`/`gcc`, enforce timeouts, capture stdout, drive a debug probe, cancel. Their runtime is **dominated by the external tool**, not by your code. C++ gives you nothing here, and it drags process management, async, cancellation, and timeout semantics across the ABI — all of which C# does better and more safely.

**Keep Execution in C#.** The only genuinely compute-bound part of that area is **coverage decode + probe→statement mapping**, which needs the Model — so it belongs in `Analysis`, not in an `Execution` library.

### W3 — `Compiler.lib` is an ADR-001 violation waiting to happen ⚠️ **High**
"Compiler" is ambiguous and will attract three unrelated things:
1. compiler *knowledge* (ABI, layout rules, keywords, intrinsics) — **data**, native, hot;
2. *toolchain invocation* (`ctc.exe`, flags) — **process orchestration**, C#;
3. *layout strategies* — computation, native.

If (2) lands in this library, ADR-001 is broken and raw compiler flags start appearing in the engine. Rename to **`Profile`** and give it a hard rule: **it never spawns a process and never sees a flag string.**

**Ownership decision (important):** C# (`ICompilerProfileManager`) **loads and validates** the KB JSON — that is I/O and schema work, done once. It then hands the engine a **validated, serialized profile blob** at `EngineCreate`. Native holds it immutable and hot. This avoids two JSON loaders and two versions of the truth.

### W4 — Static libraries provide *organization*, not *enforcement* ⚠️ **High (10-year risk)**
Nothing in C++ stops `Frontend` from `#include`-ing an `Analysis` header. At link time it all merges into one DLL. So "static libs = modules" is a **convention, not a constraint** — and over 10 years, conventions rot.

You already solved this problem once, in C#, with **architecture tests**. Do the same here:
- Each library exposes `include/<lib>/` (public) and keeps `src/` headers private.
- A **CI include-graph lint** validates every `#include` against the allowed dependency edges (§10).
- Rule: **no cycles, ever.** `Core` depends on nothing.

Without this, in year 5 you will have one library with seven names.

### W5 — The AST rule needs restating for the native world 📌 **Clarification, but essential**
ADR-003 says *"the AST is transient and never escapes L2."* Teams will read that as "Analysis may not touch the AST" — which would cripple MISRA (many rules are syntactic).

**Restate it for the engine:**
> **ADR-003 (native reading): the AST never crosses the *ABI*. Inside the DLL, it is shared freely.**

Analysis, Transformation, and future refactoring **must** see the AST. They live inside the same binary, so nothing is violated. What must never happen is an AST node reaching C#. This one sentence unblocks MISRA, refactoring, doc generation, and source instrumentation — write it down or it will be re-litigated every year.

### W6 — Ownership of parallelism is unspecified ⚠️ **High**
If C# does `Parallel.ForEach` over TUs and calls the engine per TU, you get: N P/Invoke transitions, .NET-threadpool/native-threadpool oversubscription (2× cores), and — worst — **C# owns the interning of types across TUs**, which is a shared-mutable hotspot (this is your deferred risk **AR-05**, and a race there produces duplicate type ids and **breaks determinism D1**).

**Recommendation: native owns the parallelism.** One call — `ParseProject(...)` — internally parallelizes across TUs with the engine's own thread pool, and owns interning deterministically. C# gets progress via a callback or a poll. This turns AR-05 from a cross-language problem into a local C++ problem, where it is far easier to solve correctly.

### W7 — Determinism has a C++-specific trap the C# side never had 📌
C++ makes D1 *easier* in general (no GC nondeterminism) but introduces a subtle killer:

> **Uninitialized padding bytes inside POD structs.**

If you `memcmp`/hash a POD struct that has alignment padding, the padding contains garbage — and your "deterministic" content hash changes run to run. This will present as a flaky D1 test that nobody can reproduce.

**Rules:** zero-initialize every POD struct; hash **fields explicitly**, never raw struct bytes; never derive an id or an ordering from a pointer address; never let `unordered_map` iteration order reach output (sort before emit).

### W8 — Three runtimes is a strategic cost ⚠️ **Flag for a decision**
After this change the product spans **C# + C++ + Python/Flask** (DBC/CDD parsing, ring buffer). Three runtimes, three toolchains, three dependency trees, three CI paths, three hiring profiles — for **10 years**.

That may be the right call. But it should be a *decision*, not a drift. Ask now: is Python being retired, frozen, or grown? If DBC/CDD parsing is also long-lived and performance-relevant, it is a natural candidate to eventually fold into the native engine. **Do not let it grow by accident.**

---

## 2 & 3. Static library boundaries — recommended set

### Proposed vs recommended

| Proposed | Verdict | Recommended |
|---|---|---|
| `Common.lib` | ⚠️ Rename + govern | **`Core`** |
| `Compiler.lib` | ⚠️ Rename + narrow | **`Profile`** |
| `Frontend.lib` | ✅ Keep | **`Frontend`** |
| — | ➕ **Add** | **`Model`** |
| `Analysis.lib` | ✅ Keep | **`Analysis`** |
| `Transformation.lib` | ✅ Keep, sharpen | **`Transform`** |
| `Execution.lib` | ❌ **Remove** | *(moves to C#)* |
| — | ➕ **Add** | **`Abi`** |

### The seven libraries

#### 1. `Core` — foundation
Arenas/allocators, fixed-width types, `EntityId`, UTF-8 string views, POD containers, **diagnostics** (the ADR-008 `Diagnostic` record), **graph traversal** (the ADR-011 `IGraphTraversal` — visited set, bounds, iterative, deterministic order), the serialization/arena writer used to build ABI result buffers, hashing, and determinism utilities.
**Depends on:** nothing.
**Governance rule (write it down):** *nothing enters `Core` unless at least two other libraries need it.* "Common" libraries become dumping grounds by default; this is the only thing that stops it.

#### 2. `Profile` — compiler knowledge as **data**
The in-memory `CompilerProfile`: ABI model, **layout rules + layout strategies** (ADR-010), keyword/pragma/attribute/intrinsic tables, include-search policy, emit-dialect descriptors.
**Depends on:** `Core`.
**Hard rule:** **never spawns a process; never constructs a compiler flag.** Those are C# (`ICompilerAdapter`).

#### 3. `Model` — the program representation ➕ **NEW, and the most valuable addition**
The AST **and** the lowered semantic model: symbols, types (interned), functions, variables, statements, expressions, call graph, references, the CFG (for future dataflow/MISRA), and revisions.

**Why this must be its own library:** `Frontend` **builds** the Model; `Analysis` and `Transform` **read** it. Split this way, you can replace the parser in year 6 — swap to libclang for C++ support, or rewrite it — **without touching a line of Analysis or Transform**. Merged into `Frontend`, every consumer is welded to the parser forever.

This is precisely ADR-003 ("the DB is the system of record; the AST is an implementation detail of the frontend") expressed inside the C++ engine. It is the single highest-leverage boundary in the design.
**Depends on:** `Core`, `Profile`.

#### 4. `Frontend` — source → Model
Preprocessor, lexer, parser, semantic resolver, type interning, lowering. This is where your ~10 MB/s/core targets live.
**Depends on:** `Core`, `Profile`, `Model` (writes it).
**Replaceable by design.** Nothing outside it may depend on its internals.

> ### 🔒 The lossless-AST guarantee — decide this NOW
>
> **`Frontend` must produce a lossless, round-trippable AST.** This follows directly from the fact that CAN Do It is a **language platform**, not a unit-test tool (§13).
>
> A unit-test tool's parser discards comments and whitespace — they are noise. A language platform's parser **cannot**:
>
> | Future capability | Dies without trivia |
> |---|---|
> | **Documentation generation** | needs doc comments |
> | **Refactoring** | must rewrite source preserving the user's formatting |
> | **MISRA** | has rules *about* comments (commented-out code, `/* */` nesting) |
> | **Source instrumentation** | needs exact byte ranges to preserve `#line` fidelity (**AR-22**) |
>
> **The guarantee (three parts):**
> 1. **Trivia preserved** — comments and whitespace attached to tokens, not thrown away.
> 2. **Exact byte ranges** on every node. *(Your IDM already has half of this — `SourceSpan` carries `byteStart`/`byteEnd`.)*
> 3. **Macro-expansion provenance** — a node knows both its expanded location and its original spelling location.
>
> **Round-trip test (make it a CI gate from commit #1):** parse → unparse → **byte-identical** source. Cheap to keep green from day one; effectively unachievable if bolted on in year 3.
>
> **Why it cannot wait:** retrofitting trivia means rewriting `Frontend` **and** every consumer that assumed a trivia-free AST. Adding it now costs some parser design. Adding it later costs the parser.
>
> This changes **no library boundary and no ABI** — it is a guarantee on `Frontend`/`Model` only.

#### 5. `Analysis` — read-only interrogation of the Model
Call graph, dependency/interface analysis, code metrics, **MISRA/AUTOSAR rule engine**, coverage probe→statement mapping, dependency graphs.
**Depends on:** `Core`, `Model` (+ `Profile` for ABI facts).
**Hard rule: read-only.** It never mutates the Model and never emits source. That single constraint is what will keep it sane at 500 MISRA rules.

#### 6. `Generation` — everything that **emits source**
Stub/driver/skeleton generation (via emit dialect), **documentation generation**, **source instrumentation for coverage**, and (later) **refactoring**.
**Depends on:** `Core`, `Model`, `Profile`.
**Why it is genuinely native (and not C#):** all of these need the **AST**, and the AST never crosses the ABI (W5). That settles it — this is not a judgement call, it follows from ADR-003.

**Naming (decided):** originally proposed as `Transform`. In compiler terminology "transform" implies AST→AST passes and optimisation, which is *not* what this library does. Today it is ~90 % **generation** (Model → *new* artifact). Renamed to **`Generation`**.

**The one nuance — and the future split:** two genuinely different activities live here:

| | Input → Output | Risk profile |
|---|---|---|
| **Generation** — stubs, drivers, skeletons, docs | Model → **new** artifact | Low. Nothing pre-existing is modified. |
| **Transformation** — instrumentation, refactoring | **existing** source → **modified** source | High. Must preserve semantics, formatting, `#line` fidelity. Refactoring mutates the user's real code — the largest blast radius in the product. |

Today, instrumentation is the only transformation and it is small; refactoring does not exist yet. **YAGNI: do not create a library for a feature you do not have.** When refactoring becomes real, split `Transform` out as its own static library **then**.

> That later split costs **nothing**, because the ABI is capability-based (§6): `Generate(kind = Refactor)` does not care which static library implements it. The ABI never notices the reorganisation. This is the first concrete dividend of the capability-based ABI decision.

#### 7. `Abi` — the exported surface ➕ **NEW** → **AMENDED: not a static library**

The ABI is a **boundary**, and it still exists as one. It contains **no logic**: it translates handles, catches every exception (`catch(...)` at every export), converts results into flat POD buffers, and enforces the version handshake. If the ABI layer contains business logic, your ABI and your internals become the same thing — and then you can never refactor either.

But it does **not** need its own `.lib`.

> ### ⚠️ Amendment A-1 — `Abi` is header + `Engine`, not a static library
>
> **Raised by:** a concrete implementation problem (the freeze process working as designed — see §14).
>
> **The problem:** exporting symbols from a **static library** into a **DLL** is a classic MSVC footgun. The linker only pulls an object file out of a `.lib` if something **references** it. Exported ABI functions are, by definition, referenced by nothing *inside* the DLL — so the linker **silently drops them** and you ship a DLL that exports nothing. The fix requires `/WHOLEARCHIVE:Abi.lib` or `#pragma comment(linker, "/include:…")` hacks, permanently.
>
> **Secondary smell:** `Abi.lib` had exactly **one** consumer (`Engine`), and that consumer was a thin wrapper. A static library with a single wrapper consumer is redundant.
>
> **Resolution:**
> - **`candoit_abi.h`** → **header-only**, in `native/include/`. The published contract. C99-clean. *(Consumed by `Engine`, `engine_cli`, `tests`, and mirrored by C# P/Invoke.)*
> - **ABI implementation** (export bodies, exception firewall, handle table, arena→buffer serializer) → lives **directly in the `Engine` DLL project**.
> - **`Abi` static library: dropped.**
>
> **What does NOT change:** the ABI is still a boundary; `Engine` still contains **no business logic**; the capability-based API (§6) is untouched; the ABI can still evolve without touching internals. The *principle* survives — only the `.vcxproj` count drops.
>
> **Net project count: 10 → 9 C++ projects.**

**The governing contract for the ABI is [`ABI.md`](native/ABI.md)** — versioning, calling convention, memory ownership, string encoding, handle lifetime, binary-compatibility guarantees, and evolution rules. `candoit_abi.h` implements that document; it does not define policy.

---

## 4. Is one DLL + static libraries correct?

**Yes. Unreservedly.** Do not be tempted into multiple DLLs.

| | One DLL + static libs | Multiple DLLs |
|---|---|---|
| ABI surfaces to maintain | **1** | N (and N² interactions) |
| C++ types across a DLL boundary | never happens | a permanent hazard |
| CRT / allocator mismatch | impossible by construction | a recurring production bug |
| Cross-module inlining / LTO | ✅ full | ❌ blocked at each boundary |
| Version skew between parts | impossible | inevitable |
| Signing / shipping / support | one artifact | N artifacts, N versions |

The static libraries give you **modularity at compile time with zero runtime cost**. The single DLL gives you **one version handshake and one deployment unit**. That is exactly the right trade for a commercial product with a 10-year horizon.

The **only** thing you give up is enforcement (W4) — and you buy that back with a CI include-graph lint, which is far cheaper than N ABIs.

---

## 5. Binary compatibility — how to minimise ABI breaks

These are the rules that let a 2026 DLL still load in 2036.

**Structural**
1. **Size-prefixed structs.** Every exported POD struct's first field is `uint32_t size`. Caller sets it, callee checks it. This is the Win32 pattern — it has survived 30 years and it lets you **add fields additively, forever**.
2. **Never** reorder, resize, or repurpose an existing field. Additions go at the **end**, guarded by `size`.
3. **Never** remove or rename an export. If semantics must change: add `_v2`, keep the old one.
4. **Fixed-width types only.** `int32_t`, `uint64_t`. **No `bool`** (size varies), **no `long`** (LLP64 vs LP64), **no `size_t`**, **no `wchar_t`** (2 bytes Windows, 4 bytes Linux), no enums with implementation-defined size.
5. **Explicit packing**, documented once, never changed. And **zero-initialise padding** (see W7).
6. Strings are **UTF-8 `const char*` + explicit length**. Never rely on null-termination in hot paths.
7. Enums: reserve a `Unknown = 0`; never renumber; only append.

**Contractual**
8. **`cdi_abi_version()`** — checked by C# at load; refuse to run on a major mismatch.
9. **`cdi_capabilities()`** — returns supported *kinds* + their schema versions, so C# can **degrade gracefully** instead of crashing. (Same pattern as your `IPluginManager` capability negotiation.)
10. **The ABI header must compile as C99.** Enforce it in CI — it is a mechanical proof that no C++ has leaked into the boundary.
11. **Pin the ABI in a test:** `static_assert` on `sizeof()` and `offsetof()` for **every** exported struct. An accidental ABI break then fails at **compile time**, in the PR, instead of as a memory-corruption bug at a customer site. **This is the single highest-value test you will write.**

**Memory**
12. **Native allocates, native frees.** Every returned buffer has an explicit `_free`. Never `malloc` in C++ and free in C#.
13. Static CRT (`/MT`) — no VC++ redistributable to ship. Safe *because* the flat C ABI never passes CRT objects.
14. On the C# side: **`SafeHandle`, never raw `IntPtr`.** Raw pointers leak on exception; `SafeHandle` doesn't.

---

## 6. How the exported API should evolve

> **Export high-level *capabilities*, never individual module APIs.** This is the decision that determines whether you can still refactor the engine in 2034.

If you export `Frontend_Parse`, `Analysis_BuildCallGraph`, `Transform_GenerateStub`, then your ABI **is a mirror of your internal structure** — and your internal structure becomes frozen, because every refactor breaks the ABI. Ten years of that produces an engine nobody dares touch.

Instead, export a **small set of verb-like entry points with a `kind` discriminator and a versioned payload**:

```
Lifetime:    EngineCreate / EngineDestroy / ProjectOpen / ProjectClose
Work:        ParseProject(...)                    → model buffer + diagnostics
Query:       QueryModel(kind, params)             → result buffer
Analysis:    RunAnalysis(kind, params)            → result buffer + diagnostics
Generation:  Generate(kind, params)               → artifact buffer + diagnostics
Meta:        AbiVersion / Capabilities / LastError / FreeBuffer
```

**~12 exports. That is the whole surface, forever.**

Why this is the right shape:

- **New features need no new exports.** MISRA is `RunAnalysis(kind = MISRA)`. Metrics is `kind = Metrics`. Doc generation is `Generate(kind = Docs)`. Refactoring is `Generate(kind = Refactor)`. **Zero ABI change, zero new DLL, zero new C# interop code** — which is exactly the requirement you set.
- **Internals stay free.** You can restructure `Analysis` completely and the ABI never notices.
- **Graceful degradation** falls out of `Capabilities()`: an old C# UI against a new engine simply doesn't offer the kinds it doesn't know.

**The one risk** of a generic API is that it becomes stringly-typed mush. Prevent that: every `kind` has a **strongly-typed, versioned request/result schema**, and `Capabilities()` reports the schema version per kind. Generic *transport*, strict *schemas*.

---

## 7. Plugins

Separate the two, and be honest that they are different things:

| | Where it lives | Mechanism |
|---|---|---|
| **Engine extensibility** — analysis rules, layout strategies, emit dialects | **Inside the DLL** | **Compiled-in registries**, selected by **profile/config data** at runtime. Not DLL plugins. |
| **Product extensibility** — coverage providers, exporters, target launchers, AI providers | **C#** | Your existing `IPluginManager` (ADR-005). Unchanged. |

**Do not build a native plugin ABI now.** A second exported C ABI, for third-party native code, with its own 10-year compatibility burden, to solve a problem you do not yet have — that is the definition of a liability. **YAGNI.**

But **keep the door open at zero cost**: design layout strategies, emit dialects, and analysis rules as **internal registries with clean interfaces**. If, in year 7, a partner genuinely needs to ship a native rule pack, you expose that registry through the ABI *then* — without redesigning anything.

This also means the plugin story mostly lives in C#, which is exactly where plugin hosting is cheap and safe (load contexts, isolation, quarantine). Native stays closed, compiled, and fast.

---

## 8. Static Analysis (MISRA / AUTOSAR) integration

This fits with **no new project, no new export, and no ABI change** — and your frozen architecture already anticipated it:

1. New rules are **new source files + a namespace inside `Analysis`**, registered into a **rule registry**.
2. They are invoked through the existing `RunAnalysis(kind = MISRA | AUTOSAR | Metrics, params)`.
3. **Findings come back as `Diagnostic` records** — because ADR-008 already established that `Diagnostic` is the **only** error shape, and your `IReportGenerator` contract already reserves the `CDI-MISRA-*` code namespace. A MISRA violation *is* a diagnostic. It needs no new data type, no new pipe, and no new report section.

So: **MISRA support = new .cpp files in an existing library + KB rule data. Nothing else moves.** That is what a good architecture is supposed to feel like.

**One thing to do now:** many MISRA rules require **control-flow and dataflow**, not just syntax. Put the **CFG in `Model`** early (or at minimum reserve the design space). Adding it later is purely internal — no ABI impact — but retrofitting it into a Model that assumed a pure AST is painful.

---

## 9. Future compiler support (GCC, Clang, TASKING, IAR, Green Hills)

Split what a "new compiler" actually costs:

| Part of a compiler | Where it lives | Cost of adding a compiler |
|---|---|---|
| ABI, keywords, macros, pragmas, attributes, intrinsics, include search, flags | **KB JSON data** (`CompilerProfiles/<X>/*.json`) | **Data only. No rebuild.** |
| Layout rules | **KB data** (`layout_rules.json`), driving a **parameterised** layout strategy | **Data only**, for most compilers |
| Toolchain invocation (flags, exe, diagnostics parsing) | **C#** (`ICompilerAdapter`) | A C# plugin. **Engine untouched.** |
| Exotic layout algorithm (e.g. TASKING halfword packing) | **`Profile`** — a strategy class | A small C++ class + engine rebuild |
| Emit dialect (how to spell a stub) | **`Profile`** — a dialect descriptor | Mostly data; occasionally a small class |

**So for GCC, Clang, IAR, GHS: data + a C# adapter. The native engine is not rebuilt.** ADR-001 holds.

**Be honest about the one deviation:** a compiler with a genuinely bizarre record layout needs a strategy *class*, and therefore an engine rebuild. That is a conscious, acceptable trade — you own all the compilers you support, and a strategy is a few hundred lines. **Maximise the data-driven surface** (`layout_rules.json` already has `strategyParameters` for exactly this) so that "needs code" is the rare exception, not the rule.

---

## 10. Dependency diagram

```
                              ┌──────────────────────────────────────┐
                              │        C# — can_do_it (WinForms)      │
                              │   .NET FW 4.8 today → .NET 8/10 later │
                              └───────────────────┬──────────────────┘
                                                  │  (only this one project P/Invokes)
                              ┌───────────────────▼──────────────────┐
                              │     C# — CanDoIt.Engine.Interop       │
                              │     SafeHandles · flat C P/Invoke     │
                              └───────────────────┬──────────────────┘
                                     ~12 exports  │  extern "C" · POD · UTF-8
    ══════════════════════════════ ABI BOUNDARY ══╪══════════════════════════════
                              ┌───────────────────▼──────────────────┐
                              │        CanDoIt.Engine.dll (x64)       │
                              │                                       │
                              │   ┌─────────────────────────────┐    │
                              │   │           Abi               │    │  ← only lib that
                              │   │  (thin: catch, marshal)     │    │    knows the ABI
                              │   └──┬────────┬────────┬────────┘    │
                              │      │        │        │             │
                              │  ┌───▼───┐ ┌──▼─────┐ ┌▼─────────┐   │
                              │  │Frontend│ │Analysis│ │Transform │   │
                              │  └───┬───┘ └──┬─────┘ └┬─────────┘   │
                              │      │ writes │ reads  │ reads       │
                              │      └────┬───┴────────┘             │
                              │        ┌──▼──────┐                   │
                              │        │  Model  │  AST + semantic   │
                              │        │         │  model + graphs   │
                              │        └──┬──────┘                   │
                              │        ┌──▼──────┐                   │
                              │        │ Profile │  compiler = DATA  │
                              │        └──┬──────┘                   │
                              │        ┌──▼──────┐                   │
                              │        │  Core   │  ← depends on     │
                              │        └─────────┘     nothing       │
                              └───────────────────────────────────────┘

   Dependency rule: strictly downward. No cycles. Core depends on nothing.
   Enforced by a CI include-graph lint — NOT by the compiler.
```

**Stays in C# (deliberately):**
`IProjectScanner` · `ICompilerDetector` · `ICompilerProfileManager` (loads + validates KB) · `IPluginManager` · `IProjectKnowledgeModel` · `IDiagnosticService` · `ITestEnvironmentBuilder` · `ICompilerAdapter` · `ILinkerAdapter` · `ITestRunner` · `IReportGenerator` · `IAIProvider`

---

## 11. Visual Studio solution layout

```
CanDoIt.sln                       ← one solution, solution folders
│
├─ 📁 native/
│   ├─ Core                       static lib
│   ├─ Profile                    static lib
│   ├─ Model                      static lib
│   ├─ Frontend                   static lib
│   ├─ Analysis                   static lib
│   ├─ Transform                  static lib
│   ├─ Abi                        static lib
│   ├─ Engine                     ► DLL  (links the 7; exports Abi)
│   ├─ engine_cli                 ► EXE  (runs fixtures WITHOUT .NET)
│   └─ tests                      ► EXE  (native unit/golden tests)
│
├─ 📁 managed/
│   ├─ CanDoIt.Engine.Interop     ◄── THE ONLY C# PROJECT WITH DllImport
│   ├─ CanDoIt.Core               C# domain: DB, scanner, adapters, orchestration
│   └─ can_do_it                  existing WinForms app
│
└─ 📁 data/
    └─ CompilerProfiles/          KB JSON — data, versioned, not code
```

**Total: 10 C++ projects** (7 static libs + 1 DLL + 1 CLI + 1 test exe).

**Five rules that make this survive a decade:**

1. **Exactly one C# project may P/Invoke the engine** (`CanDoIt.Engine.Interop`). Enforce it with an architecture test — you already have that discipline.
   **This is your migration insurance:** when you move to .NET 8/10, the engine's blast radius is **one project**. Everything else is a normal WinForms port.
2. **`Directory.Build.props`** holds shared C++ settings (toolset, `/MT`, C++20, warnings-as-errors, `/permissive-`). Ten `.vcxproj` files **will** drift otherwise — this is not hypothetical, it is certain.
3. **A solution filter (`.slnf`) for native-only work.** Engine developers should not have to load WinForms to build the parser. Keeps one solution (no drift) while giving two experiences.
4. **`engine_cli` is not optional.** It lets your golden fixtures — cycle corpora, determinism double-runs, layout conformance — run in a **native, sub-second loop with no C# in the way**. It will be the most-used tool your engine team owns.
5. **The ABI header is a published contract.** It lives in its own folder, changes get an API review, and it is covered by the `static_assert` size/offset pins (§5.11).

---

## 12. What will hurt in 5–10 years

Ranked by how much pain, discounted by how cheap the prevention is *today*.

| # | Risk | Prevention (do it now) |
|---|---|---|
| **1** | **`Core` becomes a dumping ground.** Universal. Every long-lived C++ codebase has this scar. | The two-consumer rule, enforced in review. |
| **2** | **Static-lib boundaries rot** — everything `#include`s everything; the 7 libraries become 1. | **CI include-graph lint from day one.** Cheap now, impossible later. |
| **3** | **ABI ossification** — you exported module APIs, so now internals can never change. | **Capability-based ABI** (§6). This is the decision that buys you the next decade. |
| **4** | **Accidental ABI breaks** ship as memory corruption at a customer site. | **`static_assert` on `sizeof`/`offsetof` for every exported struct.** Turns a field-support nightmare into a compile error. |
| **5** | **Padding-byte nondeterminism** breaks D1 as an unreproducible flake. | Zero-init POD; hash fields, never raw bytes; never order by pointer. |
| **6** | **MSVC toolset upgrades** (every 2–3 yrs) break prebuilt third-party static libs. | **Build every third-party dep from source, or use header-only.** No prebuilt `.lib` binaries. |
| **7** | **CRT mismatch** — a dependency wants `/MD` and you chose `/MT`. | Decide `/MT`, enforce in `Directory.Build.props`, and vet dependencies against it. |
| **8** | **GC-collected callback delegate** → random native crash. Classic; it *will* reach production. | If you pass a progress callback, hold a strong managed reference for the call's lifetime. Or poll instead of calling back. |
| **9** | **Thread oversubscription** — native pool + .NET pool both size to core count. | **Native owns parallelism** (W6). Decide it once, write it down. |
| **10** | **Handle lifetime bugs** — C# leaks native memory or uses a freed handle. | `SafeHandle` everywhere. Never raw `IntPtr`. |
| **11** | **Three runtimes** (C#, C++, Python) for 10 years. | Decide Python's fate deliberately (W8). Do not let it grow by default. |
| **12** | **Release build times** balloon with LTCG across 7 libs. | Budget for it. Keep LTCG to Release; keep incremental Debug fast; be wary of unity builds (they hide ODR bugs). |
| **13** | **x64-only** becomes a limit if Windows-on-ARM matters. | The flat C ABI makes ARM64 just another configuration. Do not hard-code x64 assumptions (pointer size, alignment). |
| **14** | **No native determinism test** → D1 regressions discovered in CI months later. | Run the double-run hash diff in `engine_cli` **from the first commit**. |

---

## 13. What we are actually building (the reframing)

> **This is no longer a unit-testing tool with a parser bolted on. It is a language platform with unit testing as its first application.**

That is not a slogan — it is a structural fact, and it is visible in the dependency diagram. MISRA, AUTOSAR, code metrics, documentation generation, dependency visualisation, refactoring, coverage mapping, and the AI assistant are **all consumers of the same `Model`**. Not one of them is a feature bolted onto unit testing; every one of them is a *reader* of a shared program representation.

**Three consequences that follow, and that we accept:**

1. **`Model` is the product.** Its completeness and stability matter more than any single feature. Govern it like a public API even though it is internal — because in five years, six subsystems will depend on its shape.
2. **The AST must be lossless** (see the guarantee in §2.4). A trivia-free AST is adequate for a unit-test tool and fatal for a language platform. This is the one decision the reframing forces *immediately*.
3. **Features become `kind`s, not projects.** MISRA is `RunAnalysis(kind = MISRA)`. Docs are `Generate(kind = Docs)`. The capability-based ABI (§6) is what makes a language platform expressible through **~12 exports that never change**.

The strongest evidence the architecture is right: **every future capability on the roadmap lands as a new namespace inside an existing library and a new `kind` in an existing export.** No new DLL. No new ABI. No new Visual Studio project. That is what a platform looks like when it has been factored correctly.

---

## 14. Status: **FROZEN**

This architecture is **frozen** as of this review. Further architectural refinement now has **lower expected value than validating it against a real codebase.**

**Re-open it only when implementation exposes a concrete problem** — not for a hypothetical one. If a real problem appears, it gets an ADR, not a redesign.

**Build order** (fewest dependencies first — this is also the critical path):

```
1. Core        ← depends on nothing. Arenas, ids, diagnostics, traversal, determinism.
2. Profile     ← Core.        Compiler knowledge as data + layout strategies.
3. Model       ← Core+Profile. The program representation. THE long-term asset.
   ─────────────────────────────────────────────────────────────────────
4. Frontend    ← builds Model. Lossless AST. Where the perf targets live.
5. Abi         ← thin boundary. Enables the first end-to-end C# call.
6. Engine.dll  ← links them. First green P/Invoke.
   ─────────────────────────────────────────────────────────────────────
7. Analysis · 8. Generation   ← read Model. Parallelisable across teams.
9. engine_cli · 10. tests     ← stand these up EARLY, not last (see below).
```

**Two things to stand up on day one, not at the end:**
- **`engine_cli` + `tests`** — so the golden fixtures (cycle corpora, determinism double-run, layout conformance, **AST round-trip**) run natively in a sub-second loop with no C# in the way. These will be the most-used tools your engine team owns.
- **The CI include-graph lint** (W4) — the moment library #2 exists. It is trivial now and impossible to retrofit once the includes have tangled.

---

## Summary — the decision you asked for

**Create 10 C++ projects:**

| # | Project | Type | Owns |
|---|---|---|---|
| 1 | **Core** | static lib | arenas, ids, diagnostics, **graph traversal**, serialization, determinism utils |
| 2 | **Profile** | static lib | compiler knowledge **as data** + layout strategies |
| 3 | **Model** | static lib | AST + semantic model + call graph + CFG *(the swappable-parser seam)* |
| 4 | **Frontend** | static lib | preprocess → lex → parse → resolve → build Model |
| 5 | **Analysis** | static lib | call graph, deps, interface, metrics, **MISRA**, coverage mapping *(read-only)* |
| 6 | **Generation** | static lib | stub/driver/skeleton gen, **docs**, instrumentation *(emits source)*. Split `Transform` out later **if/when** refactoring becomes real — the capability ABI makes that free. |
| 7 | **Abi** | static lib | the exported C surface — **thin boundary, no logic** |
| 8 | **Engine** | **DLL** | links 1–7; exports ~12 capability functions |
| 9 | **engine_cli** | EXE | runs fixtures/determinism checks **without .NET** |
| 10 | **tests** | EXE | native unit + golden tests |

**And one C# project:** `CanDoIt.Engine.Interop` — the **only** place `DllImport` appears.

**Dropped from the proposal:** `Execution` (→ stays C#).
**Added:** `Model`, `Abi`.
**Renamed:** `Common`→`Core`, `Compiler`→`Profile`, `Transformation`→**`Generation`**.

**One guarantee added before the freeze:** `Frontend` produces a **lossless, round-trippable AST** (trivia + exact byte ranges + macro provenance). This is the single decision the "language platform" reframing forces immediately, and the only one that cannot be retrofitted (§2.4, §13).

---

**Status: FROZEN.** Build `Core` → `Profile` → `Model` and validate against a real codebase. Re-open only on a concrete implementation problem, and then with an ADR — not a redesign.
