// productadapter/dependency_adapter.h - the Analysis Adapter (P1 Stage 6).
//
// THE ONLY P1 COMPONENT PERMITTED TO DEPEND ON BOTH PRODUCT AND ENGINE, and it lives OUTSIDE Product.
// It performs TRANSLATION ONLY: it reshapes the engine's EXISTING dependency output - RDL1's DEF/REF
// facts (cdi::testmodel::DependencyFacts, or the `deps` export text), and optionally RDL2's linkage
// plan (cdi::testmodel::LinkagePlan) - into a cdi::product::DependencyFacts value.
//
// IT RUNS NO ANALYSIS. No dependency algorithm, no graph traversal, no proposal generation. It only
// REARRANGES data the engine already produced, and it invents NO facts (malformed/inconsistent engine
// data yields a well-defined error rather than a fabricated result).
//
// Product never references the engine; this adapter is the sole bridge and it OWNS all engine includes.
//
// DEPENDENCIES  Product (DTO + role vocabulary), TestModel (engine dependency output), Core.

#pragma once

#include "product/dependency_facts.h"
#include "product/unit_role.h"

#include "testmodel/dependency_closure.h"   // cdi::testmodel::DependencyFacts, parse_dependency_facts
#include "testmodel/linkage_policy.h"       // cdi::testmodel::LinkagePlan, Linkage

#include "core/expected.h"                  // core::Result / core::Status

#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

namespace cdi::adapter {

// Translate the engine's core dependency facts (RDL1) into the Product DTO. Produces no proposal.
[[nodiscard]] inline core::Result<product::DependencyFacts>
translate(const testmodel::DependencyFacts& ef) {
    // Faithful translation only: reject malformed input rather than invent facts (do not fabricate).
    for (const auto& [sym, tu] : ef.defining_tu)
        if (sym.empty() || tu.empty()) return core::Status::MalformedInput;
    for (const auto& [tu, syms] : ef.referenced) {
        if (tu.empty()) return core::Status::MalformedInput;
        for (const auto& s : syms) if (s.empty()) return core::Status::MalformedInput;
    }

    product::DependencyFacts pf;

    // units: the translation-unit universe as analysis sees it (sorted).
    const std::set<std::string> tus = ef.translation_units();
    pf.units.assign(tus.begin(), tus.end());

    // functions: invert defining_tu (symbol -> unit) into unit -> its functions. defining_tu is sorted
    // by symbol, so each unit's function list comes out sorted (deterministic).
    for (const auto& [sym, tu] : ef.defining_tu)
        pf.functions[tu].push_back(sym);

    // defining_unit and references map across directly.
    pf.defining_unit = ef.defining_tu;
    pf.references    = ef.referenced;

    // reason_edges: a DIRECT join of references + definitions (NOT a traversal / closure). For each
    // (unit, symbol) referenced, if that symbol is defined in a DIFFERENT unit, that is a cross-unit
    // edge. Deterministic: referenced is a sorted map of sorted sets.
    for (const auto& [tu, syms] : ef.referenced)
        for (const auto& s : syms)
            if (auto it = ef.defining_tu.find(s); it != ef.defining_tu.end() && it->second != tu)
                pf.reason_edges.push_back(product::ReasonEdge{tu, s, it->second});

    return pf;   // proposal stays nullopt
}

// Translate + map an engine-computed linkage plan (RDL2) into the DTO's proposal REPRESENTATION. This
// RENAMES the plan's Real/Stubbed decisions into role vocabulary; it does NOT generate the plan (the
// engine's policy did). Every unit the plan mentions must be a known unit - otherwise this errors
// rather than invent one.
[[nodiscard]] inline core::Result<product::DependencyFacts>
translate(const testmodel::DependencyFacts& ef, const testmodel::LinkagePlan& plan) {
    core::Result<product::DependencyFacts> base = translate(ef);
    if (!base) return base.error();
    product::DependencyFacts pf = std::move(base.value());

    const std::set<std::string> known(pf.units.begin(), pf.units.end());
    product::IsolationProposal prop;
    for (const auto& d : plan.decisions) {
        if (d.translation_unit.empty() || known.find(d.translation_unit) == known.end())
            return core::Status::MalformedInput;   // plan references an unknown unit: do not invent
        std::string role;
        if (d.linkage == testmodel::Linkage::Stubbed)
            role = std::string(product::kRoleStubbedDependent);
        else
            role = (d.translation_unit == plan.entry_tu)
                 ? std::string(product::kRoleUUT)        // the entry unit is the UUT
                 : std::string(product::kRoleDontStub);  // other real units: linked, not under test
        prop.unit_roles[d.translation_unit] = std::move(role);
    }
    pf.proposal = std::move(prop);
    return pf;
}

// Convenience: consume the engine's `deps` DEF/REF export text directly (reuses RDL1's parser). This
// is the existing engine export format; nothing new is parsed here.
[[nodiscard]] inline core::Result<product::DependencyFacts>
translate_from_deps(std::string_view deps_tsv) {
    std::istringstream in{std::string(deps_tsv)};
    const testmodel::DependencyFacts ef = testmodel::parse_dependency_facts(in);
    return translate(ef);
}

}  // namespace cdi::adapter
