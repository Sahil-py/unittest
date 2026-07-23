//==============================================================================
// Engine - the DLL. The ONLY project in the solution that exports symbols.
//
// AMENDMENT A-1 (NativeEngineReview 2.7): the ABI implementation lives HERE, directly
// in the DLL project, and NOT in a separate Abi.lib. Exporting from a static library
// into a DLL is an MSVC footgun: the linker only pulls an object file out of a .lib if
// something REFERENCES it - and exported ABI functions are referenced by nothing inside
// the DLL. They get silently dropped, and you ship a DLL that exports nothing.
//
//------------------------------------------------------------------------------
// HARD RULE: THIS FILE CONTAINS NO BUSINESS LOGIC.
//
// It is a boundary, and only a boundary. Its entire job is:
//     1. catch every exception          (nothing may escape into managed code)
//     2. validate handles and arguments
//     3. translate between C++ and POD
//     4. enforce the version handshake
//
// All real work belongs in Core / Profile / Model / Frontend / Analysis / Generation.
// The day business logic appears here, the ABI and the internals become the same thing -
// and then neither can ever be changed.
//------------------------------------------------------------------------------
//
// M0 SCOPE: three functions that do almost nothing. That is the point. We prove the
// boundary works before building anything on top of it.
//==============================================================================

#define CDI_BUILDING_ENGINE   // selects __declspec(dllexport) in candoit_abi.h

#include "candoit_abi.h"

#include "core/version.h"
#include "engine/engine_impl.h"

#include "testmodel/preservation.h"
#include "testmodel/serialization.h"

#include <cstddef>  // offsetof - size-bounded writes into caller-owned structs
#include <cstring>  // std::memset, std::strncpy
#include <fstream>
#include <new>      // std::nothrow
#include <string>
#include <unordered_set>   // aggregate coverage hit-set

namespace {

// Validate an opaque handle before touching it.
//
// A null-or-stale handle arriving from managed code is not hypothetical - it is the most
// common native-interop bug there is. Detect it and REPORT it; never dereference and hope.
bool is_live(cdi_engine e) noexcept {
    return e != nullptr && e->magic == cdi::engine::kEngineMagic;
}
bool is_live(cdi_project p) noexcept {
    return p != nullptr && p->magic == cdi::engine::kProjectMagic;
}

// Bounded string copy into a fixed ABI char array (always null-terminated, never overruns).
void copy_str(char* dst, std::size_t cap, const std::string& src) noexcept {
    if (cap == 0) return;
    std::size_t n = src.size() < (cap - 1) ? src.size() : (cap - 1);
    std::memcpy(dst, src.data(), n);
    dst[n] = '\0';
}

// Lazily create and return the engine facade (M18A). Never null for a live engine.
cdi::engine::Facade& facade_of(cdi_engine e) {
    if (!e->facade) e->facade = std::make_unique<cdi::engine::Facade>();
    return *e->facade;
}

}  // namespace

extern "C" {

//------------------------------------------------------------------------------
// cdi_get_abi_version
//
// The version handshake. The first thing C# calls, and the only function safe to call
// before initialization. It cannot fail and cannot throw.
//------------------------------------------------------------------------------
CDI_API uint32_t CDI_CALL cdi_get_abi_version(void) {
    return CDI_ABI_VERSION;
}

//------------------------------------------------------------------------------
// cdi_engine_initialize
//------------------------------------------------------------------------------
CDI_API cdi_status CDI_CALL cdi_engine_initialize(const cdi_engine_config* config,
                                                  cdi_engine*              out_engine) {
    // THE EXCEPTION FIREWALL.
    //
    // No C++ exception may EVER cross this boundary. An exception unwinding into managed
    // code is undefined behaviour: it corrupts the process in ways that are essentially
    // undebuggable, and it will not look like an exception when it finally kills you.
    //
    // Every single export is wrapped like this. No judgement calls.
    try {
        if (out_engine == nullptr) {
            return CDI_STATUS_INVALID_ARGUMENT;
        }
        *out_engine = nullptr;  // never leave a garbage pointer on a failure path

        uint32_t requested_abi = CDI_ABI_VERSION;

        // config may be NULL -> defaults. If supplied, it must handshake correctly.
        if (config != nullptr) {
            // The size prefix is what makes additive evolution possible: an OLD caller
            // passes a SMALLER size, and we simply do not read fields it does not have.
            // That is how fields get appended for ten years without breaking anyone.
            if (config->size < sizeof(cdi_engine_config)) {
                return CDI_STATUS_INVALID_ARGUMENT;
            }

            requested_abi = config->abi_version;

            // Refuse a MAJOR mismatch. Never "try anyway": a caller compiled against a
            // different contract will misinterpret every struct we hand back.
            if (CDI_ABI_VERSION_MAJOR_OF(requested_abi) != CDI_ABI_VERSION_MAJOR) {
                return CDI_STATUS_ABI_VERSION_MISMATCH;
            }
            // A caller wanting a NEWER minor than we implement is asking for functions
            // that do not exist in this DLL.
            if (CDI_ABI_VERSION_MINOR_OF(requested_abi) > CDI_ABI_VERSION_MINOR) {
                return CDI_STATUS_ABI_VERSION_MISMATCH;
            }
        }

        // NATIVE ALLOCATES -> NATIVE FREES. The CRT boundary is never crossed.
        // This is exactly why static CRT (/MT) is safe here.
        auto* e = new (std::nothrow) cdi_engine_s{};
        if (e == nullptr) {
            return CDI_STATUS_OUT_OF_MEMORY;
        }

        e->magic       = cdi::engine::kEngineMagic;
        e->abi_version = requested_abi;

        *out_engine = e;
        return CDI_STATUS_OK;
    } catch (...) {
        return CDI_STATUS_INTERNAL_ERROR;
    }
}

//------------------------------------------------------------------------------
// cdi_engine_shutdown
//------------------------------------------------------------------------------
CDI_API cdi_status CDI_CALL cdi_engine_shutdown(cdi_engine engine) {
    try {
        // Destroying NULL is a NO-OP, not an error. This mirrors free()/delete, and it
        // means C#'s SafeHandle can release unconditionally without special-casing.
        if (engine == nullptr) {
            return CDI_STATUS_OK;
        }

        if (!is_live(engine)) {
            // Stale or foreign handle. Report it. Do NOT delete it: freeing memory we do
            // not own turns a caller bug into heap corruption.
            return CDI_STATUS_INVALID_HANDLE;
        }

        // Poison BEFORE freeing, so a double-shutdown is DETECTED rather than acted upon.
        engine->magic = cdi::engine::kEngineDead;
        delete engine;

        return CDI_STATUS_OK;
    } catch (...) {
        return CDI_STATUS_INTERNAL_ERROR;
    }
}

//------------------------------------------------------------------------------
// cdi_status_message
//
// Static storage. Never NULL, never freed by the caller, never localised.
// (Localisation happens at RENDER time on the managed side; text we return stays
//  invariant, because determinism forbids locale-dependent output.)
//------------------------------------------------------------------------------
CDI_API const char* CDI_CALL cdi_status_message(cdi_status status) {
    switch (status) {
        case CDI_STATUS_OK:                   return "OK";
        case CDI_STATUS_INTERNAL_ERROR:       return "internal error";
        case CDI_STATUS_INVALID_ARGUMENT:     return "invalid argument";
        case CDI_STATUS_INVALID_HANDLE:       return "invalid or stale engine handle";
        case CDI_STATUS_OUT_OF_MEMORY:        return "out of memory";
        case CDI_STATUS_ABI_VERSION_MISMATCH: return "ABI version mismatch";
        case CDI_STATUS_UNSUPPORTED:          return "unsupported";
        case CDI_STATUS_NOT_INITIALIZED:      return "engine not initialized";
        default:                              return "unknown status";
    }
}

//==============================================================================
// M18A - Public Engine Facade exports. Each stays a THIN boundary: validate, call the
// facade (engine_facade.cpp holds the logic), marshal to POD, catch everything.
//==============================================================================

CDI_API cdi_status CDI_CALL cdi_engine_get_info(cdi_engine engine, cdi_engine_info* out_info) {
    try {
        if (out_info == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(engine)) return CDI_STATUS_INVALID_HANDLE;
        auto& f = facade_of(engine);
        std::memset(out_info, 0, sizeof(*out_info));
        out_info->size          = (uint32_t)sizeof(cdi_engine_info);
        out_info->ready         = 1u;
        out_info->abi_major     = CDI_ABI_VERSION_MAJOR;
        out_info->abi_minor     = CDI_ABI_VERSION_MINOR;
        out_info->profile_count = (uint32_t)f.profiles().size();
        out_info->backend_count = (uint32_t)f.backends().size();
        copy_str(out_info->engine_version, sizeof(out_info->engine_version), f.engine_version());
        copy_str(out_info->build_config,   sizeof(out_info->build_config),   f.build_config());
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_engine_get_profile(cdi_engine engine, uint32_t index,
                                                   cdi_profile_info* out_profile) {
    try {
        if (out_profile == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(engine)) return CDI_STATUS_INVALID_HANDLE;
        const auto& profiles = facade_of(engine).profiles();
        if (index >= profiles.size()) return CDI_STATUS_UNSUPPORTED;
        std::memset(out_profile, 0, sizeof(*out_profile));
        out_profile->size = (uint32_t)sizeof(cdi_profile_info);
        copy_str(out_profile->id,   sizeof(out_profile->id),   profiles[index].id);
        copy_str(out_profile->name, sizeof(out_profile->name), profiles[index].name);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_engine_get_backend(cdi_engine engine, uint32_t index,
                                                   cdi_backend_info* out_backend) {
    try {
        if (out_backend == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(engine)) return CDI_STATUS_INVALID_HANDLE;
        const auto& backends = facade_of(engine).backends();
        if (index >= backends.size()) return CDI_STATUS_UNSUPPORTED;
        std::memset(out_backend, 0, sizeof(*out_backend));
        out_backend->size         = (uint32_t)sizeof(cdi_backend_info);
        out_backend->available    = backends[index].available ? 1u : 0u;
        out_backend->capabilities = backends[index].capabilities;
        copy_str(out_backend->id,      sizeof(out_backend->id),      backends[index].id);
        copy_str(out_backend->name,    sizeof(out_backend->name),    backends[index].name);
        copy_str(out_backend->version, sizeof(out_backend->version), backends[index].version);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_create(cdi_engine engine, const char* name,
                                               const char* source_unit, cdi_project* out_project) {
    try {
        if (out_project == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        *out_project = nullptr;
        if (!is_live(engine)) return CDI_STATUS_INVALID_HANDLE;
        auto* p = new (std::nothrow) cdi_project_s{};
        if (p == nullptr) return CDI_STATUS_OUT_OF_MEMORY;
        p->magic = cdi::engine::kProjectMagic;
        cdi::engine::project_create(name ? name : "untitled", source_unit ? source_unit : "", p->project);
        *out_project = p;
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_open(cdi_engine engine, const char* path,
                                             cdi_project* out_project) {
    try {
        if (out_project == nullptr || path == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        *out_project = nullptr;
        if (!is_live(engine)) return CDI_STATUS_INVALID_HANDLE;
        auto* p = new (std::nothrow) cdi_project_s{};
        if (p == nullptr) return CDI_STATUS_OUT_OF_MEMORY;
        p->magic = cdi::engine::kProjectMagic;
        std::string err;
        if (!cdi::engine::project_open(path, p->project, err)) {
            delete p;
            return CDI_STATUS_INVALID_ARGUMENT;   // bad path / bad document (not an engine failure)
        }
        *out_project = p;
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_info(cdi_project project, cdi_project_info* out_info) {
    try {
        if (out_info == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        const auto& pr = project->project;
        std::memset(out_info, 0, sizeof(*out_info));
        out_info->size              = (uint32_t)sizeof(cdi_project_info);
        out_info->case_count        = (uint32_t)pr.cases.size();
        out_info->requirement_count = (uint32_t)pr.requirements.size();
        out_info->schema_version    = (uint32_t)pr.schema_version;
        copy_str(out_info->name,        sizeof(out_info->name),        pr.name);
        copy_str(out_info->source_unit, sizeof(out_info->source_unit), pr.source_unit);
        copy_str(out_info->profile_id,  sizeof(out_info->profile_id),  pr.profile_id);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_close(cdi_project project) {
    try {
        if (project == nullptr) return CDI_STATUS_OK;             // NULL close is a no-op
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;  // stale/foreign: report, don't free
        project->magic = cdi::engine::kProjectDead;
        delete project;
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

//------------------------------------------------------------------------------
// M18B - Import + Analyze
//------------------------------------------------------------------------------
CDI_API cdi_status CDI_CALL cdi_project_add_source(cdi_project project, const char* path) {
    try {
        if (path == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        project->sources.emplace_back(path);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_add_include_dir(cdi_project project, const char* path) {
    try {
        if (path == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        project->include_dirs.emplace_back(path);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

// --- Toolchain configuration (minor 23) ---------------------------------------------------------

namespace {
// One place to copy a std::string into a cdi_path_info's 512-char buffer. Returns INVALID_ARGUMENT
// when the caller's struct is too small to hold the field, exactly like the other size-checked
// getters, so a stale caller fails loudly rather than reading a half-written buffer.
cdi_status write_path_info(cdi_path_info* out, const std::string& value) {
    if (out == nullptr || out->size < sizeof(cdi_path_info)) return CDI_STATUS_INVALID_ARGUMENT;
    copy_str(out->path, sizeof(out->path), value);
    out->size = (uint32_t)sizeof(cdi_path_info);
    return CDI_STATUS_OK;
}
}  // namespace

CDI_API cdi_status CDI_CALL cdi_project_set_compiler(cdi_project project, const char* backend_id,
                                                     const char* compiler_path) {
    try {
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        project->backend_id    = backend_id    == nullptr ? std::string{} : backend_id;
        project->compiler_path = compiler_path == nullptr ? std::string{} : compiler_path;
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_compiler(cdi_project project,
                                                     cdi_path_info* out_backend_id,
                                                     cdi_path_info* out_compiler_path) {
    try {
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        if (out_backend_id != nullptr) {
            cdi_status rc = write_path_info(out_backend_id, project->backend_id);
            if (rc != CDI_STATUS_OK) return rc;
        }
        if (out_compiler_path != nullptr) {
            cdi_status rc = write_path_info(out_compiler_path, project->compiler_path);
            if (rc != CDI_STATUS_OK) return rc;
        }
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_add_define(cdi_project project, const char* define) {
    try {
        if (define == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        project->defines.emplace_back(define);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_define_count(cdi_project project, uint32_t* out_count) {
    try {
        if (out_count == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        *out_count = (uint32_t)project->defines.size();
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_define(cdi_project project, uint32_t index,
                                                   cdi_path_info* out_define) {
    try {
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        if (index >= project->defines.size()) return CDI_STATUS_UNSUPPORTED;
        return write_path_info(out_define, project->defines[index]);
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_add_compiler_flag(cdi_project project, const char* flag) {
    try {
        if (flag == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        project->compiler_flags.emplace_back(flag);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_compiler_flag_count(cdi_project project, uint32_t* out_count) {
    try {
        if (out_count == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        *out_count = (uint32_t)project->compiler_flags.size();
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_compiler_flag(cdi_project project, uint32_t index,
                                                          cdi_path_info* out_flag) {
    try {
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        if (index >= project->compiler_flags.size()) return CDI_STATUS_UNSUPPORTED;
        return write_path_info(out_flag, project->compiler_flags[index]);
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_clear_toolchain(cdi_project project) {
    try {
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        project->backend_id.clear();
        project->compiler_path.clear();
        project->defines.clear();
        project->compiler_flags.clear();
        project->include_dirs.clear();
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_analyze(cdi_project project) {
    try {
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        std::string err;
        cdi::engine::project_analyze(project->sources, project->include_dirs, project->functions,
                                     project->summary, project->deps, project->complex,
                                     project->globals, project->types, err);
        return CDI_STATUS_OK;   // analysis "succeeded" even if some files were unreadable/empty
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_analysis_summary(cdi_project project, cdi_analysis_summary* out_summary) {
    try {
        if (out_summary == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        const auto& s = project->summary;

        // The caller's `size` is the ONLY statement of how large their struct is, so capture it
        // before writing anything. This function used to overwrite `size` on its first line and
        // then "check" the value it had just written - a guard that could never fail - while the
        // memset below cleared the full NATIVE struct regardless.
        //
        // That was harmless only while the two layouts happened to be identical. The moment the
        // struct grew (minor 15, `unresolved_calls`) it wrote past the end of every older caller's
        // buffer: an AccessViolation in the managed host, from a struct that is size-prefixed
        // precisely so this cannot happen.
        const uint32_t caller_size = out_summary->size;

        // A caller passing 0 said nothing about its layout. Every such caller in this repo was
        // built against the minor-14 layout, so bound them there rather than trusting a 0.
        const size_t legacy_size = offsetof(cdi_analysis_summary, unresolved_calls);
        const size_t writable =
            caller_size == 0 ? legacy_size
                             : (caller_size < sizeof(cdi_analysis_summary) ? (size_t)caller_size
                                                                           : sizeof(cdi_analysis_summary));

        std::memset(out_summary, 0, writable);

        // Write a field only if it lies wholly inside the caller's buffer. Verbose on purpose:
        // append-only growth is safe only if every consumer is bounded by the caller's size.
        #define CDI_SET_SUMMARY(field, value)                                                     \
            do {                                                                                  \
                if (offsetof(cdi_analysis_summary, field) + sizeof(out_summary->field) <= writable) \
                    out_summary->field = (value);                                                 \
            } while (0)

        CDI_SET_SUMMARY(size,                (uint32_t)writable);   // bytes actually populated
        CDI_SET_SUMMARY(translation_units,   s.translation_units);
        CDI_SET_SUMMARY(functions,           s.functions);
        CDI_SET_SUMMARY(globals,             s.globals);
        CDI_SET_SUMMARY(structs,             s.structs);
        CDI_SET_SUMMARY(enums,               s.enums);
        CDI_SET_SUMMARY(typedefs,            s.typedefs);
        CDI_SET_SUMMARY(project_functions,   s.project_functions);
        CDI_SET_SUMMARY(external_functions,  s.external_functions);
        CDI_SET_SUMMARY(external_globals,    s.external_globals);
        CDI_SET_SUMMARY(call_nodes,          s.call_nodes);
        CDI_SET_SUMMARY(direct_calls,        s.direct_calls);
        CDI_SET_SUMMARY(indirect_calls,      s.indirect_calls);
        CDI_SET_SUMMARY(reachable_functions, s.reachable_functions);
        CDI_SET_SUMMARY(recursive_functions, s.recursive_functions);
        CDI_SET_SUMMARY(dependencies,        s.dependencies);
        CDI_SET_SUMMARY(diag_hint,           s.diag_hint);
        CDI_SET_SUMMARY(diag_info,           s.diag_info);
        CDI_SET_SUMMARY(diag_warning,        s.diag_warning);
        CDI_SET_SUMMARY(diag_error,          s.diag_error);
        CDI_SET_SUMMARY(diag_fatal,          s.diag_fatal);
        CDI_SET_SUMMARY(diag_truncated,      s.diag_truncated);
        CDI_SET_SUMMARY(unresolved_calls,    s.unresolved_calls);   // minor 15

        #undef CDI_SET_SUMMARY
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_dependency_count(cdi_project project, uint32_t* out_count) {
    try {
        if (out_count == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        *out_count = (uint32_t)project->deps.size();
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_dependency(cdi_project project, uint32_t index, cdi_dependency_info* out_dep) {
    try {
        if (out_dep == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        if (index >= project->deps.size()) return CDI_STATUS_UNSUPPORTED;
        const auto& d = project->deps[index];
        std::memset(out_dep, 0, sizeof(*out_dep));
        out_dep->size            = (uint32_t)sizeof(cdi_dependency_info);
        out_dep->ref_count       = d.ref_count;
        out_dep->origin          = (uint32_t)d.origin;
        copy_str(out_dep->name, sizeof(out_dep->name), d.name);
        out_dep->param_count     = (uint32_t)d.params.size();
        out_dep->caller_count    = (uint32_t)d.callers.size();
        out_dep->signature_known = d.signature_known ? 1u : 0u;
        out_dep->is_function     = d.is_function ? 1u : 0u;
        copy_str(out_dep->return_type, sizeof(out_dep->return_type), d.return_type);
        copy_str(out_dep->file, sizeof(out_dep->file), d.file);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_dependency_param(cdi_project project, uint32_t dep_index,
                                                             uint32_t param_index, cdi_param_info* out_param) {
    try {
        if (out_param == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        if (dep_index >= project->deps.size()) return CDI_STATUS_UNSUPPORTED;
        const auto& params = project->deps[dep_index].params;
        if (param_index >= params.size()) return CDI_STATUS_UNSUPPORTED;
        std::memset(out_param, 0, sizeof(*out_param));
        out_param->size       = (uint32_t)sizeof(cdi_param_info);
        out_param->is_pointer = params[param_index].is_pointer ? 1u : 0u;
        copy_str(out_param->name, sizeof(out_param->name), params[param_index].name);
        copy_str(out_param->type, sizeof(out_param->type), params[param_index].type);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_dependency_caller(cdi_project project, uint32_t dep_index,
                                                              uint32_t caller_index, cdi_name_info* out_name) {
    try {
        if (out_name == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        if (dep_index >= project->deps.size()) return CDI_STATUS_UNSUPPORTED;
        const auto& callers = project->deps[dep_index].callers;
        if (caller_index >= callers.size()) return CDI_STATUS_UNSUPPORTED;
        std::memset(out_name, 0, sizeof(*out_name));
        out_name->size = (uint32_t)sizeof(cdi_name_info);
        copy_str(out_name->name, sizeof(out_name->name), callers[caller_index]);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_complex_function_count(cdi_project project, uint32_t* out_count) {
    try {
        if (out_count == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        *out_count = (uint32_t)project->complex.size();
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_complex_function(cdi_project project, uint32_t index, cdi_complex_function* out_fn) {
    try {
        if (out_fn == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        if (index >= project->complex.size()) return CDI_STATUS_UNSUPPORTED;
        std::memset(out_fn, 0, sizeof(*out_fn));
        out_fn->size       = (uint32_t)sizeof(cdi_complex_function);
        out_fn->fan_out    = project->complex[index].fan_out;
        out_fn->cyclomatic = project->complex[index].cyclomatic;
        copy_str(out_fn->name, sizeof(out_fn->name), project->complex[index].name);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_global_count(cdi_project project, uint32_t* out_count) {
    try {
        if (out_count == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        *out_count = (uint32_t)project->globals.size();
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_global(cdi_project project, uint32_t index, cdi_global_info* out_global) {
    try {
        if (out_global == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        if (index >= project->globals.size()) return CDI_STATUS_UNSUPPORTED;
        const auto& g = project->globals[index];
        std::memset(out_global, 0, sizeof(*out_global));
        out_global->size       = (uint32_t)sizeof(cdi_global_info);
        out_global->is_defined = g.defined ? 1u : 0u;
        out_global->readers    = g.readers;
        out_global->writers    = g.writers;
        copy_str(out_global->name, sizeof(out_global->name), g.name);
        copy_str(out_global->type, sizeof(out_global->type), g.type);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_type_count(cdi_project project, uint32_t* out_count) {
    try {
        if (out_count == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        *out_count = (uint32_t)project->types.size();
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_type(cdi_project project, uint32_t index, cdi_type_info* out_type) {
    try {
        if (out_type == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        if (index >= project->types.size()) return CDI_STATUS_UNSUPPORTED;
        const auto& t = project->types[index];
        std::memset(out_type, 0, sizeof(*out_type));
        out_type->size         = (uint32_t)sizeof(cdi_type_info);
        out_type->kind         = t.kind;
        out_type->member_count = t.members;
        copy_str(out_type->name, sizeof(out_type->name), t.name);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_function_callee_count(cdi_project project, uint32_t fn_index, uint32_t* out_count) {
    try {
        if (out_count == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        if (fn_index >= project->functions.size()) return CDI_STATUS_UNSUPPORTED;
        *out_count = (uint32_t)project->functions[fn_index].callees.size();
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_function_callee(cdi_project project, uint32_t fn_index, uint32_t callee_index, cdi_name_info* out_name) {
    try {
        if (out_name == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        if (fn_index >= project->functions.size()) return CDI_STATUS_UNSUPPORTED;
        const auto& callees = project->functions[fn_index].callees;
        if (callee_index >= callees.size()) return CDI_STATUS_UNSUPPORTED;
        std::memset(out_name, 0, sizeof(*out_name));
        out_name->size = (uint32_t)sizeof(cdi_name_info);
        copy_str(out_name->name, sizeof(out_name->name), callees[callee_index]);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_function_count(cdi_project project, uint32_t* out_count) {
    try {
        if (out_count == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        *out_count = (uint32_t)project->functions.size();
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_function(cdi_project project, uint32_t index,
                                                     cdi_function_info* out_function) {
    try {
        if (out_function == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        if (index >= project->functions.size()) return CDI_STATUS_UNSUPPORTED;
        const auto& fn = project->functions[index];
        std::memset(out_function, 0, sizeof(*out_function));
        out_function->size           = (uint32_t)sizeof(cdi_function_info);
        out_function->line           = fn.line;
        out_function->column         = fn.column;
        out_function->is_static      = fn.is_static ? 1u : 0u;
        out_function->param_count    = (uint32_t)fn.params.size();
        out_function->reads_globals  = fn.reads_globals;
        out_function->writes_globals = fn.writes_globals;
        out_function->calls          = fn.calls;
        copy_str(out_function->name,        sizeof(out_function->name),        fn.name);
        copy_str(out_function->return_type, sizeof(out_function->return_type), fn.return_type);
        copy_str(out_function->file,        sizeof(out_function->file),        fn.file);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_param(cdi_project project, uint32_t fn_index,
                                                  uint32_t p_index, cdi_param_info* out_param) {
    try {
        if (out_param == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        if (fn_index >= project->functions.size()) return CDI_STATUS_UNSUPPORTED;
        const auto& fn = project->functions[fn_index];
        if (p_index >= fn.params.size()) return CDI_STATUS_UNSUPPORTED;
        const auto& p = fn.params[p_index];
        std::memset(out_param, 0, sizeof(*out_param));
        out_param->size       = (uint32_t)sizeof(cdi_param_info);
        out_param->is_pointer = p.is_pointer ? 1u : 0u;
        copy_str(out_param->name, sizeof(out_param->name), p.name);
        copy_str(out_param->type, sizeof(out_param->type), p.type);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

}  // extern "C"

//==============================================================================
// Proof that the Core -> Engine link is real.
//
// If Core were not linked in, this would not compile. That is precisely the dependency
// chain M0 exists to demonstrate:   Core -> Engine -> EngineCli.
//==============================================================================
// M18E - the Test Plan (arguments, recommended values, requirements, source)
//==============================================================================
namespace {

const cdi::engine::FunctionPlan* find_plan(cdi_project p, const char* cut) {
    if (cut == nullptr) return nullptr;
    auto it = p->plans.find(std::string(cut));
    return it == p->plans.end() ? nullptr : &it->second;
}

}  // namespace

CDI_API cdi_status CDI_CALL cdi_project_plan_function(cdi_project project, const char* unit_path,
                                                      const char* cut_name) {
    try {
        if (unit_path == nullptr || cut_name == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        cdi::engine::FunctionPlan fp;
        std::string err;
        if (!cdi::engine::plan_function(unit_path, project->include_dirs, cut_name, fp, err))
            return CDI_STATUS_UNSUPPORTED;
        project->plans[std::string(cut_name)] = std::move(fp);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_plan(cdi_project project, const char* cut_name, cdi_plan_info* out_plan) {
    try {
        if (out_plan == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        const auto* p = find_plan(project, cut_name);
        if (p == nullptr) return CDI_STATUS_UNSUPPORTED;
        // Same size discipline as cdi_project_get_analysis_summary: capture the caller's size
        // before writing, bound the clear by it, and report back the bytes actually populated.
        const uint32_t caller_size = out_plan->size;
        const size_t legacy_size = offsetof(cdi_plan_info, defensive_branches);   /* pre-minor-16 */
        const size_t writable =
            caller_size == 0 ? legacy_size
                             : (caller_size < sizeof(cdi_plan_info) ? (size_t)caller_size
                                                                    : sizeof(cdi_plan_info));
        std::memset(out_plan, 0, writable);
        #define CDI_SET_PLAN(field, value)                                                    \
            do {                                                                              \
                if (offsetof(cdi_plan_info, field) + sizeof(out_plan->field) <= writable)     \
                    out_plan->field = (value);                                                \
            } while (0)
        CDI_SET_PLAN(defensive_branches, (uint32_t)p->defensive_branches);   /* minor 16 */
        CDI_SET_PLAN(defensive_loops,    (uint32_t)p->defensive_loops);
        CDI_SET_PLAN(coverage_statements, (uint32_t)p->cov_statements);      /* minor 17 */
        CDI_SET_PLAN(coverage_decisions,  (uint32_t)p->cov_decisions);
        CDI_SET_PLAN(coverage_branches,   (uint32_t)p->cov_branches);
        CDI_SET_PLAN(coverage_conditions, (uint32_t)p->cov_conditions);
        CDI_SET_PLAN(coverage_available,  p->cov_available ? 1u : 0u);
        out_plan->size                = (uint32_t)writable;
        out_plan->param_count         = (uint32_t)p->params.size();
        out_plan->requirement_count   = (uint32_t)p->requirements.size();
        out_plan->global_input_count  = (uint32_t)p->global_inputs.size();
        out_plan->global_output_count = (uint32_t)p->global_outputs.size();
        out_plan->external_dep_count  = (uint32_t)p->external_deps.size();
        out_plan->unsupported_count   = (uint32_t)p->unsupported.size();
        out_plan->branches            = p->branches;
        out_plan->loops               = p->loops;
        out_plan->switches            = p->switches;
        out_plan->boolean_exprs       = p->boolean_exprs;
        out_plan->error_paths         = p->error_paths;
        out_plan->has_return          = p->has_return ? 1u : 0u;
        out_plan->source_line         = p->start_line;
        out_plan->source_bytes        = (uint32_t)p->source.size() + 1u;
        copy_str(out_plan->function, sizeof(out_plan->function), p->function);
        copy_str(out_plan->file, sizeof(out_plan->file), p->file);
        copy_str(out_plan->signature, sizeof(out_plan->signature), p->signature);
        copy_str(out_plan->oracle_class, sizeof(out_plan->oracle_class), p->oracle_class);
        copy_str(out_plan->oracle_reason, sizeof(out_plan->oracle_reason), p->oracle_reason);
        #undef CDI_SET_PLAN
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_plan_param(cdi_project project, const char* cut_name,
                                                       uint32_t index, cdi_plan_param* out_param) {
    try {
        if (out_param == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        const auto* p = find_plan(project, cut_name);
        if (p == nullptr || index >= p->params.size()) return CDI_STATUS_UNSUPPORTED;
        const auto& pp = p->params[index];
        std::memset(out_param, 0, sizeof(*out_param));
        out_param->size        = (uint32_t)sizeof(cdi_plan_param);
        out_param->value_count = (uint32_t)pp.values.size();
        copy_str(out_param->name, sizeof(out_param->name), pp.name);
        copy_str(out_param->type_text, sizeof(out_param->type_text), pp.type_text);
        copy_str(out_param->role, sizeof(out_param->role), pp.role);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_plan_param_value(cdi_project project, const char* cut_name,
                                                             uint32_t param_index, uint32_t value_index,
                                                             cdi_name_info* out_value) {
    try {
        if (out_value == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        const auto* p = find_plan(project, cut_name);
        if (p == nullptr || param_index >= p->params.size()) return CDI_STATUS_UNSUPPORTED;
        const auto& vals = p->params[param_index].values;
        if (value_index >= vals.size()) return CDI_STATUS_UNSUPPORTED;
        std::memset(out_value, 0, sizeof(*out_value));
        out_value->size = (uint32_t)sizeof(cdi_name_info);
        copy_str(out_value->name, sizeof(out_value->name), vals[value_index]);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_plan_requirement(cdi_project project, const char* cut_name,
                                                             uint32_t index, cdi_plan_requirement* out_req) {
    try {
        if (out_req == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        const auto* p = find_plan(project, cut_name);
        if (p == nullptr || index >= p->requirements.size()) return CDI_STATUS_UNSUPPORTED;
        const auto& r = p->requirements[index];
        std::memset(out_req, 0, sizeof(*out_req));
        out_req->size        = (uint32_t)sizeof(cdi_plan_requirement);
        out_req->value_count = (uint32_t)r.values.size();
        copy_str(out_req->category, sizeof(out_req->category), r.category);
        copy_str(out_req->description, sizeof(out_req->description), r.description);
        copy_str(out_req->rationale, sizeof(out_req->rationale), r.rationale);
        copy_str(out_req->inputs, sizeof(out_req->inputs), r.inputs);
        copy_str(out_req->stubs, sizeof(out_req->stubs), r.stubs);
        copy_str(out_req->assertion, sizeof(out_req->assertion), r.assertion);
        copy_str(out_req->target, sizeof(out_req->target), r.target);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_plan_external(cdi_project project, const char* cut_name,
                                                          uint32_t index, cdi_name_info* out_name) {
    try {
        if (out_name == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        const auto* p = find_plan(project, cut_name);
        if (p == nullptr || index >= p->external_deps.size()) return CDI_STATUS_UNSUPPORTED;
        std::memset(out_name, 0, sizeof(*out_name));
        out_name->size = (uint32_t)sizeof(cdi_name_info);
        copy_str(out_name->name, sizeof(out_name->name), p->external_deps[index]);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_plan_global(cdi_project project, const char* cut_name,
                                                        uint32_t index, uint32_t outputs, cdi_name_info* out_name) {
    try {
        if (out_name == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        const auto* p = find_plan(project, cut_name);
        if (p == nullptr) return CDI_STATUS_UNSUPPORTED;
        const auto& v = outputs ? p->global_outputs : p->global_inputs;
        if (index >= v.size()) return CDI_STATUS_UNSUPPORTED;
        std::memset(out_name, 0, sizeof(*out_name));
        out_name->size = (uint32_t)sizeof(cdi_name_info);
        copy_str(out_name->name, sizeof(out_name->name), v[index]);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_plan_source(cdi_project project, const char* cut_name,
                                                        char* buf, uint32_t buf_size, uint32_t* out_size) {
    try {
        if (out_size == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        const auto* p = find_plan(project, cut_name);
        if (p == nullptr) return CDI_STATUS_UNSUPPORTED;
        *out_size = (uint32_t)p->source.size() + 1u;
        if (buf == nullptr) return CDI_STATUS_OK;
        if (buf_size < *out_size) return CDI_STATUS_INVALID_ARGUMENT;
        std::memcpy(buf, p->source.c_str(), p->source.size() + 1);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

//==============================================================================
// M18D - test generation + TestCase reading (everything up to "ready to run")
//==============================================================================
namespace {

// Look up a CUT's generated tests, and optionally one case within them.
const cdi::engine::GeneratedTests* find_tests(cdi_project p, const char* cut) {
    if (cut == nullptr) return nullptr;
    auto it = p->tests.find(std::string(cut));
    return it == p->tests.end() ? nullptr : &it->second;
}
const cdi::testmodel::TestCase* find_case(cdi_project p, const char* cut, uint32_t i) {
    const auto* g = find_tests(p, cut);
    if (g == nullptr || i >= g->project.cases.size()) return nullptr;
    return &g->project.cases[i];
}

}  // namespace

CDI_API cdi_status CDI_CALL cdi_project_get_include_dir_count(cdi_project project, uint32_t* out_count) {
    try {
        if (out_count == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        *out_count = (uint32_t)project->include_dirs.size();
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_include_dir(cdi_project project, uint32_t index,
                                                        cdi_path_info* out_path) {
    try {
        if (out_path == nullptr || out_path->size < sizeof(cdi_path_info))
            return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        if (index >= project->include_dirs.size()) return CDI_STATUS_UNSUPPORTED;
        // Order is preserved: the search path is ORDERED, and reporting it unordered would describe
        // a configuration that resolves headers differently from the one actually used.
        copy_str(out_path->path, sizeof(out_path->path), project->include_dirs[index]);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_unstubbable_count(cdi_project project, const char* cut_name,
                                                              uint32_t* out_count) {
    try {
        if (out_count == nullptr || cut_name == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        *out_count = 0;
        auto it = project->tests.find(std::string(cut_name));
        if (it == project->tests.end()) return CDI_STATUS_UNSUPPORTED;
        *out_count = (uint32_t)it->second.unstubbable_externals.size();
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_unstubbable(cdi_project project, const char* cut_name,
                                                        uint32_t index, cdi_name_info* out_name) {
    try {
        if (out_name == nullptr || cut_name == nullptr || out_name->size < sizeof(cdi_name_info))
            return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        auto it = project->tests.find(std::string(cut_name));
        if (it == project->tests.end()) return CDI_STATUS_UNSUPPORTED;
        if (index >= it->second.unstubbable_externals.size()) return CDI_STATUS_UNSUPPORTED;
        copy_str(out_name->name, sizeof(out_name->name), it->second.unstubbable_externals[index]);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_set_expected_return(cdi_project project, const char* cut_name,
                                                            const char* test_name, int64_t expected) {
    try {
        if (cut_name == nullptr || test_name == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        auto it = project->tests.find(std::string(cut_name));
        if (it == project->tests.end()) return CDI_STATUS_UNSUPPORTED;
        std::string err;
        if (!cdi::engine::set_expected_return(it->second, std::string(test_name),
                                              (long long)expected, err))
            return CDI_STATUS_UNSUPPORTED;
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_set_coverage(cdi_project project, uint32_t enabled) {
    try {
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        project->coverage_enabled = (enabled != 0u);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_generate_tests(cdi_project project, const char* unit_path,
                                                       const char* cut_name, uint32_t* out_count) {
    try {
        if (unit_path == nullptr || cut_name == nullptr || out_count == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        *out_count = 0;
        cdi::engine::GeneratedTests g;
        std::string err;
        if (!cdi::engine::generate_tests(unit_path, project->include_dirs, cut_name, g, err,
                                         project->coverage_enabled))
            return CDI_STATUS_UNSUPPORTED;
        // WI-05: REGENERATION MUST NOT DESTROY USER WORK.
        //
        // Everything the engine produces is safe to replace. What is NOT safe to replace is the
        // part a human authored: an expected value they corrected is the only thing in the suite
        // that encodes what the code SHOULD do. Overwriting it with what the code currently DOES
        // converts a real oracle into a tautology - silently, and in the direction of green.
        //
        // The previous generation for this CUT is already here, so this needs no new ABI surface.
        // Preservation is field-level: edited fields survive, everything else takes the engine's
        // new value, so an edit is not a decision to stop receiving improvements.
        if (const cdi::engine::GeneratedTests* prev = find_tests(project, cut_name))
            cdi::testmodel::preserve_edits(g.project, prev->project);

        // P2: capture the declared toolchain so EXECUTION builds the harness with the same compiler,
        // defines and flags the user configured - retained on the generated tests exactly as
        // include_dirs are, so a later run needs no re-configuration.
        g.backend_id     = project->backend_id;
        g.compiler_path  = project->compiler_path;
        g.defines        = project->defines;
        g.compiler_flags = project->compiler_flags;

        *out_count = (uint32_t)g.project.cases.size();
        project->tests[std::string(cut_name)] = std::move(g);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_test_count(cdi_project project, const char* cut_name, uint32_t* out_count) {
    try {
        if (out_count == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        const auto* g = find_tests(project, cut_name);
        *out_count = g == nullptr ? 0u : (uint32_t)g->project.cases.size();
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_test(cdi_project project, const char* cut_name,
                                                 uint32_t index, cdi_test_info* out_test) {
    try {
        if (out_test == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        const auto* c = find_case(project, cut_name, index);
        if (c == nullptr) return CDI_STATUS_UNSUPPORTED;

        // SIZE CONTRACT (D-06). This previously memset and wrote sizeof(cdi_test_info) - the
        // ENGINE's size - into a buffer the CALLER owns. That was harmless only while the struct
        // never grew; appending the minor-22 fields would have turned it into a buffer overrun of
        // an older caller, writing past the end of a struct compiled against minor 21.
        //
        // Bound everything by the caller's declared size instead. A zero `size` means a caller from
        // before the field existed, so fall back to the layout as it stood then.
        const std::size_t legacy_size = offsetof(cdi_test_info, origin);
        const std::uint32_t caller_size = out_test->size;
        const std::size_t writable =
            caller_size == 0 ? legacy_size
                             : (caller_size < sizeof(cdi_test_info) ? (std::size_t)caller_size
                                                                    : sizeof(cdi_test_info));

        std::memset(out_test, 0, writable);

        #define CDI_SET_TEST(field, value)                                                        \
            do {                                                                                  \
                if (offsetof(cdi_test_info, field) + sizeof(out_test->field) <= writable)         \
                    out_test->field = (value);                                                    \
            } while (0)
        #define CDI_STR_TEST(field, value)                                                        \
            do {                                                                                  \
                if (offsetof(cdi_test_info, field) + sizeof(out_test->field) <= writable)         \
                    copy_str(out_test->field, sizeof(out_test->field), (value));                  \
            } while (0)

        CDI_SET_TEST(size,                  (uint32_t)writable);   // bytes actually populated
        CDI_SET_TEST(id,                    (uint32_t)c->id);
        CDI_SET_TEST(input_count,           (uint32_t)c->inputs.size());
        CDI_SET_TEST(stub_count,            (uint32_t)c->stubs.size());
        CDI_SET_TEST(expected_global_count, (uint32_t)c->oracle.expected_globals.size());
        CDI_SET_TEST(has_expected_return,   c->oracle.has_expected_return ? 1u : 0u);
        CDI_SET_TEST(expected_return,       (int64_t)c->oracle.expected_return);
        CDI_SET_TEST(oracle_class,          (uint32_t)c->oracle.classification);
        CDI_SET_TEST(oracle_kind,           (uint32_t)c->oracle.kind);
        CDI_SET_TEST(last_result,           (uint32_t)c->last_result);
        CDI_SET_TEST(requirement_count,     (uint32_t)c->requirement_links.size());
        CDI_STR_TEST(name,                  c->name);
        CDI_STR_TEST(cut,                   c->cut);
        CDI_STR_TEST(category,              c->category);
        CDI_STR_TEST(justification,         c->justification);
        CDI_STR_TEST(oracle_reason,         c->oracle.reason);

        // minor 22 - identity and ownership.
        CDI_SET_TEST(origin,                (uint32_t)c->origin);
        CDI_SET_TEST(enabled,               c->enabled ? 1u : 0u);
        CDI_STR_TEST(stable_key,            c->stable_key);
        CDI_STR_TEST(uid,                   c->uid);

        #undef CDI_SET_TEST
        #undef CDI_STR_TEST
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_test_input(cdi_project project, const char* cut_name,
                                                       uint32_t test_index, uint32_t input_index,
                                                       cdi_test_input* out_input) {
    try {
        if (out_input == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        const auto* c = find_case(project, cut_name, test_index);
        if (c == nullptr || input_index >= c->inputs.size()) return CDI_STATUS_UNSUPPORTED;
        const auto& in = c->inputs[input_index];
        std::memset(out_input, 0, sizeof(*out_input));
        out_input->size = (uint32_t)sizeof(cdi_test_input);
        out_input->kind = in.kind == cdi::testmodel::InputValue::Kind::Global ? 1u : 0u;
        copy_str(out_input->target, sizeof(out_input->target), in.target);
        copy_str(out_input->type_text, sizeof(out_input->type_text), in.type_text);
        copy_str(out_input->value, sizeof(out_input->value), in.value);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_test_stub(cdi_project project, const char* cut_name,
                                                      uint32_t test_index, uint32_t stub_index,
                                                      cdi_test_stub* out_stub) {
    try {
        if (out_stub == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        const auto* c = find_case(project, cut_name, test_index);
        if (c == nullptr || stub_index >= c->stubs.size()) return CDI_STATUS_UNSUPPORTED;
        const auto& s = c->stubs[stub_index];
        std::memset(out_stub, 0, sizeof(*out_stub));
        out_stub->size                = (uint32_t)sizeof(cdi_test_stub);
        out_stub->configure_return    = s.configure_return ? 1u : 0u;
        out_stub->return_value        = (int64_t)s.return_value;
        out_stub->expect_called       = s.expect_called ? 1u : 0u;
        out_stub->expected_call_count = (int64_t)s.expected_call_count;
        copy_str(out_stub->name, sizeof(out_stub->name), s.name);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_test_expected_global(cdi_project project, const char* cut_name,
                                                                 uint32_t test_index, uint32_t global_index,
                                                                 cdi_test_expected_global* out_global) {
    try {
        if (out_global == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        const auto* c = find_case(project, cut_name, test_index);
        if (c == nullptr || global_index >= c->oracle.expected_globals.size()) return CDI_STATUS_UNSUPPORTED;
        const auto& g = c->oracle.expected_globals[global_index];
        std::memset(out_global, 0, sizeof(*out_global));
        out_global->size  = (uint32_t)sizeof(cdi_test_expected_global);
        out_global->value = (int64_t)g.second;
        copy_str(out_global->name, sizeof(out_global->name), g.first);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_test_requirement(cdi_project project, const char* cut_name,
                                                             uint32_t test_index, uint32_t req_index,
                                                             cdi_name_info* out_req) {
    try {
        if (out_req == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        const auto* c = find_case(project, cut_name, test_index);
        if (c == nullptr || req_index >= c->requirement_links.size()) return CDI_STATUS_UNSUPPORTED;
        std::memset(out_req, 0, sizeof(*out_req));
        out_req->size = (uint32_t)sizeof(cdi_name_info);
        copy_str(out_req->name, sizeof(out_req->name), c->requirement_links[req_index]);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_test_harness(cdi_project project, const char* cut_name,
                                                         char* buf, uint32_t buf_size, uint32_t* out_size) {
    try {
        if (out_size == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        const auto* g = find_tests(project, cut_name);
        if (g == nullptr) return CDI_STATUS_UNSUPPORTED;
        *out_size = (uint32_t)g->harness.size() + 1u;          /* incl. NUL */
        if (buf == nullptr) return CDI_STATUS_OK;              /* size query */
        if (buf_size < *out_size) return CDI_STATUS_INVALID_ARGUMENT;
        std::memcpy(buf, g->harness.c_str(), g->harness.size() + 1);
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

namespace {
// The set of probe ids any test hit in the last run - the union of every case's covered_blocks.
// Empty before a run (or when coverage was not instrumented), which is why a point then reports
// hit=0: "not measured", not "not covered".
std::unordered_set<std::uint32_t> aggregate_hit_ids(const cdi::engine::GeneratedTests& g) {
    std::unordered_set<std::uint32_t> hit;
    for (const auto& tc : g.project.cases)
        for (std::uint32_t id : tc.coverage.covered_blocks) hit.insert(id);
    return hit;
}
}  // namespace

CDI_API cdi_status CDI_CALL cdi_project_get_coverage_point_count(cdi_project project,
                                                                 const char* cut_name,
                                                                 uint32_t* out_count) {
    try {
        if (out_count == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        const auto* g = find_tests(project, cut_name);
        if (g == nullptr) return CDI_STATUS_UNSUPPORTED;
        *out_count = (uint32_t)g->coverage_plan.points.size();
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_coverage_point(cdi_project project, const char* cut_name,
                                                           uint32_t index,
                                                           cdi_coverage_point* out_point) {
    try {
        if (out_point == nullptr || out_point->size < sizeof(cdi_coverage_point))
            return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        const auto* g = find_tests(project, cut_name);
        if (g == nullptr) return CDI_STATUS_UNSUPPORTED;
        if (index >= g->coverage_plan.points.size()) return CDI_STATUS_UNSUPPORTED;

        const cdi::coverage::CoveragePoint& p = g->coverage_plan.points[index];
        const std::unordered_set<std::uint32_t> hit = aggregate_hit_ids(*g);

        std::memset(out_point, 0, sizeof(*out_point));
        out_point->size = (uint32_t)sizeof(cdi_coverage_point);
        out_point->id   = p.id;
        out_point->kind = (uint32_t)p.kind;   // PointKind order matches the ABI kind values
        out_point->line = p.line;
        out_point->hit  = hit.count(p.id) ? 1u : 0u;
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_test_coverage_count(cdi_project project, const char* cut_name,
                                                                uint32_t test_index, uint32_t* out_count) {
    try {
        if (out_count == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        const cdi::testmodel::TestCase* tc = find_case(project, cut_name, test_index);
        if (tc == nullptr) return CDI_STATUS_UNSUPPORTED;
        *out_count = (uint32_t)tc->coverage.covered_blocks.size();
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_get_test_covered_id(cdi_project project, const char* cut_name,
                                                            uint32_t test_index, uint32_t index,
                                                            uint32_t* out_id) {
    try {
        if (out_id == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        const cdi::testmodel::TestCase* tc = find_case(project, cut_name, test_index);
        if (tc == nullptr) return CDI_STATUS_UNSUPPORTED;
        if (index >= tc->coverage.covered_blocks.size()) return CDI_STATUS_UNSUPPORTED;
        *out_id = tc->coverage.covered_blocks[index];
        return CDI_STATUS_OK;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_save_tests(cdi_project project, const char* cut_name, const char* path) {
    try {
        if (path == nullptr) return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        const auto* g = find_tests(project, cut_name);
        if (g == nullptr) return CDI_STATUS_UNSUPPORTED;
        std::string json = cdi::testmodel::serialize(g->project);
        std::ofstream f(path, std::ios::binary);
        if (!f) return CDI_STATUS_INTERNAL_ERROR;
        f.write(json.data(), (std::streamsize)json.size());
        return f.good() ? CDI_STATUS_OK : CDI_STATUS_INTERNAL_ERROR;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_run_tests(cdi_project project, const char* cut_name,
                                                  const char* backend_id, cdi_run_summary* out_summary) {
    try {
        // An EXACT size match used to be required here, which quietly forbade the one thing the
        // size prefix exists for: appending a field would have rejected every already-compiled
        // caller with INVALID_ARGUMENT. Accept anything from the original layout upward and bound
        // the writes, exactly as the other getters now do.
        const size_t legacy_size = offsetof(cdi_run_summary, coverage_available);
        if (out_summary == nullptr || out_summary->size < legacy_size)
            return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        if (cut_name == nullptr) return CDI_STATUS_INVALID_ARGUMENT;

        // Non-const: running WRITES verdicts back into the retained test cases. That is the whole
        // point - after this call cdi_project_get_test reports a real last_result.
        auto it = project->tests.find(std::string(cut_name));
        if (it == project->tests.end()) return CDI_STATUS_UNSUPPORTED;

        const uint32_t caller_size = out_summary->size;
        const size_t writable = caller_size < sizeof(cdi_run_summary) ? (size_t)caller_size
                                                                      : sizeof(cdi_run_summary);
        std::memset(out_summary, 0, writable);
        out_summary->size = (uint32_t)writable;
        #define CDI_SET_RUN(field, value)                                                     \
            do {                                                                              \
                if (offsetof(cdi_run_summary, field) + sizeof(out_summary->field) <= writable) \
                    out_summary->field = (value);                                             \
            } while (0)

        cdi::engine::RunSummary rs;
        std::string err;
        const bool ok = cdi::engine::run_tests(it->second, backend_id == nullptr ? "" : backend_id,
                                               rs, err);

        // The summary is filled in either way: a run that could not start still reports WHICH
        // backend was tried and WHY it did not run. Losing that on the error path would leave the
        // caller with a status code and no diagnosis.
        out_summary->ran         = rs.ran ? 1u : 0u;
        out_summary->total       = rs.total;
        out_summary->passed      = rs.passed;
        out_summary->failed      = rs.failed;
        out_summary->regressions = rs.regressions;
        copy_str(out_summary->backend_id, sizeof(out_summary->backend_id), rs.backend_id);
        copy_str(out_summary->detail, sizeof(out_summary->detail), ok ? rs.detail : err);

        // MEASURED coverage (minor 18). Absent is not the same as zero, so `coverage_available`
        // carries that distinction rather than leaving a caller to guess from a 0/0.
        CDI_SET_RUN(coverage_available,       rs.coverage_available ? 1u : 0u);
        CDI_SET_RUN(coverage_statements,      rs.cov_statements);
        CDI_SET_RUN(coverage_statements_hit,  rs.cov_statements_hit);
        CDI_SET_RUN(coverage_decisions,       rs.cov_decisions);
        CDI_SET_RUN(coverage_decisions_hit,   rs.cov_decisions_hit);
        CDI_SET_RUN(coverage_branches,        rs.cov_branches);
        CDI_SET_RUN(coverage_branches_hit,    rs.cov_branches_hit);
        CDI_SET_RUN(coverage_conditions,      rs.cov_conditions);
        CDI_SET_RUN(coverage_conditions_hit,  rs.cov_conditions_hit);
        #undef CDI_SET_RUN

        return ok ? CDI_STATUS_OK : CDI_STATUS_UNSUPPORTED;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_record_golden(cdi_project project, const char* cut_name,
                                                      const char* backend_id, cdi_run_summary* out_summary) {
    try {
        // Same relaxation as cdi_project_run_tests: an exact-size requirement forbids appending.
        if (out_summary == nullptr ||
            out_summary->size < offsetof(cdi_run_summary, coverage_available))
            return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        if (cut_name == nullptr) return CDI_STATUS_INVALID_ARGUMENT;

        auto it = project->tests.find(std::string(cut_name));
        if (it == project->tests.end()) return CDI_STATUS_UNSUPPORTED;

        const uint32_t size = out_summary->size;
        std::memset(out_summary, 0, sizeof(*out_summary));
        out_summary->size = size;

        cdi::engine::RunSummary rs;
        std::string err;
        const bool ok = cdi::engine::record_golden(it->second, backend_id == nullptr ? "" : backend_id,
                                                   rs, err);

        out_summary->ran    = rs.ran ? 1u : 0u;
        out_summary->total  = rs.total;
        out_summary->passed = rs.passed;   // cases that now carry a baseline
        copy_str(out_summary->backend_id, sizeof(out_summary->backend_id), rs.backend_id);
        copy_str(out_summary->detail, sizeof(out_summary->detail), ok ? rs.detail : err);

        return ok ? CDI_STATUS_OK : CDI_STATUS_UNSUPPORTED;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

CDI_API cdi_status CDI_CALL cdi_project_load_golden(cdi_project project, const char* cut_name,
                                                    const char* path, cdi_run_summary* out_summary) {
    try {
        // Same relaxation as cdi_project_run_tests: an exact-size requirement forbids appending.
        if (out_summary == nullptr ||
            out_summary->size < offsetof(cdi_run_summary, coverage_available))
            return CDI_STATUS_INVALID_ARGUMENT;
        if (!is_live(project)) return CDI_STATUS_INVALID_HANDLE;
        if (cut_name == nullptr || path == nullptr) return CDI_STATUS_INVALID_ARGUMENT;

        auto it = project->tests.find(std::string(cut_name));
        if (it == project->tests.end()) return CDI_STATUS_UNSUPPORTED;

        const uint32_t size = out_summary->size;
        std::memset(out_summary, 0, sizeof(*out_summary));
        out_summary->size = size;

        cdi::engine::RunSummary rs;
        std::string err;
        const bool ok = cdi::engine::import_golden(it->second, path, rs, err);

        out_summary->ran    = rs.ran ? 1u : 0u;
        out_summary->total  = rs.total;
        out_summary->passed = rs.passed;   // cases that received a baseline
        copy_str(out_summary->detail, sizeof(out_summary->detail), ok ? rs.detail : err);

        return ok ? CDI_STATUS_OK : CDI_STATUS_UNSUPPORTED;
    } catch (...) { return CDI_STATUS_INTERNAL_ERROR; }
}

//==============================================================================
namespace {
[[maybe_unused]] const cdi::core::Version kCoreVersion = cdi::core::version();
}
