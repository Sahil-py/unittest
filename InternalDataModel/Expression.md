# Entity: Expression

## Purpose
An expression summary, primarily the **conditions** that drive decisions (for branch and MC-DC coverage) and the operands of `CallSite`s. As with `Statement`, the IDM keeps a coverage/analysis-oriented summary — operator kind, operands, sub-conditions — not a full evaluable tree, so it stays parser-independent and compact.

## Owner module
**Parser** (structure) → **Semantic Resolver** (types/operands).

## Lifecycle
`Parsed` → `Lowered` → referenced by `Statement.controllingExpression`, `CallSite.arguments`, and MC-DC analysis. Rebuilt on re-parse.

## Unique identifier
`id` = `"expr:<file>#<startLine>:<startCol>"`. Example: `"expr:util.c#12:7"`.

## Fields
> Plus common envelope fields.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `exprKind` | enum<Literal, Identifier, Unary, Binary, Logical, Relational, Assignment, Call, Cast, Member, Index, Conditional, Comma, IntrinsicCall, Other> | Neutral operator category | No | Yes | — | `"Logical"` |
| `span` | SourceSpan | Source extent | No | Yes | — | `{…}` |
| `resultType` | Ref<Type> | Resolved type of the expression | Yes | No | null | `"type:prim:bool"` |
| `operator` | string | Neutral operator token (`&&`, `==`, `+`) | Yes | No | null | `"&&"` |
| `operands` | list<Ref<Expression>> | Sub-expressions | Yes | No | `[]` | `["expr:util.c#12:7","expr:util.c#12:14"]` |
| `referencedSymbol` | Ref<Symbol> | For identifier/call expressions | Yes | No | null | `"sym:util.c/g_flag"` |
| `isConditionAtom` | bool | A leaf boolean condition (MC-DC input) | No | Yes | `false` | `true` |
| `constantValue` | JsonValue | Folded constant, if determinable | Yes | No | null | `null` |

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| Expression (operands) | **One-to-Many / recursive** | Sub-expression tree (summary depth). |
| Type (result) | **Many-to-One** | Resolved result type. |
| Symbol | **Many-to-One** | Identifier/call target. |
| Statement | **One-to-Many** | Used as controlling conditions. |
| CallSite | **One-to-Many** | Call arguments are expressions. |

## Producers / Consumers
Parser + Resolver produce. Coverage Engine uses `isConditionAtom` sub-expressions for **MC-DC**; Interface Analyzer reads call arguments; AI/Reports may show conditions. Generators generally do not evaluate expressions (they use interface types, not bodies).

## Serialization / Persistence
Canonical JSON summary; depth is bounded to what coverage/analysis needs (full evaluable ASTs are not persisted). Project Database, revision-scoped.

## Validation rules
- Logical/Relational expressions must have ≥1 operand; `isConditionAtom` leaves have none.
- `IntrinsicCall` expressions carry the intrinsic name in `referencedSymbol`/`metadata` (recognized via the profile, but stored neutrally).
- `resultType` resolves within the revision when present.
