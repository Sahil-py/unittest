using System.Diagnostics;
using CanDoIt.TestStudio.Core.Abi;
using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.Engine;
using Xunit;
using Xunit.Abstractions;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// EXPERIMENT - answers "are unresolved includes the cause of the parser diagnostics?" by
/// measurement rather than inference.
/// </summary>
/// <remarks>
/// The same sources are analysed twice, changing ONE variable: the include search path. Run A uses
/// the directories the application currently infers (those that directly contain a header). Run B
/// adds every directory in the tree, so a header referenced by a parent-relative path
/// ("Tricore/Compilers/Compilers.h") can also be found. If parse errors collapse between the two,
/// the parser was never the problem.
///
/// Skips silently when the corpus or engine is absent.
/// </remarks>
[Collection(EngineCollection.Name)]
public sealed class IncludeCausalityTests : IDisposable
{
    private const string Root =
        @"C:\Users\sahil\Documents\Codex\SAS_ECU-PV1_BOARDV6_V61_WithSecurity (1)\SAS_ECU-PV1_BOARDV6_V61_WithSecurity";

    /// <summary>
    /// A second, independent corpus: FreeRTOS-Kernel, plain GCC-oriented C. The SAS finding runs
    /// through TASKING-specific IFX_* macros, so it needs confirming against code that shares
    /// nothing with it - otherwise "unresolved includes explain parse errors" is a claim about one
    /// vendor's headers rather than about the engine.
    /// </summary>
    private const string GccRoot =
        @"C:\Users\sahil\Documents\Codex\candoit_clone_remote\gcc_compiler_doc\FreeRTOS-Kernel-main";

    private readonly ITestOutputHelper _output;
    private readonly EngineGateway _gateway;

    public IncludeCausalityTests(ITestOutputHelper output)
    {
        _output = output;
        _gateway = new EngineGateway(new InteropEngineSessionFactory(), new OperationLog());
    }

    public void Dispose() => _gateway.Dispose();

    private bool Ready(string root)
    {
        if (!Directory.Exists(root))
        {
            _output.WriteLine($"SKIP: corpus absent at {root}");
            return false;
        }

        if (!_gateway.DescribeAsync(CancellationToken.None).GetAwaiter().GetResult().IsSuccess)
        {
            _output.WriteLine("SKIP: engine unavailable.");
            return false;
        }

        return true;
    }

    private async Task<DiagnosticSummary> RunAsync(string label, string[] sources, string[] includes)
    {
        var clock = Stopwatch.StartNew();
        EngineResult<AnalysisReport> result = await _gateway.AnalyzeAsync(
            new AnalysisRequest(label, sources, includes), CancellationToken.None);
        clock.Stop();

        Assert.True(result.IsSuccess, result.Message);
        AnalysisReport report = result.Value!;
        DiagnosticSummary d = report.Diagnostics;

        _output.WriteLine(
            $"{label,-8} includeDirs={includes.Length,-5} functions={report.Snapshot.FunctionCount,-5} " +
            $"warn={d.Warning,-4} err={d.Error,-6} total={d.Total,-6} {clock.ElapsedMilliseconds} ms");

        return d;
    }

    [CorpusFact]
    public Task Does_resolving_includes_remove_the_parser_diagnostics() => RunExperimentAsync(Root);

    [CorpusFact]
    public Task The_same_holds_on_a_GCC_corpus_that_shares_nothing_with_SAS() =>
        RunExperimentAsync(GccRoot);

    [CorpusFact]
    public async Task On_GCC_the_cause_is_port_selection_not_includes()
    {
        if (!Ready(GccRoot))
        {
            return;
        }

        // FreeRTOS ships ports for every architecture and toolchain it supports: 276 of its 284
        // sources live under portable/, full of ARM/IAR assembly and vendor extensions. Analysing
        // all of them at once against a TriCore TASKING profile is a configuration error, not a
        // parser defect - so separate the two populations and measure each.
        string[] all = Directory.GetFiles(GccRoot, "*.c", SearchOption.AllDirectories);
        string[] ports = all.Where(f => f.Contains("portable", StringComparison.OrdinalIgnoreCase)).ToArray();
        string[] kernel = all.Except(ports).ToArray();

        string[] includes = Directory
            .GetDirectories(GccRoot, "*", SearchOption.AllDirectories)
            .Append(GccRoot)
            .ToArray();

        _output.WriteLine($"kernel sources={kernel.Length} port sources={ports.Length}");

        DiagnosticSummary k = await RunAsync("KERNEL", kernel, includes);
        DiagnosticSummary p = await RunAsync("PORTS", ports, includes);

        _output.WriteLine("");
        _output.WriteLine($"errors per source - kernel: {(double)k.Error / kernel.Length:F2}, " +
                          $"ports: {(double)p.Error / ports.Length:F2}");
    }

    private async Task RunExperimentAsync(string root)
    {
        if (!Ready(root))
        {
            return;
        }

        string[] sources = Directory.GetFiles(root, "*.c", SearchOption.AllDirectories);

        // Run A: today's inference - only directories that directly contain a .h.
        string[] inferred = Directory
            .GetFiles(root, "*.h", SearchOption.AllDirectories)
            .Select(Path.GetDirectoryName)
            .Where(d => !string.IsNullOrEmpty(d))
            .Distinct(StringComparer.OrdinalIgnoreCase)
            .ToArray()!;

        // Run B: every directory, so parent-relative include paths resolve too.
        string[] everyDir = Directory
            .GetDirectories(root, "*", SearchOption.AllDirectories)
            .Append(root)
            .ToArray();

        DiagnosticSummary a = await RunAsync("RUN-A", sources, inferred);
        DiagnosticSummary b = await RunAsync("RUN-B", sources, everyDir);

        _output.WriteLine("");
        _output.WriteLine($"parse errors     : {a.Error} -> {b.Error}   ({a.Error - b.Error} removed)");
        _output.WriteLine($"missing includes : {a.Warning} -> {b.Warning}");
        _output.WriteLine($"explained by includes: " +
                          (a.Error == 0 ? "n/a" : $"{100.0 * (a.Error - b.Error) / a.Error:F1}%"));
        _output.WriteLine($"UNEXPLAINED parse errors remaining: {b.Error}");
    }
}
