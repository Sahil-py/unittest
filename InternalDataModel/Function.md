# Entity: Function

## Purpose
A function: its signature (parameters + return), definition presence, body **summary** (statements/branches for coverage anchoring and complexity, not a full AST), and its role as a **Unit Under Test candidate**. The central entity the whole test workflow revolves around. Interrupt/trap/inline nature is neutral `metadata` from the profile.

## Owner module
**Semantic Resolver**.

## Lifecycle
`Declared` → `Defined` → `Analyzed` (params/direction, call sites, references, complexity) → available as a UUT → immutable per revision.

## Unique identifier
`id` = `"fn:<scope>/<name>[#signature-hash]"`. Example: `"fn:util.c/checksum"`.

## Fields
> Plus common envelope fields. Backed by a `Symbol` (`symbolRef`).

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `symbolRef` | Ref<Symbol> | Backing symbol | No | Yes | — | `"sym:util.c/checksum"` |
| `name` | string | Function name | No | Yes | — | `"checksum"` |
| `returnType` | Ref<Type> | Return type (`void` allowed) | No | Yes | — | `"type:prim:uint:32"` |
| `parameters` | list<Ref<Parameter>> | Ordered parameters | No | Yes | `[]` | `["param:fn:util.c/checksum#0"]` |
| `isVariadic` | bool | Has `...` | No | Yes | `false` | `false` |
| `isDefined` | bool | Body present in project | No | Yes | `false` | `true` |
| `isEntryCandidate` | bool | Eligible to be a UUT entry | No | Yes | `true` | `true` |
| `signatureText` | string | Neutral rendered signature | No | Yes | — | `"uint32 checksum(const char* data, uint32 n)"` |
| `bodySpan` | SourceSpan | Body extent (for coverage) | Yes | No | null | `{…}` |
| `statements` | list<Ref<Statement>> | Top-level statement summary | Yes | No | `[]` | `["stmt:util.c#12"]` |
| `callSites` | list<Ref<CallSite>> | Calls made by this function | Yes | No | `[]` | `["call:util.c#15"]` |
| `readsGlobals` | list<Ref<Variable>> | Globals read (inputs) | Yes | No | `[]` | `["var:util.c/g_table"]` |
| `writesGlobals` | list<Ref<Variable>> | Globals written (outputs) | Yes | No | `[]` | `["var:util.c/g_counter"]` |
| `cyclomaticComplexity` | uint | Complexity metric | Yes | No | null | `4` |
| `roleMetadata` | map | Neutral role facts (e.g. `{"isr":{"vector":48}}`) | Yes | No | `{}` | `{"inline":true}` |

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| Parameter | **One-to-Many** (composition) | Owns its parameters. |
| Type (return) | **Many-to-One** | One return type. |
| Statement | **One-to-Many** | Body statement summary. |
| CallSite | **One-to-Many** | Calls it makes. |
| Variable (globals) | **Many-to-Many** | Reads/writes globals. |
| Symbol | **One-to-One** | Identity/linkage. |
| TestEnvironment | **One-to-Many** | A function may be the UUT of environments. |
| CallSite (as callee) | **One-to-Many** | Others call it (call graph in-edges). |

## Producers / Consumers
Semantic Resolver produces. Interface Analyzer builds the interface + stub set from `callSites`/globals; Generators use the signature/params; Coverage anchors to `bodySpan`/`statements`; Reports show pass/fail per function.

## Serialization / Persistence
Canonical JSON; `parameters`/`statements`/`callSites` stored as refs. Project Database, revision-scoped. The full body AST is **not** stored (transient).

## Validation rules
- `parameters` indices contiguous; `isVariadic` ⇔ a variadic-tail parameter exists.
- `isDefined=false` ⇒ `bodySpan`/`statements` empty and the function is a stub candidate.
- `readsGlobals`/`writesGlobals` derived from `Reference`s within the function's call-graph slice.
- `roleMetadata` holds neutral, profile-derived facts only (no compiler keyword as behavior).
