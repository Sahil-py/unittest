// profile/compiler_registry.h - CompilerRegistry + strategy registry.
//
// PURPOSE
//   Let multiple compiler profiles and layout strategies COEXIST and be resolved BY ID -
//   never by a compiler-name switch. Adding a compiler is a registration, not an edit to
//   existing code (ADR-001, ADR-005; the "no switch statements on compiler names" rule).
//
// RESPONSIBILITY
//   Own the registered profiles and strategies; resolve one by id. Nothing else.
//
// DEPENDENCIES  Core, profile/compiler_profile, profile/layout_strategy.
//
// THREAD SAFETY
//   Registration happens once, at startup (single-threaded composition). After that the
//   registry is READ-ONLY and lock-free - which is required, because the layout hot path
//   resolves a strategy frequently. If registration ever needs to be concurrent, that is a
//   separate decision; today it is not, and pretending otherwise would add cost for no gain.
//
// COMPLEXITY  resolve O(profiles) / O(strategies) - both tiny, fixed sets. O(1) in practice.
//
// WHY A REGISTRY AND NOT A FACTORY WITH A SWITCH
//   A switch on compiler name is the exact anti-pattern ADR-001 forbids. The profile NAMES
//   its strategy in data (LayoutStrategyId, sourced from layout_rules.json); the registry
//   RESOLVES it. Zero code branches on "is this TASKING".

#pragma once

#include "profile/compiler_profile.h"
#include "profile/layout_strategy.h"

#include <memory>
#include <string_view>
#include <vector>

namespace cdi::profile {

class CompilerRegistry {
public:
    CompilerRegistry() = default;

    CompilerRegistry(const CompilerRegistry&)            = delete;
    CompilerRegistry& operator=(const CompilerRegistry&) = delete;

    // --- Registration (composition-root only; single-threaded). ---

    // Registers a profile. The registry takes ownership. A duplicate id replaces the prior
    // registration (last wins) - deterministic, and useful for test overrides.
    void register_profile(std::unique_ptr<CompilerProfile> profile);

    // Registers a layout strategy. The registry takes ownership.
    void register_strategy(std::unique_ptr<ILayoutStrategy> strategy);

    // --- Resolution (read-only, hot-path-safe). ---

    // Returns the profile with this id, or nullptr. Never throws.
    [[nodiscard]] const CompilerProfile* find_profile(std::string_view id) const noexcept;

    // Returns the strategy with this id, or nullptr. This is how a profile's
    // layout_strategy_id() becomes a concrete algorithm - a lookup, not a branch.
    [[nodiscard]] const ILayoutStrategy* find_strategy(LayoutStrategyId id) const noexcept;

    // Resolve the strategy a profile selected, in one call. nullptr if unregistered.
    [[nodiscard]] const ILayoutStrategy* strategy_for(const CompilerProfile& p) const noexcept {
        return find_strategy(p.layout_strategy_id());
    }

    // Enumeration, deterministically ordered (by id) for reproducible listings.
    [[nodiscard]] std::vector<std::string_view> profile_ids() const;
    [[nodiscard]] std::size_t profile_count() const noexcept { return profiles_.size(); }
    [[nodiscard]] std::size_t strategy_count() const noexcept { return strategies_.size(); }

    // Builds a registry with the built-in profiles and strategies registered:
    //   profiles   : StandardCProfile, TASKINGProfile
    //   strategies : StandardCLayout, TriCoreRecordLayout
    // This is the composition root for the Profile library.
    [[nodiscard]] static std::unique_ptr<CompilerRegistry> create_default();

private:
    std::vector<std::unique_ptr<CompilerProfile>> profiles_;
    std::vector<std::unique_ptr<ILayoutStrategy>> strategies_;
};

}  // namespace cdi::profile
