#include "environment/environment_model.h"

namespace cdi::environment {

ObjectInstance& EnvironmentModel::add_object(ObjectInstance obj) {
    objects_.push_back(std::move(obj));
    return objects_.back();
}

const ObjectInstance* EnvironmentModel::find_object(std::string_view id) const {
    for (const auto& o : objects_) if (o.id == id) return &o;
    return nullptr;
}

bool EnvironmentModel::empty() const noexcept {
    return objects_.empty() && relationships.empty() && setup_actions.empty() &&
           teardown_actions.empty() && scenarios.empty() && fixtures.empty();
}

bool EnvironmentModel::operator==(const EnvironmentModel& o) const {
    return objects_ == o.objects_ && relationships == o.relationships &&
           setup_actions == o.setup_actions && teardown_actions == o.teardown_actions &&
           scenarios == o.scenarios && fixtures == o.fixtures;
}

}  // namespace cdi::environment
