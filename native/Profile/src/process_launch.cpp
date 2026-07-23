// process_launch.cpp - implementation extracted verbatim from gcc_dwarf_backend.cpp.
//
// The bodies below are UNCHANGED from the proven DWARF-backend versions; only their home moved,
// so the DWARF backend and the CompilerDriver can share them (ADR-017 M1).

#include "profile/process_launch.h"

#include <fstream>
#include <sstream>

#if defined(_WIN32)
#  include <windows.h>
#endif

namespace cdi::profile {

std::string to_backslash(std::string s) {
    for (char& c : s) if (c == '/') c = '\\';
    return s;
}

bool file_exists(const std::string& path) {
    std::ifstream f(path);
    return f.good();
}

std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return {};
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

int run(const std::string& cmdline, const std::string& working_dir,
        const std::string& stdout_file) {
#if defined(_WIN32)
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;

    HANDLE out = INVALID_HANDLE_VALUE;
    if (!stdout_file.empty()) {
        SECURITY_ATTRIBUTES sa{};
        sa.nLength = sizeof(sa);
        sa.bInheritHandle = TRUE;   // the child must inherit this handle
        out = CreateFileA(to_backslash(stdout_file).c_str(), GENERIC_WRITE, FILE_SHARE_READ,
                          &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (out == INVALID_HANDLE_VALUE) return -1;
        si.dwFlags |= STARTF_USESTDHANDLES;
        si.hStdOutput = out;
        si.hStdError  = out;
        si.hStdInput  = GetStdHandle(STD_INPUT_HANDLE);
    }

    PROCESS_INFORMATION pi{};
    std::string mutable_cmd = cmdline;   // CreateProcessA may modify the buffer
    BOOL ok = CreateProcessA(nullptr, mutable_cmd.data(), nullptr, nullptr,
                             /*inherit=*/TRUE, CREATE_NO_WINDOW, nullptr,
                             working_dir.empty() ? nullptr : to_backslash(working_dir).c_str(),
                             &si, &pi);
    if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
    if (!ok) return -1;

    WaitForSingleObject(pi.hProcess, 60000);   // 60s cap - a hung compiler must not hang CI
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return static_cast<int>(code);
#else
    std::string full = cmdline;
    if (!stdout_file.empty()) full += " > " + stdout_file;
    (void)working_dir;
    return std::system(full.c_str());
#endif
}

}  // namespace cdi::profile
