//==============================================================================
// A deliberately tiny test harness.
//
// WHY NOT Catch2 / GoogleTest?
//   Not "never" - "not yet". At M0 the value of a test framework is near zero (we have
//   one test) while its cost is real: a dependency to vendor, pin, and carry through
//   MSVC toolset upgrades for ten years (NativeEngineReview 12, risk #6).
//
//   This harness is ~50 lines and has ONE job: make the M0 gate executable. Swapping it
//   for Catch2 later is a mechanical change to the TEST files, not to the engine - which
//   is exactly why deferring the decision costs nothing.
//
//   The moment we want parameterised tests, fixtures, or rich failure diffs, we switch.
//   That day has not arrived.
//
// Deliberately: no exceptions (the engine ABI forbids them crossing anyway), no macros
// beyond the minimum, no global registration magic.
//==============================================================================

#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace cdi::test {

struct Results {
    int passed = 0;
    int failed = 0;

    [[nodiscard]] int exit_code() const noexcept { return failed == 0 ? 0 : 1; }
};

// --- SAS corpus sweeps: OPT-IN ---------------------------------------------------------------
//
// The corpus sweeps (154 TUs, ~8k functions) are the whole cost of this suite: seconds without
// them, ~30 minutes with. That made the suite too slow to run per change, so it was run rarely and
// concurrently with other work - which is how a run once came back with 24 failures, 22 of them
// caused by two processes sharing a scratch directory rather than by any defect.
//
// A regression suite that is too expensive to run is not a regression suite. The sweeps stay
// available and unchanged, but a caller must now ASK for them: `NativeTests --sas` or CDI_RUN_SAS.
inline bool& corpus_enabled_flag() noexcept {
    static bool on = (std::getenv("CDI_RUN_SAS") != nullptr);
    return on;
}
inline bool corpus_enabled() noexcept { return corpus_enabled_flag(); }
inline void enable_corpus() noexcept { corpus_enabled_flag() = true; }

// The standard skip used by every corpus sweep.
#define CDI_SKIP_UNLESS_CORPUS()                                                   \
    do {                                                                           \
        if (!::cdi::test::corpus_enabled()) {                                      \
            std::printf("  [SAS corpus sweep OFF by default - pass --sas or "      \
                        "set CDI_RUN_SAS to include it; SKIP]\n");                 \
            CHECK(true);                                                           \
            return;                                                                \
        }                                                                          \
    } while (0)

inline Results& results() noexcept {
    static Results r;
    return r;
}

inline void check(bool condition, const char* expr, const char* file, int line) {
    if (condition) {
        ++results().passed;
    } else {
        ++results().failed;
        std::printf("  FAIL  %s\n        at %s:%d\n", expr, file, line);
    }
}

inline void begin(const char* name) {
    std::printf("[ RUN  ] %s\n", name);
}

inline int summary() {
    const Results& r = results();
    std::printf("\n%s  %d passed, %d failed\n",
                r.failed == 0 ? "[ PASS ]" : "[ FAIL ]", r.passed, r.failed);
    return r.exit_code();
}

}  // namespace cdi::test

// CHECK: record a failure and keep going. We want to see EVERY failure in a run, not
// just the first - a test run that stops at the first problem wastes a whole cycle.
#define CHECK(expr) ::cdi::test::check((expr), #expr, __FILE__, __LINE__)

// REQUIRE: the failure makes everything after it meaningless (e.g. a null handle).
// Record it and bail out of this test only.
#define REQUIRE(expr)                                           \
    do {                                                        \
        const bool cdi_ok_ = (expr);                            \
        ::cdi::test::check(cdi_ok_, #expr, __FILE__, __LINE__); \
        if (!cdi_ok_) return;                                   \
    } while (0)

#define TEST(name) ::cdi::test::begin(name)
