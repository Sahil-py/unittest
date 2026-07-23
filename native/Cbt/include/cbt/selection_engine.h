// cbt/selection_engine.h - the pure Change-Based Testing selection function (M3, Stage 3 Wave 1).
//
// Inputs: a DependencyGraph (universe + edges), a ChangeSet, read-only History (M2). Output: a
// SelectionReport (what to run + why). PURE + DETERMINISTIC (sorted output): given the same inputs it
// always yields the same selection. It NEVER builds, NEVER executes, NEVER mutates history, and contains
// NO engine types. The result feeds BuildSession::run_selection - execution stays with BuildSession.
//
// DEPENDENCIES  cbt types + history/history_store.h (read-only) + std.

#pragma once

#include "cbt/change_set.h"
#include "cbt/dependency_graph.h"
#include "cbt/selection.h"

#include "history/history_store.h"

#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace cdi::cbt {

// ---- ChangeDetector: derive a ChangeSet from METADATA ONLY (signature/data summaries + explicit units).
[[nodiscard]] inline ChangeSet analyze_changes(std::string_view current_sig, std::string_view previous_sig,
                                               std::string_view current_data, std::string_view previous_data,
                                               std::vector<std::string> changed_units = {}) {
    ChangeSet cs;
    cs.changed_units = std::move(changed_units);
    cs.code_changed = !previous_sig.empty() && current_sig != previous_sig;
    cs.data_changed = !previous_data.empty() && current_data != previous_data;
    return cs;
}

namespace detail {

// Select the reasons contributed by ONE strategy (no dedup/sort yet - that happens in create_selection).
[[nodiscard]] inline std::vector<SelectionReason>
select_for_strategy(const DependencyGraph& graph, const ChangeSet& changes,
                    const history::HistoryStore& history, Strategy strategy) {
    std::vector<SelectionReason> out;
    const char* name = to_string(strategy);
    auto emit = [&](const TestKey& k, std::string detail, std::vector<std::string> chain = {}) {
        out.push_back(SelectionReason{k, name, std::move(detail), std::move(chain)});
    };

    switch (strategy) {
        case Strategy::RunAll:
            for (const TestKey& k : graph.identities()) emit(k, "run-all");
            break;
        case Strategy::RunChanged:
        case Strategy::RunBySourceUnit:
            for (const TestKey& k : graph.identities_in(changes.changed_units))
                emit(k, "in changed unit " + k.source_unit);
            break;
        case Strategy::RunImpacted: {
            const std::vector<std::string> impacted = graph.impacted_units(changes.changed_units);
            for (const TestKey& k : graph.identities_in(impacted))
                emit(k, "impacted by change", changes.changed_units);
            break;
        }
        case Strategy::RunFailedLastTime:
            for (const TestKey& k : graph.identities()) {
                auto last = history.latest_execution(k.source_unit, k.function, k.name);
                if (last.has_value() && !last->passed) emit(k, "failed last run (" + last->status + ")");
            }
            break;
        case Strategy::RunNeverExecuted:
            for (const TestKey& k : graph.identities())
                if (history.history_for(k.source_unit, k.function, k.name).empty()) emit(k, "never executed");
            break;
        case Strategy::RunByIdentity: {
            std::set<TestKey> universe(graph.identities().begin(), graph.identities().end());
            for (const TestKey& k : changes.changed_identities)
                if (universe.count(k)) emit(k, "explicitly selected");
            break;
        }
        case Strategy::RunByFunction:
            for (const TestKey& k : graph.identities())
                for (const auto& [unit, fn] : changes.changed_functions)
                    if (k.source_unit == unit && k.function == fn) { emit(k, "in changed function " + fn); break; }
            break;
        case Strategy::RunCustom:   // predicate-based: use create_selection_custom() instead
            break;
    }
    return out;
}

[[nodiscard]] inline std::vector<TestKey> sorted_unique_universe(const DependencyGraph& graph) {
    std::vector<TestKey> u = graph.identities();
    std::sort(u.begin(), u.end());
    u.erase(std::unique(u.begin(), u.end()), u.end());
    return u;
}

[[nodiscard]] inline SelectionReport assemble(const DependencyGraph& graph,
                                              const std::vector<SelectionReason>& raw,
                                              std::string strategy_used, std::string policy_used) {
    SelectionReport rep;
    rep.strategy_used = std::move(strategy_used);
    rep.policy_used   = std::move(policy_used);

    std::map<TestKey, SelectionReason> first;   // ordered => deterministic; first reason per key wins
    for (const SelectionReason& r : raw) first.emplace(r.key, r);
    for (const auto& [k, r] : first) { rep.selection.selected.push_back(k); rep.reasons.push_back(r); }

    std::set<TestKey> sel(rep.selection.selected.begin(), rep.selection.selected.end());
    for (const TestKey& k : sorted_unique_universe(graph))
        if (!sel.count(k)) rep.selection.skipped.push_back(k);
    return rep;
}

}  // namespace detail

// ---- CreateSelection: apply one or more strategies (composed by UNION).
[[nodiscard]] inline SelectionReport
create_selection(const DependencyGraph& graph, const ChangeSet& changes,
                 const history::HistoryStore& history, const std::vector<Strategy>& strategies) {
    std::vector<SelectionReason> raw;
    std::string used;
    for (Strategy s : strategies) {
        std::vector<SelectionReason> r = detail::select_for_strategy(graph, changes, history, s);
        raw.insert(raw.end(), r.begin(), r.end());
        used += (used.empty() ? "" : "+") + std::string(to_string(s));
    }
    return detail::assemble(graph, raw, used, "");
}

[[nodiscard]] inline SelectionReport
create_selection(const DependencyGraph& graph, const ChangeSet& changes,
                 const history::HistoryStore& history, Strategy strategy) {
    return create_selection(graph, changes, history, std::vector<Strategy>{strategy});
}

// RunCustom: a caller-supplied predicate over the universe. Pure.
[[nodiscard]] inline SelectionReport
create_selection_custom(const DependencyGraph& graph,
                        const std::function<bool(const TestKey&)>& predicate) {
    std::vector<SelectionReason> raw;
    for (const TestKey& k : graph.identities())
        if (predicate(k)) raw.push_back(SelectionReason{k, "RunCustom", "custom predicate", {}});
    return detail::assemble(graph, raw, "RunCustom", "");
}

// ---- Policies: configure which strategies (and always-run sets) combine.
[[nodiscard]] inline SelectionReport
create_selection_policy(const DependencyGraph& graph, const ChangeSet& changes,
                        const history::HistoryStore& history, Policy policy,
                        const std::vector<std::string>& smoke_units = {},
                        const std::vector<std::string>& critical_units = {}) {
    std::vector<Strategy> strategies;
    std::vector<std::string> always;
    switch (policy) {
        case Policy::Conservative:      strategies = {Strategy::RunAll}; break;
        case Policy::Aggressive:        strategies = {Strategy::RunChanged}; break;
        case Policy::Balanced:
            strategies = {Strategy::RunImpacted, Strategy::RunFailedLastTime, Strategy::RunNeverExecuted}; break;
        case Policy::AlwaysRunSmoke:
            strategies = {Strategy::RunImpacted, Strategy::RunFailedLastTime, Strategy::RunNeverExecuted};
            always = smoke_units; break;
        case Policy::AlwaysRunCritical:
            strategies = {Strategy::RunImpacted, Strategy::RunFailedLastTime, Strategy::RunNeverExecuted};
            always = critical_units; break;
    }

    std::vector<SelectionReason> raw;
    for (Strategy s : strategies) {
        std::vector<SelectionReason> r = detail::select_for_strategy(graph, changes, history, s);
        raw.insert(raw.end(), r.begin(), r.end());
    }
    for (const TestKey& k : graph.identities_in(always))
        raw.push_back(SelectionReason{k, to_string(policy), "always-run unit " + k.source_unit, {}});

    return detail::assemble(graph, raw, "", to_string(policy));
}

// ---- Preview (selection only) and Explain (full reasons) - views over create_selection.
[[nodiscard]] inline TestSelection
preview_selection(const DependencyGraph& graph, const ChangeSet& changes,
                  const history::HistoryStore& history, const std::vector<Strategy>& strategies) {
    return create_selection(graph, changes, history, strategies).selection;
}

[[nodiscard]] inline SelectionReport
explain_selection(const DependencyGraph& graph, const ChangeSet& changes,
                  const history::HistoryStore& history, const std::vector<Strategy>& strategies) {
    return create_selection(graph, changes, history, strategies);
}

}  // namespace cdi::cbt
