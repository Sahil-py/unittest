# Module Dependency Matrix

Who may depend on whom. Derived from Architecture v1.1 `ModuleDependency.md` — this document **restates** it at contract granularity; it does not change it.

**Legend:** ✅ allowed · ❌ **forbidden** (architecture test fails the build) · ⬜ n/a (self)

---

## 1. The matrix

Rows = **depends on** → Columns. Read: *"row X may depend on column Y?"*

| ↓ depends on → | Scan | Detect | Profile | Plugin | Diag | KModel | SrcRes | Lexer | Parser | SemRes | CallGr | DepAn | IfcAn | Stub | Driver | Skel | CompAd | LinkAd | Build | Runner | Cover | Report | **AI** |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| **IProjectScanner** | ⬜ | ❌ | ✅ | ✅ | ✅ | ✅ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ |
| **ICompilerDetector** | ❌ | ⬜ | ✅ | ✅ | ✅ | ✅ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ✅¹ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ |
| **ICompilerProfileManager** | ❌ | ❌ | ⬜ | ✅ | ✅ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ |
| **IPluginManager** | ❌ | ❌ | ❌ | ⬜ | ✅ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ |
| **IDiagnosticService** | ❌ | ❌ | ❌ | ❌ | ⬜ | ✅ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ |
| **IProjectKnowledgeModel** | ❌ | ❌ | ❌ | ❌ | ✅ | ⬜ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ |
| **ISourceResolver** | ❌ | ❌ | ✅ | ❌ | ✅ | ✅ | ⬜ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ |
| **ILexer** | ❌ | ❌ | ✅ | ❌ | ✅ | ❌ | ❌ | ⬜ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ |
| **IParser** | ❌ | ❌ | ✅ | ❌ | ✅ | ❌ | ❌ | ✅ | ⬜ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ |
| **ISemanticResolver** | ❌ | ❌ | ✅ | ❌ | ✅ | ✅ | ❌ | ❌ | ✅ | ⬜ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ |
| **ICallGraphAnalyzer** | ❌ | ❌ | ❌ | ❌ | ✅ | ✅ | ❌ | ❌ | ❌ | ❌ | ⬜ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ |
| **IDependencyAnalyzer** | ❌ | ❌ | ✅ | ❌ | ✅ | ✅ | ❌ | ❌ | ❌ | ❌ | ✅ | ⬜ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ |
| **IInterfaceAnalyzer** | ❌ | ❌ | ❌ | ❌ | ✅ | ✅ | ❌ | ❌ | ❌ | ❌ | ✅ | ✅ | ⬜ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ |
| **IStubGenerator** | ❌ | ❌ | ✅ | ✅² | ✅ | ✅ | ❌ | ❌ | ❌ | ❌ | ❌ | ✅ | ✅ | ⬜ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ |
| **IDriverGenerator** | ❌ | ❌ | ✅ | ✅² | ✅ | ✅ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ✅ | ✅ | ⬜ | ❌ | ❌ | ❌ | ❌ | ❌ | ✅³ | ❌ | ❌ |
| **ISkeletonGenerator** | ❌ | ❌ | ✅ | ❌ | ✅ | ✅ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ✅ | ✅ | ❌ | ⬜ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ |
| **ICompilerAdapter** | ❌ | ❌ | ✅ | ❌ | ✅ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ⬜ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ |
| **ILinkerAdapter** | ❌ | ❌ | ✅ | ❌ | ✅ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ⬜ | ❌ | ❌ | ❌ | ❌ | ❌ |
| **ITestEnvironmentBuilder** | ❌ | ❌ | ✅ | ✅ | ✅ | ✅ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ✅⁴ | ❌ | ❌ | ❌ | ✅ | ✅ | ⬜ | ❌ | ✅³ | ❌ | ❌ |
| **ITestRunner** | ❌ | ❌ | ❌ | ✅ | ✅ | ✅ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ⬜ | ✅⁵ | ❌ | ❌ |
| **ICoverageProvider** | ❌ | ❌ | ✅ | ✅ | ✅ | ✅ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ⬜ | ❌ | ❌ |
| **IReportGenerator** | ❌ | ❌ | **❌**⁶ | ✅ | ✅ | ✅ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ⬜ | ❌⁷ |
| **IAIProvider** | ❌ | ❌ | **❌** | ✅ | **❌**⁸ | ✅⁹ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ❌ | ⬜ |

**Notes**
1. `ICompilerDetector` may *request* a `Probe()` (timeout-bounded), not compile.
2. Generators resolve `IEmitDialect` (a plugin capability) through the Plugin Host.
3. **Coverage *requirements* only** (which metrics / instrument these sources) — **never** coverage decoding.
4. Only `ValidateReadyToBuild` (the build gate).
5. Runner **hands the raw stream** to Coverage; it does not decode it.
6. **`IReportGenerator` must NOT depend on `ICompilerProfileManager`** — reports are compiler-independent (`ReportEngine.md`).
7. AI content reaches reports as **`AIContext` data**, never as a call.
8. **AI may not raise `Diagnostic`s** (OI6 — `IDiagnosticService` rejects AI-origin).
9. **Read-only snapshot only.**

---

## 2. The seven forbidden edges (architecture tests)

| # | Forbidden edge | Why | Source |
|---|---|---|---|
| **F1** | **Any deterministic module → `IAIProvider`** | The pipeline must run with AI uninstalled | ADR-004, invariant **D2** |
| **F2** | **Core → a compiler name / raw flag** | Compiler variance is data (Profile) or plugin behavior | ADR-001, ADR-002 |
| **F3** | **Anything below L2 → the AST** (i.e. AST escaping L2) | The DB is the system of record | ADR-003 |
| **F4** | **`IReportGenerator` → `ICompilerProfileManager` / AST** | Reports must be compiler-independent | `ReportEngine.md` |
| **F5** | **`ISemanticResolver` → layout arithmetic** | Layout is a profile-selected strategy | **ADR-010** |
| **F6** | **Any module → hand-rolled recursion over the 6 graphs** | Cycles + unbounded depth | **ADR-011** |
| **F7** | **Any module → its own error type** | `Diagnostic` is the only error shape | **ADR-008**, OI6 |

Plus the structural rules from `ModuleDependency.md`: **L3 peers never call each other** — they meet through the **Project Database** (the data plane) and the **event bus**. Every generator↔analyzer relationship in the matrix above is a *read* of published data, not a peer call.

---

## 3. Layer view (no upward edges, ever)

```
L4  AI Advisor                                   ← side-car; nothing depends on it
     │ reads snapshot (read-only)
─────┼──────────────────────────────────────────────────────────────────
L3  InterfaceAnalyzer · Generators · Builder · Runner · Coverage · Reports
     │            ↑ all meet through ↓
     │        ══ Project Database (data plane) ══   + Diagnostic Service
─────┼──────────────────────────────────────────────────────────────────
L2  SourceResolver → Lexer → Parser → SemanticResolver   (AST lives and dies here)
─────┼──────────────────────────────────────────────────────────────────
L1  ProjectScanner · CompilerDetector · ProfileManager · PluginManager
─────┼──────────────────────────────────────────────────────────────────
L0  Contracts: entities, DTOs, IGraphTraversal, ILayoutStrategy, IEmitDialect, IPlugin
```
**A lower layer must never reference a higher-layer type.** L0 is depended on by everything and depends on nothing.

---

## 4. Leaf modules (depend on nothing in the pipeline)

These four are **safe to build first** — they have no pipeline dependencies, which is why `ImplementationOrder.md` starts with them:

| Module | Depends on |
|---|---|
| **L0 Contracts** (incl. `IGraphTraversal`) | nothing |
| **`ICompilerProfileManager`** | KB data + Plugin Host |
| **`IPluginManager`** | L0 only |
| **`IDiagnosticService`** | the Project Database (persistence) only |

---

## 5. Fan-in / fan-out (who is on the critical path)

| Module | Depended on by | Implication |
|---|---|---|
| **L0 Contracts** | **everyone** | Change it and everything rebuilds. Freeze early. |
| **`IDiagnosticService`** | **everyone** | Must exist before any module can report a failure. |
| **`IProjectKnowledgeModel`** | almost everyone | The data plane. Second-highest fan-in. |
| **`ICompilerProfileManager`** | L2 + generators + adapters | Nothing compiler-aware works without it. |
| **`IGraphTraversal`** | 8+ modules | Small, but load-bearing for correctness (ADR-011). |
| **`IAIProvider`** | **nobody** | ✅ **This is the point.** Zero fan-in = removable. |

> **Sanity check:** if `IAIProvider` ever acquires a single inbound arrow, ADR-004 is broken and the product no longer works offline.

---

## References
- Architecture: **`ModuleDependency.md`** (allowed/forbidden edges, L3 peers meet via the DB, composition root), `SystemOverview.md` (layering, invariants D1–D4), `GraphTraversalContract.md`, `PluginArchitecture.md`.
- ADRs: **ADR-001** (data+plugin), **ADR-002** (parser), **ADR-003** (DB is system of record), **ADR-004** (AI-optional), **ADR-005** (plugins), **ADR-008** (Diagnostic), **ADR-010** (layout strategy), **ADR-011** (traversal).
