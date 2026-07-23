// testmodel/dependency_closure.h - RDL1: compute the minimal transitive implementation closure of a
// translation unit from EXPORTED ANALYSIS FACTS.
//
// WHY (ADR-026, MEASURED): a fixture's constructor calls kernel functions defined in OTHER
// translation units. Stubbing those leaves the constructed object partially initialised (e.g.
// xEventGroupCreate calls vListInitialise from list.c; stubbed -> the object's list is garbage ->
// vEventGroupDelete loops forever). The fix is to link the CUT's IMPLEMENTATION CLOSURE for real and
// keep stubbing everything outside it.
//
// THIS COMPONENT LIVES OUTSIDE THE ENGINE. The engine exports facts only (`EngineCli deps`):
//     DEF <tu> <symbol>   - <tu> defines <symbol>            (symbol -> defining TU)
//     REF <tu> <symbol>   - <tu> references <symbol> but does not define it
// No linkage policy, no closure, and no domain knowledge lives in the engine. Nothing here is
// specific to FreeRTOS (or to C): the algorithm is a reachability fixpoint over symbol facts.
//
// DEPENDENCIES  Standard library only.

#pragma once

#include <iosfwd>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace cdi::testmodel {

// The exported per-TU analysis facts.
struct DependencyFacts {
    std::map<std::string, std::string>           defining_tu;  // symbol -> the TU that defines it
    std::map<std::string, std::set<std::string>> referenced;    // TU -> symbols it references externally

    [[nodiscard]] bool empty() const noexcept { return defining_tu.empty() && referenced.empty(); }

    // Every TU the facts mention, sorted. This is the project's TU universe as ANALYSIS SEES IT -
    // there is no separate list to hardcode or keep in sync.
    [[nodiscard]] std::set<std::string> translation_units() const;
};

// Parse the `EngineCli deps` TSV (DEF/REF lines). Unknown lines are ignored.
[[nodiscard]] DependencyFacts parse_dependency_facts(std::istream& in);

// The computed closure for one entry translation unit.
struct Closure {
    // The minimal set of TUs whose implementations must be real, in deterministic order.
    // translation_units[0] is always the entry TU itself.
    std::vector<std::string> translation_units;
    // Referenced symbols that NO project TU defines: these stay stubbed (outside the closure).
    std::vector<std::string> unresolved_symbols;
    // Cross-TU edges actually traversed, "<from> -> <symbol> -> <to>", for explainability.
    std::vector<std::string> edges;

    [[nodiscard]] std::size_t size() const noexcept { return translation_units.size(); }
};

// Builds the minimal transitive implementation closure from exported facts.
//   * transitive  - follows cross-TU edges to a fixpoint
//   * minimal     - only TUs actually reachable from the entry TU are included
//   * deterministic - BFS with sorted edges; identical facts give an identical ordered closure
//   * cycle-safe  - a visited set; mutually recursive TUs terminate
//   * no duplicate traversal - each TU is expanded exactly once
class DependencyClosureBuilder {
public:
    explicit DependencyClosureBuilder(const DependencyFacts& facts) : facts_(facts) {}

    [[nodiscard]] Closure build(std::string_view entry_tu) const;

private:
    const DependencyFacts& facts_;
};

}  // namespace cdi::testmodel
