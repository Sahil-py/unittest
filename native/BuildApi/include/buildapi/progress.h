// buildapi/progress.h - Product-safe progress reporting (M1, Stage 3 Wave 1).
//
// A progress callback fired through the build/run lifecycle. Events carry ONLY Product-safe types (strings,
// ints, an api-owned phase enum) - never engine internals. `Phase` is a lifecycle vocabulary, NOT a test
// status (statuses reuse ExecStatus text - see session_report.h).
//
// DEPENDENCIES  std only (Product-safe).

#pragma once

#include <functional>
#include <string>

namespace cdi::api {

struct ProgressEvent {
    enum class Phase {
        BuildStarted, BuildCompleted, BuildFailed,
        ExecutionStarted, TestStarted, TestFinished, ExecutionCompleted
    };

    Phase       phase = Phase::BuildStarted;
    std::string source_unit;   // Test* phases
    std::string function;      // Test* phases
    std::string name;          // Test* phases
    int         index = 0;     // 1-based test position within the run (Test* phases)
    int         total = 0;     // total tests in the run
    std::string status;        // TestFinished: ExecStatus text
    std::string message;       // build-phase detail / failure summary
};

using ProgressCallback = std::function<void(const ProgressEvent&)>;

[[nodiscard]] inline const char* to_string(ProgressEvent::Phase p) noexcept {
    switch (p) {
        case ProgressEvent::Phase::BuildStarted:       return "build-started";
        case ProgressEvent::Phase::BuildCompleted:     return "build-completed";
        case ProgressEvent::Phase::BuildFailed:        return "build-failed";
        case ProgressEvent::Phase::ExecutionStarted:   return "execution-started";
        case ProgressEvent::Phase::TestStarted:        return "test-started";
        case ProgressEvent::Phase::TestFinished:       return "test-finished";
        case ProgressEvent::Phase::ExecutionCompleted: return "execution-completed";
    }
    return "build-started";
}

}  // namespace cdi::api
