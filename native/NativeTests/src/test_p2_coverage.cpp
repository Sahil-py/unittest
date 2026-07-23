//==============================================================================
// P2 Stage B - CoverageConfiguration (persisted portable measurement intent ONLY).
// Covers: default config, equality, persistence round-trip, deterministic serialization,
// preserve-unknown, dirty tracking, clone/reload, validation, backward compatibility.
// NO instrumentation, NO coverage data/reports, NO engine, NO build orchestration.
//==============================================================================

#include "product/test_environment.h"
#include "product/test_environment_store.h"
#include "product/test_environment_validation.h"
#include "product/environment_session.h"
#include "product/coverage_config.h"

#include "test_harness.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

using namespace cdi::product;
namespace fs = std::filesystem;

namespace {

using cdi::core::Status;
using cdi::core::DiagnosticSink;
using cdi::core::Severity;

std::string temp_path(const char* tag) {
    static int counter = 0;
    fs::path dir = fs::temp_directory_path() / "cdi_p2_coverage";
    std::error_code ec; fs::create_directories(dir, ec);
    return (dir / (std::string(tag) + "_" + std::to_string(counter++) + ".cdienv.json")).string();
}

std::string read_all(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

bool has_code(DiagnosticSink& sink, const char* code) {
    for (const auto& d : sink.sorted())
        if (std::string_view(d.code.value) == code) return true;
    return false;
}

TestEnvironment env_with_coverage() {
    TestEnvironment e;
    e.id = "i"; e.name = "n";
    e.units = { Unit{"a.c"} };
    e.coverage.kind = std::string(kCoverageStatementBranch);
    e.coverage.exclusions = { "generated/*", "third_party/lib.c" };
    return e;
}

void test_p2v_default_is_none() {
    TEST("P2 StageB: a default CoverageConfiguration is 'None' with no exclusions");
    CoverageConfiguration c;
    CHECK(c.kind == kCoverageNone);
    CHECK(c.exclusions.empty());
    CHECK(is_valid_coverage_kind(c.kind));
    TestEnvironment e;
    CHECK(e.coverage.kind == "None");            // the environment defaults to no coverage
}

void test_p2v_equality() {
    TEST("P2 StageB: coverage configuration participates in value equality");
    CoverageConfiguration a; a.kind = std::string(kCoverageBranch); a.exclusions = { "x" };
    CoverageConfiguration b = a;
    CHECK(a == b);
    b.kind = std::string(kCoverageMCDC);         CHECK(!(a == b));
    b = a; b.exclusions.push_back("y");          CHECK(!(a == b));
}

void test_p2v_roundtrip() {
    TEST("P2 StageB: coverage configuration round-trips through serialize/deserialize");
    TestEnvironment e = env_with_coverage();
    auto r = deserialize(serialize(e));
    REQUIRE(r.has_value());
    CHECK(r.value() == e);
    CHECK(r.value().coverage.kind == kCoverageStatementBranch);
    CHECK(r.value().coverage.exclusions.size() == 2);
    CHECK(r.value().coverage.exclusions[0] == "generated/*");
}

void test_p2v_deterministic() {
    TEST("P2 StageB: serialization with coverage is byte-stable, fixed key order (after compiler)");
    TestEnvironment e = env_with_coverage();
    const std::string s1 = serialize(e);
    const std::string s2 = serialize(e);
    CHECK(s1 == s2);
    CHECK(s1.find("\"coverage\"") != std::string::npos);
    CHECK(s1.find("\"compiler\"") < s1.find("\"coverage\""));   // fixed order (after compiler)
    CHECK(s1.find("\"kind\"") < s1.find("\"exclusions\""));     // within coverage
}

void test_p2v_no_coverage_data_persisted() {
    TEST("P2 StageB: only intent is persisted - no coverage data/report shape appears");
    const std::string s = serialize(env_with_coverage());
    CHECK(s.find("covered_lines") == std::string::npos);
    CHECK(s.find("coverage_data") == std::string::npos);
    CHECK(s.find("report") == std::string::npos);
    CHECK(s.find("instrument") == std::string::npos);
    CHECK(s.find("Statement+Branch") != std::string::npos);     // the kind (intent) is present
}

void test_p2v_backward_compatible_and_preserve_unknown() {
    TEST("P2 StageB: an older file without 'coverage' loads (None); unknown keys still survive");
    const std::string older =
        R"({"object_kind":"cdi.test_environment","schema_version":1,"id":"x","name":"n",)"
        R"("units":[{"path":"a.c","role":"UUT"}],"future_key":{"z":1}})";   // no coverage, has unknown
    auto r = deserialize(older);
    REQUIRE(r.has_value());
    CHECK(r.value().coverage.kind == "None");    // defaulted

    const std::string p = temp_path("bc");
    { std::ofstream f(p, std::ios::binary); f << older; }
    auto s = EnvironmentSession::load(p);
    REQUIRE(s.has_value());
    CHECK(s.value().save() == Status::Ok);
    const std::string out = read_all(p);
    CHECK(out.find("\"coverage\"") != std::string::npos);   // gained on save (additive)
    CHECK(out.find("future_key") != std::string::npos);     // preserve-unknown intact
}

void test_p2v_dirty_tracking() {
    TEST("P2 StageB: editing the coverage configuration flips dirty via the existing snapshot mechanism");
    const std::string p = temp_path("dt");
    EnvironmentSession s = EnvironmentSession::create("n");
    s.environment().units = { Unit{"a.c"} };
    CHECK(s.save_as(p) == Status::Ok);
    CHECK(s.state() == EnvironmentState::Clean);

    s.environment().coverage.kind = std::string(kCoverageMCDC);
    CHECK(s.state() == EnvironmentState::Dirty);
    s.environment().coverage.kind = "None";      // back to the snapshot value
    CHECK(s.state() == EnvironmentState::Clean);
}

void test_p2v_clone_reload_carry_coverage() {
    TEST("P2 StageB: coverage configuration survives clone and reload");
    const std::string p = temp_path("cr");
    EnvironmentSession s = EnvironmentSession::create("n");
    s.environment() = env_with_coverage();
    CHECK(s.save_as(p) == Status::Ok);
    CHECK(s.reload() == Status::Ok);
    CHECK(s.environment().coverage.kind == kCoverageStatementBranch);
    EnvironmentSession c = s.clone("copy");
    CHECK(c.environment().coverage == env_with_coverage().coverage);
}

void test_p2v_validation() {
    TEST("P2 StageB: Tier-1 validation - valid kinds clean, unknown kind (0015), empty exclusion (0016)");
    // every defined kind is clean
    for (std::string_view k : { kCoverageNone, kCoverageStatement, kCoverageBranch, kCoverageDecision,
                                kCoverageCondition, kCoverageMCDC, kCoverageStatementBranch,
                                kCoverageStatementMCDC }) {
        TestEnvironment e; e.id = "i"; e.name = "n"; e.units = { Unit{"a.c"} };
        e.coverage.kind = std::string(k);
        DiagnosticSink sink; validate(e, sink);
        CHECK(!has_code(sink, "CDI-CONFIG-0015"));
    }
    // unknown kind -> 0015 Warning, non-blocking
    TestEnvironment bad; bad.id = "i"; bad.name = "n"; bad.units = { Unit{"a.c"} };
    bad.coverage.kind = "Ludicrous";
    DiagnosticSink s1; validate(bad, s1);
    CHECK(has_code(s1, "CDI-CONFIG-0015"));
    CHECK(!s1.has_blocking());
    // empty exclusion -> 0016 Warning
    TestEnvironment ex; ex.id = "i"; ex.name = "n"; ex.units = { Unit{"a.c"} };
    ex.coverage.exclusions = { "" };
    DiagnosticSink s2; validate(ex, s2);
    CHECK(has_code(s2, "CDI-CONFIG-0016"));
    CHECK(!s2.has_blocking());
}

}  // namespace

void run_p2_coverage_tests() {
    test_p2v_default_is_none();
    test_p2v_equality();
    test_p2v_roundtrip();
    test_p2v_deterministic();
    test_p2v_no_coverage_data_persisted();
    test_p2v_backward_compatible_and_preserve_unknown();
    test_p2v_dirty_tracking();
    test_p2v_clone_reload_carry_coverage();
    test_p2v_validation();
}
