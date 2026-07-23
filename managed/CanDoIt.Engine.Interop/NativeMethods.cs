using System;
using System.Runtime.InteropServices;

namespace CanDoIt.Engine.Interop
{
    /// <summary>
    /// The raw P/Invoke surface. This class mirrors <c>native/include/candoit_abi.h</c>
    /// one-for-one and contains NO logic.
    /// <para>
    /// It is <c>internal</c> deliberately: nothing outside this assembly may touch a raw
    /// pointer or a status code. The public surface is <see cref="CandoItEngine"/>, which
    /// is safe, typed, and disposable.
    /// </para>
    /// </summary>
    internal static class NativeMethods
    {
        /// <summary>
        /// Loaded by filename at runtime. This is why <c>can_do_it</c> needs no project
        /// reference to the engine - the native build simply drops Engine.dll into the
        /// app's output folder, and that copy IS the entire integration.
        /// </summary>
        internal const string Dll = "Engine.dll";

        // ---------------------------------------------------------------------
        // CallingConvention.Cdecl is MANDATORY and must never be omitted.
        //
        // DllImport's DEFAULT is CallingConvention.Winapi, which is StdCall on Windows.
        // On x64 there is only ONE calling convention, so the mismatch happens not to
        // matter today - WHICH MEANS THE BUG LIES DORMANT. It becomes a stack-corrupting
        // crash the moment anything changes (x86, or a future target), and that crash
        // will surface very far from its cause.
        //
        // The native side declares CDI_CALL (__cdecl). Both sides say Cdecl, explicitly.
        // ---------------------------------------------------------------------

        /// <summary>
        /// Returns the ABI version the DLL implements, packed as (major &lt;&lt; 16) | minor.
        /// The only function safe to call before initialization. Cannot fail, cannot throw.
        /// </summary>
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern uint cdi_get_abi_version();

        /// <summary>
        /// Creates an engine instance. <paramref name="config"/> may be null (defaults).
        /// </summary>
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_engine_initialize(
            ref EngineConfig config,
            out IntPtr outEngine);

        /// <summary>
        /// Destroys an engine instance. Passing IntPtr.Zero is a no-op, not an error.
        /// </summary>
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_engine_shutdown(IntPtr engine);

        /// <summary>
        /// Human-readable text for a status code. Static native storage - we must NOT free it.
        /// <para>
        /// Return type is <see cref="IntPtr"/>, not <c>string</c>, on purpose: if it were
        /// declared as <c>string</c>, the CLR marshaller would try to FREE the returned
        /// buffer with CoTaskMemFree - memory it does not own. That is a heap corruption
        /// bug that would appear random and take days to find. Marshal it by hand.
        /// </para>
        /// </summary>
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern IntPtr cdi_status_message(EngineStatus status);

        // -----------------------------------------------------------------
        // M18A - Public Engine Facade (ABI minor 1.1). Mirrors candoit_abi.h.
        // -----------------------------------------------------------------

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_engine_get_info(IntPtr engine, ref EngineInfoNative outInfo);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_engine_get_profile(IntPtr engine, uint index, ref ProfileInfoNative outProfile);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_engine_get_backend(IntPtr engine, uint index, ref BackendInfoNative outBackend);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_create(IntPtr engine, string name, string sourceUnit, out IntPtr outProject);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_open(IntPtr engine, string path, out IntPtr outProject);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_get_info(IntPtr project, ref ProjectInfoNative outInfo);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_close(IntPtr project);

        // ----- M18B: import + analyze (ABI minor 1.2) -----

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_add_source(IntPtr project, string path);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_add_include_dir(IntPtr project, string path);

        // --- Toolchain configuration (ABI minor 23) ---
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_set_compiler(IntPtr project, string backendId, string compilerPath);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_get_compiler(IntPtr project, ref PathInfoNative backendId, ref PathInfoNative compilerPath);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_add_define(IntPtr project, string define);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_get_define_count(IntPtr project, out uint count);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_get_define(IntPtr project, uint index, ref PathInfoNative define);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_add_compiler_flag(IntPtr project, string flag);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_get_compiler_flag_count(IntPtr project, out uint count);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_get_compiler_flag(IntPtr project, uint index, ref PathInfoNative flag);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_clear_toolchain(IntPtr project);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_analyze(IntPtr project);

        // --- Coverage map (ABI minor 24): per-probe source line + kind + hit ---
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_get_coverage_point_count(IntPtr project, string cutName, out uint count);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_get_coverage_point(IntPtr project, string cutName, uint index, ref CoveragePointNative point);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_get_test_coverage_count(IntPtr project, string cutName, uint testIndex, out uint count);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_get_test_covered_id(IntPtr project, string cutName, uint testIndex, uint index, out uint id);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_get_function_count(IntPtr project, out uint outCount);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_get_function(IntPtr project, uint index, ref FunctionInfoNative outFn);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_get_param(IntPtr project, uint fnIndex, uint pIndex, ref ParamInfoNative outParam);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_get_analysis_summary(IntPtr project, ref AnalysisSummaryNative outSummary);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_get_dependency_count(IntPtr project, out uint outCount);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_get_dependency(IntPtr project, uint index, ref DependencyInfoNative outDep);

        // minor 1.7: external-function signature + callers (the Stub view).
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_get_dependency_param(IntPtr project, uint depIndex, uint paramIndex, ref ParamInfoNative outParam);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_get_dependency_caller(IntPtr project, uint depIndex, uint callerIndex, ref NameInfoNative outName);

        // minor 1.8: test generation + the canonical TestCase (the parameter tree).
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_generate_tests(IntPtr project, string unitPath, string cutName, out uint outCount);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        internal static extern EngineStatus cdi_project_set_coverage(IntPtr project, uint enabled);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_get_test_count(IntPtr project, string cutName, out uint outCount);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_get_test(IntPtr project, string cutName, uint index, ref TestInfoNative outTest);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_get_test_input(IntPtr project, string cutName, uint testIndex, uint inputIndex, ref TestInputNative outInput);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_get_test_stub(IntPtr project, string cutName, uint testIndex, uint stubIndex, ref TestStubNative outStub);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_get_test_expected_global(IntPtr project, string cutName, uint testIndex, uint globalIndex, ref TestExpectedGlobalNative outGlobal);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_get_test_requirement(IntPtr project, string cutName, uint testIndex, uint reqIndex, ref NameInfoNative outReq);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_get_test_harness(IntPtr project, string cutName, System.Text.StringBuilder buf, uint bufSize, out uint outSize);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_save_tests(IntPtr project, string cutName, string path);

        // minor 1.12-1.14: EXECUTION. Generation alone could never say whether a test passes -
        // cdi_test_info.last_result could only ever read "not run". These three close that gap:
        // run the generated tests, record a golden baseline, and import one onto regenerated tests.
        // `backendId` may be null to select any available backend that can execute.
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_run_tests(IntPtr project, string cutName, string backendId, ref RunSummaryNative outSummary);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_record_golden(IntPtr project, string cutName, string backendId, ref RunSummaryNative outSummary);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_load_golden(IntPtr project, string cutName, string path, ref RunSummaryNative outSummary);

        // minor 1.9: the Test Plan (arguments + recommended values + requirements).
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_plan_function(IntPtr project, string unitPath, string cutName);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_get_plan(IntPtr project, string cutName, ref PlanInfoNative outPlan);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_get_plan_param(IntPtr project, string cutName, uint index, ref PlanParamNative outParam);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_get_plan_param_value(IntPtr project, string cutName, uint paramIndex, uint valueIndex, ref NameInfoNative outValue);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_get_plan_requirement(IntPtr project, string cutName, uint index, ref PlanRequirementNative outReq);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_get_plan_external(IntPtr project, string cutName, uint index, ref NameInfoNative outName);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true, CharSet = CharSet.Ansi)]
        internal static extern EngineStatus cdi_project_get_plan_global(IntPtr project, string cutName, uint index, uint outputs, ref NameInfoNative outName);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_get_complex_function_count(IntPtr project, out uint outCount);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_get_complex_function(IntPtr project, uint index, ref ComplexFunctionNative outFn);

        // M18B minor 1.5: globals / types / call-graph edges.
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_get_global_count(IntPtr project, out uint outCount);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_get_global(IntPtr project, uint index, ref GlobalInfoNative outGlobal);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_get_type_count(IntPtr project, out uint outCount);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_get_type(IntPtr project, uint index, ref TypeInfoNative outType);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_get_function_callee_count(IntPtr project, uint fnIndex, out uint outCount);
        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
        internal static extern EngineStatus cdi_project_get_function_callee(IntPtr project, uint fnIndex, uint calleeIndex, ref NameInfoNative outName);
    }

    // cdi_path_info: { uint32 size; char path[512]; } - carries include dirs, defines, flags, and
    // the compiler id/path. `Size` MUST be set to the struct size before a get call, or the engine's
    // size check rejects it (the same size-prefix discipline as every other struct).
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
    internal struct PathInfoNative
    {
        public uint Size;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 512)] public string Path;
    }

    // cdi_coverage_point: { size, id, kind, line, hit } - one instrumentation probe located in the
    // CUT source. `Size` set before the get, as with every size-prefixed struct.
    [StructLayout(LayoutKind.Sequential)]
    internal struct CoveragePointNative
    {
        public uint Size;
        public uint Id;
        public uint Kind;   // 0 stmt, 1 dec-T, 2 dec-F, 3 cond-T, 4 cond-F, 5 case
        public uint Line;
        public uint Hit;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
    internal struct GlobalInfoNative
    {
        public uint Size, IsDefined, Readers, Writers;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 96)] public string Name;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 96)] public string Type;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
    internal struct TypeInfoNative
    {
        public uint Size, Kind, MemberCount;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 96)] public string Name;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
    internal struct NameInfoNative
    {
        public uint Size;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string Name;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct AnalysisSummaryNative
    {
        public uint Size, TranslationUnits, Functions, Globals, Structs, Enums, Typedefs,
                    ProjectFunctions, ExternalFunctions, ExternalGlobals, CallNodes,
                    DirectCalls, IndirectCalls, ReachableFunctions, RecursiveFunctions, Dependencies,
                    // Appended in ABI minor 10. Layout is append-only, so an engine built before
                    // minor 10 simply never writes these and they stay zero.
                    DiagHint, DiagInfo, DiagWarning, DiagError, DiagFatal, DiagTruncated,
                    // Appended in ABI minor 15: calls the analyser could not resolve, split out of
                    // IndirectCalls so "this code uses function pointers" and "we could not resolve
                    // this call" stop being the same number.
                    UnresolvedCalls;
    }

    // Kept in sync with cdi_analysis_summary above: whenever a field is appended natively, the
    // mirror MUST grow too, and Size MUST be set at every call site. The engine bounds its writes
    // by the caller's Size, so a stale mirror now costs data rather than the process - but only
    // because both halves hold up their end.

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
    internal struct DependencyInfoNative
    {
        public uint Size;
        public uint RefCount;
        public uint Origin;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string Name;
        // minor 1.7: the signature needed to generate a stub for this external.
        public uint ParamCount;
        public uint CallerCount;
        public uint SignatureKnown;
        public uint IsFunction;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 64)] public string ReturnType;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 96)] public string File;
    }

    // minor 1.9 - laid out to match candoit_abi.h EXACTLY.
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
    internal struct PlanInfoNative
    {
        public uint Size;
        public uint ParamCount;
        public uint RequirementCount;
        public uint GlobalInputCount;
        public uint GlobalOutputCount;
        public uint ExternalDepCount;
        public uint UnsupportedCount;
        public uint Branches;
        public uint Loops;
        public uint Switches;
        public uint BooleanExprs;
        public uint ErrorPaths;
        public uint HasReturn;
        public uint SourceLine;
        public uint SourceBytes;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 96)]  public string Function;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 96)]  public string File;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 256)] public string Signature;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)]  public string OracleClass;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 192)] public string OracleReason;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
    internal struct PlanParamNative
    {
        public uint Size;
        public uint ValueCount;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 64)] public string Name;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 96)] public string TypeText;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 16)] public string Role;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
    internal struct PlanRequirementNative
    {
        public uint Size;
        public uint ValueCount;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)]  public string Category;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 192)] public string Description;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 192)] public string Rationale;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 192)] public string Inputs;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 192)] public string Stubs;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 192)] public string Assertion;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 64)]  public string Target;
    }

    // minor 1.12 - laid out to match cdi_run_summary in candoit_abi.h EXACTLY.
    //
    // Per-test verdicts are deliberately NOT here: running writes them back into the test cases,
    // so cdi_project_get_test reports a real LastResult afterwards. This carries only the totals
    // plus which backend ran it and, when it did not run, why.
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
    internal struct RunSummaryNative
    {
        public uint Size;
        public uint Ran;            // 1 when the harness compiled AND executed
        public uint Total;
        public uint Passed;
        public uint Failed;
        public uint Regressions;    // failures that had a golden/user baseline
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)]  public string BackendId;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 256)] public string Detail;

        // Appended in ABI minor 18: MEASURED coverage for this run.
        //
        // CoverageAvailable distinguishes "not measured" from "measured 0%". Collapsing those would
        // let a silent instrumentation failure read as a genuine zero, which is the one reading a
        // coverage number must never allow.
        public uint CoverageAvailable;
        public uint CoverageStatements, CoverageStatementsHit;
        public uint CoverageDecisions,  CoverageDecisionsHit;
        public uint CoverageBranches,   CoverageBranchesHit;
        public uint CoverageConditions, CoverageConditionsHit;
    }

    // minor 1.8 - laid out to match candoit_abi.h EXACTLY.
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
    internal struct TestInfoNative
    {
        public uint Size;
        public uint Id;
        public uint InputCount;
        public uint StubCount;
        public uint ExpectedGlobalCount;
        public uint HasExpectedReturn;
        public long ExpectedReturn;
        public uint OracleClass;
        public uint OracleKind;
        public uint LastResult;
        public uint RequirementCount;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 96)]  public string Name;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 96)]  public string Cut;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)]  public string Category;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 192)] public string Justification;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 192)] public string OracleReason;

        // minor 22 - identity and ownership. APPENDED, never inserted: the engine writes only as
        // far as the Size this struct declares, so a field placed in the middle would silently
        // shift every later one and marshal garbage.
        public uint Origin;
        public uint Enabled;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 24)] public string StableKey;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 80)] public string Uid;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
    internal struct TestInputNative
    {
        public uint Size;
        public uint Kind;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 96)] public string Target;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 96)] public string TypeText;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 96)] public string Value;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
    internal struct TestStubNative
    {
        public uint Size;
        public uint ConfigureReturn;
        public long ReturnValue;
        public uint ExpectCalled;
        public long ExpectedCallCount;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 96)] public string Name;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
    internal struct TestExpectedGlobalNative
    {
        public uint Size;
        public long Value;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 96)] public string Name;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
    internal struct ComplexFunctionNative
    {
        public uint Size;
        public uint FanOut;
        public uint Cyclomatic;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string Name;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
    internal struct FunctionInfoNative
    {
        public uint Size;
        public uint Line;
        public uint IsStatic;
        public uint ParamCount;
        public uint ReadsGlobals;
        public uint WritesGlobals;
        public uint Calls;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string Name;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 96)]  public string ReturnType;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 260)] public string File;
        // Appended in ABI minor 11, AFTER the char arrays - matches the native layout.
        public uint Column;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
    internal struct ParamInfoNative
    {
        public uint Size;
        public uint IsPointer;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 64)] public string Name;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 96)] public string Type;
    }

    // ---------------------------------------------------------------------
    // POD structs, laid out to match candoit_abi.h EXACTLY (size-prefixed,
    // fixed inline char arrays). Sequential layout + ANSI fixed strings.
    // ---------------------------------------------------------------------

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
    internal struct EngineInfoNative
    {
        public uint Size;
        public uint Ready;
        public uint AbiMajor;
        public uint AbiMinor;
        public uint ProfileCount;
        public uint BackendCount;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string EngineVersion;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 16)] public string BuildConfig;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
    internal struct ProfileInfoNative
    {
        public uint Size;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 64)] public string Id;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 96)] public string Name;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
    internal struct BackendInfoNative
    {
        public uint Size;
        public uint Available;
        public uint Capabilities;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 64)] public string Id;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 96)] public string Name;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 96)] public string Version;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)]
    internal struct ProjectInfoNative
    {
        public uint Size;
        public uint CaseCount;
        public uint RequirementCount;
        public uint SchemaVersion;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string Name;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 260)] public string SourceUnit;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 64)]  public string ProfileId;
    }
}
