// history/src/history_store.cpp - HistoryStore implementation (M2, Stage 3 Wave 1).
//
// Deterministic, versioned JSON (core::json - ordered members). Atomic writes (temp file + rename).
// Graceful recovery: a missing or corrupt file loads an EMPTY store, never a crash. Queries/statistics are
// derived from the stored sessions - no source data is duplicated.

#include "history/history_store.h"

#include "core/json.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <utility>

namespace cdi::history {

namespace {

core::json::Value run_to_json(const RunRecord& r) {
    core::json::Value o = core::json::Value::make_object();
    o.set("run_id", core::json::Value::of(r.run_id));
    o.set("source_unit", core::json::Value::of(r.source_unit));
    o.set("function", core::json::Value::of(r.function));
    o.set("name", core::json::Value::of(r.name));
    o.set("status", core::json::Value::of(r.status));
    o.set("passed", core::json::Value::of(r.passed));
    o.set("duration_ms", core::json::Value::of(r.duration_ms));
    o.set("failure_reason", core::json::Value::of(r.failure_reason));
    o.set("build_reused", core::json::Value::of(r.build_reused));
    o.set("timestamp", core::json::Value::of(r.timestamp));
    return o;
}

RunRecord run_from_json(const core::json::Value& o) {
    RunRecord r;
    r.run_id = o.str_at("run_id");
    r.source_unit = o.str_at("source_unit");
    r.function = o.str_at("function");
    r.name = o.str_at("name");
    r.status = o.str_at("status");
    r.passed = o.bool_at("passed");
    r.duration_ms = o.int_at("duration_ms");
    r.failure_reason = o.str_at("failure_reason");
    r.build_reused = o.bool_at("build_reused");
    r.timestamp = o.str_at("timestamp");
    return r;
}

core::json::Value session_to_json(const SessionRecord& s) {
    core::json::Value o = core::json::Value::make_object();
    o.set("session_id", core::json::Value::of(s.session_id));
    o.set("timestamp", core::json::Value::of(s.timestamp));
    o.set("toolchain", core::json::Value::of(s.toolchain));
    o.set("environment", core::json::Value::of(s.environment));
    o.set("build_signature", core::json::Value::of(s.build_signature));
    o.set("duration_ms", core::json::Value::of(s.duration_ms));
    o.set("built", core::json::Value::of(s.built));
    o.set("cancelled", core::json::Value::of(s.cancelled));
    o.set("build_reused", core::json::Value::of(s.build_reused));
    o.set("build_status", core::json::Value::of(s.build_status));
    o.set("overall_result", core::json::Value::of(s.overall_result));
    core::json::Value runs = core::json::Value::make_array();
    for (const RunRecord& r : s.runs) runs.push(run_to_json(r));
    o.set("runs", std::move(runs));
    return o;
}

SessionRecord session_from_json(const core::json::Value& o) {
    SessionRecord s;
    s.session_id = o.str_at("session_id");
    s.timestamp = o.str_at("timestamp");
    s.toolchain = o.str_at("toolchain");
    s.environment = o.str_at("environment");
    s.build_signature = o.str_at("build_signature");
    s.duration_ms = o.int_at("duration_ms");
    s.built = o.bool_at("built");
    s.cancelled = o.bool_at("cancelled");
    s.build_reused = o.bool_at("build_reused");
    s.build_status = o.str_at("build_status");
    s.overall_result = o.str_at("overall_result");
    if (const core::json::Value* runs = o.find("runs"); runs && runs->is_array())
        for (const core::json::Value& r : runs->elems()) s.runs.push_back(run_from_json(r));
    return s;
}

bool identity_match(const RunRecord& r, std::string_view unit, std::string_view fn, std::string_view name) {
    return r.source_unit == unit && r.function == fn && r.name == name;
}

}  // namespace

void HistoryStore::append(SessionRecord record) { sessions_.push_back(std::move(record)); }

const SessionRecord* HistoryStore::latest_session() const noexcept {
    return sessions_.empty() ? nullptr : &sessions_.back();
}

std::vector<SessionRecord> HistoryStore::sessions_for_environment(std::string_view env) const {
    std::vector<SessionRecord> out;
    for (const SessionRecord& s : sessions_) if (s.environment == env) out.push_back(s);
    return out;
}

std::vector<RunRecord> HistoryStore::history_for(std::string_view unit, std::string_view fn,
                                                 std::string_view name) const {
    std::vector<RunRecord> out;
    for (const SessionRecord& s : sessions_)
        for (const RunRecord& r : s.runs)
            if (identity_match(r, unit, fn, name)) out.push_back(r);
    return out;   // sessions are appended in order, so this is oldest-first / most-recent-last
}

std::optional<RunRecord> HistoryStore::latest_execution(std::string_view unit, std::string_view fn,
                                                        std::string_view name) const {
    std::vector<RunRecord> h = history_for(unit, fn, name);
    if (h.empty()) return std::nullopt;
    return h.back();
}

std::optional<RunRecord> HistoryStore::previous_execution(std::string_view unit, std::string_view fn,
                                                          std::string_view name) const {
    std::vector<RunRecord> h = history_for(unit, fn, name);
    if (h.size() < 2) return std::nullopt;
    return h[h.size() - 2];
}

TestRecord HistoryStore::test_record(std::string_view unit, std::string_view fn,
                                     std::string_view name) const {
    TestRecord t;
    t.source_unit = std::string(unit); t.function = std::string(fn); t.name = std::string(name);
    t.history = history_for(unit, fn, name);
    for (const RunRecord& r : t.history) (r.passed ? t.pass_count : t.fail_count)++;
    if (!t.history.empty()) t.last_status = t.history.back().status;
    return t;
}

Statistics HistoryStore::statistics() const {
    Statistics st;
    st.total_runs = sessions_.size();
    long long sum = 0;
    bool first = true;
    for (const SessionRecord& s : sessions_) {
        if (s.overall_result == "cancelled")                                  ++st.cancelled_runs;
        else if (s.overall_result == "failed" || s.overall_result == "build-failed") ++st.failed_runs;
        else                                                                  ++st.successful_runs;  // passed | built
        sum += s.duration_ms;
        if (first || s.duration_ms < st.best_duration_ms)  st.best_duration_ms = s.duration_ms;
        if (first || s.duration_ms > st.worst_duration_ms) st.worst_duration_ms = s.duration_ms;
        first = false;
    }
    if (!sessions_.empty()) {
        st.avg_duration_ms = sum / static_cast<long long>(sessions_.size());
        st.last_run = sessions_.back().session_id;
    }
    return st;
}

core::Status HistoryStore::save(const std::string& path) const {
    core::json::Value root = core::json::Value::make_object();
    root.set("schema_version", core::json::Value::of(kSchemaVersion));
    core::json::Value arr = core::json::Value::make_array();
    for (const SessionRecord& s : sessions_) arr.push(session_to_json(s));
    root.set("sessions", std::move(arr));
    const std::string text = root.dump(2);

    // Atomic write: temp file, then replace. (Never leave a half-written history on crash/power loss.)
    std::error_code ec;
    const std::string tmp = path + ".tmp";
    { std::ofstream f(tmp, std::ios::binary); if (!f) return core::Status::IoError; f << text; }
    std::filesystem::remove(path, ec);                       // Windows rename won't overwrite
    std::filesystem::rename(tmp, path, ec);
    return ec ? core::Status::IoError : core::Status::Ok;
}

HistoryStore HistoryStore::load(const std::string& path, bool* recovered) {
    if (recovered) *recovered = false;
    HistoryStore store;
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return store;    // no history yet -> empty (not a recovery)

    std::ifstream f(path, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    std::string error;
    core::json::Value root = core::json::parse(text, error);
    if (!error.empty() || !root.is_object()) {               // corrupt -> graceful recovery to empty
        if (recovered) *recovered = true;
        return store;
    }
    if (const core::json::Value* arr = root.find("sessions"); arr && arr->is_array())
        for (const core::json::Value& s : arr->elems()) store.sessions_.push_back(session_from_json(s));
    return store;
}

void HistoryStore::prune(std::size_t keep_last) {
    if (sessions_.size() <= keep_last) return;
    sessions_.erase(sessions_.begin(),
                    sessions_.begin() + static_cast<std::ptrdiff_t>(sessions_.size() - keep_last));
}

}  // namespace cdi::history
