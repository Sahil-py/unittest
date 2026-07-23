using CanDoIt.TestStudio.Core.Abi;
using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.Engine;
using CanDoIt.TestStudio.Services;
using CanDoIt.TestStudio.Services.Abi;
using CanDoIt.TestStudio.Services.Workspace;
using Xunit;
using Xunit.Abstractions;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// Regression tests for resolved source locations.
/// </summary>
/// <remarks>
/// Every function used to report line 0: token spans carry byte offsets only, and nothing ever
/// derived a line from them. The engine now resolves line and column at the point of reporting,
/// via the authoritative buffer scan. These tests pin the exact convention so a future change
/// cannot silently shift what "the function's line" means.
/// </remarks>
[Collection(EngineCollection.Name)]
public sealed class SourceLocationTests : IDisposable
{
    private readonly ITestOutputHelper _output;
    private readonly string _root =
        Path.Combine(Path.GetTempPath(), "candoit-loc-" + Guid.NewGuid().ToString("N"));

    private readonly WorkspaceService _workspace = new();
    private readonly EngineGateway _gateway;

    public SourceLocationTests(ITestOutputHelper output)
    {
        _output = output;
        _gateway = new EngineGateway(new InteropEngineSessionFactory(), new OperationLog());
        Directory.CreateDirectory(_root);
    }

    public void Dispose()
    {
        _gateway.Dispose();
        if (Directory.Exists(_root))
        {
            Directory.Delete(_root, recursive: true);
        }
    }

    private bool EngineReachable() =>
        _gateway.DescribeAsync(CancellationToken.None).GetAwaiter().GetResult().IsSuccess;

    private async Task<IAbiSnapshot> AnalyzeAsync(string fileName, string content)
    {
        File.WriteAllText(Path.Combine(_root, fileName), content);
        _workspace.Open(_root);

        using var provider = new EngineAbiProvider(_workspace, _gateway, new StatusService());
        EngineResult<AnalysisReport> result = await provider.AnalyzeAsync(CancellationToken.None);
        Assert.True(result.IsSuccess, result.Message);

        foreach (IFunctionSymbol fn in result.Value!.Snapshot.TranslationUnits.SelectMany(u => u.Functions))
        {
            _output.WriteLine($"{fn.Name,-14} line={fn.Location.Line} col={fn.Location.Column}");
        }

        return result.Value.Snapshot;
    }

    private static IFunctionSymbol Find(IAbiSnapshot snapshot, string name) =>
        snapshot.TranslationUnits.SelectMany(u => u.Functions).Single(f => f.Name == name);

    [Fact]
    public async Task Functions_report_a_real_line_not_zero()
    {
        if (!EngineReachable())
        {
            return;
        }

        // Line numbers written out explicitly so the expectation is unambiguous:
        //   1 int first(void)
        //   2 {
        //   3     return 1;
        //   4 }
        //   5
        //   6 int second(int a)
        //   7 {
        //   8     return a;
        //   9 }
        IAbiSnapshot snapshot = await AnalyzeAsync("lines.c",
            "int first(void)\n{\n    return 1;\n}\n\nint second(int a)\n{\n    return a;\n}\n");

        IFunctionSymbol first = Find(snapshot, "first");
        IFunctionSymbol second = Find(snapshot, "second");

        Assert.True(first.Location.Line > 0, "line is still 0 - resolve_lines is not being called");
        Assert.True(first.Location.IsKnown);

        // THE CONVENTION, pinned: the reported line is the function's SIGNATURE line.
        //
        // This CHANGED (WI-41). It used to be the line carrying the opening brace, because a Decl's
        // span was a single token captured when the node was created - which for a function
        // definition is the `{`. That was an artefact of when the node happened to be built, not a
        // decision, and the old expectation here recorded the artefact.
        //
        // The signature line is the right anchor: it is where every editor and debugger places a
        // function, and "go to function" landing inside the body is wrong for a multi-line
        // signature. Verified against the hand-written FreeRTOS ground truth, where timers.c now
        // reports 553 / 1089 / 336 - exactly the signature lines.
        Assert.Equal(1, first.Location.Line);
        Assert.Equal(6, second.Location.Line);
    }

    [Fact]
    public async Task A_signature_and_body_on_one_line_report_that_line()
    {
        if (!EngineReachable())
        {
            return;
        }

        // Removes the declarator/brace ambiguity entirely: everything is on line 3.
        IAbiSnapshot snapshot = await AnalyzeAsync("oneline.c",
            "\n\nint compact(int a) { return a; }\n");

        Assert.Equal(3, Find(snapshot, "compact").Location.Line);
    }

    [Fact]
    public async Task Columns_are_resolved_as_well_as_lines()
    {
        if (!EngineReachable())
        {
            return;
        }

        IAbiSnapshot snapshot = await AnalyzeAsync("cols.c", "int at_col(void) { return 0; }\n");

        IFunctionSymbol fn = Find(snapshot, "at_col");
        Assert.Equal(1, fn.Location.Line);
        Assert.True(fn.Location.Column > 0, "column was not resolved");
    }

    [Fact]
    public async Task Functions_defined_in_a_header_report_the_header_line()
    {
        if (!EngineReachable())
        {
            return;
        }

        // A static inline in a header - the iLLD pattern the SAS corpus is full of. The location
        // must point into the HEADER, not into the .c that included it.
        File.WriteAllText(Path.Combine(_root, "inline_defs.h"),
            "#ifndef INLINE_DEFS_H\n#define INLINE_DEFS_H\nstatic inline int helper(int a)\n{\n    return a;\n}\n#endif\n");

        IAbiSnapshot snapshot = await AnalyzeAsync("uses_header.c",
            "#include \"inline_defs.h\"\nint caller(void) { return helper(1); }\n");

        IFunctionSymbol helper = Find(snapshot, "helper");
        _output.WriteLine($"helper file={helper.Location.File} line={helper.Location.Line}");

        Assert.EndsWith("inline_defs.h", helper.Location.File);
        // Line 3 is `static inline int helper(int a)` - the signature. Was 4 (the brace) before
        // WI-41 completed declaration spans.
        Assert.Equal(3, helper.Location.Line);
    }
}
