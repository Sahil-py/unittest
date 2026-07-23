//==============================================================================
// P3 Stage 2 - FOUNDATION WAVE (S2.1 Association & RenderRequest Assembly + S2.2 Two-axis Signature).
// Deterministic object construction + hashing ONLY: no rendering, no compiler, no filesystem, no cache.
// The mandatory two-axis wall (code vs test-data) is verified across ALL FOUR combinations.
//==============================================================================

#include "buildorchestrator/association.h"
#include "buildorchestrator/render_assembly.h"
#include "buildorchestrator/signature_builder.h"

#include "product/test_environment.h"
#include "testmodel/test_case.h"

#include "test_harness.h"

#include <span>
#include <string>
#include <vector>

namespace {

using namespace cdi::build;
using cdi::product::TestEnvironment;
using cdi::product::Unit;
using cdi::testmodel::TestProject;
using cdi::testmodel::TestCase;
using cdi::testmodel::InputValue;
using cdi::testmodel::CutInfo;
using cdi::testmodel::StubSig;

// ---- fixtures ---------------------------------------------------------------

TestEnvironment make_env() {
    TestEnvironment env;
    env.name = "env";
    env.units.push_back(Unit{"unit.c", "UUT"});
    env.compiler.profile = "host-msvc";
    env.compiler.flags = {"-O0"};
    env.coverage.kind = "None";
    return env;
}

TestProject make_project(const std::string& src = "unit.c", const std::string& input_value = "5") {
    TestProject p;
    p.source_unit = src;
    p.coverage_enabled = false;
    CutInfo cut; cut.name = "f"; p.cuts.push_back(cut);
    StubSig s; s.name = "dep"; p.stub_sigs.push_back(s);   // "dep" is auto-stubbed by default
    TestCase tc; tc.name = "t1"; tc.cut = "f";
    InputValue iv; iv.kind = InputValue::Kind::Parameter; iv.target = "x"; iv.type_text = "int"; iv.value = input_value;
    tc.inputs.push_back(iv);
    p.cases.push_back(tc);
    return p;
}

ResolvedToolchain make_rt() {
    ResolvedToolchain rt;
    rt.profile = "host-msvc";
    rt.compiler_path = "cl.exe";
    rt.vcvars_path = "";
    rt.host_executes = true;
    return rt;
}

// ============================ S2.1 Association ===============================

void test_assoc_basic_match() {
    TEST("S2.1: association joins Unit.path <-> TestProject.source_unit by identity");
    TestEnvironment env = make_env();
    std::vector<TestProject> projs = {make_project()};
    auto r = associate(env, projs);
    REQUIRE(r.has_value());
    REQUIRE(r.value().associated.size() == 1u);
    CHECK(r.value().associated[0].unit == &env.units[0]);
    CHECK(r.value().associated[0].project == &projs[0]);
    CHECK(r.value().diagnostics.empty());
}

void test_assoc_unmatched_unit() {
    TEST("S2.1: a unit with no test project is a diagnostic, not an error");
    TestEnvironment env = make_env();
    std::vector<TestProject> projs;   // none
    auto r = associate(env, projs);
    REQUIRE(r.has_value());
    CHECK(r.value().associated.empty());
    REQUIRE(r.value().diagnostics.size() == 1u);
    CHECK(r.value().diagnostics[0].find("no test project") != std::string::npos);
}

void test_assoc_orphan_project() {
    TEST("S2.1: a project whose source_unit is not in the environment is a diagnostic (invalid identity)");
    TestEnvironment env = make_env();
    std::vector<TestProject> projs = {make_project("ghost.c")};
    auto r = associate(env, projs);
    REQUIRE(r.has_value());
    CHECK(r.value().associated.empty());
    bool orphan = false;
    for (const auto& d : r.value().diagnostics) if (d.find("orphan") != std::string::npos) orphan = true;
    CHECK(orphan);
}

void test_assoc_duplicate_unit_is_error() {
    TEST("S2.1: a duplicated unit path makes the association ambiguous -> build error");
    TestEnvironment env = make_env();
    env.units.push_back(Unit{"unit.c", "UUT"});   // duplicate path
    std::vector<TestProject> projs = {make_project()};
    auto r = associate(env, projs);
    CHECK(!r.has_value());
    CHECK(r.error() == cdi::core::Status::InvalidState);
}

void test_assoc_duplicate_project_is_error() {
    TEST("S2.1: a duplicated project source_unit makes the association ambiguous -> build error");
    TestEnvironment env = make_env();
    std::vector<TestProject> projs = {make_project(), make_project()};   // both source_unit "unit.c"
    auto r = associate(env, projs);
    CHECK(!r.has_value());
    CHECK(r.error() == cdi::core::Status::InvalidState);
}

void test_assoc_slash_normalized() {
    TEST("S2.1: identity is slash-normalised (backslash vs forward slash match)");
    TestEnvironment env = make_env();
    env.units[0].path = "src\\unit.c";
    std::vector<TestProject> projs = {make_project("src/unit.c")};
    auto r = associate(env, projs);
    REQUIRE(r.has_value());
    CHECK(r.value().associated.size() == 1u);
}

// ============================ S2.1 RenderRequest =============================

void test_render_valid_construction() {
    TEST("S2.1: assemble produces one RenderRequest per UUT unit, viewing its project");
    TestEnvironment env = make_env();
    std::vector<TestProject> projs = {make_project()};
    auto r = assemble_render_requests(env, projs);
    REQUIRE(r.has_value());
    REQUIRE(r.value().size() == 1u);
    CHECK(r.value()[0].project == &projs[0]);
    CHECK(r.value()[0].source_unit() == "unit.c");
    CHECK(r.value()[0].unsupported.empty());
}

void test_render_non_uut_excluded() {
    TEST("S2.1: a non-UUT unit produces no RenderRequest (role->CUT selection)");
    TestEnvironment env = make_env();
    env.units[0].role = "StubbedDependent";
    std::vector<TestProject> projs = {make_project()};
    auto r = assemble_render_requests(env, projs);
    REQUIRE(r.has_value());
    CHECK(r.value().empty());
}

void test_render_coverage_propagation() {
    TEST("S2.1: RenderRequest.coverage_enabled equals project->coverage_enabled (invariant)");
    TestEnvironment env = make_env();
    std::vector<TestProject> projs = {make_project()};
    projs[0].coverage_enabled = true;
    auto r = assemble_render_requests(env, projs);
    REQUIRE(r.has_value());
    REQUIRE(r.value().size() == 1u);
    CHECK(r.value()[0].coverage_enabled == projs[0].coverage_enabled);
    CHECK(r.value()[0].coverage_enabled);
}

void test_render_stub_notice_force_real() {
    TEST("S2.1: force-real of an auto-stubbed external is SURFACED as an unsupported override");
    TestEnvironment env = make_env();
    env.stub_decisions.push_back({"unit.c", "dep", "real"});   // dep IS auto-stubbed -> unsupported
    std::vector<TestProject> projs = {make_project()};
    auto r = assemble_render_requests(env, projs);
    REQUIRE(r.has_value());
    REQUIRE(r.value().size() == 1u);
    REQUIRE(r.value()[0].unsupported.size() == 1u);
    CHECK(r.value()[0].unsupported[0].function == "dep");
    CHECK(r.value()[0].unsupported[0].requested == "real");
}

void test_render_stub_notice_force_stub() {
    TEST("S2.1: force-stub of a non-external function is SURFACED as an unsupported override");
    TestEnvironment env = make_env();
    env.stub_decisions.push_back({"unit.c", "helper", "stubbed"});   // "helper" is not auto-stubbed
    std::vector<TestProject> projs = {make_project()};
    auto r = assemble_render_requests(env, projs);
    REQUIRE(r.has_value());
    REQUIRE(r.value()[0].unsupported.size() == 1u);
    CHECK(r.value()[0].unsupported[0].requested == "stubbed");
}

void test_render_stub_no_notice_when_default() {
    TEST("S2.1: stub_decisions matching the analysis default produce NO notice");
    TestEnvironment env = make_env();
    env.stub_decisions.push_back({"unit.c", "dep", "stubbed"});   // dep IS auto-stubbed -> satisfied
    env.stub_decisions.push_back({"unit.c", "f",   "real"});      // f is a CUT (not stubbed) -> satisfied
    std::vector<TestProject> projs = {make_project()};
    auto r = assemble_render_requests(env, projs);
    REQUIRE(r.has_value());
    REQUIRE(r.value().size() == 1u);
    CHECK(r.value()[0].unsupported.empty());
}

void test_render_equality_and_immutability() {
    TEST("S2.1: RenderRequest equality (value fields); an override difference breaks equality");
    TestEnvironment env = make_env();
    std::vector<TestProject> projs = {make_project()};
    auto a = assemble_render_requests(env, projs);
    auto b = assemble_render_requests(env, projs);   // same inputs -> equal requests (deterministic)
    REQUIRE(a.has_value() && b.has_value());
    CHECK(a.value() == b.value());

    RenderRequest copy = a.value()[0];
    CHECK(copy == a.value()[0]);
    copy.unsupported.push_back(StubOverrideNotice{"unit.c", "z", "real", "x"});
    CHECK(!(copy == a.value()[0]));
}

void test_render_duplicate_project_error_propagates() {
    TEST("S2.1: assemble propagates the ambiguous-association build error");
    TestEnvironment env = make_env();
    std::vector<TestProject> projs = {make_project(), make_project()};
    auto r = assemble_render_requests(env, projs);
    CHECK(!r.has_value());
    CHECK(r.error() == cdi::core::Status::InvalidState);
}

// ============================ S2.2 BuildSignature ============================

void test_sig_deterministic_and_versioned() {
    TEST("S2.2: BuildSignature is deterministic, carries toolchain id + a stable generator version");
    TestEnvironment env = make_env();
    ResolvedToolchain rt = make_rt();
    BuildSignature a = compute_build_signature(env, rt);
    BuildSignature b = compute_build_signature(env, rt);
    CHECK(a == b);
    BuildSignature::Hash h;
    CHECK(h(a) == h(b));
    CHECK(a.toolchain_id == "host-msvc");
    CHECK(!a.generator_version.empty());
    CHECK(a.generator_version == b.generator_version);   // version preserved/stable
}

void test_sig_inequality_on_code_change() {
    TEST("S2.2: any code-axis change flips the signature and its hash");
    ResolvedToolchain rt = make_rt();
    BuildSignature base = compute_build_signature(make_env(), rt);

    TestEnvironment flag = make_env(); flag.compiler.flags.push_back("-DX");
    TestEnvironment role = make_env(); role.units[0].role = "DontStub";
    TestEnvironment stub = make_env(); stub.stub_decisions.push_back({"unit.c", "dep", "real"});
    TestEnvironment cov  = make_env(); cov.coverage.kind = "Statement";

    BuildSignature::Hash h;
    CHECK(!(compute_build_signature(flag, rt) == base));
    CHECK(!(compute_build_signature(role, rt) == base));
    CHECK(!(compute_build_signature(stub, rt) == base));
    CHECK(!(compute_build_signature(cov,  rt) == base));
    CHECK(h(compute_build_signature(flag, rt)) != h(base));
}

void test_sig_toolchain_sensitivity() {
    TEST("S2.2: a different resolved toolchain flips the signature (machine axis)");
    TestEnvironment env = make_env();
    ResolvedToolchain a = make_rt();
    ResolvedToolchain b = make_rt(); b.compiler_path = "other-cl.exe";
    CHECK(!(compute_build_signature(env, a) == compute_build_signature(env, b)));
}

// ============================ S2.2 DataFingerprint ===========================

void test_data_deterministic_and_equality() {
    TEST("S2.2: DataFingerprint is deterministic and value-equal for identical projects");
    std::vector<TestProject> a = {make_project()};
    std::vector<TestProject> b = {make_project()};
    CHECK(compute_data_fingerprint(a) == compute_data_fingerprint(b));
}

void test_data_inequality_on_input_change() {
    TEST("S2.2: changing a test input flips the DataFingerprint");
    std::vector<TestProject> a = {make_project("unit.c", "5")};
    std::vector<TestProject> b = {make_project("unit.c", "999")};
    CHECK(!(compute_data_fingerprint(a) == compute_data_fingerprint(b)));
}

// ============================ Two-axis wall (MANDATORY) ======================

void test_two_axis_wall_all_combinations() {
    TEST("S2.2: TWO-AXIS WALL - code vs test-data are independent across ALL FOUR combinations");
    TestEnvironment env = make_env();
    ResolvedToolchain rt = make_rt();
    std::vector<TestProject> projs = {make_project("unit.c", "5")};

    const BuildSignature  sig0 = compute_build_signature(env, rt);
    const DataFingerprint fp0  = compute_data_fingerprint(projs);

    // (1) CODE change only  -> signature changes, fingerprint unchanged.
    TestEnvironment env_code = env; env_code.compiler.flags.push_back("-DNEW");
    CHECK(!(compute_build_signature(env_code, rt) == sig0));
    CHECK(compute_data_fingerprint(projs) == fp0);

    // (2) TEST-DATA change only -> fingerprint changes, signature UNCHANGED (the primary guarantee).
    std::vector<TestProject> projs_data = {make_project("unit.c", "999")};
    CHECK(compute_build_signature(env, rt) == sig0);              // <-- code axis untouched by data
    CHECK(!(compute_data_fingerprint(projs_data) == fp0));

    // (3) BOTH change -> both change.
    CHECK(!(compute_build_signature(env_code, rt) == sig0));
    CHECK(!(compute_data_fingerprint(projs_data) == fp0));

    // (4) NEITHER changes -> neither changes.
    CHECK(compute_build_signature(env, rt) == sig0);
    CHECK(compute_data_fingerprint(projs) == fp0);
}

}  // namespace

void run_p3_s2_foundation_tests() {
    // S2.1 Association
    test_assoc_basic_match();
    test_assoc_unmatched_unit();
    test_assoc_orphan_project();
    test_assoc_duplicate_unit_is_error();
    test_assoc_duplicate_project_is_error();
    test_assoc_slash_normalized();
    // S2.1 RenderRequest
    test_render_valid_construction();
    test_render_non_uut_excluded();
    test_render_coverage_propagation();
    test_render_stub_notice_force_real();
    test_render_stub_notice_force_stub();
    test_render_stub_no_notice_when_default();
    test_render_equality_and_immutability();
    test_render_duplicate_project_error_propagates();
    // S2.2 BuildSignature
    test_sig_deterministic_and_versioned();
    test_sig_inequality_on_code_change();
    test_sig_toolchain_sensitivity();
    // S2.2 DataFingerprint
    test_data_deterministic_and_equality();
    test_data_inequality_on_input_change();
    // Two-axis wall (mandatory)
    test_two_axis_wall_all_combinations();
}
