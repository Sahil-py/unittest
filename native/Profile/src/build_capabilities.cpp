// build_capabilities.cpp - CProbeGenerator (the reusable half of validation).
//
// Emits a standard-C source file that declares the described type and a global object of
// it, so a compiler's DWARF records the layout IT chose. The generated source is PLAIN C
// with anonymous nested structs where needed - no compiler-specific spelling.

#include "profile/probe_generator.h"

#include <string>

namespace cdi::profile {

namespace {

// Render a type as a C declaration fragment. For scalars we emit a fixed-width spelling
// with the RIGHT size so the reference compiler reproduces our intended primitive; for
// records we emit nested struct/union bodies inline (covers anonymous members for free).
//
// Returns false if the type cannot be expressed as a probe (e.g. a primitive of a size
// with no standard C spelling) - in which case validation is skipped for that case rather
// than fabricated.
bool render_type(const TypeDesc& t, std::string& out, std::string& post, int depth);

// Pick a standard-C scalar spelling for a (class,size,signed) triple.
const char* scalar_spelling(PrimitiveClass cls, std::uint32_t size, bool is_signed) {
    if (cls == PrimitiveClass::Bool) return "_Bool";
    if (cls == PrimitiveClass::Float) {
        if (size == 4) return "float";
        if (size == 8) return "double";
        return nullptr;
    }
    // Integer (and anything we model as an integer-shaped scalar).
    switch (size) {
        case 1: return is_signed ? "signed char" : "unsigned char";
        case 2: return is_signed ? "short"       : "unsigned short";
        case 4: return is_signed ? "int"         : "unsigned int";
        case 8: return is_signed ? "long long"   : "unsigned long long";
        default: return nullptr;
    }
}

bool render_record(const TypeDesc& t, std::string& out, std::string& post, int depth) {
    (void)post;   // a record body never appends an array/suffix to the outer declarator
    if (depth > 32) return false;   // absurd nesting; refuse rather than recurse unbounded
    out += (t.kind == TypeKind::Union) ? "union { " : "struct { ";
    int anon = 0;
    for (const MemberDesc& m : t.members) {
        if (m.type == nullptr) return false;
        std::string decl, tail;
        if (!render_type(*m.type, decl, tail, depth + 1)) return false;

        std::string mname = m.name.empty() ? ("_m" + std::to_string(anon++))
                                           : std::string(m.name);
        out += decl;
        out += ' ';
        out += mname;
        out += tail;   // array suffix, if any
        if (m.is_bitfield()) {
            out += " : ";
            out += std::to_string(m.bit_width);
        }
        out += "; ";
    }
    out += "}";
    return true;
}

bool render_type(const TypeDesc& t, std::string& out, std::string& post, int depth) {
    switch (t.kind) {
        case TypeKind::Primitive: {
            const char* s = scalar_spelling(t.prim_class, t.prim_size, t.is_signed);
            if (!s) return false;
            out += s;
            return true;
        }
        case TypeKind::Pointer:
            out += "void*";
            return true;
        case TypeKind::Enum:
            // Represent as its underlying integer so DWARF gives concrete size/offset.
            return t.enum_underlying && render_type(*t.enum_underlying, out, post, depth + 1);
        case TypeKind::Array: {
            if (t.pointee == nullptr) return false;
            std::string inner_post;
            if (!render_type(*t.pointee, out, inner_post, depth + 1)) return false;
            post += "[" + std::to_string(t.array_count) + "]" + inner_post;
            return true;
        }
        case TypeKind::Struct:
        case TypeKind::Union:
            return render_record(t, out, post, depth);
    }
    return false;
}

}  // namespace

core::Result<Probe> CProbeGenerator::generate(const TypeDesc& type) {
    // Only records (and things containing them) are worth probing for offsets; a bare
    // scalar's size/align is fully determined by the ABI and needs no compiler check.
    std::string decl, post;
    if (!render_type(type, decl, post, 0)) {
        return core::Status::Unsupported;
    }

    Probe p;
    p.root_symbol = "cdi_probe";
    // A global object so the type is emitted into DWARF, plus a use so it is not stripped.
    p.source = decl + " " + p.root_symbol + post + ";\n";
    return p;
}

}  // namespace cdi::profile
