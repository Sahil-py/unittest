// cbt/dependency_graph.h - the logical dependency graph (M3, Stage 3 Wave 1).
//
// An IMMUTABLE, logical graph: source_unit -> its test identities, and dependency -> dependents (reverse
// edges, for impact analysis). Built once via Builder; NEVER mutated during selection. It is derived from
// identities + dependency edges the caller supplies (e.g. from RDL facts) - CBT does not parse code.
//
// DEPENDENCIES  cbt/change_set.h + std.

#pragma once

#include "cbt/change_set.h"

#include <algorithm>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace cdi::cbt {

class DependencyGraph {
public:
    class Builder {
    public:
        // Register a test identity (its source_unit becomes a known unit).
        Builder& add_identity(TestKey k) { identities_.push_back(std::move(k)); return *this; }
        // `dependent` depends on `dependency`: a change to `dependency` impacts `dependent`.
        Builder& add_dependency(std::string dependent, std::string dependency) {
            reverse_[std::move(dependency)].insert(std::move(dependent));
            return *this;
        }
        [[nodiscard]] DependencyGraph build() { return DependencyGraph{std::move(identities_), std::move(reverse_)}; }
    private:
        std::vector<TestKey> identities_;
        std::unordered_map<std::string, std::unordered_set<std::string>> reverse_;
    };

    [[nodiscard]] const std::vector<TestKey>& identities() const noexcept { return identities_; }

    // Identities whose source_unit is in `units` (input order of identities preserved - deterministic).
    [[nodiscard]] std::vector<TestKey> identities_in(const std::vector<std::string>& units) const {
        std::unordered_set<std::string> set(units.begin(), units.end());
        std::vector<TestKey> out;
        for (const TestKey& k : identities_) if (set.count(k.source_unit)) out.push_back(k);
        return out;
    }

    // The transitive closure of units impacted by changing `changed` (the changed units + everything that
    // transitively depends on them). Sorted output (deterministic despite the internal hash set).
    [[nodiscard]] std::vector<std::string> impacted_units(const std::vector<std::string>& changed) const {
        std::unordered_set<std::string> seen(changed.begin(), changed.end());
        std::vector<std::string> stack(changed.begin(), changed.end());
        while (!stack.empty()) {
            const std::string u = stack.back(); stack.pop_back();
            auto it = reverse_.find(u);
            if (it == reverse_.end()) continue;
            for (const std::string& dep : it->second) if (seen.insert(dep).second) stack.push_back(dep);
        }
        std::vector<std::string> out(seen.begin(), seen.end());
        std::sort(out.begin(), out.end());
        return out;
    }

private:
    DependencyGraph(std::vector<TestKey> ids,
                    std::unordered_map<std::string, std::unordered_set<std::string>> rev)
        : identities_(std::move(ids)), reverse_(std::move(rev)) {}

    std::vector<TestKey> identities_;                                             // the universe
    std::unordered_map<std::string, std::unordered_set<std::string>> reverse_;    // dependency -> dependents
};

}  // namespace cdi::cbt
