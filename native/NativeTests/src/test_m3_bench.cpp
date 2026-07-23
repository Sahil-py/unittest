//==============================================================================
// M3 layout benchmark - throughput / allocations / peak memory for 100k layouts.
//
// This is a MEASUREMENT, not a pass/fail test, so it runs only when CDI_BENCH is set
// (keeps the normal suite fast and deterministic). It exercises the PRODUCTION path:
// TriCoreRecordLayout + the TASKING ABI, on a realistic ECU-shaped struct (scalars with
// non-natural alignment, a nested struct, a bit-field run, and an array member).
//
// Allocation counting: this TU overrides global operator new/delete with atomic counters.
// The override is process-wide but harmless (it delegates to malloc/free); the benchmark
// snapshots the counters around its own window, so it reports ITS allocations only.
//==============================================================================

#include "core/arena.h"
#include "profile/tasking_profile.h"
#include "profile/tricore_record_layout.h"
#include "profile/type_desc.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>

#if defined(_WIN32)
#include <windows.h>
#include <psapi.h>
#pragma comment(lib, "psapi.lib")
#endif

namespace {
std::atomic<std::uint64_t> g_alloc_count{0};
std::atomic<std::uint64_t> g_alloc_bytes{0};
}  // namespace

void* operator new(std::size_t n) {
    g_alloc_count.fetch_add(1, std::memory_order_relaxed);
    g_alloc_bytes.fetch_add(n, std::memory_order_relaxed);
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc{};
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

namespace cdi::profile {

namespace {

using clock = std::chrono::steady_clock;

// Build one realistic TASKING record: enough shape to exercise alignment padding, a nested
// record, a bit-field unit, and an array - the layout work a real ECU struct triggers.
const TypeDesc* make_ecu_struct(core::Arena& a, const ResolvedAbiModel& abi) {
    auto p = [&](ScalarType st, PrimitiveClass cls) {
        const ScalarAbi& s = abi.scalar(st);
        return make_primitive(a, cls, s.size, s.align, s.is_signed);
    };
    const TypeDesc* u8  = p(ScalarType::UnsignedChar, PrimitiveClass::Integer);
    const TypeDesc* u16 = p(ScalarType::UnsignedShort, PrimitiveClass::Integer);
    const TypeDesc* i32 = p(ScalarType::Int, PrimitiveClass::Integer);
    const TypeDesc* u32 = p(ScalarType::UnsignedInt, PrimitiveClass::Integer);
    const TypeDesc* f64 = p(ScalarType::Double, PrimitiveClass::Float);

    MemberDesc inner[] = { {"x", i32}, {"y", i32}, {"flag", u8} };
    const TypeDesc* nested = make_struct(a, inner);

    MemberDesc m[] = {
        {"status", u8},
        {"mode",   u8},
        {"count",  u16},
        {"ts",     u32},
        {"angle",  f64},          // forces align-4 padding under TASKING
        {"pos",    nested},
        {"a", u32, 3}, {"b", u32, 5}, {"c", u32, 4},   // a bit-field run
        {"samples", make_array(a, i32, 8)},
        {"crc", u32},
    };
    return make_struct(a, m);
}

void run_bench() {
    std::printf("\n===== M3 layout benchmark (TASKING / TriCoreRecordLayout) =====\n");

    TASKINGProfile     profile;
    ResolvedAbiModel   abi = profile.default_abi();
    TriCoreRecordLayout engine;
    core::Arena        arena;

    const TypeDesc* t = make_ecu_struct(arena, abi);
    const LayoutRules& rules = profile.layout_rules();

    // Warm up + capture the shape we are measuring.
    LayoutResult warm = engine.compute(*t, abi, rules, nullptr);
    std::printf("  record: %zu members, size=%u align=%u; arena for type graph: %zu bytes\n",
                warm.members.size(), warm.size, warm.align, arena.bytes_used());

    constexpr int kN = 100000;

    const std::uint64_t a0 = g_alloc_count.load();
    const std::uint64_t b0 = g_alloc_bytes.load();
    const auto t0 = clock::now();

    std::uint64_t checksum = 0;   // consume the result so nothing is optimised away
    for (int i = 0; i < kN; ++i) {
        LayoutResult r = engine.compute(*t, abi, rules, nullptr);
        checksum += r.size + r.align + r.members.size();
    }

    const auto t1 = clock::now();
    const std::uint64_t da = g_alloc_count.load() - a0;
    const std::uint64_t db = g_alloc_bytes.load() - b0;

    const double secs = std::chrono::duration<double>(t1 - t0).count();
    const double ns_each = (secs * 1e9) / kN;
    const double per_sec = kN / secs;

    std::printf("  iterations      : %d\n", kN);
    std::printf("  elapsed         : %.3f s\n", secs);
    std::printf("  throughput      : %.0f layouts/s  (%.1f ns/layout)\n", per_sec, ns_each);
    std::printf("  heap allocations: %llu total  (%.2f per layout)\n",
                (unsigned long long)da, (double)da / kN);
    std::printf("  heap bytes      : %llu total  (%.1f bytes/layout)\n",
                (unsigned long long)db, (double)db / kN);
    (void)checksum;

#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        std::printf("  peak working set: %.2f MB\n", pmc.PeakWorkingSetSize / (1024.0 * 1024.0));
    }
#endif
    std::printf("===============================================================\n");
}

}  // namespace
}  // namespace cdi::profile

void run_m3_bench_tests() {
    if (std::getenv("CDI_BENCH")) cdi::profile::run_bench();
}
