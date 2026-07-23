//==============================================================================
// EngineCli - drives the engine with NO .NET in the way.
//
// This is not a throwaway tool. It is where the golden fixtures will live: the cycle
// corpus, the determinism double-run (D1), layout conformance, and (from M5) the AST
// round-trip. A sub-second native feedback loop, with no managed runtime between you and
// the bug, will be the most-used tool the engine team owns.
//
// It also earns its keep a second way: it links against the SAME engine the C# app does.
// So if EngineCli works and C# does not, the fault is in the interop layer - not the
// engine. That bisection is worth a great deal on the day you need it.
//
// M0: prove the chain   Core -> Engine -> EngineCli.
//==============================================================================

#include "candoit_abi.h"

#include <cstdio>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <cstdio>

namespace fs = std::filesystem;

static const char* g_type_filter = nullptr;
static const char* g_harness_out = nullptr;   // gentests <root> <unit> <cut> [out.c]   // EngineCli analyze <root> [name-substring]
static bool        g_record_golden = false;   // gentests ... --record : capture a golden baseline first
static const char* g_backend       = nullptr; // gentests ... --backend <id> : force an execution backend (e.g. "gcc")
static bool        g_coverage = false;        // gentests ... --coverage : instrument and measure
static const char* g_baseline_save = nullptr; // gentests ... --save <path>   : persist the baseline
static const char* g_baseline_load = nullptr; // gentests ... --golden <path> : verify against a baseline
static std::vector<std::string> g_include_dirs;  // gentests ... -I <dir> : explicit include path
static std::vector<std::string> g_defines;       // gentests ... --define <D> : preprocessor define
static std::vector<std::string> g_flags;         // gentests ... --flag <F> : extra compiler flag

// Adds every source under `root` to the project, and establishes the include search path.
//
// EXPLICIT BEATS INFERRED. If the caller passed -I, those directories ARE the search path; the
// directory scan then contributes sources only.
//
// These commands used to accept -I and silently discard it, always inferring the search path by
// treating every directory containing a header as a candidate. On the FreeRTOS corpus that
// inference selected `examples/coverity/FreeRTOSConfig.h` over the requested
// `examples/template_configuration/FreeRTOSConfig.h` - purely because a std::set orders it first
// alphabetically - and so reported two functions that the requested configuration excludes.
//
// Reporting the wrong function list was not the worst part. Accepting an argument and ignoring it
// sent an investigation after a preprocessor defect that did not exist. An inferred configuration
// is indistinguishable from a chosen one unless it says which it is, so it now says.
static void populate_project(cdi_project proj, const char* root) {
    std::set<std::string> incdirs;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(root, ec), end; it != end; it.increment(ec)) {
        if (ec) break;
        if (!it->is_regular_file(ec)) continue;
        const std::string ext = it->path().extension().string();
        if (ext == ".c" || ext == ".cpp" || ext == ".cc") cdi_project_add_source(proj, it->path().string().c_str());
        if (ext == ".c" || ext == ".cpp" || ext == ".cc" || ext == ".h" || ext == ".hpp" || ext == ".hh") {
            incdirs.insert(it->path().parent_path().string());
            const std::string parent = it->path().parent_path().parent_path().string();
            if (!parent.empty()) incdirs.insert(parent);
        }
    }

    if (!g_include_dirs.empty()) {
        std::printf("include path: %zu explicit -I director%s\n",
                    g_include_dirs.size(), g_include_dirs.size() == 1 ? "y" : "ies");
        for (const std::string& d : g_include_dirs) cdi_project_add_include_dir(proj, d.c_str());
        return;
    }

    incdirs.insert(root);
    std::printf("include path: INFERRED from %zu director%s under the project root (no -I given). "
                "Results depend on which headers happen to be present.\n",
                incdirs.size(), incdirs.size() == 1 ? "y" : "ies");
    for (const std::string& d : incdirs) cdi_project_add_include_dir(proj, d.c_str());
}

// `EngineCli callgraph <root> [-I dir]...` : dump the DIRECT call graph as TSV edges.
//
//   EDGE  <file>  <caller>  <callee>  <INTERNAL|EXTERNAL>
//   STAT  direct_calls indirect_calls reachable_functions recursive_functions
//
// INTERNAL = the callee is also defined in the project; EXTERNAL = it needs a stub. Read-only.
//
// Exists because the call graph is a product feature that could not be inspected directly - only
// its per-function edge COUNT was visible, and a count cannot show a missing edge. Validating
// against a hand-written ground truth needed the edges themselves.
static int run_callgraph(cdi_engine engine, const char* root) {
    cdi_project proj = nullptr;
    if (cdi_project_create(engine, "cli", "cut.c", &proj) != CDI_STATUS_OK || proj == nullptr) {
        std::printf("project_create FAILED\n"); return 1;
    }
    populate_project(proj, root);
    if (cdi_project_analyze(proj) != CDI_STATUS_OK) { std::printf("analyze FAILED\n"); return 1; }

    uint32_t count = 0;
    if (cdi_project_get_function_count(proj, &count) != CDI_STATUS_OK) {
        std::printf("get_function_count FAILED\n"); return 1;
    }

    // Which names are DEFINED in the project decides INTERNAL vs EXTERNAL.
    std::set<std::string> defined;
    std::vector<cdi_function_info> infos(count);
    for (uint32_t i = 0; i < count; ++i) {
        infos[i].size = sizeof(cdi_function_info);
        if (cdi_project_get_function(proj, i, &infos[i]) == CDI_STATUS_OK) defined.insert(infos[i].name);
    }

    for (uint32_t i = 0; i < count; ++i) {
        uint32_t nc = 0;
        if (cdi_project_get_function_callee_count(proj, i, &nc) != CDI_STATUS_OK) continue;
        for (uint32_t k = 0; k < nc; ++k) {
            cdi_name_info n{}; n.size = sizeof(n);
            if (cdi_project_get_function_callee(proj, i, k, &n) != CDI_STATUS_OK) continue;
            std::printf("EDGE\t%s\t%s\t%s\t%s\n", infos[i].file, infos[i].name, n.name,
                        defined.count(n.name) ? "INTERNAL" : "EXTERNAL");
        }
    }

    cdi_analysis_summary sum{}; sum.size = sizeof(sum);
    if (cdi_project_get_analysis_summary(proj, &sum) == CDI_STATUS_OK)
        std::printf("STAT\tdirect=%u\tindirect=%u\tunresolved=%u\treachable=%u\trecursive=%u\n",
                    sum.direct_calls, sum.indirect_calls, sum.unresolved_calls,
                    sum.reachable_functions, sum.recursive_functions);

    cdi_project_close(proj);
    return 0;
}

// `EngineCli functions <root>` : enumerate every analysed function as TSV, for measurement
// sweeps over a whole corpus. Read-only; changes no engine behaviour.
// Output: file<TAB>name<TAB>is_static<TAB>params<TAB>reads<TAB>writes<TAB>calls<TAB>return_type
static int run_functions(cdi_engine engine, const char* root) {
    cdi_project proj = nullptr;
    if (cdi_project_create(engine, "cli", "cut.c", &proj) != CDI_STATUS_OK || proj == nullptr) {
        std::printf("project_create FAILED\n"); return 1;
    }
    populate_project(proj, root);
    if (cdi_project_analyze(proj) != CDI_STATUS_OK) { std::printf("analyze FAILED\n"); return 1; }

    uint32_t count = 0;
    if (cdi_project_get_function_count(proj, &count) != CDI_STATUS_OK) {
        std::printf("get_function_count FAILED\n"); return 1;
    }
    for (uint32_t i = 0; i < count; ++i) {
        cdi_function_info f{}; f.size = sizeof(f);
        if (cdi_project_get_function(proj, i, &f) != CDI_STATUS_OK) continue;
        std::printf("%s\t%s\t%u\t%u\t%u\t%u\t%u\t%s\n",
                    f.file, f.name, f.is_static, f.param_count,
                    f.reads_globals, f.writes_globals, f.calls, f.return_type);
    }
    cdi_project_close(proj);
    return 0;
}

// `EngineCli deps <root>` : dump PER-TRANSLATION-UNIT external symbol FACTS (RDL1).
//
// Read-only. Exposes analysis facts ONLY - it computes no closure and makes no linkage decision;
// that belongs to DependencyClosureBuilder outside the engine. Format (TSV, deterministic order):
//
//   DEF <tu>  <function>    function DEFINED in <tu>          (symbol -> defining TU)
//   REF <tu>  <function>    function REFERENCED by <tu> but NOT defined in it (external reference)
//
// A REF whose symbol also appears as a DEF elsewhere is a cross-TU dependency edge; a REF with no
// DEF anywhere is outside the project (a true stub, e.g. an OS/libc call).
static int run_deps(cdi_engine engine, const char* root) {
    cdi_project proj = nullptr;
    if (cdi_project_create(engine, "cli", "cut.c", &proj) != CDI_STATUS_OK || proj == nullptr) {
        std::printf("project_create FAILED\n"); return 1;
    }
    populate_project(proj, root);
    if (cdi_project_analyze(proj) != CDI_STATUS_OK) { std::printf("analyze FAILED\n"); return 1; }

    uint32_t count = 0;
    if (cdi_project_get_function_count(proj, &count) != CDI_STATUS_OK) {
        std::printf("get_function_count FAILED\n"); return 1;
    }
    // Pass 1: what each TU DEFINES (also the symbol -> defining TU map).
    std::map<std::string, std::set<std::string>> defined;   // tu -> functions
    std::vector<std::pair<std::string, std::string>> fns;   // index-aligned (tu, name)
    fns.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        cdi_function_info f{}; f.size = sizeof(f);
        if (cdi_project_get_function(proj, i, &f) != CDI_STATUS_OK) { fns.emplace_back("", ""); continue; }
        fns.emplace_back(f.file, f.name);
        defined[f.file].insert(f.name);
    }
    for (const auto& [tu, names] : defined)
        for (const auto& n : names) std::printf("DEF\t%s\t%s\n", tu.c_str(), n.c_str());

    // Pass 2: what each TU REFERENCES but does not define (from the frozen call graph).
    std::map<std::string, std::set<std::string>> referenced;   // tu -> external callees
    for (uint32_t i = 0; i < count; ++i) {
        const std::string& tu = fns[i].first;
        if (tu.empty()) continue;
        uint32_t nc = 0;
        if (cdi_project_get_function_callee_count(proj, i, &nc) != CDI_STATUS_OK) continue;
        for (uint32_t k = 0; k < nc; ++k) {
            cdi_name_info ni{}; ni.size = sizeof(ni);
            if (cdi_project_get_function_callee(proj, i, k, &ni) != CDI_STATUS_OK) continue;
            const std::string callee = ni.name;
            if (callee.empty()) continue;
            auto d = defined.find(tu);
            if (d != defined.end() && d->second.count(callee)) continue;   // defined here -> not external
            referenced[tu].insert(callee);
        }
    }
    for (const auto& [tu, names] : referenced)
        for (const auto& n : names) std::printf("REF\t%s\t%s\n", tu.c_str(), n.c_str());

    cdi_project_close(proj);
    return 0;
}

// `EngineCli analyze <root>` : mirror the app's Import+Analyze on a real codebase and print
// the aggregate counts. This is the native bisection point for the C# Analyze tab.
static int run_analyze(cdi_engine engine, const char* root) {
    cdi_project proj = nullptr;
    if (cdi_project_create(engine, "cli", "cut.c", &proj) != CDI_STATUS_OK || proj == nullptr) {
        std::printf("project_create FAILED\n"); return 1;
    }
    std::set<std::string> incdirs;
    int nsrc = 0;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(root, ec), end; it != end; it.increment(ec)) {
        if (ec) break;
        if (!it->is_regular_file(ec)) continue;
        std::string ext = it->path().extension().string();
        std::string dir = it->path().parent_path().string();
        std::string parent = it->path().parent_path().parent_path().string();
        if (ext == ".c" || ext == ".cpp" || ext == ".cc") {
            cdi_project_add_source(proj, it->path().string().c_str());
            ++nsrc;
        }
        if (ext == ".c" || ext == ".cpp" || ext == ".cc" ||
            ext == ".h" || ext == ".hpp" || ext == ".hh") {
            incdirs.insert(dir);
            if (!parent.empty()) incdirs.insert(parent);
        }
    }
    // Explicit -I wins outright; see populate_project for why silence here was harmful.
    if (!g_include_dirs.empty()) {
        incdirs.clear();
        for (const std::string& d : g_include_dirs) incdirs.insert(d);
    }
    incdirs.insert(root);
    for (const std::string& d : incdirs) cdi_project_add_include_dir(proj, d.c_str());
    std::printf("Sources: %d   Include dirs: %zu%s\n", nsrc, incdirs.size(),
                g_include_dirs.empty() ? " (INFERRED - no -I given)" : " (explicit)");

    if (cdi_project_analyze(proj) != CDI_STATUS_OK) { std::printf("analyze FAILED\n"); return 1; }

    cdi_analysis_summary s{}; s.size = sizeof(s);
    cdi_project_get_analysis_summary(proj, &s);
    std::printf("TUs=%u  functions=%u  globals=%u\n", s.translation_units, s.functions, s.globals);
    std::printf("structs=%u  enums=%u  typedefs=%u   (types total=%u)\n",
                s.structs, s.enums, s.typedefs, s.structs + s.enums + s.typedefs);
    std::printf("project_fns=%u  ext_fns=%u  ext_globals=%u  deps=%u\n",
                s.project_functions, s.external_functions, s.external_globals, s.dependencies);
    std::printf("direct_calls=%u  indirect_calls=%u  unresolved_calls=%u  reachable=%u  call_nodes=%u\n",
                s.direct_calls, s.indirect_calls, s.unresolved_calls,
                s.reachable_functions, s.call_nodes);

    // Name the globals, not just count them. A count cannot show WHICH state a test must set up
    // and reset, and it cannot show which state is missing.
    uint32_t gcount = 0;
    if (cdi_project_get_global_count(proj, &gcount) == CDI_STATUS_OK) {
        for (uint32_t i = 0; i < gcount; ++i) {
            cdi_global_info g{}; g.size = sizeof(g);
            if (cdi_project_get_global(proj, i, &g) != CDI_STATUS_OK) continue;
            std::printf("GLOBAL\t%s\t%s\tdefined=%u\treaders=%u\twriters=%u\n",
                        g.name, g.type, g.is_defined, g.readers, g.writers);
        }
    }

    // Stub view: every external function is a stub the harness must provide.
    {
        static const char* kOrigin[] = { "OS/unknown", "StdLib", "Toolchain", "Project", "iLLD" };
        uint32_t n = 0, withsig = 0, nosig = 0;
        uint32_t bycat[5] = { 0, 0, 0, 0, 0 };
        cdi_project_get_dependency_count(proj, &n);
        for (uint32_t i = 0; i < n; ++i) {
            cdi_dependency_info di{}; di.size = sizeof(di);
            if (cdi_project_get_dependency(proj, i, &di) != CDI_STATUS_OK) continue;
            if (di.origin < 5) ++bycat[di.origin];
            if (di.signature_known) ++withsig; else ++nosig;
        }
        std::printf("\nSTUBS (external functions) = %u   signature_known=%u  unknown=%u\n", n, withsig, nosig);
        for (int i = 0; i < 5; ++i) std::printf("   %-12s %u\n", kOrigin[i], bycat[i]);

        // CONNECT THE SYMPTOM TO THE CAUSE.
        //
        // An unknown signature is usually not a mystery: the declaration was lost because something
        // ahead of it failed to parse, and recovery skipped to the next `;` - which IS the next
        // declaration. Reported together because separately they read as two unrelated facts, and a
        // user has no way to know the second explains the first.
        //
        // Measured on the FreeRTOS MSVC-MingW port: an `__pragma(...)` at file scope
        // (portmacro.h:175) swallows `vPortGenerateSimulatedInterrupt` declared at :192, whose calls
        // are then unresolvable and un-stubbable - and the harness does not link.
        if (nosig > 0 && (s.diag_error > 0 || s.diag_warning > 0)) {
            std::printf("\n  NOTE: %u external(s) have no known signature, and this analysis raised\n"
                        "        %u parse error(s) and %u warning(s). A construct that fails to parse\n"
                        "        makes recovery skip to the next ';', which discards the declaration\n"
                        "        that follows it - so these are very likely the same defect.\n",
                        nosig, s.diag_error, s.diag_warning);
        }

        // Show a few real stub signatures + callers.
        std::printf("  --- sample ---\n");
        for (uint32_t i = 0, shown = 0; i < n && shown < 4; ++i) {
            cdi_dependency_info di{}; di.size = sizeof(di);
            if (cdi_project_get_dependency(proj, i, &di) != CDI_STATUS_OK) continue;
            if (!di.signature_known || di.param_count == 0) continue;
            std::string sig = std::string(di.return_type) + " " + di.name + "(";
            for (uint32_t p = 0; p < di.param_count; ++p) {
                cdi_param_info pi{}; pi.size = sizeof(pi);
                if (cdi_project_get_dependency_param(proj, i, p, &pi) != CDI_STATUS_OK) continue;
                if (p) sig += ", ";
                sig += std::string(pi.type) + (pi.name[0] ? std::string(" ") + pi.name : "");
            }
            sig += ")";
            std::printf("  %-70s [%s] hdr=%s callers=%u\n", sig.c_str(),
                        di.origin < 5 ? kOrigin[di.origin] : "?", di.file, di.caller_count);
            ++shown;
        }
    }

    // Optional 3rd arg: dump the types whose name contains this substring (kind + members).
    if (g_type_filter != nullptr) {
        static const char* kKind[] = { "struct", "union", "enum", "typedef" };
        uint32_t n = 0;
        cdi_project_get_type_count(proj, &n);
        for (uint32_t i = 0; i < n; ++i) {
            cdi_type_info ti{}; ti.size = sizeof(ti);
            if (cdi_project_get_type(proj, i, &ti) != CDI_STATUS_OK) continue;
            if (std::string(ti.name).find(g_type_filter) == std::string::npos) continue;
            std::printf("  %-40s %-8s members=%u\n", ti.name,
                        ti.kind < 4 ? kKind[ti.kind] : "?", ti.member_count);
        }
    }
    cdi_project_close(proj);
    return 0;
}


//==============================================================================
// gentests: drive the whole chain up to (not including) execution, THROUGH THE ABI -
// the same calls the C# app makes.  EngineCli gentests <root> <unit.c> <cut>
//==============================================================================
static int run_gentests(cdi_engine engine, const char* root, const char* unit, const char* cut) {
    cdi_project proj = nullptr;
    if (cdi_project_create(engine, "cli", "cut.c", &proj) != CDI_STATUS_OK || proj == nullptr) {
        std::printf("project_create FAILED\n"); return 1;
    }
    // Instrumentation is a GENERATION-time decision: the probes must be placed before the harness
    // is built, so this cannot be switched on later at run time.
    if (g_coverage) cdi_project_set_coverage(proj, 1u);
    std::set<std::string> incdirs;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(root, ec), end; it != end; it.increment(ec)) {
        if (ec) break;
        if (!it->is_regular_file(ec)) continue;
        std::string e = it->path().extension().string();
        if (e == ".c" || e == ".h" || e == ".cpp" || e == ".hpp") {
            incdirs.insert(it->path().parent_path().string());
            incdirs.insert(it->path().parent_path().parent_path().string());
        }
    }
    incdirs.insert(root);
    if (!g_include_dirs.empty()) {
        // EXPLICIT include path replaces the sweep. Real projects need a chosen one: FreeRTOS
        // ships a port per architecture, and sweeping them all in lets the compiler pick an ARM
        // port header for a host build. Choosing the dirs is how a project states its variant.
        incdirs.clear();
        for (const std::string& d : g_include_dirs) incdirs.insert(d);
    }
    for (const std::string& d : incdirs) cdi_project_add_include_dir(proj, d.c_str());

    // TOOLCHAIN CONFIGURATION through the real ABI - the same calls the app makes. Declared here,
    // captured onto the generated tests, and used to build the harness at run time.
    if (g_backend != nullptr) cdi_project_set_compiler(proj, g_backend, nullptr);
    for (const std::string& d : g_defines) cdi_project_add_define(proj, d.c_str());
    for (const std::string& f : g_flags)   cdi_project_add_compiler_flag(proj, f.c_str());
    if (g_backend != nullptr || !g_defines.empty() || !g_flags.empty())
        std::printf("  toolchain: compiler=%s defines=%zu flags=%zu\n",
                    g_backend ? g_backend : "(auto)", g_defines.size(), g_flags.size());

    std::printf("Generating tests for %s() in %s\n  include dirs: %zu%s\n\n", cut, unit,
                incdirs.size(), g_include_dirs.empty() ? " (inferred)" : " (explicit)");

    uint32_t n = 0;
    cdi_status rc = cdi_project_generate_tests(proj, unit, cut, &n);
    if (rc != CDI_STATUS_OK) {
        std::printf("generate_tests FAILED: %s\n", cdi_status_message(rc));
        cdi_project_close(proj);
        return 1;
    }
    if (n == 0) {
        // Zero cases and zero requirements are the same condition: the builder emits a case for
        // every drivable requirement and one nominal case when any non-drivable requirement
        // exists, so no cases can only mean no requirements. Classified, never reported as a
        // generation failure.
        std::printf("DEGENERATE CUT - no requirements could be derived, so no tests were generated\n");
        std::printf("  this is an analysis outcome, not a generation failure\n");
        std::printf("  run 'plan' on this CUT for the contributing factors\n\n");
        cdi_project_close(proj);
        return 0;
    }
    std::printf("GENERATED %u test case(s)\n\n", n);

    static const char* kOClass[] = { "Automatic", "StubDriven", "UserRequired", "Unknown" };
    static const char* kOKind[]  = { "None", "Golden", "User", "Specification" };
    static const char* kResult[] = { "not run", "PASS", "FAIL", "ERROR", "skipped" };

    uint32_t show = n < 5 ? n : 5;
    for (uint32_t i = 0; i < show; ++i) {
        cdi_test_info t{}; t.size = sizeof(t);
        if (cdi_project_get_test(proj, cut, i, &t) != CDI_STATUS_OK) continue;
        std::printf("  [%u] %-32s cat=%-14s oracle=%s/%s  last=%s\n", t.id, t.name, t.category,
                    t.oracle_class < 4 ? kOClass[t.oracle_class] : "?",
                    t.oracle_kind < 4 ? kOKind[t.oracle_kind] : "?",
                    t.last_result < 5 ? kResult[t.last_result] : "?");
        for (uint32_t k = 0; k < t.input_count; ++k) {
            cdi_test_input in{}; in.size = sizeof(in);
            if (cdi_project_get_test_input(proj, cut, i, k, &in) != CDI_STATUS_OK) continue;
            std::printf("        %-6s %-26s = %s\n", in.kind ? "GLOBAL" : "IN",
                        (std::string(in.target) + " : " + in.type_text).c_str(), in.value);
        }
        for (uint32_t k = 0; k < t.stub_count; ++k) {
            cdi_test_stub sb{}; sb.size = sizeof(sb);
            if (cdi_project_get_test_stub(proj, cut, i, k, &sb) != CDI_STATUS_OK) continue;
            std::printf("        STUB   %-26s return=%s%lld expect_called=%u count=%lld\n", sb.name,
                        sb.configure_return ? "" : "(default)", (long long)sb.return_value,
                        sb.expect_called, (long long)sb.expected_call_count);
        }
        if (t.has_expected_return) std::printf("        EXP    return == %lld\n", (long long)t.expected_return);
        for (uint32_t k = 0; k < t.expected_global_count; ++k) {
            cdi_test_expected_global eg{}; eg.size = sizeof(eg);
            if (cdi_project_get_test_expected_global(proj, cut, i, k, &eg) != CDI_STATUS_OK) continue;
            std::printf("        EXP    %s == %lld\n", eg.name, (long long)eg.value);
        }
        if (t.justification[0]) std::printf("        WHY    %s\n", t.justification);
    }
    if (n > show) std::printf("  ... %u more\n", n - show);

    uint32_t hsz = 0;
    cdi_project_get_test_harness(proj, cut, nullptr, 0, &hsz);
    std::printf("\nRendered harness: %u bytes\n", hsz);
    if (g_harness_out != nullptr && hsz > 1) {
        std::vector<char> buf(hsz);
        if (cdi_project_get_test_harness(proj, cut, buf.data(), hsz, &hsz) == CDI_STATUS_OK) {
            FILE* f = std::fopen(g_harness_out, "wb");
            if (f) { std::fwrite(buf.data(), 1, hsz - 1, f); std::fclose(f);
                     std::printf("Harness written to %s\n", g_harness_out); }
        }
    }

    // ---- RECORD (opt-in): establish a golden baseline BEFORE verifying against it. ----
    if (g_record_golden) {
        cdi_run_summary gs{}; gs.size = sizeof(gs);
        cdi_status grc = cdi_project_record_golden(proj, cut, nullptr, &gs);  // configured backend
        std::printf("\n--- GOLDEN BASELINE ---\n");
        if (grc != CDI_STATUS_OK || !gs.ran) {
            std::printf("  NOT RECORDED: %s\n", gs.detail[0] ? gs.detail : cdi_status_message(grc));
        } else {
            std::printf("  backend : %s\n", gs.backend_id);
            std::printf("  recorded: %u/%u case(s) now carry expected values\n", gs.passed, gs.total);
            std::printf("  NOTE    : a golden baseline detects CHANGE, not incorrectness.\n");
            if (g_baseline_save != nullptr) {
                cdi_status src = cdi_project_save_tests(proj, cut, g_baseline_save);
                std::printf("  saved   : %s%s\n", g_baseline_save,
                            src == CDI_STATUS_OK ? "" : " (FAILED)");
            }
        }
    }

    // ---- IMPORT: verify regenerated tests against a baseline captured before the source changed. ----
    if (g_baseline_load != nullptr) {
        cdi_run_summary ls{}; ls.size = sizeof(ls);
        cdi_status lrc = cdi_project_load_golden(proj, cut, g_baseline_load, &ls);
        std::printf("\n--- BASELINE IMPORT ---\n");
        if (lrc != CDI_STATUS_OK) {
            std::printf("  NOT IMPORTED: %s\n", ls.detail[0] ? ls.detail : cdi_status_message(lrc));
        } else {
            std::printf("  from    : %s\n", g_baseline_load);
            std::printf("  matched : %u/%u case(s) received expected values (matched by inputs)\n",
                        ls.passed, ls.total);
        }
    }

    // A named limitation beats an opaque build failure. If the generator could not stub something
    // the harness calls, say so BEFORE attempting the build - otherwise the only symptom is
    // "cl.exe compilation failed" and the cause is invisible.
    {
        uint32_t un = 0;
        if (cdi_project_get_unstubbable_count(proj, cut, &un) == CDI_STATUS_OK && un > 0) {
            std::printf("\n  WARNING: %u external(s) could not be stubbed (signature unknown).\n"
                        "           If they are not defined in the translation unit, the harness\n"
                        "           will NOT LINK:\n", un);
            for (uint32_t i = 0; i < un; ++i) {
                cdi_name_info ext{}; ext.size = sizeof(ext);   // `n` is the test count above
                if (cdi_project_get_unstubbable(proj, cut, i, &ext) == CDI_STATUS_OK)
                    std::printf("             %s\n", ext.name);
            }
        }
    }

    // ---- EXECUTE: compile and run what we just generated, then report real verdicts. ----
    cdi_run_summary rs{}; rs.size = sizeof(rs);
    cdi_status xrc = cdi_project_run_tests(proj, cut, nullptr, &rs);  // configured backend

    std::printf("\n--- EXECUTION ---\n");
    if (xrc != CDI_STATUS_OK || !rs.ran) {
        std::printf("  DID NOT RUN: %s\n", rs.detail[0] ? rs.detail : cdi_status_message(xrc));
    } else {
        std::printf("  backend : %s\n", rs.backend_id);
        std::printf("  RESULT  : %u/%u passed", rs.passed, rs.total);
        if (rs.failed > 0) std::printf(", %u FAILED", rs.failed);
        if (rs.regressions > 0) std::printf(", %u REGRESSION(S)", rs.regressions);
        std::printf("\n");

        // MEASURED coverage - hits over the instrumentation denominators. Absent (not requested)
        // is reported differently from 0% (requested and nothing covered); conflating them would
        // let a silent instrumentation failure read as a genuine result.
        if (rs.coverage_available) {
            auto pct = [](uint32_t hit, uint32_t total) {
                return total ? (100.0 * (double)hit / (double)total) : 100.0;
            };
            std::printf("  COVERAGE: statement %.0f%% (%u/%u)  decision %.0f%% (%u/%u)  "
                        "branch %.0f%% (%u/%u)  condition %.0f%% (%u/%u)\n",
                        pct(rs.coverage_statements_hit, rs.coverage_statements),
                        rs.coverage_statements_hit, rs.coverage_statements,
                        pct(rs.coverage_decisions_hit, rs.coverage_decisions),
                        rs.coverage_decisions_hit, rs.coverage_decisions,
                        pct(rs.coverage_branches_hit, rs.coverage_branches),
                        rs.coverage_branches_hit, rs.coverage_branches,
                        pct(rs.coverage_conditions_hit, rs.coverage_conditions),
                        rs.coverage_conditions_hit, rs.coverage_conditions);
        }

        // COVERAGE MAP (minor 24): the per-line data a source overlay renders. Prints each probe's
        // source line, kind and whether the run hit it - proof the map, not just the counts, crosses.
        if (g_coverage) {
            uint32_t pc = 0;
            if (cdi_project_get_coverage_point_count(proj, cut, &pc) == CDI_STATUS_OK && pc > 0) {
                static const char* kKind[] = { "stmt", "dec-T", "dec-F", "cond-T", "cond-F", "case" };
                std::printf("  COVERAGE MAP (%u probes) line:kind=hit\n   ", pc);
                for (uint32_t i = 0; i < pc; ++i) {
                    cdi_coverage_point cp{}; cp.size = sizeof(cp);
                    if (cdi_project_get_coverage_point(proj, cut, i, &cp) != CDI_STATUS_OK) continue;
                    std::printf(" L%u:%s=%s", cp.line, cp.kind < 6 ? kKind[cp.kind] : "?",
                                cp.hit ? "1" : "0");
                }
                std::printf("\n");

                // PER-TEST coverage: which LINES each test exercised. Proves the coverage is
                // per-test (different tests light up different lines), not just the aggregate.
                std::map<uint32_t, uint32_t> id_line;   // probe id -> source line
                for (uint32_t i = 0; i < pc; ++i) {
                    cdi_coverage_point cp{}; cp.size = sizeof(cp);
                    if (cdi_project_get_coverage_point(proj, cut, i, &cp) == CDI_STATUS_OK)
                        id_line[cp.id] = cp.line;
                }
                uint32_t shown = rs.total < 4 ? rs.total : 4;
                for (uint32_t t = 0; t < shown; ++t) {
                    cdi_test_info ti{}; ti.size = sizeof(ti);
                    if (cdi_project_get_test(proj, cut, t, &ti) != CDI_STATUS_OK) continue;
                    uint32_t tc = 0;
                    cdi_project_get_test_coverage_count(proj, cut, t, &tc);
                    std::set<uint32_t> lines;
                    for (uint32_t k = 0; k < tc; ++k) {
                        uint32_t id = 0;
                        if (cdi_project_get_test_covered_id(proj, cut, t, k, &id) == CDI_STATUS_OK)
                            if (auto it = id_line.find(id); it != id_line.end()) lines.insert(it->second);
                    }
                    std::printf("    test[%u] %-28s lines:", t, ti.name);
                    for (uint32_t ln : lines) std::printf(" %u", ln);
                    std::printf("\n");
                }
            }
        }
        std::printf("\n");

        // Per-test verdicts now come back through the SAME accessor the generation path uses -
        // last_result is populated because execution wrote it into the retained model.
        for (uint32_t i = 0; i < n && i < 10; ++i) {
            cdi_test_info t{}; t.size = sizeof(t);
            if (cdi_project_get_test(proj, cut, i, &t) != CDI_STATUS_OK) continue;
            std::printf("  [%u] %-40s %s\n", t.id, t.name,
                        t.last_result < 5 ? kResult[t.last_result] : "?");
        }
        if (n > 10) std::printf("  ... %u more\n", n - 10);
    }

    cdi_project_close(proj);
    return 0;
}

//==============================================================================
// plan: the Test Plan for one function, THROUGH THE ABI.
//   EngineCli plan <root> <unit.c> <cut>
//==============================================================================
static int run_plan(cdi_engine engine, const char* root, const char* unit, const char* cut) {
    cdi_project proj = nullptr;
    if (cdi_project_create(engine, "cli", "cut.c", &proj) != CDI_STATUS_OK || proj == nullptr) {
        std::printf("project_create FAILED\n"); return 1;
    }
    std::set<std::string> incdirs;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(root, ec), end; it != end; it.increment(ec)) {
        if (ec) break;
        if (!it->is_regular_file(ec)) continue;
        std::string e = it->path().extension().string();
        if (e == ".c" || e == ".h" || e == ".cpp" || e == ".hpp") {
            incdirs.insert(it->path().parent_path().string());
            incdirs.insert(it->path().parent_path().parent_path().string());
        }
    }
    incdirs.insert(root);
    if (!g_include_dirs.empty()) {
        // Same explicit-path rule as gentests, so plan and gentests analyse the SAME code.
        // Without this the two commands silently disagreed: plan swept 265 inferred dirs and found
        // requirements, gentests used 3 chosen dirs and found none - a difference in configuration
        // that looked like a difference in capability.
        incdirs.clear();
        for (const std::string& d : g_include_dirs) incdirs.insert(d);
    }
    for (const std::string& d : incdirs) cdi_project_add_include_dir(proj, d.c_str());

    cdi_status rc = cdi_project_plan_function(proj, unit, cut);
    if (rc != CDI_STATUS_OK) { std::printf("plan FAILED: %s\n", cdi_status_message(rc)); return 1; }

    cdi_plan_info p{}; p.size = sizeof(p);
    if (cdi_project_get_plan(proj, cut, &p) != CDI_STATUS_OK) { std::printf("get_plan FAILED\n"); return 1; }

    std::printf("\n%s\n", p.signature);
    std::printf("  %s:%u   branches=%u loops=%u switches=%u bool=%u error_paths=%u\n",
                p.file, p.source_line, p.branches, p.loops, p.switches, p.boolean_exprs, p.error_paths);
    // Authored control flow vs assert scaffolding, reported separately - a single total cannot
    // distinguish them, and coverage over the mixed denominator is meaningless.
    // The coverage denominators, kept visually separate from the AST counts on purpose.
    if (p.coverage_available)
        std::printf("               coverage denominators (M13 instrumentation): statements=%u "
                    "decisions=%u branches=%u conditions=%u\n",
                    p.coverage_statements, p.coverage_decisions,
                    p.coverage_branches, p.coverage_conditions);
    if (p.defensive_branches || p.defensive_loops)
        std::printf("               defensive: branches=%u loops=%u  (assert scaffolding, "
                    "excluded from the counts above)\n",
                    p.defensive_branches, p.defensive_loops);
    std::printf("  oracle: %s - %s\n", p.oracle_class, p.oracle_reason);
    std::printf("  source: %u bytes starting at line %u\n\n", p.source_bytes, p.source_line);

    // DEGENERATE CUT: an ANALYSIS OUTCOME, not a failure.
    //
    // The generator emits a test only where it can derive a requirement. When the configuration
    // exposes no drivable inputs, no observable dependencies and no analysable control flow, there
    // is nothing to require - and a no-input, no-oracle "it ran" case would inflate the CUT count
    // while verifying nothing. Reported explicitly rather than silently omitted, so a CUT that
    // produces no tests is visibly accounted for.
    //
    // requirement_count == 0 is the authoritative condition; the rest is the reason.
    if (p.requirement_count == 0) {
        std::printf("  DEGENERATE CUT - no requirements could be derived\n");
        std::printf("    reason: %u drivable input(s), %u observable dependency(ies), "
                    "%u branch/loop/switch\n",
                    p.param_count, p.external_dep_count,
                    p.branches + p.loops + p.switches);
        std::printf("    this is an analysis outcome, not a generation failure\n\n");
    }

    std::printf("ARGUMENTS (%u) - with RECOMMENDED values\n", p.param_count);
    for (uint32_t i = 0; i < p.param_count; ++i) {
        cdi_plan_param pp{}; pp.size = sizeof(pp);
        if (cdi_project_get_plan_param(proj, cut, i, &pp) != CDI_STATUS_OK) continue;
        std::string vals;
        for (uint32_t k = 0; k < pp.value_count; ++k) {
            cdi_name_info v{}; v.size = sizeof(v);
            if (cdi_project_get_plan_param_value(proj, cut, i, k, &v) != CDI_STATUS_OK) continue;
            if (!vals.empty()) vals += ", ";
            vals += v.name;
        }
        std::printf("  %-18s %-26s [%s]  try: %s\n", pp.name, pp.type_text, pp.role,
                    vals.empty() ? "(none derived)" : vals.c_str());
    }

    std::printf("\nSTUBS NEEDED (%u)\n", p.external_dep_count);
    for (uint32_t i = 0; i < p.external_dep_count && i < 8; ++i) {
        cdi_name_info v{}; v.size = sizeof(v);
        if (cdi_project_get_plan_external(proj, cut, i, &v) == CDI_STATUS_OK) std::printf("  %s\n", v.name);
    }
    if (p.external_dep_count > 8) std::printf("  ... %u more\n", p.external_dep_count - 8);

    std::printf("\nGLOBALS  in=%u out=%u\n", p.global_input_count, p.global_output_count);

    std::printf("\nTEST REQUIREMENTS (%u) - what to test and WHY\n", p.requirement_count);
    for (uint32_t i = 0; i < p.requirement_count && i < 6; ++i) {
        cdi_plan_requirement r{}; r.size = sizeof(r);
        if (cdi_project_get_plan_requirement(proj, cut, i, &r) != CDI_STATUS_OK) continue;
        std::printf("  [%s] %s\n", r.category, r.description);
        std::printf("       why      : %s\n", r.rationale);
        if (r.inputs[0])    std::printf("       inputs   : %s\n", r.inputs);
        if (r.assertion[0]) std::printf("       assert   : %s\n", r.assertion);
        // The drivability verdict: an empty target means no test can set this up.
        std::printf("       target   : %s\n", r.target[0] ? r.target : "(none - NOT drivable)");
    }
    if (p.requirement_count > 6) std::printf("  ... %u more\n", p.requirement_count - 6);

    cdi_project_close(proj);
    return 0;
}

int main(int argc, char** argv) {
    // 1. Version handshake. The first thing any consumer does - C# included.
    const uint32_t abi = cdi_get_abi_version();

    // 2. Initialize, handshaking explicitly.
    //    Note the size prefix: this is the pattern that lets the struct grow for a decade
    //    without breaking a deployed binary.
    cdi_engine_config cfg{};   // zero-initialised: NEVER leave padding bytes dirty (D1)
    cfg.size        = sizeof(cdi_engine_config);
    cfg.abi_version = CDI_ABI_VERSION;

    cdi_engine engine = nullptr;
    const cdi_status rc = cdi_engine_initialize(&cfg, &engine);

    if (rc != CDI_STATUS_OK) {
        std::printf("Engine initialization FAILED: %s (status=%d)\n",
                    cdi_status_message(rc), static_cast<int>(rc));
        return 1;
    }

    std::printf("Engine initialized successfully\n");
    std::printf("ABI version = %u.%u\n",
                CDI_ABI_VERSION_MAJOR_OF(abi),
                CDI_ABI_VERSION_MINOR_OF(abi));

    if (argc >= 5 && std::string(argv[1]) == "plan") {
        for (int i = 5; i < argc; ++i)
            if (std::string(argv[i]) == "-I" && i + 1 < argc) g_include_dirs.push_back(argv[++i]);
        int prc = run_plan(engine, argv[2], argv[3], argv[4]);
        cdi_engine_shutdown(engine);
        return prc;
    }

    if (argc >= 5 && std::string(argv[1]) == "gentests") {
        // --record asks for a GOLDEN BASELINE: an explicit statement that current behaviour is the
        // reference. Never implied by a plain run.
        for (int i = 5; i < argc; ++i) {
            std::string a = argv[i];
            if (a == "--record") g_record_golden = true;
            else if (a == "--backend" && i + 1 < argc) g_backend = argv[++i];
            else if (a == "--define"  && i + 1 < argc) g_defines.push_back(argv[++i]);
            else if (a == "--flag"    && i + 1 < argc) g_flags.push_back(argv[++i]);
            else if (a == "--coverage") g_coverage = true;
            else if (a == "--save"   && i + 1 < argc) g_baseline_save = argv[++i];
            else if (a == "--golden" && i + 1 < argc) g_baseline_load = argv[++i];
            else if (a == "-I"       && i + 1 < argc) g_include_dirs.push_back(argv[++i]);
            else if (i == 5) g_harness_out = argv[i];
        }
        int grc = run_gentests(engine, argv[2], argv[3], argv[4]);
        cdi_engine_shutdown(engine);
        return grc;
    }

    // `deps`, `functions` and `analyze` accepted -I and threw it away. They now honour it, like
    // `plan` and `gentests` always have.
    if (argc >= 3 && (std::string(argv[1]) == "deps" ||
                      std::string(argv[1]) == "functions" ||
                      std::string(argv[1]) == "callgraph" ||
                      std::string(argv[1]) == "analyze")) {
        const std::string cmd = argv[1];
        for (int i = 3; i < argc; ++i)
            if (std::string(argv[i]) == "-I" && i + 1 < argc) g_include_dirs.push_back(argv[++i]);

        int rrc = 0;
        if (cmd == "deps") {
            rrc = run_deps(engine, argv[2]);
        } else if (cmd == "functions") {
            rrc = run_functions(engine, argv[2]);
        } else if (cmd == "callgraph") {
            rrc = run_callgraph(engine, argv[2]);
        } else {
            // `analyze <root> [name-substring]` - a bare argv[3] is the filter, not a flag.
            if (argc >= 4 && std::string(argv[3]) != "-I") g_type_filter = argv[3];
            rrc = run_analyze(engine, argv[2]);
        }
        cdi_engine_shutdown(engine);
        return rrc;
    }

    // 3. Shut down. Native allocated it, native frees it. The CRT boundary is never
    //    crossed - which is precisely why static CRT (/MT) is safe here.
    const cdi_status sc = cdi_engine_shutdown(engine);
    if (sc != CDI_STATUS_OK) {
        std::printf("Engine shutdown FAILED: %s\n", cdi_status_message(sc));
        return 1;
    }

    return 0;
}

