// engine/engine_facade.h - the M18A facade (business logic behind the ABI boundary).
//
// engine_abi.cpp must stay a THIN boundary (catch exceptions, validate, marshal POD). The actual
// "what profiles/backends does this engine have; make/open a project" logic lives here, using the
// real Profile + Execution + TestModel modules. This keeps the ABI file free of business logic.

#pragma once

#include "coverage/coverage_model.h"
#include "testmodel/test_case.h"

#include <string>
#include <vector>

namespace cdi::engine {

struct ProfileEntry { std::string id; std::string name; };
struct BackendEntry { std::string id; std::string name; std::string version; bool available = false; unsigned capabilities = 0; };

// M18B: a function discovered by Import+Analyze (parse + semantic + program analysis).
struct FunctionParam { std::string name; std::string type; bool is_pointer = false; };
struct AnalyzedFunction {
    std::string name;
    std::string return_type;
    std::string file;
    unsigned    line = 0;
    unsigned    column = 0;
    bool        is_static = false;
    std::vector<FunctionParam> params;
    unsigned    reads_globals = 0;
    unsigned    writes_globals = 0;
    unsigned    calls = 0;
    std::vector<std::string> callees;   // direct callee names (for the call graph)
};

// A global variable.
struct GlobalVar { std::string name; std::string type; bool defined = false; unsigned readers = 0; unsigned writers = 0; };

// A type definition. kind: 0 struct, 1 union, 2 enum, 3 typedef.
struct TypeInfo { std::string name; unsigned kind = 0; unsigned members = 0; };

// One per engine instance. Enumerates real compiler profiles and execution backends. Backend
// discovery (which probes toolchains) runs ONCE, lazily, and is cached - so repeatedly querying
// the engine is cheap and creating an engine stays free.
class Facade {
public:
    const std::vector<ProfileEntry>& profiles();
    const std::vector<BackendEntry>& backends();
    [[nodiscard]] const char* engine_version() const noexcept;
    [[nodiscard]] const char* build_config() const noexcept;

private:
    std::vector<ProfileEntry> profiles_;
    std::vector<BackendEntry> backends_;
    bool profiles_built_ = false;
    bool backends_built_ = false;
};

// Project entry points (M18A: create/open ONLY - no parsing, generation, execution).
bool project_create(const std::string& name, const std::string& source_unit,
                    testmodel::TestProject& out);
bool project_open(const std::string& path, testmodel::TestProject& out, std::string& error);

// Aggregate analysis metrics across the analyzed sources.
struct AnalysisSummary {
    // Analysis summary tiles.
    unsigned translation_units = 0;   // source files parsed as TUs
    unsigned functions = 0;           // distinct defined functions
    unsigned globals = 0;             // distinct global variables
    unsigned structs = 0;             // struct + union definitions
    unsigned enums = 0;
    unsigned typedefs = 0;
    // Dependency summary.
    unsigned project_functions = 0;   // function declarations seen (declared across TUs)
    unsigned external_functions = 0;  // distinct external functions referenced
    unsigned external_globals = 0;    // distinct external variables referenced
    // Call graph summary.
    unsigned call_nodes = 0;          // defined functions + external callees
    unsigned direct_calls = 0;
    unsigned indirect_calls = 0;
    unsigned unresolved_calls = 0;   // plain-name calls not resolved; see CallSite::unresolved
    unsigned reachable_functions = 0;
    unsigned recursive_functions = 0;
    unsigned dependencies = 0;        // = external_functions (kept for older callers)

    // Diagnostics raised while analysing, by severity. The engine has always PRODUCED these
    // (preprocessor, parser and semantic analyzer all write into a DiagnosticSink); until now the
    // sink was per-file and discarded, so a caller could not tell a clean parse from a failed one.
    unsigned diag_hint = 0;
    unsigned diag_info = 0;
    unsigned diag_warning = 0;
    unsigned diag_error = 0;
    unsigned diag_fatal = 0;
    unsigned diag_truncated = 0;      // 1 when the sink hit its storage cap
};

// External dependency origin (mirrors External::Origin, plus iLLD detected by name).
enum class DepOrigin : unsigned { Unknown = 0, StdLib = 1, Toolchain = 2, Project = 3, iLLD = 4 };
// An external symbol: referenced here, defined elsewhere. Every external FUNCTION is something
// the harness must stub, so this carries the full signature the Stub view needs (return type,
// parameters, declaring header) - not just the name.
struct DependencyRef {
    std::string name;
    unsigned    ref_count = 0;
    DepOrigin   origin = DepOrigin::Unknown;
    bool        is_function = true;
    std::string return_type;                // "" when the declaration was never seen
    std::string file;                        // declaring header (base name), "" if unknown
    bool        signature_known = false;     // a prototype was seen -> a stub can be generated
    std::vector<FunctionParam> params;
    std::vector<std::string>   callers;      // project functions that reference it
};

// A function ranked by complexity (fan-out + cyclomatic).
struct ComplexFunction { std::string name; unsigned fan_out = 0; unsigned cyclomatic = 0; };

// M18D: everything produced for one function-under-test, up to (but NOT including) execution.
// The TestProject is the canonical model; `harness` is a RENDERING of it, never the reverse.
struct GeneratedTests {
    testmodel::TestProject project;      // canonical TestCases (inputs/stubs/oracle)
    std::string            harness;      // compilable multi-test harness rendered from `project`
    unsigned               requirements = 0;   // test requirements the plan extracted
    unsigned               unsupported  = 0;   // requirements the generator could not realise

    // Externals the harness calls but could not stub (unknown signature). NON-EMPTY MEANS THE
    // HARNESS MAY NOT LINK - see TestProject::unstubbable_externals. Reported rather than left to
    // surface as an opaque build failure.

    // The two headers the harness was rendered against. RETAINED (not recomputed) because
    // execution must re-render the model with the SAME headers it was generated with, and
    // rebuilding them would mean re-parsing the translation unit purely to obtain text the
    // generator already produced.
    std::string compat_header;
    std::string runtime_header;

    // COVERAGE (M13), populated only when generation was asked to instrument.
    //
    // The PLAN is retained because it is the denominator: summarising which probes fired is
    // meaningless without knowing which probes exist, and the plan cannot be recovered from the
    // instrumented text afterwards.
    cdi::coverage::CoveragePlan coverage_plan;
    bool coverage_instrumented = false;

    // The project's include search path, retained for EXECUTION. A harness embeds the CUT's
    // source, and real code keeps its #include directives - so compiling the harness needs the
    // same include dirs the analysis used. Without them list.c cannot find FreeRTOS.h.
    std::vector<std::string> unstubbable_externals;

    std::vector<std::string> include_dirs;

    // TOOLCHAIN CONFIGURATION retained for EXECUTION (P2), captured at generation time from the
    // project the same way include_dirs are. The harness must be built with the compiler the user
    // DECLARED and the defines/flags that go with it - not a guessed default - or the run is not
    // reproducible and its provenance is a lie. Empty backend_id = let the engine pick (pre-config
    // behaviour); empty compiler_path = discover on PATH.
    std::string              backend_id;
    std::string              compiler_path;
    std::vector<std::string> defines;
    std::vector<std::string> compiler_flags;
};

// M18E: the Test Plan for one function - HOW to test it, before any test exists. This is what
// an engineer needs in front of them: the arguments, the values worth trying and WHY, the stubs
// that stand in for its dependencies, and the function's own source.
struct PlannedParam {
    std::string name;
    std::string type_text;
    std::string role;                        // Scalar / Pointer / Enum / Boolean / Struct / FunctionPtr
    std::vector<std::string> values;         // RECOMMENDED values (boundaries, NULL/valid, enumerators)
};
struct PlannedRequirement {
    std::string category;      // boundary / null-handling / switch / ...
    std::string description;   // what it covers
    std::string rationale;     // WHY it exists
    std::string inputs;        // inputs the test must set up
    std::string stubs;         // stub configuration required
    std::string assertion;     // what to assert, or "user assertion required"
    std::string target;        // the parameter it concerns
    std::vector<std::string> values;
};
struct FunctionPlan {
    std::string function;
    std::string signature;
    std::string source;        // the function's own text, sliced from its declaration span
    std::string file;          // the unit it is defined in
    // The REAL first line of `source` in `file`. The viewer must number from here: this text is
    // a slice, so numbering it from 1 would misreport every line a failure or an uncovered
    // branch points at.
    unsigned    start_line = 0;
    std::vector<PlannedParam>       params;
    std::vector<std::string>        global_inputs, global_outputs, external_deps;
    std::vector<PlannedRequirement> requirements;
    std::vector<std::string>        unsupported;
    unsigned branches = 0, loops = 0, switches = 0, boolean_exprs = 0, error_paths = 0;
    // WI-36: assert scaffolding, kept out of the counts above so a coverage denominator
    // reflects authored logic. See TestPlan::defensive_branches.
    unsigned defensive_branches = 0, defensive_loops = 0;
    // INSTRUMENTATION-derived coverage denominators (M13), as distinct from the AST counts above.
    //
    // `branches` is a strategy heuristic over the AST; these come from the probes that will actually
    // be placed in the code. A coverage percentage must be computed over THESE. Conflating the two -
    // they shared the word "branches" - is what made "is a loop condition a branch?" look like a
    // coverage question when it was only ever a heuristic question.
    unsigned cov_statements = 0, cov_decisions = 0, cov_branches = 0, cov_conditions = 0;
    bool     cov_available = false;   // false when the CUT body could not be instrumented
    bool     has_return = false;
    std::string oracle_class;
    std::string oracle_reason;
};

// Plan ONE function: re-parses its translation unit and runs the Strategy Engine. Produces no
// test code - this is the "what should I test, and why" view that precedes generation.
bool plan_function(const std::string& unit_path,
                   const std::vector<std::string>& include_dirs,
                   const std::string& cut_name,
                   FunctionPlan& out,
                   std::string& error);

// Generate test cases for ONE function-under-test. Re-parses the function's translation unit
// (a fraction of a second) so the semantic model + program analysis it needs are available,
// then runs the frozen pipeline: StrategyEngine -> TestPlan -> TestProjectBuilder -> TestProject,
// and renders the harness. Generates NOTHING for a function it cannot find.
bool generate_tests(const std::string& unit_path,
                    const std::vector<std::string>& include_dirs,
                    const std::string& cut_name,
                    GeneratedTests& out,
                    std::string& error,
                    bool want_coverage = false);

// The outcome of running one function's generated tests. Counts only - the per-test verdicts are
// written back into the TestCases themselves (history + last_result), which is where every other
// consumer already reads them from.
struct RunSummary {
    bool        ran = false;         // the harness compiled AND executed
    unsigned    total = 0;
    unsigned    passed = 0;
    unsigned    failed = 0;
    unsigned    regressions = 0;     // failures that HAD a golden/user baseline
    std::string backend_id;          // which backend actually ran it
    std::string run_id;              // the verification run label
    std::string detail;              // why it could not run, when ran == false

    // MEASURED coverage for this run - hits over the instrumentation denominators.
    //
    // Distinct from cdi_plan_info.coverage_* which reports the denominators alone ("this function
    // has 24 branches"). This answers the question a user actually asks: "how many did my tests
    // cover". Zero and `coverage_available == false` are different answers and must stay so.
    bool     coverage_available = false;
    unsigned cov_statements = 0, cov_statements_hit = 0;
    unsigned cov_decisions  = 0, cov_decisions_hit  = 0;
    unsigned cov_branches   = 0, cov_branches_hit   = 0;
    unsigned cov_conditions = 0, cov_conditions_hit = 0;
};

// EXECUTE the tests already generated for one function. Compiles the retained harness through an
// execution backend and records the result of every test back into `tests.project`.
//
// This is a SEAM, not a stage: it adds no analysis, no generation and no test logic. The work is
// done by machinery that already exists - BackendManager selects the backend, OracleEngine runs
// the project, compares against whatever oracle each case carries, appends an ExecutionRecord and
// sets last_result. Before this function existed the engine could generate tests but never run
// them, so `last_result` could only ever read "not run".
//
// `backend_id` empty selects any AVAILABLE backend that can execute; naming one forces it (and
// fails if it is absent, rather than silently running somewhere else).
// WI-03: set a USER expected return on one generated test, by test name.
//
// This makes the test a CORRECTNESS oracle rather than a recorded baseline - the distinction the
// whole oracle model exists to preserve. It also marks the case user-owned (Origin::Edited) and
// mints its uid, so a later regeneration must not discard the assertion.
[[nodiscard]] bool set_expected_return(GeneratedTests& tests, const std::string& test_name,
                                       long long expected, std::string& error);

bool run_tests(GeneratedTests& tests, const std::string& backend_id,
               RunSummary& out, std::string& error);

// RECORD a golden baseline for the tests already generated for one function: run them once with
// no expectations asserted, capture each case's actual return value, stub call counts and written
// globals, and store them as that case's expected values (OracleSpec::Kind::Golden).
//
// DELIBERATELY SEPARATE from run_tests, and never automatic. Recording a baseline declares "what
// this code does now is what it SHOULD do" - an engineering judgement about code believed to be
// correct. Doing it implicitly on a first run would silently bless a defect as the reference and
// then report green forever.
//
// A golden baseline detects CHANGE, not incorrectness. A test that passes against it proves the
// behaviour still matches what was recorded, not that the behaviour is right.
bool record_golden(GeneratedTests& tests, const std::string& backend_id,
                   RunSummary& out, std::string& error);

// IMPORT a previously recorded baseline onto the CURRENT generated tests, so a regenerated test
// set can be verified against expectations captured before the source changed.
//
// Copies ONLY oracle data (expected return, expected globals, oracle kind, and each stub's
// expected call count). The regenerated source, inputs, names and history are left untouched -
// that is what makes this a regression check: NEW code measured against OLD expectations.
//
// Cases are matched by their INPUTS, not by name or id. Both of those are positional
// (`c.id = cases.size() + 1`, with the ordinal embedded in the name), so adding, removing or
// reordering a single test would shift them and silently attach a baseline to the wrong case. The
// inputs ARE the identity of an oracle: "for these inputs, expect this output". Unmatched cases
// on either side are simply left without a baseline rather than guessed at.
//
// `out.total` = cases in the current set, `out.passed` = how many received a baseline.
bool import_golden(GeneratedTests& tests, const std::string& baseline_path,
                   RunSummary& out, std::string& error);

// M18B Import + Analyze: parse the given source files (frontend + semantic + program analysis) and
// collect the defined functions with their signatures, plus aggregate metrics, the external
// dependency list, and the most complex functions. TASKING profile; no generation/execution.
bool project_analyze(const std::vector<std::string>& sources,
                     const std::vector<std::string>& include_dirs,
                     std::vector<AnalyzedFunction>& out_functions,
                     AnalysisSummary& out_summary,
                     std::vector<DependencyRef>& out_deps,
                     std::vector<ComplexFunction>& out_complex,
                     std::vector<GlobalVar>& out_globals,
                     std::vector<TypeInfo>& out_types,
                     std::string& error);

}  // namespace cdi::engine
