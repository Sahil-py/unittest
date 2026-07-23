#include "testmodel/proc.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <cstring>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace cdi::testmodel {

int run_hidden_bat(const std::string& bat_path) {
    std::string cmd = "cmd /c \"" + bat_path + "\"";
    STARTUPINFOA si;         ZeroMemory(&si, sizeof(si)); si.cb = sizeof(si);
    si.dwFlags     = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi;  ZeroMemory(&pi, sizeof(pi));

    std::vector<char> buf(cmd.begin(), cmd.end());
    buf.push_back('\0');   // CreateProcess needs a writable command-line buffer

    if (!CreateProcessA(nullptr, buf.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return -1;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return static_cast<int>(code);
}

int run_process_timeout(const std::string& command_line, const std::string& work_dir,
                        const std::string& out_path, int timeout_ms, bool* timed_out) {
    if (timed_out) *timed_out = false;

    // Redirect the child's stdout+stderr to out_path (fully buffered -> flushed on the child's exit,
    // which is fine: a killed child that never printed a summary is reported as timeout/crash).
    SECURITY_ATTRIBUTES sa; ZeroMemory(&sa, sizeof(sa));
    sa.nLength = sizeof(sa); sa.bInheritHandle = TRUE;
    HANDLE hOut = CreateFileA(out_path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

    STARTUPINFOA si; ZeroMemory(&si, sizeof(si)); si.cb = sizeof(si);
    si.dwFlags     = STARTF_USESHOWWINDOW | STARTF_USESTDHANDLES;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput  = hOut;
    si.hStdError   = hOut;
    si.hStdInput   = GetStdHandle(STD_INPUT_HANDLE);
    PROCESS_INFORMATION pi; ZeroMemory(&pi, sizeof(pi));

    std::vector<char> buf(command_line.begin(), command_line.end());
    buf.push_back('\0');
    const char* cwd = work_dir.empty() ? nullptr : work_dir.c_str();

    // A faulting test must terminate PROMPTLY so it is isolated as a crash, not stalled by Windows
    // Error Reporting (which otherwise blocks the process for seconds and would look like a timeout).
    // The child inherits the calling process's error mode at creation; restore ours afterwards.
    UINT prev_mode = SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    BOOL created = CreateProcessA(nullptr, buf.data(), nullptr, nullptr, TRUE,
                                  CREATE_NO_WINDOW, nullptr, cwd, &si, &pi);
    SetErrorMode(prev_mode);
    if (!created) {
        if (hOut != INVALID_HANDLE_VALUE) CloseHandle(hOut);
        return -1;
    }

    DWORD wait_ms = (timeout_ms > 0) ? static_cast<DWORD>(timeout_ms) : INFINITE;
    DWORD w = WaitForSingleObject(pi.hProcess, wait_ms);
    int rc;
    if (w == WAIT_TIMEOUT) {
        // The test exceeded its deadline: terminate ONLY this child. The FreeRTOS Windows simulator
        // runs its tasks as threads inside this one process, so TerminateProcess ends them all.
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 2000);
        if (timed_out) *timed_out = true;
        rc = -1;
    } else {
        DWORD code = 0; GetExitCodeProcess(pi.hProcess, &code); rc = static_cast<int>(code);
    }
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    if (hOut != INVALID_HANDLE_VALUE) CloseHandle(hOut);
    return rc;
}


namespace {

// Collect the identifier that follows `marker` in each line that contains it.
void collect_after(const std::string& log, const char* marker, char stop,
                   std::vector<std::string>& out) {
    const std::size_t mlen = std::strlen(marker);
    std::size_t pos = 0;
    while ((pos = log.find(marker, pos)) != std::string::npos) {
        std::size_t i = pos + mlen;
        while (i < log.size() && (log[i] == ' ' || log[i] == '`' || log[i] == '\'')) ++i;
        std::string sym;
        while (i < log.size() && log[i] != stop && log[i] != '\r' && log[i] != '\n' &&
               log[i] != ' ' && log[i] != '\'') {
            sym.push_back(log[i]);
            ++i;
        }
        // MSVC decorates 32-bit cdecl symbols with a leading underscore; the source name is what a
        // stub must define, so strip one only when it is clearly a decoration (_name, not __name).
        if (sym.size() > 1 && sym[0] == '_' && sym[1] != '_') sym.erase(0, 1);
        if (!sym.empty() && std::find(out.begin(), out.end(), sym) == out.end())
            out.push_back(std::move(sym));
        pos = i;
    }
}

}  // namespace

std::vector<std::string> parse_unresolved_symbols(const std::string& link_log) {
    std::vector<std::string> out;
    collect_after(link_log, "unresolved external symbol", ' ', out);   // MSVC
    collect_after(link_log, "undefined reference to", '\'', out);      // GNU ld / clang
    return out;
}


std::string make_unique_work_dir(const std::string& prefix) {
    const char* t = std::getenv("TEMP");
    const std::string base = (t ? std::string(t) : std::string(".")) + "/" + prefix;

    // pid keeps concurrent PROCESSES apart; the counter keeps multiple backends inside ONE process
    // apart. Both are needed - either alone still allows two runs to share a directory.
    static std::atomic<unsigned> seq{0};
    const unsigned n = seq.fetch_add(1, std::memory_order_relaxed);
    const std::string dir = base + "/" +
                            std::to_string(static_cast<unsigned long>(GetCurrentProcessId())) +
                            "_" + std::to_string(n);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

void remove_work_dir(const std::string& dir) {
    if (dir.empty()) return;
    if (std::getenv("CDI_KEEP_WORK")) return;   // keep the evidence when asked
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);       // scoped to this run's own directory only
}

}  // namespace cdi::testmodel
