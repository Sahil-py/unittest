# Entity: File

## Purpose
Represents one physical file discovered in the project (C source, header, assembly, library, or linker/build script). It is the anchor for `SourceSpan`s and the unit of incremental-change detection.

## Owner module
**Project Scanner** (discovers) → **Project Database** (persists). Content hashing enables incremental invalidation.

## Lifecycle
`Discovered` → `Hashed` → `Classified` → participates in a `TranslationUnit`. On content change the hash changes, marking the file (and dependent TUs/symbols) dirty.

## Unique identifier
`id` = `"file:<project-relative-path>"`. Example: `"file:src/util.c"`. Identity is the path; content is tracked by `contentHash`.

## Fields
> Plus common envelope fields.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `path` | string | Project-relative canonical path | No | Yes | — | `"src/util.c"` |
| `absolutePath` | string | Absolute path at scan time | Yes | No | null | `"C:/proj/src/util.c"` |
| `kind` | enum<CSource, CppSource, Header, Assembly, Library, Script, Other> | File classification | No | Yes | `Other` | `"CSource"` |
| `contentHash` | Hash | Hash of file bytes (incremental key) | No | Yes | — | `"sha256:9f2a…"` |
| `sizeBytes` | uint | File size | No | Yes | `0` | `20831` |
| `encoding` | enum<UTF8, Latin1, ShiftJIS, Other> | Detected text encoding | Yes | No | `UTF8` | `"UTF8"` |
| `lastModified` | timestamp | Filesystem mtime at scan | Yes | No | null | `"2026-07-10T12:00:00Z"` |
| `includedBy` | list<Ref<File>> | Files that `#include` this one | Yes | No | `[]` | `["file:src/util.c"]` |
| `includes` | list<Ref<Include>> | `#include` edges originating here | Yes | No | `[]` | `["inc:util.c#3"]` |

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| Project | **Many-to-One** | Every File belongs to one Project. |
| TranslationUnit | **Many-to-Many** | A header participates in many TUs; a TU spans many files. |
| Include | **One-to-Many** | A File has many outgoing include edges. |
| Symbol / Function / Variable | **One-to-Many** | Definitions are anchored to a File via `SourceSpan`. |

## Producers
Project Scanner (create/classify/hash).

## Consumers
Preprocessor & Parser (read bytes), Coverage & Report (source display via `SourceSpan`), Interface Analyzer (dependency origins), incremental engine (dirty detection).

## Serialization
Canonical JSON metadata only; **file bytes are not stored in the IDM** — they live on disk / in the Artifact Store snapshot and are referenced by `contentHash`.

## Persistence
Project Database (metadata), revision-scoped. Byte content is not an IDM responsibility.

## Validation rules
- `path` unique within a Project.
- `contentHash` required and consistent with `sizeBytes`.
- `kind` must be resolvable; `Header` files must not be listed as a TU root.
