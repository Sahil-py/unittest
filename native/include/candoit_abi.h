/*==============================================================================
  candoit_abi.h - the CanDoIt Engine public ABI.

  THIS IS THE ONLY HEADER CONSUMED BY C#.

  It is a CONTRACT, not a view of our internals. Everything inside the DLL is free
  to change forever. Everything in this file is frozen forever.

  Governing document: native/docs/ABI.md. That document defines policy; this file
  merely implements it. If the two ever disagree, ABI.md wins and this file is wrong.

  ---------------------------------------------------------------------------
  HARD CONSTRAINTS (each is mechanically enforced, not merely intended)
  ---------------------------------------------------------------------------
    * C99 compatible          - CI compiles this header with a C compiler. That is the
                                mechanical proof that no C++ has leaked into the boundary.
                                You cannot smuggle a std::string past a C compiler.
    * extern "C"              - no name mangling.
    * Opaque handles only     - the caller never sees a struct definition it can poke.
    * POD only                - no classes, no templates, no exceptions, no STL.
    * Fixed-width types only  - no bool, no long, no size_t, no wchar_t. Their sizes
                                vary across compilers/platforms; that is an ABI break
                                waiting for a port.
    * Size-prefixed structs   - every struct starts with uint32_t size. This is the Win32
                                pattern; it has survived 30 years and it lets us append
                                fields FOREVER without breaking a deployed binary.
    * No pointers inside      - buffers use uint32_t OFFSETS. A buffer full of absolute
      returned buffers          addresses cannot be copied, cached, or made deterministic.

  ---------------------------------------------------------------------------
  M0 SCOPE
  ---------------------------------------------------------------------------
  Three functions. No parser, no project scanning, no business logic. The purpose of
  this milestone is to prove the boundary itself works end-to-end before a single
  feature is built on top of it.

    cdi_get_abi_version()      - the version handshake
    cdi_engine_initialize()    - create an engine instance
    cdi_engine_shutdown()      - destroy it

  ==============================================================================*/

#ifndef CANDOIT_ABI_H
#define CANDOIT_ABI_H

#include <stdint.h>   /* fixed-width types. C99. */
#include <stddef.h>   /* offsetof */

#ifdef __cplusplus
extern "C" {
#endif

/*==============================================================================
  Calling convention & export macros
  ============================================================================*/

/* On x64 Windows there is exactly ONE calling convention - __cdecl, __stdcall and
   __fastcall all collapse to the same thing. So today this is a no-op.

   We declare it anyway, for three reasons:
     1. C#'s DllImport DEFAULT is CallingConvention.Winapi, which is StdCall on Windows.
        On x64 it happens not to matter - which means the bug lies DORMANT.
     2. It stops being a no-op the moment the architecture changes (x86, or a future
        target). A Cdecl/StdCall mismatch corrupts the stack, and the crash appears
        very far from its cause.
     3. It costs one #define.

   C# MUST declare CallingConvention.Cdecl on every DllImport. */
#if defined(_WIN32)
#  define CDI_CALL __cdecl
#else
#  define CDI_CALL
#endif

#if defined(_WIN32)
#  if defined(CDI_BUILDING_ENGINE)
#    define CDI_API __declspec(dllexport)
#  else
#    define CDI_API __declspec(dllimport)
#  endif
#else
#  define CDI_API
#endif

/*==============================================================================
  ABI version
  ============================================================================*/

/* MAJOR - breaking. Incompatible. This is a promise we intend NEVER to make.
   MINOR - additive. Always backward compatible. This is the path, forever.

   Compatibility rule, and it is the only one that matters:

       A consumer built against major.minor may load an engine reporting M.m
       IFF   M == major   AND   m >= minor

   Every foreseeable capability (MISRA, metrics, docs, refactoring, coverage) arrives
   as a new "kind" value on an existing entry point - which is a MINOR bump. If we ever
   find ourselves reaching for MAJOR, that is a signal we designed the wrong SHAPE,
   not that we need a new version. */
#define CDI_ABI_VERSION_MAJOR  1
#define CDI_ABI_VERSION_MINOR  24  /* + coverage MAP (source overlay): cdi_project_get_coverage_point
                                      exposes each probe's source line, kind, and whether a run hit
                                      it - the per-line data a source-coverage overlay needs. Until
                                      now only aggregate COUNTS crossed the ABI; the map that locates
                                      coverage in the source did not. Prior minor: toolchain config. */

#define CDI_ABI_VERSION_PACK(maj, min)  ( ((uint32_t)(maj) << 16) | (uint32_t)(min) )
#define CDI_ABI_VERSION_MAJOR_OF(v)     ( (uint32_t)(v) >> 16 )
#define CDI_ABI_VERSION_MINOR_OF(v)     ( (uint32_t)(v) & 0xFFFFu )

#define CDI_ABI_VERSION \
    CDI_ABI_VERSION_PACK(CDI_ABI_VERSION_MAJOR, CDI_ABI_VERSION_MINOR)

/*==============================================================================
  Status codes

  NOTE THE DISTINCTION - it matters more than it looks:

    cdi_status   = "THE CALL failed."          (bad handle, unsupported kind, OOM)
    Diagnostic   = "THE USER'S CODE has a problem."  (parse error, MISRA violation)

  A MISRA violation is NOT an ABI failure. The call SUCCEEDED - it successfully found
  problems. Findings will come back as Diagnostic DATA inside a result buffer (ADR-008),
  never as a status code. Conflating these is how tools end up unable to report 500
  findings because they modelled findings as errors.
  ============================================================================*/

typedef int32_t cdi_status;

#define CDI_STATUS_OK                    0   /* success */
#define CDI_STATUS_INTERNAL_ERROR        1   /* an exception was caught at the boundary */
#define CDI_STATUS_INVALID_ARGUMENT      2   /* null/garbage argument */
#define CDI_STATUS_INVALID_HANDLE        3   /* handle is null, stale, or not ours */
#define CDI_STATUS_OUT_OF_MEMORY         4
#define CDI_STATUS_ABI_VERSION_MISMATCH  5   /* caller's ABI version is incompatible */
#define CDI_STATUS_UNSUPPORTED           6   /* unknown kind / not built in this engine */
#define CDI_STATUS_NOT_INITIALIZED       7

/*==============================================================================
  Opaque handles

  RULE:  Handles are for LIFETIMES.  Buffers are for DATA.  EntityId is for IDENTITY.

  There will NEVER be a cdi_function, cdi_type or cdi_symbol handle. Three reasons,
  each independently fatal:

    1. PERFORMANCE. A per-entity handle invites GetName(h), GetParamCount(h),
       GetParam(h,i)... On a 100k-function project that is millions of managed<->native
       transitions. We would have built a native engine and then throttled it
       through a straw.
    2. A SECOND IDENTITY SYSTEM. The IDM already defines identity: EntityId. Two
       identity systems drift, and reconciling them becomes a permanent tax.
    3. DANGLING. Records are immutable per revision (ADR-006). A re-parse supersedes
       the revision - and every entity handle C# holds instantly points at nothing.

  Bulk model data will cross ONCE, as a flat buffer. C# addresses entities by EntityId.
  ============================================================================*/

typedef struct cdi_engine_s* cdi_engine;   /* opaque. The struct is never defined here. */

/*==============================================================================
  Engine configuration

  Demonstrates the size-prefix pattern from day one, even though M0 needs no fields.
  That is deliberate: the pattern must be established before there is anything at
  stake, not retrofitted once a customer is deployed.

  Caller sets .size = sizeof(cdi_engine_config). The engine checks it before reading
  any field beyond that offset. New fields are appended at the END, forever.
  ============================================================================*/

typedef struct cdi_engine_config {
    uint32_t size;          /* MUST be sizeof(cdi_engine_config). Always first. */
    uint32_t abi_version;   /* MUST be CDI_ABI_VERSION. The handshake. */

    /* Reserved for future use. Explicitly declared, NOT compiler-inserted padding:
       what is invisible cannot be reasoned about - and, critically, cannot be ZEROED.
       Uninitialised padding bytes are the nastiest determinism bug in C++ (a hashed
       struct differs run-to-run, and it presents as an unreproducible flake). */
    uint32_t reserved0;
    uint32_t reserved1;

    /* M1+ will append: thread_count, profile_blob, profile_blob_len, ... */
} cdi_engine_config;

/*==============================================================================
  Exports  (M0: three functions. That is the whole surface, for now.)
  ============================================================================*/

/* Returns the ABI version this DLL implements, packed as (major << 16) | minor.

   This is the ONLY function safe to call before initialization, and it is the first
   thing C# must call. It never fails and never throws. */
CDI_API uint32_t CDI_CALL cdi_get_abi_version(void);

/* Creates an engine instance.

   config    - may be NULL, in which case defaults are used.
               If non-NULL, config->size and config->abi_version are validated.
   out_engine- receives the handle. Never written unless the call returns CDI_STATUS_OK.

   Returns CDI_STATUS_OK on success.

   M0: allocates the handle and validates the handshake. It does no real work yet -
   which is precisely the point of this milestone. */
CDI_API cdi_status CDI_CALL cdi_engine_initialize(const cdi_engine_config* config,
                                                  cdi_engine*              out_engine);

/* Destroys an engine instance. Passing NULL is a NO-OP, not an error.
   After this returns, the handle is invalid; using it is undefined behaviour
   (debug builds detect it via a magic value and assert rather than corrupt silently). */
CDI_API cdi_status CDI_CALL cdi_engine_shutdown(cdi_engine engine);

/* Human-readable text for a status code. Never NULL. Static storage - do NOT free.
   For humans and logs. Never parse this; parse the status code. */
CDI_API const char* CDI_CALL cdi_status_message(cdi_status status);

/*==============================================================================
  M18A - Public Engine Facade  (ABI MINOR 1.1, additive)

  The gateway the UI needs to become the entrance to the unit-testing engine:
    - engine information + readiness
    - the compiler profiles the engine knows
    - the execution backends the engine can run through (M17 platform)
    - project CREATE / OPEN entry points (lifetime handles; NO parsing, generation,
      execution, coverage, or reporting yet - those are later M18 phases)

  All structs follow the size-prefix rule. All strings are fixed inline char arrays
  (POD, no pointers inside), so a returned struct is trivially copyable/marshalable.
  ============================================================================*/

/* Backend capability bits (mirror BackendCapabilities). */
#define CDI_CAP_BUILD     0x1u
#define CDI_CAP_EXECUTE   0x2u
#define CDI_CAP_ORACLE    0x4u
#define CDI_CAP_COVERAGE  0x8u

typedef struct cdi_engine_info {
    uint32_t size;             /* MUST be sizeof(cdi_engine_info) */
    uint32_t ready;            /* 1 = engine initialized and ready */
    uint32_t abi_major;
    uint32_t abi_minor;
    uint32_t profile_count;    /* how many cdi_engine_get_profile indices are valid */
    uint32_t backend_count;    /* how many cdi_engine_get_backend indices are valid */
    char     engine_version[32];   /* core engine version string */
    char     build_config[16];     /* "debug" | "release" */
} cdi_engine_info;

typedef struct cdi_profile_info {
    uint32_t size;
    char     id[64];           /* e.g. "standard-c", "tasking/tc1.8" */
    char     name[96];         /* display name */
} cdi_profile_info;

typedef struct cdi_backend_info {
    uint32_t size;
    uint32_t available;        /* 1 = toolchain reachable now */
    uint32_t capabilities;     /* CDI_CAP_* bitmask */
    char     id[64];           /* "host-msvc", "gcc", "tasking-ctc" */
    char     name[96];
    char     version[96];
} cdi_backend_info;

/* A project is a LIFETIME (opaque handle), like the engine. */
typedef struct cdi_project_s* cdi_project;

typedef struct cdi_project_info {
    uint32_t size;
    uint32_t case_count;
    uint32_t requirement_count;
    uint32_t schema_version;
    char     name[128];
    char     source_unit[260];
    char     profile_id[64];
} cdi_project_info;

/* Fill engine information + readiness. */
CDI_API cdi_status CDI_CALL cdi_engine_get_info(cdi_engine engine, cdi_engine_info* out_info);

/* Fill the profile at [index] in [0, profile_count). Returns CDI_STATUS_UNSUPPORTED if out of range. */
CDI_API cdi_status CDI_CALL cdi_engine_get_profile(cdi_engine engine, uint32_t index,
                                                   cdi_profile_info* out_profile);

/* Fill the backend at [index] in [0, backend_count). Returns CDI_STATUS_UNSUPPORTED if out of range. */
CDI_API cdi_status CDI_CALL cdi_engine_get_backend(cdi_engine engine, uint32_t index,
                                                   cdi_backend_info* out_backend);

/* Create a NEW project (an in-memory TestProject with name + source unit). M18A: entry point only -
   no parsing or generation. `out_project` receives an owned handle; close it with cdi_project_close. */
CDI_API cdi_status CDI_CALL cdi_project_create(cdi_engine engine, const char* name,
                                               const char* source_unit, cdi_project* out_project);

/* Open an EXISTING project from a persisted .json (deserialise only; no parsing/generation). */
CDI_API cdi_status CDI_CALL cdi_project_open(cdi_engine engine, const char* path,
                                             cdi_project* out_project);

/* Fill summary info about a project handle. */
CDI_API cdi_status CDI_CALL cdi_project_get_info(cdi_project project, cdi_project_info* out_info);

/* Destroy a project handle. Passing NULL is a NO-OP, not an error. */
CDI_API cdi_status CDI_CALL cdi_project_close(cdi_project project);

/*==============================================================================
  M18B - Import + Analyze  (ABI MINOR 1.2, additive)

  Attach source files to a project and run parse + semantic + program analysis to
  discover functions. NO test generation, execution, coverage, or reporting yet.
  ============================================================================*/

typedef struct cdi_function_info {
    uint32_t size;
    uint32_t line;
    uint32_t is_static;
    uint32_t param_count;
    uint32_t reads_globals;
    uint32_t writes_globals;
    uint32_t calls;
    char     name[128];
    char     return_type[96];
    char     file[260];

    /* 1-based column of the declaration. ADDED in minor 11 (append-only). `line` has existed
       since minor 2 but was always 0: token spans carry byte offsets only, and nothing resolved
       them. Both are now derived at the point of reporting via SourceManager::line_col, which is
       the authoritative derivation (ADR-017 M4). */
    uint32_t column;
} cdi_function_info;

typedef struct cdi_param_info {
    uint32_t size;
    uint32_t is_pointer;
    char     name[64];
    char     type[96];
} cdi_param_info;

/* Attach a source file (absolute path) to the project. */
CDI_API cdi_status CDI_CALL cdi_project_add_source(cdi_project project, const char* path);

/* Add a header search directory used to resolve #include during analyze (minor >= 6). */
CDI_API cdi_status CDI_CALL cdi_project_add_include_dir(cdi_project project, const char* path);

/* CONFIGURATION PROVENANCE - read back the include search path this project will actually use.
   ADDED in minor 19.

   A certification tool must be able to state exactly which configuration produced its results. The
   include path decides which `#if` branches survive preprocessing, so it decides which functions
   exist at all - and on a real corpus a guessed path can select a config header the user never
   chose, making the tool confidently analyse code that is not in their build.

   Write-only configuration cannot be reported. These make it readable, so a run can record what it
   was given rather than leaving a reader to assume it matched their intent. */
typedef struct cdi_path_info {
    uint32_t size;
    /* Deliberately NOT cdi_name_info: its 128-char buffer silently truncates real include paths,
       and a truncated path misreports exactly what provenance exists to record. */
    char     path[512];
} cdi_path_info;

CDI_API cdi_status CDI_CALL cdi_project_get_include_dir_count(cdi_project project, uint32_t* out_count);
CDI_API cdi_status CDI_CALL cdi_project_get_include_dir(cdi_project project, uint32_t index,
                                                        cdi_path_info* out_path);

/* TOOLCHAIN CONFIGURATION (minor >= 23).

   The compiler is DECLARED, not guessed. A certification tool must state which toolchain and
   configuration produced its results, and the same configuration drives both analysis (which
   `#if` branches survive preprocessing) and execution (how the harness is built). Every setter
   has a reader, so a run can record exactly what it was given (write-only config is unreportable).

   `backend_id` names an execution backend from cdi_engine_get_backend (e.g. "gcc", "host-msvc",
   "tasking-ctc"). `compiler_path` is optional - empty means "discover on PATH". A define is
   "NAME" or "NAME=VALUE"; a flag is passed to the compiler verbatim. */
CDI_API cdi_status CDI_CALL cdi_project_set_compiler(cdi_project project, const char* backend_id,
                                                     const char* compiler_path);
CDI_API cdi_status CDI_CALL cdi_project_get_compiler(cdi_project project,
                                                     cdi_path_info* out_backend_id,
                                                     cdi_path_info* out_compiler_path);

CDI_API cdi_status CDI_CALL cdi_project_add_define(cdi_project project, const char* define);
CDI_API cdi_status CDI_CALL cdi_project_get_define_count(cdi_project project, uint32_t* out_count);
CDI_API cdi_status CDI_CALL cdi_project_get_define(cdi_project project, uint32_t index,
                                                   cdi_path_info* out_define);

CDI_API cdi_status CDI_CALL cdi_project_add_compiler_flag(cdi_project project, const char* flag);
CDI_API cdi_status CDI_CALL cdi_project_get_compiler_flag_count(cdi_project project, uint32_t* out_count);
CDI_API cdi_status CDI_CALL cdi_project_get_compiler_flag(cdi_project project, uint32_t index,
                                                          cdi_path_info* out_flag);

/* Clears defines, flags, compiler and include dirs - so re-applying a configuration is a REPLACE,
   never an append onto whatever a previous apply left behind. */
CDI_API cdi_status CDI_CALL cdi_project_clear_toolchain(cdi_project project);

/* Parse + analyze all attached sources; populates the project's function list. */
CDI_API cdi_status CDI_CALL cdi_project_analyze(cdi_project project);

/* Number of functions discovered by the last analyze. */
CDI_API cdi_status CDI_CALL cdi_project_get_function_count(cdi_project project, uint32_t* out_count);

/* Fill the function at [index] in [0, count). */
CDI_API cdi_status CDI_CALL cdi_project_get_function(cdi_project project, uint32_t index,
                                                     cdi_function_info* out_function);

/* Fill parameter [p_index] of function [fn_index]. */
CDI_API cdi_status CDI_CALL cdi_project_get_param(cdi_project project, uint32_t fn_index,
                                                  uint32_t p_index, cdi_param_info* out_param);

/* Aggregate analysis metrics (populated by the last analyze). */
typedef struct cdi_analysis_summary {
    uint32_t size;
    uint32_t translation_units;
    uint32_t functions;
    uint32_t globals;
    uint32_t structs;
    uint32_t enums;
    uint32_t typedefs;
    uint32_t project_functions;
    uint32_t external_functions;
    uint32_t external_globals;
    uint32_t call_nodes;
    uint32_t direct_calls;
    uint32_t indirect_calls;
    uint32_t reachable_functions;
    uint32_t recursive_functions;
    uint32_t dependencies;   /* == external_functions (compat) */

    /* Diagnostics raised during the last analyze, by severity. ADDED in minor 10 (append-only:
       an older consumer passes its smaller `size` and simply never sees them).

       These let a caller distinguish "analysis was clean", "completed with warnings" and
       "completed with errors" - a distinction that was previously impossible, because the sink
       was per-file and discarded and cdi_project_analyze returns OK regardless. Counts only;
       individual records are deliberately not carried across the boundary yet. */
    uint32_t diag_hint;
    uint32_t diag_info;
    uint32_t diag_warning;
    uint32_t diag_error;
    uint32_t diag_fatal;
    uint32_t diag_truncated; /* 1 when the diagnostic store hit its cap */

    /* Calls we could not resolve to a function symbol. ADDED in minor 15 (append-only).

       Previously folded into `indirect_calls`, which conflated two unrelated facts:
       "this code calls through function pointers" (a property of the code) and "we failed to
       resolve this call" (a property of our analysis, usually a wrong include path). A caller
       could not tell them apart, so the second - the more actionable of the two - was invisible.

       `indirect_calls` now counts only genuine calls through a pointer, member or expression. */
    uint32_t unresolved_calls;
} cdi_analysis_summary;

/* Dependency origin: 0 unknown/OS, 1 std-lib, 2 toolchain, 3 project, 4 iLLD.
   Fields from `param_count` down were ADDED in minor 7 (append-only: an older consumer passes
   its smaller `size` and simply never sees them). Every external function is a stub the harness
   must provide, so this carries the signature needed to generate one. */
typedef struct cdi_dependency_info {
    uint32_t size;
    uint32_t ref_count;
    uint32_t origin;
    char     name[128];
    uint32_t param_count;
    uint32_t caller_count;
    uint32_t signature_known;   /* 0 = no prototype seen; a stub cannot be auto-generated */
    uint32_t is_function;
    char     return_type[64];
    char     file[96];          /* declaring header (base name) */
} cdi_dependency_info;

typedef struct cdi_complex_function {
    uint32_t size;
    uint32_t fan_out;
    uint32_t cyclomatic;
    char     name[128];
} cdi_complex_function;

CDI_API cdi_status CDI_CALL cdi_project_get_analysis_summary(cdi_project project, cdi_analysis_summary* out_summary);
CDI_API cdi_status CDI_CALL cdi_project_get_dependency_count(cdi_project project, uint32_t* out_count);
CDI_API cdi_status CDI_CALL cdi_project_get_dependency(cdi_project project, uint32_t index, cdi_dependency_info* out_dep);
/* Signature of an external function, for stub generation (minor >= 7). */
CDI_API cdi_status CDI_CALL cdi_project_get_dependency_param(cdi_project project, uint32_t dep_index,
                                                            uint32_t param_index, cdi_param_info* out_param);
CDI_API cdi_status CDI_CALL cdi_project_get_complex_function_count(cdi_project project, uint32_t* out_count);
CDI_API cdi_status CDI_CALL cdi_project_get_complex_function(cdi_project project, uint32_t index, cdi_complex_function* out_fn);

/* ---- M18B (minor 1.5): globals, types, call-graph edges for the Analyze sub-tabs ---- */

typedef struct cdi_global_info {
    uint32_t size;
    uint32_t is_defined;
    uint32_t readers;
    uint32_t writers;
    char     name[96];
    char     type[96];
} cdi_global_info;

/* kind: 0 struct, 1 union, 2 enum, 3 typedef */
typedef struct cdi_type_info {
    uint32_t size;
    uint32_t kind;
    uint32_t member_count;
    char     name[96];
} cdi_type_info;

typedef struct cdi_name_info {
    uint32_t size;
    char     name[128];
} cdi_name_info;

CDI_API cdi_status CDI_CALL cdi_project_get_global_count(cdi_project project, uint32_t* out_count);
CDI_API cdi_status CDI_CALL cdi_project_get_global(cdi_project project, uint32_t index, cdi_global_info* out_global);
CDI_API cdi_status CDI_CALL cdi_project_get_type_count(cdi_project project, uint32_t* out_count);
CDI_API cdi_status CDI_CALL cdi_project_get_type(cdi_project project, uint32_t index, cdi_type_info* out_type);
CDI_API cdi_status CDI_CALL cdi_project_get_function_callee_count(cdi_project project, uint32_t fn_index, uint32_t* out_count);
CDI_API cdi_status CDI_CALL cdi_project_get_function_callee(cdi_project project, uint32_t fn_index, uint32_t callee_index, cdi_name_info* out_name);
/* Project functions that reference an external function - the stub's callers (minor >= 7). */
CDI_API cdi_status CDI_CALL cdi_project_get_dependency_caller(cdi_project project, uint32_t dep_index,
                                                             uint32_t caller_index, cdi_name_info* out_name);

/*==============================================================================
  TEST GENERATION + TEST CASES  (minor >= 8)

  Everything here is the canonical TestCase model surfaced for the parameter tree: the inputs
  and globals the test drives, what the stubs return, and what is expected. Execution is NOT
  part of this - these calls stop exactly at "ready to run".
==============================================================================*/

/* One generated test case (the model, not the rendered C). */
typedef struct cdi_test_info {
    uint32_t size;
    uint32_t id;
    uint32_t input_count;          /* parameters + globals driven by this test */
    uint32_t stub_count;
    uint32_t expected_global_count;
    uint32_t has_expected_return;
    int64_t  expected_return;
    uint32_t oracle_class;         /* 0 automatic, 1 stub-driven, 2 user-required, 3 unknown */
    uint32_t oracle_kind;          /* 0 none, 1 golden, 2 user, 3 specification */
    uint32_t last_result;          /* 0 unknown, 1 pass, 2 fail, 3 error, 4 skipped */
    uint32_t requirement_count;
    char     name[96];
    char     cut[96];
    char     category[32];         /* strategy category, e.g. "boundary" */
    char     justification[192];   /* WHY this test exists */
    char     oracle_reason[192];   /* WHY the oracle was classified this way */

    /* --- minor 22: identity and ownership (append-only; guard with `size`) ------------------- */

    /* 0 generated, 1 edited, 2 manual. WHAT REGENERATION WILL DO TO THIS TEST - the only reason
       the distinction exists. A generated case is replaced wholesale; an edited one keeps the
       fields a human changed; a manual one is never touched. A UI that cannot read this cannot
       warn anyone that pressing Generate is about to discard their work. */
    uint32_t origin;

    /* 0 disabled, 1 enabled. A disabled test still RUNS through the reporting path and is counted
       as skipped - it is never silently dropped, so the suite total does not shrink when someone
       switches a check off. */
    uint32_t enabled;

    /* Content-derived identity: survives regeneration, reordering, insertion and deletion.
       `name` and `id` are POSITIONAL and move when a neighbour is added or removed, so neither can
       be used to reattach an edit or follow a test's history across a regenerate. */
    char     stable_key[24];

    /* Assigned on first manual edit or manual creation; WINS over stable_key when non-empty,
       because an edited test's content key moves the moment the engine improves its inputs. */
    char     uid[80];
} cdi_test_info;

/* One input assignment: a parameter or a global set to a concrete C value expression. */
typedef struct cdi_test_input {
    uint32_t size;
    uint32_t kind;                 /* 0 parameter, 1 global */
    char     target[96];
    char     type_text[96];
    char     value[96];
} cdi_test_input;

/* How one stub behaves for this test, and what is expected of it. */
typedef struct cdi_test_stub {
    uint32_t size;
    uint32_t configure_return;
    int64_t  return_value;
    uint32_t expect_called;
    int64_t  expected_call_count;
    char     name[96];
} cdi_test_stub;

/* An expected post-state of a global. */
typedef struct cdi_test_expected_global {
    uint32_t size;
    int64_t  value;
    char     name[96];
} cdi_test_expected_global;

/* Generate test cases for ONE function-under-test, using the project's include dirs. Runs the
   frozen pipeline (plan -> canonical TestCases -> rendered harness). Nothing is executed. */
/* Ask generation to INSTRUMENT the unit under test for coverage. ADDED in minor 18.

   Off by default, deliberately: instrumented code is not the code that ships, and a caller who did
   not ask to measure coverage should get the harness they expected. Set this BEFORE
   cdi_project_generate_tests - the probes are placed at generation time, and
   cdi_project_run_tests can only report coverage for a harness that carries them. */
CDI_API cdi_status CDI_CALL cdi_project_set_coverage(cdi_project project, uint32_t enabled);

/* Set a USER expected return value on one generated test, by name. ADDED in minor 21.

   This is what turns a test from a RECORDED BASELINE into a CORRECTNESS oracle: a golden baseline
   only detects change, and asserting the value an engineer says is right is a different claim.

   Side effects, deliberately in the engine so there is one definition of "an edit was accepted":
   the case becomes OracleKind::User, its origin becomes Edited, and it is given a uid - so a later
   regeneration must preserve rather than overwrite it. */
CDI_API cdi_status CDI_CALL cdi_project_set_expected_return(cdi_project project, const char* cut_name,
                                                            const char* test_name, int64_t expected);

/* Externals the generated harness CALLS but could not stub, because their signature could not be
   determined. ADDED in minor 20.

   A NON-EMPTY list means the harness MAY NOT LINK. Emitting a guessed stub would be worse - for a
   symbol the translation unit really does define, a wrong prototype conflicts with the real
   definition - so none is emitted, which is correct when the TU defines it and an unresolved
   external when it does not. The engine cannot tell those apart from a missing signature alone.

   It can report them, and does: generation previously claimed success and left the failure to
   surface later as an opaque compiler error (found by VAL-03). */
CDI_API cdi_status CDI_CALL cdi_project_get_unstubbable_count(cdi_project project, const char* cut_name,
                                                              uint32_t* out_count);
CDI_API cdi_status CDI_CALL cdi_project_get_unstubbable(cdi_project project, const char* cut_name,
                                                        uint32_t index, cdi_name_info* out_name);

CDI_API cdi_status CDI_CALL cdi_project_generate_tests(cdi_project project, const char* unit_path,
                                                      const char* cut_name, uint32_t* out_count);

/* Test cases previously generated for `cut_name` (0 if none). */
CDI_API cdi_status CDI_CALL cdi_project_get_test_count(cdi_project project, const char* cut_name, uint32_t* out_count);
CDI_API cdi_status CDI_CALL cdi_project_get_test(cdi_project project, const char* cut_name,
                                                 uint32_t index, cdi_test_info* out_test);
CDI_API cdi_status CDI_CALL cdi_project_get_test_input(cdi_project project, const char* cut_name,
                                                       uint32_t test_index, uint32_t input_index,
                                                       cdi_test_input* out_input);
CDI_API cdi_status CDI_CALL cdi_project_get_test_stub(cdi_project project, const char* cut_name,
                                                      uint32_t test_index, uint32_t stub_index,
                                                      cdi_test_stub* out_stub);
CDI_API cdi_status CDI_CALL cdi_project_get_test_expected_global(cdi_project project, const char* cut_name,
                                                                 uint32_t test_index, uint32_t global_index,
                                                                 cdi_test_expected_global* out_global);
CDI_API cdi_status CDI_CALL cdi_project_get_test_requirement(cdi_project project, const char* cut_name,
                                                             uint32_t test_index, uint32_t req_index,
                                                             cdi_name_info* out_req);

/* The rendered harness for `cut_name`. Pass buf=NULL to learn the required size (incl. NUL). */
CDI_API cdi_status CDI_CALL cdi_project_get_test_harness(cdi_project project, const char* cut_name,
                                                         char* buf, uint32_t buf_size, uint32_t* out_size);

/* COVERAGE MAP (minor >= 24) - the per-probe data a source-coverage overlay renders.

   Each point is one probe M13 placed: its `line` in the CUT source, its `kind`, and whether a run
   HIT it. Until now only aggregate counts (cdi_run_summary.coverage_*) crossed the ABI; those say
   "7 of 11 statements" but not WHICH lines, so a source view had nothing to colour.

   `hit` is meaningful only AFTER cdi_project_run_tests on a coverage-instrumented harness (set
   cdi_project_set_coverage before generation). Before a run, every point reports hit=0 - which is
   "not yet measured", the same not-measured/not-covered distinction the run summary is careful
   about. A point's `line` is 1-based into the CUT's own source. */
typedef struct cdi_coverage_point {
    uint32_t size;
    uint32_t id;      /* probe id, matches the per-test covered ids */
    uint32_t kind;    /* 0 statement, 1 decision-true, 2 decision-false,
                         3 condition-true, 4 condition-false, 5 switch-case */
    uint32_t line;    /* 1-based source line in the CUT */
    uint32_t hit;     /* 1 if any test covered this point in the last run; else 0 */
} cdi_coverage_point;

CDI_API cdi_status CDI_CALL cdi_project_get_coverage_point_count(cdi_project project,
                                                                 const char* cut_name,
                                                                 uint32_t* out_count);
CDI_API cdi_status CDI_CALL cdi_project_get_coverage_point(cdi_project project, const char* cut_name,
                                                           uint32_t index,
                                                           cdi_coverage_point* out_point);

/* PER-TEST coverage (minor >= 24): the probe ids ONE test hit, so a source overlay can show which
   lines a single test case exercised (its execution path). Generic - it reads the covered set the
   engine records for every test, and cross-referencing an id with cdi_project_get_coverage_point
   gives its source line. `test_index` is the same ordering as cdi_project_get_test. Meaningful only
   after a run; empty before one. */
CDI_API cdi_status CDI_CALL cdi_project_get_test_coverage_count(cdi_project project, const char* cut_name,
                                                                uint32_t test_index, uint32_t* out_count);
CDI_API cdi_status CDI_CALL cdi_project_get_test_covered_id(cdi_project project, const char* cut_name,
                                                            uint32_t test_index, uint32_t index,
                                                            uint32_t* out_id);

/* Save the generated TestProject for `cut_name` to disk (canonical JSON). */
CDI_API cdi_status CDI_CALL cdi_project_save_tests(cdi_project project, const char* cut_name, const char* path);

/*==============================================================================
  TEST EXECUTION  (minor >= 12)

  Closes the generate -> execute gap. Before this, the engine could render a harness but had no
  way to run it, so cdi_test_info.last_result could only ever report "not run".
==============================================================================*/

/* The outcome of running one function's generated tests. Per-test verdicts are NOT returned here -
   they are written back into the test cases, so cdi_project_get_test reports a real last_result. */
typedef struct cdi_run_summary {
    uint32_t size;             /* sizeof(cdi_run_summary) - set by the caller */
    uint32_t ran;              /* 1 when the harness compiled AND executed */
    uint32_t total;
    uint32_t passed;
    uint32_t failed;
    uint32_t regressions;      /* failures that had a golden/user baseline */
    char     backend_id[32];   /* which backend actually ran it */
    char     detail[256];      /* why it could not run, when ran == 0 */

    /* MEASURED coverage for this run. ADDED in minor 18 (append-only).

       This is the number a user actually asks for - "how much did my tests cover" - as opposed to
       cdi_plan_info.coverage_* which reports only the DENOMINATORS ("this function has 24
       branches"). Both are needed and they are not interchangeable.

       Populated only when the tests were generated with instrumentation requested. When
       `coverage_available` is 0 the counts are MEANINGLESS, not zero: "we did not measure" and
       "nothing was covered" are different answers and must never be confused. */
    uint32_t coverage_available;
    uint32_t coverage_statements, coverage_statements_hit;
    uint32_t coverage_decisions,  coverage_decisions_hit;
    uint32_t coverage_branches,   coverage_branches_hit;
    uint32_t coverage_conditions, coverage_conditions_hit;
} cdi_run_summary;

/* Compile and execute the tests previously generated for `cut_name`, recording each verdict back
   into the test cases. `backend_id` may be NULL or "" to select any available backend that can
   execute; naming one forces it and fails if it is absent or build-only. */
CDI_API cdi_status CDI_CALL cdi_project_run_tests(cdi_project project, const char* cut_name,
                                                  const char* backend_id, cdi_run_summary* out_summary);

/* Record a GOLDEN baseline for `cut_name`: run the tests once and store each case's observed
   return value, stub call counts and written globals as its expected values. Subsequent
   cdi_project_run_tests calls then assert against them, so a behaviour change is reported as a
   failure with regressions > 0.

   NEVER automatic - baselining is an intentional act. It declares that current behaviour is the
   reference, so recording against defective code makes the defect the reference. A golden oracle
   detects CHANGE, not incorrectness.

   On success `total` is the number of cases and `passed` is how many now carry a baseline (cases
   whose output cannot be observed - void or aggregate returns with no written globals - do not). */
CDI_API cdi_status CDI_CALL cdi_project_record_golden(cdi_project project, const char* cut_name,
                                                      const char* backend_id, cdi_run_summary* out_summary);

/* Import a baseline saved earlier by cdi_project_save_tests onto the CURRENTLY generated tests for
   `cut_name`, so regenerated tests can be verified against expectations captured before the source
   changed. This is what makes cross-run regression detection possible: NEW code, OLD expectations.

   Copies ONLY oracle data (expected return, expected globals, oracle kind, stub call counts). The
   regenerated source and inputs are left intact.

   Cases are matched by their INPUTS, never by name or id - those are positional and shift whenever
   a test is added, removed or reordered. Cases with no matching baseline are left without one.

   `total` = cases in the current set, `passed` = how many received a baseline. */
CDI_API cdi_status CDI_CALL cdi_project_load_golden(cdi_project project, const char* cut_name,
                                                    const char* path, cdi_run_summary* out_summary);

/*==============================================================================
  TEST PLAN  (minor >= 9)

  HOW to test a function, before any test exists: its arguments and the values worth trying
  (with the reason), the stubs standing in for its dependencies, the oracle classification and
  WHY, and the function's own source. Produces no test code.
==============================================================================*/

typedef struct cdi_plan_info {
    uint32_t size;
    uint32_t param_count;
    uint32_t requirement_count;
    uint32_t global_input_count;
    uint32_t global_output_count;
    uint32_t external_dep_count;   /* stubs this function needs */
    uint32_t unsupported_count;    /* constructs the strategy could not analyse */
    /* ANALYSED control flow - an AST heuristic from the strategy engine.

       THIS IS NOT A COVERAGE DENOMINATOR. A coverage percentage must divide by
       `coverage_branches` / `coverage_statements` below, which come from the probes M13 actually
       places. The two legitimately differ: this answers "how much decision logic did the strategy
       find to test", the other answers "how many probes exist".

       They shared the word "branches" until minor 17, which is how "does a loop condition count as
       a branch?" came to look like a coverage question when it was only ever a heuristic one. */
    uint32_t branches;
    uint32_t loops;
    uint32_t switches;
    /* Defensive scaffolding, split out in minor 16 (append-only - see the end of this struct).
       `branches`/`loops` now count AUTHORED control flow only. */
    uint32_t boolean_exprs;
    uint32_t error_paths;
    uint32_t has_return;
    uint32_t source_line;          /* TRUE first line of the source slice in `file` */
    uint32_t source_bytes;         /* size of the source text (incl. NUL) */
    char     function[96];
    char     file[96];
    char     signature[256];
    char     oracle_class[32];
    char     oracle_reason[192];

    /* ADDED in minor 16 (append-only). Branches whose taken side halts, and the non-terminating
       loops inside them - i.e. assert expansions. On FreeRTOS timers.c these are 35% of branches
       and 81% of loops, so a coverage denominator that mixes them in is meaningless. Counted, never
       hidden; recognition is structural, not a hardcoded macro name. */
    uint32_t defensive_branches;
    uint32_t defensive_loops;

    /* ADDED in minor 17 (append-only): coverage DENOMINATORS from the M13 instrumentation plan.

       These are NOT `branches` above. `branches` is a strategy heuristic over the AST; these come
       from the probes that will actually be placed in the code, and a coverage percentage must be
       computed over THESE. The two shared a name until now, which is why "does a loop condition
       count as a branch?" looked like a coverage question when it was only ever a heuristic one.

       `coverage_available` is 0 when the function body could not be instrumented; the counts are
       then meaningless rather than zero. */
    uint32_t coverage_statements;
    uint32_t coverage_decisions;
    uint32_t coverage_branches;    /* decision outcomes + case labels */
    uint32_t coverage_conditions;
    uint32_t coverage_available;
} cdi_plan_info;

/* One argument, and the values worth trying for it. */
typedef struct cdi_plan_param {
    uint32_t size;
    uint32_t value_count;          /* RECOMMENDED values; read with cdi_project_get_plan_param_value */
    char     name[64];
    char     type_text[96];
    char     role[16];             /* Scalar / Pointer / Enum / Boolean / Struct / FunctionPtr */
} cdi_plan_param;

/* One test requirement: what to test, and WHY. */
typedef struct cdi_plan_requirement {
    uint32_t size;
    uint32_t value_count;
    char     category[32];
    char     description[192];
    char     rationale[192];
    char     inputs[192];
    char     stubs[192];
    char     assertion[192];
    char     target[64];
} cdi_plan_requirement;

/* Plan ONE function (runs the Strategy Engine; generates no code). */
CDI_API cdi_status CDI_CALL cdi_project_plan_function(cdi_project project, const char* unit_path,
                                                      const char* cut_name);
CDI_API cdi_status CDI_CALL cdi_project_get_plan(cdi_project project, const char* cut_name, cdi_plan_info* out_plan);
CDI_API cdi_status CDI_CALL cdi_project_get_plan_param(cdi_project project, const char* cut_name,
                                                       uint32_t index, cdi_plan_param* out_param);
CDI_API cdi_status CDI_CALL cdi_project_get_plan_param_value(cdi_project project, const char* cut_name,
                                                             uint32_t param_index, uint32_t value_index,
                                                             cdi_name_info* out_value);
CDI_API cdi_status CDI_CALL cdi_project_get_plan_requirement(cdi_project project, const char* cut_name,
                                                             uint32_t index, cdi_plan_requirement* out_req);
CDI_API cdi_status CDI_CALL cdi_project_get_plan_external(cdi_project project, const char* cut_name,
                                                          uint32_t index, cdi_name_info* out_name);
CDI_API cdi_status CDI_CALL cdi_project_get_plan_global(cdi_project project, const char* cut_name,
                                                        uint32_t index, uint32_t outputs, cdi_name_info* out_name);
/* The function's own source. Pass buf=NULL to learn the required size (incl. NUL). */
CDI_API cdi_status CDI_CALL cdi_project_get_plan_source(cdi_project project, const char* cut_name,
                                                        char* buf, uint32_t buf_size, uint32_t* out_size);

/*==============================================================================
  ABI PINS  -  the highest-value test in this entire system.

  These convert an accidental ABI break from a memory-corruption bug at a customer
  site into a COMPILE ERROR in the pull request. There is no cheaper insurance
  anywhere in the product.

  If one of these fires, you did not "fix a struct". You broke the contract with every
  deployed binary. Read ABI.md 13 before you touch the numbers.

  (C++ has static_assert natively; C11 has _Static_assert. We support both so the
   header still proves itself under a C compiler.)
  ============================================================================*/

#if defined(__cplusplus)
#  define CDI_STATIC_ASSERT(cond, msg) static_assert(cond, msg)
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
#  define CDI_STATIC_ASSERT(cond, msg) _Static_assert(cond, msg)
#else
#  define CDI_STATIC_ASSERT(cond, msg) /* C99: no static assert available; CI covers it */
#endif

CDI_STATIC_ASSERT(sizeof(cdi_engine_config) == 16,
                  "ABI BREAK: cdi_engine_config size changed");
CDI_STATIC_ASSERT(offsetof(cdi_engine_config, size) == 0,
                  "ABI BREAK: 'size' must remain the FIRST field");
CDI_STATIC_ASSERT(offsetof(cdi_engine_config, abi_version) == 4,
                  "ABI BREAK: cdi_engine_config layout changed");
CDI_STATIC_ASSERT(offsetof(cdi_engine_config, reserved0) == 8,
                  "ABI BREAK: cdi_engine_config layout changed");
CDI_STATIC_ASSERT(offsetof(cdi_engine_config, reserved1) == 12,
                  "ABI BREAK: cdi_engine_config layout changed");
CDI_STATIC_ASSERT(sizeof(cdi_status) == 4,
                  "ABI BREAK: cdi_status must be exactly 4 bytes");

#ifdef __cplusplus
}  /* extern "C" */
#endif

#endif /* CANDOIT_ABI_H */
