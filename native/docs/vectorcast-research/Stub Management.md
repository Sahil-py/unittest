# VectorCAST — Stub Management (Reverse-Engineered)

**Task 7.** Every stub mechanism: purpose, generation, usage, persistence, and interaction with
dependency configuration. Labels: **FACT** / **INFERENCE** / **HYPOTHESIS**.

---

## 1. Stub mechanisms

| Mechanism | Purpose | Generation | Persistence | Label |
|---|---|---|---|---|
| **Prototype stub** (a.k.a. "Stub by Prototype") | Replace a dependent function whose *definition is not in the Search List* using only its header declaration. | Auto-generated from the header prototype at build. "creates a stub of the function using the function declaration from a header file." | Definition is derived (regenerated); the *decision* is implicit in Search-List + not-found state. | FACT [KB0012320] |
| **Dependent-unit stub** (unit-level) | Isolate the UUT from a resolvable dependency by stubbing the whole unit. | Generated for all functions of the unit (pre-5.0 all-or-nothing). | `ENVIRO.STUB` (unit) in `.env`. | FACT [KB0012320] |
| **Stub-By-Function (SBF)** | Stub *individual* functions of a unit while leaving others real. | Per-function stub emitted; others compiled real. "functions in the unit can be stubbed individually." | Per-function stub state in `.env`. | FACT [KB0012320] |
| **UUT-internal stub** | Stub a function *inside a UUT* that another UUT function calls. | "When a subprogram under test calls a subprogram in a UUT, then the called subprogram can now optionally be treated as a stub by selecting the checkbox." | Checkbox state persisted per function. | FACT [search: UUT stubbing] |
| **User / custom stub** (user code) | Replace generated stub bodies with hand-written behaviour. | User-authored stub/user-code blocks compiled into the harness. | Persisted as user code in the environment. | FACT (category) / INFERENCE (storage) |
| **Library stub** | Satisfy external/library calls not in the Search List. | `ENVIRO.LIBRARY_STUBS` / library configuration. | `.env` directive. | INFERENCE (keyword) / FACT (capability) |
| **Don't-stub / ignored unit** | A unit that is neither UUT nor stubbed, but still instrumentable for custom coverage. | No stub emitted; unit left as-is. "`ENVIRO.DONT_STUB` line for each ignored unit that the user wants to be able to instrument for custom coverage." | `ENVIRO.DONT_STUB` in `.env`. | FACT [release notes] |

**INFERENCE — the taxonomy has two dimensions:**
- *Why* a stub exists: **necessity** (no definition ⇒ prototype stub) vs **choice** (isolate a
  resolvable dependency ⇒ unit/SBF/UUT-internal stub).
- *What provides the body:* **generated** (from prototype/signature) vs **user** (hand-written).

## 2. Stub generation model (INFERENCE, separated from behaviour)

**INFERENCE.** A generated stub is derived purely from a function's *signature* (from the parse
database: name, parameters, return type). It provides: a definition symbol so the link succeeds,
recording of call counts / arguments, and a configurable return value — the standard test-double
surface. VectorCAST binds test expectations to these (e.g. setting a stub's return, checking it was
called). [DataAPI exposes functions/parameters; Creating-Variables KB implies per-stub data]

**FACT.** Prototype stubs are *grouped separately* in the tree under "Stubbed Subprograms" because
they belong to no real unit. [KB0012320]

## 3. Usage — how test cases interact with stubs

**FACT/INFERENCE.** In a test case the user can, per stubbed function: set its return value, supply
per-parameter output values, and assert it was called with expected inputs. VectorCAST's DataAPI and
test-case model expose function inputs/expected values and pass/fail. [SN-ACT-1-004; KB0012328]

**INFERENCE.** Because stubs are keyed by function identity (not source position), test-case
stub-expectations survive a rebuild — the same reason `.tst` scripts are portable across regenerations.

## 4. Interaction with dependency configuration

**FACT — stub state is the user's half of dependency configuration.** Dependency analysis proposes
*what could be stubbed* (unresolved ⇒ must-stub; resolvable dependents ⇒ stub-by-default); the user's
stub decisions (unit stub / SBF / don't-stub / include-real) determine *what actually is*. Changing
any of these and rebuilding changes the harness. [KB0012320; release notes]

**INFERENCE — the decision lattice per referenced function:**

```
referenced symbol
   │
   ├── definition NOT in Search List ──► PROTOTYPE STUB (forced)
   │
   └── definition IN Search List ──► user choice:
            ├── stub whole unit         (ENVIRO.STUB, unit)
            ├── stub this function only  (SBF)
            ├── don't stub / ignore      (ENVIRO.DONT_STUB — real-ish, instrumentable, not a UUT)
            └── make it a UUT            (real + instrumented + testable)
```

**FACT — "ignored" is a first-class, distinct state.** `ENVIRO.DONT_STUB` proves that
*not-stubbed* is not the same as *UUT*: an ignored unit is compiled without a stub and can be
instrumented, yet is not itself under test. [release notes]

## 5. Persistence summary (Task 7)

| Item | Where it lives | Regenerated? |
|---|---|---|
| Stub *decisions* (unit / SBF / don't-stub / UUT-internal) | `.env` (`ENVIRO.STUB`, `ENVIRO.DONT_STUB`, per-function flags) | **No** — persistent definition |
| Prototype-stub *bodies* | generated at build from headers | **Yes** |
| Generated stub *bodies* for chosen stubs | generated at build from signatures | **Yes** |
| User/custom stub code | environment user-code storage | **No** — authored |
| Per-test stub expectations (returns, arg checks) | test-case data (`.tst`) | **No** — authored, function-keyed |

**INFERENCE — the durable truth is the *decision set*, not the stub code.** Stub source is disposable
and reproducible; the persisted artefacts are the small declarative choices plus any hand-written user
code and the test expectations. This mirrors the environment-wide persistence boundary in
*Environment Persistence.md*.

---

## Sources

- Stub Functions Without a Prototype (KB0012320) — https://support.vector.com/kb?id=kb_article_view&sysparm_article=KB0012320
- Creating Variables within Test Cases (KB0012328) — https://support.vector.com/kb?id=kb_article_view&sysparm_article=KB0012328
- Enterprise Data API (SN-ACT-1-004) — https://support.vector.com/sys_attachment.do?sys_id=0db963ec1b7dda14afd085d2604bcb4a
- Configuring Source and Include Paths (AN-ACT-1-009) — https://cdn.vector.com/cms/content/know-how/_application-notes/AN-ACT-1-009-VectorCAST_Configuring_Source_and_Include_Paths.pdf
- VectorCAST release notes (ENVIRO.DONT_STUB) — https://cdn.vector.com/cms/content/products/VectorCAST/Docs/release-notes/
