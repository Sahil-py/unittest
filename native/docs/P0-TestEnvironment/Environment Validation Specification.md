# P0 — Environment Validation Specification

**Task 6.** The validation rules for a P0 `TestEnvironment`, each with a defined severity and expected
behaviour. Conforms to *P0 Design Specification.md* (scope) and *Environment Persistence Specification.md*
(load-path ordering). Validation covers only P0 fields — nothing about roles, stubs, compiler, coverage, or
execution.

---

## 1. Severity model

| Severity | Meaning | Effect |
|---|---|---|
| **Error** | The definition/file is invalid or unsafe. | **Blocks** the operation (save blocked; load fails). Reported precisely. |
| **Warning** | Valid but incomplete or suspect. | **Allowed.** Surfaced to the caller; does not block save or load. |
| **Info** | Notable, benign. | Recorded; no action needed. |

**Enforcement points:** *structural/format* checks run on the **load path** (Persistence Spec §8, steps
1–6, all Errors). *Semantic* checks (below) run at **save** and are also available on demand for an
in-memory model; Warnings never block save.

## 2. Path normalization (prerequisite for several rules)

Before comparing or existence-checking paths, normalize to a **canonical comparison form**:

- resolve to absolute against the environment's base directory (the base is the environment file's
  directory; relative paths in the definition are relative to it);
- normalize separators (`\` and `/` unified);
- on Windows, case-fold for comparison (NTFS is case-insensitive);
- collapse `.`/`..` segments.

**Store the user's original path string; compare on the normalized form.** Normalization is for comparison
and existence checks only — it does not rewrite what is persisted (that would be derived data creeping into
intent, Risk R-P0-2).

## 3. Validation rules

### V1 — Duplicate UUT
- **Rule:** no two `units[]` entries may normalize to the same path.
- **Severity:** **Error.**
- **Behaviour:** save blocked; the message names both offending entries (original path strings). Rationale:
  a duplicate UUT is ambiguous intent; silent de-dup would hide a user mistake. (The caller may remove one
  and retry.)

### V2 — Invalid / non-existent path
- **Rule:** each `source_dirs`, `include_dirs`, and `units[].path` should resolve to an existing filesystem
  entry (dir for the first two, file for units).
- **Severity:** **Warning** (not Error).
- **Behaviour:** save allowed; each missing path is surfaced. Rationale: **P0 has no build step**, so a
  definition may legitimately reference paths not present on this machine yet (generated dirs, another
  checkout). A missing UUT file is surfaced more prominently than a missing include dir, but neither blocks.
  (Promotion to Error is a P2 concern, when build exists and paths must resolve.)

### V3 — Malformed path string
- **Rule:** a path entry must be a non-empty string without illegal characters for the platform.
- **Severity:** **Error.**
- **Behaviour:** save blocked; names the offending entry. Distinct from V2 (V2 = well-formed but absent;
  V3 = not a usable path at all).

### V4 — Invalid SearchList structure
- **Rule:** `search_list.source_dirs`, `include_dirs`, `defines` must each be a list of strings; `defines`
  entries match `NAME` or `NAME=VALUE` with a valid macro name.
- **Severity:** **Error** for structural/type violations; **Warning** for a syntactically odd but parseable
  define.
- **Behaviour:** structural Error blocks save; the Warning is surfaced.

### V5 — Missing compiler
- **Rule:** *not applicable in P0.*
- **Severity:** **Not evaluated.**
- **Behaviour:** P0 has no `compiler` field and no build; therefore "missing compiler" is **out of scope**
  and MUST NOT be raised in P0. It becomes a rule in **P2** when CompilerConfiguration and build are
  introduced. Documented here explicitly so an implementer does not add it prematurely (Risk R-P0-6).

### V6 — Empty environment
- **Rule:** an environment with a valid `name` but no `units` (and/or empty `search_list`).
- **Severity:** **Warning.**
- **Behaviour:** save allowed. Rationale: the lifecycle supports incremental configuration; a freshly
  created, not-yet-populated environment is valid-but-incomplete. (An environment with **no name** is a
  different case — see V9.)

### V7 — Version mismatch
- **Rule:** file `schema_version` vs reader `Rmax` (Persistence Spec §4).
- **Severity:** **Error** when `Fv > Rmax` (newer file). Older files are **not** an error — they migrate.
- **Behaviour:** newer-than-reader → refuse to load with an actionable message ("written by a newer version;
  upgrade CanDoIt"). Never silently down-convert or drop fields.

### V8 — Unknown fields
- **Rule:** keys not in the reader's known schema.
- **Severity:** **Info.**
- **Behaviour:** **preserve** (Persistence Spec §5); never reject a file for unknown keys. This is the
  forward-compatibility guarantee; treating unknown fields as an Error would break it. Note distinctly:
  unknown **keys** are preserved; known keys with **invalid values** follow the relevant Error/Warning rule.

### V9 — Missing required identity
- **Rule:** `id` and `name` must be present and non-empty; `object_kind` must equal the expected constant;
  `schema_version` must be a valid integer.
- **Severity:** **Error.**
- **Behaviour (load):** blocking structural error — the file cannot become a model. **Behaviour (create):**
  creating without a name is rejected; `id` is auto-generated (so it is never user-missing) — see Lifecycle
  Create.

### V10 — Corrupted file
- **Rule:** the file is not well-formed JSON, is truncated, or is not a CanDoIt environment (`object_kind`
  wrong/absent).
- **Severity:** **Error.**
- **Behaviour:** refuse to load; no partial model; precise message; if a `.bak` exists, offer recovery
  (reported, never silent) per Persistence Spec §7.

### V11 — Reserved-role value present (P1 forward-compat)
- **Rule:** `units[].role` present with a value other than `"UUT"` (a P1 concept).
- **Severity:** **Info.**
- **Behaviour:** **preserve, do not act.** P0 neither interprets nor edits non-UUT roles; the value
  round-trips untouched. (Prevents P1 scope leaking into P0 while keeping the file forward-compatible.
  Risk R-P0-6.)

## 4. Rule summary

| # | Rule | Severity | Blocks? |
|---|---|---|---|
| V1 | Duplicate UUT | Error | Yes (save) |
| V2 | Non-existent path | Warning | No |
| V3 | Malformed path string | Error | Yes (save) |
| V4 | Invalid SearchList structure | Error / Warning | Error blocks |
| V5 | Missing compiler | **N/A in P0** | — (P2) |
| V6 | Empty environment | Warning | No |
| V7 | Version newer than reader | Error | Yes (load) |
| V8 | Unknown fields | Info | No (preserve) |
| V9 | Missing required identity / bad kind/version type | Error | Yes (load) |
| V10 | Corrupted file | Error | Yes (load) |
| V11 | Non-UUT role value | Info | No (preserve) |

## 5. Reporting contract

- Every validation result carries: **rule id**, **severity**, a **human-readable message**, and a
  **locator** (which field/entry — e.g. the offending path string, the unit index).
- Validation returns the **full set** of results, not just the first, so a caller can present all problems
  at once (a single blocking Error still prevents save, but all Warnings/Infos are reported alongside).
- Validation is **pure**: it reads the model (and, for V2, the filesystem) and returns results; it never
  mutates the model or the files. In particular it never "auto-fixes" (e.g. never silently de-dups V1 or
  rewrites paths) — auto-fix would move derived decisions into the definition.
