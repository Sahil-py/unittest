#include "product/dependency_view.h"

#include "product/unit_role.h"       // kRoleStubbedDependent - for effective-state projection
#include "product/stub_decision.h"   // kStateReal / kStateStubbed

#include <map>
#include <set>
#include <string>
#include <utility>

namespace cdi::product {
namespace {

// Effective stub state for a function = an explicit override if one exists, else the unit-role
// default. This is a read-only PROJECTION OF INTENT (role + override) - not analysis, not a proposal,
// and not an automatically-created decision. `overridden` reports whether an explicit override drove
// the result. Default mapping (Technical Design 6.4): StubbedDependent -> stubbed; UUT / DontStub /
// anything else -> real.
std::string effective_state(std::string_view role,
                            const FunctionRef& key,
                            const std::map<FunctionRef, std::string>& overrides,
                            bool& overridden) {
    if (auto it = overrides.find(key); it != overrides.end()) {
        overridden = true;
        return it->second;
    }
    overridden = false;
    return (role == kRoleStubbedDependent) ? std::string(kStateStubbed) : std::string(kStateReal);
}

}  // namespace

DependencyView build_dependency_view(const TestEnvironment& env, const DependencyFacts& facts) {
    DependencyView view;

    // Index the environment's explicit overrides by (unit, function).
    std::map<FunctionRef, std::string> overrides;
    for (const auto& sd : env.stub_decisions)
        overrides[FunctionRef{sd.unit_path, sd.function}] = sd.state;

    // One node per ENVIRONMENT unit, in environment (user-intent) order.
    for (const auto& u : env.units) {
        UnitNode un;
        un.path = u.path;
        un.role = u.role;

        // Functions of this unit come from the facts (producer order preserved).
        if (auto it = facts.functions.find(u.path); it != facts.functions.end()) {
            for (const auto& fn : it->second) {
                FunctionNode f;
                f.name = fn;
                f.effective_state = effective_state(u.role, FunctionRef{u.path, fn}, overrides, f.overridden);
                un.functions.push_back(std::move(f));
            }
        }

        // Reason-for-dependency: the cross-unit edges that land on this unit.
        for (const auto& e : facts.reason_edges)
            if (e.to_unit == u.path) un.reasons.push_back(e);

        view.units.push_back(std::move(un));
    }

    // Prototype-only ("stubbed subprograms"): symbols referenced by some unit but defined by none.
    // Sorted + de-duplicated for deterministic output.
    std::set<std::string> proto;
    for (const auto& [unit, symbols] : facts.references)
        for (const auto& s : symbols)
            if (facts.defining_unit.find(s) == facts.defining_unit.end())
                proto.insert(s);
    view.prototype_only.assign(proto.begin(), proto.end());

    return view;
}

}  // namespace cdi::product
