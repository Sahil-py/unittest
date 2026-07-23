// testmodel/test_case.h - THE canonical test-case model (M10).
//
// PURPOSE
//   The single source of truth for a test. Generated C, reports, execution metadata, UI state,
//   and future exports are all RENDERINGS of a TestCase - never independent representations.
//   Everything downstream (M11 oracle/verification, M13 coverage, M16 certification) EXTENDS
//   this model rather than inventing its own.
//
// SCHEMA VERSIONING
//   The project carries an explicit schema version from day one (kCurrentSchemaVersion). New
//   fields are added with defaults so a persisted project from an earlier version deserialises
//   and MIGRATES forward (see serialization.h). Fields for capabilities not yet built
//   (coverage, oracle expected-values, execution history) are DEFINED now and populated later.
//
// DEPENDENCIES  Standard library only. This model is deliberately free of AST/semantic types so
//   it can be persisted, diffed, and rendered without the whole engine in scope.

#pragma once

#include "environment/environment_model.h"
#include "environment/fixture_builder.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cdi::testmodel {

// Bumped whenever the persisted shape changes. Migration bridges older documents.
//   v1: M10 baseline (cases, cuts, stub_sigs, extern_globals, coverage_enabled).
//   v2: M16 additive — requirements registry + requirement_ids, persisted coverage plan,
//       execution run_id / is_regression / metadata. All new fields default, so a v1 document
//       deserialises unchanged (see serialization.cpp migrate()).
// v3 (WI-01): TestCase gains `stable_key` and `uid`. Additive - a v2 document loads with both
// empty and gains a key on the next generation, so nothing has to be migrated eagerly.
inline constexpr int kCurrentSchemaVersion = 3;

// One input assignment: a parameter or a global set to a concrete C value expression.
struct InputValue {
    enum class Kind : std::uint8_t { Parameter, Global };
    Kind        kind = Kind::Parameter;
    std::string target;      // parameter/global name
    std::string type_text;   // C type of the target (for rendering the local/cast)
    std::string value;       // C value token, e.g. "99", "RED", "NULL", "valid"
};

// Stub configuration for one external dependency.
struct StubConfig {
    std::string name;
    bool        configure_return = false;
    long long   return_value = 0;
    // Expectations (populated by M11 oracle/verification; defined now).
    bool        expect_called = false;
    long long   expected_call_count = 0;   // used when expect_called

    // --- M5 Rich SmartStubs (ADR-030). All fields DEFAULT so a config with none of them renders
    //     byte-identically to pre-M5 (the runtime is only emitted when TestProject.rich_stubs_enabled).
    //     These are DATA (they fold into DataFingerprint), never code - they never touch BuildSignature. ---
    struct ArgRule { int arg_index = 0; long long arg_value = 0; long long return_value = 0; };
    std::vector<long long> return_sequence;   // return-by-call-number: successive calls return seq[0], seq[1], ...
    std::vector<ArgRule>   arg_rules;         // return-by-argument: arg[arg_index] == arg_value => return_value
    bool        has_min_calls = false; long long min_calls = 0;   // minimum expected call count
    bool        has_max_calls = false; long long max_calls = 0;   // maximum expected call count (0 => never called)
};

// The oracle: how the expected result is determined and what it is. Mirrors M8 OracleClass but
// stored as data so it persists. Expected values are filled by M11; the classification exists now.
struct OracleSpec {
    enum class Class : std::uint8_t { Automatic, StubDriven, UserRequired, Unknown };
    enum class Kind  : std::uint8_t { None, Golden, User, Specification };
    Class       classification = Class::Unknown;
    Kind        kind = Kind::None;
    std::string reason;                 // WHY this classification (from M8)
    bool        has_expected_return = false;
    long long   expected_return = 0;    // scalar/pointer expected return (M11)
    std::vector<std::pair<std::string, long long>> expected_globals;  // name -> expected (M11)
    std::string user_expression;        // a user-authored assertion (M11 UserRequired)
};

// Coverage metadata - placeholder shape for M13. Empty until instrumentation exists.
struct CoverageMeta {
    std::vector<std::uint32_t> covered_blocks;   // CFG block ids this test covers (M13)
    std::vector<std::string>   covered_branches; // branch ids (M13)
};

// One execution record - the history of running this test (M11+ populates).
struct ExecutionRecord {
    std::string backend;        // e.g. "host-msvc", "tasking-ctc", "target"
    std::string timestamp;      // deterministic label (not real wall time)
    // Skipped is APPENDED, not inserted: the values are stable, and a disabled test is a fifth
    // outcome rather than a shade of one of the existing four (WI-17).
    enum class Result : std::uint8_t { Unknown, Pass, Fail, Error, Crash, Skipped } result = Result::Unknown;
    bool        has_actual_return = false;
    long long   actual_return = 0;
    std::string detail;
    // M16 additive: a run grouping id (so records across tests join into one verification run),
    // an explicit regression flag (a fail that HAD a golden/user baseline), and a backend-specific
    // metadata bag (M17 target/sim: timing, cycles, memory, toolchain...). All default = empty.
    std::string run_id;
    bool        is_regression = false;
    std::vector<std::pair<std::string, std::string>> metadata;
};

[[nodiscard]] const char* to_string(ExecutionRecord::Result r) noexcept;
[[nodiscard]] const char* to_string(OracleSpec::Class c) noexcept;
[[nodiscard]] const char* to_string(OracleSpec::Kind k) noexcept;

// THE canonical test case.
struct TestCase {
    int          id = 0;
    std::string  name;
    std::string  cut;                     // function-under-test name
    std::string  category;                // strategy category (e.g. "boundary")

    // ---- IDENTITY (WI-01, schema v3) --------------------------------------------------------
    //
    // `id` and `name` are DISPLAY, never identity. `id` is assigned positionally
    // (`cases.size() + 1`) and the name embeds it, so inserting or deleting one test renumbers
    // every later one: edits cannot be reattached after regeneration, history cannot follow a test,
    // and a diff is noise. `import_golden` already worked around this by matching on INPUTS rather
    // than id - that workaround is direct evidence of the defect.
    //
    // `stable_key` is CONTENT-derived (see case_identity), so regenerating unchanged source
    // reproduces the same key, and inserting a test leaves every other key untouched.
    //
    // `uid` is assigned on first manual edit or manual creation. Once present it WINS: an edited
    // test's identity must not be invalidated by the engine later changing its inputs, which is
    // exactly when a content-derived key would move.
    std::string  stable_key;              // content hash; empty on a v2 document until regenerated
    std::string  uid;                     // assigned on first manual edit; authoritative when set

    // ---- OWNERSHIP (WI-02, schema v3) -------------------------------------------------------
    //
    // WHO owns this test decides what regeneration is allowed to do to it. Without it, regeneration
    // can only choose between discarding everything (losing user work) or discarding nothing
    // (never picking up engine improvements) - and it currently has no basis for either.
    //
    //   Generated - the engine owns it entirely; regeneration may replace it freely.
    //   Edited    - generated, then modified by a user; regeneration must not silently discard
    //               the fields they changed.
    //   Manual    - user-authored; the engine never touches it.
    //
    // `Generated` is the default ON PURPOSE: a v2 document has no origin field, and every test in
    // one was engine-generated. Defaulting to Manual would freeze those tests forever; defaulting
    // to Edited would block regeneration from ever improving them.
    //
    // The Generated -> Edited transition happens on an ACCEPTED EDIT and never automatically.
    // Inferring it (say, from a value differing from what the engine would produce) would silently
    // reclassify a test the engine merely improved.
    enum class Origin : std::uint8_t { Generated = 0, Edited = 1, Manual = 2 };
    Origin origin = Origin::Generated;

    /// True when regeneration must preserve user-owned fields rather than overwrite them.
    [[nodiscard]] bool user_owned() const noexcept { return origin != Origin::Generated; }

    // ---- PER-FIELD PROVENANCE (WI-04, schema v3) --------------------------------------------
    //
    // WHICH fields the user changed - dotted paths such as "oracle.expected_return" or
    // "inputs.speed".
    //
    // FIELD-level, deliberately, not whole-record. `origin` alone can only say "a human touched
    // this", which forces regeneration to choose between overwriting their work and freezing the
    // test entirely. Someone who corrected ONE expected value should still receive better inputs
    // from an improved generator - locking the whole case would make every edit a decision to stop
    // benefiting from the engine.
    //
    // Sorted and unique so the persisted form is stable: an unordered set would make documents
    // differ byte-for-byte between runs that are semantically identical, and diffs are how a user
    // reviews what changed.
    std::vector<std::string> edited_fields;

    // ---- ENABLEMENT (WI-17) ------------------------------------------------------------------
    //
    // A disabled test is NOT executed - but it is still COUNTED and REPORTED as skipped, never
    // silently dropped.
    //
    // The distinction is the whole point. If disabling simply removed a test, someone could disable
    // a failing one and the suite would report green over a smaller total, with nothing anywhere
    // saying a check had been switched off. For a certification tool that is the worst possible
    // behaviour: the evidence would be indistinguishable from a suite that genuinely passes.
    bool enabled = true;

    /// Records that `path` was changed by a user. Idempotent; keeps the list sorted and unique.
    void mark_edited(std::string path);

    /// True when the user has changed `path` and regeneration must not overwrite it.
    [[nodiscard]] bool is_edited(std::string_view path) const noexcept;

    /// The identity to match this case by: `uid` when set, otherwise `stable_key`.
    /// Empty means the case predates v3 and has not been regenerated - callers must fall back.
    [[nodiscard]] const std::string& identity() const noexcept {
        return uid.empty() ? stable_key : uid;
    }

    std::vector<InputValue>   inputs;     // parameter + global assignments
    std::vector<StubConfig>   stubs;      // stub configuration
    OracleSpec                oracle;
    std::vector<std::string>  requirement_links;   // traceability to Test Requirements (human labels)
    std::vector<std::string>  requirement_ids;      // M16: stable ids into TestProject.requirements
    std::string               justification;        // M14: why this test exists / gap it closes
                                                     // / why existing tests were insufficient

    CoverageMeta                 coverage;   // M13
    std::vector<ExecutionRecord> history;    // M11+
    ExecutionRecord::Result      last_result = ExecutionRecord::Result::Unknown;

    // M5 Rich SmartStubs: expected CROSS-STUB call order (stub names, in the order they must be called).
    // Empty => no order check (byte-identical rendering). DATA, not code.
    std::vector<std::string>     expected_call_order;
};

// Declared AFTER TestCase: the parameter type is a nested enum, so the struct must be complete.
[[nodiscard]] const char* to_string(TestCase::Origin o) noexcept;

// --- Rendering context (persisted with the project so a loaded project renders standalone) ---
// This is compilation context, not test definition; the test SEMANTICS live in TestCase.
// name       : the parameter's own identifier (for matching test inputs).
// type_text  : the type as an ABSTRACT declarator (format_decl(t, "")), used for casts - correct
//              for function pointers/arrays where format_type is not.
// decl       : the complete local declaration for the renderer (format_decl(t, "cdi_pN")); the
//              name sits inside the type, so function-pointer and array locals are valid C. Empty
//              for ParamSigs that are not CUT parameters (stubs, globals).
// One parameter of the CUT, as the renderer needs it.
//
// WI-08 SPIKE: `pointee_type_text` is set only for a POINTER-TO-STRUCT parameter, and names the
// struct it points at (e.g. "cmd_state" for `cmd_state *st`). It exists so a test can drive a
// MEMBER of that struct: the renderer materialises a real object of this type, assigns the members
// the case names, and points the parameter at it. Empty for every other parameter shape, so
// rendering is unchanged wherever no member is driven.
struct ParamSig {
    std::string name;
    std::string type_text;
    std::string decl;
    std::string pointee_type_text;   // struct type behind a pointer param; empty otherwise
};
struct CutInfo {
    std::string             name;
    std::string             return_type_text;
    bool                    returns_void = false;
    bool                    returns_scalar = true;   // return castable to long long for capture
    std::vector<ParamSig>   params;
    std::vector<ParamSig>   output_globals;          // globals the CUT writes (for oracle capture)
    std::string             source;                  // embedded CUT source (self-contained render)

    // FB1: runtime fixture that constructs this CUT's environment objects before the call and
    // destroys them after. Empty unless fixture generation is enabled (CDI_FIXTURES); transient
    // (recomputed at build time, not serialised), so an empty fixture leaves rendering unchanged.
    environment::GeneratedFixture fixture;
};
struct StubSig {
    std::string             name;
    std::string             return_type_text;
    bool                    returns_void = false;
    bool                    returns_scalar = true;
    std::vector<ParamSig>   params;
};

// --- M16 Requirements registry (first-class, stable-id requirements) ---------------------------
// A requirement the tests trace to. Derived from strategy descriptions or imported from an external
// source (ReqIF/DOORS/CSV). `id` is the stable key TestCase.requirement_ids reference.
struct RequirementSpec {
    std::string id;            // stable key, e.g. "REQ-0001"
    std::string text;          // requirement statement / description
    std::string source;        // "strategy" | "import" | tool name
    std::string importance;    // free label, e.g. "high" | "medium" | "low"
    std::string asil;          // ASIL class if applicable, e.g. "A".."D" | "QM" | ""
    std::string status;        // e.g. "" | "verified" | "failed" | "not-run" (derived at report time)
    std::string external_key;  // originating id in the external tool, if imported
};

// --- M16 Persisted coverage plan (self-describing coverage evidence) ----------------------------
// The MEANING of the fired ids stored per test (TestCase.coverage.covered_blocks). Persisting it
// makes a saved project's coverage evidence reproducible WITHOUT re-instrumenting the source. Plain
// data (no Coverage-module types) so the persistence layer stays engine-free.
struct CoveragePointDef {
    std::uint32_t id = 0;
    std::string   kind;   // "statement" | "decision-true" | "decision-false" |
                          // "condition-true" | "condition-false" | "case"
    std::uint32_t line = 0;
    std::string   text;
};
struct CoverageDecisionDef { std::uint32_t true_id = 0, false_id = 0, line = 0; std::string condition; };
struct CoverageConditionDef { std::uint32_t true_id = 0, false_id = 0, line = 0; };
struct CoveragePlanData {
    std::vector<CoveragePointDef>     points;
    std::vector<CoverageDecisionDef>  decisions;
    std::vector<CoverageConditionDef> conditions;
    [[nodiscard]] bool empty() const noexcept {
        return points.empty() && decisions.empty() && conditions.empty();
    }
};

// A test project = the persisted document: a versioned collection of test cases for a TU.
struct TestProject {
    int                     schema_version = kCurrentSchemaVersion;
    std::string             name;
    std::string             profile_id;         // compiler profile the CUTs belong to
    std::string             source_unit;        // the .c translation unit
    std::vector<TestCase>   cases;
    std::vector<CutInfo>    cuts;               // CUT signatures + source (render context)
    std::vector<StubSig>    stub_sigs;          // external signatures for stub rendering

    // Externals the harness CALLS but cannot stub, because their signature could not be
    // determined. Not persisted - a property of one generation, not of the test cases.
    //
    // Emitting a guessed `int(void)` stub would be worse: for a symbol the translation unit really
    // does define (a compiler intrinsic the frozen parser does not fully model) the wrong prototype
    // conflicts with the real definition. So none is emitted - which is correct when the TU defines
    // the symbol, and produces an unresolved external at LINK when it does not.
    //
    // The engine cannot distinguish those two cases from a missing signature alone. It can, and now
    // does, REPORT them: generation used to claim success and leave the failure to surface later as
    // an opaque compiler error (WI-44, found by VAL-03).
    std::vector<std::string> unstubbable_externals;
    std::vector<ParamSig>   extern_globals;     // external globals needing storage (name+type)
    bool                    coverage_enabled = false;   // CUT source is instrumented; emit
                                                        // per-test cdi_cov_reset/report (M13)
    bool                    data_driven_config = false; // M6: opt-in gate for DATA-DRIVEN stub config. When
                                                        // set, the harness LOADS stub configuration at run
                                                        // time (cdi_config.dat) instead of having it
                                                        // compiled into the driver - so changing config
                                                        // needs no regeneration/recompilation. Code axis.
                                                        // Default false => byte-identical to pre-M6.
    bool                    rich_stubs_enabled = false; // M5 (ADR-030): opt-in gate for the rich stub
                                                        // runtime. Default false => generated harness is
                                                        // BYTE-IDENTICAL to pre-M5. Code axis (a rich
                                                        // harness differs); per-stub config values are DATA.
    std::vector<RequirementSpec> requirements;          // M16: the requirements registry
    CoveragePlanData             coverage_plan;          // M16: meaning of persisted coverage ids

    // EM1: the runtime environment this project's tests execute against. Empty by default and NOT
    // populated automatically - generation does not yet consume it, so an empty environment leaves
    // every generated harness and all execution results byte-for-byte unchanged. This is the single
    // wiring point where the Environment Model enters the pipeline (see Environment module).
    environment::EnvironmentModel environment;

    [[nodiscard]] std::size_t case_count() const noexcept { return cases.size(); }
    [[nodiscard]] const RequirementSpec* find_requirement(std::string_view rid) const {
        for (const auto& r : requirements) if (r.id == rid) return &r;
        return nullptr;
    }
    [[nodiscard]] const CutInfo* find_cut(std::string_view cut_name) const {
        for (const auto& c : cuts) if (c.name == cut_name) return &c;
        return nullptr;
    }
};

}  // namespace cdi::testmodel
