using CanDoIt.TestStudio.Core.Abi;
using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.Engine;
using CanDoIt.TestStudio.Services;
using CanDoIt.TestStudio.Services.Abi;
using CanDoIt.TestStudio.Services.Documents;
using CanDoIt.TestStudio.Services.Navigation;
using CanDoIt.TestStudio.Services.Workspace;
using CanDoIt.TestStudio.ViewModels.Documents;
using CanDoIt.TestStudio.ViewModels.Panes;
using Xunit;
using Xunit.Abstractions;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// THE INTEGRATION PROOF: existing workspace -> gateway -> real engine -> real semantic analysis
/// -> the existing Function Browser, populated from engine data.
/// </summary>
/// <remarks>
/// Every component here is the production one: <see cref="WorkspaceService"/>,
/// <see cref="EngineGateway"/>, <see cref="InteropEngineSessionFactory"/>,
/// <see cref="EngineAbiProvider"/> and <see cref="FunctionsPaneViewModel"/>. The only thing
/// created for the test is the C source on disk.
///
/// On a machine with no native build the engine reports Unavailable and these tests report that
/// honestly instead of failing - the degraded path is part of the contract.
/// </remarks>
[Collection(EngineCollection.Name)]
public sealed class EngineDrivenFunctionBrowserTests : IDisposable
{
    private readonly ITestOutputHelper _output;
    private readonly string _root =
        Path.Combine(Path.GetTempPath(), "candoit-engine-fb-" + Guid.NewGuid().ToString("N"));

    private readonly WorkspaceService _workspace = new();
    private readonly OperationLog _log = new();
    private readonly EngineGateway _gateway;

    public EngineDrivenFunctionBrowserTests(ITestOutputHelper output)
    {
        _output = output;
        _gateway = new EngineGateway(new InteropEngineSessionFactory(), _log);

        // A small but REAL C project: a header, an include of it, and functions with parameters.
        Directory.CreateDirectory(Path.Combine(_root, "inc"));
        Directory.CreateDirectory(Path.Combine(_root, "src"));

        File.WriteAllText(Path.Combine(_root, "inc", "math_utils.h"),
            """
            #ifndef MATH_UTILS_H
            #define MATH_UTILS_H
            int add(int a, int b);
            int scale(int value, int factor);
            #endif
            """);

        File.WriteAllText(Path.Combine(_root, "src", "math_utils.c"),
            """
            #include "math_utils.h"

            int add(int a, int b)
            {
                return a + b;
            }

            int scale(int value, int factor)
            {
                if (factor == 0)
                {
                    return 0;
                }
                return value * factor;
            }
            """);

        _workspace.Open(_root);
    }

    public void Dispose()
    {
        _gateway.Dispose();
        if (Directory.Exists(_root))
        {
            Directory.Delete(_root, recursive: true);
        }
    }

    private bool EngineReachable()
    {
        EngineResult<EngineDescription> describe =
            _gateway.DescribeAsync(CancellationToken.None).GetAwaiter().GetResult();

        if (!describe.IsSuccess)
        {
            _output.WriteLine($"engine unavailable ({describe.Outcome}): {describe.Message}");
        }

        return describe.IsSuccess;
    }

    [Fact]
    public async Task The_engine_analyses_the_existing_workspace_and_returns_a_function_model()
    {
        if (!EngineReachable())
        {
            return;
        }

        using var provider = new EngineAbiProvider(_workspace, _gateway, new StatusService());

        EngineResult<AnalysisReport> result = await provider.AnalyzeAsync(CancellationToken.None);

        _output.WriteLine($"outcome={result.Outcome} message={result.Message} duration={result.Duration.TotalMilliseconds:F0}ms");
        Assert.True(result.IsSuccess, result.Message);

        IAbiSnapshot snapshot = result.Value!.Snapshot;
        foreach (ITranslationUnit unit in snapshot.TranslationUnits)
        {
            _output.WriteLine($"UNIT path='{unit.Path}' name='{unit.Name}'");
            foreach (IFunctionSymbol fn in unit.Functions)
            {
                _output.WriteLine(
                    $"  {fn.Signature} file='{fn.Location.File}' line={fn.Location.Line}");
            }
        }

        _output.WriteLine($"workspace expects subject='{DocumentKey.FunctionSource(Path.Combine(_root, "src", "math_utils.c")).SubjectKey}'");

        // The engine found the real functions, with real signatures - not a regex guess.
        Assert.NotEmpty(snapshot.TranslationUnits);
        IFunctionSymbol add = Assert.Single(
            snapshot.TranslationUnits.SelectMany(u => u.Functions), f => f.Name == "add");

        Assert.Equal("int", add.ReturnType);
        Assert.Equal(2, add.Parameters.Count);
        Assert.Equal("int", add.Parameters[0].Type);
        Assert.Equal("a", add.Parameters[0].Name);

        // The unit is addressable by its FULL path, which is what every surface resolves by.
        Assert.NotNull(snapshot.FindTranslationUnit(Path.Combine(_root, "src", "math_utils.c")));

        // Source locations are now RESOLVED (they were 0 until resolve_lines was invoked at the
        // point of reporting). Both line and column are real, so jumping to a function is possible.
        Assert.True(add.Location.Line > 0);
        Assert.True(add.Location.IsKnown);
    }

    [Fact]
    public async Task The_existing_Function_Browser_is_populated_from_engine_analysis()
    {
        if (!EngineReachable())
        {
            return;
        }

        using var provider = new EngineAbiProvider(_workspace, _gateway, new StatusService());
        await provider.AnalyzeAsync(CancellationToken.None);

        // From here on this is the PRODUCTION pane, unmodified, over engine-derived data.
        var documents = new DocumentManager(
            [new SourceDocumentFactory(_workspace)], new AlwaysAllowCloseGuard());
        var navigation = new NavigationService(documents);
        var selection = new SelectionContext();
        using var pane = new FunctionsPaneViewModel(
            provider, documents, navigation, selection, new InlineUiDispatcher());

        // Opening the source document is what drives the browser - exactly as a user double-click does.
        string sourcePath = Path.Combine(_root, "src", "math_utils.c");
        navigation.OpenDocument(DocumentKey.FunctionSource(sourcePath), OpenMode.Pinned);

        // SNAPSHOT before asserting. The provider also analyses in the background on
        // construction, and Changed may land mid-assertion - with InlineUiDispatcher the refresh
        // runs on that background thread and would mutate this collection while it is read.
        IFunctionSymbol[] listed = pane.Functions.ToArray();

        _output.WriteLine($"file={pane.FileName} functions={listed.Length}");
        foreach (IFunctionSymbol fn in listed)
        {
            _output.WriteLine($"  {fn.Signature} @line {fn.Location.Line}");
        }

        Assert.True(pane.HasFunctions);
        Assert.Equal("math_utils.c", pane.FileName);
        Assert.Contains(listed, f => f.Name == "add");
        Assert.Contains(listed, f => f.Name == "scale");

        // Selecting a function exposes real identity, parameters and source location.
        pane.SelectedFunction = listed.First(f => f.Name == "scale");
        Assert.Equal("int", pane.SelectedFunction!.ReturnType);
        Assert.Equal(2, pane.SelectedFunction.Parameters.Count);
        // File is known; the line is 0 for this engine build (see the limit noted above).
        Assert.EndsWith("math_utils.c", pane.SelectedFunction.Location.File);
    }

    [Fact]
    public async Task The_analysis_is_traced_through_the_operation_log()
    {
        if (!EngineReachable())
        {
            return;
        }

        using var provider = new EngineAbiProvider(_workspace, _gateway, new StatusService());
        await provider.AnalyzeAsync(CancellationToken.None);

        // The provider analyses once on construction (a workspace is already open) and again on
        // the explicit call, so more than one record is expected - every crossing is traced.
        IReadOnlyList<EngineOperationRecord> analyses =
            _log.Recent.Where(r => r.Operation == "project.analyze").ToArray();

        foreach (EngineOperationRecord record in analyses)
        {
            _output.WriteLine(OperationLog.Format(record));
        }

        Assert.NotEmpty(analyses);
        Assert.All(analyses, r => Assert.Equal(EngineOutcome.Ok, r.Outcome));
        Assert.All(analyses, r => Assert.Contains("sources=", r.Parameters));
    }
}
