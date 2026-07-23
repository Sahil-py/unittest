//==============================================================================
// P1 Stage 1 - Unit Roles (persisted user intent ONLY).
// Covers: legacy load + default assignment, serialize/deserialize round-trip, deterministic output,
// structural validation, dirty tracking, clone/save/reload, and backward compatibility.
// NO stub decisions, NO DependencyFacts, NO Dependency View, NO adapter, NO analysis.
//==============================================================================

#include "product/test_environment.h"
#include "product/test_environment_store.h"
#include "product/test_environment_validation.h"
#include "product/environment_session.h"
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
    fs::path dir = fs::temp_directory_path() / "cdi_p1_roles";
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

void test_p1r_default_role_is_uut() {
    TEST("P1 Stage1: a default-constructed unit has the documented default role (UUT)");
    Unit u;
    CHECK(u.role == kDefaultRole);
    CHECK(u.role == "UUT");
    CHECK(is_valid_role(u.role));
}

void test_p1r_legacy_environment_loads_with_default() {
    TEST("P1 Stage1: a legacy environment whose units omit 'role' loads with the default role");
    const std::string legacy =
        R"({"object_kind":"cdi.test_environment","schema_version":1,"id":"x","name":"n",)"
        R"("units":[{"path":"src/a.c"}]})";               // no "role" key
    auto r = deserialize(legacy);
    REQUIRE(r.has_value());
    REQUIRE(r.value().units.size() == 1);
    CHECK(r.value().units[0].role == kRoleUUT);           // default assigned
}

void test_p1r_roles_roundtrip() {
    TEST("P1 Stage1: all defined roles serialize/deserialize round-trip");
    TestEnvironment e;
    e.id = "i"; e.name = "n";
    e.units = { Unit{"a.c", std::string(kRoleUUT)},
                Unit{"b.c", std::string(kRoleStubbedDependent)},
                Unit{"c.c", std::string(kRoleDontStub)} };
    auto r = deserialize(serialize(e));
    REQUIRE(r.has_value());
    CHECK(r.value() == e);                                // full definition equality (roles included)
    CHECK(r.value().units[1].role == kRoleStubbedDependent);
    CHECK(r.value().units[2].role == kRoleDontStub);
}

void test_p1r_deterministic_serialization() {
    TEST("P1 Stage1: serialization with roles is byte-stable");
    TestEnvironment e;
    e.id = "i"; e.name = "n";
    e.units = { Unit{"a.c", std::string(kRoleStubbedDependent)} };
    CHECK(serialize(e) == serialize(e));
}

void test_p1r_validation_valid_roles_clean() {
    TEST("P1 Stage1: valid roles are clean; an unknown role is a non-blocking Warning");
    TestEnvironment e;
    e.id = "i"; e.name = "n";
    e.units = { Unit{"a.c", std::string(kRoleUUT)},
                Unit{"b.c", std::string(kRoleStubbedDependent)},
                Unit{"c.c", std::string(kRoleDontStub)} };
    DiagnosticSink sink;
    validate(e, sink);
    CHECK(!has_code(sink, "CDI-CONFIG-0007"));            // all valid

    TestEnvironment e2 = e;
    e2.units.push_back(Unit{"d.c", "NotARole"});
    DiagnosticSink sink2;
    validate(e2, sink2);
    CHECK(has_code(sink2, "CDI-CONFIG-0007"));
    CHECK(sink2.count(Severity::Warning) >= 1);
    CHECK(!sink2.has_blocking());                          // unknown role does not block
}

void test_p1r_role_edit_marks_dirty() {
    TEST("P1 Stage1: editing a unit's role flips the session to Dirty (existing snapshot mechanism)");
    const std::string p = temp_path("dirty");
    EnvironmentSession s = EnvironmentSession::create("n");
    s.environment().units = { Unit{"a.c"} };              // role UUT
    CHECK(s.save_as(p) == Status::Ok);
    CHECK(s.state() == EnvironmentState::Clean);

    s.environment().units[0].role = std::string(kRoleStubbedDependent);
    CHECK(s.state() == EnvironmentState::Dirty);
    s.environment().units[0].role = std::string(kRoleUUT);   // revert to snapshot value
    CHECK(s.state() == EnvironmentState::Clean);
}

void test_p1r_clone_save_reload_carry_roles() {
    TEST("P1 Stage1: roles survive save, reload, and clone");
    const std::string p = temp_path("csr");
    EnvironmentSession s = EnvironmentSession::create("n");
    s.environment().units = { Unit{"a.c", std::string(kRoleDontStub)} };
    CHECK(s.save_as(p) == Status::Ok);
    CHECK(read_all(p).find("DontStub") != std::string::npos);  // emitted

    CHECK(s.reload() == Status::Ok);
    CHECK(s.environment().units[0].role == kRoleDontStub);     // survives reload

    EnvironmentSession c = s.clone("copy");
    CHECK(c.environment().units[0].role == kRoleDontStub);     // carried by clone
}

void test_p1r_backward_compatible_p0_file() {
    TEST("P1 Stage1: a P0-shape file (units all default UUT) loads and re-saves losslessly");
    const std::string p = temp_path("bc");
    { std::ofstream f(p, std::ios::binary);
      f << R"({"object_kind":"cdi.test_environment","schema_version":1,"id":"x","name":"n","units":[{"path":"a.c","role":"UUT"}]})"; }
    auto s = EnvironmentSession::load(p);
    REQUIRE(s.has_value());
    CHECK(s.value().environment().units[0].role == kRoleUUT);
    CHECK(s.value().save() == Status::Ok);
    auto r = deserialize(read_all(p));
    REQUIRE(r.has_value());
    CHECK(r.value().units[0].role == kRoleUUT);
}

}  // namespace

void run_p1_roles_tests() {
    test_p1r_default_role_is_uut();
    test_p1r_legacy_environment_loads_with_default();
    test_p1r_roles_roundtrip();
    test_p1r_deterministic_serialization();
    test_p1r_validation_valid_roles_clean();
    test_p1r_role_edit_marks_dirty();
    test_p1r_clone_save_reload_carry_roles();
    test_p1r_backward_compatible_p0_file();
}
