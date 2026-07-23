//==============================================================================
// P0 Stage 3 - TestEnvironment persistence (serialize/deserialize <-> JSON string).
// String-level only: no files, no paths. Covers serialize, deserialize, round-trip, malformed JSON,
// missing required fields, unknown optional fields, deterministic ordering, empty/non-empty
// collections, and the schema-version refusal. NO filesystem, NO validation, NO lifecycle tests.
//==============================================================================

#include "product/test_environment.h"
#include "product/test_environment_store.h"

#include "test_harness.h"

#include <string>

using namespace cdi::product;

namespace {

TestEnvironment sample() {
    TestEnvironment e;
    e.id          = "id-123";
    e.name        = "queue_unit";
    e.description = "the queue module";
    e.search_list.source_dirs  = {"src", "port"};
    e.search_list.include_dirs = {"include", "config"};
    e.search_list.defines      = {"UNIT_TEST=1", "configUSE_TRACE_FACILITY"};
    e.units = { Unit{"src/queue.c", "UUT"}, Unit{"src/list.c", "UUT"} };
    return e;
}

void test_p0p_serialize_carries_framing() {
    TEST("P0 Stage3: serialized doc carries object_kind + schema_version framing");
    const std::string s = serialize(sample());
    CHECK(s.find("cdi.test_environment") != std::string::npos);
    CHECK(s.find("\"schema_version\"") != std::string::npos);
    CHECK(s.find("\"units\"") != std::string::npos);
}

void test_p0p_deserialize_reads_fields() {
    TEST("P0 Stage3: deserialize reconstructs every field");
    auto r = deserialize(serialize(sample()));
    REQUIRE(r.has_value());
    const TestEnvironment& e = r.value();
    CHECK(e.id == "id-123");
    CHECK(e.name == "queue_unit");
    CHECK(e.description == "the queue module");
    CHECK(e.search_list.defines.size() == 2);
    CHECK(e.units.size() == 2);
    CHECK(e.units[0].path == "src/queue.c");
    CHECK(e.units[0].role == "UUT");
}

void test_p0p_roundtrip_full() {
    TEST("P0 Stage3: round-trip of a fully-populated environment (non-empty collections)");
    TestEnvironment a = sample();
    auto b = deserialize(serialize(a));
    REQUIRE(b.has_value());
    CHECK(b.value() == a);
    CHECK(b.value().units == a.units);                   // order-sensitive
    CHECK(b.value().search_list == a.search_list);       // order-sensitive
}

void test_p0p_roundtrip_empty_collections() {
    TEST("P0 Stage3: round-trip of an environment with empty collections");
    TestEnvironment a;
    a.id = "x"; a.name = "empty";                        // required present, everything else empty
    auto b = deserialize(serialize(a));
    REQUIRE(b.has_value());
    CHECK(b.value() == a);
    CHECK(b.value().units.empty());
    CHECK(b.value().search_list.source_dirs.empty());
}

void test_p0p_roundtrip_empty_id_allowed() {
    TEST("P0 Stage3: an empty id round-trips (minting is a later stage; the KEY is written)");
    TestEnvironment a; a.name = "n";                     // id is "" - valid at this stage
    auto b = deserialize(serialize(a));
    REQUIRE(b.has_value());
    CHECK(b.value() == a);
    CHECK(b.value().id.empty());
}

void test_p0p_deterministic_ordering() {
    TEST("P0 Stage3: serialization is byte-stable and object_kind-first");
    TestEnvironment a = sample();
    const std::string s1 = serialize(a);
    const std::string s2 = serialize(a);
    CHECK(s1 == s2);                                                             // stable across calls
    CHECK(s1.find("\"object_kind\"")    < s1.find("\"schema_version\""));        // fixed key order
    CHECK(s1.find("\"schema_version\"") < s1.find("\"id\""));
    CHECK(s1.find("\"id\"")             < s1.find("\"name\""));
}

void test_p0p_malformed_json() {
    TEST("P0 Stage3: malformed JSON is rejected, not silently accepted");
    auto r = deserialize("{ this is not valid json ");
    CHECK(!r.has_value());
    CHECK(r.error() == cdi::core::Status::MalformedInput);
}

void test_p0p_missing_required_fields() {
    TEST("P0 Stage3: missing required fields fail loudly (no silent default)");
    CHECK(!deserialize(R"({"schema_version":1,"id":"x","name":"n"})").has_value());                       // no object_kind
    CHECK(!deserialize(R"({"object_kind":"cdi.test_environment","id":"x","name":"n"})").has_value());     // no schema_version
    CHECK(!deserialize(R"({"object_kind":"cdi.test_environment","schema_version":1,"name":"n"})").has_value()); // no id
    CHECK(!deserialize(R"({"object_kind":"cdi.test_environment","schema_version":1,"id":"x"})").has_value());   // no name
    CHECK(!deserialize(R"({"object_kind":"other","schema_version":1,"id":"x","name":"n"})").has_value());       // wrong kind
}

void test_p0p_missing_unit_path() {
    TEST("P0 Stage3: a unit without a required path is malformed");
    auto r = deserialize(R"({"object_kind":"cdi.test_environment","schema_version":1,"id":"x","name":"n","units":[{"role":"UUT"}]})");
    CHECK(!r.has_value());
    CHECK(r.error() == cdi::core::Status::MalformedInput);
}

void test_p0p_unknown_fields_ignored() {
    TEST("P0 Stage3: unknown fields are ignored; known fields still load");
    auto r = deserialize(R"({"object_kind":"cdi.test_environment","schema_version":1,"id":"x","name":"n","future_thing":{"a":1},"extra":[1,2,3]})");
    REQUIRE(r.has_value());
    CHECK(r.value().id == "x");
    CHECK(r.value().name == "n");
}

void test_p0p_newer_version_refused() {
    TEST("P0 Stage3: a newer schema_version is refused (Unsupported), never mis-read");
    auto r = deserialize(R"({"object_kind":"cdi.test_environment","schema_version":999,"id":"x","name":"n"})");
    CHECK(!r.has_value());
    CHECK(r.error() == cdi::core::Status::Unsupported);
}

}  // namespace

void run_p0_persistence_tests() {
    test_p0p_serialize_carries_framing();
    test_p0p_deserialize_reads_fields();
    test_p0p_roundtrip_full();
    test_p0p_roundtrip_empty_collections();
    test_p0p_roundtrip_empty_id_allowed();
    test_p0p_deterministic_ordering();
    test_p0p_malformed_json();
    test_p0p_missing_required_fields();
    test_p0p_missing_unit_path();
    test_p0p_unknown_fields_ignored();
    test_p0p_newer_version_refused();
}
