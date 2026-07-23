# AST — Contracts, Shape & Lifetime

The AST is the **compiler-neutral** intermediate representation produced by the Parser and consumed by the Semantic Resolver and the DB-lowering step. It is defined entirely in **L0 Contracts** so no module owns a private node type that leaks across boundaries.

---

## 1. Design rules

- **Neutral:** node types encode *C language* concepts, not compiler concepts. Compiler-specific facts ride as **metadata bags** and typed `extensions` on nodes, populated from the Profile — never as bespoke node subclasses like `TaskingNearVarDecl`.
- **Immutable after parse:** the Parser produces an immutable tree; the Semantic Resolver produces an **annotated copy** (or a side-table of resolutions keyed by node id) rather than mutating.
- **Transient:** the AST's job ends at DB lowering. It is not the system of record (the **Project Database** is). See §Lifetime.
- **Visitor-friendly:** traversal via a stable `IAstVisitor`, so new analyses don't modify node types (Open/Closed).

---

## 2. Node contract (L0)

```csharp
interface IAstNode {
    NodeId Id { get; }
    NodeKind Kind { get; }               // TranslationUnit, FunctionDecl, ParamDecl, RecordDecl,
                                          // FieldDecl, EnumDecl, TypedefDecl, VarDecl, MacroDef,
                                          // Stmt*, Expr*, CallExpr, AsmStmt, AttributeNode, ...
    SourceSpan Span { get; }             // file, start/end (line,col) — for coverage & reports
    IReadOnlyList<IAstNode> Children { get; }
    IMetadataBag Metadata { get; }       // profile-derived: placement, qualifiers, section, coreAssoc
    IReadOnlyList<ExtensionAnnotation> Extensions { get; } // attributes/qualifiers kept per policy
}

record ExtensionAnnotation(ExtensionKind Kind, string Name, HandlingPolicy Policy, object? Data);

interface IAstVisitor<TResult> { TResult Visit(IAstNode node); }   // double-dispatch by Kind
interface IAstFactory { /* creates nodes; the ONLY way the parser builds the tree */ }
```

### Representative node families
- **Declarations:** `TranslationUnit`, `FunctionDecl` (signature, body?, storage, qualifiers), `ParamDecl`, `VarDecl`, `RecordDecl` (struct/union + packing metadata), `FieldDecl` (bit-field width, offset after resolve), `EnumDecl`, `TypedefDecl`, `MacroDef`.
- **Types (as a resolved side-model):** `TypeRef` → `{ BuiltinType | PointerType | ArrayType | RecordType | EnumType | FunctionType | QualifiedType }` with `size/align` filled by the Semantic Resolver from `Abi`.
- **Statements/Expressions:** standard C set, plus `AsmStmt` (opaque template + operand lists) and `CallExpr` (which the Intrinsic tagging step may mark `intrinsic=true`).
- **Extension carriers:** `AttributeNode`, `ExtensionQualifierNode` — used only when policy is `KeepInAst`.

---

## 3. How compiler extensions appear (examples, neutral)

| Source construct | AST representation (neutral) |
|---|---|
| `int __near v;` | `VarDecl{name:v, type:int, metadata:{placement:"near", space:"near"}}` (qualifier dropped per policy, kept as metadata) |
| `struct __packed__ {…}` | `RecordDecl{extensions:[{Attribute,"packed",Transform}], metadata:{packed:true}}` |
| `void __interrupt(0x30) isr(void)` | `FunctionDecl{name:isr, metadata:{isr:{kind:"interrupt", vector:0x30}}}` |
| `x = __min(4,5);` | `CallExpr{callee:__min, args:[4,5], metadata:{intrinsic:true}}` (tagged from `Intrinsics`) |
| `__asm("mul %0,%1,%2":…)` | `AsmStmt{template:"mul %0,%1,%2", outputs:[…], inputs:[…], clobbers:[…]}` (never interpreted) |

The *same* node kinds serve GCC/IAR/TI — only the metadata values differ, sourced from each compiler's Profile. This is what keeps every downstream consumer compiler-agnostic.

---

## 4. Who uses the AST (Q8)

| Module | Relationship |
|---|---|
| **Parser** | **Produces** the AST (only writer, via `IAstFactory`). |
| **Semantic Resolver** | **Consumes + annotates** (names, types, layout) — produces the resolved model. |
| **DB Lowering** | **Last consumer** — lowers AST + resolutions into the canonical DB model, then the AST may be released. |
| Everyone else (Interface Analyzer, Generators, Build, Executor, Coverage, Report, AI) | **Do NOT touch the AST.** They use the **DB's lowered model**. |

Rationale: keeping the AST behind the DB means downstream code depends on a **stable, queryable, versioned** model rather than a volatile tree — and cross-module contracts never leak node objects.

---

## 5. Lifetime

```
Parse ──▶ AST(immutable) ──▶ Resolve(annotations) ──▶ Lower into DB ──▶ [AST discarded / cached blob]
   │                                                        │
   └── transient, per-TU, in-memory                         └── canonical, persisted, queryable
```

- **Default:** AST lives only long enough to be lowered; it is then dropped to bound memory on large projects.
- **Optional cache:** a serialized AST blob may be stored in the Artifact Store keyed by `(file hash, profile id, options)` to accelerate incremental re-parse — a performance optimization, not a system of record.
- **Incremental:** on file edit, only that TU's AST is rebuilt; the DB lowering updates just the affected symbols (see `DataFlow.md §3`).

---

## 6. C++ note
A future C++ front-end reuses `IAstNode`/`IAstVisitor` with additional `NodeKind`s (classes, templates, namespaces, overloads). Downstream consumers still see the lowered DB model, so Interface Analysis/Generators need only incremental extension, not redesign.

---

## 7. Invariants
- **A1** AST node types live in L0 only; no module defines private cross-boundary node types.
- **A2** AST is immutable post-parse; resolution is additive (annotations/side-tables).
- **A3** Compiler specifics are metadata, never node subtypes.
- **A4** No consumer beyond the Resolver + Lowering references the AST.
