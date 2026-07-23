// execution/execution_config.h - execution platform configuration + discovery types (M17).
//
// These types are pure data. They belong to the execution platform, NOT to the TestModel: a backend
// still only receives a harness string and returns an ExecutionResult (testmodel). Config selects
// WHICH backend and HOW a run is bounded (timeout/retries/cancellation) - never WHAT the tests are.

#pragma once

#include "testmodel/execution_backend.h"

#include <atomic>
#include <string>
#include <vector>

namespace cdi::execution {

// Per-run policy (not backend-specific).
struct ExecutionConfig {
    int         timeout_ms = 0;       // 0 = no timeout
    int         max_retries = 0;      // additional attempts on a TRANSIENT failure
    std::string working_dir;          // scratch dir override (backend default otherwise)
    bool        capture_stderr = true;
};

// Backend-specific configuration, supplied at construction/registration.
struct BackendConfig {
    std::string              compiler_path;   // explicit compiler/toolchain path (else discovered)
    std::vector<std::string> extra_flags;     // extra build flags
    std::string              vcvars_path;      // MSVC only
    std::string              working_dir;      // scratch dir
    int                      per_test_timeout_ms = 3000;  // E3: host per-test deadline (<=0 = none)
};

// A cooperative cancellation flag. Thread-safe; checked at attempt boundaries by the manager.
class CancellationToken {
public:
    void cancel() noexcept { flag_.store(true, std::memory_order_relaxed); }
    [[nodiscard]] bool is_cancelled() const noexcept { return flag_.load(std::memory_order_relaxed); }
private:
    std::atomic<bool> flag_{false};
};

// What discovery reports for one registered backend.
struct BackendDescriptor {
    std::string                    id;
    std::string                    name;
    std::string                    version;
    bool                           available = false;
    testmodel::BackendCapabilities capabilities;
    std::string                    diagnostics;
};

}  // namespace cdi::execution
