//==============================================================================
// M14 Intelligent Test Expansion - iterative coverage-driven generation that closes gaps,
// justifies every new test, never duplicates, and records why it stopped.
//==============================================================================

#include "analysis/program_analyzer.h"
#include "core/arena.h"
#include "core/diagnostic.h"
#include "expansion/expansion_engine.h"
#include "frontend/parser.h"
#include "frontend/preprocessor.h"
#include "frontend/source_manager.h"
#include "profile/tasking_profile.h"
#include "semantic/analyzer.h"
#include "testmodel/host_backend.h"

#include "test_harness.h"

#include <cstdio>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

using namespace cdi::core;
using namespace cdi::frontend;
using namespace cdi::semantic;
using namespace cdi::analysis;
using namespace cdi::expansion;
using cdi::testmodel::HostMsvcBackend;
using cdi::profile::TASKINGProfile;

namespace {

struct Env {
    SourceManager sm; DiagnosticSink d;
    std::unique_ptr<Arena> arena = std::make_unique<Arena>();
    SemanticModel sema; ProgramModel prog;
    TASKINGProfile profile;
    FileId file{};
    FunctionInfo* cut = nullptr;
    void build(std::string_view src, std::string_view name) {
        file = sm.add_virtual_file("cut.c", std::string(src));
        Preprocessor pp(sm, &profile, d); pp.seed_predefined(); (void)pp.set_main_file(file);
        std::vector<Token> toks = pp.run();
        Parser parser(toks, &profile, *arena, d);
        Decl* tu = parser.parse_translation_unit();
        Analyzer az(&profile, d); az.analyze(tu, sema);
        ProgramAnalyzer pa(sema); pa.analyze(tu, prog);
        for (auto& f : prog.functions) if (f.sym && f.sym->name == name) cut = &f;
    }
};

const char* kClassify =
    "int classify(int speed){\n"
    "    if (speed > 100) return 2;\n"
    "    if (speed < 0) return 0;\n"
    "    return 1;\n"
    "}\n";

void test_expansion_improves_coverage() {
    TEST("M14: from a weak initial suite, expansion measurably improves coverage");
    HostMsvcBackend backend;
    if (!backend.available()) { std::printf("  [host backend unavailable; SKIP]\n"); CHECK(true); return; }
    Env e; e.build(kClassify, "classify"); REQUIRE(e.cut);

    ExpansionEngine eng(e.sema, e.prog, &e.profile, backend);
    ExpansionResult r = eng.expand(*e.cut, kClassify, e.sm, e.file, 100.0, 8, /*seed_minimal=*/true);

    std::printf("  initial decision %.0f%%, final %.0f%%, +%zu tests, %zu dups avoided, %d iters, stop='%s'\n",
                r.initial.decision_pct(), r.final_.decision_pct(), r.added_tests,
                r.duplicates_avoided, r.iterations, r.stop_reason.c_str());
    CHECK(r.ran);
    CHECK(r.final_.decision_pct() > r.initial.decision_pct());   // measurable improvement
    CHECK(r.added_tests >= 2);                                   // closed speed>100 and speed<0 (true)
    CHECK(r.stop_reason == "coverage target reached");
    // Every added test justifies itself.
    for (const auto& a : r.added) {
        CHECK(!a.gap_closed.empty());
        CHECK(!a.why_insufficient.empty());
    }
}

void test_expansion_terminates_when_covered() {
    TEST("M14: a suite already at target adds no tests and reports target reached");
    HostMsvcBackend backend;
    if (!backend.available()) { std::printf("  [host backend unavailable; SKIP]\n"); CHECK(true); return; }
    Env e; e.build(kClassify, "classify"); REQUIRE(e.cut);

    ExpansionEngine eng(e.sema, e.prog, &e.profile, backend);
    // Full strategy set (boundary tests present) -> already covers both decisions.
    ExpansionResult r = eng.expand(*e.cut, kClassify, e.sm, e.file, 100.0, 8, /*seed_minimal=*/false);
    CHECK(r.ran);
    CHECK(r.added_tests == 0);
    CHECK(r.stop_reason == "coverage target reached");
}

void test_expansion_no_duplicate_tests() {
    TEST("M14: expansion never regenerates an equivalent test (unique input signatures)");
    HostMsvcBackend backend;
    if (!backend.available()) { std::printf("  [host backend unavailable; SKIP]\n"); CHECK(true); return; }
    Env e; e.build(kClassify, "classify"); REQUIRE(e.cut);
    ExpansionEngine eng(e.sema, e.prog, &e.profile, backend);
    ExpansionResult r = eng.expand(*e.cut, kClassify, e.sm, e.file, 100.0, 8, true);

    std::unordered_set<std::string> sigs;
    bool unique = true;
    for (const auto& c : eng.project().cases)
        for (const auto& in : c.inputs)
            if (!sigs.insert(in.target + "=" + in.value).second) unique = false;
    CHECK(unique);   // no two tests share a single-parameter input assignment
}

void test_expansion_symbolic_reason() {
    TEST("M14: an uncovered non-parameter decision is recorded as needing symbolic reasoning");
    HostMsvcBackend backend;
    if (!backend.available()) { std::printf("  [host backend unavailable; SKIP]\n"); CHECK(true); return; }
    // The decision is on a LOCAL (y), not a parameter -> expansion cannot drive it.
    const char* src =
        "int f(int x){\n"
        "    int y = x * x;\n"
        "    if (y > 1000000) return 1;\n"   // hard to reach; y is not a parameter
        "    return 0;\n"
        "}\n";
    Env e; e.build(src, "f"); REQUIRE(e.cut);
    ExpansionEngine eng(e.sema, e.prog, &e.profile, backend);
    ExpansionResult r = eng.expand(*e.cut, src, e.sm, e.file, 100.0, 6, /*seed_minimal=*/true);

    std::printf("  stop='%s', remaining=%zu\n", r.stop_reason.c_str(), r.remaining.size());
    CHECK(r.ran);
    // It could not close the y>1000000 gap by parameter driving.
    bool symbolic = false;
    for (const auto& u : r.remaining) if (u.reason.find("symbolic") != std::string::npos) symbolic = true;
    CHECK(symbolic);
    CHECK(r.stop_reason.find("symbolic") != std::string::npos ||
          r.stop_reason == "no further parameter-driven opportunities");
}

}  // namespace

void run_m14_expansion_tests() {
    test_expansion_improves_coverage();
    test_expansion_terminates_when_covered();
    test_expansion_no_duplicate_tests();
    test_expansion_symbolic_reason();
}
