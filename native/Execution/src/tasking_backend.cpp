#include "execution/tasking_backend.h"

#include "testmodel/proc.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace cdi::execution {

using testmodel::ExecutionResult;
using testmodel::ExecStatus;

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
}  // namespace

TaskingBackend::TaskingBackend(BackendConfig cfg) {
    flags_ = cfg.extra_flags;

    // 1. Compiler discovery: explicit path, then CDI_CTC, then CDI_TASKING/bin, then PATH.
    std::vector<std::string> cands;
    if (!cfg.compiler_path.empty()) cands.push_back(cfg.compiler_path);
    if (const char* e = std::getenv("CDI_CTC")) cands.emplace_back(e);
    if (const char* e = std::getenv("CDI_TASKING")) cands.push_back(std::string(e) + "/ctc.exe");
    cands.push_back("ctc");   // on PATH

    std::string work = std::string(std::getenv("TEMP") ? std::getenv("TEMP") : ".") + "/cdi_tasking";
    std::error_code ec; std::filesystem::create_directories(work, ec);

    for (const std::string& c : cands) {
        std::string verfile = bs(work + "/ctcver.txt");
        std::error_code rm; std::filesystem::remove(verfile, rm);
        std::string bat = bs(work + "/cdi_ctc.bat");
        std::string body = "@echo off\r\ncd /d \"" + bs(work) + "\"\r\n\"" + bs(c) +
                           "\" --version > ctcver.txt 2>&1\r\n";
        { std::ofstream f(bat, std::ios::binary); f << body; }
        int rc = cdi::testmodel::run_hidden_bat(bat);
        std::string out = read_file(verfile);
        if (rc != 0 || out.empty()) continue;                        // not found -> cmd returns 9009
        if (out.find("not recognized") != std::string::npos ||
            out.find("cannot find") != std::string::npos) continue;
        if (out.find("TASKING") != std::string::npos) {              // require the real toolchain banner
            ctc_ = c; ctc_found_ = true; version_ = first_line(out);
            break;
        }
    }

    // 2. License detection. We NEVER forge the TASKING run stamp and NEVER bypass licensing. Absent a
    //    verifiable, legitimate license we remain unlicensed - execution is deliberately withheld and
    //    validated only under M12 with a real licensed compiler.
    license_ok_ = false;
    if (!ctc_found_)      license_note_ = "ctc.exe not found (set CDI_CTC or CDI_TASKING)";
    else                  license_note_ = "ctc discovered but license not validated in this environment; "
                                          "execution withheld - licensing is never bypassed (validated under M12)";
}

std::string TaskingBackend::diagnostics() const {
    std::string s = ctc_found_ ? ("ctc: " + ctc_ + (version_.empty() ? "" : " | " + version_)) : "ctc: not found";
    return s + " | license: " + (license_ok_ ? "validated" : "not validated") + " | " + license_note_;
}

std::string TaskingBackend::build_command(const std::string& source_path) const {
    // The command this backend WOULD run once licensed (architecture completeness; never executed here).
    std::string cmd = (ctc_found_ ? ctc_ : "ctc") + " -c99 --core=tc1.8 --iso=99";
    for (const auto& f : flags_) cmd += " " + f;
    cmd += " -o \"" + source_path + ".o\" \"" + source_path + "\"";
    return cmd;
}

ExecutionResult TaskingBackend::run(const std::string& /*harness_source*/) {
    ExecutionResult r; r.backend_id = id();
    r.available = available();
    // Never execute an unlicensed/unvalidated path. Return a structured, honest error.
    if (!ctc_found_) {
        r.status = ExecStatus::Unavailable;
        r.error_detail = "TASKING ctc.exe not found. " + license_note_;
    } else if (!license_ok_) {
        r.status = ExecStatus::Unavailable;
        r.error_detail = "TASKING ctc found (" + version_ + ") but license not validated; "
                         "refusing to run - licensing is never bypassed. Validation is milestone M12.";
    } else {
        // Unreachable in this environment (license_ok_ is never set true without a real validation).
        r.status = ExecStatus::InvalidConfiguration;
        r.error_detail = "licensed TASKING execution path is validated under M12";
    }
    return r;
}

}  // namespace cdi::execution
