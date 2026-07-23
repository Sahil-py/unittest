#include "generation/harness_generator.h"

#include "generation/c_printer.h"

namespace cdi::generation {

using cdi::frontend::Type;
using cdi::frontend::TypeKind;
using cdi::frontend::TagKind;
using cdi::frontend::Decl;
using cdi::frontend::DeclKind;
using cdi::semantic::Symbol;
using cdi::semantic::SymbolKind;

namespace {

// Follow a typedef chain to the type it ultimately aliases. `bcn_status` -> the enum it names,
// `bcn_i32` -> `int32_t` -> `int`. Semantics fills `Type::resolved` with the typedef Decl, whose
// `type` is the alias; walk that until a non-typedef is reached. Bounded to defeat a malformed
// self-referential typedef. Returns the input unchanged when it is not a typedef or is unresolved.
//
// This exists because return/parameter classification MUST see through typedefs: real embedded code
// returns `uint32_t`, `TickType_t`, a status enum - never a bare `int`. Treating a typedef as an
// opaque aggregate silently disables the automatic return-value oracle for essentially every
// function (validated on the Beacon corpus: `bcn_status` and `bcn_i32` both rendered ret=aggregate).
const Type* strip_typedefs(const Type* t) {
    for (int guard = 0; guard < 32 && t != nullptr && t->kind == TypeKind::Typedef; ++guard) {
        if (t->resolved == nullptr || t->resolved->kind != DeclKind::Typedef ||
            t->resolved->type == nullptr) {
            break;   // unresolved (e.g. missing header) - cannot see through it
        }
        t = t->resolved->type;
    }
    return t;
}

// An enum is a scalar for our purposes: it is integer-compatible and casts cleanly to `long long`.
bool is_enum(const Type* t) {
    return t != nullptr && t->kind == TypeKind::Tag && t->tag == TagKind::Enum;
}

// Is the return type a scalar/pointer (so `return 0;` is valid), vs an aggregate/unknown?
bool scalar_returnable(const Type* t) {
    if (!t) return true;
    t = strip_typedefs(t);       // see through `bcn_status`/`uint32_t`/`TickType_t`
    if (t == nullptr) return true;
    if (is_enum(t)) return true;
    switch (t->kind) {
        case TypeKind::Pointer: return true;
        case TypeKind::Builtin: return (t->builtin & cdi::frontend::BT_void) == 0;
        default: return false;   // struct/union/function/still-unresolved typedef/extension
    }
}

bool is_void(const Type* t) {
    return t && t->kind == TypeKind::Builtin && (t->builtin & cdi::frontend::BT_void);
}

// Can this parameter/global be safely cast to `long long` for recording/printing? Only builtin
// integers/floats and pointers - a struct/union/typedef could be an aggregate (cast would not
// compile), so we conservatively skip those.
bool is_recordable_scalar(const Type* t) {
    if (!t) return false;
    t = strip_typedefs(t);       // a typedef of an int/enum is recordable; the alias hid that
    if (t == nullptr) return false;
    if (is_enum(t)) return true;
    if (t->kind == TypeKind::Pointer) return true;
    if (t->kind == TypeKind::Builtin) return (t->builtin & cdi::frontend::BT_void) == 0;
    return false;
}

}  // namespace

//------------------------------------------------------------------------------
// Compat header: neutralise TASKING extensions so a plain compiler accepts the source. Driven
// by the profile - the generator hard-codes no TASKING spelling.
//------------------------------------------------------------------------------
std::string HarnessGenerator::generate_compat_header() const {
    std::string h;
    h += "/* CDI generated: TASKING extension compatibility (profile-driven). */\n";
    h += "#ifndef CDI_TASKING_COMPAT_H\n#define CDI_TASKING_COMPAT_H\n\n";

    if (profile_) {
        // Walk the extension keywords the profile knows and define each away (or map it).
        static const char* kKeywords[] = {
            "__near","__far","__a0","__a1","__a8","__a9","__mcsram","__share","__clone",
            "__private0","__private1","__private2","__private3","__private4","__private5",
            "__private6","__private7","__sat","__circ","__no_qword","__unaligned",
            "__sfrbit16","__sfrbit32","__sfrbit64","__indirect","__stackparm","__noinline",
            "__interrupt","__interrupt_fast","__interrupt8","__interrupt8_fast","__hvinterrupt",
            "__trap","__trap_fast","__hvtrap","__syscallfunc","__vector_table","__vm",
            "__enable_","__bisr_",
        };
        for (const char* kw : kKeywords) {
            if (const auto* k = profile_->find_keyword(kw)) {
                if (k->takes_paren_arg) h += std::string("#define ") + kw + "(...)\n";
                else                    h += std::string("#define ") + kw + "\n";
            }
        }
        // Layout-affecting spellings. On a GCC-family target map to attributes; on a host
        // compiler (MSVC, for EXECUTION) neutralise `__attribute__` entirely - functional
        // execution does not depend on packing/alignment.
        h += "#if defined(_MSC_VER)\n";
        h += "  #define __attribute__(x)\n";
        h += "  #define __packed__\n";
        h += "  #define __align(n)\n";
        h += "#else\n";
        h += "  #define __packed__ __attribute__((packed))\n";
        h += "  #define __align(n) __attribute__((aligned(n)))\n";
        h += "#endif\n";
        h += "#ifndef __TASKING__\n";
        h += "  #define __bitsizeof(x) (sizeof(x) * 8)\n";
        h += "#endif\n";
    }
    h += "\n#endif /* CDI_TASKING_COMPAT_H */\n";
    return h;
}

//------------------------------------------------------------------------------
// Runtime support: a tiny in-harness framework so stubs record their interactions and the
// driver can configure returns/globals and report results. Host-C only (stdio/string).
//------------------------------------------------------------------------------
std::string HarnessGenerator::generate_runtime_header() const {
    std::string r;
    r += "/* CDI runtime support (stub observation + configuration + reporting). */\n";
    r += "#ifndef CDI_RUNTIME_H\n#define CDI_RUNTIME_H\n";
    r += "#include <stdio.h>\n#include <string.h>\n\n";
    r += "typedef struct {\n";
    r += "  const char* name; unsigned call_count;\n";
    r += "  long long ret_value; int ret_configured;\n";
    r += "  long long last_args[8]; unsigned last_argc;\n";
    r += "} cdi_stub;\n";
    r += "static cdi_stub cdi_stubs[256]; static unsigned cdi_stub_count = 0;\n";
    r += "static cdi_stub* cdi_stub_get(const char* n){ unsigned i;\n";
    r += "  for(i=0;i<cdi_stub_count;i++){ if(cdi_stubs[i].name==n || strcmp(cdi_stubs[i].name,n)==0) return &cdi_stubs[i]; }\n";
    r += "  cdi_stubs[cdi_stub_count].name=n; cdi_stubs[cdi_stub_count].call_count=0;\n";
    r += "  cdi_stubs[cdi_stub_count].ret_value=0; cdi_stubs[cdi_stub_count].ret_configured=0;\n";
    r += "  cdi_stubs[cdi_stub_count].last_argc=0; return &cdi_stubs[cdi_stub_count++]; }\n";
    r += "static void cdi_record_arg(cdi_stub* s, unsigned i, long long v){ if(i<8){ s->last_args[i]=v; if(i+1>s->last_argc) s->last_argc=i+1; } }\n";
    r += "static void cdi_set_return(const char* n, long long v){ cdi_stub* s=cdi_stub_get(n); s->ret_value=v; s->ret_configured=1; }\n";
    r += "static unsigned cdi_call_count(const char* n){ return cdi_stub_get(n)->call_count; }\n";
    r += "static int cdi_assert_failures = 0;\n";
    r += "static void cdi_assert(int cond, const char* msg){ if(!cond){ cdi_assert_failures++; printf(\"CDI_ASSERT_FAIL: %s\\n\", msg); } }\n";
    r += "/* Reset all observable state between test cases (M9 multi-test harness). */\n";
    r += "static void cdi_reset(void){ cdi_stub_count = 0; cdi_assert_failures = 0; }\n";
    r += "static void cdi_report(void){ unsigned i,j; printf(\"CDI_HARNESS_RESULT begin\\n\");\n";
    r += "  for(i=0;i<cdi_stub_count;i++){ printf(\"  stub %s calls=%u\", cdi_stubs[i].name, cdi_stubs[i].call_count);\n";
    r += "    if(cdi_stubs[i].last_argc){ printf(\" args=\"); for(j=0;j<cdi_stubs[i].last_argc;j++) printf(\"%lld,\", cdi_stubs[i].last_args[j]); }\n";
    r += "    printf(\"\\n\"); }\n";
    r += "  printf(\"  assert_failures=%d\\n\", cdi_assert_failures); printf(\"CDI_HARNESS_RESULT end\\n\"); }\n";
    r += "/* Silence 'unused static' on host compilers when a hook is not used. */\n";
    r += "static void cdi_runtime_touch(void){ (void)cdi_set_return; (void)cdi_call_count; (void)cdi_assert; (void)cdi_record_arg; (void)cdi_reset; }\n";
    r += "#endif /* CDI_RUNTIME_H */\n";
    return r;
}

//------------------------------------------------------------------------------
std::string HarnessGenerator::gen_extern_stub(std::string_view name, const Type* fn_type,
                                              GeneratedHarness& h) {
    // fn_type is a Function type. Render `ret name(p0, p1, ...) { ...default... }`.
    const Type* ret = fn_type ? fn_type->inner : nullptr;
    std::string params;
    if (!fn_type || fn_type->params.empty()) {
        params = "void";
    } else {
        for (std::size_t i = 0; i < fn_type->params.size(); ++i) {
            if (i) params += ", ";
            params += format_decl(fn_type->params[i]->type, "cdi_p" + std::to_string(i));
        }
        if (fn_type->variadic) params += ", ...";
    }
    std::string ret_str = ret ? format_type(ret) : std::string("int");

    std::string s;
    s += ret_str + " " + std::string(name) + "(" + params + ") {\n";
    s += "    cdi_stub* cdi_s = cdi_stub_get(\"" + std::string(name) + "\");\n";
    s += "    cdi_s->call_count++;\n";
    // Record scalar/pointer arguments (for later assertion / observation).
    if (fn_type) {
        for (std::size_t i = 0; i < fn_type->params.size(); ++i) {
            if (is_recordable_scalar(fn_type->params[i]->type))
                s += "    cdi_record_arg(cdi_s, " + std::to_string(i) +
                     ", (long long)cdi_p" + std::to_string(i) + ");\n";
        }
    }
    if (is_void(ret)) {
        s += "    (void)cdi_s;\n";
    } else if (scalar_returnable(ret)) {
        s += "    if (cdi_s->ret_configured) return (" + ret_str + ")cdi_s->ret_value;\n";
        s += "    return 0;\n";
    } else {
        // Aggregate / typedef / enum: a static zero-initialised object is always valid; its
        // return is not scalar-configurable (configuration API covers scalar/pointer returns).
        s += "    static " + format_decl(ret, "cdi_ret") + ";\n";
        s += "    return cdi_ret;\n";
    }
    s += "}\n";
    ++h.stub_count;
    return s;
}

std::string HarnessGenerator::gen_stub(const FunctionInfo& fn, GeneratedHarness& h) {
    const Type* ft = fn.sym ? fn.sym->type : nullptr;
    if (!ft || ft->kind != TypeKind::Function) {
        h.unsupported.push_back("stub: non-function type for " + std::string(fn.sym ? fn.sym->name : ""));
        return {};
    }
    return gen_extern_stub(fn.sym->name, ft, h);
}

std::string HarnessGenerator::gen_global_defs(GeneratedHarness& h) {
    // Provide storage for external globals the CUT touches, so the harness links.
    std::string s;
    for (const auto& gi : prog_.globals) {
        if (gi.defined) continue;                      // defined in the CUT's TU already
        if (!gi.sym || !gi.sym->type) continue;
        s += format_decl(gi.sym->type, gi.sym->name) + ";  /* CDI extern-global storage */\n";
        ++h.global_defs;
    }
    return s;
}

//------------------------------------------------------------------------------
std::string HarnessGenerator::gen_driver(const FunctionInfo& cut, GeneratedHarness& h) {
    const Type* ft = cut.sym ? cut.sym->type : nullptr;
    std::string s;
    s += "/* CDI driver for function-under-test: " + std::string(cut.sym ? cut.sym->name : "?") + " */\n";
    s += "int main(void) {\n";

    // (1) Deterministic global initialisation: reset every scalar global the CUT touches to a
    //     known value, so a run is reproducible regardless of prior state.
    s += "    /* --- deterministic global initialisation --- */\n";
    for (Symbol* g : cut.reads_globals) {
        if (is_recordable_scalar(g->type))
            s += "    " + std::string(g->name) + " = 0;\n";
    }
    for (Symbol* g : cut.writes_globals) {
        // avoid duplicating a global that is both read and written
        bool also_read = false;
        for (Symbol* r : cut.reads_globals) if (r == g) { also_read = true; break; }
        if (!also_read && is_recordable_scalar(g->type))
            s += "    " + std::string(g->name) + " = 0;\n";
    }

    // (2) Stub / return configuration point. The generated default is "no overrides"; a
    //     test-case generator (next milestone) or a test injects cdi_set_return(...) calls here.
    s += "    /* CDI_CONFIG_SECTION: stub-return and global overrides go here */\n";

    // (3) Parameters: one zero-initialised local per parameter.
    std::string args;
    if (ft && ft->kind == TypeKind::Function) {
        for (std::size_t i = 0; i < ft->params.size(); ++i) {
            const Type* pt = ft->params[i]->type;
            if (is_void(pt)) continue;   // f(void)
            std::string an = "cdi_arg" + std::to_string(i);
            s += "    " + format_decl(pt, an) + " = {0};\n";
            if (!args.empty()) args += ", ";
            args += an;
        }
    }

    // (4) Invoke the CUT, capturing its result if any, and report it.
    const Type* ret = (ft && ft->kind == TypeKind::Function) ? ft->inner : nullptr;
    s += "    /* --- invoke the function under test --- */\n";
    if (is_void(ret) || !ret) {
        s += "    " + std::string(cut.sym->name) + "(" + args + ");\n";
        s += "    printf(\"CDI_CUT_RETURN=void\\n\");\n";
    } else {
        s += "    " + format_decl(ret, "cdi_result") + " = " +
             std::string(cut.sym->name) + "(" + args + ");\n";
        if (is_recordable_scalar(ret))
            s += "    printf(\"CDI_CUT_RETURN=%lld\\n\", (long long)cdi_result);\n";
        else
            s += "    (void)cdi_result; printf(\"CDI_CUT_RETURN=aggregate\\n\");\n";
    }

    // (5) Assertion hook + result report.
    s += "    /* CDI_ASSERT_SECTION: generated assertions go here (next milestone) */\n";
    s += "    cdi_report();\n";
    s += "    return cdi_assert_failures == 0 ? 0 : 1;\n";
    s += "}\n";
    h.cut_signature_ok = true;
    return s;
}

//------------------------------------------------------------------------------
GeneratedHarness HarnessGenerator::generate(FunctionInfo* cut, std::string_view cut_source) {
    GeneratedHarness h;
    h.compat = generate_compat_header();

    // Stubs: one per external FUNCTION the analysis found. External globals get storage.
    std::string stubs;
    for (const auto& ext : prog_.externals) {
        if (ext.kind != cdi::analysis::External::Kind::Function) continue;
        if (ext.sym && ext.sym->type && ext.sym->type->kind == TypeKind::Function) {
            stubs += gen_extern_stub(ext.name, ext.sym->type, h) + "\n";
        } else {
            // No signature available (unresolved-by-name call): emit a permissive stub that
            // still records the call.
            stubs += "int " + std::string(ext.name) + "() { cdi_stub* cdi_s = cdi_stub_get(\"" +
                     std::string(ext.name) + "\"); cdi_s->call_count++;\n"
                     "    if (cdi_s->ret_configured) return (int)cdi_s->ret_value; return 0; }\n\n";
            ++h.stub_count;
        }
    }
    stubs += gen_global_defs(h);
    h.stubs = stubs;

    // Driver.
    if (cut && cut->sym) h.driver = gen_driver(*cut, h);
    else h.unsupported.push_back("driver: no CUT symbol");

    // Assemble the single-file harness: compat + runtime + [CUT] + stubs + driver.
    std::string full;
    full += h.compat + "\n";
    full += generate_runtime_header() + "\n";
    if (!cut_source.empty()) {
        full += "/* ==== function under test (embedded) ==== */\n";
        full += std::string(cut_source) + "\n\n";
    } else if (cut && cut->sym && cut->sym->type) {
        full += "/* CUT prototype (compiled/linked from its own TU) */\n";
        full += "extern " + format_decl(cut->sym->type, cut->sym->name) + ";\n\n";
    }
    full += "/* ==== generated stubs ==== */\n" + h.stubs + "\n";
    full += "/* ==== generated driver ==== */\n" + h.driver;
    h.source = full;

    h.complete = h.cut_signature_ok && h.unsupported.empty();
    return h;
}

}  // namespace cdi::generation
