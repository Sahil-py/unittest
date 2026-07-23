# Entity: Include

## Purpose
Represents one resolved `#include` directive — an edge from a including file to the included file, with the resolution outcome. Captures the include graph used for translation-unit closure and impact analysis. It is compiler-independent: *how* the path was resolved is governed by the profile's include-search policy, but the recorded result is neutral.

## Owner module
**Preprocessor** (resolves includes using `CompilerProfile.IncludeSearch`).

## Lifecycle
`Requested` (directive seen) → `Resolved`/`Unresolved` (search performed) → part of a `TranslationUnit`'s closure. Re-resolved when include paths or file content change.

## Unique identifier
`id` = `"inc:<from-file>#<line>"`. Example: `"inc:src/util.c#3"`.

## Fields
> Plus common envelope fields.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `fromFile` | Ref<File> | File containing the directive | No | Yes | — | `"file:src/util.c"` |
| `rawSpec` | string | The text inside the directive | No | Yes | — | `"util.h"` |
| `style` | enum<Quoted, Angled> | `"..."` vs `<...>` | No | Yes | — | `"Quoted"` |
| `resolvedFile` | Ref<File> | The file the include resolved to | Yes | No | null | `"file:inc/util.h"` |
| `resolvedVia` | enum<CurrentDir, IncludeDir, EnvPath, SystemDefault, PreInclude, Unresolved> | Which search step matched | No | Yes | `Unresolved` | `"IncludeDir"` |
| `searchOrderIndex` | int | Index in the ordered search that matched | Yes | No | null | `1` |
| `span` | SourceSpan | Location of the directive | No | Yes | — | `{…}` |
| `isSystem` | bool | Resolved from a system/default path | No | Yes | `false` | `false` |

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| File (from) | **Many-to-One** | Many includes originate from one file. |
| File (resolved) | **Many-to-One** | Many includes may resolve to the same header. |
| TranslationUnit | **Many-to-One** | Includes contribute to a TU's closure. |

## Producers
Preprocessor.

## Consumers
TranslationUnit assembly, incremental impact analysis (header change → dependent TUs), Interface Analyzer (dependency origins), Reports (missing-include diagnostics).

## Serialization
Canonical JSON.

## Persistence
Project Database, revision-scoped.

## Validation rules
- `resolvedVia = Unresolved` ⇔ `resolvedFile` is null (and a diagnostic is emitted).
- `resolvedFile`, when present, must be a `File` of `kind = Header` (or CSource for inlined includes).
- The `resolvedVia` value must be consistent with the profile's declared include-search order — but the enum itself is compiler-neutral.
