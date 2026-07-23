# VectorCAST — Environment Configuration & Linkage Behaviour (Reverse-Engineered)

**Tasks 6 & 8.** Every user-facing configuration axis, how it is stored, how it affects generation,
and the precise real-vs-stub linkage rules. Labels: **FACT** / **INFERENCE** / **HYPOTHESIS**.

---

## 1. Configuration axes (Task 6)

| Axis | What the user sets | How stored | How it affects generation | Label |
|---|---|---|---|---|
| **Compiler / target** | compiler template, command, flags, word sizes, dialect switches (e.g. `VCAST_HAS_LONGLONG`) | `CCAST_.CFG` (Ada: `ADACAST_.CFG`) | selects compile/link toolchain and type model for the harness | FACT [clicast KB; release notes] |
| **Search List** | source directories, include paths, defines | `ENVIRO.SEARCH_LIST` (+ compiler `-I/-D` in `CCAST_.CFG`) | determines which definitions are found (real) vs prototype-only (stub) | FACT [AN-ACT-1-009; KB0012320] |
| **Units Under Test** | which source files are UUTs | `ENVIRO.UUT` / unit entries in `.env` | which units are compiled real + instrumented | FACT/INFERENCE |
| **Stub mode / selection** | per-unit stub, per-function SBF, prototype vs user stub | `ENVIRO.STUB`, `ENVIRO.DONT_STUB` | which symbols get generated stubs vs real code | FACT [KB0012320; release notes] |
| **Coverage kind** | Statement / Branch / Basis Paths / MC/DC / Statement+Branch / Statement+MC/DC / Probe Point | environment coverage setting | whether/how source is instrumented | FACT [Cover UG] |
| **Whitebox / visibility** | access to statics/internals | `ENVIRO.WHITEBOX` (Ada/C) | exposes internal symbols to the harness | HYPOTHESIS (command name from memory; category is FACT) |
| **Execution options** | timeouts, run settings, target vs host | environment/exec settings | how the harness is invoked | INFERENCE |
| **Environment options** | name, type-handled dirs, library stubs | `ENVIRO.NAME`, `ENVIRO.TYPE_HANDLED_SOURCE_DIR`, `ENVIRO.LIBRARY_STUBS` | shape the generated framework | FACT (category) / INFERENCE (exact keywords) |

**FACT — configuration is presented as a wizard/dialog and mirrored to text.** The GUI Environment
Builder collects these; the Options dialog "C/C++ tab" sets compiler settings ("Selecting the first
compiler in the drop down list… sets the compiler settings"). The same values live in the `.env` /
`CCAST_.CFG` scripts. [search: compiler config; AN-ACT-1-009]

**FACT — configuration changes require rebuild to take effect.** "If you change a build setting and
rebuild… the new build settings will be used." Example given: switching coverage kind to
Statement+Branch. [release notes]

**INFERENCE — storage is layered.** *What/how-to-isolate* lives in `.env` (`ENVIRO.*`); *how-to-build*
lives in `CCAST_.CFG`; *test data* lives in `.tst`. A configuration edit is a text edit to one of
these, and the build is the pure function of them.

## 2. Coverage configuration detail (FACT)

**FACT.** Coverage types: "Statement, Branch, Basis Paths, MC/DC, Statement+Branch, Statement+MC/DC,
and Probe Point"; also Condition, Function, and Function-Call coverage. [Cover UG]

**FACT.** Instrumentation can be suppressed regionally with comment markers
`/*VCAST_DONT_INSTRUMENT_START*/` … `/*VCAST_DONT_INSTRUMENT_END*/`. [Cover UG]

**FACT.** "Probe points are not available for MC/DC sub conditions. Only coverable statements and
branches can be probed." [Cover UG]

**INFERENCE.** Coverage is a *generation-time* transform: the chosen kind changes the instrumented
source emitted during build and the schema of the coverage database populated at execution.

## 3. Linkage behaviour (Task 8) — the precise real-vs-stub rules

**FACT — real when the definition is found and the unit is a UUT (or an included real dependent).** A
UUT source file is compiled real and instrumented. A dependent unit whose definition is in the Search
List *may* be compiled real if the user includes it as such (SBF / not-stubbed). [KB0012320]

**FACT — stub when no definition is available.** If only a header prototype exists, VectorCAST
synthesises a **prototype stub**. These are grouped as "Stubbed Subprograms." [KB0012320]

**FACT — stub when the user chooses to stub a resolvable dependent.** Even when a definition exists,
the user may stub the unit (default for dependents) or a specific function (SBF). [KB0012320]

**INFERENCE — object-file selection.** The build compiles: (a) the UUT sources (instrumented), (b) any
dependents chosen as real (possibly instrumented per coverage config), (c) VectorCAST-generated
harness + stub sources. Only these object files are linked; stubbed units contribute *stub* objects,
not their real objects.

**INFERENCE — library linking.** External/library symbols with no Search-List definition are either
prototype-stubbed or satisfied by a real library link when configured (`ENVIRO.LIBRARY_STUBS` /
library search). The default for unresolved symbols is to stub.

**Task 8 direct answers:**

| Question | Answer | Label |
|---|---|---|
| When is code compiled real? | UUTs always; dependents only if explicitly included as real (not stubbed). | FACT/INFERENCE |
| When are stubs generated? | For every prototype-only symbol, and for every dependent unit/function the user leaves stubbed. | FACT |
| How are object files selected? | UUT + included-real dependents + generated harness/stubs are compiled and linked; stubbed units' real objects are excluded. | INFERENCE |
| How are libraries linked? | Via configured library stubs / library search; otherwise unresolved externals are prototype-stubbed. | INFERENCE |
| How do ignored dependencies behave? | `ENVIRO.DONT_STUB` marks a unit as *not stubbed and not a UUT* so it can still be instrumented for custom coverage; i.e. "ignored" ≠ "invisible." | FACT [release notes] |
| Is the dependency closure recomputed? | Recomputed at each build from the current Search List + stub configuration; the harness is regenerated, not patched. | INFERENCE |

**FACT — `ENVIRO.DONT_STUB` semantics.** "The environment script has an `ENVIRO.DONT_STUB` line for
each ignored unit that the user wants to be able to instrument for custom coverage." [release notes]
This is the concrete evidence that VectorCAST distinguishes three unit roles: **UUT**, **stubbed
dependent**, and **don't-stub/ignored-but-instrumentable**.

## 4. How configuration flows into the harness (INFERENCE)

```
CCAST_.CFG ──► toolchain + type model ─┐
ENVIRO.SEARCH_LIST ──► symbol resolution │
ENVIRO.UUT ──► real+instrument set        ├─► GENERATE harness sources ─► COMPILE ─► LINK exe
ENVIRO.STUB / DONT_STUB / SBF ──► stub set │
coverage kind ──► instrumentation schema  ┘
.tst ──► test cases bound to functions ──► executed against the built exe
```

**INFERENCE.** Every configuration axis is an input to a deterministic generator. Nothing in the
generated harness is hand-maintained; a configuration change is expressed declaratively and realised
by rebuild. This is what makes VectorCAST environments reproducible under SCM.

---

## Sources

- Stub Functions Without a Prototype (KB0012320) — https://support.vector.com/kb?id=kb_article_view&sysparm_article=KB0012320
- Configuring Source and Include Paths (AN-ACT-1-009) — https://cdn.vector.com/cms/content/know-how/_application-notes/AN-ACT-1-009-VectorCAST_Configuring_Source_and_Include_Paths.pdf
- VectorCAST/Cover User's Guide — https://manualzz.com/doc/html/28532580/vectorcast-cover-code-coverage-user-s-guide
- Clicast Return Statuses (KB0012214) — https://support.vector.com/kb?id=kb_article_view&sysparm_article=KB0012214
- VectorCAST release notes (ENVIRO.DONT_STUB, VCAST_HAS_LONGLONG, coverage rebuild) — https://cdn.vector.com/cms/content/products/VectorCAST/Docs/release-notes/
