# Versioning Strategy

> **Version:** 1.1
> **Modified because:** Accepted Findings **AR-15**, **AR-21**, **AR-17**, **AR-08** — the first real exercise of this strategy.
> **Reason:** Record the 1.0 → 1.1 bump and demonstrate that the additive-first policy works: four significant findings were resolved **without a single breaking change**.
> **Backward Compatibility:** **1.1 is a MINOR bump.** Every change is additive (new entity, new value objects, new optional fields). No field removed/renamed/retyped, no cardinality changed, no id scheme broken.
> **Migration Notes:** See [MigrationNotes.md](../MigrationNotes.md). **No data migration required** — v1.0 records are valid v1.1 records.

How the Internal Data Model evolves for years without breaking parsers, generators, reports, AI, or stored projects. The IDM is a **long-lived contract**; parsers and tools change far more often than the model should.

---

## 0. Version history

| Version | Date | Changes | Class | Migration |
|---|---|---|---|---|
| **1.0** | 2026-07 | Initial frozen model — 34 entities | — | — |
| **1.1** | 2026-07 | **AR-15:** new `Diagnostic` entity (35 entities); `Ref<Diagnostic>` now resolves. **AR-21:** `CompileCommand` value object + `BuildConfiguration.compileCommands`/`resolutionPolicy` + `TranslationUnit.compileCommandRef`/`variantKey`/`effectiveIncludeDirs`. **AR-17:** `CompilerProfile.layoutRules` (`LayoutRules` value object); layout computed by `ILayoutStrategy`. **AR-08:** Graph Traversal Contract (**behavioral only — no schema change**). | **MINOR** (additive) | **None** |

**Why 1.1 is not a MAJOR bump** — checked against §2:
- No field removed or renamed; no optional field made required; no type or cardinality changed.
- No enum value removed. (`BuildConfiguration.harvestedFrom` **gained** values — additive, and it already had `Other` as a catch-all per §4.)
- **No id scheme changed.** The `TranslationUnit` id gains an *optional* `#<variantKey>` suffix that is **omitted for the default variant** — so every id emitted by v1.0 is byte-identical under v1.1. This was a deliberate design constraint, not luck.
- Defaults preserve v1.0 behavior exactly: absent `compileCommands` ⇒ TUs inherit config defaults (v1.0 semantics); absent `layoutRules` ⇒ `StandardCLayout` (v1.0 layout results).

This is the additive-first policy (§3) working as intended: the model absorbed a missing entity, a build-fidelity gap, and a layout-architecture change **without breaking a single stored project**.

---

## 1. Two independent version axes

| Axis | What it versions | Field | Cadence |
|---|---|---|---|
| **Schema version** | The IDM entity shapes (fields, enums, relationships) | `schemaVersion` (SemVer) on every record | Slow, deliberate |
| **Data/Project revision** | A concrete project's evolving content | `revision` (RevisionId) | Every import/build/run |

`schemaVersion` answers "what shape is this record?"; `revision` answers "which snapshot of the project?". They never conflate.

---

## 2. Semantic-versioning rules for `schemaVersion`

`MAJOR.MINOR.PATCH`:
- **PATCH** — clarifications, doc-only, added validation that rejects nothing previously valid. Fully compatible.
- **MINOR — additive & backward compatible (the default evolution path):**
  - Add a **new optional field** (nullable, with a default). Old readers ignore it; old data satisfies it via default.
  - Add a **new entity**.
  - Add a **new enum value** *only* in positions that already tolerate `Unknown`/`Other` (see §4).
  - Add a **new relationship** that is optional.
- **MAJOR — breaking (rare, migration-gated):**
  - Remove/rename a field or entity; make an optional field required; change a field's type; change a cardinality; remove an enum value; change an `id` scheme.

**Consumers declare the range they support** (e.g. `>=1.2 <2.0`); the engine refuses to load records with a `schemaVersion` newer in MAJOR than it understands, and **up-converts** older MINOR/PATCH on read.

---

## 3. Compatibility mechanisms

- **Additive-first policy.** New needs are met by new optional fields/entities, never by repurposing existing ones. This keeps 95% of evolution at MINOR.
- **Forward tolerance (readers ignore unknowns).** Deserializers **must not** fail on unknown fields — they preserve them in a `metadata`/`_ext` bag and round-trip them, so a newer producer + older consumer coexist.
- **Backward fill (up-conversion on read).** A small, versioned **migration pipeline** transforms `vN` records to `v(N+current)` in memory when loading older stored projects: `migrate_1_0_to_1_1`, `migrate_1_x_to_2_0`, chained. Migrations are pure, deterministic, and unit-tested against golden fixtures.
- **Neutral extension bag.** Every entity's `metadata` map absorbs experimental/compiler-derived facts without a schema change; once a fact proves general, it graduates to a first-class optional field in a MINOR release.
- **Stable identifiers.** `id` schemes are part of the contract; changing one is MAJOR. New disambiguators append (`#hash`) rather than reformat.

---

## 4. Enum evolution (a common breakage source, handled deliberately)

- Every open-ended enum includes a catch-all (`Other`/`Unknown`) from day one. Producers emitting a value an older consumer lacks are read as the catch-all + the raw value preserved in `metadata`.
- Adding a value to an enum that has a catch-all is **MINOR**; adding to a closed enum (no catch-all) or removing a value is **MAJOR**.
- Discriminator enums (`typeKind`, `symbolKind`) are closed and versioned carefully; new kinds are MAJOR-considered but can be introduced MINOR if all consumers route unknown discriminators to a safe "opaque entity" path.

---

## 5. Parser & compiler independence over time

- **Any parser can populate the IDM.** Because entities are neutral data (not a parser's AST), swapping libclang→Tree-sitter→a future parser changes only the *producer* of `Symbol`/`Type`/`Function`, not the model. New parsers must satisfy a **Producer Conformance Kit** (golden IDM outputs for a fixture corpus).
- **New compilers never bump the IDM.** Compiler growth is absorbed by `CompilerProfile` (its own KB schema, versioned separately) and neutral `metadata` values — so adding IAR/TI/GHS does not touch entity shapes.
- **New consumers (reports, AI, exporters) require nothing new** — they read existing snapshots.

---

## 6. Storage & migration lifecycle

```
Stored project (schemaVersion=1.1) ──load──▶ up-convert to engine's 1.4 (in memory)
        │                                          │
        │ (unchanged on disk until next write)     ▼
        └──────── next commit writes back at engine's current schemaVersion (1.4) ───────▶ new revision
```
- Projects store the `schemaVersion` they were written with; loading never mutates on-disk data until the next commit, which persists at the engine's current schema.
- A **downgrade guard** prevents an older engine from silently corrupting a newer-MAJOR project (it refuses and reports the required engine version).
- Old `revision`s remain readable for traceability; migrations preserve historical results (a re-run under a new schema creates a new revision, never rewrites old evidence).

---

## 7. Governance & process

- **Schema Review** gate for any change: classify MAJOR/MINOR/PATCH, require a migration + golden fixtures for anything above PATCH, and update `RelationshipDiagram.md`/`OwnershipMatrix.md`.
- **Golden-fixture regression suite:** a corpus of C fixtures whose expected IDM output is version-pinned; every schema change must show a clean, reviewed diff and a passing migration.
- **Deprecation policy:** a field slated for removal is first marked `deprecated` (still populated) for at least one MINOR cycle before a MAJOR removes it; consumers get a migration window.
- **Contract tests across boundaries:** producer (parser) and consumer (generators/reports/AI) contract tests run against the pinned schema so a change that would break a boundary fails CI, not production.

---

## 8. Why this stays stable for years
- Compiler variance is **out of the model** (in `CompilerProfile`), so the fastest-changing dimension never forces IDM churn.
- Parser variance is **out of the model** (neutral entities + conformance kit), so parser swaps are invisible to consumers.
- Evolution is **additive by default**, unknowns are **tolerated and preserved**, and breaking changes are **gated by migrations + golden fixtures**. The result: producers and consumers on different versions interoperate, and stored projects remain loadable across years of releases.
