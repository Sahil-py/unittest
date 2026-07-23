// history/history_store.h - the append-only history store (M2, Stage 3 Wave 1).
//
// Persists execution history OUTSIDE the Engine, as metadata only (no compiler artifacts, no cache).
// Append-only; queries are read-only; persistence is deterministic, versioned, and recovers gracefully
// from a corrupt file (loads empty rather than failing). History never influences execution.
//
// DEPENDENCIES  history_records.h + core/expected.h + std. (Core-only.)

#pragma once

#include "history/history_records.h"

#include "core/expected.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cdi::history {

class HistoryStore {
public:
    // ---- append (the only mutation besides prune/clear) ----
    void append(SessionRecord record);

    [[nodiscard]] const std::vector<SessionRecord>& sessions() const noexcept { return sessions_; }
    [[nodiscard]] std::size_t size() const noexcept { return sessions_.size(); }
    [[nodiscard]] bool empty() const noexcept { return sessions_.empty(); }

    // ---- queries (read-only) ----
    [[nodiscard]] const SessionRecord* latest_session() const noexcept;
    [[nodiscard]] std::vector<SessionRecord> sessions_for_environment(std::string_view env) const;

    [[nodiscard]] std::vector<RunRecord> history_for(std::string_view unit, std::string_view fn,
                                                     std::string_view name) const;   // most recent last
    [[nodiscard]] std::optional<RunRecord> latest_execution(std::string_view unit, std::string_view fn,
                                                            std::string_view name) const;
    [[nodiscard]] std::optional<RunRecord> previous_execution(std::string_view unit, std::string_view fn,
                                                              std::string_view name) const;
    [[nodiscard]] TestRecord test_record(std::string_view unit, std::string_view fn,
                                         std::string_view name) const;

    [[nodiscard]] Statistics statistics() const;

    // ---- persistence ----
    [[nodiscard]] core::Status save(const std::string& path) const;                 // atomic write
    [[nodiscard]] static HistoryStore load(const std::string& path, bool* recovered = nullptr);  // graceful

    // ---- pruning (keep the most recent N sessions) ----
    void prune(std::size_t keep_last);
    void clear() noexcept { sessions_.clear(); }

private:
    std::vector<SessionRecord> sessions_;
};

}  // namespace cdi::history
