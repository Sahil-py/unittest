# P0 — Environment Lifecycle Specification

**Task 4.** Every lifecycle operation on a P0 `TestEnvironment`: inputs, outputs, state transitions, and
failure handling. Conforms to *P0 Design Specification.md* and *Environment Persistence Specification.md*.
Operations outside P0 scope (build, execute, analyze) are absent by design.

---

## 1. Model state machine

An in-memory environment is always in exactly one state:

```
        create                         load / import
         │                                 │
         ▼                                 ▼
   ┌───────────┐   modify         ┌───────────────┐
   │  NEW      │ ───────────────► │   DIRTY       │ ◄──── modify ────┐
   │ (unsaved) │                  │ (unsaved edits)│                  │
   └─────┬─────┘                  └───────┬───────┘                  │
         │ save                            │ save                     │
         ▼                                 ▼                          │
      ┌────────────────────────────────────────────┐                 │
      │              CLEAN (in sync with disk)      │ ────────────────┘
      └───────────────┬───────────────┬────────────┘
              reload   │               │ delete
                       ▼               ▼
                    CLEAN           (removed)
```

- **NEW** — created in memory, never saved; no file yet.
- **DIRTY** — has unsaved edits (either a NEW that was modified, or a CLEAN that was modified).
- **CLEAN** — the in-memory model equals the last-saved file content (definition-wise).

A **dirty flag** is the single source of "needs save." (There is no build/dirty-for-rebuild concept in P0;
that is P2+.)

## 2. Operations

Each operation lists **Inputs / Outputs / Transitions / Failure handling.**

### 2.1 Create
- **Inputs:** a `name` (required); optional `description`.
- **Outputs:** an in-memory environment with a freshly generated stable `id`, `schema_version = 1`, empty
  `search_list`, empty `units`.
- **Transitions:** — → **NEW**.
- **Failure handling:** name missing/empty → reject (creation validation, Validation Spec). No disk I/O, so
  no I/O failure surface.

### 2.2 Load
- **Inputs:** a file path to a `.cdienv.json`.
- **Outputs:** an in-memory environment equal to the file's definition; unknown keys preserved; migrated to
  current version if older.
- **Transitions:** — → **CLEAN**.
- **Failure handling:** file missing → not-found error; corrupt/foreign/newer-version → the corresponding
  blocking error (Persistence Spec §7–8); on any load error, **no partial model** is produced and any
  caller-held state is untouched. If a `.bak` exists for a corrupt target, recovery-from-backup may be
  offered (reported, never silent).

### 2.3 Modify
- **Inputs:** an edit to identity (name/description), SearchList (add/remove/reorder source dirs, include
  dirs, defines), or units (add/remove/reorder UUT paths). **Only P0 fields** — no roles, no stub, no
  compiler.
- **Outputs:** updated in-memory model; dirty flag set. `id` is **immutable** (rename changes `name`, never
  `id` — Risk R-P0-7).
- **Transitions:** NEW → **NEW** (still unsaved); CLEAN → **DIRTY**; DIRTY → **DIRTY**.
- **Failure handling:** an edit that would violate an Error-level rule (e.g. introduce a duplicate UUT) is
  rejected at edit time or flagged at save time per the Validation Spec's chosen enforcement point; the
  model never enters an un-saveable-yet-silent state.

### 2.4 Save
- **Inputs:** the in-memory environment; a target path (for a NEW environment) or the known path (for a
  CLEAN/DIRTY one).
- **Outputs:** a canonical `.cdienv.json` on disk (atomic); a refreshed single backup of the prior good
  file; the model becomes CLEAN.
- **Transitions:** NEW/DIRTY → **CLEAN**.
- **Failure handling:** validation Errors block the save (nothing written); serialization error aborts
  before disk; a crash during the atomic write leaves the previous good file intact (Persistence Spec §6).
  Warnings do **not** block saving (an incomplete environment is saveable).

### 2.5 Reload
- **Inputs:** a CLEAN or DIRTY environment with a known path.
- **Outputs:** the in-memory model replaced by the on-disk definition (discarding unsaved edits if DIRTY —
  the caller must confirm when DIRTY).
- **Transitions:** * → **CLEAN**.
- **Failure handling:** same as Load; if reload fails, the prior in-memory model is **preserved unchanged**
  (reload is all-or-nothing). Reloading a DIRTY environment without confirmation is refused.

### 2.6 Delete
- **Inputs:** a path (or a CLEAN environment with a known path).
- **Outputs:** the environment file removed; its backup handling defined (remove the `.cdienv.json`;
  optionally also remove the `.bak`, per caller policy — default: remove both).
- **Transitions:** CLEAN → **(removed)**; the in-memory handle becomes invalid.
- **Failure handling:** file-in-use/permission errors reported; deletion is not partial (either the target
  is gone or the operation reports failure with the file intact).

### 2.7 Clone
- **Inputs:** a source environment (in-memory or a path) and a new `name` (and target path).
- **Outputs:** a new environment with a **new `id`**, the given new `name`, and a **deep copy** of
  `description`, `search_list`, and `units` (including preserved-unknown keys). The clone is independent of
  the source.
- **Transitions:** produces a **NEW** environment (unsaved) — or CLEAN if saved immediately; source is
  unchanged.
- **Failure handling:** new name missing → reject; identity collision impossible (new `id` always minted).

### 2.8 Import
- **Inputs:** a path to an external `.cdienv.json` (e.g. from another workspace/machine).
- **Outputs:** the definition brought into the current workspace. **Identity policy:** by default, import is
  "import as new" — mint a **new `id`** to avoid collisions with an existing environment of the same id;
  optionally "import preserving id" for a true move/update. The chosen policy is explicit, not implicit.
- **Transitions:** produces **NEW** (import-as-new) or replaces/updates a matching CLEAN (import-preserving)
  → CLEAN after save.
- **Failure handling:** same load-path errors (corrupt/foreign/newer-version); migration applied if older;
  an id collision under "import-as-new" is impossible (new id), under "import-preserving" is surfaced for
  the caller to resolve (overwrite vs cancel).

### 2.9 Export
- **Inputs:** an environment and a destination path.
- **Outputs:** a self-contained canonical `.cdienv.json` at the destination, containing the full definition
  (including `id` and preserved-unknown keys). Export writes the same canonical bytes the environment would
  save.
- **Transitions:** none for the source (export is read-only w.r.t. the source; the source stays in its
  current state).
- **Failure handling:** serialization/write errors reported; export uses the same atomic-write discipline
  as save so a failed export never leaves a partial destination file.

## 3. Cross-cutting rules

- **`id` is immutable across the whole lifecycle** except where a new object is created (Create, Clone,
  import-as-new) — those mint a fresh `id`. Rename, move, reload, export never change it.
- **All disk-writing operations (Save, Export, and import/clone-then-save) use the atomic write + backup
  discipline** from Persistence Spec §6. No operation performs a non-atomic overwrite.
- **No lifecycle operation invokes the engine.** None parse, analyse, generate, build, or execute. (P0
  scope.)
- **Every failure is all-or-nothing at the persistence layer:** either the operation completes and the
  model/file reflect it, or it reports an error and leaves prior state intact. There is no partially-applied
  lifecycle operation.

## 4. Inputs/Outputs/Failure summary table

| Op | Input | Output | End state | Never-partial guarantee |
|---|---|---|---|---|
| Create | name (+desc) | new model, new id | NEW | n/a (no I/O) |
| Load | path | model = file def | CLEAN | no partial model on error |
| Modify | field edit (P0 fields) | updated model, dirty set | NEW/DIRTY | id immutable |
| Save | model (+path if NEW) | atomic file + backup | CLEAN | prior file intact on crash |
| Reload | path (known) | model = on-disk def | CLEAN | prior model intact on error |
| Delete | path | file removed | removed | file intact on error |
| Clone | source + new name | independent copy, new id | NEW | source unchanged |
| Import | external path | def in workspace, id per policy | NEW/CLEAN | load-path all-or-nothing |
| Export | model + dest | self-contained file | source unchanged | atomic write; no partial dest |
