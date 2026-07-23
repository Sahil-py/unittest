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
/// Compares the retiring regex scanner with the engine-backed provider over the SAME workspace,
/// so the behavioural differences are recorded rather than discovered in production.
/// </summary>
/// <remarks>
/// Temporary by design: this exists only while both implementations are present. It is deleted
/// together with <see cref="AbiProvider"/> and <c>CFunctionExtractor</c> once the engine-backed
/// provider has proven stable.
/// </remarks>
[Collection(EngineCollection.Name)]
public sealed class ProviderParityTests : IDisposable
{
    private readonly ITestOutputHelper _output;
    private readonly string _root =
        Path.Combine(Path.GetTempPath(), "candoit-parity-" + Guid.NewGuid().ToString("N"));

    private readonly WorkspaceService _workspace = new();
    private readonly EngineGateway _gateway;

    public ProviderParityTests(ITestOutputHelper output)
    {
        _output = output;
        _gateway = new EngineGateway(new InteropEngineSessionFactory(), new OperationLog());

        Directory.CreateDirectory(Path.Combine(_root, "src"));
        File.WriteAllText(Path.Combine(_root, "src", "widget.h"),
            """
            #ifndef WIDGET_H
            #define WIDGET_H
            int widget_add(int a, int b);
            #endif
            """);

        File.WriteAllText(Path.Combine(_root, "src", "widget.c"),
            """
            #include "widget.h"

            int widget_add(int a, int b)
            {
                return a + b;
            }

            static void widget_reset(void)
            {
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

    private bool EngineReachable() =>
        _gateway.DescribeAsync(CancellationToken.None).GetAwaiter().GetResult().IsSuccess;

    private static IReadOnlyList<IFunctionSymbol> FunctionsIn(IAbiSnapshot snapshot, string fileSuffix) =>
        snapshot.TranslationUnits
            .Where(u => u.Path.EndsWith(fileSuffix, StringComparison.OrdinalIgnoreCase))
            .SelectMany(u => u.Functions)
            .ToArray();

    [Fact]
    public async Task Both_providers_discover_the_same_functions_in_a_source_file()
    {
        if (!EngineReachable())
        {
            _output.WriteLine("engine unavailable; parity not exercised");
            return;
        }

        using var scanner = new AbiProvider(_workspace);
        using var engine = new EngineAbiProvider(_workspace, _gateway, new StatusService());
        await engine.AnalyzeAsync(CancellationToken.None);

        IReadOnlyList<IFunctionSymbol> fromScanner = FunctionsIn(scanner.Current, "widget.c");
        IReadOnlyList<IFunctionSymbol> fromEngine = FunctionsIn(engine.Current, "widget.c");

        _output.WriteLine("scanner:");
        foreach (IFunctionSymbol f in fromScanner)
        {
            _output.WriteLine($"  {f.Signature}  line={f.Location.Line}");
        }

        _output.WriteLine("engine:");
        foreach (IFunctionSymbol f in fromEngine)
        {
            _output.WriteLine($"  {f.Signature}  line={f.Location.Line}");
        }

        // The names are what every surface keys on, and they agree.
        Assert.Equal(
            fromScanner.Select(f => f.Name).OrderBy(n => n).ToArray(),
            fromEngine.Select(f => f.Name).OrderBy(n => n).ToArray());
    }

    [Fact]
    public async Task DIFFERENCE_the_engine_reports_a_clean_return_type_without_the_storage_class()
    {
        if (!EngineReachable())
        {
            return;
        }

        using var scanner = new AbiProvider(_workspace);
        using var engine = new EngineAbiProvider(_workspace, _gateway, new StatusService());
        await engine.AnalyzeAsync(CancellationToken.None);

        IFunctionSymbol scanned = FunctionsIn(scanner.Current, "widget.c").Single(f => f.Name == "widget_reset");
        IFunctionSymbol analysed = FunctionsIn(engine.Current, "widget.c").Single(f => f.Name == "widget_reset");

        _output.WriteLine($"scanner returnType='{scanned.ReturnType}' engine returnType='{analysed.ReturnType}'");

        // OBSERVED: the scanner folds `static` into the return type because it works on text.
        // The engine separates storage class from type, so the type is the real one. This is an
        // improvement, and it is why a consumer must not treat ReturnType as a display string
        // that happens to contain modifiers.
        Assert.Equal("static void", scanned.ReturnType);
        Assert.Equal("void", analysed.ReturnType);
    }

    [Fact]
    public async Task RESOLVED_the_two_now_agree_on_the_line_convention()
    {
        if (!EngineReachable())
        {
            return;
        }

        using var scanner = new AbiProvider(_workspace);
        using var engine = new EngineAbiProvider(_workspace, _gateway, new StatusService());
        await engine.AnalyzeAsync(CancellationToken.None);

        IFunctionSymbol scanned = FunctionsIn(scanner.Current, "widget.c").Single(f => f.Name == "widget_add");
        IFunctionSymbol analysed = FunctionsIn(engine.Current, "widget.c").Single(f => f.Name == "widget_add");

        _output.WriteLine($"scanner line={scanned.Location.Line} engine line={analysed.Location.Line}");

        // RESOLVED, and then CONVERGED. This test used to record a genuine difference: the scanner
        // reported the declarator line (it works on text), while the engine reported the line
        // carrying the opening brace.
        //
        // WI-41 removed that difference. The engine's brace anchor was an artefact of Decl spans
        // being a single token captured mid-parse, not a chosen convention; completing the span
        // moved it to the signature - which is what the scanner reported all along.
        //
        // The agreement is worth asserting rather than deleting: two independent implementations
        // arriving at the same answer is evidence the answer is right, and a future regression in
        // either one now shows up here.
        Assert.True(scanned.Location.Line > 0);
        Assert.True(analysed.Location.Line > 0);
        Assert.Equal(scanned.Location.Line, analysed.Location.Line);
    }

    [Fact]
    public async Task DIFFERENCE_headers_are_translation_units_to_the_scanner_but_not_to_the_engine()
    {
        if (!EngineReachable())
        {
            return;
        }

        using var scanner = new AbiProvider(_workspace);
        using var engine = new EngineAbiProvider(_workspace, _gateway, new StatusService());
        await engine.AnalyzeAsync(CancellationToken.None);

        ITranslationUnit? scannedHeader = scanner.Current.FindTranslationUnit(
            Path.Combine(_root, "src", "widget.h"));
        ITranslationUnit? analysedHeader = engine.Current.FindTranslationUnit(
            Path.Combine(_root, "src", "widget.h"));

        _output.WriteLine($"scanner header unit={(scannedHeader is null ? "none" : $"{scannedHeader.Functions.Count} functions")}");
        _output.WriteLine($"engine  header unit={(analysedHeader is null ? "none" : $"{analysedHeader.Functions.Count} functions")}");

        // OBSERVED: the scanner treats a header as its own unit and lists its declarations. The
        // engine treats headers as include material, so a header has no unit of its own - its
        // declarations belong to the translation unit that includes it. The user-visible effect
        // is that opening a .h file shows no functions. That is correct for a unit-test tool,
        // where the unit under test is a translation unit, but it IS a visible change.
        Assert.NotNull(scannedHeader);
        Assert.NotEmpty(scannedHeader!.Functions);
        Assert.Null(analysedHeader);
    }
}
