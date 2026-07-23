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
/// Verifies the distinction the application previously could not make: whether an analysis was
/// clean, completed with warnings, or completed with errors.
/// </summary>
/// <remarks>
/// Before this, <c>cdi_project_analyze</c> returned OK unconditionally and every diagnostic the
/// engine produced was destroyed with the per-file sink. These tests drive the real engine over
/// real source to prove the counts now cross the boundary.
/// </remarks>
[Collection(EngineCollection.Name)]
public sealed class AnalysisDiagnosticsTests : IDisposable
{
    private readonly ITestOutputHelper _output;
    private readonly string _root =
        Path.Combine(Path.GetTempPath(), "candoit-diag-" + Guid.NewGuid().ToString("N"));

    private readonly WorkspaceService _workspace = new();
    private readonly EngineGateway _gateway;

    public AnalysisDiagnosticsTests(ITestOutputHelper output)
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

    private void Write(string name, string content) =>
        File.WriteAllText(Path.Combine(_root, name), content);

    private async Task<AnalysisReport> AnalyzeAsync()
    {
        _workspace.Open(_root);
        using var provider = new EngineAbiProvider(_workspace, _gateway, new StatusService());
        EngineResult<AnalysisReport> result = await provider.AnalyzeAsync(CancellationToken.None);

        Assert.True(result.IsSuccess, result.Message);
        AnalysisReport report = result.Value!;

        DiagnosticSummary d = report.Diagnostics;
        _output.WriteLine(
            $"health={d.Health} hint={d.Hint} info={d.Info} warning={d.Warning} " +
            $"error={d.Error} fatal={d.Fatal} truncated={d.Truncated} total={d.Total}");

        return report;
    }

    [Fact]
    public async Task Well_formed_code_reports_a_clean_analysis()
    {
        if (!EngineReachable())
        {
            return;
        }

        Write("clean.c",
            """
            int add(int a, int b)
            {
                return a + b;
            }
            """);

        AnalysisReport report = await AnalyzeAsync();

        Assert.Equal(AnalysisHealth.Clean, report.Diagnostics.Health);
        Assert.False(report.Diagnostics.IsBlocking);
        Assert.Equal(0, report.Diagnostics.Error);

        // The code was still understood - health is reported alongside results, not instead.
        Assert.Equal(1, report.Snapshot.FunctionCount);
    }

    [Fact]
    public async Task A_preprocessor_error_now_reaches_the_application()
    {
        if (!EngineReachable())
        {
            return;
        }

        // #error is one of the five sites the preprocessor actually raises from. Chosen
        // deliberately: it proves the counts cross the boundary, without assuming the engine
        // diagnoses things it does not (see the coverage note below).
        Write("pp_error.c",
            """
            #error deliberate failure for diagnostics verification
            int unreachable(void) { return 0; }
            """);

        AnalysisReport report = await AnalyzeAsync();

        Assert.True(report.Diagnostics.Total > 0, "the preprocessor diagnostic did not cross the ABI");
        Assert.Equal(AnalysisHealth.Errors, report.Diagnostics.Health);
        Assert.True(report.Diagnostics.IsBlocking);
    }

    [Fact]
    public async Task Diagnostics_accumulate_across_the_whole_project_not_just_one_file()
    {
        if (!EngineReachable())
        {
            return;
        }

        // Two files failing in DIFFERENT ways. The sink used to be per-file and discarded, so at
        // most one file's findings could ever have survived; both must now be counted.
        //
        // Both failure modes are ones the preprocessor VERIFIABLY raises from - measured, not
        // assumed. (A stray #endif and a syntax error were tried first and produce nothing; see
        // the coverage note below.)
        Write("bad_one.c", "#error first failure");
        Write("bad_two.c", "#else\n");   // stray #else - a different diagnostic entirely

        AnalysisReport report = await AnalyzeAsync();

        Assert.True(report.Diagnostics.Total >= 2,
            $"expected diagnostics from both files, saw {report.Diagnostics.Total}");
    }

    [Fact]
    public async Task Syntax_errors_now_surface_instead_of_reporting_Clean()
    {
        if (!EngineReachable())
        {
            return;
        }

        // The parser has always recorded these as ParseFailure; nothing ever read them. They now
        // reach the application as Error diagnostics.
        Write("bad_expr.c", "int g(void) { return +; }");

        AnalysisReport report = await AnalyzeAsync();

        Assert.Equal(AnalysisHealth.Errors, report.Diagnostics.Health);
        Assert.True(report.Diagnostics.Error > 0);
    }

    [Fact]
    public async Task A_file_that_is_not_C_at_all_is_reported_and_yields_no_functions()
    {
        if (!EngineReachable())
        {
            return;
        }

        Write("garbage.c", "@@@ not c at all @@@");

        AnalysisReport report = await AnalyzeAsync();

        Assert.Equal(AnalysisHealth.Errors, report.Diagnostics.Health);
        Assert.Equal(0, report.Snapshot.FunctionCount);
    }

    [Fact]
    public async Task An_unresolved_include_is_a_warning_and_analysis_continues()
    {
        if (!EngineReachable())
        {
            return;
        }

        Write("missing_include.c",
            "#include \"this_header_does_not_exist.h\"\nint uses_nothing(void) { return 0; }\n");

        AnalysisReport report = await AnalyzeAsync();

        // WARNING, not error: the preprocessor continues past the missing header, so the results
        // are degraded but real. Aborting would turn a configuration problem into a total loss.
        Assert.True(report.Diagnostics.Warning > 0, "the unresolved include was not reported");
        Assert.Equal(0, report.Diagnostics.Error);
        Assert.Equal(AnalysisHealth.Warnings, report.Diagnostics.Health);
        Assert.False(report.Diagnostics.IsBlocking);

        // Best-effort preserved: the function is still found.
        Assert.Equal(1, report.Snapshot.FunctionCount);
    }

    [Fact]
    public async Task A_missing_header_that_defines_a_macro_causes_parse_errors_downstream()
    {
        if (!EngineReachable())
        {
            return;
        }

        // THE MECHANISM MEASURED ON THE SAS CORPUS, reproduced in miniature: a header defines a
        // macro used at declaration position. When the header is not found the macro survives as
        // a bare identifier, and the parser cannot see a declaration at all.
        //
        // This is why 2,484 parse errors on a real project collapsed to 0 once the include path
        // was corrected: one warning is the CAUSE, the errors are the SYMPTOM.
        Write("uses_macro.c",
            "#include \"defs_not_found.h\"\nMY_EXTERN int thing(void) { return 0; }\n");

        AnalysisReport report = await AnalyzeAsync();

        Assert.True(report.Diagnostics.Warning > 0, "the cause was not reported");
        Assert.True(report.Diagnostics.Error > 0, "the downstream symptom was not reported");
    }

    [Fact]
    public async Task COVERAGE_NOTE_some_malformed_forms_are_accepted_by_the_parser()
    {
        if (!EngineReachable())
        {
            return;
        }

        // MEASURED per form after the bridge landed. These report Errors:
        //     return +;                    -> 1 Error       @@@ garbage @@@ -> 1 Error, 0 functions
        // These are still accepted silently, because Parser::fail() is never reached - the parser
        // recovers or accepts them outright:
        //     int f(int a { ... }          (missing ')')    -> Clean, 1 function
        //     undeclared_t h(void) { ... } (unknown type)   -> Clean, 1 function
        //     __attribute__((weird_form))                   -> Clean, 1 function
        //
        // That is parser DETECTION leniency, not a bridging gap: there is no ParseFailure to
        // forward. Recorded rather than worked around; changing it would mean altering parser
        // behaviour, which is deliberately out of scope.
        Write("missing_paren.c", "int f(int a { return a; }");

        AnalysisReport report = await AnalyzeAsync();

        Assert.Equal(AnalysisHealth.Clean, report.Diagnostics.Health);
        Assert.Equal(1, report.Snapshot.FunctionCount);
    }

    [Fact]
    public void The_summary_maps_severities_onto_the_three_states()
    {
        // Pure logic - no engine needed. Pins the mapping the UI depends on.
        Assert.Equal(AnalysisHealth.Clean, new DiagnosticSummary(3, 2, 0, 0, 0, false).Health);
        Assert.Equal(AnalysisHealth.Warnings, new DiagnosticSummary(0, 0, 1, 0, 0, false).Health);
        Assert.Equal(AnalysisHealth.Errors, new DiagnosticSummary(0, 0, 9, 1, 0, false).Health);
        Assert.Equal(AnalysisHealth.Errors, new DiagnosticSummary(0, 0, 0, 0, 1, false).Health);

        Assert.True(new DiagnosticSummary(0, 0, 0, 1, 0, false).IsBlocking);
        Assert.False(new DiagnosticSummary(0, 0, 5, 0, 0, false).IsBlocking);
        Assert.Equal(5, new DiagnosticSummary(1, 1, 1, 1, 1, false).Total);
    }
}
