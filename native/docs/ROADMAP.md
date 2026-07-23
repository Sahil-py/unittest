# CanDoIt Native Engine — Roadmap

**Status:** 🟢 **LIVING DOCUMENT.** Unlike the architecture, this is *meant* to change. Update it as reality lands.
**Purpose:** the single place an engineer looks to know **what to build next, and how we'll know it's done.**

> **The architecture is frozen. The plan is not.**
> `NativeEngineReview.md` and `ABI.md` answer *"what are we building and why."*
> **This document answers *"what am I doing this week, and what proves it works."***

---

## 0. How to read this

Every milestone has an **exit criterion** — a thing that either *is* true or *isn't*. No milestone is "done" because it feels done.

Milestones are **ordered by dependency, not dated.** Insert your own calendar; the sequence is what matters, because each one unblocks the next.

Each milestone also lists **the risk it retires**. That is the real reason for the ordering: we front-load the things that could invalidate the design, so that if we're wrong, we find out in week 2 rather than month 8.

**Effort:** S ≈ days · M ≈ 1–2 weeks · L ≈ 3–6 weeks · XL ≈ 2 months+. Assumes 1–2 engineers on the native side.

---

## 1. Milestones

### ✅ M0 — Skeleton & Gates `S` — **COMPLETE**
*The boring milestone that everything else depends on.*

> **Delivered.** 4 projects (Core `.lib` → Engine `.dll` → EngineCli `.exe`, NativeTests `.exe`), building clean in Debug **and** Release, x64, **zero warnings** (`/W4 /WX`).
> `Engine.dll` exports 4 ABI functions and auto-copies to the C# app's output.
> **All 4 CI gates green** (`native/ci/run_gates.bat`). **23/23 native tests pass.**
>
> Two bugs the build caught that review never would have:
> - `LanguageStandard` in a `PropertyGroup` **silently does nothing** — it is `ClCompile` item metadata. C++20 was not being applied.
> - `$(ProjectName)` is **empty** in `Directory.Build.props` (defined too late in the import order), so all four projects shared one `obj/` dir. `$(MSBuildProjectName)` works.
>
> Both are now commented in `Directory.Build.props` so nobody reintroduces them. *This is why M0 exists: these are free to fix now and maddening to diagnose inside a 5,000-line parser.*

**Build**
- 4 projects: `Core` (lib), `Engine` (DLL), `tests` (exe), `engine_cli` (exe). x64 only.
- `Directory.Build.props` — C++20, `/MT`, `/permissive-`, warnings-as-errors, output paths.
- `native/include/candoit_abi.h` — implements `ABI.md`. C99-clean.
- Post-build copy: `Engine.dll` → `can_do_it\bin\$(Configuration)\`.

**CI gates installed now** *(all four are trivial today and impossible to retrofit later)*
- ✅ **ABI header compiles as C99** — the mechanical proof that no C++ leaked into the boundary.
- ✅ **`static_assert` pins** on every exported struct's `sizeof`/`offsetof`.
- ✅ **Include-graph lint** — validates every `#include` against the frozen dependency edges.
- ✅ **Determinism double-run** — run twice, hash outputs, require byte-identical. *(Trivially green now. That is the point: it stays green.)*

> **Exit:** solution builds clean, all four gates green, `Engine.dll` lands in the app's output folder.
> **Retires:** build/toolchain risk. Nothing here is interesting — that's why it must be over with fast.

---

### ✅ M1 — First green P/Invoke `S` 🎯 — **COMPLETE**
*The single most important early milestone. Everything downstream assumes this works.*

> **Delivered.** `CanDoIt.Engine.Interop` — the **only** project in the product with `DllImport` — multi-targets **`net48;net8.0` from one source**, and the boundary is proven on **both runtimes**:
>
> ```
> .NET Framework 4.8 -> Engine.dll   ABI 1.0, engine created + disposed   exit 0
> .NET 8             -> Engine.dll   ABI 1.0, engine created + disposed   exit 0
> can_do_it (net48)  -> builds clean, 0 errors, calls EngineStartupCheck.Run()
> ```
>
> **All interop risk is now retired:** x64/bitness, `Cdecl` calling convention, 16-byte struct marshalling, `SafeHandle` → `cdi_engine_shutdown`, native-string marshalling, and the DLL-copy step.
>
> **The migration insurance is real, not theoretical:** the same interop assembly already runs on .NET 8. On the day the UI migrates, the engine binding needs **no work at all**.
>
> Three deliberate hardening choices, each preventing a genuine production bug:
> - **`cdi_status_message` returns `IntPtr`, not `string`.** Declared as `string`, the CLR marshaller would `CoTaskMemFree` a buffer it does not own — heap corruption that surfaces somewhere else entirely.
> - **`SetTargetFramework=net48`** on the ProjectReference. A legacy csproj cannot negotiate a TFM against a multi-targeted SDK project; without it MSBuild silently picks net8.0 into a net48 app, which fails at **runtime**.
> - **`EngineStartupCheck` is non-fatal.** A missing/stale/wrong-bitness engine must never stop the app starting — CAN/DBC/calibration do not depend on it.

**Build**
- `Engine` exports `cdi_abi_version()` and `cdi_last_error()`.
- `CanDoIt.Engine.Interop` (C# class library, `net48;net8.0`) — the **only** project with `DllImport`.
- `can_do_it` calls it once at startup and logs the version.

**Exit:** **the WinForms app calls into the native DLL and gets the right answer back.**

**Retires — and this is why it's this early:** x64/bitness, calling convention, `SafeHandle` plumbing, the DLL-copy step, and the `net48`↔`net8` multi-target story. **Every nasty interop bug lives here** (`BadImageFormatException`, stack corruption, CRT mismatch) — and they are trivial to fix in a 20-line DLL, and *brutal* to diagnose inside a 5,000-line parser.

---

### ✅ M2A — `Core` foundation `M` — **COMPLETE**
*The vocabulary. Dependency-free, and the words everything else speaks.*

**Built:** `Status` · `Expected<T,E>` / `Result<T>` · `SourceLocation` / `SourceSpan` · **versioned `Hash`** · **locale-invariant UTF-8** · **`Diagnostic` + `DiagnosticSink`** (ADR-008) · `Cancellation`.

> **Delivered.** **110/110 tests pass**, Debug **and** Release, `/W4 /WX`, all 4 CI gates green.
>
> **Three determinism traps closed before anything could inherit them:**
> - **Padding-byte hashing.** `Diagnostic::stable_hash()` hashes **fields explicitly** — never raw struct bytes. Hashing a struct's bytes folds in uninitialised alignment padding, so the hash differs run to run. It fails one run in twenty, on one machine, and can burn weeks. The API deliberately offers no "hash this struct" overload.
> - **The locale trap.** No `<cctype>` anywhere. In a Turkish locale `::tolower('I')` is the *dotless* ı — so keyword matching silently breaks on that machine only. `utf8::` provides locale-invariant primitives, and they're also faster.
> - **Insertion-order output.** `DiagnosticSink::sorted()` imposes a *total* order (file, byte, code, severity, message). Two sinks fed the same diagnostics in **different orders produce identical content hashes** — there's a test asserting exactly that.
>
> **AR-14 retired for free.** The hash algorithm is now **explicitly versioned** and the version is folded into the seed. Changing the algorithm re-keys every id and invalidates every cached artifact — so it *must* be a visible, deliberate act. In v1.0 it was an unversioned, implicit dependency.
>
> **UTF-8 is strict:** rejects overlong encodings, surrogates, and truncated sequences. A permissive decoder lets two *different* byte sequences decode to the same text — which silently breaks content-addressed caching and is a classic security bypass.

### ✅ M2B — `Core` machinery `M` — **COMPLETE**
*Depended on M2A. Nothing in M2A depended on it — which is what forced the split.*

**Built:** **Arena allocator** · **`EntityId`** · **graph traversal** (ADR-011, T1–T6).

> **Delivered.** **2193/2193 tests pass**, Debug **and** Release, `/W4 /WX`, all CI gates green.
>
> **🔒 THE CYCLE CORPUS PASSES — ADR-011 is now enforced, not merely asserted:**
>
> | Case | Real-world source |
> |---|---|
> | direct recursion | `void f(){ f(); }` |
> | **mutual recursion** | `void a(){b();} void b(){a();}` — **the AR-08 scenario** |
> | self-referential struct | `struct node { struct node* next; }` |
> | mutually-recursive structs | `struct A{B* b;}; struct B{A* a;};` |
> | mutually-including headers | legal behind include guards |
> | 4-node loop | `a→b→c→d→a` |
> | **100,000-node chain** | **does NOT stack-overflow** |
>
> **The 100k-chain test is the one that matters most.** A visited set stops *cycles* but not *depth* — and Statement/Expression trees are acyclic yet unbounded. A recursive walker survives every cycle test above and then **dies on this one**. Only T1 (visited set) + T3 (iterative) together close both failure modes.
>
> **A DAG is not reported as a cycle.** A cycle is an edge to a node still *on the current path* — not merely a re-visit. Conflating them flags every ordinary diamond, which trains users to ignore the warning.
>
> **Truncation is honest.** Depth/node/cancel all *report* (`completed()` is false); they never silently return a partial graph. A silently-truncated call graph produces a silently-incomplete stub set — and then a test that passes for the wrong reason.
>
> **Determinism (T5) is proven, not assumed:** a test feeds successors in *deliberately reversed* order and asserts an identical visit sequence. Without the sort, an `unordered_map`-backed successor function would produce different output every run.
>
> **Arena:** `create<T>()` `static_assert`s trivially-destructible — the arena never runs destructors, so a type needing one is rejected *at the point of the mistake* rather than leaking in production.
>
> **`EntityId`:** two-level identity. Compact `(kind, hash64)` internally (one integer compare, zero allocation); the canonical IDM string (`fn:src/util.c/checksum#a1b2…`) composed **on demand** at the boundary. Hashing is length-prefixed, so `{scope:"ab", name:"c"}` and `{scope:"a", name:"bc"}` cannot collide into one id.

---

**`Core` is complete.** Next: **M3 `Profile`** — the highest-consequence correctness milestone (layout strategies; a wrong struct offset fails *silently* on target).

---

### 🔲 M3 — `Profile` `M`
**Build:** in-memory `CompilerProfile` (deserialised from the blob C# hands over at `EngineCreate`) · ABI model · **layout strategies**: `StandardCLayout` + `TriCoreRecordLayout` (halfword/word packing, `__sfrbit*` widths — all from `layout_rules.json`) · keyword/pragma/attribute/intrinsic tables.

**Exit:** **layout conformance suite** — for the TASKING KB, computed struct offsets match the documented rules. Mixed bit-fields, packed structs, `__packed__`, the halfword-packing case.

**Retires:** **ADR-010**. If layout is wrong, every generated test compares the wrong bytes on target — and it fails *silently*. This is the highest-consequence correctness milestone in the whole plan.

---

### 🔲 M4 — `Model` `L`
**Build:** AST (**lossless** — trivia, exact byte ranges, macro provenance) · symbols · interned types · functions/variables/statements/expressions · call graph · references · **CFG** (reserve it now; MISRA will need it).

**Exit:** `Model` can be built by hand in a test and traversed. Interning is deterministic under concurrency.

**Retires:** the lossless-AST decision (§2.4 of the review) and **AR-05** (interning races) — solved *inside* C++, where it's tractable.

> **`Model` is the product.** Six subsystems will read it for a decade. Design it like a public API even though it's internal.

---

### 🔲 M5 — `Frontend`: Preprocessor + Lexer `L`
**Build:** include resolution (profile-driven order) · macro expansion · predefined macro seeding · lexer with profile-driven extension-keyword classification.

**New CI gate:** ✅ **AST round-trip — parse → unparse → byte-identical.** *(Cheap to keep green from now. Unachievable if bolted on in year 3.)*

**Exit:** preprocesses + lexes a real TASKING file (with its SFR header storm). **First real perf number** — target >10 MB/s/core.
**Retires:** the perf hypothesis. *If C++ isn't materially faster than C# here, we should know now, not after 6 more months.*

---

### 🔲 M6 — `Frontend`: Parser + Semantic Resolver `XL` 🎯
**Build:** C parser → lossless AST · semantic resolution · type interning · **layout via `ILayoutStrategy`** (never computed here) · lowering → `Model`.

**Exit:** **a real TASKING translation unit parses end-to-end** and produces symbols, types with correct offsets, a call graph, and references. Zero compiler names in the parser (architecture test).

**Retires:** ADR-002 (compiler-blind parser) and ADR-010 (resolver computes no layout) — **proven, not asserted.**

---

### 🔲 M7 — `Analysis`: call graph + interface `M`
**Build:** call-graph slice (bounded, cycle-safe) · dependency classification · interface analysis (inputs/outputs) · coverage probe→statement mapping.
**Exit:** select a UUT → get its interface + classified dependency set. **Terminates on recursive code.**
**Retires:** AR-08 at the consumer level.

---

### 🔲 M8 — `Generation`: stubs + driver `L`
**Build:** stub generation (incl. intrinsic emulation from KB `replacementStrategy`) · driver generation (data-parameterised — **adding a test case must not regenerate**) · skeleton generation.
**Exit:** a UUT with all dependencies stubbed **generates a compilable harness.**

---

### 🔲 M9 — End-to-end `M` 🎯🎯
**Build:** C# side wires it up — `ITestEnvironmentBuilder` compiles (via TASKING adapter), `ITestRunner` runs on host.

> ## **Exit: THE FIRST GREEN UNIT TEST.**
> A real TASKING function is parsed, stubbed, driven, built, executed, and produces a correct verdict.
>
> **This is the milestone the product exists for.** Everything before it is scaffolding.

**New CI gate:** ✅ **old C# consumer vs new engine** — backward compat becomes an *executable proof*, not a promise.

---

## 2. Post-v1 — and why each is nearly free

The payoff for the architecture. **Every one of these is a new `kind` + new `.cpp` files in an existing library.** No new DLL. No new ABI. No new VS project.

| Feature | Ships as | Cost |
|---|---|---|
| **Coverage** | `Generation` (instrument) + `Analysis` (map) | M |
| **Code metrics** | `RunAnalysis(kind = Metrics)` | S |
| **MISRA** | `RunAnalysis(kind = MISRA)` + rule registry + **CFG** | L *(rules are incremental — ship 20, then 200)* |
| **AUTOSAR** | `RunAnalysis(kind = AUTOSAR)` | M |
| **Dependency graph** | `QueryModel(kind = DepGraph)` | S |
| **Documentation gen** | `Generate(kind = Docs)` — **needs the lossless AST** | M |
| **Refactoring** | `Generate(kind = Refactor)` — **needs the lossless AST**; split `Transform` out then | L |
| **C++ language support** | swap/extend `Frontend` — **`Model` consumers untouched** | XL |
| **AI assistant** | C# side. Reads model + coverage. **Zero engine change.** | M |

> If any of these turns out to need a new export or a new DLL, **the architecture failed** and we should say so out loud.

---

## 3. Scope guards — what we are deliberately NOT building

Written down so it doesn't get built by accident:

- ❌ **No native plugin ABI.** A second exported C ABI with its own 10-year compat burden, for a problem we don't have. Internal registries only. (Review §7)
- ❌ **No `Execution` in native.** Build/link/run stays C#. (Review W2)
- ❌ **No per-entity handles.** `EntityId` + buffers. (ABI.md §8)
- ❌ **No toolchain invocation in the engine.** `Profile` never spawns a process, never sees a flag. (Review W3)
- ❌ **No C++ language support in v1.** The `Model` seam makes it possible later; don't pay for it now.
- ❌ **No MISRA before M9.** Reserve the CFG; write zero rules until the core product works.
- ❌ **No `.NET 8` migration yet.** Blocked on the ASAM XIL unknown (§5). The flat C ABI means the engine doesn't care.

---

## 4. Deferred risks — with **triggers**, not vague "later"

A deferred risk with no trigger is a forgotten risk. Each one below has a **condition that forces the conversation**.

| Risk | Trigger that forces action | Owner |
|---|---|---|
| **AR-01** Retention/GC — unbounded DB growth | Project DB exceeds **5 GB**, or a CI agent hits disk pressure | C# / storage |
| **AR-02** Coverage storage explodes | A suite exceeds **~1k cases × 10k statements** | Coverage |
| **AR-05** Interning races | **M4.** Solved natively — do not defer past `Model`. | Native |
| **AR-06** Cross-process DB concurrency | IDE + CI write the same project concurrently | C# / storage |
| **AR-10** Float canonicalisation | The **first float** reaches a result buffer or a content hash | Native |
| **AR-16** Toolchain timeouts | **M9** — the first time a real compiler is spawned | C# |
| **AR-19** Concurrent tool temp/env collisions | First **parallel** build shard | C# |
| **AR-22** Instrumentation `#line` fidelity | First **source-instrumented** coverage run | Native |
| **AR-24** Intrinsic emulation fidelity (host ≠ target) | First test that **passes on host, fails on hardware** | Native + QA |

> ⚠️ **AR-24 is the one that will embarrass us.** A saturating multiply emulated as wrapping gives a green host suite and a red board — and it is exactly the class of bug customers buy this tool to catch. Build the differential harness *before* anyone trusts a host result.

---

## 5. Open decisions — needed soon, cheap now, expensive later

| # | Decision | Needed by | Why it can't drift |
|---|---|---|---|
| **1** | **Test framework** — tiny header-only harness vs Catch2/GoogleTest | **M0** | Cheaper to decide before 50 tests exist than after. *(Default: header-only, zero setup.)* |
| **2** | **Python's fate** — retire, freeze, or grow? | Within ~3 months | Three runtimes for 10 years is a real cost. Let it be a **decision**, not a drift. (Review W8) |
| **3** | **ASAM XIL on .NET 8** — does the vendor ship it? | Before any migration planning | **One email.** It is the single unknown gating the entire .NET migration. Ask now; the answer takes weeks to arrive. |
| **4** | **ARM64** — do we care about Windows-on-ARM? | Before M6 | The flat C ABI makes it just another config — *if* we never assume pointer size/alignment. |

---

## 6. The four gates that must never go red

From `AcceptanceCriteria.md` Part C. These aren't module bugs — a failure here is a **breach of the architecture**.

| | Gate | Live from |
|---|---|---|
| 1️⃣ | **Determinism** — run twice ⇒ byte-identical | **M0** |
| 2️⃣ | **Graph safety** — recursion/cycles never hang or overflow | **M2** |
| 3️⃣ | **AI-optional** — uninstall AI ⇒ everything still works, byte-identical | M9 |
| 4️⃣ | **Compiler-independent** — **add GCC ⇒ zero core change** | post-M9 |

> **Gate 4 is the real exam.** M9 proves the product works. **Gate 4 proves the architecture was worth building.** If adding GCC needs a single core change, ADR-001/002/010 have failed — and it is enormously better to learn that at compiler #2 than at compiler #5.

---

## 7. Right now

```
▶ M0  Create the 4 projects · Directory.Build.props · candoit_abi.h · 4 CI gates
  M1  First green P/Invoke   ← retires ALL interop risk. Do not skip. Do not defer.
  M2  Core
```

**Blocking on the user:** create `native/CanDoIt.Native.sln` + the 4 projects (x64, Empty Project, config types per `NativeEngineReview.md`).
**Blocking on a decision:** test framework (Open Decision #1).

---

*Living document. Update the checkboxes, move the triggers, add what reality teaches. The architecture is frozen; this is not.*
