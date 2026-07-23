# Relationship Diagram

> **Version:** 1.1
> **Modified because:** Accepted Findings **AR-15**, **AR-21**, **AR-08**
> **Reason:** Add the `Diagnostic` entity and its attachment edges; add the `CompileCommand` value object between `BuildConfiguration` and `TranslationUnit`; explicitly mark which edges form **cycles** so every consumer knows where the Graph Traversal Contract applies.
> **Backward Compatibility:** **Additive.** No existing relationship changed.
> **Migration Notes:** See [MigrationNotes.md](../MigrationNotes.md).

Every IDM entity and its relationships. Cardinality notation: `1─1` one-to-one, `1─*` one-to-many, `*─1` many-to-one, `*─*` many-to-many. Composition (owns/embeds) marked `◆`. **(v1.1)** Cycle-capable edges are marked **⟲** — every traversal of these MUST follow [GraphTraversalContract.md](../Architecture/GraphTraversalContract.md).

---

## 1. Master entity-relationship map

```
                                   ┌─────────────┐
                                   │  Project    │
                                   └──────┬──────┘
        ┌───────────────┬─────────────────┼──────────────────┬───────────────────┐
     1─*│            1─*│              1─* │               1─*│                 1─*│
        ▼               ▼                 ▼                  ▼                    ▼
   ┌─────────┐   ┌──────────────┐  ┌───────────────┐  ┌──────────────┐    ┌──────────┐
   │  File   │   │BuildConfig   │  │TranslationUnit│  │TestEnvironment│    │  Report  │
   └────┬────┘   └──────┬───────┘  └───────┬───────┘  └──────┬───────┘    └────┬─────┘
     1─*│  ◆         *─1│                *─1│ ◆owns          ◆│                  │*─*
        ▼               ▼                   ▼                 │                  ▼
   ┌─────────┐   ┌──────────────┐   ┌──────────────┐         │            ┌──────────────┐
   │ Include │   │CompilerProfile│◀─*┤(profileRef)  │         │            │TestExecution │
   └─────────┘   └──────┬───────┘   └──────┬───────┘         │            └──────┬───────┘
                     read│(facts)        1─*│ owns symbols    │                1─1│
                         │                  ▼                 │                   ▼
                         │           ┌──────────────┐         │            ┌──────────────┐
                         │           │   Symbol     │         │            │CoverageResult│
                         │           └──────┬───────┘         │            └──────────────┘
                         │              1─1 │ detailRef       │
                         │       ┌──────────┼──────────┬──────┴─────┬───────────────┐
                         │    1─1▼        1─1▼       1─1▼         ◆  ▼            ◆  ▼
                         │  ┌────────┐ ┌─────────┐ ┌──────┐   ┌────────┐    ┌──────────┐
                         │  │Function│ │Variable │ │Macro │   │Dependency│   │  Stub    │
                         │  └───┬────┘ └────┬────┘ └──────┘   └────┬─────┘   └────┬─────┘
                         │  ◆   │ 1─*       │*─*(globals)          │1─1(satisfiedBy)  │
                         │      ▼           │                      └─────────────────┘
                         │ ┌─────────┐      │                    ┌──────────┐
                         │ │Parameter│      │              ◆1─1  │  Driver  │
                         │ └────┬────┘      │                    └──────────┘
                         │   *─1│ type      │              ◆1─*  ┌──────────────┐
                         │      ▼           │                    │ SkeletonTest │
   (all types derive ────┘ ┌─────────┐◀─────┘                    └──────┬───────┘
    size/align facts)      │  Type   │  *─1 type                     1─1│ filledInto
                           └────┬────┘                                  ▼
        ┌──────────┬───────────┼────────────┬──────────────┐    ┌──────────────┐
        ▼          ▼           ▼             ▼              ▼    │  TestCase    │
   Primitive   Pointer      Array      FunctionPointer  Struct  └──────┬───────┘
     Type       Type        Type          Type          Union      1─* │ executed
                                                         Enum          ▼
                                                        Typedef  ┌──────────────┐
                                                                 │TestExecution │
   ┌──────────┐   ┌──────────┐   ┌───────────┐                   └──────────────┘
   │Statement │   │Expression│   │ CallSite  │                   ┌──────────────┐
   └────┬─────┘   └────┬─────┘   └─────┬─────┘   AI (optional):  │  AIContext   │
   Function 1─*    Stmt cond 1─1   Function 1─*  reads snapshot  └──────┬───────┘
   (body summary)  (MC-DC atoms)  (call graph)   ─────────────────────* │ accepted → TestCase
   ┌──────────┐
   │Reference │  Symbol 1─* Reference   (find-usages, read/write classification, impact)
   └──────────┘
```

---

## 2. Relationship catalogue (typed cardinalities)

### Project structure
| From | Rel | To | Cardinality |
|---|---|---|---|
| Project | contains | File | 1─* ◆ |
| Project | contains | TranslationUnit | 1─* ◆ |
| Project | defines | BuildConfiguration | 1─* ◆ |
| Project | contains | TestEnvironment | 1─* ◆ |
| Project | accumulates | Report | 1─* |
| File | has outgoing | Include | 1─* ◆ |
| Include | resolves to | File | *─1 |
| TranslationUnit | spans | File | *─* |
| TranslationUnit | compiled under | BuildConfiguration | *─1 |
| TranslationUnit | uses | CompilerProfile | *─1 |
| BuildConfiguration | pins | CompilerProfile | *─1 |
| TranslationUnit | owns | Symbol/Function/Variable/Macro | 1─* ◆ |

### Type system
| From | Rel | To | Cardinality |
|---|---|---|---|
| Type | specialized by | Primitive/Pointer/Array/FunctionPointer/Struct/Union/Enum/Typedef | is-a |
| PointerType | points to | Type | *─1 |
| ArrayType | element of | Type | *─1 |
| FunctionPointerType | return/params | Type | *─1 each |
| Struct/Union | owns | Field | 1─* ◆ |
| Field | typed by | Type | *─1 |
| Enum | owns | EnumConstant | 1─* ◆ |
| Typedef | aliases | Type | *─1 |
| Variable/Parameter/Field/Function(return) | typed by | Type | *─1 |

### Symbols & code
| From | Rel | To | Cardinality |
|---|---|---|---|
| Symbol | resolves to | Function/Variable/Type/Macro | 1─1 |
| Symbol | used at | Reference | 1─* |
| Function | owns | Parameter | 1─* ◆ |
| Function | body summary | Statement | 1─* |
| Function | makes | CallSite | 1─* |
| Function | reads/writes | Variable (globals) | *─* |
| Statement | nests | Statement | 1─* (recursive) |
| Statement | condition | Expression | *─1 |
| Expression | operands | Expression | 1─* (recursive) |
| CallSite | caller | Function | *─1 |
| CallSite | callee | Function/Symbol | *─1 |
| CallSite | indirect via | FunctionPointerType | *─1 |

### Test domain
| From | Rel | To | Cardinality |
|---|---|---|---|
| TestEnvironment | tests | Function (UUT) | 1─* |
| TestEnvironment | owns | Dependency | 1─* ◆ |
| TestEnvironment | owns | Stub | 1─* ◆ |
| TestEnvironment | has | Driver | 1─1 ◆ |
| TestEnvironment | owns | SkeletonTest | 1─* ◆ |
| TestEnvironment | owns | TestCase | 1─* ◆ |
| Dependency | satisfied by | Stub | 1─1 |
| Dependency | arises from | CallSite | *─* |
| Stub | replaces | Symbol | *─1 |
| SkeletonTest | promoted to | TestCase | 1─1 |
| TestCase | programs | Stub | *─* |
| TestCase | executed as | TestExecution | 1─* |
| TestExecution | produced | CoverageResult | 1─1 |
| TestExecution | aggregated into | Report | *─* |
| CoverageResult | anchors to | Statement | 1─* |
| AIContext | advises about | Environment/Function/Skeleton/Execution/Report | *─1 |
| AIContext | accepted into | TestCase | 1─* |

---

## 3. The canonical containment chain (the "example" from the brief)

```
Project ◆─* TranslationUnit ◆─* Function ◆─* Parameter
                                   │ 1─* Statement 1─* Expression
                                   │ *─* Variable ── typed by ──▶ Type
                                   └ 1─* CallSite ── builds ──▶ Call Graph
TestEnvironment(UUT=Function) ◆─* {Dependency ▶ Stub, Driver, SkeletonTest, TestCase}
TestCase 1─* TestExecution 1─1 CoverageResult ─▶ Report
```

---

---

## 3a. v1.1 additions

### Diagnostic (AR-15) — the cross-cutting entity
```
                          ┌──────────────┐
                          │  Diagnostic  │   (normalized, deterministic, never AI-produced)
                          └──────┬───────┘
                            *─1  │ scopeRef (exactly one scope)
   ┌──────────┬──────────┬───────┼─────────┬──────────────┬──────────────────┐
   ▼          ▼          ▼       ▼         ▼              ▼                  ▼
TranslationUnit  File  Function  TestEnvironment  TestExecution  BuildConfiguration  Project
   │                                                                                    │
   └── 1─* diagnostics ────────────────────────────────────────── Report *─* ──────────┘
                                                        (rolls up; localizes at render)
   Diagnostic *─1 File   (via primarySpan.fileRef)
   Diagnostic *─1 Symbol (optional subject)
```
| From | Rel | To | Cardinality |
|---|---|---|---|
| TranslationUnit | has | Diagnostic | **1─*** |
| Report | rolls up | Diagnostic | ***─*** |
| Diagnostic | scoped to | TU / File / Function / TestEnvironment / TestExecution / BuildConfiguration / Project | ***─1** |
| Diagnostic | anchored at | File (via `SourceSpan`) | ***─1** |
| Diagnostic | concerns | Symbol | ***─1** (optional) |
| **AIContext** | **→ Diagnostic** | **FORBIDDEN** | AI never produces a Diagnostic (OI6) |

### CompileCommand (AR-21) — per-TU build settings
```
BuildConfiguration ◆──* CompileCommand (value object: file + variantKey + neutral defines/includes)
                             │ 1─1
                             ▼
                        TranslationUnit   id = tu:<file>@<config>[#<variantKey>]
                        (effectiveDefines / effectiveIncludeDirs = config defaults ⊕ command)
```
| From | Rel | To | Cardinality |
|---|---|---|---|
| BuildConfiguration | owns | CompileCommand | **1─*** ◆ (embedded value object — **not** a new entity) |
| CompileCommand | targets | File | ***─1** |
| CompileCommand | produces | TranslationUnit | **1─1** (same file + different `variantKey` ⇒ distinct TU) |

### LayoutRules (AR-17) — layout is data + strategy, not core code
```
CompilerProfile ──(data: Abi + LayoutRules)──▶ ILayoutStrategy ──(computes)──▶ Struct/Union layout
                                                  ▲                                    ▲
                                    (plugin behavior)                    Semantic Resolver STORES
                                                                         the result; computes nothing
```

---

## 3b. Cycle-capable edges (AR-08) — where the traversal contract binds

| Graph | Cycle-capable edge | Real-world cause |
|---|---|---|
| **Call** ⟲ | `Function → CallSite → Function` | direct & mutual recursion |
| **Reference** ⟲ | `Symbol.aliasOf → Symbol` | alias chains |
| **Type** ⟲ | `Struct/Union.fields[].type`, `PointerType.pointee`, `Typedef.underlyingType` | `struct node { struct node *next; }`; mutually-recursive types; (typedef cycles are **illegal** ⇒ escalate to a `Diagnostic`) |
| **Statement** | `parent`/`children` | tree, but **unbounded depth** ⇒ still bound by the contract |
| **Expression** | `operands` | tree, but **unbounded depth** ⇒ still bound by the contract |
| **Include** ⟲ | `Include.resolvedFile → File → Include` | mutually-including headers behind guards |

Every consumer listed in `GraphTraversalContract.md §3` walks these via the shared traversal service: visited set, depth/node bounds, iterative walk, deterministic order.

---

## 4. Cross-cutting notes
- **Type interning:** many entities point to the *same* `Type` id (value semantics), so `*─1` toward `Type` is pervasive.
- **CompilerProfile isolation:** only `BuildConfiguration`/`TranslationUnit` reference it; every other entity consumes *facts* (sizes, neutral tags), never the profile itself — this is what keeps the model compiler-independent.
- **AI isolation:** `AIContext` only points *inward* (reads scopes) and *forward* (accepted → TestCase). No authoritative entity points *to* it as a dependency.
