// strategy/test_plan.h - the Test Plan: HOW to test a function, not the test code (M8).
//
// PURPOSE
//   The Test Strategy Engine's output. For one function-under-test it describes what should be
//   tested and WHY - parameters and their interesting values, branch/loop/switch conditions,
//   boundary opportunities, the stubs and globals involved, and an ORACLE classification saying
//   whether an expected result can be produced automatically. It is a PLAN, not generated C.
//
// DEPENDENCIES  Semantic (Symbol), Analysis (FunctionInfo). No code generation.

#pragma once

#include "analysis/program_model.h"
#include "semantic/semantic_model.h"

#include <cstdint>
#include <string>
#include <vector>

namespace cdi::strategy {

using cdi::semantic::Symbol;
using cdi::analysis::FunctionInfo;

// The reason a test requirement exists (the user's taxonomy).
enum class TestCategory : std::uint8_t {
    Boundary, EquivalenceClass, NullHandling, Range, ErrorPath, Branch, Loop, Switch,
    Dependency, GlobalState, FunctionPointer, EnumCase, BooleanValue,
};
[[nodiscard]] const char* to_string(TestCategory c) noexcept;

// Whether an expected result can be produced automatically - and why.
enum class OracleClass : std::uint8_t {
    AutomaticallyVerifiable,   // deterministic output from inputs (+stubs): regression/golden ok
    StubDriven,                // behaviour determined by stubbed externals we control
    UserAssertionRequired,     // needs domain knowledge / touches hardware / opaque effect
    Unknown,                   // cannot be analysed (unresolved types/structure)
};
[[nodiscard]] const char* to_string(OracleClass o) noexcept;

// How a parameter should be exercised.
enum class ParamRole : std::uint8_t { Scalar, Pointer, Enum, Boolean, Struct, FunctionPtr, Unknown };
[[nodiscard]] const char* to_string(ParamRole r) noexcept;

// What kind of location a requirement's `target` names.
//
// The Strategy Engine is the SINGLE authority on drivability (see resolve_lvalue). `None` means
// the requirement cannot be driven. No downstream module may form its own opinion: a second,
// independent drivability judgement in the M10 builder is precisely what used to collapse every
// requirement for a function into one "nominal" test.
enum class TargetKind : std::uint8_t { None, Parameter, Global };

struct ParameterPlan {
    std::string  name;
    std::string  type_text;
    ParamRole    role = ParamRole::Unknown;
    std::vector<std::string> interesting_values;   // e.g. {"0","NULL","valid ptr"} / enumerators
};

// One (target, value) pair of a COMBINATION requirement: several inputs that a SINGLE test must set
// TOGETHER. A boundary that lives on a compound expression - `st->accumulator + arg` overflowing -
// is unreachable by any one-input test (MAX + 0 is still in range); only driving BOTH operands at
// once crosses it. Each assignment carries its own type because a member path has no name a later
// module could look up.
struct ComboAssignment {
    std::string  target;
    std::string  target_type_text;
    std::string  value;
    TargetKind   target_kind = TargetKind::None;
};

// One concrete test requirement (still abstract - no C yet).
struct TestRequirement {
    TestCategory category = TestCategory::Branch;
    std::string  description;   // what it covers
    std::string  rationale;     // WHY it exists
    std::string  inputs;        // inputs the test must set up (human-readable)
    std::string  stubs;         // stub configuration required
    std::string  assertion;     // what to assert, or "user assertion required"

    // A COMBINATION requirement: when non-empty, ONE test sets all of these together (and `target`/
    // `values` below are unused). This is how a boundary on a multi-input expression is driven.
    std::vector<ComboAssignment> combo;

    // Machine-usable drivers for M9 test generation. `target` is the location the requirement
    // concerns (empty if none) - a parameter name, a global name, or a member path such as
    // "sccm_context.state"; `values` are the concrete values to try (as C token strings, e.g.
    // "99", "RED", "0", "NULL").
    std::string              target;
    std::vector<std::string> values;

    // Set together with `target` by resolve_lvalue(). `target_kind == None` is the engine's only
    // "not drivable" verdict. `target_type_text` is the C type of `target`; it must be carried
    // here because a member path has no name a later module could look up, and guessing one
    // would drive the wrong memory.
    TargetKind               target_kind = TargetKind::None;
    std::string              target_type_text;
};

struct TestPlan {
    const Symbol*                 cut = nullptr;
    std::string                   function;
    std::vector<ParameterPlan>    parameters;
    std::vector<std::string>      global_inputs;    // globals read
    std::vector<std::string>      global_outputs;   // globals written
    std::vector<std::string>      external_deps;    // functions to stub
    // ANALYSED branches - an AST heuristic, and NOT a coverage denominator.
    //
    // A coverage percentage must divide by what the instrumentation actually places (M13,
    // `cdi_plan_info.coverage_*`). These two numbers legitimately differ: this one answers "how much
    // decision logic did the strategy find to test", the other answers "how many probes exist".
    //
    // They shared the word "branches" across the whole stack, which is how "does a loop condition
    // count as a branch?" came to look like a coverage question when it was only ever a heuristic
    // one. The name stays for compatibility; the meaning is documented here and at the ABI.
    std::size_t                   branches = 0;
    // WI-36. Branches whose taken side HALTS - an `if` guarding an infinite loop with no exit.
    // `configASSERT(x)` expands to exactly that, so on FreeRTOS timers.c 17 of 48 branches (35%)
    // and 17 of 21 loops (81%) are defensive scaffolding the author never wrote.
    //
    // They are counted, never hidden: a coverage figure whose denominator mixes authored logic with
    // assert expansions is arithmetically correct and practically meaningless, and the two cannot be
    // told apart from a single total. Recognition is STRUCTURAL (a halting branch), not a hardcoded
    // macro name, so it holds for any project's assert.
    std::size_t                   defensive_branches = 0;
    std::size_t                   loops = 0;
    std::size_t                   defensive_loops = 0;   // the non-terminating loop inside a guard
    std::size_t                   switches = 0;
    std::size_t                   boolean_exprs = 0;
    std::size_t                   error_paths = 0;
    bool                          has_return = false;
    OracleClass                   oracle = OracleClass::Unknown;
    std::string                   oracle_reason;
    std::vector<TestRequirement>  requirements;
    std::vector<std::string>      unsupported;      // constructs the strategy could not analyse

    [[nodiscard]] std::size_t boundary_opportunities() const {
        std::size_t n = 0;
        for (const auto& r : requirements) if (r.category == TestCategory::Boundary) ++n;
        return n;
    }
};

struct StrategyStats {
    std::size_t functions_analyzed = 0;
    std::size_t plans_generated = 0;
    std::size_t requirements = 0;
    std::size_t branches = 0;
    std::size_t boundary_opportunities = 0;
    std::size_t switches = 0, loops = 0, enum_cases = 0, null_checks = 0;
    std::size_t oracle_auto = 0, oracle_stub = 0, oracle_user = 0, oracle_unknown = 0;
    std::size_t unsupported = 0;
};

}  // namespace cdi::strategy
