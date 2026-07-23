#include "profile/compiler_registry.h"

#include "profile/standard_c_layout.h"
#include "profile/standard_c_profile.h"
#include "profile/tasking_profile.h"
#include "profile/tricore_record_layout.h"

#include <algorithm>

namespace cdi::profile {

void CompilerRegistry::register_profile(std::unique_ptr<CompilerProfile> profile) {
    if (!profile) return;
    const std::string_view id = profile->id();
    // Last-wins on duplicate id (deterministic; enables test overrides).
    for (auto& p : profiles_) {
        if (p->id() == id) { p = std::move(profile); return; }
    }
    profiles_.push_back(std::move(profile));
}

void CompilerRegistry::register_strategy(std::unique_ptr<ILayoutStrategy> strategy) {
    if (!strategy) return;
    const LayoutStrategyId id = strategy->id();
    for (auto& s : strategies_) {
        if (s->id() == id) { s = std::move(strategy); return; }
    }
    strategies_.push_back(std::move(strategy));
}

const CompilerProfile* CompilerRegistry::find_profile(std::string_view id) const noexcept {
    for (const auto& p : profiles_) {
        if (p->id() == id) return p.get();
    }
    return nullptr;
}

const ILayoutStrategy* CompilerRegistry::find_strategy(LayoutStrategyId id) const noexcept {
    for (const auto& s : strategies_) {
        if (s->id() == id) return s.get();
    }
    return nullptr;
}

std::vector<std::string_view> CompilerRegistry::profile_ids() const {
    std::vector<std::string_view> ids;
    ids.reserve(profiles_.size());
    for (const auto& p : profiles_) ids.push_back(p->id());
    std::sort(ids.begin(), ids.end());   // deterministic listing (D1)
    return ids;
}

std::unique_ptr<CompilerRegistry> CompilerRegistry::create_default() {
    auto reg = std::make_unique<CompilerRegistry>();

    // Strategies first (profiles reference them by id).
    reg->register_strategy(std::make_unique<StandardCLayout>());
    reg->register_strategy(std::make_unique<TriCoreRecordLayout>());

    // Profiles. Adding a compiler is exactly this: one more line here + its files.
    // No existing code changes; no switch anywhere branches on compiler name (ADR-001).
    reg->register_profile(std::make_unique<StandardCProfile>());
    reg->register_profile(std::make_unique<TASKINGProfile>());

    return reg;
}

}  // namespace cdi::profile
