// product/dependency_facts.h - the Product-owned DependencyFacts DTO (P1 Stage 3).
//
// WHAT THIS IS
//   A PLAIN-DATA, PRODUCT-OWNED, TRANSIENT representation of the dependency information an analysis
//   would produce for an environment. It is DERIVED data. Per the architecture it is:
//     - NEVER persisted (there is no serializer for it, and it is not written with the environment),
//     - NEVER part of TestEnvironment,
//     - NEVER part of dirty tracking,
//     - NEVER serialized.
//
// THIS STAGE INTRODUCES THE TYPE ONLY.
//   There is NO computation here: no analysis, no graph traversal, no proposal generation, no
//   population. A LATER, OUT-OF-PRODUCT Analysis Adapter fills this in from engine facts and hands it
//   to the product layer AS DATA; Product never calls the engine. The DTO exists precisely so the
//   Product<->Engine boundary can be DATA rather than a Product->Engine call (P1 Technical Design 8).
//
// OWNERSHIP
//   Product owns this TYPE. The Adapter (a later stage, outside Product) owns PRODUCING values of it.
//   Consumers in Product (the Dependency View and fact-aware validation, both later stages) will READ
//   it. This stage neither produces nor consumes it.
//
// WHY PRODUCT-OWNED (not reused from the engine)
//   The engine has cdi::testmodel::DependencyFacts, but (a) it lives in an ENGINE module Product must
//   never reference, and (b) it omits functions / reason_edges / proposal. So Product defines its own
//   DTO of plain std types (P1 Implementation Survey 5).
//
// LIFETIME
//   Transient. Created on demand (later), read, then discarded. It has value semantics and no tie to
//   any TestEnvironment or EnvironmentSession.
//
// DEPENDENCIES  Standard library only. Deliberately does NOT include the model or the role/state
//   domains - the DTO carries plain strings, keeping it fully decoupled and analysis-free.

#pragma once

#include <compare>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace cdi::product {

// A cross-unit dependency edge for "reason for dependency": <from_unit> calls <symbol>, which is
// defined in <to_unit>. Representation only.
struct ReasonEdge {
    std::string from_unit;
    std::string symbol;
    std::string to_unit;

    bool operator==(const ReasonEdge&) const = default;
};

// Identifies a function for the proposal's per-function map: (unit_path, function). Ordered so it can
// serve as a std::map key with deterministic iteration.
struct FunctionRef {
    std::string unit_path;
    std::string function;

    auto operator<=>(const FunctionRef&) const = default;   // synthesizes <, ==, ... for map keys
};

// The advisory isolation proposal an analysis would suggest. REPRESENTATION ONLY: this stage neither
// generates nor consumes it. Values are plain role/state strings (the producer supplies valid ones).
struct IsolationProposal {
    std::map<std::string, std::string> unit_roles;        // unit_path -> proposed role
    std::map<FunctionRef, std::string> function_states;   // (unit,function) -> proposed state

    bool operator==(const IsolationProposal&) const = default;
};

// The dependency facts for one environment. Derived, transient, plain data. Ordered containers
// (std::map / std::set) give deterministic iteration; vectors preserve producer order.
struct DependencyFacts {
    std::vector<std::string> units;                              // the translation-unit universe
    std::map<std::string, std::vector<std::string>> functions;   // unit -> functions it defines
    std::map<std::string, std::string> defining_unit;            // symbol -> its defining unit
    std::map<std::string, std::set<std::string>> references;     // unit -> symbols it references
    std::vector<ReasonEdge> reason_edges;                        // cross-unit "reason" edges
    std::optional<IsolationProposal> proposal;                   // advisory; representation only

    // Trivial state inspection (NOT analysis, NOT traversal): true when no facts are present.
    [[nodiscard]] bool empty() const noexcept {
        return units.empty() && functions.empty() && defining_unit.empty()
            && references.empty() && reason_edges.empty() && !proposal.has_value();
    }

    bool operator==(const DependencyFacts&) const = default;
};

}  // namespace cdi::product
