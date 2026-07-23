// testmodel/linkage_policy.h - RDL2: which translation units are linked REAL, and which are STUBBED.
//
// WHY. ADR-026 measured that stubbing a fixture's cross-TU constructor dependencies leaves the
// constructed object partially initialised. RDL1 measured that the dependency closure that would fix
// it is ~70% of the FreeRTOS corpus - so "link the closure" is a product trade-off (isolation vs
// executability), not an obvious win. This header makes the choice an explicit, comparable POLICY so
// the trade-off can be MEASURED before anything changes.
//
// SCOPE. A policy decides exactly one thing: real TUs vs stubbed TUs. It does not generate code, pick
// fixtures, choose oracles, or know about FreeRTOS. Stub *function* counts are derived from a plan
// plus the facts by the reporting layer, not decided here.
//
// DEFAULT BEHAVIOUR IS UNCHANGED. Nothing in Generation consumes this yet. CurrentPolicy is a
// description of what the generator already does; DependencyClosurePolicy is ANALYSIS-ONLY
// (affects_build() == false) and exists to be compared against it.
//
// DEPENDENCIES  Standard library + dependency_closure.h (facts). Outside the Engine.

#pragma once

#include "testmodel/dependency_closure.h"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace cdi::testmodel {

enum class Linkage {
    Real,      // the TU's own implementation is compiled into the harness
    Stubbed,   // the TU's functions are replaced by generated stubs
};

// One decision, with the reason that produced it. The reason is derived from facts (e.g. the edge
// that pulled a TU in), never from a hardcoded module list - it is what makes a plan reviewable.
struct LinkageDecision {
    std::string translation_unit;
    Linkage     linkage = Linkage::Stubbed;
    std::string reason;
};

struct LinkagePlan {
    std::string              policy;         // name of the policy that produced this plan
    std::string              entry_tu;       // the TU containing the CUT
    std::vector<std::string> real_tus;       // deterministic order; real_tus[0] == entry_tu
    std::vector<std::string> stubbed_tus;    // deterministic order (sorted)
    std::vector<LinkageDecision> decisions;  // every TU in the project, sorted by TU name

    [[nodiscard]] bool is_real(std::string_view tu) const noexcept;
};

// A linkage policy. Decides real vs stubbed TUs. Nothing else.
class ILinkagePolicy {
public:
    virtual ~ILinkagePolicy() = default;

    [[nodiscard]] virtual std::string_view name() const noexcept = 0;

    // False => analysis-only: this policy MUST NOT influence a build. Enforced by the fact that no
    // build path consumes ILinkagePolicy yet; kept in the type so a future integration must decide
    // explicitly rather than by accident.
    [[nodiscard]] virtual bool affects_build() const noexcept = 0;

    [[nodiscard]] virtual LinkagePlan plan(std::string_view entry_tu) const = 0;
};

// Today's behaviour, stated as a policy: the CUT's own TU is real, every other TU is stubbed.
// MEASURED equivalence to the generator is asserted by the RDL2 byte-identity regression, not here.
class CurrentPolicy final : public ILinkagePolicy {
public:
    explicit CurrentPolicy(const DependencyFacts& facts) : facts_(facts) {}

    [[nodiscard]] std::string_view name() const noexcept override { return "CurrentPolicy"; }
    [[nodiscard]] bool affects_build() const noexcept override { return true; }   // describes the real build
    [[nodiscard]] LinkagePlan plan(std::string_view entry_tu) const override;

private:
    const DependencyFacts& facts_;
};

// ANALYSIS ONLY. The CUT's transitive implementation closure (RDL1) is real; everything outside it is
// stubbed. Never consulted by a build.
class DependencyClosurePolicy final : public ILinkagePolicy {
public:
    explicit DependencyClosurePolicy(const DependencyFacts& facts) : facts_(facts) {}

    [[nodiscard]] std::string_view name() const noexcept override { return "DependencyClosurePolicy"; }
    [[nodiscard]] bool affects_build() const noexcept override { return false; }  // dry-run only
    [[nodiscard]] LinkagePlan plan(std::string_view entry_tu) const override;

private:
    const DependencyFacts& facts_;
};

// ---------------------------------------------------------------------------------------------
// Reporting layer - derives the stub-interception impact of a plan from the facts. Measurement, not
// policy: a policy decides TUs, this counts the functions that follow from that decision.

struct StubImpact {
    std::size_t stubbed_functions = 0;   // functions the harness would stub under this plan
    std::size_t real_functions    = 0;   // functions linked real (defined by a real TU, referenced)
    // Symbols referenced by some real TU that no real TU defines -> still stubbed. Sorted.
    std::vector<std::string> stubbed_symbols;
};

// Which functions a plan leaves stubbed: every symbol referenced by any REAL TU that is not defined
// by a REAL TU. (Symbols defined by a real TU need no stub; symbols no project TU defines - e.g. host
// OS APIs - are always stubbed under every policy.)
[[nodiscard]] StubImpact measure_stub_impact(const DependencyFacts& facts, const LinkagePlan& plan);

}  // namespace cdi::testmodel
