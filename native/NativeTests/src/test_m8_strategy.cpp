//==============================================================================
// M8 Test-Strategy Engine tests - strategy extraction (boundaries, switches, null, enum,
// boolean), oracle classification, and the SAS_ECU corpus sweep (Test Plan metrics).
//==============================================================================

#include "analysis/program_analyzer.h"
#include "core/arena.h"
#include "core/diagnostic.h"
#include "frontend/parser.h"
#include "frontend/preprocessor.h"
#include "frontend/source_manager.h"
#include "profile/tasking_profile.h"
#include "semantic/analyzer.h"
#include "strategy/strategy_engine.h"

#include "test_harness.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

using namespace cdi::core;
using namespace cdi::frontend;
using namespace cdi::semantic;
using namespace cdi::analysis;
using namespace cdi::strategy;
using cdi::profile::TASKINGProfile;

namespace {

struct Pipe {
    SourceManager sm; DiagnosticSink d;
    std::vector<Token> toks;
    std::unique_ptr<Arena> arena = std::make_unique<Arena>();
    Decl* tu = nullptr;
    SemanticModel sema; ProgramModel prog;
    TASKINGProfile profile;

    void run(std::string_view src) {
        FileId f = sm.add_virtual_file("cut.c", std::string(src));
        Preprocessor pp(sm, &profile, d); pp.seed_predefined();
        (void)pp.set_main_file(f);
        toks = pp.run();
        Parser parser(toks, &profile, *arena, d);
        tu = parser.parse_translation_unit();
        Analyzer az(&profile, d); az.analyze(tu, sema);
        ProgramAnalyzer pa(sema); pa.analyze(tu, prog);
    }
    FunctionInfo* fn(std::string_view name) {
        for (auto& f : prog.functions) if (f.sym && f.sym->name == name) return &f;
        return nullptr;
    }
    TestPlan plan(std::string_view name) {
        StrategyEngine eng(sema, prog); StrategyStats st{};
        return eng.analyze(*fn(name), st);
    }
};

bool has_category(const TestPlan& p, TestCategory c) {
    for (const auto& r : p.requirements) if (r.category == c) return true;
    return false;
}
const TestRequirement* find_cat(const TestPlan& p, TestCategory c) {
    for (const auto& r : p.requirements) if (r.category == c) return &r;
    return nullptr;
}
bool contains(const std::string& h, const std::string& n) { return h.find(n) != std::string::npos; }

void test_boundary_extraction() {
    TEST("if (speed > 100) yields a boundary requirement {99,100,101}");
    Pipe p; p.run("int limit(int speed){ if (speed > 100) return 1; return 0; }");
    TestPlan plan = p.plan("limit");
    CHECK(plan.branches == 1);
    const TestRequirement* b = find_cat(plan, TestCategory::Boundary);
    REQUIRE(b != nullptr);
    CHECK(contains(b->inputs, "99"));
    CHECK(contains(b->inputs, "100"));
    CHECK(contains(b->inputs, "101"));
}

// WI-37 regression. A cast around a constant used to defeat boundary extraction entirely:
// `if (n == 0)` produced a drivable boundary, `if (n == (unsigned long) 0)` produced NONE.
//
// Guarding this is worth a test of its own because the failure was SILENT - no diagnostic, no
// unsupported-case count, just a branch quietly missing from the plan. Explicitly-cast constants
// are the norm in MISRA-influenced embedded C (`( size_t ) 0`, `( TickType_t ) 0`), so the
// omission suppressed boundaries across a whole corpus while every test stayed green.
void test_boundary_through_cast() {
    TEST("WI-37: a cast around the constant does not suppress the boundary");
    Pipe p; p.run("int gate(unsigned long n){ if (n == (unsigned long) 0) return 1; return 0; }");
    TestPlan plan = p.plan("gate");

    const TestRequirement* b = find_cat(plan, TestCategory::Boundary);
    REQUIRE(b != nullptr);

    // Drivability is the point, not merely the requirement's existence: a boundary that names no
    // target cannot be turned into a test, so it would be a regression in all but name.
    CHECK(b->target == "n");
    CHECK(contains(b->inputs, "0"));
}

// WI-35: a predicate written against a CONST LOCAL that aliases a parameter is drivable through
// that parameter. `T * const local = param;` and `const T v = param->member;` are pervasive in
// FreeRTOS and MISRA-style code, and every predicate written against such a local was reported
// non-drivable - so the test could not be generated even though the value was fully controllable.
//
// Both VAL-01 (list.c:143) and VAL-02 (stream_buffer.c:732) were blamed on missing member-access
// analysis. Member access worked; THIS was the blocker in both.
void test_const_alias_of_parameter_is_drivable() {
    TEST("WI-35: a predicate on a const local resolves to the parameter it aliases");

    // The plan MUST be bound to a named local. find_cat returns a pointer INTO it, so calling it
    // on the temporary that plan() returns leaves a dangling pointer as soon as the full expression
    // ends - which is precisely how the first version of this test "failed" while the engine was
    // right all along.
    { Pipe p; p.run("int f(int n){ const int copy = n; if (copy == 7) return 1; return 0; }");
      TestPlan plan = p.plan("f");
      const TestRequirement* b = find_cat(plan, TestCategory::Boundary);
      REQUIRE(b != nullptr);
      CHECK(b->target == "n"); }                    // not "copy", not empty

    { Pipe p; p.run("struct S { int v; };\n"
                    "int g(struct S * s){ const int c = s->v; if (c == 42) return 1; return 0; }");
      TestPlan plan = p.plan("g");
      const TestRequirement* b = find_cat(plan, TestCategory::Boundary);
      REQUIRE(b != nullptr);
      CHECK(b->target == "s->v"); }                 // through the alias, to the member path

    // A NON-const local must stay undrivable: it may be reassigned later, so driving the
    // parameter would not control it. A wrong "drivable" is worse than a missing one - it yields a
    // test that cannot fail for the reason it claims.
    { Pipe p; p.run("int h(int n){ int copy = n; copy = 3; if (copy == 7) return 1; return 0; }");
      TestPlan plan = p.plan("h");
      const TestRequirement* b = find_cat(plan, TestCategory::Boundary);
      if (b != nullptr) CHECK(b->target != "n"); }
}

// WI-36: assert scaffolding is not authored control flow.
//
// `configASSERT(x)` expands to `if((x)==0){ disable_interrupts(); for(;;); }`. On FreeRTOS
// timers.c that accounts for 17 of 48 branches and 17 of 21 loops, so a coverage figure over the
// combined total says almost nothing about the code the author actually wrote. Recognition is
// STRUCTURAL - a branch whose taken side never returns - so it needs no macro name.
void test_defensive_branches_are_counted_separately() {
    TEST("WI-36: a halting guard is a defensive branch, not an authored one");

    { Pipe p; p.run("void disable(void);\n"
                    "int f(int * p, int n){\n"
                    "  if ((p) == 0) { disable(); for(;;); }\n"   // the assert shape
                    "  if (n > 5) { return 1; }\n"                // authored
                    "  return 0; }");
      TestPlan plan = p.plan("f");
      CHECK(plan.branches == 1);              // only the authored `if`
      CHECK(plan.defensive_branches == 1);
      CHECK(plan.defensive_loops == 1); }     // the for(;;) inside the guard

    // A bare infinite loop is a task main loop, NOT scaffolding. Calling it defensive would be as
    // wrong as calling the assert's loop functional - the difference is being inside a guard.
    { Pipe p; p.run("void step(void);\n"
                    "void task(void){ for(;;) { step(); } }");
      TestPlan plan = p.plan("task");
      CHECK(plan.loops == 1);
      CHECK(plan.defensive_loops == 0);
      // and it must not ask for "0, 1, many iterations" of a loop that never ends
      CHECK(!has_category(plan, TestCategory::Loop)); }
}

// WI-40: fall-through labels share one body, so they are one OUTCOME, not several.
// FreeRTOS timers.c groups 9 labels into 5 outcomes; a test per label doubled the suite for
// identical coverage.
void test_switch_groups_fallthrough_labels() {
    TEST("WI-40: fall-through case labels collapse to one test per distinct body");
    Pipe p; p.run(
        "int dispatch(int mode){ switch(mode){ "
        "case 0: case 1: return 1; "     // one body, two labels
        "case 2: return 2; "
        "default: return -1; } }");
    TestPlan plan = p.plan("dispatch");
    const TestRequirement* sw = find_cat(plan, TestCategory::Switch);
    REQUIRE(sw != nullptr);
    CHECK(sw->values.size() == 2);                     // outcomes: {1, 2} - not {0, 1, 2}
    CHECK(contains(sw->rationale, "fall-through"));    // the grouping is disclosed, not hidden
    CHECK(contains(sw->rationale, "0"));               // and the grouped labels are still listed
}

// WI-42: a mask test is not a range test. `0 & m` is always 0 and `MAX & m` is always m, so range
// extremes cannot reach the partial-overlap case - the only one separating any-set from all-set.
void test_mask_test_gets_bit_combinations() {
    TEST("WI-42: a bitwise-AND predicate asks for bit combinations, not range extremes");
    Pipe p; p.run(
        "int wait_bits(unsigned cur, unsigned want){ if ((cur & want) != 0) return 1; return 0; }");
    TestPlan plan = p.plan("wait_bits");

    const TestRequirement* mask = nullptr;
    for (const auto& r : plan.requirements)
        if (contains(r.description, "bit combinations")) { mask = &r; break; }
    REQUIRE(mask != nullptr);
    CHECK(mask->target == "cur");             // drivable, named
    CHECK(mask->values.size() >= 4);          // none / one bit / exactly / superset
}

void test_switch_cases() {
    TEST("switch(mode) yields a switch requirement listing cases + default");
    Pipe p; p.run(
        "int dispatch(int mode){ switch(mode){ case 0: return 1; case 1: return 2; "
        "case 2: return 3; default: return -1; } }");
    TestPlan plan = p.plan("dispatch");
    CHECK(plan.switches == 1);
    const TestRequirement* sw = find_cat(plan, TestCategory::Switch);
    REQUIRE(sw != nullptr);
    CHECK(contains(sw->inputs, "0"));
    CHECK(contains(sw->inputs, "1"));
    CHECK(contains(sw->inputs, "2"));
    CHECK(contains(sw->inputs, "default"));
}

void test_null_handling() {
    TEST("pointer == NULL yields a null-handling requirement");
    Pipe p; p.run("int deref(int* ptr){ if (ptr == 0) return -1; return *ptr; }");
    TestPlan plan = p.plan("deref");
    CHECK(has_category(plan, TestCategory::NullHandling));
    // The pointer parameter itself also drives a null requirement.
    bool ptr_param_null = false;
    for (const auto& pp : plan.parameters)
        if (pp.role == ParamRole::Pointer) ptr_param_null = true;
    CHECK(ptr_param_null);
}

void test_enum_cases() {
    TEST("enum parameter yields one test per enumerator");
    Pipe p; p.run(
        "enum Color { RED, GREEN, BLUE };\n"
        "int pick(enum Color c){ return (int)c; }\n");
    TestPlan plan = p.plan("pick");
    const TestRequirement* ec = find_cat(plan, TestCategory::EnumCase);
    REQUIRE(ec != nullptr);
    CHECK(contains(ec->inputs, "RED"));
    CHECK(contains(ec->inputs, "GREEN"));
    CHECK(contains(ec->inputs, "BLUE"));
    // The parameter plan lists all three enumerators.
    for (const auto& pp : plan.parameters)
        if (pp.role == ParamRole::Enum) CHECK(pp.interesting_values.size() == 3);
}

void test_boolean_param() {
    TEST("_Bool parameter yields a boolean-value requirement (true/false)");
    Pipe p; p.run("int use(_Bool flag){ return flag ? 1 : 0; }");
    TestPlan plan = p.plan("use");
    CHECK(has_category(plan, TestCategory::BooleanValue));
}

void test_oracle_auto_verifiable() {
    TEST("oracle: a pure function is automatically verifiable");
    Pipe p; p.run("int add(int a, int b){ return a + b; }");
    TestPlan plan = p.plan("add");
    CHECK(plan.oracle == OracleClass::AutomaticallyVerifiable);
    CHECK(!plan.oracle_reason.empty());
}

void test_oracle_stub_driven() {
    TEST("oracle: a function calling an external is stub-driven");
    Pipe p; p.run("int ext_read(void);\nint compute(int x){ return x + ext_read(); }");
    TestPlan plan = p.plan("compute");
    CHECK(plan.oracle == OracleClass::StubDriven);
    CHECK(!plan.external_deps.empty());
}

void test_oracle_user_required_hardware() {
    TEST("oracle: reading a volatile (hardware) global requires user assertion");
    Pipe p; p.run("volatile int SFR_REG;\nint read_reg(void){ return SFR_REG; }");
    TestPlan plan = p.plan("read_reg");
    CHECK(plan.oracle == OracleClass::UserAssertionRequired);
    CHECK(contains(plan.oracle_reason, "volatile"));
}

void test_oracle_user_required_void() {
    TEST("oracle: a void function with no global writes needs a user assertion");
    Pipe p; p.run("void noop(int x){ (void)x; }");
    TestPlan plan = p.plan("noop");
    CHECK(plan.oracle == OracleClass::UserAssertionRequired);
}

void test_plan_describes_dependencies_and_globals() {
    TEST("a plan records external deps, global state, and per-requirement rationale");
    Pipe p; p.run(
        "extern int g_out;\n"
        "int helper(int);\n"
        "int work(int x){ g_out = helper(x); return g_out; }\n");
    TestPlan plan = p.plan("work");
    CHECK(has_category(plan, TestCategory::Dependency));   // stub 'helper'
    CHECK(has_category(plan, TestCategory::GlobalState));  // g_out written
    // Every requirement explains why it exists.
    for (const auto& r : plan.requirements) CHECK(!r.rationale.empty());
}

//------------------------------------------------------------------------------
// Corpus sweep: strategy metrics across SAS_ECU functions.
//------------------------------------------------------------------------------
const char* corpus_root() {
    if (const char* e = std::getenv("CDI_SAS_ECU")) return e;
    return "C:/Users/sahil/Documents/Codex/SAS_ECU-PV1_BOARDV6_V61_WithSecurity (1)";
}

void test_corpus_strategy_coverage() {
    TEST("SAS_ECU corpus: Test-Strategy Engine produces plans (primary metrics)");
    namespace fs = std::filesystem;
    CDI_SKIP_UNLESS_CORPUS();
    const std::string root = corpus_root();
    std::error_code ec;
    if (!fs::exists(root, ec)) { std::printf("  [corpus not found; SKIP]\n"); CHECK(true); return; }

    std::vector<std::string> inc_dirs, tus;
    std::unordered_set<std::string> seen;
    for (auto it = fs::recursive_directory_iterator(root, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        if (!it->is_regular_file(ec)) continue;
        const auto ext = it->path().extension().string();
        if (ext == ".h") {
            fs::path dir = it->path().parent_path();
            for (int up = 0; up < 3 && !dir.empty(); ++up) {
                std::string s = dir.string();
                if (seen.insert(s).second) inc_dirs.push_back(s);
                dir = dir.parent_path();
            }
        } else if (ext == ".c") tus.push_back(it->path().string());
    }
    if (tus.empty()) { std::printf("  [no TUs; SKIP]\n"); CHECK(true); return; }

    TASKINGProfile profile;
    StrategyStats T{};
    for (const std::string& tu : tus) {
        SourceManager sm; DiagnosticSink d;
        Preprocessor pp(sm, &profile, d);
        for (const std::string& dir : inc_dirs) pp.add_system_dir(dir);
        pp.add_system_dir("Frontend/test_support/ccstdlib");
        pp.add_system_dir("../Frontend/test_support/ccstdlib");
        pp.seed_predefined(); pp.define_object("__CPU_TC33X__", "1");
        auto id = sm.load_file(tu);
        if (!id || !pp.set_main_file(id.value())) continue;
        std::vector<Token> toks = pp.run();
        Arena arena; Parser parser(toks, &profile, arena, d);
        Decl* unit = parser.parse_translation_unit();
        SemanticModel sema; Analyzer az(&profile, d); az.analyze(unit, sema);
        ProgramModel prog; ProgramAnalyzer pa(sema); pa.analyze(unit, prog);

        StrategyEngine eng(sema, prog);
        for (auto& fi : prog.functions)
            if (fi.defined) (void)eng.analyze(fi, T);
    }

    std::printf("\n  ======== M8 PROGRESS: TEST STRATEGY ENGINE vs SAS_ECU ========\n");
    std::printf("    functions analyzed             : %zu\n", T.functions_analyzed);
    std::printf("    Test Plans generated           : %zu\n", T.plans_generated);
    std::printf("    test requirements              : %zu\n", T.requirements);
    std::printf("    branches identified            : %zu\n", T.branches);
    std::printf("    boundary opportunities         : %zu\n", T.boundary_opportunities);
    std::printf("    switch statements              : %zu\n", T.switches);
    std::printf("    loops                          : %zu\n", T.loops);
    std::printf("    enum-case requirements         : %zu\n", T.enum_cases);
    std::printf("    null-handling requirements     : %zu\n", T.null_checks);
    std::printf("    ORACLE classification:\n");
    std::printf("        automatically-verifiable   : %zu\n", T.oracle_auto);
    std::printf("        stub-driven                : %zu\n", T.oracle_stub);
    std::printf("        user-assertion-required    : %zu\n", T.oracle_user);
    std::printf("        unknown                    : %zu\n", T.oracle_unknown);
    std::printf("    unsupported cases              : %zu\n", T.unsupported);
    std::printf("  ==============================================================\n");

    CHECK(T.plans_generated > 0);
    CHECK(T.requirements > 0);
}

}  // namespace

void run_m8_strategy_tests() {
    test_boundary_extraction();
    test_boundary_through_cast();
    test_const_alias_of_parameter_is_drivable();
    test_defensive_branches_are_counted_separately();
    test_switch_groups_fallthrough_labels();
    test_mask_test_gets_bit_combinations();
    test_switch_cases();
    test_null_handling();
    test_enum_cases();
    test_boolean_param();
    test_oracle_auto_verifiable();
    test_oracle_stub_driven();
    test_oracle_user_required_hardware();
    test_oracle_user_required_void();
    test_plan_describes_dependencies_and_globals();
    test_corpus_strategy_coverage();
}
