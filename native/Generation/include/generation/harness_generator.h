// generation/harness_generator.h - generate a compilable unit-test harness (M7).
//
// PURPOSE
//   From the program-analysis result, emit the three pieces of a unit-test environment for a
//   chosen function-under-test (CUT): STUBS for every external dependency, a DRIVER that sets
//   up and invokes the CUT, and a profile-driven COMPAT header that neutralises TASKING
//   extensions so the whole thing builds with a plain compiler (tricore-elf-gcc / gcc).
//
// SCOPE (M7 is "generated code BUILDS", not "tests are intelligent")
//   No test-case generation, no coverage, no boundary analysis. The driver initialises globals
//   and parameters to zero and calls the CUT once, with hook points for later assertions.
//
// DEPENDENCIES  Frontend (AST), Semantic, Analysis, Profile, generation/c_printer.

#pragma once

#include "analysis/program_model.h"
#include "frontend/ast.h"
#include "profile/compiler_profile.h"
#include "semantic/semantic_model.h"

#include <string>
#include <string_view>
#include <vector>

namespace cdi::generation {

using cdi::analysis::ProgramModel;
using cdi::analysis::FunctionInfo;
using cdi::semantic::SemanticModel;
using cdi::frontend::Type;

struct GeneratedHarness {
    std::string compat;    // the TASKING-neutralising header
    std::string stubs;     // stub definitions + external global storage
    std::string driver;    // the CUT driver (main)
    std::string source;    // full single-file harness (compat + stubs + [cut] + driver)

    std::size_t stub_count = 0;
    std::size_t global_defs = 0;
    bool        cut_signature_ok = false;   // the CUT prototype rendered
    bool        complete = false;           // every stub + the driver rendered
    std::vector<std::string> unsupported;   // constructs that could not be rendered
};

class HarnessGenerator {
public:
    HarnessGenerator(SemanticModel& sema, ProgramModel& prog,
                     const profile::CompilerProfile* profile)
        : sema_(sema), prog_(prog), profile_(profile) {}

    // Generate a harness for `cut`. If `cut_source` is non-empty it is embedded verbatim
    // (self-contained build); otherwise only the CUT's forward declaration is emitted (the CUT
    // is expected to be compiled from its own TU and linked).
    [[nodiscard]] GeneratedHarness generate(FunctionInfo* cut, std::string_view cut_source = {});

    // Just the compat header (profile-driven). Public so tests / tooling can emit it once.
    [[nodiscard]] std::string generate_compat_header() const;
    // The runtime support (stub observation/config/reporting). Public for the same reason.
    [[nodiscard]] std::string generate_runtime_header() const;

private:
    std::string gen_stub(const FunctionInfo& fn, GeneratedHarness& h);
    std::string gen_extern_stub(std::string_view name, const Type* fn_type, GeneratedHarness& h);
    std::string gen_global_defs(GeneratedHarness& h);
    std::string gen_driver(const FunctionInfo& cut, GeneratedHarness& h);

    SemanticModel&                  sema_;
    ProgramModel&                   prog_;
    const profile::CompilerProfile* profile_;
};

}  // namespace cdi::generation
