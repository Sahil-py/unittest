//==============================================================================
// P1 Stage 2 - Stub Decisions (persisted function-level user intent ONLY).
// Covers: empty environment, migration, deterministic serialization, save/load, clone, reload,
// validation, duplicate detection, dirty tracking, backward compatibility, preserve-unknown intact.
// NO analysis, NO DependencyFacts, NO Dependency View, NO adapter, NO proposals, NO derived data.
//==============================================================================

#include "product/test_environment.h"
#include "product/test_environment_store.h"
#include "product/test_environment_validation.h"
#include "product/environment_session.h"
#include "product/stub_decision.h"
#include "product/unit_role.h"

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
    fs::path dir = fs::temp_directory_path() / "cdi_p1_stubs";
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

// A well-formed environment with a couple of valid stub decisions.
TestEnvironment sample() {
    TestEnvironment e;
    e.id = "id-1"; e.name = "queue";
    e.units = { Unit{"src/queue.c", std::string(kRoleUUT)},
                Unit{"src/list.c",  std::string(kRoleStubbedDependent)} };
    e.stub_decisions = {
        StubDecision{"src/queue.c", "prvCopyDataToQueue", std::string(kStateStubbed)},
        StubDecision{"src/list.c",  "vListInitialise",    std::string(kStateReal)},
    };
    return e;
}

void test_p1s_empty_environment() {
    TEST("P1 Stage2: an environment with no stub decisions round-trips clean");
    TestEnvironment e; e.id = "i"; e.name = "n";
    CHECK(e.stub_decisions.empty());
    auto r = deserialize(serialize(e));
    REQUIRE(r.has_value());
    CHECK(r.value() == e);
    CHECK(r.value().stub_decisions.empty());
    DiagnosticSink sink; validate(e, sink);
    CHECK(!has_code(sink, "CDI-CONFIG-0012"));
}

void test_p1s_migration_from_older_file() {
    TEST("P1 Stage2: an older file without stub_decisions loads with an empty collection");
    const std::string older =
        R"({"object_kind":"cdi.test_environment","schema_version":1,"id":"x","name":"n",)"
        R"("units":[{"path":"a.c","role":"UUT"}]})";   // no stub_decisions key
    auto r = deserialize(older);
    REQUIRE(r.has_value());
    CHECK(r.value().stub_decisions.empty());           // defaulted, load succeeds
}

void test_p1s_deterministic_serialization() {
    TEST("P1 Stage2: serialization with stub decisions is byte-stable and in model order");
    TestEnvironment e = sample();
    const std::string s1 = serialize(e);
    const std::string s2 = serialize(e);
    CHECK(s1 == s2);
    CHECK(s1.find("stub_decisions") != std::string::npos);
    CHECK(s1.find("prvCopyDataToQueue") < s1.find("vListInitialise"));   // model order preserved
    CHECK(s1.find("\"units\"") < s1.find("\"stub_decisions\""));         // fixed key order
}

void test_p1s_roundtrip_save_load() {
    TEST("P1 Stage2: stub decisions round-trip through serialize/deserialize and through a session");
    TestEnvironment e = sample();
    auto r = deserialize(serialize(e));
    REQUIRE(r.has_value());
    CHECK(r.value() == e);
    REQUIRE(r.value().stub_decisions.size() == 2);
    CHECK(r.value().stub_decisions[0].function == "prvCopyDataToQueue");
    CHECK(r.value().stub_decisions[0].state == kStateStubbed);

    const std::string p = temp_path("rt");
    EnvironmentSession s = EnvironmentSession::create("n");
    s.environment() = sample();
    CHECK(s.save_as(p) == Status::Ok);
    auto loaded = EnvironmentSession::load(p);
    REQUIRE(loaded.has_value());
    CHECK(loaded.value().environment().stub_decisions == sample().stub_decisions);
}

void test_p1s_clone_and_reload() {
    TEST("P1 Stage2: stub decisions survive clone and reload");
    const std::string p = temp_path("cr");
    EnvironmentSession s = EnvironmentSession::create("n");
    s.environment() = sample();
    CHECK(s.save_as(p) == Status::Ok);

    CHECK(s.reload() == Status::Ok);
    CHECK(s.environment().stub_decisions.size() == 2);       // survives reload

    EnvironmentSession c = s.clone("copy");
    CHECK(c.environment().stub_decisions == sample().stub_decisions);   // carried by clone
}

void test_p1s_dirty_tracking() {
    TEST("P1 Stage2: adding/reverting a stub decision flips dirty via the existing snapshot mechanism");
    const std::string p = temp_path("dt");
    EnvironmentSession s = EnvironmentSession::create("n");
    s.environment().units = { Unit{"a.c"} };
    CHECK(s.save_as(p) == Status::Ok);
    CHECK(s.state() == EnvironmentState::Clean);

    s.environment().stub_decisions.push_back(StubDecision{"a.c", "foo", std::string(kStateStubbed)});
    CHECK(s.state() == EnvironmentState::Dirty);
    s.environment().stub_decisions.clear();                  // back to the snapshot value
    CHECK(s.state() == EnvironmentState::Clean);
}

void test_p1s_validation_valid_is_clean() {
    TEST("P1 Stage2: a well-formed set of stub decisions produces no stub diagnostics");
    DiagnosticSink sink; validate(sample(), sink);
    CHECK(!has_code(sink, "CDI-CONFIG-0008"));
    CHECK(!has_code(sink, "CDI-CONFIG-0009"));
    CHECK(!has_code(sink, "CDI-CONFIG-0010"));
    CHECK(!has_code(sink, "CDI-CONFIG-0011"));
    CHECK(!has_code(sink, "CDI-CONFIG-0012"));
    CHECK(!sink.has_blocking());
}

void test_p1s_validation_structural_rules() {
    TEST("P1 Stage2: structural validation - malformed, unit-missing, bad state, DontStub conflict");
    TestEnvironment e;
    e.id = "i"; e.name = "n";
    e.units = { Unit{"a.c", std::string(kRoleUUT)},
                Unit{"b.c", std::string(kRoleDontStub)} };
    e.stub_decisions = {
        StubDecision{"", "foo", std::string(kStateStubbed)},                 // 0012 malformed (empty unit)
        StubDecision{"a.c", "", std::string(kStateStubbed)},                 // 0012 malformed (empty fn)
        StubDecision{"ghost.c", "g", std::string(kStateReal)},              // 0008 unit not in env (Error)
        StubDecision{"a.c", "h", "maybe"},                                   // 0011 bad state (Warning)
        StubDecision{"b.c", "k", std::string(kStateStubbed)},               // 0009 DontStub conflict (Warning)
    };
    DiagnosticSink sink; validate(e, sink);
    CHECK(has_code(sink, "CDI-CONFIG-0012"));   // malformed
    CHECK(has_code(sink, "CDI-CONFIG-0008"));   // unit missing
    CHECK(has_code(sink, "CDI-CONFIG-0011"));   // bad state
    CHECK(has_code(sink, "CDI-CONFIG-0009"));   // DontStub conflict
    CHECK(sink.has_blocking());                 // 0012 + 0008 are Errors
}

void test_p1s_duplicate_detection() {
    TEST("P1 Stage2: duplicate (unit_path, function) is a non-blocking Warning");
    TestEnvironment e;
    e.id = "i"; e.name = "n";
    e.units = { Unit{"a.c"} };
    e.stub_decisions = {
        StubDecision{"a.c", "foo", std::string(kStateReal)},
        StubDecision{"a.c", "foo", std::string(kStateStubbed)},   // same identity
    };
    DiagnosticSink sink; validate(e, sink);
    CHECK(has_code(sink, "CDI-CONFIG-0010"));
    CHECK(sink.count(Severity::Warning) >= 1);
}

void test_p1s_backward_compatible_and_preserve_unknown() {
    TEST("P1 Stage2: a file with stub decisions AND unknown keys preserves both");
    const std::string p = temp_path("pu");
    { std::ofstream f(p, std::ios::binary);
      f << R"({"object_kind":"cdi.test_environment","schema_version":1,"id":"x","name":"n",)"
           R"("units":[{"path":"a.c","role":"UUT"}],)"
           R"("stub_decisions":[{"unit_path":"a.c","function":"foo","state":"stubbed"}],)"
           R"("future_key":{"z":1}})"; }
    auto s = EnvironmentSession::load(p);
    REQUIRE(s.has_value());
    REQUIRE(s.value().environment().stub_decisions.size() == 1);
    CHECK(s.value().environment().stub_decisions[0].function == "foo");

    CHECK(s.value().save() == Status::Ok);
    const std::string out = read_all(p);
    CHECK(out.find("\"foo\"") != std::string::npos);        // stub decision survived
    CHECK(out.find("future_key") != std::string::npos);     // unknown key survived (Stage 0 intact)
}

}  // namespace

void run_p1_stub_tests() {
    test_p1s_empty_environment();
    test_p1s_migration_from_older_file();
    test_p1s_deterministic_serialization();
    test_p1s_roundtrip_save_load();
    test_p1s_clone_and_reload();
    test_p1s_dirty_tracking();
    test_p1s_validation_valid_is_clean();
    test_p1s_validation_structural_rules();
    test_p1s_duplicate_detection();
    test_p1s_backward_compatible_and_preserve_unknown();
}
