# Entity: Symbol

## Purpose
The identity and binding base for every named program entity (functions, variables, types, enum constants, macros). `Symbol` gives the model one place to answer "what is this name, where is it defined, what links to it, and what is its linkage/scope" — independent of the concrete kind. Concrete entities (`Function`, `Variable`, `Typedef`, …) either *are* symbols or carry a `symbolRef`.

## Owner module
**Semantic Resolver** (binds names to symbols).

## Lifecycle
`Declared` → `Defined` (if a definition is found) → `Bound` (references linked) → immutable per revision. Undefined externals remain `Declared` and become stubbing candidates.

## Unique identifier
`id` = `"sym:<scope>/<name>[#signature-hash]"`. Example: `"sym:util.c/checksum#a1b2"`. The signature hash disambiguates overloads/redeclarations.

## Fields
> Plus common envelope fields.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `name` | string | Identifier as written | No | Yes | — | `"checksum"` |
| `symbolKind` | enum<Function, Variable, Type, EnumConstant, Macro, Label, Parameter, Field> | What the name denotes | No | Yes | — | `"Function"` |
| `linkage` | enum<External, Internal, None> | C linkage | No | Yes | `None` | `"External"` |
| `storage` | enum<Static, Extern, Auto, Register, ThreadLocal, None> | Storage class | Yes | No | `None` | `"Static"` |
| `scope` | enum<Global, File, Function, Block, Prototype> | Declaration scope | No | Yes | `Global` | `"Global"` |
| `isDefined` | bool | Definition present in the project | No | Yes | `false` | `true` |
| `binding` | enum<Strong, Weak> | Weak vs strong (neutral; profile maps `weak`) | No | Yes | `Strong` | `"Weak"` |
| `aliasOf` | Ref<Symbol> | Target when this is an alias | Yes | No | null | `"sym:util.c/__f"` |
| `declarationSpans` | list<SourceSpan> | All declaration sites | No | Yes | `[]` | `[{…}]` |
| `definitionSpan` | SourceSpan | The definition site (if defined) | Yes | No | null | `{…}` |
| `owningTU` | Ref<TranslationUnit> | TU that defines it (if any) | Yes | No | null | `"tu:src/util.c@default"` |
| `detailRef` | Ref<Function|Variable|Type|Macro> | The concrete entity carrying details | Yes | No | null | `"fn:util.c/checksum"` |

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| Function/Variable/Type/Macro | **One-to-One** | A symbol resolves to one concrete detail entity. |
| Reference | **One-to-Many** | A symbol has many use-sites. |
| Symbol (aliasOf) | **Many-to-One** | Weak/alias symbols point to a target. |
| TranslationUnit | **Many-to-One** | Defined within one TU. |
| Dependency | **One-to-Many** | Undefined externals seed dependencies. |

## Producers / Consumers
Semantic Resolver produces. Interface Analyzer (stubbable = external + undefined), Generators (linkage/binding for overrideable stubs), Reports/AI (symbol tables, find-usages).

## Serialization / Persistence
Canonical JSON in the Project Database, revision-scoped.

## Validation rules
- `isDefined=false` ⇒ `definitionSpan` null and `owningTU` null.
- `binding=Weak` requires `linkage=External`.
- `aliasOf` requires the target symbol to exist (or be an explicit external).
- `symbolKind` must match `detailRef`'s entity type.
