// testmodel/builder.h - build the canonical TestProject from the frozen pipeline (M10).
//
// Converts a Strategy TestPlan (+ analysis + semantics) into TestCases, the canonical source of
// truth. Downstream, C is a RENDERING of these TestCases (see renderer.h), never the reverse.

#pragma once

#include "analysis/program_model.h"
#include "profile/compiler_profile.h"
#include "semantic/semantic_model.h"
#include "strategy/test_plan.h"
#include "testmodel/test_case.h"

#include <string_view>

namespace cdi::testmodel {

class TestProjectBuilder {
public:
    TestProjectBuilder(semantic::SemanticModel& sema, analysis::ProgramModel& prog,
                       const profile::CompilerProfile* profile)
        : sema_(sema), prog_(prog), profile_(profile) {}

    // Build a project for one CUT. `cut_source` is embedded so the project renders standalone.
    [[nodiscard]] TestProject build(const analysis::FunctionInfo& cut,
                                    const strategy::TestPlan& plan, std::string_view cut_source);

private:
    // FB1: lazily derive the ConstructorIndex from the whole program (EK1 KnowledgeExtractor over the
    // model's signatures + typedefs), so per-CUT fixtures can be resolved. Built once.
    void ensure_fixture_index();

    semantic::SemanticModel&        sema_;
    analysis::ProgramModel&         prog_;
    const profile::CompilerProfile* profile_;
    environment::ConstructorIndex   fixture_index_;
    bool                            fixture_index_built_ = false;
};

}  // namespace cdi::testmodel
