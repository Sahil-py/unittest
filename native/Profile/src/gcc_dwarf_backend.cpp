// gcc_dwarf_backend.cpp
//
// Compile a probe with a real cross-compiler and parse its DWARF to recover the layout the
// COMPILER chose. All the OS-specific machinery (process spawn, file I/O, DWARF text
// parsing) is confined here, behind IValidationBackend.

#include "profile/gcc_dwarf_backend.h"

#include "profile/process_launch.h"   // to_backslash / file_exists / run / read_file (ADR-017 M1)

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace cdi::profile {

namespace {

// Process-launch + file helpers moved to profile/process_launch.{h,cpp} so the CompilerDriver
// can reuse the exact proven code instead of duplicating it. Everything below is DWARF-specific.

// --- Minimal DWARF-info text parser ---------------------------------------
//
// We do not link a DWARF library (a 10-year dependency for a CI helper is not worth it).
// We parse objdump's --dwarf=info TEXT, which is stable and human-readable:
//
//     DW_AT_byte_size            : 12
//     DW_AT_name                 : b
//     DW_AT_data_member_location : 4
//     DW_AT_bit_size             : 3
//     DW_AT_data_bit_offset      : 29
//
// This is a helper for a test oracle, not product code; a robust-enough line scanner is the
// right tool. If objdump's format ever changes materially, the conformance tests fail
// loudly (they compare against our engine) rather than silently mis-parsing.

// Extract the integer after the last ':' on a line.
bool parse_int_after_colon(std::string_view line, long long& out) {
    auto pos = line.rfind(':');
    if (pos == std::string_view::npos) return false;
    std::string_view rest = line.substr(pos + 1);
    // trim
    while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t')) rest.remove_prefix(1);
    // objdump sometimes prints "0x4 (4)" or just "4". Take the leading number (hex or dec).
    errno = 0;
    char* endp = nullptr;
    std::string tmp(rest);
    long long v = std::strtoll(tmp.c_str(), &endp, 0);
    if (endp == tmp.c_str()) return false;
    out = v;
    return true;
}

bool line_has(std::string_view line, std::string_view tag) {
    return line.find(tag) != std::string_view::npos;
}

// objdump prints each DIE HEADER as  " <1><a7>: Abbrev Number: 2 (...)"  - TWO bracket
// groups: <depth><offset>. Attribute lines have only ONE - " <a7>   DW_AT_name : ...".
// Return the depth for a header; -1 for an attribute (or anything else).
//
// The two-group check is load-bearing: an attribute whose OFFSET is all decimal digits
// (e.g. "<118>") would otherwise be misread as a depth-118 DIE header, which silently ate
// the variable's DW_AT_type and broke type resolution for exactly those probes.
int die_depth(std::string_view line) {
    std::size_t i = 0;
    while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
    if (i >= line.size() || line[i] != '<') return -1;
    ++i;
    int depth = 0; bool any = false;
    while (i < line.size() && line[i] >= '0' && line[i] <= '9') { depth = depth*10 + (line[i]-'0'); ++i; any = true; }
    if (!any || i >= line.size() || line[i] != '>') return -1;
    ++i;
    if (i >= line.size() || line[i] != '<') return -1;   // no second group -> attribute line
    return depth;
}

std::string value_after_colon(std::string_view line) {
    auto pos = line.rfind(':');
    if (pos == std::string_view::npos) return {};
    std::string v(line.substr(pos + 1));
    while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.erase(v.begin());
    while (!v.empty() && (v.back() == ' ' || v.back() == '\r' || v.back() == '\n')) v.pop_back();
    return v;
}

// Extract a DIE offset token like "<0xda>" or "<da>" -> "da". Returns empty if none.
std::string hex_ref_after_colon(std::string_view line) {
    std::string v = value_after_colon(line);
    // forms: "<0xda>" or "<da>"
    auto lt = v.find('<');
    auto gt = v.find('>');
    if (lt == std::string::npos || gt == std::string::npos || gt <= lt) return {};
    std::string inner = v.substr(lt + 1, gt - lt - 1);
    if (inner.rfind("0x", 0) == 0) inner = inner.substr(2);
    return inner;
}

// The DIE offset of a header line " <1><da>: ..." -> "da".
std::string die_offset(std::string_view line) {
    auto first = line.find('<');
    if (first == std::string_view::npos) return {};
    auto second = line.find('<', first + 1);
    if (second == std::string_view::npos) return {};
    auto close = line.find('>', second + 1);
    if (close == std::string_view::npos) return {};
    return std::string(line.substr(second + 1, close - second - 1));
}

// Parse the DIRECT members of the structure that is the TYPE OF `root_symbol`.
//
// Two passes:
//   1. find the DW_TAG_variable named root_symbol, read its DW_AT_type offset. (GCC emits
//      nested/base types BEFORE the outer struct, so "first struct" would pick the wrong
//      one - we must follow the variable's type reference.)
//   2. parse that struct DIE's direct members, DIE-depth aware.
//
// Bit-fields: GCC (with -gdwarf-4 on this target) emits DW_AT_bit_offset (MSB-distance)
// plus a per-member DW_AT_byte_size (the access unit). We convert to an LSB-from-unit
// position to match the engine's convention:
//     lsb = unit_bits - bit_offset - bit_size
LayoutResult parse_dwarf(const std::string& dwarf, const std::string& root_symbol) {
    // ---- Pass 1: find root_symbol's type offset. ----
    std::string target_type;
    {
        std::istringstream in(dwarf);
        std::string line;
        bool in_var = false;
        bool matched = false;         // this variable DIE is root_symbol
        std::string pending_type;     // its DW_AT_type, whichever order the attrs appear
        for (; std::getline(in, line);) {
            const int depth = die_depth(line);
            if (depth >= 0) {
                if (in_var && matched && !pending_type.empty()) target_type = pending_type;
                in_var  = line_has(line, "DW_TAG_variable");
                matched = false;
                pending_type.clear();
            } else if (in_var) {
                if (line_has(line, "DW_AT_type")) pending_type = hex_ref_after_colon(line);
                else if (line_has(line, "DW_AT_name") && value_after_colon(line) == root_symbol)
                    matched = true;
            }
        }
        if (in_var && matched && !pending_type.empty()) target_type = pending_type;
    }

    LayoutResult r;

    std::istringstream in(dwarf);
    std::string line;

    int  struct_depth = -1;
    int  member_depth = -1;
    bool collecting   = false;

    std::string cur_name;
    long long   cur_offset = -1, cur_bit_offset = -1, cur_bit_size = -1, cur_unit_bytes = -1;
    bool        have_member = false;

    auto flush_member = [&]() {
        if (have_member && !cur_name.empty() && cur_offset >= 0) {
            MemberLayout m;
            m.name        = cur_name;
            m.byte_offset = static_cast<std::uint32_t>(cur_offset);
            if (cur_bit_size >= 0) {
                m.bit_width = static_cast<std::int32_t>(cur_bit_size);
                if (cur_bit_offset >= 0 && cur_unit_bytes > 0) {
                    // Convert MSB-distance -> LSB-from-unit position.
                    const long long unit_bits = cur_unit_bytes * 8;
                    m.bit_offset = static_cast<std::int32_t>(unit_bits - cur_bit_offset - cur_bit_size);
                } else if (cur_bit_offset >= 0) {
                    m.bit_offset = static_cast<std::int32_t>(cur_bit_offset);   // already data_bit_offset
                }
            }
            r.members.push_back(std::move(m));
        }
        cur_name.clear();
        cur_offset = cur_bit_offset = cur_bit_size = cur_unit_bytes = -1;
        have_member = false;
    };

    for (; std::getline(in, line);) {
        const int depth = die_depth(line);

        if (depth >= 0 && collecting && depth <= struct_depth) {
            flush_member();
            collecting = false;
        }

        if (depth >= 0 &&
            (line_has(line, "DW_TAG_structure_type") || line_has(line, "DW_TAG_union_type"))) {
            if (!collecting && (target_type.empty() || die_offset(line) == target_type)) {
                struct_depth = depth;
                member_depth = depth + 1;
                collecting   = true;
                r.size = 0;   // reset: this is the struct we want
            }
            continue;
        }

        if (collecting && r.size == 0 && line_has(line, "DW_AT_byte_size") && !have_member) {
            long long v = 0; if (parse_int_after_colon(line, v)) r.size = static_cast<std::uint32_t>(v);
        }

        if (collecting && depth == member_depth && line_has(line, "DW_TAG_member")) {
            flush_member();
            have_member = true;
            continue;
        }

        if (have_member && depth < 0) {
            if (line_has(line, "DW_AT_name"))
                cur_name = value_after_colon(line);
            else if (line_has(line, "DW_AT_data_member_location")) {
                long long v = 0; if (parse_int_after_colon(line, v)) cur_offset = v;
            } else if (line_has(line, "DW_AT_data_bit_offset")) {
                long long v = 0; if (parse_int_after_colon(line, v)) cur_bit_offset = v;
            } else if (line_has(line, "DW_AT_bit_offset")) {   // DWARF<=3 MSB-distance
                long long v = 0; if (parse_int_after_colon(line, v)) cur_bit_offset = v;
            } else if (line_has(line, "DW_AT_bit_size")) {
                long long v = 0; if (parse_int_after_colon(line, v)) cur_bit_size = v;
            } else if (line_has(line, "DW_AT_byte_size")) {    // per-member: the access unit
                long long v = 0; if (parse_int_after_colon(line, v)) cur_unit_bytes = v;
            }
        }
    }
    flush_member();

    r.valid = (r.size > 0) || !r.members.empty();
    return r;
}

}  // namespace

GccDwarfBackend::GccDwarfBackend(GccDwarfConfig config) : config_(std::move(config)) {}

bool GccDwarfBackend::available() const noexcept {
    return file_exists(config_.compiler_path) && file_exists(config_.objdump_path);
}

core::Result<ObservedLayout> GccDwarfBackend::observe(const TypeDesc& type) {
    if (!available()) return core::Status::NotFound;

    core::Result<Probe> pr = probe_gen_.generate(type);
    if (!pr) return pr.error();
    const Probe& probe = pr.value();

    const std::string c_path = config_.temp_dir + "/cdi_probe.c";
    const std::string o_path = config_.temp_dir + "/cdi_probe.o";
    const std::string d_path = config_.temp_dir + "/cdi_probe.dwarf.txt";

    { std::ofstream f(c_path, std::ios::binary); if (!f) return core::Status::IoError; f << probe.source; }

    // Quote every path (spaces) and normalise the EXECUTABLE token to backslashes.
    auto q  = [](const std::string& s) { return "\"" + s + "\""; };
    auto qe = [](const std::string& s) { return "\"" + to_backslash(s) + "\""; };

    // Compile to object with DWARF-4 debug info. No link (-c) -> no licence/runtime needed.
    std::string compile = qe(config_.compiler_path) + " " + config_.target_flag +
                          " -g -gdwarf-4 -c " + q(c_path) + " -o " + q(o_path);
    if (run(compile, config_.temp_dir) != 0) return core::Status::IoError;

    // Dump DWARF, redirecting the child's stdout to a file via a real handle (no cmd.exe).
    std::string dump = qe(config_.objdump_path) + " --dwarf=info " + q(o_path);
    if (run(dump, config_.temp_dir, d_path) != 0) return core::Status::IoError;

    const std::string dwarf = read_file(d_path);
    if (dwarf.empty()) return core::Status::IoError;

    ObservedLayout obs;
    obs.layout      = parse_dwarf(dwarf, probe.root_symbol);
    obs.compiler_id = config_.compiler_id;
    obs.confidence  = Confidence::Verified;   // it came from a real compiler
    if (!obs.layout.valid) return core::Status::MalformedInput;
    return obs;
}

}  // namespace cdi::profile
