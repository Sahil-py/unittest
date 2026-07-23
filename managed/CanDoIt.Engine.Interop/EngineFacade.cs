using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;

namespace CanDoIt.Engine.Interop
{
    /// <summary>Execution-backend capabilities (mirrors CDI_CAP_* in candoit_abi.h).</summary>
    [Flags]
    public enum BackendCapabilities : uint
    {
        None     = 0,
        Build    = 0x1,
        Execute  = 0x2,
        Oracle   = 0x4,
        Coverage = 0x8,
    }

    /// <summary>Engine information + readiness, read from the native engine.</summary>
    public sealed class EngineInfo
    {
        public bool   Ready         { get; internal set; }
        public int    AbiMajor      { get; internal set; }
        public int    AbiMinor      { get; internal set; }
        public string EngineVersion { get; internal set; }
        public string BuildConfig   { get; internal set; }
        public int    ProfileCount  { get; internal set; }
        public int    BackendCount  { get; internal set; }
    }

    /// <summary>A compiler profile the engine knows about.</summary>
    public sealed class CompilerProfile
    {
        public string Id   { get; internal set; }
        public string Name { get; internal set; }
        public override string ToString() => Name;
    }

    /// <summary>An execution backend the engine can run through (M17 platform).</summary>
    public sealed class ExecutionBackend
    {
        public string Id        { get; internal set; }
        public string Name      { get; internal set; }
        public string Version   { get; internal set; }
        public bool   Available { get; internal set; }
        public BackendCapabilities Capabilities { get; internal set; }
        public override string ToString() => Name + (Available ? " (available)" : " (unavailable)");
    }

    /// <summary>A parameter of an analyzed function.</summary>
    public sealed class EngineParam
    {
        public string Name      { get; internal set; }
        public string Type      { get; internal set; }
        public bool   IsPointer { get; internal set; }
        public override string ToString() => (Type + " " + Name).Trim();
    }

    /// <summary>Aggregate analysis metrics from the last Analyze.</summary>
    public sealed class EngineAnalysisSummary
    {
        public int TranslationUnits   { get; internal set; }
        public int Functions          { get; internal set; }
        public int Globals            { get; internal set; }
        public int Structs            { get; internal set; }
        public int Enums              { get; internal set; }
        public int Typedefs           { get; internal set; }
        public int ProjectFunctions   { get; internal set; }
        public int ExternalFunctions  { get; internal set; }
        public int ExternalGlobals    { get; internal set; }
        public int CallNodes          { get; internal set; }
        public int DirectCalls        { get; internal set; }
        public int IndirectCalls      { get; internal set; }
        public int ReachableFunctions { get; internal set; }
        public int RecursiveFunctions { get; internal set; }
        public int Dependencies       { get; internal set; }

        // Diagnostics raised during the last Analyze, by severity (ABI minor 10). Zero from an
        // older engine, which is indistinguishable from "clean" - check the ABI minor if that
        // distinction ever matters.
        public int DiagHint           { get; internal set; }
        public int DiagInfo           { get; internal set; }
        public int DiagWarning        { get; internal set; }
        public int DiagError          { get; internal set; }
        public int DiagFatal          { get; internal set; }
        public bool DiagTruncated     { get; internal set; }
    }

    /// <summary>Origin of an external dependency (drives the Analyze "Source" column + filters).</summary>
    public enum DependencyOrigin { Unknown = 0, StdLib = 1, Toolchain = 2, Project = 3, iLLD = 4 }

    /// <summary>An external dependency referenced by the analyzed code.</summary>
    public sealed class EngineDependency
    {
        public string Name     { get; internal set; }
        public int    RefCount { get; internal set; }
        public DependencyOrigin Origin { get; internal set; }

        // The signature needed to stub this external (minor 1.7).
        /// <summary>Return type, or "" when no prototype was ever seen.</summary>
        public string ReturnType { get; internal set; } = "";
        /// <summary>Declaring header (base name), or "" if unknown.</summary>
        public string File       { get; internal set; } = "";
        /// <summary>A prototype was seen, so a stub can be generated automatically.</summary>
        public bool   SignatureKnown { get; internal set; }
        public bool   IsFunction     { get; internal set; } = true;
        public System.Collections.Generic.IReadOnlyList<EngineParam> Params { get; internal set; }
            = new System.Collections.Generic.List<EngineParam>();
        /// <summary>Project functions that call this external.</summary>
        public System.Collections.Generic.IReadOnlyList<string> Callers { get; internal set; }
            = new System.Collections.Generic.List<string>();

        /// <summary>C signature, e.g. "void IfxCpu_syncEvent(Ifx_SRC_SRCR *src)".</summary>
        public string Signature
        {
            get
            {
                if (!SignatureKnown) return Name + "(?)";
                var sb = new System.Text.StringBuilder();
                sb.Append(string.IsNullOrEmpty(ReturnType) ? "void" : ReturnType).Append(' ').Append(Name).Append('(');
                if (Params.Count == 0) sb.Append("void");
                for (int i = 0; i < Params.Count; i++)
                {
                    if (i > 0) sb.Append(", ");
                    sb.Append(Params[i].Type);
                    if (!string.IsNullOrEmpty(Params[i].Name)) sb.Append(' ').Append(Params[i].Name);
                }
                return sb.Append(')').ToString();
            }
        }

        public string Source
        {
            get
            {
                switch (Origin)
                {
                    case DependencyOrigin.StdLib:    return "Standard Library";
                    case DependencyOrigin.Toolchain: return "Toolchain";
                    case DependencyOrigin.Project:   return "Project";
                    case DependencyOrigin.iLLD:      return "iLLD";
                    default:                         return "OS";
                }
            }
        }
        public override string ToString() => Name;
    }

    /// <summary>A function ranked by complexity (fan-out + cyclomatic).</summary>
    public sealed class EngineComplexFunction
    {
        public string Name       { get; internal set; }
        public int    FanOut     { get; internal set; }
        public int    Cyclomatic { get; internal set; }
    }

    /// <summary>A global variable discovered by analysis.</summary>
    public sealed class EngineGlobal
    {
        public string Name      { get; internal set; }
        public string Type      { get; internal set; }
        public bool   IsDefined { get; internal set; }
        public int    Readers   { get; internal set; }
        public int    Writers   { get; internal set; }
    }

    /// <summary>A type definition (struct/union/enum/typedef).</summary>
    public sealed class EngineType
    {
        public string Name        { get; internal set; }
        public int    KindCode    { get; internal set; }   // 0 struct, 1 union, 2 enum, 3 typedef
        public int    MemberCount { get; internal set; }
        public string Kind
        {
            get
            {
                switch (KindCode)
                {
                    case 1:  return "union";
                    case 2:  return "enum";
                    case 3:  return "typedef";
                    default: return "struct";
                }
            }
        }
    }

    /// <summary>A function discovered by Import + Analyze.</summary>
    public sealed class EngineFunction
    {
        public string Name          { get; internal set; }
        public string ReturnType    { get; internal set; }
        public string File          { get; internal set; }
        public int    Line          { get; internal set; }
        public int    Column        { get; internal set; }
        public bool   IsStatic      { get; internal set; }
        public int    ReadsGlobals  { get; internal set; }
        public int    WritesGlobals { get; internal set; }
        public int    Calls         { get; internal set; }
        public System.Collections.Generic.List<EngineParam> Params { get; } = new System.Collections.Generic.List<EngineParam>();
        public System.Collections.Generic.List<string> Callees { get; } = new System.Collections.Generic.List<string>();

        public string Signature
        {
            get
            {
                var sb = new System.Text.StringBuilder();
                sb.Append(ReturnType).Append(' ').Append(Name).Append('(');
                for (int i = 0; i < Params.Count; i++)
                {
                    if (i > 0) sb.Append(", ");
                    sb.Append(Params[i].ToString());
                }
                if (Params.Count == 0) sb.Append("void");
                sb.Append(')');
                return sb.ToString();
            }
        }
        public override string ToString() => Name;
    }

    /// <summary>Summary of a project handle.</summary>
    public sealed class ProjectInfo
    {
        public string Name             { get; internal set; }
        public string SourceUnit       { get; internal set; }
        public string ProfileId        { get; internal set; }
        public int    CaseCount        { get; internal set; }
        public int    RequirementCount { get; internal set; }
        public int    SchemaVersion    { get; internal set; }
    }

    /// <summary>
    /// A live project handle owned by the native engine. Disposing it closes the native project.
    /// M18A: creation/opening entry point only - no parsing, generation, execution, or reporting.
    /// </summary>
    public sealed partial class EngineProject : IDisposable
    {
        private IntPtr _handle;
        internal EngineProject(IntPtr handle) { _handle = handle; }

        public ProjectInfo GetInfo()
        {
            var native = new ProjectInfoNative();
            EngineStatus st = NativeMethods.cdi_project_get_info(_handle, ref native);
            if (st != EngineStatus.Ok)
                throw new EngineException(st, "cdi_project_get_info failed: " + CandoItEngine.Describe(st));
            return new ProjectInfo
            {
                Name             = native.Name,
                SourceUnit       = native.SourceUnit,
                ProfileId        = native.ProfileId,
                CaseCount        = (int)native.CaseCount,
                RequirementCount = (int)native.RequirementCount,
                SchemaVersion    = (int)native.SchemaVersion,
            };
        }

        /// <summary>M18B: attach a source file to the project.</summary>
        public void AddSource(string path)
        {
            EngineStatus st = NativeMethods.cdi_project_add_source(_handle, path);
            if (st != EngineStatus.Ok)
                throw new EngineException(st, "cdi_project_add_source failed: " + CandoItEngine.Describe(st));
        }

        /// <summary>Add a header search directory so #include resolves during Analyze.</summary>
        public void AddIncludeDir(string path)
        {
            EngineStatus st = NativeMethods.cdi_project_add_include_dir(_handle, path);
            if (st != EngineStatus.Ok)
                throw new EngineException(st, "cdi_project_add_include_dir failed: " + CandoItEngine.Describe(st));
        }

        // --- Toolchain configuration (ABI minor 23) --------------------------------------------
        // The compiler is DECLARED, not guessed, and every setter has a reader so a run can report
        // exactly which toolchain produced it.

        /// <summary>Choose the execution backend (e.g. "gcc") and, optionally, its path (empty = discover).</summary>
        public void SetCompiler(string backendId, string compilerPath)
        {
            EngineStatus st = NativeMethods.cdi_project_set_compiler(_handle, backendId ?? "", compilerPath ?? "");
            if (st != EngineStatus.Ok)
                throw new EngineException(st, "cdi_project_set_compiler failed: " + CandoItEngine.Describe(st));
        }

        /// <summary>The configured compiler backend id and path (each empty when unset).</summary>
        public (string BackendId, string CompilerPath) GetCompiler()
        {
            var id = new PathInfoNative { Size = (uint)Marshal.SizeOf<PathInfoNative>() };
            var path = new PathInfoNative { Size = (uint)Marshal.SizeOf<PathInfoNative>() };
            EngineStatus st = NativeMethods.cdi_project_get_compiler(_handle, ref id, ref path);
            if (st != EngineStatus.Ok)
                throw new EngineException(st, "cdi_project_get_compiler failed: " + CandoItEngine.Describe(st));
            return (id.Path ?? "", path.Path ?? "");
        }

        /// <summary>Add a preprocessor define ("NAME" or "NAME=VALUE"), used by analysis and build.</summary>
        public void AddDefine(string define)
        {
            EngineStatus st = NativeMethods.cdi_project_add_define(_handle, define);
            if (st != EngineStatus.Ok)
                throw new EngineException(st, "cdi_project_add_define failed: " + CandoItEngine.Describe(st));
        }

        /// <summary>The configured preprocessor defines, in order.</summary>
        public System.Collections.Generic.IReadOnlyList<string> GetDefines() =>
            ReadPathList(NativeMethods.cdi_project_get_define_count, NativeMethods.cdi_project_get_define);

        /// <summary>Add a compiler flag, passed verbatim when the harness is built.</summary>
        public void AddCompilerFlag(string flag)
        {
            EngineStatus st = NativeMethods.cdi_project_add_compiler_flag(_handle, flag);
            if (st != EngineStatus.Ok)
                throw new EngineException(st, "cdi_project_add_compiler_flag failed: " + CandoItEngine.Describe(st));
        }

        /// <summary>The configured compiler flags, in order.</summary>
        public System.Collections.Generic.IReadOnlyList<string> GetCompilerFlags() =>
            ReadPathList(NativeMethods.cdi_project_get_compiler_flag_count, NativeMethods.cdi_project_get_compiler_flag);

        /// <summary>
        /// One instrumentation probe: its source line, kind, and whether the last run hit it.
        /// </summary>
        public readonly struct CoveragePoint
        {
            public CoveragePoint(uint id, uint kind, uint line, bool hit)
            {
                Id = id; Kind = kind; Line = line; Hit = hit;
            }
            public uint Id { get; }
            public uint Kind { get; }   // 0 stmt, 1 dec-T, 2 dec-F, 3 cond-T, 4 cond-F, 5 case
            public uint Line { get; }
            public bool Hit { get; }
        }

        /// <summary>
        /// The coverage MAP for a function: every probe's source line, kind and hit state (ABI 24).
        /// </summary>
        /// <remarks>
        /// The per-line data a source-coverage overlay renders. `Hit` is meaningful only after a run
        /// on a coverage-instrumented harness; before that every probe reports not-hit ("not
        /// measured"). Empty when the function was not instrumented.
        /// </remarks>
        public System.Collections.Generic.IReadOnlyList<CoveragePoint> GetCoveragePoints(string cutName)
        {
            EngineStatus st = NativeMethods.cdi_project_get_coverage_point_count(_handle, cutName, out uint n);
            if (st != EngineStatus.Ok)
            {
                return System.Array.Empty<CoveragePoint>();   // not instrumented / no such CUT
            }
            var list = new System.Collections.Generic.List<CoveragePoint>((int)n);
            for (uint i = 0; i < n; i++)
            {
                var p = new CoveragePointNative { Size = (uint)Marshal.SizeOf<CoveragePointNative>() };
                if (NativeMethods.cdi_project_get_coverage_point(_handle, cutName, i, ref p) == EngineStatus.Ok)
                {
                    list.Add(new CoveragePoint(p.Id, p.Kind, p.Line, p.Hit != 0));
                }
            }
            return list;
        }

        /// <summary>
        /// The probe ids ONE test hit - its execution path, for per-test coverage (ABI 24).
        /// </summary>
        /// <remarks>
        /// Cross-reference these ids with <see cref="GetCoveragePoints"/> to get the source lines the
        /// test exercised. <paramref name="testIndex"/> is the same ordering as the generated tests.
        /// Empty before a run.
        /// </remarks>
        public System.Collections.Generic.IReadOnlyList<uint> GetTestCoveredIds(string cutName, int testIndex)
        {
            EngineStatus st = NativeMethods.cdi_project_get_test_coverage_count(
                _handle, cutName, (uint)testIndex, out uint n);
            if (st != EngineStatus.Ok)
            {
                return System.Array.Empty<uint>();
            }
            var ids = new System.Collections.Generic.List<uint>((int)n);
            for (uint i = 0; i < n; i++)
            {
                if (NativeMethods.cdi_project_get_test_covered_id(_handle, cutName, (uint)testIndex, i, out uint id)
                    == EngineStatus.Ok)
                {
                    ids.Add(id);
                }
            }
            return ids;
        }

        /// <summary>Clear compiler, defines, flags and include dirs - so applying a config is a REPLACE.</summary>
        public void ClearToolchain()
        {
            EngineStatus st = NativeMethods.cdi_project_clear_toolchain(_handle);
            if (st != EngineStatus.Ok)
                throw new EngineException(st, "cdi_project_clear_toolchain failed: " + CandoItEngine.Describe(st));
        }

        // Shared reader for the count+get pair backing defines and flags.
        private delegate EngineStatus CountFn(IntPtr project, out uint count);
        private delegate EngineStatus GetFn(IntPtr project, uint index, ref PathInfoNative item);

        private System.Collections.Generic.IReadOnlyList<string> ReadPathList(CountFn count, GetFn get)
        {
            EngineStatus st = count(_handle, out uint n);
            if (st != EngineStatus.Ok)
                throw new EngineException(st, "toolchain count query failed: " + CandoItEngine.Describe(st));
            var list = new System.Collections.Generic.List<string>((int)n);
            for (uint i = 0; i < n; i++)
            {
                var item = new PathInfoNative { Size = (uint)Marshal.SizeOf<PathInfoNative>() };
                if (get(_handle, i, ref item) == EngineStatus.Ok)
                    list.Add(item.Path ?? "");
            }
            return list;
        }

        /// <summary>M18B: parse + analyze the attached sources and return the discovered functions.</summary>
        public System.Collections.Generic.IReadOnlyList<EngineFunction> Analyze()
        {
            EngineStatus st = NativeMethods.cdi_project_analyze(_handle);
            if (st != EngineStatus.Ok)
                throw new EngineException(st, "cdi_project_analyze failed: " + CandoItEngine.Describe(st));
            return GetFunctions();
        }

        /// <summary>The functions discovered by the last Analyze.</summary>
        public System.Collections.Generic.IReadOnlyList<EngineFunction> GetFunctions()
        {
            var list = new System.Collections.Generic.List<EngineFunction>();
            if (NativeMethods.cdi_project_get_function_count(_handle, out uint count) != EngineStatus.Ok)
                return list;
            for (uint i = 0; i < count; i++)
            {
                var n = new FunctionInfoNative();
                if (NativeMethods.cdi_project_get_function(_handle, i, ref n) != EngineStatus.Ok) continue;
                var fn = new EngineFunction
                {
                    Name = n.Name, ReturnType = n.ReturnType, File = n.File, Line = (int)n.Line, Column = (int)n.Column,
                    IsStatic = n.IsStatic != 0, ReadsGlobals = (int)n.ReadsGlobals,
                    WritesGlobals = (int)n.WritesGlobals, Calls = (int)n.Calls,
                };
                for (uint j = 0; j < n.ParamCount; j++)
                {
                    var pn = new ParamInfoNative();
                    if (NativeMethods.cdi_project_get_param(_handle, i, j, ref pn) != EngineStatus.Ok) continue;
                    fn.Params.Add(new EngineParam { Name = pn.Name, Type = pn.Type, IsPointer = pn.IsPointer != 0 });
                }
                if (NativeMethods.cdi_project_get_function_callee_count(_handle, i, out uint ccount) == EngineStatus.Ok)
                    for (uint k = 0; k < ccount; k++)
                    {
                        var nn = new NameInfoNative();
                        if (NativeMethods.cdi_project_get_function_callee(_handle, i, k, ref nn) == EngineStatus.Ok)
                            fn.Callees.Add(nn.Name);
                    }
                list.Add(fn);
            }
            return list;
        }

        /// <summary>Aggregate analysis metrics from the last Analyze.</summary>
        public EngineAnalysisSummary GetAnalysisSummary()
        {
            // Size MUST be set before the call. It is how the engine knows how many bytes it may
            // write, and leaving it 0 said "I have told you nothing" - which was survivable only
            // while the two layouts happened to match exactly. The first append-only growth on the
            // native side then wrote past the end of this struct and took the process down.
            var n = new AnalysisSummaryNative { Size = (uint)Marshal.SizeOf<AnalysisSummaryNative>() };
            if (NativeMethods.cdi_project_get_analysis_summary(_handle, ref n) != EngineStatus.Ok)
                return new EngineAnalysisSummary();
            return new EngineAnalysisSummary
            {
                TranslationUnits = (int)n.TranslationUnits, Functions = (int)n.Functions,
                Globals = (int)n.Globals, Structs = (int)n.Structs, Enums = (int)n.Enums,
                Typedefs = (int)n.Typedefs, ProjectFunctions = (int)n.ProjectFunctions,
                ExternalFunctions = (int)n.ExternalFunctions, ExternalGlobals = (int)n.ExternalGlobals,
                CallNodes = (int)n.CallNodes, DirectCalls = (int)n.DirectCalls,
                IndirectCalls = (int)n.IndirectCalls, ReachableFunctions = (int)n.ReachableFunctions,
                RecursiveFunctions = (int)n.RecursiveFunctions, Dependencies = (int)n.Dependencies,
                DiagHint = (int)n.DiagHint, DiagInfo = (int)n.DiagInfo,
                DiagWarning = (int)n.DiagWarning, DiagError = (int)n.DiagError,
                DiagFatal = (int)n.DiagFatal, DiagTruncated = n.DiagTruncated != 0,
            };
        }

        /// <summary>External dependencies referenced by the analyzed code (most-referenced first).</summary>
        public System.Collections.Generic.IReadOnlyList<EngineDependency> GetDependencies()
        {
            var list = new System.Collections.Generic.List<EngineDependency>();
            if (NativeMethods.cdi_project_get_dependency_count(_handle, out uint count) != EngineStatus.Ok)
                return list;
            for (uint i = 0; i < count; i++)
            {
                var n = new DependencyInfoNative();
                if (NativeMethods.cdi_project_get_dependency(_handle, i, ref n) != EngineStatus.Ok) continue;

                var ps = new System.Collections.Generic.List<EngineParam>((int)n.ParamCount);
                for (uint p = 0; p < n.ParamCount; p++)
                {
                    var pn = new ParamInfoNative();
                    if (NativeMethods.cdi_project_get_dependency_param(_handle, i, p, ref pn) != EngineStatus.Ok) continue;
                    ps.Add(new EngineParam { Name = pn.Name, Type = pn.Type, IsPointer = pn.IsPointer != 0 });
                }
                var cs = new System.Collections.Generic.List<string>((int)n.CallerCount);
                for (uint c = 0; c < n.CallerCount; c++)
                {
                    var cn = new NameInfoNative();
                    if (NativeMethods.cdi_project_get_dependency_caller(_handle, i, c, ref cn) != EngineStatus.Ok) continue;
                    cs.Add(cn.Name);
                }
                list.Add(new EngineDependency
                {
                    Name = n.Name, RefCount = (int)n.RefCount, Origin = (DependencyOrigin)n.Origin,
                    ReturnType = n.ReturnType, File = n.File,
                    SignatureKnown = n.SignatureKnown != 0, IsFunction = n.IsFunction != 0,
                    Params = ps, Callers = cs,
                });
            }
            list.Sort((a, b) => b.RefCount.CompareTo(a.RefCount));
            return list;
        }

        /// <summary>Functions ranked by complexity (cyclomatic, then fan-out).</summary>
        public System.Collections.Generic.IReadOnlyList<EngineComplexFunction> GetComplexFunctions()
        {
            var list = new System.Collections.Generic.List<EngineComplexFunction>();
            if (NativeMethods.cdi_project_get_complex_function_count(_handle, out uint count) != EngineStatus.Ok)
                return list;
            for (uint i = 0; i < count; i++)
            {
                var n = new ComplexFunctionNative();
                if (NativeMethods.cdi_project_get_complex_function(_handle, i, ref n) != EngineStatus.Ok) continue;
                list.Add(new EngineComplexFunction { Name = n.Name, FanOut = (int)n.FanOut, Cyclomatic = (int)n.Cyclomatic });
            }
            return list;
        }

        /// <summary>Global variables discovered by the last Analyze.</summary>
        public System.Collections.Generic.IReadOnlyList<EngineGlobal> GetGlobals()
        {
            var list = new System.Collections.Generic.List<EngineGlobal>();
            if (NativeMethods.cdi_project_get_global_count(_handle, out uint count) != EngineStatus.Ok) return list;
            for (uint i = 0; i < count; i++)
            {
                var n = new GlobalInfoNative();
                if (NativeMethods.cdi_project_get_global(_handle, i, ref n) != EngineStatus.Ok) continue;
                list.Add(new EngineGlobal { Name = n.Name, Type = n.Type, IsDefined = n.IsDefined != 0,
                    Readers = (int)n.Readers, Writers = (int)n.Writers });
            }
            return list;
        }

        /// <summary>Type definitions (struct/union/enum/typedef) discovered by the last Analyze.</summary>
        public System.Collections.Generic.IReadOnlyList<EngineType> GetTypes()
        {
            var list = new System.Collections.Generic.List<EngineType>();
            if (NativeMethods.cdi_project_get_type_count(_handle, out uint count) != EngineStatus.Ok) return list;
            for (uint i = 0; i < count; i++)
            {
                var n = new TypeInfoNative();
                if (NativeMethods.cdi_project_get_type(_handle, i, ref n) != EngineStatus.Ok) continue;
                list.Add(new EngineType { Name = n.Name, KindCode = (int)n.Kind, MemberCount = (int)n.MemberCount });
            }
            return list;
        }

        public void Dispose()
        {
            if (_handle != IntPtr.Zero)
            {
                NativeMethods.cdi_project_close(_handle);
                _handle = IntPtr.Zero;
            }
        }
    }

    public sealed partial class CandoItEngine
    {
        private IntPtr Raw => _handle.DangerousGetHandle();

        /// <summary>Engine information + readiness (version, ABI, profile/backend counts).</summary>
        public EngineInfo GetInfo()
        {
            var n = new EngineInfoNative();
            EngineStatus st = NativeMethods.cdi_engine_get_info(Raw, ref n);
            if (st != EngineStatus.Ok)
                throw new EngineException(st, "cdi_engine_get_info failed: " + Describe(st));
            return new EngineInfo
            {
                Ready         = n.Ready != 0,
                AbiMajor      = (int)n.AbiMajor,
                AbiMinor      = (int)n.AbiMinor,
                EngineVersion = n.EngineVersion,
                BuildConfig   = n.BuildConfig,
                ProfileCount  = (int)n.ProfileCount,
                BackendCount  = (int)n.BackendCount,
            };
        }

        /// <summary>The compiler profiles the engine knows about.</summary>
        public IReadOnlyList<CompilerProfile> GetCompilerProfiles()
        {
            var info = GetInfo();
            var list = new List<CompilerProfile>(info.ProfileCount);
            for (uint i = 0; i < info.ProfileCount; i++)
            {
                var n = new ProfileInfoNative();
                EngineStatus st = NativeMethods.cdi_engine_get_profile(Raw, i, ref n);
                if (st != EngineStatus.Ok) continue;
                list.Add(new CompilerProfile { Id = n.Id, Name = n.Name });
            }
            return list;
        }

        /// <summary>The execution backends the engine can run through, with capabilities/availability.</summary>
        public IReadOnlyList<ExecutionBackend> GetExecutionBackends()
        {
            var info = GetInfo();
            var list = new List<ExecutionBackend>(info.BackendCount);
            for (uint i = 0; i < info.BackendCount; i++)
            {
                var n = new BackendInfoNative();
                EngineStatus st = NativeMethods.cdi_engine_get_backend(Raw, i, ref n);
                if (st != EngineStatus.Ok) continue;
                list.Add(new ExecutionBackend
                {
                    Id           = n.Id,
                    Name         = n.Name,
                    Version      = n.Version,
                    Available    = n.Available != 0,
                    Capabilities = (BackendCapabilities)n.Capabilities,
                });
            }
            return list;
        }

        /// <summary>Create a new (empty) project. M18A entry point only - no parsing/generation.</summary>
        public EngineProject CreateProject(string name, string sourceUnit)
        {
            EngineStatus st = NativeMethods.cdi_project_create(Raw, name ?? "untitled", sourceUnit ?? "", out IntPtr p);
            if (st != EngineStatus.Ok)
                throw new EngineException(st, "cdi_project_create failed: " + Describe(st));
            return new EngineProject(p);
        }

        /// <summary>Open an existing persisted project (.json). Deserialise only.</summary>
        public EngineProject OpenProject(string path)
        {
            EngineStatus st = NativeMethods.cdi_project_open(Raw, path, out IntPtr p);
            if (st != EngineStatus.Ok)
                throw new EngineException(st, "cdi_project_open failed: " + Describe(st));
            return new EngineProject(p);
        }
    }
}
