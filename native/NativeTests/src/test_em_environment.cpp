//==============================================================================
// EM1 - Environment Model infrastructure. Introduces the Environment Model as a first-class,
// serializable subsystem. INFRASTRUCTURE ONLY: no fixture synthesis, no inference, no change to
// generated tests or execution results. These tests exercise the abstractions and their versioned
// round-trip, and confirm the pipeline wiring is inert (an empty environment changes nothing).
//==============================================================================

#include "environment/environment_model.h"
#include "environment/environment_repository.h"
#include "testmodel/serialization.h"
#include "testmodel/test_case.h"

#include "test_harness.h"

using namespace cdi::environment;

namespace {

// The required EM1 demonstration: create -> add Queue object -> serialize -> deserialize -> equal.
void test_em_create_add_serialize_roundtrip() {
    TEST("EM1: create environment, add a Queue object, serialize/deserialize round-trips equal");
    EnvironmentModel em;
    CHECK(em.empty());
    CHECK(em.object_count() == 0);

    ObjectInstance q;
    q.id = "obj-queue-1";
    q.type_name = "QueueHandle_t";
    q.instance_name = "cdi_env_q1";
    em.add_object(q);

    CHECK(!em.empty());
    CHECK(em.object_count() == 1);
    CHECK(em.objects().size() == 1);
    const ObjectInstance* got = em.find_object("obj-queue-1");
    REQUIRE(got != nullptr);
    CHECK(got->type_name == "QueueHandle_t");
    CHECK(got->instance_name == "cdi_env_q1");
    CHECK(em.find_object("nope") == nullptr);

    std::string text = serialize(em);
    CHECK(!text.empty());
    EnvironmentModel reloaded;
    CHECK(deserialize(text, reloaded));
    CHECK(reloaded == em);                 // equality after round-trip
    CHECK(reloaded.object_count() == 1);
}

// Round-trip a model that populates EVERY collection (with fields that contain tabs/newlines) to
// prove the serializer is exact across the whole frozen shape, not just objects.
void test_em_full_model_roundtrip() {
    TEST("EM1: full model (objects, relations, actions, scenarios, fixtures) round-trips exactly");
    EnvironmentModel em;
    ObjectInstance a; a.id = "a"; a.type_name = "Queue_t"; a.instance_name = "q";
    a.properties = {{"length", "5"}, {"note", "has\ttab and\nnewline"}};
    em.add_object(a);
    ObjectInstance b; b.id = "b"; b.type_name = "ListItem_t"; b.instance_name = "item";
    em.add_object(b);

    em.relationships.push_back({"a", "owns", "b"});
    em.setup_actions.push_back({1, "call", "a", "xQueueCreate(5, sizeof(int))"});
    em.teardown_actions.push_back({1, "call", "a", "vQueueDelete(q)"});
    Scenario s; s.id = "s1"; s.name = "empty queue"; s.steps = {{1, "setup:1"}};
    em.scenarios.push_back(s);
    Fixture f; f.id = "f1"; f.name = "queue fixture";
    f.object_ids = {"a", "b"}; f.setup_orders = {1}; f.teardown_orders = {1};
    em.fixtures.push_back(f);

    std::string text = serialize(em);
    EnvironmentModel reloaded;
    REQUIRE(deserialize(text, reloaded));
    CHECK(reloaded == em);
    // A second serialize is byte-identical (deterministic).
    CHECK(serialize(reloaded) == text);
}

void test_em_malformed_deserialize_fails() {
    TEST("EM1: malformed input fails deserialize and leaves the model empty");
    EnvironmentModel out;
    out.add_object({"x", "T", "n", {}});
    CHECK(!deserialize("not an environment", out));
    CHECK(out.empty());                    // reset on failure
    CHECK(!deserialize("CDIENV\t999\nOBJECTS\t0\n", out));   // wrong version
}

void test_em_repository_roundtrip() {
    TEST("EM1: repository save/load reconstructs an equal model via serialization");
    EnvironmentModel em;
    em.add_object({"q1", "QueueHandle_t", "cdi_env_q1", {}});
    InMemoryEnvironmentRepository repo;
    CHECK(repo.save("proj-a", em));
    CHECK(repo.contains("proj-a"));
    CHECK(repo.keys().size() == 1);
    EnvironmentModel loaded;
    REQUIRE(repo.load("proj-a", loaded));
    CHECK(loaded == em);
    CHECK(!repo.load("missing", loaded));
}

// The wiring MUST be inert: a TestProject with an empty environment serializes byte-identically to
// one with no environment concept at all (no "environment" key emitted), and a project carrying an
// environment round-trips it.
void test_em_testproject_wiring_is_inert_but_present() {
    TEST("EM1: empty environment leaves TestProject serialization unchanged; a set one round-trips");
    using namespace cdi::testmodel;
    TestProject p;
    p.name = "demo"; p.source_unit = "u.c";
    CHECK(p.environment.empty());
    std::string empty_env_json = serialize(p);
    CHECK(empty_env_json.find("environment") == std::string::npos);   // wiring inert when empty

    // Now attach an environment and confirm it persists + reloads.
    p.environment.add_object({"q1", "QueueHandle_t", "cdi_env_q1", {}});
    std::string with_env = serialize(p);
    CHECK(with_env.find("environment") != std::string::npos);
    TestProject reloaded; std::string err;
    REQUIRE(deserialize(with_env, reloaded, err));
    CHECK(err.empty());
    CHECK(reloaded.environment == p.environment);
    CHECK(reloaded.environment.object_count() == 1);
}

}  // namespace

void run_em1_tests() {
    test_em_create_add_serialize_roundtrip();
    test_em_full_model_roundtrip();
    test_em_malformed_deserialize_fails();
    test_em_repository_roundtrip();
    test_em_testproject_wiring_is_inert_but_present();
}
