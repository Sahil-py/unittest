# CanDoIt Engine — ABI Contract

**Status:** Governing contract. **`candoit_abi.h` implements this document; it does not define policy.**
**Scope:** the boundary between `CanDoIt.Engine.dll` (native C++) and every consumer (C# today; anything else later).
**Horizon:** this contract is intended to hold for **10 years**, across .NET Framework 4.8 → .NET 8 → .NET 10 → whatever replaces WinForms.
**Binds to:** Architecture v1.1 · IDM v1.1 · `NativeEngineReview.md` (frozen, incl. Amendment A-1).

---

## 0. The prime directive

> **The ABI is a contract, not a view of our internals.**

Everything inside the DLL is free to change forever. Everything on this boundary is frozen forever. Those two sentences are the entire philosophy, and every rule below follows from them.

A corollary that must be stated because it will be tested: **when internal convenience and ABI stability conflict, ABI stability wins.** Always. There is no engineering emergency that justifies breaking this boundary, because breaking it breaks every deployed customer.

---

## 1. What may cross the boundary

**Permitted — exhaustively:**
- Fixed-width primitives: `int8_t`, `uint8_t`, `int16_t`, `uint16_t`, `int32_t`, `uint32_t`, `int64_t`, `uint64_t`, `float`, `double`
- POD structs composed only of the above (§6)
- Opaque handles (§8)
- `const char*` + explicit length (UTF-8) (§7)
- Function pointers with C linkage (callbacks — §11)
- Raw byte buffers (`const uint8_t*` + length)

**Forbidden — absolutely, with no exception:**
- ❌ C++ classes, references, templates, `virtual`, inheritance
- ❌ **Any STL type**: `std::string`, `std::vector`, `std::map`, `std::unique_ptr`, `std::optional`, …
- ❌ **C++ exceptions** — none may escape an export (§10)
- ❌ `bool` (size is implementation-defined) — use `int32_t`, `0` = false, `1` = true
- ❌ `long` (4 bytes on Windows LLP64, 8 on Linux LP64)
- ❌ `size_t` / `ptrdiff_t` (size varies by architecture) — use `uint64_t` / `int64_t`
- ❌ `wchar_t` (2 bytes Windows, 4 bytes Linux)
- ❌ Enums without an explicit fixed underlying type
- ❌ Bit-fields (layout is implementation-defined)
- ❌ Unions (unless explicitly versioned and pinned)
- ❌ Pointers *inside* returned buffers (§9 — use offsets)
- ❌ Anything whose size or layout depends on the compiler, its version, or its flags

**The mechanical proof:** `candoit_abi.h` **must compile as C99** with no C++ compiler involved. This is enforced in CI. If it compiles as C, no C++ has leaked. It is impossible to accidentally smuggle a `std::string` past a C compiler.

---

## 2. ABI versioning strategy

### Two numbers, one rule

```
CDI_ABI_VERSION_MAJOR   — breaking. Incompatible. Ideally never incremented.
CDI_ABI_VERSION_MINOR   — additive. Always backward compatible.
```

`cdi_abi_version()` returns them packed: `(major << 16) | minor`.

### The compatibility rule (the only one that matters)

A consumer built against `major.minor` may load an engine reporting `M.m` **iff**:

```
M == major   AND   m >= minor
```

- **Same major, newer minor** → ✅ safe. The engine has only *added* things the consumer doesn't know about.
- **Same major, older minor** → ❌ refuse. The consumer may call something that doesn't exist.
- **Different major** → ❌ refuse, loudly, with a clear message naming both versions.

### What forces a MAJOR bump

Exactly these. Nothing else:
- Removing or renaming an export
- Changing an existing export's signature or semantics
- Reordering, resizing, or repurposing a field in an existing struct
- Removing or renumbering an enum value
- Changing the calling convention, string encoding, or memory-ownership rules

### What is a MINOR bump (the intended path, forever)

- Adding a **new export**
- **Appending** a field to an existing struct (guarded by `size` — §6)
- Adding a **new enum value** (append only, never renumber)
- Adding a **new `kind`** to `RunAnalysis` / `Generate` / `QueryModel` (§4)

> **The design goal is that MAJOR is never incremented.** Every foreseeable capability — MISRA, AUTOSAR, metrics, docs, refactoring, coverage, AI — lands as a **new `kind`**, which is a MINOR bump. If we find ourselves reaching for a MAJOR, that is a signal we designed the wrong shape, not that we need a new version.

### Capability negotiation

Version numbers say *"which contract"*. Capabilities say *"which features"*. Both are required.

`cdi_capabilities()` returns the supported `kind`s and each one's **schema version**. This lets a consumer **degrade gracefully** rather than crash: an older C# UI against a newer engine simply doesn't offer the kinds it doesn't recognise, and a newer UI against an older engine disables features that aren't there.

*(This mirrors the capability negotiation in `IPluginManager` — same idea, same reason.)*

---

## 3. Calling convention

```c
#define CDI_CALL __cdecl
```

Every export is declared `extern "C"` + `CDI_CALL`.
Every callback function pointer is declared `CDI_CALL`.
C# declares **`CallingConvention.Cdecl`** on every `DllImport`.

### Why be explicit when x64 has only one convention?

On **x64 Windows there is exactly one calling convention** — `__cdecl`, `__stdcall`, and `__fastcall` all collapse to the same thing and the keywords are ignored. So today this is a no-op.

We declare it anyway, for three reasons:

1. **C#'s default is wrong.** `DllImport`'s default is `CallingConvention.Winapi`, which is **`StdCall`** on Windows. On x64 it happens not to matter — which means the bug lies dormant.
2. **It stops being a no-op the moment the architecture changes.** If x86 ever appears, `Cdecl`-vs-`StdCall` mismatch corrupts the stack — a crash that manifests *far* from its cause.
3. Being explicit costs one `#define` and removes an entire class of future confusion.

**ARM64:** also a single convention. The flat C ABI makes ARM64 just another build configuration — provided we never assume pointer size or alignment (§6).

---

## 4. The export surface

**~12 exports. That is the whole surface, forever.**

```
Meta        cdi_abi_version()          cdi_capabilities()
            cdi_last_error()           cdi_buffer_free()

Lifetime    cdi_engine_create()        cdi_engine_destroy()
            cdi_project_open()         cdi_project_close()

Work        cdi_parse_project()        → model buffer + diagnostics
Query       cdi_query_model(kind, …)   → result buffer
Analysis    cdi_run_analysis(kind, …)  → result buffer + diagnostics
Generation  cdi_generate(kind, …)      → artifact buffer + diagnostics
```

### The `kind` discriminator — the single most important design decision here

New capabilities are **new `kind` values**, never new exports.

| Future feature | How it ships |
|---|---|
| MISRA | `cdi_run_analysis(kind = CDI_ANALYSIS_MISRA)` |
| AUTOSAR | `cdi_run_analysis(kind = CDI_ANALYSIS_AUTOSAR)` |
| Code metrics | `cdi_run_analysis(kind = CDI_ANALYSIS_METRICS)` |
| Dependency graph | `cdi_query_model(kind = CDI_QUERY_DEPGRAPH)` |
| Documentation | `cdi_generate(kind = CDI_GENERATE_DOCS)` |
| Refactoring | `cdi_generate(kind = CDI_GENERATE_REFACTOR)` |

**Every one of these is a MINOR bump. Zero new exports. Zero new DLLs. Zero new C# interop code.**

### The risk, and the guard

A generic API can rot into stringly-typed mush. It will not, because:
- every `kind` has a **strongly-typed, versioned request/result schema**;
- `cdi_capabilities()` reports the **schema version per kind**;
- an unknown `kind` returns `CDI_STATUS_UNSUPPORTED_KIND` — never a guess, never a silent no-op.

**Generic transport. Strict schemas.**

---

## 5. Memory ownership

### The one rule

> **Native allocates → native frees. The CRT boundary is never crossed.**

This is what makes `/MT` (static CRT) safe: because no allocation ever crosses the boundary, there is no allocator to mismatch.

| Direction | Owner | Freed by |
|---|---|---|
| **Input** buffers/strings (C# → engine) | **Caller** | Caller, after the call returns |
| **Output** buffers (engine → C#) | **Engine** | **`cdi_buffer_free()`** — always |
| Handles | Engine | The matching `*_destroy` / `*_close` |

### Binding guarantees

1. **The engine never retains an input pointer past the call.** If it needs the data, it copies it. This means C# may free/move/GC input buffers the instant the call returns — no pinning beyond the call, no lifetime coupling.
2. **Every function that returns a pointer documents its free function.** There is exactly one: `cdi_buffer_free()`.
3. `cdi_buffer_free(NULL)` is a **no-op**, not an error. Double-free is UB but is detected in debug builds via a magic value.
4. **The engine never frees anything the caller allocated.** Ever.
5. Output buffers are **immutable** to the caller. The engine will not mutate a buffer it has handed out.

### On the C# side (non-negotiable)

**Use `SafeHandle`. Never a raw `IntPtr`.**

A raw `IntPtr` leaks native memory the moment an exception unwinds past it — and it *will*, eventually, in a UI event handler. `SafeHandle` has a finaliser and is honoured by the CLR during unwind and shutdown. This is the difference between a native memory leak that takes a year to diagnose and one that cannot happen.

---

## 6. Struct layout & binary compatibility guarantees

### Alignment: natural, never packed

**No `#pragma pack`.** We use **natural alignment** with explicitly-declared padding fields.

Why: packed structs cause misaligned access, which is a performance penalty on x64 and a **fault** on some ARM configurations. Explicit padding costs a few bytes and is portable, predictable, and inspectable.

### The four structural rules

1. **Size-prefixed structs.** Every exported struct's **first field** is `uint32_t size`. The caller sets it to `sizeof(TheStruct)`; the callee checks it before touching any field beyond that offset.

   This is the Win32 pattern. It has survived thirty years. It means **fields can be appended forever** without breaking a single deployed binary: an old caller passes a small `size`, and the engine simply doesn't read the new fields.

2. **Append only.** New fields go at the **end**, guarded by `size`. Never reorder. Never resize. Never repurpose. Never remove.

3. **Explicit padding.** Declare padding fields (`uint32_t _reserved0;`) rather than letting the compiler insert invisible bytes. What is invisible cannot be reasoned about — and *cannot be zeroed*, which matters enormously (§12).

4. **Enums are `int32_t`, always.** Every enum reserves `Unknown = 0`, is **append-only**, and is **never renumbered**. An unrecognised value must be handled as `Unknown`, never as an error and never as a crash.

### The pin — the highest-value test we will write

For **every** exported struct, in a header compiled by CI:

```
static_assert(sizeof(cdi_xxx) == N,            "ABI BREAK: size changed");
static_assert(offsetof(cdi_xxx, field) == M,   "ABI BREAK: layout changed");
```

**This converts an accidental ABI break from a memory-corruption bug at a customer site into a compile error in the pull request.** There is no cheaper insurance anywhere in this system. Write these pins the same day the struct is born.

---

## 7. String encoding

> **UTF-8. `const char*` + explicit `int32_t` length. Always. No exceptions.**

| Rule | Reason |
|---|---|
| **UTF-8**, never UTF-16, never ANSI | Locale-independent, deterministic, and identical on every platform |
| **Never `wchar_t`** | 2 bytes on Windows, 4 on Linux — an ABI break waiting for a port |
| **Explicit length**, never NUL-scanning | Avoids `strlen` in hot paths; permits embedded NULs; makes buffer bounds explicit |
| NUL-terminated **as well**, where cheap | Convenience for debugging/logging — but **length is authoritative** |
| Strings inside result buffers are **offsets**, not pointers | See §9. This is essential and non-obvious. |

**C# side:** marshal with `Encoding.UTF8` explicitly. Do **not** use `CharSet.Auto` or `CharSet.Unicode` — they will silently do the wrong thing.

---

## 8. Handle lifetime

### The rule that governs everything

> **Handles are for *lifetimes*. Buffers are for *data*. `EntityId` is for *identity*.**

### What is a handle

```c
typedef struct cdi_engine_s*  cdi_engine;    /* opaque */
typedef struct cdi_project_s* cdi_project;   /* opaque */
```

Fully opaque. The struct is **never defined** in the public header. C# sees an `IntPtr` wrapped in a `SafeHandle` and cannot inspect, arithmetic on, or fabricate one.

### What is **NOT** a handle — and why this matters more than anything else here

❌ **`FunctionHandle`, `TypeHandle`, `SymbolHandle` — these must never exist.**

Three reasons, each independently fatal:

1. **Performance.** A per-entity handle invites `GetName(h)`, `GetParamCount(h)`, `GetParam(h, i)`. On a 100k-function project that is **millions of managed↔native transitions**. You would have built a native engine and then throttled it through a straw.
2. **A second identity system.** The IDM already defines identity: **`EntityId`**. Two identity systems drift, and reconciling them becomes a permanent tax.
3. **Dangling.** ADR-006 makes records **immutable per revision**. A re-parse supersedes the revision — and every entity handle C# is holding instantly points at nothing.

**Instead:** bulk model data crosses **once**, as a flat buffer. C# addresses entities by **`EntityId`**, exactly as the IDM already specifies.

### Handle rules

1. Every `create`/`open` has exactly one matching `destroy`/`close`.
2. `destroy(NULL)` is a **no-op**.
3. Use-after-destroy is UB, but debug builds carry a magic + generation counter and will assert loudly rather than corrupt silently.
4. Handles are **not thread-affine.** They may be used from any thread (§11).
5. A `cdi_project` does **not** keep its `cdi_engine` alive. Destroying an engine with open projects is a **usage error**, detected and reported — not silently tolerated.

---

## 9. Result buffers — offsets, never pointers

**This rule is subtle, non-obvious, and load-bearing.**

A result buffer is a **single contiguous allocation** containing a header, an array of POD records, and a string pool.

> **Every internal reference within a buffer is a `uint32_t` byte offset from the start of the buffer — never a pointer.**

### Why

If a buffer contained absolute pointers, then the instant C# **copies** it (into a managed array, a memory-mapped cache, a file, across a process boundary), every pointer inside becomes garbage pointing at the old address. The bug would be silent, intermittent, and catastrophic.

With offsets, a buffer is **position-independent**: freely copyable, cacheable, memory-mappable, serialisable to disk, and shippable across a process boundary — with **zero fixups**.

It also directly serves determinism (§12): a buffer full of addresses could never be byte-identical between two runs. A buffer full of offsets **is**.

**Consequence:** result buffers are stable, hashable artifacts. This is what lets content-addressed caching work at all.

---

## 10. Error handling

### Two entirely different things — never conflate them

| | Meaning | Mechanism |
|---|---|---|
| **Status code** | *"The call failed."* | `cdi_status` return value |
| **`Diagnostic`** | *"The user's code has a problem."* | **Data**, inside the result buffer |

A MISRA violation, a parse error, an unresolved include — **these are not ABI failures.** The call **succeeded**; it successfully found problems. They come back as `Diagnostic` records (ADR-008 — the one and only error shape), inside the result buffer, exactly as the IDM specifies.

`cdi_status` is reserved for *the ABI itself* failing: a bad handle, an unsupported `kind`, out of memory, an internal error.

Getting this distinction wrong is how tools end up unable to report 500 MISRA findings because they modelled findings as errors.

### The exception firewall

> **No C++ exception may ever cross the boundary.**

Every export is wrapped in `catch (...)`. An escaping exception unwinding into managed code is **undefined behaviour** and will corrupt the process in ways that are essentially undebuggable.

```
success            → CDI_STATUS_OK (0)
known failure      → a specific CDI_STATUS_* code
unknown exception  → CDI_STATUS_INTERNAL_ERROR  (never propagate, never crash)
```

### `cdi_last_error()`

Returns a human-readable UTF-8 message for the **calling thread's** most recent failure. **Thread-local** — so a failure on one worker thread cannot be misreported on another. Diagnostic detail for humans; never parsed by code.

---

## 11. Threading

### The engine owns parallelism

`cdi_parse_project()` **internally** parallelises across translation units using the engine's own thread pool.

C# does **not** call the engine per-TU from a `Parallel.ForEach`. That would produce: N P/Invoke transitions, thread-pool oversubscription (native pool + .NET pool each sizing to core count = 2× cores), and — worst — it would put **type interning** (shared mutable state across TUs, deferred risk **AR-05**) on the *managed* side of the boundary, where a race silently produces duplicate type ids and **breaks determinism D1**.

Keeping parallelism native turns AR-05 from a cross-language problem into a local C++ problem, where it can actually be solved.

### Thread-safety guarantees

- All ABI functions are **thread-safe** unless explicitly documented otherwise.
- A handle may be used from any thread, and from multiple threads concurrently.
- `cdi_last_error()` is **thread-local**.
- Result buffers are immutable once returned → safe to read from any number of threads.

### Callbacks (progress reporting)

If a callback is used, it **must**:
- be `CDI_CALL` (C linkage);
- **never** throw or propagate a managed exception into native code;
- be re-entrant and thread-safe (it may be invoked from a worker thread);
- return quickly — it must not block the engine's pool.

> ⚠️ **The classic bug, stated so it never happens:** the C# delegate passed to native **must be kept alive by a strong managed reference for the entire duration of the call.** If it is only referenced by the `DllImport` argument, the GC is free to collect it mid-call, and native then calls into freed memory. The crash appears random, is timing-dependent, and reaches production. Hold a field-level reference, or **prefer polling over callbacks** and sidestep the class of bug entirely.

---

## 12. Determinism (invariant D1) at the boundary

D1 — *identical inputs produce byte-identical outputs* — is the foundation for caching, CI gating, and certification evidence. The ABI must not be the thing that breaks it.

| Rule | The failure it prevents |
|---|---|
| **Zero-initialise every struct**, padding included | Uninitialised padding bytes make a hashed struct differ run-to-run. This is the single nastiest determinism bug in C++ — it presents as an unreproducible flake and can burn weeks. |
| **Hash fields explicitly**, never raw struct bytes | Same reason. `memcmp` over a struct is a trap. |
| **Offsets, never pointers, inside buffers** (§9) | Addresses vary per run. A buffer containing them can never be byte-identical. |
| **Never derive an id or an ordering from a pointer address** | The classic source of "it's different every run and I can't see why." |
| **Sort every collection before emitting** | `unordered_map` iteration order must never reach a result buffer. |
| **No timestamps, paths, PIDs, hostnames** in any buffer | These are nondeterminism by definition. |
| **Explicit padding fields** (§6) | You cannot zero what the compiler inserted invisibly. |

**The CI gate, from commit #1:** run the same input twice, hash both result buffers, **require byte-identical**. Cheap to keep green from day one; a nightmare to retrofit once a dozen subsystems are emitting buffers.

---

## 13. Future evolution rules

### The default path — additive, forever

| I want to… | Do this | Version impact |
|---|---|---|
| Add a feature (MISRA, docs, metrics, refactoring…) | New **`kind`** value | **MINOR** |
| Add data to a result | **Append** a field, guarded by `size` | **MINOR** |
| Add an enum value | **Append** it (never renumber) | **MINOR** |
| Add a genuinely new verb | New export | **MINOR** |
| Change an existing function's meaning | Add **`_v2`**; keep the original working | **MINOR** |

### Deprecation

An export is **never removed**. It may be marked deprecated in documentation and may return `CDI_STATUS_DEPRECATED` alongside a still-correct result. It keeps working. Removal is a MAJOR bump, and MAJOR is a promise we intend never to make.

The cost of keeping a dead export is a few lines of forwarding code. The cost of removing one is every customer's deployment.

### Governance

Any change to `candoit_abi.h` requires:
1. **An API review** — the header is a published contract, not a source file.
2. **Updated `static_assert` pins** (§6).
3. A **version bump** classified per the table above.
4. **A justification if it is MAJOR** — which should be enough friction that it never happens.

### The test that keeps us honest

> **Ship an old C# consumer against a new engine, in CI, on every build.**

Not a code review. Not a promise. An **executable proof**, running continuously, that backward compatibility is real. Everything else in this document is intention; this is verification.

---

## 14. Summary — the ten rules

1. **The ABI is a contract, not a view of our internals.** When they conflict, the contract wins.
2. **Only POD, primitives, opaque handles, and UTF-8 strings cross.** The header compiles as C99 — that is the mechanical proof.
3. **Handles for lifetimes. Buffers for data. `EntityId` for identity.** Never a per-entity handle.
4. **Native allocates, native frees.** The CRT boundary is never crossed.
5. **Size-prefixed, naturally-aligned, append-only structs**, pinned by `static_assert`.
6. **Offsets, never pointers, inside result buffers.** Buffers must be position-independent.
7. **No exception escapes.** Status codes for ABI failure; `Diagnostic` data for the user's code being wrong.
8. **The engine owns parallelism.** Handles are thread-safe; `last_error` is thread-local.
9. **Determinism is a boundary property.** Zero the padding, sort the collections, never emit an address.
10. **New capabilities are new `kind`s — never new exports, never a MAJOR bump.**

---

## 15. Implementation status

`native/include/candoit_abi.h` **implements** this document and adds no policy of its own.

### M0 — shipped

| Export | Purpose |
|---|---|
| `cdi_get_abi_version()` | The version handshake. Safe to call before init. Cannot fail. |
| `cdi_engine_initialize()` | Create an engine. Validates `size` + `abi_version`. |
| `cdi_engine_shutdown()` | Destroy it. `NULL` is a no-op. Double-shutdown is **detected**. |
| `cdi_status_message()` | Human-readable status text. Static storage, never `NULL`. |

**ABI version: 1.0.**

### Rules proven, not merely asserted

Each of these is enforced by an executable gate (`native/ci/run_gates.bat`), because a rule with no test is a rule that decays:

| Rule | How it is proven |
|---|---|
| No C++ crosses the boundary | `ci/abi_c_check.c` compiles the header **with a C compiler in C mode** (`/TC /W4 /WX`). You cannot smuggle a `std::string` past a C compiler. |
| Struct layout is frozen | `static_assert` on `sizeof`/`offsetof` for every exported struct — an accidental break is a **compile error in the PR**, not memory corruption at a customer site. |
| No exception escapes | Every export wrapped in `catch (...)` → `CDI_STATUS_INTERNAL_ERROR`. |
| Handles are validated | Magic value (`kEngineMagic`), poisoned on destroy (`kEngineDead`). A stale handle returns `CDI_STATUS_INVALID_HANDLE` instead of corrupting the heap. |
| Failure never crashes | `NULL` out-param, `NULL` config, MAJOR-version mismatch, double-shutdown — all return status codes. Covered by `NativeTests`. |
| Output is deterministic | Double-run byte-comparison (invariant **D1**). |

### The `size`-prefix pattern is live from day one

`cdi_engine_config` has **no fields it needs yet** — just `size`, `abi_version`, and two explicit `reserved` words. That is deliberate.

The pattern must be established **before there is anything at stake**, not retrofitted once a customer is deployed. An old caller passing a smaller `size` will simply not have its newer fields read. That is how this struct grows for ten years without breaking a single deployed binary.

The `reserved` fields are **explicitly declared, not compiler-inserted padding** — because what is invisible cannot be reasoned about and, critically, **cannot be zeroed**. Uninitialised padding is the nastiest determinism bug in C++: a hashed struct differs run-to-run and presents as an unreproducible flake.

---

**Next:** M1 — `CanDoIt.Engine.Interop` (the single C# `DllImport` project) calls `cdi_get_abi_version()` from `can_do_it`. That retires the last of the interop risk.
