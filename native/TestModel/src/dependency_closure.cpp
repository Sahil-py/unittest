#include "testmodel/dependency_closure.h"

#include <algorithm>
#include <deque>
#include <istream>
#include <sstream>

namespace cdi::testmodel {

DependencyFacts parse_dependency_facts(std::istream& in) {
    DependencyFacts f;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::string kind, tu, sym;
        std::istringstream ls(line);
        if (!std::getline(ls, kind, '\t')) continue;
        if (!std::getline(ls, tu, '\t')) continue;
        if (!std::getline(ls, sym, '\t')) continue;
        if (sym.empty() || tu.empty()) continue;
        if (kind == "DEF")      f.defining_tu.emplace(sym, tu);   // first definition wins (deterministic)
        else if (kind == "REF") f.referenced[tu].insert(sym);
    }
    return f;
}

std::set<std::string> DependencyFacts::translation_units() const {
    std::set<std::string> tus;
    for (const auto& [symbol, tu] : defining_tu) tus.insert(tu);
    for (const auto& [tu, symbols] : referenced)  tus.insert(tu);
    return tus;
}

Closure DependencyClosureBuilder::build(std::string_view entry_tu) const {
    Closure c;
    const std::string entry(entry_tu);

    std::set<std::string> visited;                 // cycle-safety + no duplicate traversal
    std::set<std::string> unresolved;
    std::deque<std::string> queue;

    visited.insert(entry);
    c.translation_units.push_back(entry);          // [0] is always the entry TU
    queue.push_back(entry);

    while (!queue.empty()) {
        const std::string tu = queue.front();
        queue.pop_front();

        auto it = facts_.referenced.find(tu);
        if (it == facts_.referenced.end()) continue;

        // std::set iterates in sorted order -> deterministic edge traversal.
        for (const std::string& sym : it->second) {
            auto d = facts_.defining_tu.find(sym);
            if (d == facts_.defining_tu.end()) {
                unresolved.insert(sym);            // no project TU defines it -> stays a stub
                continue;
            }
            const std::string& target = d->second;
            if (target == tu) continue;            // defined here after all - not a cross-TU edge
            c.edges.push_back(tu + " -> " + sym + " -> " + target);
            if (visited.insert(target).second) {   // first time: expand exactly once
                c.translation_units.push_back(target);
                queue.push_back(target);
            }
        }
    }

    c.unresolved_symbols.assign(unresolved.begin(), unresolved.end());   // sorted
    std::sort(c.edges.begin(), c.edges.end());
    c.edges.erase(std::unique(c.edges.begin(), c.edges.end()), c.edges.end());
    return c;
}

}  // namespace cdi::testmodel
