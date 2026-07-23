// buildorchestrator/build_trace.h - diagnostics sink (P3 Stage 2, S2.0).
//
// A uniform, optional, greppable trace across the pipeline (mirrors BackendManager::log()). MUTABLE and
// THREAD-CONFINED: one BuildTrace per build/run, never shared across threads. A pure sink - it never
// affects control flow and never throws on append. Move-only (semantically one sink; discourage copies).
//
// S2.0 defines the sink's SHAPE only. Stages S2.1-S2.6 call append(); S2.0 implements no producer behaviour.
//
// DEPENDENCIES  std only (leaf).

#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace cdi::build {

class BuildTrace {
public:
    BuildTrace() = default;
    explicit BuildTrace(bool enabled) : enabled_(enabled) {}

    BuildTrace(const BuildTrace&) = delete;
    BuildTrace& operator=(const BuildTrace&) = delete;
    BuildTrace(BuildTrace&&) = default;
    BuildTrace& operator=(BuildTrace&&) = default;

    void append(std::string_view stage, std::string_view msg) {
        if (!enabled_) return;
        std::string line;
        line.reserve(stage.size() + msg.size() + 3);
        line.append(stage).append(": ").append(msg);
        lines_.push_back(std::move(line));
    }

    [[nodiscard]] const std::vector<std::string>& lines() const noexcept { return lines_; }
    [[nodiscard]] bool enabled() const noexcept { return enabled_; }

private:
    std::vector<std::string> lines_;
    bool                     enabled_ = false;
};

}  // namespace cdi::build
