# Entity: Project

## Purpose
The root aggregate of one CAN Do It testing project. Everything else is reachable from a `Project`. It ties source files, a build configuration, the semantic model, test environments, and reports to a specific compiler profile and revision history.

## Owner module
**Project Database** (created on Import; the Workflow Engine drives its population).

## Lifecycle
`Created` (on Import) → `Populated` (after parse + lowering) → `Active` (tests run against it) → revisioned continuously. A Project is never deleted implicitly; retiring it retires all owned entities.

## Unique identifier
`id` = `"proj:<slug>"` where `<slug>` is a stable, user-independent hash of the canonical project root path + name. Example: `"proj:ivi_headunit"`.

## Fields
> Plus the common envelope fields from `README.md §2.1`.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `name` | string | Human-readable project name | No | Yes | — | `"IVI Head Unit"` |
| `rootPaths` | list<string> | Canonical source root directories | No | Yes | — | `["src/","inc/"]` |
| `activeBuildConfig` | Ref<BuildConfiguration> | The currently selected build configuration | No | Yes | — | `"bcfg:ivi/default"` |
| `buildConfigs` | list<Ref<BuildConfiguration>> | All defined build configurations | No | Yes | `[]` | `["bcfg:ivi/default"]` |
| `files` | list<Ref<File>> | All files in the project | No | Yes | `[]` | `["file:src/util.c"]` |
| `translationUnits` | list<Ref<TranslationUnit>> | All translation units | No | Yes | `[]` | `["tu:src/util.c"]` |
| `testEnvironments` | list<Ref<TestEnvironment>> | Test environments defined in this project | No | Yes | `[]` | `["env:util/checksum"]` |
| `reports` | list<Ref<Report>> | Reports generated for this project | Yes | No | `[]` | `["report:2026_0007"]` |
| `currentRevision` | RevisionId | Latest committed revision | No | Yes | — | `"rev_2026_0007"` |
| `createdAt` | timestamp | Creation time | No | Yes | — | `"2026-07-13T09:00:00Z"` |

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| BuildConfiguration | **One-to-Many** | A Project has many configs; exactly one is active. |
| File | **One-to-Many** | Project contains files. |
| TranslationUnit | **One-to-Many** | Project contains TUs. |
| TestEnvironment | **One-to-Many** | Project contains test environments. |
| Report | **One-to-Many** | Project accumulates reports. |
| CompilerProfile | **Many-to-One** (via BuildConfiguration) | Project pins a profile through its active config; never directly. |

## Producers
Project Scanner / Workflow Engine (create), Project Database (persist), all L3 modules (append owned children by reference).

## Consumers
Every module — it is the entry point to the model. UI/CLI list projects; the Workflow Engine iterates a Project's TUs and environments.

## Serialization
Canonical JSON. Child collections are stored as `Ref<>` lists (not embedded) to keep the aggregate small and enable lazy loading.

## Persistence
Project Database, revision-scoped. The Project record is the anchor of every snapshot.

## Validation rules
- `activeBuildConfig` must be one of `buildConfigs`.
- All `Ref<>` collections must resolve within `currentRevision`.
- `rootPaths` must be non-empty and canonicalized (absolute or project-relative, no `..`).
- A Project must reference **exactly one** active `CompilerProfile` transitively (through the active config).
