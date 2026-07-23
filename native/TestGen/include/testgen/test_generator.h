// testgen/test_generator.h - turn a Test Plan into an EXECUTABLE, multi-test harness (M9).
//
// PURPOSE
//   Each Test Requirement (M8) becomes one or more concrete, executable test cases that set up
//   parameters/globals/stubs, invoke the CUT, and assert - injected into the M7.5 runtime
//   harness. Every generated test traces back to the requirement(s) it satisfies.
//
// SCOPE (M9 = correctness, not minimisation)
//   One correct executable test per drivable requirement value. No test reduction, no coverage
//   optimisation. Assertions are execution/robustness (smoke + crash-guard) plus recorded
//   behaviour; spec/golden oracles come later.
//
// DEPENDENCIES  Frontend (AST), Semantic, Analysis, Strategy (TestPlan), Generation (harness
//   pieces + c_printer), Profile.

#pragma once

#include "analysis/program_model.h"
#include "generation/harness_generator.h"
#include "profile/compiler_profile.h"
#include "semantic/semantic_model.h"
#include "strategy/test_plan.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace cdi::testgen {

using cdi::semantic::SemanticModel;
using cdi::analysis::ProgramModel;
using cdi::analysis::FunctionInfo;
using cdi::strategy::TestPlan;
using cdi::strategy::TestCategory;
using cdi::strategy::OracleClass;
using cdi::frontend::Type;

// One generated executable test, with its traceability metadata.
struct GeneratedTest {
    int              id = 0;
    std::string      name;
    TestCategory     category = TestCategory::Branch;
    OracleClass      oracle = OracleClass::Unknown;
    std::string      requirement;   // the requirement description (traceability)
    std::string      target;        // parameter driven (if any)
    std::string      value;         // concrete value used
    std::vector<std::string> stubs; // required stubs
    std::vector<std::string> globals;
    std::string      body;          // the C function body (goes in cdi_test_<id>)
};

struct TestSuite {
    std::string                 function;
    std::vector<GeneratedTest>  tests;
    std::string                 source;      // full compilable multi-test harness
    std::size_t                 requirements_total = 0;
    std::size_t                 requirements_covered = 0;
    std::size_t                 unsupported = 0;
};

struct TestGenStats {
    std::size_t functions = 0;
    std::size_t suites = 0;
    std::size_t tests = 0;
    std::size_t traced = 0;            // tests carrying a requirement link
    std::size_t unsupported_reqs = 0;
    std::size_t by_category[16] = {0};
};

class TestGenerator {
public:
    TestGenerator(SemanticModel& sema, ProgramModel& prog,
                  const profile::CompilerProfile* profile)
        : sema_(sema), prog_(prog), profile_(profile), harness_(sema, prog, profile) {}

    // Build a multi-test suite for `cut` from its `plan`. `cut_source` is embedded so the suite
    // is self-contained and executable.
    [[nodiscard]] TestSuite generate(const FunctionInfo& cut, const TestPlan& plan,
                                     std::string_view cut_source, TestGenStats& stats);

private:
    struct Param { std::string name; const Type* type; std::string role_cast; };

    void collect_params(const FunctionInfo& cut);
    std::string emit_test_body(const FunctionInfo& cut, const GeneratedTest& t,
                               const std::string& override_name, const std::string& override_expr);
    std::string value_expr(const Param& p, const std::string& value);
    std::string assemble(const FunctionInfo& cut, const TestPlan& plan, std::string_view cut_source,
                         const std::vector<GeneratedTest>& tests);

    SemanticModel&                  sema_;
    ProgramModel&                   prog_;
    const profile::CompilerProfile* profile_;
    generation::HarnessGenerator    harness_;
    std::vector<Param>              params_;
    std::unordered_map<std::string, std::size_t> param_index_;
};

}  // namespace cdi::testgen
