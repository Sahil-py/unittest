# Entity: Statement

## Purpose
A structural statement inside a function body — the **unit of statement coverage** and the anchor for branch/decision points. The IDM deliberately stores a **coverage-oriented summary** (kind + span + child branches), not a full executable AST: enough to map coverage and reason about control flow, parser-independent.

## Owner module
**Parser** (structure) → **Semantic Resolver** (annotates) → lowered to DB.

## Lifecycle
`Parsed` → `Lowered` (assigned a stable span-based id) → referenced by `CoverageResult`. Rebuilt on TU re-parse.

## Unique identifier
`id` = `"stmt:<file>#<startLine>:<startCol>"`. Example: `"stmt:util.c#12:3"`. Span-based ids stay stable across unrelated edits.

## Fields
> Plus common envelope fields.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `function` | Ref<Function> | Enclosing function | No | Yes | — | `"fn:util.c/checksum"` |
| `statementKind` | enum<Compound, If, Switch, For, While, DoWhile, Return, Expression, Declaration, Break, Continue, Goto, Label, AsmOpaque, Other> | Control category | No | Yes | — | `"If"` |
| `span` | SourceSpan | Source extent | No | Yes | — | `{…}` |
| `parent` | Ref<Statement> | Enclosing statement | Yes | No | null | `"stmt:util.c#10:1"` |
| `children` | list<Ref<Statement>> | Nested statements | Yes | No | `[]` | `["stmt:util.c#13:5"]` |
| `controllingExpression` | Ref<Expression> | Condition for If/Switch/loops | Yes | No | null | `"expr:util.c#12:7"` |
| `branchCount` | uint | Number of outgoing branches (for branch coverage) | Yes | No | `0` | `2` |
| `isDecisionPoint` | bool | Contributes to branch/MC-DC | No | Yes | `false` | `true` |

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| Function | **Many-to-One** | Belongs to one function. |
| Statement (parent/children) | **One-to-Many / recursive** | Nesting tree. |
| Expression | **Many-to-One** | Controlling condition. |
| CoverageResult | **One-to-Many** | Coverage records reference statements/branches. |

## Producers / Consumers
Parser emits structure; Resolver annotates decision points. Coverage Engine maps executed probes to statements/branches; Reports highlight covered/uncovered lines; complexity uses decision counts.

## Serialization / Persistence
Canonical JSON summary (no full expression trees except controlling conditions). Project Database, revision-scoped. `AsmOpaque` statements are recorded as opaque spans (inline assembly is never interpreted).

## Validation rules
- `controllingExpression` present iff `statementKind ∈ {If, Switch, For, While, DoWhile}` (For may be null).
- `isDecisionPoint` ⇔ `branchCount ≥ 2` or a boolean-condition statement.
- `span` must lie within the enclosing `Function.bodySpan`.
