#include "testmodel/host_backend.h"

#include "testmodel/proc.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <vector>

namespace cdi::testmodel {

namespace {
// A harness that has not finished in this long is hung, not slow. CDI_TEST_TIMEOUT_MS overrides
// it - the same knob GccBackend already honours, so the two backends are configured alike. The
// default stays generous; a survey that expects assert-halts can lower it and stop paying 30s to
// learn what it already knows.
inline int run_timeout_ms() {
    static const int ms = [] {
        if (const char* e = std::getenv("CDI_TEST_TIMEOUT_MS")) {
            const int v = std::atoi(e);
            if (v > 0) return v;
        }
        return 30000;
    }();
    return ms;
}
}  // namespace


const char* to_string(ExecStatus s) noexcept {
    switch (s) {
        case ExecStatus::Ok:                   return "ok";
        case ExecStatus::BuildFailure:         return "build-failure";
        case ExecStatus::ExecutionFailure:     return "execution-failure";
        case ExecStatus::Crash:                return "crash";
        case ExecStatus::Timeout:              return "timeout";
        case ExecStatus::Unavailable:          return "unavailable";
        case ExecStatus::InvalidConfiguration: return "invalid-configuration";
    }
    return "ok";
}

void parse_test_summary(const std::string& out, ExecutionResult& r) {
    auto pos = out.find("CDI_TESTS total=");
    if (pos == std::string::npos) return;
    int total = 0, passed = 0;
    // "CDI_TESTS total=%d passed=%d"
    if (std::sscanf(out.c_str() + pos, "CDI_TESTS total=%d passed=%d", &total, &passed) == 2) {
        r.total_tests = total; r.passed_tests = passed;
    }
}

namespace {
std::string backslash(std::string s) { for (char& c : s) if (c == '/') c = '\\'; return s; }
std::string read_file(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

// The MSVC environment, captured once per process and replayed as plain `set` lines.
//
// vcvars64.bat costs ~2.25s - MEASURED - and dwarfs everything else: compiling a small harness
// once the environment exists takes ~0ms. Calling it per compile made a suite of N harness builds
// pay 2.25s N times for an environment that never changes within a process.
std::map<std::string, std::string>& env_cache() {
    static std::map<std::string, std::string> c;   // vcvars path -> `set "K=V"` prelude
    return c;
}

// The prelude for the NEXT compile. The first compile in a process still calls vcvars - it has to,
// and it would anyway - but it also dumps the resulting environment to `envfile`. Every later
// compile replays that dump instead, which is instant.
//
// Capturing during the first compile rather than in a separate pass matters: a standalone capture
// step made a ONE-SHOT process pay 2.25s it could never amortise (measured: a single-CUT CLI run
// went 2.9s -> 4.6s). Piggybacking costs nothing, so the first compile is as fast as it ever was
// and the saving starts from the second.
std::string msvc_env_prelude(const std::string& vcvars, const std::string& envfile) {
    auto it = env_cache().find(vcvars);
    if (it != env_cache().end()) return it->second;
    return "call \"" + backslash(vcvars) + "\" >nul 2>&1\r\nset > \"" + envfile + "\"\r\n";
}

// Fold the environment dumped by the first compile into the cache. Cheap and idempotent.
void absorb_msvc_env(const std::string& vcvars, const std::string& envfile) {
    if (env_cache().count(vcvars)) return;

    const std::string dump = read_file(envfile);
    if (dump.empty()) return;

    std::string lines;
    std::size_t pos = 0;
    while (pos < dump.size()) {
        std::size_t eol = dump.find('\n', pos);
        if (eol == std::string::npos) eol = dump.size();
        std::string line = dump.substr(pos, eol - pos);
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
        // Only NAME=VALUE lines, and never one containing '"' - a malformed entry would break
        // every later line of the batch file it is pasted into.
        const std::size_t eq = line.find('=');
        if (eq != std::string::npos && eq > 0 && line.find('"') == std::string::npos)
            lines += "set \"" + line + "\"\r\n";
        pos = eol + 1;
    }
    if (!lines.empty()) env_cache().emplace(vcvars, std::move(lines));
}
}  // namespace

HostMsvcBackend::HostMsvcBackend(std::string vcvars_path, std::string work_dir,
                                 std::vector<std::string> extra_flags)
    : flags_(std::move(extra_flags)) {
    if (!vcvars_path.empty()) vcvars_ = std::move(vcvars_path);
    else if (const char* e = std::getenv("CDI_VCVARS")) vcvars_ = e;
    else vcvars_ = "C:/Program Files/Microsoft Visual Studio/2022/Community/VC/Auxiliary/Build/vcvars64.bat";

    if (!work_dir.empty()) {
        work_ = std::move(work_dir);
        std::error_code ec; std::filesystem::create_directories(work_, ec);
    } else {
        // UNIQUE per process and per instance. A fixed shared directory let concurrent runs
        // overwrite each other's harness, executable and logs.
        work_ = make_unique_work_dir("cdi_backend");
        owns_work_ = true;   // we created it, so we may remove it
    }
}

HostMsvcBackend::~HostMsvcBackend() {
    if (owns_work_) remove_work_dir(work_);   // only the directory this instance created
}

bool HostMsvcBackend::available() const {
    std::error_code ec; return std::filesystem::exists(vcvars_, ec);
}

std::string HostMsvcBackend::version() const {
    return available() ? "MSVC (cl.exe via vcvars64)" : std::string{};
}

std::string HostMsvcBackend::diagnostics() const {
    return available() ? ("vcvars: " + vcvars_) : ("vcvars not found at: " + vcvars_);
}

ExecutionResult HostMsvcBackend::run(const std::string& source) {
    ExecutionResult r;
    r.backend_id = id();
    r.available = available();
    if (!r.available) {
        r.status = ExecStatus::Unavailable;
        r.error_detail = diagnostics();
        return r;
    }

    const std::string cpath = backslash(work_ + "/harness.c");
    const std::string bat   = backslash(work_ + "/build_run.bat");

    // DELETE the previous run's artifacts before building.
    //
    // The work directory is fixed (TEMP/cdi_backend), and both the "did it compile?" check and the
    // results are read from files in it. Left in place, a build failure would leave the PREVIOUS
    // run's harness.exe and run.log behind: `exists(harness.exe)` would still be true and run.log
    // would still hold the old summary, so the backend would report the previous harness's verdicts
    // as this one's. Observed: a 3-case project reported "13/13 passed" from an earlier 13-case run.
    //
    // A test tool reporting stale PASSes is the worst failure mode it has, so absence of output is
    // made to mean failure rather than "reuse whatever is lying around".
    {
        std::error_code ec;
        std::filesystem::remove(backslash(work_ + "/harness.exe"), ec);
        std::filesystem::remove(backslash(work_ + "/run.log"), ec);
        std::filesystem::remove(backslash(work_ + "/compile.log"), ec);
        std::filesystem::remove(backslash(work_ + "/recovered_stubs.c"), ec);
    }

    { std::ofstream f(cpath, std::ios::binary); f << source; }

    std::string b = "@echo off\r\ncd /d \"" + backslash(work_) + "\"\r\n";
    const std::string envfile = backslash(work_ + "/msvc_env.txt");
    b += msvc_env_prelude(vcvars_, envfile);
    // Flags go in a RESPONSE FILE, not on the command line.
    //
    // A real project's include search path is long: FreeRTOS produced ~190 /I entries and a 38 KB
    // command line, well past the ~8 KB cmd.exe limit. The line was truncated, which left a stray
    // harness.obj, no harness.exe and an empty compile.log - a failure with no diagnosis. cl's
    // @file form is the standard answer and has no practical length limit.
    const std::string rsp = backslash(work_ + "/flags.rsp");
    {
        std::ofstream f(rsp, std::ios::binary);
        for (const std::string& fl : flags_) f << fl << "\r\n";
    }
    b += "cl /nologo /std:c11 /w /TC @flags.rsp harness.c /Fe:harness.exe > compile.log 2>&1\r\n";
    // NOTE: the harness is NOT run from this .bat - see below. It is run separately, with a
    // timeout, so a hanging test cannot outlive the run.
    b += "exit /b %errorlevel%\r\n";
    { std::ofstream f(bat, std::ios::binary); f << b; }

    int crc = run_hidden_bat(bat);                             // COMPILE only
    absorb_msvc_env(vcvars_, envfile);   // first compile also dumped the environment; keep it
    r.compile_log = read_file(backslash(work_ + "/compile.log"));
    r.compiled = (crc == 0) && std::filesystem::exists(backslash(work_ + "/harness.exe"));

    // BOUNDED LINK-TIME RECOVERY (exactly one retry).
    //
    // Static analysis records the calls it can SEE. Macro expansion, compiler transformations and
    // runtime support introduce references that exist in no parsed source - FreeRTOS reaches
    // vPortGenerateSimulatedInterrupt through a four-level macro chain that appears nowhere in the
    // harness text. The linker is the first place such a reference becomes observable, so its
    // output is treated as one more source of dependency information.
    //
    // This does NOT replace static analysis: the normal stubs are still generated from the model,
    // and this runs only after a failed link. Symbols are taken verbatim from the linker - never
    // guessed, never interpreted, never special-cased.
    std::string recovered;
    if (!r.compiled) {
        const std::vector<std::string> missing = parse_unresolved_symbols(r.compile_log);
        if (!missing.empty()) {
            // Conservative default stubs, in their OWN translation unit.
            //
            // Deliberately compiled without the project's headers: the real declaration is unknown
            // here, and a `void f(void)` definition sitting next to a `void f(uint32_t)` prototype
            // is a type conflict. In a separate TU the C linker matches on NAME alone, so the
            // reference resolves without us having to invent a signature we cannot know. Callers
            // clean up their own arguments under cdecl/x64, so passing more than the stub declares
            // is safe.
            std::string stubs =
                "/* Auto-generated recovery stubs for symbols the linker reported as unresolved.\n"
                "   Signatures are NOT known here - see host_backend.cpp. */\n";
            for (const std::string& s : missing) stubs += "void " + s + "(void) { }\n";
            { std::ofstream f(backslash(work_ + "/recovered_stubs.c"), std::ios::binary); f << stubs; }

            std::string b2 = "@echo off\r\ncd /d \"" + backslash(work_) + "\"\r\n";
            b2 += msvc_env_prelude(vcvars_, envfile);
            b2 += "cl /nologo /std:c11 /w /TC @flags.rsp harness.c recovered_stubs.c "
                  "/Fe:harness.exe > compile.log 2>&1\r\n";
            b2 += "exit /b %errorlevel%\r\n";
            { std::ofstream f(bat, std::ios::binary); f << b2; }

            crc = run_hidden_bat(bat);
            r.compile_log = read_file(backslash(work_ + "/compile.log"));
            r.compiled = (crc == 0) && std::filesystem::exists(backslash(work_ + "/harness.exe"));

            recovered = "recovered " + std::to_string(missing.size()) + " unresolved symbol(s): ";
            for (std::size_t i = 0; i < missing.size(); ++i)
                recovered += (i ? ", " : "") + missing[i];
        }
    }

    if (!r.compiled) {
        r.exit_code = crc;
        r.status = ExecStatus::BuildFailure;
        // No looping: whatever is still unresolved after one retry is reported, not chased.
        const std::vector<std::string> still = parse_unresolved_symbols(r.compile_log);
        if (!still.empty()) {
            r.error_detail = "unsupported: " + std::to_string(still.size()) +
                             " symbol(s) still unresolved after recovery: ";
            for (std::size_t i = 0; i < still.size(); ++i)
                r.error_detail += (i ? ", " : "") + still[i];
        } else {
            r.error_detail = "cl.exe compilation failed";
        }
        return r;
    }

    // PER-TEST PROCESS ISOLATION. Compile once, then run `harness.exe <i>` for each test index in
    // its OWN bounded process.
    //
    // A unit under test can enter a state it never leaves - an assert that halts, an abort, a trap,
    // a stack smash, an infinite loop. Run together in one process, the FIRST such test forfeits
    // every test after it: a 3-case project returned an empty log and zero results because case 1
    // never returned. Isolation makes a non-returning test cost exactly one result.
    //
    // Nothing here knows WHY a test failed to return, and that is deliberate: hangs, crashes,
    // aborts and traps are handled identically, with no knowledge of the project's assert policy.
    // GccBackend has always executed this way; this brings the host backend to the same semantics.
    int agg_total = 0, agg_passed = 0, agg_crashed = 0, agg_timedout = 0;
    std::string agg;
    const std::string exe    = backslash(work_ + "/harness.exe");
    const std::string runlog = backslash(work_ + "/run.log");
    const int kMaxTests = 512;   // safety bound; real CUTs have far fewer tests

    for (int i = 0; i < kMaxTests; ++i) {
        bool timed_out = false;
        const std::string cmd = "\"" + exe + "\" " + std::to_string(i);
        const int rc = run_process_timeout(cmd, work_, runlog, run_timeout_ms(), &timed_out);

        if (timed_out) {
            agg_total += 1; agg_timedout += 1;      // hang isolated; keep running the rest
            agg += "CDI_RESULT cdi_test_" + std::to_string(i) + " TIMEOUT\n";
            continue;
        }

        const std::string out = read_file(runlog);
        const std::size_t pos = out.find("CDI_TESTS total=");
        if (pos != std::string::npos) {
            int t = 0, p = 0;
            std::sscanf(out.c_str() + pos, "CDI_TESTS total=%d passed=%d", &t, &p);
            if (t == 0) break;                      // index past the last test -> done

            // A harness that HONOURS the index runs exactly one case per invocation, so it can
            // only ever report total 0 or 1. Anything larger means this harness ignores argv and
            // ran its whole suite in one go - hand-written harnesses and any produced by an older
            // renderer do exactly that. Take that single result as the entire run rather than
            // invoking it once per index, which would re-run the whole suite 512 times and report
            // 512x the true totals.
            if (i == 0 && t > 1) {
                agg_total = t; agg_passed = p;
                agg = out.substr(0, pos);
                break;
            }

            agg_total += t; agg_passed += p;
            agg += out.substr(0, pos);              // keep this test's CDI_TEST/CDI_REC/CDI_RESULT
        } else {
            // No summary: the process died mid-test. Isolated, recorded, and the run continues.
            agg_total += 1; agg_crashed += 1;
            agg += "CDI_RESULT cdi_test_" + std::to_string(i) + " CRASH exit=" +
                   std::to_string(rc) + "\n";
        }
    }

    agg += "CDI_TESTS total=" + std::to_string(agg_total) +
           " passed=" + std::to_string(agg_passed) + "\n";

    r.exit_code    = 0;
    r.ran          = true;
    r.total_tests  = agg_total;
    r.passed_tests = agg_passed;
    r.stdout_text  = agg;
    r.status       = ExecStatus::Ok;

    std::string det;
    if (agg_crashed  > 0) det += std::to_string(agg_crashed)  + " crashed ";
    if (agg_timedout > 0) det += std::to_string(agg_timedout) + " timed-out ";
    if (!det.empty()) {
        r.error_detail = det + "(isolated per process)";
        if (!recovered.empty()) r.error_detail += "; " + recovered;
    }
    return r;
}

}  // namespace cdi::testmodel
