# P3 — Execution Model Investigation

**Investigation only. No code; Product and Engine unchanged.** Validates whether the current
architecture supports a professional, VectorCAST-comparable execution model — specifically *independent
test-case execution* — before Stage 2 introduces the first executable and the build signature.

---

## The one fact that decides this (MEASURED, from the engine source)

The generated harness is a **compile-time** test artifact, and it already dispatches per test:

- **Per-test dispatch exists.** `renderer.cpp` emits `int main(int argc, char** argv)`: with a numeric
  `argv[1] = N`, it runs **only test index N**; with no argument, it runs all. The Execution layer
  spawns **one process per test** (E2/E3 isolation). → *Running only TC004 against a current build is
  already possible.*
- **Test data is compiled IN.** `render_test(const TestCase&, …)` renders each test case's **inputs and
  expected values as C source** into the harness. → *Changing TC004's inputs/expected changes the harness
  source, which forces a re-render + recompile (a rebuild).*

So the model splits cleanly along one line: **selection is a runtime property; test DATA is a build-time
property.**

## How VectorCAST models it (for comparison)

| Concept | VectorCAST | Our engine today |
|---|---|---|
| Translation Unit | a source file in the environment | same (units in the definition) |
| Function | a subprogram under test | same (CUT) |
| Test Case | **data** (inputs/expected) stored in the environment, fed to the harness | **rendered as C** into the harness |
| Executable | **one per environment**, built once | one harness per environment/CUT |
| Test dispatch | run any test case by **identity**, any subset, no rebuild | run any test by **index** at runtime |
| Test identity | stable (unit / function / test name) | index into the rendered harness |
| Incremental execution | modify a test's data → **run it without rebuilding** | modify data → **rebuild** (data is compiled in) |
| Regression execution | run all, compare to baseline | run all (`harness.exe` with no arg) |

The decisive difference: VectorCAST's test data is **separate from the executable** (data-driven), so a
data change needs no rebuild. Our harness **bakes data in**, so a data change needs a rebuild.

---

## Deliverables

### 1. Recommended build granularity — **per environment (one executable)**
One harness executable per environment, built once, containing all UUTs + stubs + the rendered test
cases. This matches both the engine (one harness per environment/CUT) and VectorCAST (environment-level
build). **Not** per-function or per-test executables — the engine does not produce those, and they would
be an engine change.

### 2. Recommended execution granularity — **per test case (subset by identity)**
Execution addresses **one test case, a subset, or all**, against the single built executable — reusing
the engine's existing per-index dispatch and per-test process isolation. Running only TC004 is a
first-class operation.

### 3. Recommended executable ownership — **the Build Orchestrator's derived cache**
One executable per environment, owned by the Orchestrator's derived store (built once, cached, keyed to
the build signature), never persisted, never owned by Product. Execution runs this cached executable.

### 4. Recommended test-case identity — **stable (unit / function / test-name), Product-owned intent**
A test case is **user intent** (M10). Its identity must be a **stable name-based key**
(unit → function → test-case name), owned by Product — **not** the harness's compiled-in **index**,
which is derived and unstable (it shifts when tests are added/removed). The Orchestrator maps stable
identity → the harness's dispatch selector at execute time (the same translation pattern as P1's
analysis facts and P2's compiler config).

### 5. Recommended dispatch model — **Orchestrator selects by identity → engine dispatch**
The Orchestrator, given a set of test-case **identities** to run, resolves each to the built harness's
dispatch selector and runs them (one isolated process per test, reusing the engine). Selection is by
identity; the identity→index mapping is Orchestrator-owned and never leaks to Product.

### 6. Does the current architecture already support independent test-case execution?
**Partially — and the split is exactly the compile-time/runtime line above.**

- **Subset execution — YES (already supported).** The engine's per-index dispatch + per-test process
  isolation means the Orchestrator can run *only TC004* against a current build, without rerunning the
  others. This half of the requirement is achievable now.
- **Modify-data-then-run-without-rebuild — NO (as-is).** TC004's inputs/expected are compiled into the
  harness, so modifying them forces a re-render + recompile. Delivering this *without a rebuild* requires
  a **data-driven harness** (test data fed to the executable at runtime instead of compiled in) — an
  **Engine change** to harness generation, which is out of P3 scope and forbidden by the constraints.

So the current architecture supports independent test-case *selection/execution*, but not
data-change-without-rebuild, because the harness is compile-time.

### 7. Refinement required before Stage 2 — **yes, one minimal modeling refinement (no code)**

**The refinement:** before Stage 2 fixes the build signature and the executable↔test-case relationship,
adopt two modeling decisions:

- **(a) Address test cases by stable IDENTITY, not by compiled-in index.** The Orchestrator's execution
  API selects test cases by `(unit, function, test-name)`; the identity→dispatch-index mapping is an
  internal, Orchestrator-owned translation.
- **(b) Split the build signature into two axes: code-affecting intent vs test-case data.** Even though,
  with the current compile-time harness, **both** currently invalidate the build, keep them as distinct
  inputs to the signature rather than one opaque blob.

**Why this is the minimal change:** it is purely a modeling/documentation decision in the *Orchestrator*
(no code, no Engine change, no Product change). It does not attempt the data-driven harness (an Engine
change); it only ensures the Orchestrator *addresses* tests by identity and *distinguishes* the two
signature axes.

**Why before Stage 2, not later:** Stage 2 is where the **build signature** and the **executable ↔
test-case relationship** are frozen. If Stage 2 treats "all intent + all test data" as one inseparable
build blob addressed by raw index, then two things become expensive retrofits:
1. **Stable subset execution** (Stage 4) would be built on unstable indices and later reworked to
   identities.
2. **A future data-driven-harness Engine refinement** (the only way to deliver
   modify-data-without-rebuild) would have to be enabled by *dropping test data from the code-build
   signature* — trivial if the two axes are already separate, a cache/signature rework if they are fused.

Deciding it now costs a paragraph of design; deciding it after Stage 2 costs reworking the cache and the
execution addressing.

---

## Honest limitation (stated plainly)

Under the P3 constraint "do not modify the Engine," the developer's exact example — *modify TC004's
inputs and run only TC004 **without rebuilding*** — is **not fully achievable today**, because the
engine compiles test data into the harness. What P3 *can* deliver now is: **run only TC004** (subset
execution) against a current build, and, after a data edit, a **rebuild-then-run-only-TC004** (still no
rerunning of the others). The remaining half — *no rebuild on a data-only change* — requires a future
**data-driven harness** (an Engine change beyond P3). The recommended refinement (identity-based
addressing + a split build signature) delivers the achievable half cleanly **and** positions that future
Engine refinement to slot in without reworking the Orchestrator.

---

## Recommendation

**Adopt the minimal modeling refinement (7a + 7b) before Stage 2.** It requires no code, no Engine
change, and no Product change; it makes independent test-case *selection* a first-class Stage-4
capability built on stable identities; and it keeps the door open for a later data-driven-harness Engine
refinement to complete the VectorCAST-style "modify data, run without rebuild" workflow. Stage 2 should
then define the build signature with the two axes (code vs test-data) explicitly separated, and the
executable as one-per-environment owned by the Orchestrator cache.

**Stop after investigation.** No code, no milestone changes; awaiting review before Stage 2.
