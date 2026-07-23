// buildorchestrator/fs_util.h - filesystem + path helpers for the build pipeline (P3 Stage 2, S2.3).
//
// S2.3 is the FIRST milestone that performs real work (writes a harness, invokes a compiler), so - unlike
// the S2.0-S2.2 headers - these helpers legitimately touch the filesystem. Shared by the compiler
// implementations and build_harness. Deterministic output layout; no cache (S2.4).
//
// DEPENDENCIES  std filesystem/fstream + <cstdlib>. (Behaviour header, not a leaf DTO.)

#pragma once

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

namespace cdi::build::detail {

// cmd.exe wants backslashes; the harness/render layers use forward slashes internally.
[[nodiscard]] inline std::string backslash(std::string_view s) {
    std::string r(s);
    for (char& c : r) if (c == '/') c = '\\';
    return r;
}

inline void write_file(const std::string& path, const std::string& content) {
    std::ofstream f(path, std::ios::binary);
    f << content;
}

[[nodiscard]] inline std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

// The default MSVC environment when the BackendConfig supplies none (CDI_VCVARS overrides).
[[nodiscard]] inline std::string default_vcvars() {
    if (const char* e = std::getenv("CDI_VCVARS")) return e;
    return "C:/Program Files/Microsoft Visual Studio/2022/Community/VC/Auxiliary/Build/vcvars64.bat";
}

// A cross-target gcc (build-only) vs a host-executing gcc, by compiler path (mirrors the GCC backend's
// own heuristic so the Orchestrator classifies identically).
[[nodiscard]] inline bool looks_cross(std::string_view path) {
    std::string p(path);
    for (char& c : p) c = static_cast<char>((c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c);
    for (std::string_view t : {"tricore", "-elf", "arm-", "aarch64", "riscv", "mips", "xtensa", "avr-"})
        if (p.find(t) != std::string::npos) return true;
    return false;
}

}  // namespace cdi::build::detail
