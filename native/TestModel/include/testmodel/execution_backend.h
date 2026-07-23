// testmodel/execution_backend.h - the pluggable execution seam (M10b).
//
// PURPOSE
//   Decouple "run a generated harness" from HOW it is built and executed, so the rest of the
//   engine (M11 oracle record/replay, M13 coverage collection, M14 ATG feedback) is
//   backend-independent. Host (MSVC) now; GCC / native-TASKING / target / simulator later, with
//   no change above this interface.
//
// DEPENDENCIES  Standard library only.

#pragma once

#include <cstdint>
#include <string>

namespace cdi::testmodel {

// Structured outcome of one execution attempt. See docs/ExecutionBackendContract.md.
enum class ExecStatus : std::uint8_t {
    Ok, BuildFailure, ExecutionFailure, Crash, Timeout, Unavailable, InvalidConfiguration
};
[[nodiscard]] const char* to_string(ExecStatus s) noexcept;

// What a backend can do. The engine DISCOVERS these instead of branching on backend type.
struct BackendCapabilities {
    bool build = false;      // can compile the harness
    bool execute = false;    // can run a built harness on this host and capture output
    bool oracle = false;     // trusted to produce oracle verdicts on this platform
    bool coverage = false;   // the plain-C coverage probes survive its build
};

struct ExecutionResult {
    bool        available = false;   // the backend could run at all (toolchain present)
    bool        compiled = false;
    bool        ran = false;
    int         exit_code = -1;
    int         total_tests = 0;     // parsed from "CDI_TESTS total=N passed=M"
    int         passed_tests = 0;
    std::string stdout_text;
    std::string compile_log;
    // M17 additive (all default so existing readers are unaffected):
    ExecStatus  status = ExecStatus::Ok;
    std::string stderr_text;
    std::string error_detail;    // human-readable reason when status != Ok
    std::string backend_id;      // which backend produced this result
    bool        cancelled = false;
    long long   duration_ms = 0; // wall time the manager measured
};

// A backend compiles a single-file harness and runs it, returning results. It knows NOTHING above
// this seam (no Strategy/Oracle/Reporting/Coverage-calc/Parser/Semantic) - only a harness string in,
// an ExecutionResult out. The discovery methods below are additive with defaults so pre-existing
// backends compile unchanged.
class IExecutionBackend {
public:
    virtual ~IExecutionBackend() = default;
    [[nodiscard]] virtual std::string id() const = 0;     // "host-msvc", "gcc", "tasking-ctc", ...
    [[nodiscard]] virtual bool available() const = 0;      // toolchain reachable NOW
    [[nodiscard]] virtual ExecutionResult run(const std::string& harness_source) = 0;

    // Discovery (default implementations; concrete backends override):
    [[nodiscard]] virtual std::string name() const { return id(); }
    [[nodiscard]] virtual std::string version() const { return {}; }
    [[nodiscard]] virtual BackendCapabilities capabilities() const { return {true, true, false, false}; }
    [[nodiscard]] virtual std::string diagnostics() const { return available() ? std::string{} : "backend unavailable"; }
};

// Parse the harness's "CDI_TESTS total=N passed=M" summary into an ExecutionResult (shared by
// all backends so the reporting contract is uniform).
void parse_test_summary(const std::string& stdout_text, ExecutionResult& out);

}  // namespace cdi::testmodel
