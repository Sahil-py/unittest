// execution/backend_manager.h - the execution platform manager (M17).
//
// The ONLY thing the engine talks to for execution. Responsible for backend registration,
// discovery, selection (by id or by required capability), and the execution lifecycle (retries,
// cancellation, timeout budget, diagnostics). The rest of the engine never instantiates a backend
// directly - it registers backends here and asks the manager to run.

#pragma once

#include "execution/execution_config.h"
#include "testmodel/execution_backend.h"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace cdi::execution {

class BackendManager {
public:
    // Register a backend plugin. Ownership is shared so get()/select() can hand back a stable pointer.
    void register_backend(std::shared_ptr<testmodel::IExecutionBackend> backend);

    // Enumerate every registered backend with its discovered capabilities/availability/version.
    [[nodiscard]] std::vector<BackendDescriptor> discover() const;

    // Look up a backend by id (nullptr if not registered).
    [[nodiscard]] testmodel::IExecutionBackend* get(std::string_view id) const;

    // First AVAILABLE backend whose capabilities satisfy every required capability (nullptr if none).
    [[nodiscard]] testmodel::IExecutionBackend* select(const testmodel::BackendCapabilities& required) const;

    // Execute a harness on the named backend with retries/cancellation/timeout budget. The manager
    // measures duration, records a diagnostics trail, and returns a structured ExecutionResult. It
    // NEVER regenerates tests - the harness string is the whole payload.
    [[nodiscard]] testmodel::ExecutionResult execute(std::string_view backend_id,
                                                     const std::string& harness,
                                                     const ExecutionConfig& cfg = {},
                                                     CancellationToken* token = nullptr);

    // Ordered diagnostics log of discovery/selection/attempts (cleared at the start of each execute).
    [[nodiscard]] const std::vector<std::string>& log() const noexcept { return log_; }

private:
    std::vector<std::shared_ptr<testmodel::IExecutionBackend>> backends_;
    std::vector<std::string>                                   log_;
};

}  // namespace cdi::execution
