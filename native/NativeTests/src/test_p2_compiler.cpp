//==============================================================================
// P2 Stage A - CompilerConfiguration (persisted portable build intent ONLY).
// Covers: default config, equality, persistence round-trip, preserve-unknown, dirty tracking,
// validation, ABSENCE OF PATH FIELDS, and backward compatibility. NO coverage config, NO toolchain
// paths, NO engine, NO build orchestration.
//==============================================================================

#include "product/test_environment.h"
#include "product/test_environment_store.h"
#include "product/test_environment_validation.h"
#include "product/environment_session.h"
#include "product/compiler_config.h"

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
    fs::path dir = fs::temp_directory_path() / "cdi_p2_compiler";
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

CompilerConfiguration sample_compiler() {
    CompilerConfiguration c;
    c.profile = "gcc-host";
    c.flags = { "-std=c11", "-O0" };
    c.target.int_bits = 32;
    c.target.long_bits = 32;
    c.target.long_long_bits = 64;
    c.target.pointer_bits = 64;
    c.target.dialect = { "has_long_long" };
    return c;
}

TestEnvironment env_with_compiler() {
    TestEnvironment e;
    e.id = "i"; e.name = "n";
    e.units = { Unit{"a.c"} };
    e.compiler = sample_compiler();
    return e;
}

void test_p2c_default_is_empty() {
    TEST("P2 StageA: a default CompilerConfiguration is empty (no compiler configured)");
    CompilerConfiguration c;
    CHECK(c.empty());
    CHECK(c.profile.empty());
    CHECK(c.flags.empty());
    CHECK(c.target == TargetModel{});
    TestEnvironment e;
    CHECK(e.compiler.empty());                       // the environment defaults to no compiler
}

void test_p2c_equality() {
    TEST("P2 StageA: compiler configuration participates in value equality");
    CompilerConfiguration a = sample_compiler();
    CompilerConfiguration b = sample_compiler();
    CHECK(a == b);
    b.flags.push_back("-g");                          CHECK(!(a == b));
    b = sample_compiler(); b.profile = "tasking";     CHECK(!(a == b));
    b = sample_compiler(); b.target.pointer_bits = 32; CHECK(!(a == b));
    b = sample_compiler(); b.target.dialect.clear();  CHECK(!(a == b));
}

void test_p2c_roundtrip() {
    TEST("P2 StageA: compiler configuration round-trips through serialize/deserialize");
    TestEnvironment e = env_with_compiler();
    auto r = deserialize(serialize(e));
    REQUIRE(r.has_value());
    CHECK(r.value() == e);
    CHECK(r.value().compiler.profile == "gcc-host");
    CHECK(r.value().compiler.flags.size() == 2);
    CHECK(r.value().compiler.target.long_long_bits == 64);
    CHECK(r.value().compiler.target.dialect[0] == "has_long_long");
}

void test_p2c_deterministic() {
    TEST("P2 StageA: serialization with a compiler configuration is byte-stable, fixed key order");
    TestEnvironment e = env_with_compiler();
    const std::string s1 = serialize(e);
    const std::string s2 = serialize(e);
    CHECK(s1 == s2);
    CHECK(s1.find("\"compiler\"") != std::string::npos);
    CHECK(s1.find("\"stub_decisions\"") < s1.find("\"compiler\""));   // fixed order (after stub_decisions)
    CHECK(s1.find("\"profile\"") < s1.find("\"target\""));            // within compiler
}

void test_p2c_no_path_fields() {
    TEST("P2 StageA: NO toolchain path is persisted (paths remain machine-local)");
    const std::string s = serialize(env_with_compiler());
    CHECK(s.find("compiler_path") == std::string::npos);
    CHECK(s.find("vcvars") == std::string::npos);
    CHECK(s.find("toolchain") == std::string::npos);
    CHECK(s.find("executable") == std::string::npos);
    // The persisted profile is a NAME, not a path.
    CHECK(s.find("gcc-host") != std::string::npos);
}

void test_p2c_backward_compatible_and_preserve_unknown() {
    TEST("P2 StageA: an older file without 'compiler' loads (empty); unknown keys still survive");
    const std::string older =
        R"({"object_kind":"cdi.test_environment","schema_version":1,"id":"x","name":"n",)"
        R"("units":[{"path":"a.c","role":"UUT"}],"future_key":{"z":1}})";   // no compiler, has unknown
    auto r = deserialize(older);
    REQUIRE(r.has_value());
    CHECK(r.value().compiler.empty());               // defaulted

    const std::string p = temp_path("bc");
    { std::ofstream f(p, std::ios::binary); f << older; }
    auto s = EnvironmentSession::load(p);
    REQUIRE(s.has_value());
    CHECK(s.value().save() == Status::Ok);
    const std::string out = read_all(p);
    CHECK(out.find("\"compiler\"") != std::string::npos);   // gained on save (additive)
    CHECK(out.find("future_key") != std::string::npos);     // preserve-unknown intact
}

void test_p2c_dirty_tracking() {
    TEST("P2 StageA: editing the compiler configuration flips dirty via the existing snapshot mechanism");
    const std::string p = temp_path("dt");
    EnvironmentSession s = EnvironmentSession::create("n");
    s.environment().units = { Unit{"a.c"} };
    CHECK(s.save_as(p) == Status::Ok);
    CHECK(s.state() == EnvironmentState::Clean);

    s.environment().compiler.profile = "gcc-host";
    CHECK(s.state() == EnvironmentState::Dirty);
    s.environment().compiler.profile = "";           // back to the snapshot value
    CHECK(s.state() == EnvironmentState::Clean);
}

void test_p2c_clone_reload_carry_compiler() {
    TEST("P2 StageA: compiler configuration survives clone and reload");
    const std::string p = temp_path("cr");
    EnvironmentSession s = EnvironmentSession::create("n");
    s.environment() = env_with_compiler();
    CHECK(s.save_as(p) == Status::Ok);
    CHECK(s.reload() == Status::Ok);
    CHECK(s.environment().compiler.profile == "gcc-host");
    EnvironmentSession c = s.clone("copy");
    CHECK(c.environment().compiler == sample_compiler());
}

void test_p2c_validation() {
    TEST("P2 StageA: Tier-1 validation - missing (0013), malformed (0014), configured is clean");
    // configured compiler -> no 0013/0014
    DiagnosticSink ok; validate(env_with_compiler(), ok);
    CHECK(!has_code(ok, "CDI-CONFIG-0013"));
    CHECK(!has_code(ok, "CDI-CONFIG-0014"));

    // empty compiler -> 0013 advisory Warning, not blocking
    TestEnvironment e; e.id = "i"; e.name = "n"; e.units = { Unit{"a.c"} };
    DiagnosticSink miss; validate(e, miss);
    CHECK(has_code(miss, "CDI-CONFIG-0013"));
    CHECK(!miss.has_blocking());

    // flags/target but no profile -> 0014 malformed
    TestEnvironment bad = e; bad.compiler.flags = { "-O2" };
    DiagnosticSink mal; validate(bad, mal);
    CHECK(has_code(mal, "CDI-CONFIG-0014"));
    CHECK(!mal.has_blocking());

    // negative word size -> 0014
    TestEnvironment neg = env_with_compiler(); neg.compiler.target.int_bits = -1;
    DiagnosticSink negs; validate(neg, negs);
    CHECK(has_code(negs, "CDI-CONFIG-0014"));
}

}  // namespace

void run_p2_compiler_tests() {
    test_p2c_default_is_empty();
    test_p2c_equality();
    test_p2c_roundtrip();
    test_p2c_deterministic();
    test_p2c_no_path_fields();
    test_p2c_backward_compatible_and_preserve_unknown();
    test_p2c_dirty_tracking();
    test_p2c_clone_reload_carry_compiler();
    test_p2c_validation();
}
