# P0 — Environment Persistence Specification

**Task 3.** The persistence model for the P0 `TestEnvironment`: storage format, versioning, forward/
backward compatibility, migration, atomic save, error recovery, and file-level validation. Designed so
future evolution never breaks existing environments. Conforms to *P0 Design Specification.md* (schema in
§2) and *../architecture/Canonical Architecture.md* (persistence boundary).

**Substrate (pinned in P0 Design §0):** reuse the JSON facility already used by the TestModel (M10/M16).
No new JSON library, no new format family.

---

## 1. Storage format

- **Encoding:** UTF-8, no BOM.
- **Structure:** a single JSON object per environment — the schema in *P0 Design Spec* §2.1.
- **File:** one environment = one file, suffix **`.cdienv.json`** (discriminated additionally by the
  `object_kind` field so a mis-named file is still rejected on content).
- **Location:** owned by the caller (a workspace directory). P0 does not impose a project layout (Project
  is P5); a flat directory of `.cdienv.json` files is sufficient.
- **Line endings:** LF only, in the canonical form.

**Why JSON, not the tab-separated `CDIENV` fixture format.** The fixture subsystem's tab format is for a
different object and is off-limits per R4. JSON with explicit versioning + migration is the M10 precedent
and is what "support future evolution" (Task 3) requires. This is a settled decision, not an open choice.

## 2. Canonical form & determinism

Round-trip and diffability depend on a **single canonical serialization**. The writer MUST emit:

1. **Fixed key order** — a defined, stable order for object keys (e.g. `object_kind`, `schema_version`,
   `id`, `name`, `description`, `search_list`, `units`, then any preserved-unknown keys in a stable order).
2. **Preserved list order** — `source_dirs`, `include_dirs`, `defines`, `units` serialized in model order;
   never sorted.
3. **Stable formatting** — one indentation convention, LF endings, UTF-8, no trailing whitespace.
4. **No volatile content** — `created_at`/`modified_at` and any other volatile metadata are **excluded
   from the canonical content**. (If retained at all, they live in a clearly separate, non-canonical
   sidecar region or are recomputed; they never affect canonical bytes.)

**Determinism guarantee (S3):** *the same model always serializes to byte-identical canonical content*,
on any machine, across repeated saves. This mirrors the RDL2 byte-identity discipline already proven for
the generator.

**Round-trip definition (S2):** round-trip equality is **semantic model equality of the definition**
(identity core + search_list + units, including order, including preserved-unknown keys). It is **not**
required that volatile metadata match — a save may legitimately update `modified_at`. Engineers MUST
compare the *definition*, not the whole file, for round-trip (this removes the only subtle trap in P0).

## 3. Versioning

- **`schema_version`** is a single monotonic integer. P0 ships **version 1**.
- **Bump policy:**
  - **Additive change** (new optional key, e.g. P1's `stub_decisions`) → **no version bump**; safety comes
    from preserve-unknown (§5).
  - **Breaking change** (renamed/removed/retyped existing field, changed semantics) → **bump** and provide
    a migration (§4).
- The version is written on every save as the reader's current version (after any load-time migration).

## 4. Compatibility & migration

Let `Rmax` = the highest schema version the running reader understands; `Fv` = the file's
`schema_version`.

| Case | Condition | Behaviour |
|---|---|---|
| **Current** | `Fv == Rmax` | Load directly. |
| **Older (backward compat)** | `Fv < Rmax` | **Migrate up** by applying registered migrations `Fv→Fv+1→…→Rmax` in sequence; then load. On save, the file is written at `Rmax`. |
| **Newer (forward compat)** | `Fv > Rmax` | **Refuse to load** with a precise, actionable error (never silently drop). Rationale: a reader cannot safely down-convert semantics it doesn't know. |

- **Migrations are pure, ordered, one-step transforms** (`vN → vN+1`) over the parsed document. They are
  additive-friendly: most future changes need none because of preserve-unknown.
- **Backward compatibility target:** any environment written by an older CanDoIt loads in a newer one via
  the migration chain, with no data loss.
- **Forward compatibility target:** within a major version, a newer writer's **additive** fields survive a
  round-trip through an older-but-same-version reader because of preserve-unknown; a **breaking** newer
  version is safely refused, not mis-read.

## 5. Unknown-field preservation (forward-compat mechanism)

- On **load**, any key not in the reader's known schema (at any object level) is **retained** on the model
  as opaque preserved data, keyed by its original name.
- On **save**, preserved keys are **written back verbatim**, in a stable position/order, so they are not
  lost.
- **Policy:** preserve-by-default. P0 never rejects a file solely for containing unknown keys; unknown keys
  are an Info-level note, not an error (Validation Spec).
- **Boundary:** preservation applies to *unknown* keys. *Known* keys with invalid values follow validation
  rules (Validation Spec), not preservation.

This is the single most important forward-compatibility guarantee: it is what lets P1 add
`stub_decisions` without P0-era files or readers losing anything.

## 6. Atomic save

Save MUST be crash-safe (Risk R-P0-4):

1. Serialize the canonical content to an in-memory buffer (so a serialization error aborts before touching
   disk).
2. Write the buffer to a **temporary file in the same directory** as the target (same filesystem, so
   rename is atomic).
3. Flush/`fsync` the temp file.
4. If a good target already exists, copy it to a **single backup** (`<name>.cdienv.json.bak`), replacing
   any prior backup.
5. **Atomically replace** the target with the temp file (Windows: `ReplaceFile`/`MoveFileEx` with
   replace-existing; POSIX: `rename`).
6. Remove the temp file if any residue remains.

**Guarantee:** at no instant is the target file partially written. A crash at any step leaves either the
previous good file or the fully-written new file — never a truncated one.

## 7. Error recovery

| Situation | Behaviour |
|---|---|
| Serialization fails (before disk) | Abort save; in-memory model unchanged; report error; disk untouched. |
| Crash during save | Target is intact (atomic rename); temp file may remain and is safely ignorable/cleanable. |
| Target file corrupt/truncated/invalid JSON on load | **Do not partial-load.** Report a precise error. If a `.bak` exists, offer recovery from it (load backup); otherwise fail cleanly, leaving files as-is. |
| Backup also corrupt | Fail with a clear message; never fabricate a partial model. |
| `object_kind` mismatch / not a CanDoIt environment | Refuse to load; clear "not a TestEnvironment file" error. |

Recovery never silently substitutes data; any use of the backup is reported.

## 8. File-level validation (load path)

Before a file becomes a model, the loader validates, in order (fail fast, precise error each):

1. **Well-formed JSON** — else corrupted-file error (Validation Spec).
2. **`object_kind`** present and equal to the expected constant — else foreign-file error.
3. **`schema_version`** present, integer, and ≤ `Rmax` — else version-mismatch error (refuse if newer).
4. **Migration** applied if `Fv < Rmax`.
5. **Required fields** present (`id`, `name`) — else structural error.
6. **Field types** correct for known keys — else type error.
7. **Semantic validation** (duplicate UUTs, path checks, etc.) — delegated to *Environment Validation
   Specification.md*; may yield Warnings without blocking load.

Steps 1–6 are **blocking Errors** (the file cannot become a model). Step 7 is where the Error/Warning
severity model applies.

## 9. What is never persisted (boundary reminder)

Per *Canonical Architecture.md* §5, the file contains **only** the intent whitelist. It MUST NOT contain:
parsed symbols, dependency graph/closure, external classification, resolved absolute path caches, harness
text, build products, results, or coverage. Any of these appearing in a `.cdienv.json` is a P0 failure
(F6). The determinism and diffability guarantees above depend on this.
