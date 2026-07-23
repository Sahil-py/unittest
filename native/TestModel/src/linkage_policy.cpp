#include "testmodel/linkage_policy.h"

#include <algorithm>
#include <map>
#include <set>

namespace cdi::testmodel {

bool LinkagePlan::is_real(std::string_view tu) const noexcept {
    return std::find(real_tus.begin(), real_tus.end(), tu) != real_tus.end();
}

namespace {

// Shared tail: given the real set (in its policy-chosen order) plus a reason for each TU, fill in the
// stubbed TUs and the full decision list. Sorted -> deterministic for every policy.
LinkagePlan finish_plan(std::string_view policy_name,
                        std::string_view entry_tu,
                        const DependencyFacts& facts,
                        const std::vector<std::string>& real_ordered,
                        const std::map<std::string, std::string>& reasons) {
    LinkagePlan p;
    p.policy   = std::string(policy_name);
    p.entry_tu = std::string(entry_tu);
    p.real_tus = real_ordered;

    const std::set<std::string> real(real_ordered.begin(), real_ordered.end());
    for (const std::string& tu : facts.translation_units()) {
        const bool is_real = real.count(tu) != 0;
        if (!is_real) p.stubbed_tus.push_back(tu);
        auto r = reasons.find(tu);
        p.decisions.push_back(LinkageDecision{
            tu,
            is_real ? Linkage::Real : Linkage::Stubbed,
            r != reasons.end() ? r->second : std::string("outside the CUT's dependency closure"),
        });
    }
    return p;
}

}  // namespace

LinkagePlan CurrentPolicy::plan(std::string_view entry_tu) const {
    const std::string entry(entry_tu);
    std::map<std::string, std::string> reasons;
    reasons[entry] = "entry TU: contains the CUT";
    for (const std::string& tu : facts_.translation_units()) {
        if (tu != entry) reasons[tu] = "not the entry TU: every external is stubbed";
    }
    return finish_plan(name(), entry_tu, facts_, {entry}, reasons);
}

LinkagePlan DependencyClosurePolicy::plan(std::string_view entry_tu) const {
    const Closure c = DependencyClosureBuilder(facts_).build(entry_tu);

    // Explain each real TU by the first fact that pulled it in. Edges are sorted, so "first" is
    // deterministic; edge form is "<from> -> <symbol> -> <to>".
    std::map<std::string, std::string> reasons;
    reasons[c.translation_units.front()] = "entry TU: contains the CUT";
    for (const std::string& e : c.edges) {
        const auto arrow = e.rfind(" -> ");
        if (arrow == std::string::npos) continue;
        const std::string to = e.substr(arrow + 4);
        if (reasons.count(to)) continue;                  // already explained by an earlier edge
        reasons[to] = "in the CUT's dependency closure, via " + e;
    }
    for (const std::string& tu : facts_.translation_units()) {
        if (!reasons.count(tu)) reasons[tu] = "not reachable from the entry TU: stays stubbed";
    }
    return finish_plan(name(), entry_tu, facts_, c.translation_units, reasons);
}

StubImpact measure_stub_impact(const DependencyFacts& facts, const LinkagePlan& plan) {
    const std::set<std::string> real(plan.real_tus.begin(), plan.real_tus.end());

    std::set<std::string> stubbed, real_fns;
    for (const std::string& tu : plan.real_tus) {
        auto it = facts.referenced.find(tu);
        if (it == facts.referenced.end()) continue;
        for (const std::string& sym : it->second) {
            auto d = facts.defining_tu.find(sym);
            // Defined by a TU we link real -> the call reaches the real implementation.
            // Otherwise (another TU, or no project TU at all) -> a stub intercepts it.
            if (d != facts.defining_tu.end() && real.count(d->second)) real_fns.insert(sym);
            else                                                       stubbed.insert(sym);
        }
    }

    StubImpact impact;
    impact.stubbed_functions = stubbed.size();
    impact.real_functions    = real_fns.size();
    impact.stubbed_symbols.assign(stubbed.begin(), stubbed.end());   // sorted
    return impact;
}

}  // namespace cdi::testmodel
