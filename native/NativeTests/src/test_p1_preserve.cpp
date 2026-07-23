//==============================================================================
// P1 Stage 0 - preserve-unknown persistence infrastructure ONLY.
// Verifies: empty extras == P0 output (backward compat), unknown top-level keys survive load->save,
// deterministic sorted re-emission, the domain model carries no unknown data, and session plumbing
// (save/reload/clone) preserves unknowns. NO roles, NO stub decisions, NO facts, NO view.
//==============================================================================

#include "product/test_environment.h"
#include "product/test_environment_store.h"
#include "product/environment_session.h"

#include "core/json.h"

#include "test_harness.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

using namespace cdi::product;
namespace fs = std::filesystem;

namespace {

using cdi::core::Status;
using Json = cdi::core::json::Value;

TestEnvironment sample() {
    TestEnvironment e;
    e.id = "id-1"; e.name = "queue";
    e.units = { Unit{"src/queue.c"} };
    e.search_list.source_dirs = { "src" };
    return e;
}

std::string temp_path(const char* tag) {
    static int counter = 0;
    fs::path dir = fs::temp_directory_path() / "cdi_p1_preserve";
    std::error_code ec; fs::create_directories(dir, ec);
    return (dir / (std::string(tag) + "_" + std::to_string(counter++) + ".cdienv.json")).string();
}

std::string read_all(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

void test_p1pu_empty_extras_identical_to_p0() {
    TEST("P1 Stage0: empty/Null extras serialize byte-identically to the P0 form");
    TestEnvironment e = sample();
    Json none;                                   // default = Null (no extras)
    CHECK(serialize(e, none) == serialize(e));   // backward compatible
    Json empty_obj = Json::make_object();
    CHECK(serialize(e, empty_obj) == serialize(e));
}

void test_p1pu_unknown_keys_survive_store() {
    TEST("P1 Stage0: unknown top-level keys are captured and re-emitted through the store");
    const std::string doc =
        R"({"object_kind":"cdi.test_environment","schema_version":1,"id":"x","name":"n",)"
        R"("future_top":{"a":1},"zzz_extra":[1,2]})";
    Json extras;
    auto r = deserialize(doc, extras);
    REQUIRE(r.has_value());
    CHECK(extras.is_object());
    CHECK(extras.find("future_top") != nullptr);
    CHECK(extras.find("zzz_extra") != nullptr);

    const std::string out = serialize(r.value(), extras);
    CHECK(out.find("future_top") != std::string::npos);
    CHECK(out.find("zzz_extra") != std::string::npos);

    Json extras2;                                // and a second parse recovers them again
    auto r2 = deserialize(out, extras2);
    REQUIRE(r2.has_value());
    CHECK(extras2.find("future_top") != nullptr);
    CHECK(extras2.find("zzz_extra") != nullptr);
}

void test_p1pu_deterministic_sorted_after_known() {
    TEST("P1 Stage0: extras re-emit deterministically, sorted, after the known keys");
    const std::string doc =
        R"({"object_kind":"cdi.test_environment","schema_version":1,"id":"x","name":"n","bbb":1,"aaa":2})";
    Json extras;
    auto r = deserialize(doc, extras);
    REQUIRE(r.has_value());

    const std::string s1 = serialize(r.value(), extras);
    const std::string s2 = serialize(r.value(), extras);
    CHECK(s1 == s2);                                        // stable across calls
    CHECK(s1.find("\"aaa\"") < s1.find("\"bbb\""));         // sorted by key
    CHECK(s1.find("\"units\"") < s1.find("\"aaa\""));       // known keys precede extras
}

void test_p1pu_model_is_agnostic() {
    TEST("P1 Stage0: the domain model carries no unknown data (P0 deserialize drops extras)");
    const std::string doc =
        R"({"object_kind":"cdi.test_environment","schema_version":1,"id":"x","name":"n","weird":9})";
    auto r = deserialize(doc);                    // P0 form - no extras out-param
    REQUIRE(r.has_value());
    const std::string out = serialize(r.value()); // serialize the MODEL alone
    CHECK(out.find("weird") == std::string::npos);
}

void test_p1pu_session_preserves_across_save_reload_clone() {
    TEST("P1 Stage0: a session preserves unknown keys across save, reload, and clone");
    const std::string p = temp_path("sess");
    { std::ofstream f(p, std::ios::binary);
      f << R"({"object_kind":"cdi.test_environment","schema_version":1,"id":"x","name":"n","carry_me":{"k":1}})"; }

    auto loaded = EnvironmentSession::load(p);
    REQUIRE(loaded.has_value());
    auto& s = loaded.value();

    CHECK(s.save() == Status::Ok);                          // no model edit; must not drop the extra
    CHECK(read_all(p).find("carry_me") != std::string::npos);

    CHECK(s.reload() == Status::Ok);                        // reload keeps it in the session
    CHECK(s.save() == Status::Ok);
    CHECK(read_all(p).find("carry_me") != std::string::npos);

    EnvironmentSession c = s.clone("copy");                 // clone carries it
    const std::string p2 = temp_path("clone");
    CHECK(c.save_as(p2) == Status::Ok);
    CHECK(read_all(p2).find("carry_me") != std::string::npos);
}

void test_p1pu_p0_file_roundtrips_identically() {
    TEST("P1 Stage0: a P0 file (no unknowns) round-trips byte-identically through a session");
    const std::string p0bytes = serialize(sample());       // canonical P0 output
    const std::string p = temp_path("p0");
    { std::ofstream f(p, std::ios::binary); f << p0bytes; }

    auto loaded = EnvironmentSession::load(p);
    REQUIRE(loaded.has_value());
    CHECK(loaded.value().save() == Status::Ok);
    CHECK(read_all(p) == p0bytes);                          // identical, byte for byte
}

}  // namespace

void run_p1_preserve_tests() {
    test_p1pu_empty_extras_identical_to_p0();
    test_p1pu_unknown_keys_survive_store();
    test_p1pu_deterministic_sorted_after_known();
    test_p1pu_model_is_agnostic();
    test_p1pu_session_preserves_across_save_reload_clone();
    test_p1pu_p0_file_roundtrips_identically();
}
