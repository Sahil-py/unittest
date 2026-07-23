// environment/environment_repository.h - IEnvironmentRepository: stores and retrieves named
// EnvironmentModels (persistence seam). EM1 provides the interface plus a minimal in-memory
// implementation that persists each entry through the versioned serializer (so save/load exercises
// a real round-trip). A file/DB-backed repository is a later, drop-in implementation.

#pragma once

#include "environment/environment_model.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace cdi::environment {

class IEnvironmentRepository {
public:
    virtual ~IEnvironmentRepository() = default;
    virtual bool save(const std::string& key, const EnvironmentModel& model) = 0;
    [[nodiscard]] virtual bool load(const std::string& key, EnvironmentModel& out) const = 0;
    [[nodiscard]] virtual bool contains(const std::string& key) const = 0;
    [[nodiscard]] virtual std::vector<std::string> keys() const = 0;
};

// Minimal in-memory repository. Stores the SERIALIZED form, so a load reconstructs the model via
// deserialize() - i.e. persistence is real, not a shared pointer.
class InMemoryEnvironmentRepository : public IEnvironmentRepository {
public:
    bool save(const std::string& key, const EnvironmentModel& model) override {
        store_[key] = serialize(model);
        return true;
    }
    [[nodiscard]] bool load(const std::string& key, EnvironmentModel& out) const override {
        auto it = store_.find(key);
        if (it == store_.end()) return false;
        return deserialize(it->second, out);
    }
    [[nodiscard]] bool contains(const std::string& key) const override { return store_.count(key) != 0; }
    [[nodiscard]] std::vector<std::string> keys() const override {
        std::vector<std::string> k; k.reserve(store_.size());
        for (const auto& [name, _] : store_) k.push_back(name);
        return k;
    }

private:
    std::unordered_map<std::string, std::string> store_;
};

}  // namespace cdi::environment
