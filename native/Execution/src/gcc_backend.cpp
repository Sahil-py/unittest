#include "execution/gcc_backend.h"

#include "testmodel/proc.h"

#include "testmodel/proc.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace cdi::execution {

using testmodel::ExecutionResult;
using testmodel::ExecStatus;
using testmodel::BackendCapabilities;

namespace {

std::string bs(std::string s) { for (char& c : s) if (c == '/') c = '\\'; return s; }
std::string read_file(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}
std::string first_line(const std::string& s) {
    std::size_t n = s.find('\n');
    std::string l = (n == std::string::npos) ? s : s.substr(0, n);
    while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
    return l;
}
std::string base_name(const std::string& p) {
    std::size_t s = p.find_last_of("/\\");
    return s == std::string::npos ? p : p.substr(s + 1);
}
bool looks_cross(const std::string& path) {
    std::string p = path; for (char& c : p) c = (char)std::tolower((unsigned char)c);
    const char* triples[] = {"tricore", "-elf", "arm-", "aarch64", "riscv", "mips", "xtensa", "avr-"};
    for (const char* t : triples) if (p.find(t) != std::string::npos) return true;
    return false;
}
int run_bat(const std::string& work, const std::string& body) {
    std::string bat = bs(work + "/cdi_gcc.bat");
    { std::ofstream f(bat, std::ios::binary); f << body; }
    return cdi::testmodel::run_hidden_bat(bat);
}

}  // namespace

GccBackend::GccBackend(BackendConfig cfg) {
    flags_ = cfg.extra_flags;
    timeout_ms_ = cfg.per_test_timeout_ms;                       // E3 per-test deadline
    if (const char* e = std::getenv("CDI_TEST_TIMEOUT_MS")) {    // optional runtime override
        int v = std::atoi(e); if (v != 0) timeout_ms_ = v;
    }
    // UNIQUE per process and per instance when not explicitly configured. A fixed shared
    // directory let concurrent runs overwrite each other's harness, executable and logs.
    if (cfg.working_dir.empty()) {
        work_ = testmodel::make_unique_work_dir("cdi_gcc");
        owns_work_ = true;
    } else {
        work_ = cfg.working_dir;
        std::error_code ec; std::filesystem::create_directories(work_, ec);
    }

    std::vector<std::string> cands;
    if (!cfg.compiler_path.empty()) cands.push_back(cfg.compiler_path);
    if (const char* e = std::getenv("CDI_GCC")) cands.emplace_back(e);
    cands.insert(cands.end(), {"g++", "gcc", "clang", "cc"});
    if (const char* e = std::getenv("CDI_TRICORE_GCC")) { cands.push_back(std::string(e) + "/tricore-elf-gcc.exe"); }
    cands.push_back("C:/Infineon/AURIX-Studio-1.10.36/tools/Compilers/tricore-gcc11/bin/tricore-elf-gcc.exe");

    for (const std::string& c : cands) {
        std::string verfile = bs(work_ + "/gccver.txt");
        std::error_code rm; std::filesystem::remove(verfile, rm);
        std::string body = "@echo off\r\ncd /d \"" + bs(work_) + "\"\r\n\"" + bs(c) +
                           "\" --version > gccver.txt 2>&1\r\n";
        int rc = run_bat(work_, body);
        std::string out = read_file(verfile);
        if (rc != 0 || out.empty()) continue;                       // not found -> cmd returns 9009
        if (out.find("not recognized") != std::string::npos ||
            out.find("cannot find") != std::string::npos) continue; // reject shell "not found" text
        std::string fl = first_line(out);
        bool looks_compiler = fl.find("gcc") != std::string::npos || fl.find("GCC") != std::string::npos ||
                              fl.find("clang") != std::string::npos;
        if (!looks_compiler) continue;
        compiler_ = c; version_ = fl; host_exec_ = !looks_cross(c);
        break;
    }
}

GccBackend::~GccBackend() {
    if (owns_work_) testmodel::remove_work_dir(work_);   // only the directory this instance created
}

std::string GccBackend::name() const {
    if (compiler_.empty()) return "GCC (not found)";
    return "GCC (" + base_name(compiler_) + (host_exec_ ? ")" : ", cross-target)");
}

BackendCapabilities GccBackend::capabilities() const {
    if (!available()) return {};
    // build always; execute/oracle only on a host-executing gcc; coverage always (plain-C probes).
    return {true, host_exec_, host_exec_, true};
}

std::string GccBackend::diagnostics() const {
    if (!available())
        return "no gcc-family compiler found (set CDI_GCC to a host gcc/clang, or CDI_TRICORE_GCC)";
    return "compiler: " + compiler_ + " | " + version_ +
           (host_exec_ ? " | host-executing"
                       : " | cross-target: builds the harness but host execution needs a target/simulator backend");
}

ExecutionResult GccBackend::run(const std::string& source) {
    ExecutionResult r; r.backend_id = id();
    r.available = available();
    if (!r.available) { r.status = ExecStatus::Unavailable; r.error_detail = diagnostics(); return r; }

    const std::string cpath = bs(work_ + "/harness.c");
    { std::ofstream f(cpath, std::ios::binary); f << source; }
    std::error_code ec;
    std::filesystem::remove(bs(work_ + "/harness_gcc.exe"), ec);
    std::filesystem::remove(bs(work_ + "/harness_gcc.o"), ec);

    std::string extra; for (const auto& f : flags_) extra += " " + f;

    if (host_exec_) {
        // -lwinmm: the FreeRTOS Windows-simulator port calls Win32 multimedia-timer APIs
        // (timeGetDevCaps/timeBeginPeriod/timeEndPeriod) which live in winmm and are not linked
        // by default. These are real system functions (correctly not stubbed), so the host link
        // must provide the platform library. Libraries follow the objects on the link line.
        // Build once (compile + link). -lwinmm: the FreeRTOS Windows-simulator port calls Win32
        // multimedia-timer APIs (timeGetDevCaps/timeBeginPeriod/timeEndPeriod) which live in winmm
        // and are not linked by default; these are real system functions (correctly not stubbed),
        // so the host link must provide the platform library. Libraries follow the objects.
        std::string cbody = "@echo off\r\ncd /d \"" + bs(work_) + "\"\r\n\"" + bs(compiler_) +
                            "\" -std=c11 -w" + extra + " harness.c -o harness_gcc.exe -lwinmm > gcc_compile.log 2>&1\r\n" +
                            "exit /b %errorlevel%\r\n";
        int crc = run_bat(work_, cbody);
        r.compile_log = read_file(bs(work_ + "/gcc_compile.log"));
        r.compiled = (crc == 0) && std::filesystem::exists(bs(work_ + "/harness_gcc.exe"));
        if (!r.compiled) { r.status = ExecStatus::BuildFailure; r.error_detail = "gcc compilation failed"; return r; }

        // E2 crash isolation: run the harness once per test index in its OWN process
        // (`harness_gcc.exe <i>`). A crashing test kills only that process; the remaining tests
        // still run (E2). E3: each test process is bounded by timeout_ms_ - a hanging test is
        // terminated alone and recorded as TIMEOUT; the remaining tests still run. Stop when an
        // index past the last test reports total=0.
        int agg_total = 0, agg_passed = 0, agg_crashed = 0, agg_timedout = 0;
        std::string agg;
        const std::string exe    = bs(work_ + "/harness_gcc.exe");
        const std::string runlog = bs(work_ + "/gcc_run.log");
        const int kMaxTests = 512;   // safety bound; real CUTs have far fewer tests
        for (int i = 0; i < kMaxTests; ++i) {
            bool timed_out = false;
            std::string cmd = "\"" + exe + "\" " + std::to_string(i);
            int rc = testmodel::run_process_timeout(cmd, work_, runlog, timeout_ms_, &timed_out);
            if (timed_out) {
                agg_total += 1; agg_timedout += 1;       // hang isolated; keep running the rest
                agg += "CDI_RESULT cdi_test_" + std::to_string(i) + " TIMEOUT\n";
                continue;
            }
            std::string out = read_file(runlog);
            std::size_t pos = out.find("CDI_TESTS total=");
            if (pos != std::string::npos) {
                int t = 0, p = 0;
                std::sscanf(out.c_str() + pos, "CDI_TESTS total=%d passed=%d", &t, &p);
                if (t == 0) break;                       // ran past the last test -> done
                agg_total += t; agg_passed += p;
                agg += out.substr(0, pos);               // keep per-test CDI_RESULT/CDI_COV lines
            } else {
                agg_total += 1; agg_crashed += 1;        // no summary -> this test faulted, isolated
                agg += "CDI_RESULT cdi_test_" + std::to_string(i) + " CRASH exit=" +
                       std::to_string(rc) + "\n";
            }
        }
        agg += "CDI_TESTS total=" + std::to_string(agg_total) + " passed=" +
               std::to_string(agg_passed) + "\n";
        r.exit_code = 0;
        r.ran = true;
        r.total_tests = agg_total;
        r.passed_tests = agg_passed;
        r.stdout_text = agg;
        r.status = ExecStatus::Ok;
        std::string det;
        if (agg_crashed  > 0) det += std::to_string(agg_crashed)  + " crashed ";
        if (agg_timedout > 0) det += std::to_string(agg_timedout) + " timed-out ";
        if (!det.empty()) r.error_detail = det + "(isolated per process)";
    } else {
        // Cross-target: prove the harness COMPILES under a second, independent toolchain (compile to
        // object; no host-incompatible link). Host execution is not this backend's job.
        std::string body = "@echo off\r\ncd /d \"" + bs(work_) + "\"\r\n\"" + bs(compiler_) +
                           "\" -std=c11 -w" + extra + " -c harness.c -o harness_gcc.o > gcc_compile.log 2>&1\r\n" +
                           "exit /b %errorlevel%\r\n";
        int rc = run_bat(work_, body);
        r.exit_code = rc;
        r.compile_log = read_file(bs(work_ + "/gcc_compile.log"));
        r.compiled = (rc == 0) && std::filesystem::exists(bs(work_ + "/harness_gcc.o"));
        r.ran = false;
        if (r.compiled) {
            r.status = ExecStatus::Ok;
            r.error_detail = "compiled by " + version_ +
                             " for cross-target; host execution not supported by this backend (use a target/simulator backend)";
        } else {
            r.status = ExecStatus::BuildFailure;
            r.error_detail = "cross compilation failed";
        }
    }
    return r;
}

}  // namespace cdi::execution
