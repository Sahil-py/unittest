using CanDoIt.Engine.Interop;
using CanDoIt.TestStudio.Core.Engine;

namespace CanDoIt.TestStudio.Engine;

/// <summary>
/// An <see cref="IEngineSession"/> over the existing managed ABI facade.
/// </summary>
/// <remarks>
/// <para>
/// TRANSLATION ONLY. It converts facade types into the Core projections and nothing else - no
/// threading, no caching, no policy. Everything above it therefore depends on Core abstractions
/// and never on the interop assembly.
/// </para>
/// <para>
/// The facade already performs the ABI handshake in <c>CandoItEngine.Create</c> and owns the
/// native handle through a SafeHandle, so this type deliberately adds no lifetime logic of its
/// own; disposing it disposes the engine.
/// </para>
/// </remarks>
internal sealed class InteropEngineSession : IEngineSession
{
    private readonly CandoItEngine _engine;

    // The working project is RETAINED across generate -> run -> record.
    //
    // Generated tests and any recorded baseline live INSIDE the engine's project. Creating a fresh
    // one per call would discard both: a run would find no tests, and a baseline would vanish the
    // moment it was recorded. The gateway serialises every call onto one thread, so a single
    // mutable field is safe here and a dictionary would only add bookkeeping.
    private EngineProject? _project;
    private string? _projectUnit;
    private ToolchainConfiguration? _projectToolchain;   // config the live project was built with

    private InteropEngineSession(CandoItEngine engine, string abiVersion)
    {
        _engine = engine;
        AbiVersion = abiVersion;
    }

    /// <inheritdoc />
    public string AbiVersion { get; }

    /// <summary>Opens a session, translating interop failures into the two expected outcomes.</summary>
    public static IEngineSession Open()
    {
        string abi;
        try
        {
            abi = CandoItEngine.GetAbiVersion().ToString();
        }
        catch (Exception ex) when (IsLoadFailure(ex))
        {
            // The native library is absent or unloadable. Expected on a machine where the
            // engine has not been built; the application must still run.
            throw new EngineUnavailableException(
                "The CanDoIt engine library could not be loaded. Engine features are unavailable.", ex);
        }

        try
        {
            return new InteropEngineSession(CandoItEngine.Create(), abi);
        }
        catch (EngineException ex) when (ex.Status == EngineStatus.AbiVersionMismatch)
        {
            throw new EngineVersionMismatchException(ex.Message, ex);
        }
        catch (EngineException ex)
        {
            throw new EngineUnavailableException("The engine could not be initialised: " + ex.Message, ex);
        }
        catch (Exception ex) when (IsLoadFailure(ex))
        {
            throw new EngineUnavailableException(
                "The CanDoIt engine library could not be loaded. Engine features are unavailable.", ex);
        }
    }

    /// <inheritdoc />
    public EngineDescription Describe()
    {
        EngineInfo info = _engine.GetInfo();
        return new EngineDescription(
            info.Ready,
            $"{info.AbiMajor}.{info.AbiMinor}",
            info.EngineVersion ?? string.Empty,
            info.BuildConfig ?? string.Empty,
            info.ProfileCount,
            info.BackendCount);
    }

    /// <inheritdoc />
    public IReadOnlyList<CompilerProfileRef> GetProfiles() =>
        _engine.GetCompilerProfiles()
            .Select(p => new CompilerProfileRef(p.Id ?? string.Empty, p.Name ?? string.Empty))
            .ToArray();

    /// <inheritdoc />
    public IReadOnlyList<ExecutionBackendRef> GetBackends() =>
        _engine.GetExecutionBackends()
            .Select(b => new ExecutionBackendRef(
                b.Id ?? string.Empty,
                b.Name ?? string.Empty,
                b.Version ?? string.Empty,
                b.Available,
                Translate(b.Capabilities)))
            .ToArray();

    /// <inheritdoc />
    public TestGenerationResult GenerateTests(GenerateTestsRequest request)
    {
        ArgumentNullException.ThrowIfNull(request);

        // Same source-unit mapping as Analyze: cdi_project_create needs one unit, and generation
        // targets exactly that unit, so here the choice is meaningful rather than incidental.
        //
        // Reused when the unit is unchanged, so generating a second function from the same file
        // keeps the first function's tests (and baseline) alive alongside it.
        EngineProject project = EnsureProject(request.UnitPath, request.IncludeDirs, request.Toolchain);

        // Zero cases is not an error - it is the engine reporting that the function exposes
        // nothing to derive a requirement from. TestGenerationResult.IsDegenerate carries that.
        project.GenerateTests(request.UnitPath, request.CutName);

        return new TestGenerationResult(request.CutName, Project(project, request.CutName));
    }

    private EngineProject EnsureProject(
        string unitPath, IReadOnlyList<string> includeDirs, ToolchainConfiguration? toolchain = null)
    {
        // Reuse only when the unit AND the toolchain are unchanged. The toolchain is applied at
        // project creation and captured onto generated tests, so a changed configuration must
        // rebuild the project or the next generation would carry the OLD compiler/defines/flags -
        // a certification tool silently testing with the wrong configuration is the failure this
        // whole feature exists to prevent.
        if (_project is not null
            && string.Equals(_projectUnit, unitPath, StringComparison.OrdinalIgnoreCase)
            && Equals(_projectToolchain, toolchain))
        {
            return _project;
        }

        _project?.Dispose();
        _project = _engine.CreateProject("tests", unitPath);
        _projectUnit = unitPath;
        _projectToolchain = toolchain;

        // Instrument for coverage BEFORE generation - the probes are placed at generation time, so a
        // project that generates without this can never report coverage, and the source overlay
        // stays blank however many times the user runs. Coverage is a core surface of a unit-testing
        // tool, so it is always on (the plain-C probes survive every backend); the run still reports
        // it only when a harness actually carries probes.
        _project.SetCoverage(true);

        // Include directories BEFORE anything else: they must be known when #include is resolved.
        foreach (string directory in includeDirs)
        {
            _project.AddIncludeDir(directory);
        }

        // The DECLARED toolchain: compiler (+ optional path), preprocessor defines and build flags.
        // Applied through the engine's own setters so the run builds the harness exactly as
        // configured, and so the configuration is reportable for provenance.
        if (toolchain is not null && toolchain.HasCompiler)
        {
            _project.SetCompiler(toolchain.CompilerId, toolchain.CompilerPath);
            foreach (string define in toolchain.Defines)
            {
                _project.AddDefine(define);
            }
            foreach (string flag in toolchain.Flags)
            {
                _project.AddCompilerFlag(flag);
            }
        }

        return _project;
    }

    /// <summary>Maps <c>ParamRole</c> across the Interop seam without depending on its numbering.</summary>
    private static Core.Engine.ParameterRole MapRole(ParamRole role) => role switch
    {
        ParamRole.Scalar => Core.Engine.ParameterRole.Scalar,
        ParamRole.Pointer => Core.Engine.ParameterRole.Pointer,
        ParamRole.Enum => Core.Engine.ParameterRole.Enum,
        ParamRole.Boolean => Core.Engine.ParameterRole.Boolean,
        ParamRole.Struct => Core.Engine.ParameterRole.Struct,
        ParamRole.FunctionPtr => Core.Engine.ParameterRole.FunctionPtr,
        _ => Core.Engine.ParameterRole.Unknown,
    };

    /// <summary>Projects the engine's test cases into the Core contract the UI binds to.</summary>
    private static IReadOnlyList<TestCaseRef> Project(EngineProject project, string cutName)
    {
        // The PLAN knows each parameter's role and the values the engine recommends; the CASE knows
        // which value this particular test used. Joining them by name is what lets the editor offer
        // an enum's enumerators instead of a free-text box. Missing plan data degrades to a plain
        // scalar - never to a guess.
        var planByName = new Dictionary<string, EnginePlanParam>(StringComparer.Ordinal);
        try
        {
            foreach (EnginePlanParam p in project.GetPlan(cutName).Params)
            {
                if (!string.IsNullOrEmpty(p.Name)) planByName[p.Name] = p;
            }
        }
        catch (Exception)
        {
            // A plan is an enhancement to the editor, not a precondition for showing tests.
        }

        var tests = new List<TestCaseRef>();
        foreach (EngineTest t in project.GetTests(cutName))
        {
            tests.Add(new TestCaseRef(
                t.Id,
                t.Name ?? string.Empty,
                t.Cut ?? cutName,
                t.Category ?? string.Empty,
                t.Justification ?? string.Empty,
                (TestOracleClass)(int)t.OracleClass,
                (TestOracleKind)(int)t.OracleKind,
                t.OracleReason ?? string.Empty,
                t.HasExpectedReturn,
                t.ExpectedReturn,
                (TestVerdict)(int)t.LastResult,
                (Core.Engine.TestOrigin)(int)t.Origin,
                t.Enabled,
                t.StableKey ?? string.Empty,
                t.Inputs.Select(i =>
                {
                    string target = i.Target ?? string.Empty;
                    planByName.TryGetValue(target, out EnginePlanParam? plan);
                    return new TestInputRef(
                        i.IsGlobal, target, i.TypeText ?? string.Empty, i.Value ?? string.Empty,
                        plan is null ? Core.Engine.ParameterRole.Scalar : MapRole(plan.Role),
                        plan is null
                            ? []
                            : plan.Values
                                  .Select(v => new RecommendedValueRef(
                                      v.Value ?? string.Empty, v.Category ?? string.Empty, v.Why ?? string.Empty))
                                  .ToArray());
                }).ToArray(),
                t.Stubs.Select(sb => new TestStubRef(
                    sb.Name ?? string.Empty, sb.ConfigureReturn, sb.ReturnValue,
                    sb.ExpectCalled, sb.ExpectedCallCount)).ToArray(),
                t.ExpectedGlobals.Select(g => new ExpectedGlobalRef(g.Name ?? string.Empty, g.Value)).ToArray(),
                t.Requirements.ToArray()));
        }

        return tests;
    }

    public TestRunResult RunTests(RunTestsRequest request)
    {
        ArgumentNullException.ThrowIfNull(request);

        if (_project is null)
        {
            // Running before generating is a workflow error, not an engine failure, and saying so
            // is more useful than an empty result.
            return new TestRunResult(request.CutName, false, 0, 0, 0, 0, string.Empty,
                "No tests have been generated yet.", []);
        }

        EngineRunSummary s = _project.RunTests(request.CutName, request.BackendId);
        return new TestRunResult(
            request.CutName, s.Ran, s.Total, s.Passed, s.Failed, s.Regressions,
            s.BackendId, s.Detail, Project(_project, request.CutName));
    }

    public BaselineResult RecordBaseline(RecordBaselineRequest request)
    {
        ArgumentNullException.ThrowIfNull(request);

        if (_project is null)
        {
            return new BaselineResult(request.CutName, false, 0, 0, string.Empty,
                "No tests have been generated yet.", []);
        }

        // Passed carries how many cases now HAVE expected values - see the ABI contract.
        EngineRunSummary s = _project.RecordGolden(request.CutName, request.BackendId);
        return new BaselineResult(
            request.CutName, s.Ran, s.Total, s.Passed, s.BackendId, s.Detail,
            Project(_project, request.CutName));
    }

    public CoverageMap GetCoverage(string cutName)
    {
        ArgumentException.ThrowIfNullOrEmpty(cutName);

        // No project means nothing was generated - an empty map, not an error. Reading coverage is a
        // pure projection of what the last generation + run already measured.
        if (_project is null)
        {
            return CoverageMap.Empty;
        }

        var probes = new List<CoverageProbe>();
        foreach (EngineProject.CoveragePoint p in _project.GetCoveragePoints(cutName))
        {
            probes.Add(new CoverageProbe((int)p.Line, p.Hit));
        }
        return CoverageMap.Build(probes);
    }

    public CoverageMap GetTestCoverage(string cutName, int testIndex)
    {
        ArgumentException.ThrowIfNullOrEmpty(cutName);

        if (_project is null || testIndex < 0)
        {
            return CoverageMap.Empty;
        }

        // The probe ids THIS test hit, folded back onto the shared point map: a point is "hit" for
        // this test when the test's covered set contains its id. Same points as the aggregate map,
        // different hit set - so a line covered by the suite but NOT by this test reads uncovered
        // for the test, which is the whole point of per-test coverage.
        var covered = new HashSet<uint>(_project.GetTestCoveredIds(cutName, testIndex));
        var probes = new List<CoverageProbe>();
        foreach (EngineProject.CoveragePoint p in _project.GetCoveragePoints(cutName))
        {
            probes.Add(new CoverageProbe((int)p.Line, covered.Contains(p.Id)));
        }
        return CoverageMap.Build(probes);
    }

    public Core.Abi.AnalysisReport Analyze(AnalysisRequest request)
    {
        ArgumentNullException.ThrowIfNull(request);

        if (request.SourceFiles.Count == 0)
        {
            return Core.Abi.AnalysisReport.Empty;
        }

        // SOURCE-UNIT MAPPING, forced by the ABI: cdi_project_create requires ONE source unit,
        // with the rest attached afterwards. There is no project configuration yet to say which
        // file is primary, so the first source is used purely to satisfy the call; every source
        // is then attached explicitly, so the choice does not affect what gets analysed.
        using EngineProject project = _engine.CreateProject(request.Name, request.SourceFiles[0]);

        // Include directories BEFORE sources: they must be known when #include is resolved.
        foreach (string directory in request.IncludeDirs)
        {
            project.AddIncludeDir(directory);
        }

        foreach (string source in request.SourceFiles)
        {
            project.AddSource(source);
        }

        IReadOnlyList<EngineFunction> functions = project.Analyze();

        // The summary is read AFTER Analyze: it carries the diagnostic counts the analysis just
        // produced, which is how the caller learns whether the code actually parsed.
        EngineAnalysisSummary summary = project.GetAnalysisSummary();

        return new Core.Abi.AnalysisReport(
            ToSnapshot(functions, request.SourceFiles),
            new Core.Abi.DiagnosticSummary(
                summary.DiagHint,
                summary.DiagInfo,
                summary.DiagWarning,
                summary.DiagError,
                summary.DiagFatal,
                summary.DiagTruncated));
    }

    /// <summary>Groups the engine's flat function list into per-file translation units.</summary>
    /// <remarks>
    /// OBSERVED: the engine reports <c>file</c> as a BASE NAME (<c>math_utils.c</c>), while the
    /// application addresses translation units by full path. Rather than change the ABI, the full
    /// path is restored from the source list this very call submitted - the information was never
    /// lost, only omitted from the reply. A name the request did not contain is left untouched
    /// rather than guessed at.
    /// </remarks>
    private static Core.Abi.IAbiSnapshot ToSnapshot(
        IReadOnlyList<EngineFunction> functions, IReadOnlyList<string> submittedSources)
    {
        // Ambiguous base names (two "util.c" in different folders) cannot be resolved this way,
        // so they are deliberately excluded and left as the engine reported them.
        Dictionary<string, string> byName = submittedSources
            .GroupBy(Path.GetFileName, StringComparer.OrdinalIgnoreCase)
            .Where(g => g.Count() == 1)
            .ToDictionary(g => g.Key!, g => g.First(), StringComparer.OrdinalIgnoreCase);

        var units = functions
            .GroupBy(f => Resolve(f.File, byName), StringComparer.OrdinalIgnoreCase)
            .Select(group => (Core.Abi.ITranslationUnit)new Core.Abi.TranslationUnit(
                Path.GetFileName(group.Key),
                group.Key,
                group.Select(f => ToFunction(f, byName)).ToArray()))
            .ToArray();

        return new Core.Abi.AbiSnapshot(units);
    }

    private static string Resolve(string? file, Dictionary<string, string> byName)
    {
        string reported = file ?? string.Empty;
        return byName.TryGetValue(reported, out string? full) ? full : reported;
    }

    private static Core.Abi.IFunctionSymbol ToFunction(
        EngineFunction function, Dictionary<string, string> byName) =>
        new Core.Abi.FunctionSymbol(
            function.Name ?? string.Empty,
            function.ReturnType ?? string.Empty,
            function.Params
                .Select(p => (Core.Abi.IParameterSymbol)new Core.Abi.ParameterSymbol(
                    p.Type ?? string.Empty, p.Name ?? string.Empty))
                .ToArray(),
            new Core.Abi.SourceLocation(Resolve(function.File, byName), function.Line, function.Column));

    /// <summary>Maps the interop capability flags onto the Core projection.</summary>
    private static BackendCapability Translate(BackendCapabilities capabilities)
    {
        var result = BackendCapability.None;
        if (capabilities.HasFlag(BackendCapabilities.Build)) result |= BackendCapability.Build;
        if (capabilities.HasFlag(BackendCapabilities.Execute)) result |= BackendCapability.Execute;
        if (capabilities.HasFlag(BackendCapabilities.Oracle)) result |= BackendCapability.Oracle;
        if (capabilities.HasFlag(BackendCapabilities.Coverage)) result |= BackendCapability.Coverage;
        return result;
    }

    /// <summary>Failures that mean "the native library is not usable", not "the call failed".</summary>
    private static bool IsLoadFailure(Exception ex) =>
        ex is DllNotFoundException or BadImageFormatException or EntryPointNotFoundException
           or TypeInitializationException;

    /// <inheritdoc />
    public void Dispose() => _engine.Dispose();
}

/// <summary>Opens real engine sessions. The production factory.</summary>
public sealed class InteropEngineSessionFactory : IEngineSessionFactory
{
    /// <inheritdoc />
    public IEngineSession Open() => InteropEngineSession.Open();
}
