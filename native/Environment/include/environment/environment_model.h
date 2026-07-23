// environment/environment_model.h - the Environment Model (EM1): the first-class, serializable
// description of the runtime environment a test executes against.
//
// WHY THIS EXISTS
//   Measured execution proved that 154/186 failing CUTs fail not from parser/analysis defects but
//   from a MISSING runtime environment: an object handle is NULL, or kernel state is uninitialised,
//   so the CUT's own precondition (configASSERT) fires or it dereferences garbage. The Environment
//   Model is the subsystem that will (in later milestones) construct valid objects and set up state.
//
// EM1 SCOPE - INFRASTRUCTURE ONLY
//   This milestone introduces the abstractions and their serialization. It does NOT synthesise
//   fixtures, does NOT infer anything, and changes NO generated tests or execution results.
//
// GENERALITY
//   The core is deliberately domain-agnostic: an ObjectInstance carries a C `type_name` and opaque
//   initial-state properties; a SetupAction carries an opaque `expression`. No FreeRTOS/AUTOSAR/
//   POSIX knowledge lives here - that enters later, behind IObjectFactory.
//
// DEPENDENCIES  Standard library only (like the canonical TestCase model), so the environment can
//   be persisted, diffed, and reasoned about without the rest of the engine in scope.

#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace cdi::environment {

// An initial-state field of an object, stored as text (e.g. key="length", value="5"). Opaque to
// the core; a domain factory decides what keys mean.
struct Property {
    std::string key;
    std::string value;
    bool operator==(const Property& o) const { return key == o.key && value == o.value; }
};

// One object in the environment under test: a typed, named instance with initial state. Generic -
// `type_name` is any C type ("QueueHandle_t", "Adc_ConfigType", "int"); the core encodes no meaning.
struct ObjectInstance {
    std::string            id;             // stable unique id within the model
    std::string            type_name;      // the C type of the object
    std::string            instance_name;  // identifier used in generated code (e.g. "cdi_env_q1")
    std::vector<Property>  properties;     // initial field values (empty in EM1)
    bool operator==(const ObjectInstance& o) const {
        return id == o.id && type_name == o.type_name &&
               instance_name == o.instance_name && properties == o.properties;
    }
};

// A directed relationship between two objects (e.g. "owns", "references"). For object graphs.
struct Relationship {
    std::string from_id, kind, to_id;
    bool operator==(const Relationship& o) const {
        return from_id == o.from_id && kind == o.kind && to_id == o.to_id;
    }
};

// An action that establishes (setup) or releases (teardown) environment state. Generic: `kind`
// classifies it ("call", "assign", "raw"); `target_id` links to an ObjectInstance it affects (may
// be empty); `expression` is the toolchain-specific step, opaque to the core.
struct EnvAction {
    int          order = 0;
    std::string  kind;
    std::string  target_id;
    std::string  expression;
    bool operator==(const EnvAction& o) const {
        return order == o.order && kind == o.kind &&
               target_id == o.target_id && expression == o.expression;
    }
};
using SetupAction    = EnvAction;
using TeardownAction = EnvAction;

// A named, ordered selection over a fixture's actions - a concrete environment variant
// ("empty queue", "full queue"). Steps reference actions by order.
struct ScenarioStep {
    int order = 0;
    std::string action_ref;
    bool operator==(const ScenarioStep& o) const { return order == o.order && action_ref == o.action_ref; }
};
struct Scenario {
    std::string id, name;
    std::vector<ScenarioStep> steps;
    bool operator==(const Scenario& o) const { return id == o.id && name == o.name && steps == o.steps; }
};

// A Fixture bundles the objects + setup/teardown that establish a valid environment for one or more
// tests. In EM1 a model's objects/actions are the single implicit fixture; Fixture is defined so
// multi-fixture models are a pure extension (no core change needed later).
struct Fixture {
    std::string id, name;
    std::vector<std::string> object_ids;      // objects belonging to this fixture
    std::vector<int>         setup_orders;     // setup action orders, in order
    std::vector<int>         teardown_orders;  // teardown action orders, in order
    bool operator==(const Fixture& o) const {
        return id == o.id && name == o.name && object_ids == o.object_ids &&
               setup_orders == o.setup_orders && teardown_orders == o.teardown_orders;
    }
};

// THE aggregate: a serializable, versioned environment. Its collections beyond `objects` are the
// frozen shape for later milestones; EM1 populates none of them automatically.
class EnvironmentModel {
public:
    static constexpr int kSchemaVersion = 1;

    // --- EM1 minimal API ---
    ObjectInstance& add_object(ObjectInstance obj);                 // add and return the stored ref
    [[nodiscard]] const std::vector<ObjectInstance>& objects() const noexcept { return objects_; }
    [[nodiscard]] const ObjectInstance* find_object(std::string_view id) const;
    [[nodiscard]] std::size_t object_count() const noexcept { return objects_.size(); }
    [[nodiscard]] bool empty() const noexcept;

    // --- extension points (frozen shape; empty in EM1) ---
    std::vector<Relationship>   relationships;
    std::vector<SetupAction>    setup_actions;
    std::vector<TeardownAction> teardown_actions;
    std::vector<Scenario>       scenarios;
    std::vector<Fixture>        fixtures;

    bool operator==(const EnvironmentModel& o) const;
    bool operator!=(const EnvironmentModel& o) const { return !(*this == o); }

private:
    std::vector<ObjectInstance> objects_;
};

// --- serialization (self-contained, versioned) ---
// Round-trips the full model. Returns the serialized text; deserialize returns false on malformed
// input (bad header/counts) and leaves `out` in a defined (reset) state.
[[nodiscard]] std::string serialize(const EnvironmentModel& model);
[[nodiscard]] bool        deserialize(const std::string& text, EnvironmentModel& out);

}  // namespace cdi::environment
