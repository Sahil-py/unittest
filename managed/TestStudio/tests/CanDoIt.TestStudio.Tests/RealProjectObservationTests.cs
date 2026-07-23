using System.Diagnostics;
using CanDoIt.TestStudio.Core.Abi;
using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.Core.Workspace;
using CanDoIt.TestStudio.Engine;
using CanDoIt.TestStudio.Services;
using CanDoIt.TestStudio.Services.Abi;
using CanDoIt.TestStudio.Services.Workspace;
using Xunit;
using Xunit.Abstractions;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// OBSERVATION HARNESS - measures the production stack against a real ECU project.
/// </summary>
/// <remarks>
/// Not a pass/fail unit test: it reports what actually happens (duration, coverage of the source
/// set, engine diagnostics) so decisions rest on measurement rather than expectation. It skips
/// silently when the corpus or the engine is absent, so it never breaks a build on another
/// machine. Temporary: it exists while we are validating the product on real input.
/// </remarks>
[Collection(EngineCollection.Name)]
public sealed class RealProjectObservationTests : IDisposable
{
    /// <summary>The SAS ECU corpus, if this machine has it.</summary>
    private static readonly string[] CandidateRoots =
    [
        @"C:\Users\sahil\Documents\Codex\SAS_ECU-PV1_BOARDV6_V61_WithSecurity (1)\SAS_ECU-PV1_BOARDV6_V61_WithSecurity",
    ];

    private readonly ITestOutputHelper _output;
    private readonly WorkspaceService _workspace = new();
    private readonly OperationLog _log = new();
    private readonly EngineGateway _gateway;

    public RealProjectObservationTests(ITestOutputHelper output)
    {
        _output = output;
        _gateway = new EngineGateway(new InteropEngineSessionFactory(), _log);
    }

    public void Dispose() => _gateway.Dispose();

    private string? FindCorpus() => CandidateRoots.FirstOrDefault(Directory.Exists);

    private bool Ready(out string root)
    {
        root = FindCorpus() ?? string.Empty;
        if (root.Length == 0)
        {
            _output.WriteLine("SKIP: ECU corpus not present on this machine.");
            return false;
        }

        if (!_gateway.DescribeAsync(CancellationToken.None).GetAwaiter().GetResult().IsSuccess)
        {
            _output.WriteLine("SKIP: engine unavailable.");
            return false;
        }

        return true;
    }

    [CorpusFact]
    public async Task Observe_analysis_of_a_real_ECU_project()
    {
        if (!Ready(out string root))
        {
            return;
        }

        // ---- workspace enumeration (what the app already knows) ----
        var openClock = Stopwatch.StartNew();
        WorkspaceOpenResult opened = _workspace.Open(root);
        openClock.Stop();

        Assert.True(opened.IsSuccess, opened.Error);
        Core.Workspace.Workspace workspace = opened.Workspace!;

        var sources = new List<string>();
        var headerDirs = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        Walk(workspace.Root, sources, headerDirs);

        _output.WriteLine($"workspace open      : {openClock.ElapsedMilliseconds} ms");
        _output.WriteLine($"files in workspace  : {workspace.FileCount}");
        _output.WriteLine($"C sources submitted : {sources.Count}");
        _output.WriteLine($"include dirs inferred: {headerDirs.Count}");

        // ---- memory before ----
        long before = GC.GetTotalMemory(forceFullCollection: true);

        // ---- the analysis the application performs ----
        using var provider = new EngineAbiProvider(_workspace, _gateway, new StatusService());

        var clock = Stopwatch.StartNew();
        EngineResult<AnalysisReport> result = await provider.AnalyzeAsync(CancellationToken.None);
        clock.Stop();

        long after = GC.GetTotalMemory(forceFullCollection: true);

        _output.WriteLine($"ANALYSIS outcome    : {result.Outcome}");
        _output.WriteLine($"ANALYSIS message    : '{result.Message}'");
        _output.WriteLine($"ANALYSIS duration   : {clock.ElapsedMilliseconds} ms");
        _output.WriteLine($"managed heap delta  : {(after - before) / 1024 / 1024} MB");

        if (!result.IsSuccess)
        {
            _output.WriteLine("ANALYSIS FAILED - this is the blocker to investigate.");
            return;
        }

        IAbiSnapshot snapshot = result.Value!.Snapshot;
        _output.WriteLine($"translation units   : {snapshot.TranslationUnits.Count} of {sources.Count} submitted");
        _output.WriteLine($"functions discovered: {snapshot.FunctionCount}");

        // Which submitted sources produced NO unit? That is where analysis silently fell short.
        var produced = new HashSet<string>(
            snapshot.TranslationUnits.Select(u => u.Path), StringComparer.OrdinalIgnoreCase);
        string[] missing = sources.Where(s => !produced.Contains(s)).ToArray();

        _output.WriteLine($"sources with NO functions reported: {missing.Length}");
        foreach (string m in missing.Take(15))
        {
            _output.WriteLine($"   {Path.GetFileName(m)}");
        }

        // Source-location quality across the WHOLE corpus - the retirement criterion.
        IFunctionSymbol[] all = snapshot.TranslationUnits.SelectMany(u => u.Functions).ToArray();
        int withLine = all.Count(f => f.Location.Line > 0);
        int withCol = all.Count(f => f.Location.Column > 0);
        _output.WriteLine($"LOCATIONS resolved: line {withLine}/{all.Length}, column {withCol}/{all.Length}");

        DiagnosticSummary d = result.Value!.Diagnostics;
        _output.WriteLine($"DIAGNOSTICS health={d.Health} warn={d.Warning} err={d.Error} " +
                          $"fatal={d.Fatal} total={d.Total} truncated={d.Truncated}");

        foreach (ITranslationUnit unit in snapshot.TranslationUnits.Take(3))
        {
            _output.WriteLine($"  {unit.Name}: {unit.Functions.Count} functions");
            foreach (IFunctionSymbol fn in unit.Functions.Take(2))
            {
                _output.WriteLine($"      {fn.Signature}  @{fn.Location.Line}:{fn.Location.Column}");
            }
        }
    }

    [Fact]
    public void Observe_workspace_shape_and_duplicate_names()
    {
        if (!Ready(out string root))
        {
            return;
        }

        _workspace.Open(root);
        var sources = new List<string>();
        var headerDirs = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        Walk(_workspace.Current!.Root, sources, headerDirs);

        // Duplicate base names are the case my base-name -> full-path resolution cannot handle.
        var duplicateSources = sources
            .GroupBy(Path.GetFileName, StringComparer.OrdinalIgnoreCase)
            .Where(g => g.Count() > 1)
            .ToArray();

        _output.WriteLine($"duplicate .c base names: {duplicateSources.Length}");
        foreach (var group in duplicateSources.Take(10))
        {
            _output.WriteLine($"   {group.Key} x{group.Count()}");
        }

        _output.WriteLine($"include dirs inferred  : {headerDirs.Count}");
        foreach (string dir in headerDirs.OrderBy(d => d).Take(15))
        {
            _output.WriteLine($"   {Path.GetFileName(dir)}");
        }
    }

    private static void Walk(WorkspaceItem item, List<string> sources, HashSet<string> headerDirs)
    {
        if (item.Kind == WorkspaceItemKind.File)
        {
            if (item.Extension == ".c")
            {
                sources.Add(item.FullPath);
            }
            else if (item.Extension == ".h")
            {
                string? dir = Path.GetDirectoryName(item.FullPath);
                if (!string.IsNullOrEmpty(dir))
                {
                    headerDirs.Add(dir);
                }
            }

            return;
        }

        foreach (WorkspaceItem child in item.Children)
        {
            Walk(child, sources, headerDirs);
        }
    }
}
