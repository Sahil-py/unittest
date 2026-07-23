#include "testgen/test_generator.h"

#include "generation/c_printer.h"

#include <cctype>
#include <map>
#include <string>
#include <vector>

namespace cdi::testgen {

using cdi::frontend::TypeKind;
using cdi::frontend::Decl;
using cdi::strategy::TestRequirement;
using generation::format_decl;
using generation::format_type;

namespace {

bool is_void(const Type* t) {
    return t && t->kind == TypeKind::Builtin && (t->builtin & cdi::frontend::BT_void);
}
bool scalar_ret(const Type* t) {
    if (!t) return false;
    if (t->kind == TypeKind::Pointer) return true;
    if (t->kind == TypeKind::Builtin) return (t->builtin & cdi::frontend::BT_void) == 0;
    return false;
}
// A parameter we can override with a scalar/pointer value.
bool settable(const Type* t) {
    if (!t) return false;
    return t->kind == TypeKind::Pointer || t->kind == TypeKind::Builtin ||
           t->kind == TypeKind::Extension ||
           (t->kind == TypeKind::Tag && t->tag == cdi::frontend::TagKind::Enum);
}
const char* cat_name(TestCategory c) { return cdi::strategy::to_string(c); }
const char* oracle_name(OracleClass o) { return cdi::strategy::to_string(o); }

}  // namespace

void TestGenerator::collect_params(const FunctionInfo& cut) {
    params_.clear(); param_index_.clear();
    const Type* ft = cut.sym ? cut.sym->type : nullptr;
    if (!ft || ft->kind != TypeKind::Function) return;
    for (const Decl* p : ft->params) {
        if (!p->type || is_void(p->type)) continue;
        Param prm; prm.name = "cdi_p" + std::to_string(params_.size());
        prm.type = p->type;
        if (!p->name.empty()) param_index_[std::string(p->name)] = params_.size();
        params_.push_back(prm);
    }
}

std::string TestGenerator::value_expr(const Param& p, const std::string& value) {
    std::string cast = "(" + format_type(p.type) + ")";
    if (value == "NULL") return cast + "0";
    if (value == "valid") return cast + "cdi_valid_buf";
    return cast + "(" + value + ")";
}

// Emit the body of one test: reset, declare params, override one, invoke (crash-guarded),
// assert-executed, record the return.
std::string TestGenerator::emit_test_body(const FunctionInfo& cut, const GeneratedTest& t,
                                          const std::string& override_name,
                                          const std::string& override_expr) {
    const Type* ft = cut.sym->type;
    const Type* ret = (ft && ft->kind == TypeKind::Function) ? ft->inner : nullptr;
    std::string s;
    s += "    cdi_reset();\n";

    // Deterministic globals (reset scalars the CUT touches).
    for (const auto& g : t.globals) s += "    " + g + " = 0;\n";

    // Parameters.
    std::string args;
    for (const auto& p : params_) {
        s += "    " + format_decl(p.type, p.name) + " = {0};\n";
        if (!args.empty()) args += ", ";
        args += p.name;
    }
    if (!override_name.empty() && !override_expr.empty())
        s += "    " + override_name + " = " + override_expr + ";\n";

    // Invoke (crash-guarded on MSVC so a bad test cannot abort the whole suite).
    if (is_void(ret) || !ret) {
        s += "#if defined(_MSC_VER)\n    __try {\n#endif\n";
        s += "        " + std::string(cut.sym->name) + "(" + args + ");\n";
        s += "#if defined(_MSC_VER)\n    } __except(1) { cdi_assert(0, \"" + t.name + " CRASHED\"); }\n#endif\n";
        s += "    printf(\"CDI_TEST " + t.name + " ret=void\\n\");\n";
    } else {
        s += "    " + format_decl(ret, "cdi_r") + " = {0};\n";
        s += "#if defined(_MSC_VER)\n    __try {\n#endif\n";
        s += "        cdi_r = " + std::string(cut.sym->name) + "(" + args + ");\n";
        s += "#if defined(_MSC_VER)\n    } __except(1) { cdi_assert(0, \"" + t.name + " CRASHED\"); }\n#endif\n";
        if (scalar_ret(ret))
            s += "    printf(\"CDI_TEST " + t.name + " ret=%lld\\n\", (long long)cdi_r);\n";
        else
            s += "    (void)cdi_r; printf(\"CDI_TEST " + t.name + " ret=aggregate\\n\");\n";
    }

    s += "    cdi_assert(1, \"" + t.name + " executed\");\n";
    s += "    return cdi_assert_failures;\n";
    return s;
}

std::string TestGenerator::assemble(const FunctionInfo& cut, const TestPlan& plan,
                                    std::string_view cut_source,
                                    const std::vector<GeneratedTest>& tests) {
    (void)plan;
    // Reuse the harness generator for compat + runtime + stubs + external-global storage.
    // (generate() only reads the FunctionInfo; the const_cast is safe.)
    generation::GeneratedHarness h =
        harness_.generate(const_cast<FunctionInfo*>(&cut), {});     // prototype-only: gives stubs

    std::string src;
    src += h.compat + "\n";
    src += harness_.generate_runtime_header() + "\n";
    src += "static char cdi_valid_buf[256];  /* a non-NULL 'valid pointer' target */\n\n";
    if (!cut_source.empty()) {
        src += "/* ==== function under test (embedded) ==== */\n";
        src += std::string(cut_source) + "\n\n";
    }
    src += "/* ==== generated stubs ==== */\n" + h.stubs + "\n";

    // Traceability manifest (comment) + test functions.
    src += "/* ==== CDI TEST MANIFEST (traceability) ====\n";
    for (const auto& t : tests) {
        src += "   test " + std::to_string(t.id) + " '" + t.name + "'"
               " category=" + cat_name(t.category) +
               " oracle=" + oracle_name(t.oracle) +
               " target=" + (t.target.empty() ? "-" : t.target) +
               " value=" + (t.value.empty() ? "-" : t.value) +
               " <= requirement: " + t.requirement + "\n";
    }
    src += "==== end manifest ==== */\n\n";

    for (const auto& t : tests) {
        src += "/* CDI_TEST id=" + std::to_string(t.id) + " category=" + cat_name(t.category) +
               " oracle=" + oracle_name(t.oracle) + " traces-to: " + t.requirement + " */\n";
        src += "static int " + t.name + "(void) {\n" + t.body + "}\n\n";
    }

    // Runner.
    src += "int main(void) {\n    int total = 0, passed = 0;\n";
    for (const auto& t : tests) {
        src += "    total++; { int f = " + t.name + "();"
               " if (f == 0) passed++;"
               " printf(\"CDI_RESULT " + t.name + " %s\\n\", f == 0 ? \"PASS\" : \"FAIL\"); }\n";
    }
    src += "    printf(\"CDI_TESTS total=%d passed=%d\\n\", total, passed);\n";
    src += "    return total == passed ? 0 : 1;\n}\n";
    return src;
}

TestSuite TestGenerator::generate(const FunctionInfo& cut, const TestPlan& plan,
                                  std::string_view cut_source, TestGenStats& stats) {
    collect_params(cut);
    TestSuite suite;
    suite.function = plan.function;
    suite.requirements_total = plan.requirements.size();
    ++stats.functions; ++stats.suites;

    // A test's INPUT STATE, not the requirement that asked for it, decides whether it is a
    // duplicate. Every generated test drives ONE target and leaves the rest at their defaults, so
    // "st->accumulator = 0", "arg = 0" and the all-default nominal test are the exact same input -
    // the classic reason a 4-branch function grows a dozen near-identical tests. We collect the
    // intended tests as SPECS first, collapse those with the same input signature (unioning the
    // requirements they trace), and only THEN number, name and render them - so ids stay contiguous.
    struct Spec {
        const TestRequirement* req = nullptr;   // null == the nominal aggregate (all defaults)
        std::string value;
        std::string override_name;
        std::string override_expr;
        std::string sig;                        // "" == the nominal (all-default) input state
    };
    std::vector<Spec> specs;
    std::vector<const TestRequirement*> nominal_reqs;   // non-drivable -> ride on the nominal state

    for (const TestRequirement& r : plan.requirements) {
        // Drivable: has a parameter target and concrete values.
        auto it = r.target.empty() ? param_index_.end() : param_index_.find(r.target);
        const bool drivable = !r.values.empty() && it != param_index_.end() &&
                              settable(params_[it->second].type);
        if (!drivable) { nominal_reqs.push_back(&r); continue; }

        ++suite.requirements_covered;
        const Param& p = params_[it->second];
        for (const std::string& v : r.values) {
            Spec s;
            s.req = &r;
            s.value = v;
            s.override_name = p.name;
            s.override_expr = value_expr(p, v);
            // A value that leaves the target at its default ("0" for a scalar/enum, a valid object
            // for a pointer) produces the SAME state as the nominal test. Only a genuine departure
            // from the default - NULL, a boundary, a nominal-but-nonzero - is its own input.
            const bool default_state = (v == "0") || (v == "valid");
            s.sig = default_state ? std::string() : (r.target + "=" + v);
            specs.push_back(std::move(s));
        }
    }

    // The all-default state EXECUTES every non-drivable requirement (error paths, branch-coverage
    // notes), and it is the same state a default-valued driven test produces. So it is just one more
    // spec with an empty signature; the dedup below folds it in rather than emitting a separate copy.
    if (!nominal_reqs.empty() || specs.empty()) {
        specs.push_back(Spec{});   // req == nullptr, empty signature
    }

    // COLLAPSE by input signature, preserving order and unioning traceability.
    std::vector<Spec> unique;
    std::vector<std::vector<const TestRequirement*>> traced;   // reqs folded into each kept spec
    std::map<std::string, std::size_t> by_sig;
    for (Spec& s : specs) {
        auto it = by_sig.find(s.sig);
        if (it == by_sig.end()) {
            by_sig[s.sig] = unique.size();
            traced.emplace_back();
            if (s.req) traced.back().push_back(s.req);
            unique.push_back(std::move(s));
        } else if (s.req) {
            traced[it->second].push_back(s.req);   // same input, different reason: keep the reason
        }
    }
    // Non-drivable requirements are covered by whichever kept spec owns the all-default state.
    if (auto it = by_sig.find(std::string()); it != by_sig.end()) {
        for (const TestRequirement* nr : nominal_reqs) traced[it->second].push_back(nr);
    }
    suite.requirements_covered += nominal_reqs.size();

    int next_id = 1;
    std::vector<GeneratedTest> tests;
    for (std::size_t i = 0; i < unique.size(); ++i) {
        const Spec& s = unique[i];
        const bool nominal = s.sig.empty();
        const TestRequirement* lead = traced[i].empty() ? nullptr : traced[i].front();

        GeneratedTest t;
        t.id = next_id++;
        t.category = lead ? lead->category : TestCategory::Branch;
        t.oracle = plan.oracle;
        t.target = nominal ? std::string() : s.override_name;
        t.value  = nominal ? std::string() : s.value;

        // Union of every requirement this one input state stands in for.
        std::string trace;
        for (const TestRequirement* rq : traced[i]) {
            if (rq->description.empty()) continue;
            if (!trace.empty()) trace += "; ";
            trace += rq->description;
        }
        t.requirement = trace;

        t.stubs.assign(plan.external_deps.begin(), plan.external_deps.end());
        t.globals.assign(plan.global_outputs.begin(), plan.global_outputs.end());

        std::string vlabel = s.value;
        for (char& c : vlabel) if (!(std::isalnum((unsigned char)c))) c = '_';
        t.name = nominal
            ? "cdi_test_" + std::to_string(t.id) + "_nominal"
            : "cdi_test_" + std::to_string(t.id) + "_" + cat_name(t.category) +
                  (vlabel.empty() ? "" : "_" + vlabel);
        // A C identifier: category spellings contain '-' (e.g. "equivalence-class").
        for (char& c : t.name)
            if (!(std::isalnum((unsigned char)c) || c == '_')) c = '_';

        // A default-state driven spec renders identically to the nominal test, so passing its
        // (default) override through is harmless; the pure nominal carries empty overrides.
        t.body = emit_test_body(cut, t, s.override_name, s.override_expr);
        tests.push_back(std::move(t));
        ++stats.tests;
        if (!t.requirement.empty()) ++stats.traced;
        stats.by_category[static_cast<int>(t.category) % 16]++;
    }

    suite.unsupported = plan.unsupported.size();
    stats.unsupported_reqs += plan.unsupported.size();
    suite.tests = std::move(tests);
    suite.source = assemble(cut, plan, cut_source, suite.tests);
    return suite;
}

}  // namespace cdi::testgen
