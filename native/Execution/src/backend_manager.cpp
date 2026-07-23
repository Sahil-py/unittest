#include "execution/backend_manager.h"

#include <chrono>

namespace cdi::execution {

using testmodel::ExecutionResult;
using testmodel::ExecStatus;
using testmodel::BackendCapabilities;
using testmodel::IExecutionBackend;

namespace {
bool covers(const BackendCapabilities& have, const BackendCapabilities& need) {
    return (!need.build    || have.build) && (!need.execute  || have.execute) &&
           (!need.oracle   || have.oracle) && (!need.coverage || have.coverage);
}
bool transient(ExecStatus s) {
    return s == ExecStatus::ExecutionFailure || s == ExecStatus::Crash || s == ExecStatus::Timeout;
}
}  // namespace

void BackendManager::register_backend(std::shared_ptr<IExecutionBackend> backend) {
    if (backend) backends_.push_back(std::move(backend));
}

std::vector<BackendDescriptor> BackendManager::discover() const {
    std::vector<BackendDescriptor> out;
    for (const auto& b : backends_)
        out.push_back(BackendDescriptor{b->id(), b->name(), b->version(), b->available(),
                                        b->capabilities(), b->diagnostics()});
    return out;
}

IExecutionBackend* BackendManager::get(std::string_view id) const {
    for (const auto& b : backends_) if (b->id() == id) return b.get();
    return nullptr;
}

IExecutionBackend* BackendManager::select(const BackendCapabilities& required) const {
    for (const auto& b : backends_)
        if (b->available() && covers(b->capabilities(), required)) return b.get();
    return nullptr;
}

ExecutionResult BackendManager::execute(std::string_view backend_id, const std::string& harness,
                                        const ExecutionConfig& cfg, CancellationToken* token) {
    log_.clear();
    IExecutionBackend* backend = get(backend_id);
    if (!backend) {
        ExecutionResult r; r.status = ExecStatus::Unavailable; r.backend_id = std::string(backend_id);
        r.error_detail = "no backend registered with id '" + std::string(backend_id) + "'";
        log_.push_back("select: " + r.error_detail);
        return r;
    }
    log_.push_back("select: " + backend->id() + " (available=" + (backend->available() ? "yes" : "no") + ")");

    ExecutionResult r;
    const int attempts = (cfg.max_retries < 0 ? 0 : cfg.max_retries) + 1;
    for (int attempt = 1; attempt <= attempts; ++attempt) {
        if (token && token->is_cancelled()) {
            r.cancelled = true; r.ran = false; r.backend_id = backend->id();
            r.status = ExecStatus::ExecutionFailure; r.error_detail = "cancelled before attempt " + std::to_string(attempt);
            log_.push_back("cancelled before attempt " + std::to_string(attempt));
            return r;
        }
        const auto t0 = std::chrono::steady_clock::now();
        r = backend->run(harness);
        const auto t1 = std::chrono::steady_clock::now();
        r.duration_ms = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();
        r.backend_id = backend->id();

        // Post-hoc timeout budget (preemptive kill is a documented future increment).
        if (cfg.timeout_ms > 0 && r.duration_ms > cfg.timeout_ms) {
            r.status = ExecStatus::Timeout;
            r.error_detail = "attempt exceeded timeout budget (" + std::to_string(r.duration_ms) +
                             "ms > " + std::to_string(cfg.timeout_ms) + "ms)";
        }
        log_.push_back("attempt " + std::to_string(attempt) + "/" + std::to_string(attempts) + ": status=" +
                       testmodel::to_string(r.status) + " ran=" + (r.ran ? "yes" : "no") +
                       " duration=" + std::to_string(r.duration_ms) + "ms");

        if (r.ran && r.status == ExecStatus::Ok) break;   // success
        if (!transient(r.status)) break;                  // build/unavailable/config: retry is futile
    }
    return r;
}

}  // namespace cdi::execution
