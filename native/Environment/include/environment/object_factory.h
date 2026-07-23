// environment/object_factory.h - IObjectFactory: the seam where DOMAIN knowledge enters (EM1: the
// interface only). A factory knows how to construct a valid object of a given C type by adding the
// ObjectInstance(s) and SetupAction(s) to an EnvironmentModel.
//
// This is where FreeRTOS ("QueueHandle_t" -> xQueueCreate), AUTOSAR, POSIX, or bare-metal
// constructors will live in later milestones - each a separate IObjectFactory implementation,
// registered by the environment layer. EM1 defines NO concrete factory and performs NO inference.

#pragma once

#include "environment/constructor_index.h"
#include "environment/environment_model.h"

#include <string>
#include <string_view>
#include <vector>

namespace cdi::environment {

class IObjectFactory {
public:
    virtual ~IObjectFactory() = default;

    // Can this factory construct the given C type?
    [[nodiscard]] virtual bool supports(std::string_view type_name) const = 0;

    // Construct an object of `type_name` named `instance_name` INTO `model` (adds the object plus
    // any setup/teardown actions). Returns the id of the primary ObjectInstance, or "" if the type
    // is unsupported. Fixture GENERATION is a later milestone - EM2a implementations return "".
    virtual std::string create(std::string_view type_name, std::string_view instance_name,
                               EnvironmentModel& model) const = 0;

    // --- EM2a: read-only constructor knowledge (no generation) ---
    // The object types this factory knows how to construct.
    [[nodiscard]] virtual std::vector<std::string> supported_object_types() const = 0;
    // The create/init/reset/destroy knowledge for a type, or nullptr if unknown.
    [[nodiscard]] virtual const ConstructorInfo* constructor_info(std::string_view type_name) const = 0;
    // The ordered lifecycle for a type (empty if unknown).
    [[nodiscard]] virtual Lifecycle lifecycle(std::string_view type_name) const = 0;
};

}  // namespace cdi::environment
