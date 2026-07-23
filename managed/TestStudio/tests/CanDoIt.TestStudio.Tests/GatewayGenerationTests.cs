using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.Engine;
using Xunit;
using Xunit.Abstractions;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// Test generation THROUGH THE GATEWAY - the seam the UI must use.
/// </summary>
/// <remarks>
/// The engine is single-threaded and the gateway is what keeps it that way. A view model reaching
/// EngineProject directly would work in a unit test and corrupt state the moment two panes acted
/// at once, so the path itself is what is under test here, not just the data.
/// </remarks>
[Collection(EngineCollection.Name)]
public sealed class GatewayGenerationTests : IDisposable
{
    private readonly ITestOutputHelper _output;
    private readonly string _root =
        Path.Combine(Path.GetTempPath(), "candoit-gen-" + Guid.NewGuid().ToString("N"));

    private readonly EngineGateway _gateway;

    public GatewayGenerationTests(ITestOutputHelper output)
    {
        _output = output;
        _gateway = new EngineGateway(new InteropEngineSessionFactory(), new OperationLog());
        Directory.CreateDirectory(_root);

        // The external must be CALLED, not merely declared: the engine stubs dependencies it
        // observes at a call site, so a declared-but-unused extern correctly produces no stub.
        // The Test Explorer has to render stubs, so the fixture must actually create one.
        File.WriteAllText(Path.Combine(_root, "classify.c"),
            "extern int read_sensor(int channel);\n" +
            "int g_last = 0;\n" +
            "int classify(int value)\n" +
            "{\n" +
            "    if (value < 0)   { g_last = -1; return -1; }\n" +
            "    if (value == 0)  { g_last = read_sensor(value); return 0; }\n" +
            "    if (value > 100) { g_last = 2;  return 2;  }\n" +
            "    g_last = 1;\n" +
            "    return 1;\n" +
            "}\n");
    }

    public void Dispose()
    {
        _gateway.Dispose();
        if (Directory.Exists(_root)) Directory.Delete(_root, recursive: true);
    }

    private async Task<bool> EngineReachableAsync() =>
        (await _gateway.DescribeAsync(CancellationToken.None)).IsSuccess;

    private Task<EngineResult<TestGenerationResult>> GenerateAsync(string cut) =>
        _gateway.GenerateTestsAsync(
            new GenerateTestsRequest(Path.Combine(_root, "classify.c"), cut, [_root]),
            CancellationToken.None);

    // minor 22: OWNERSHIP AND IDENTITY REACH THE UI.
    //
    // TestDisplay.Ownership() and its three sentences existed for a long time and were unreachable:
    // the engine knew a test's origin, the ABI did not carry it, and TestCaseRef had no field for
    // it. The display code was correct, tested, and could never run on a real value.
    //
    // This asserts the whole chain - engine -> ABI -> interop -> Core contract - because every
    // layer below this one was already green while the value was going nowhere.
    [Fact]
    public async Task A_generated_test_carries_its_ownership_and_a_stable_identity()
    {
        if (!await EngineReachableAsync()) return;

        EngineResult<TestGenerationResult> result = await GenerateAsync("classify");
        Assert.True(result.IsSuccess, result.Message);

        TestCaseRef test = result.Value!.Tests[0];
        _output.WriteLine($"origin={test.Origin} enabled={test.Enabled} key={test.StableKey}");

        // Freshly generated: engine-owned, and the UI must be able to say so before someone
        // presses Generate again and loses work they thought was kept.
        Assert.Equal(TestOrigin.Generated, test.Origin);

        // Enabled must arrive as TRUE. If the size contract were wrong this would read false and
        // every test in the tree would render as switched off - a silent, inverted default.
        Assert.True(test.Enabled);

        // Identity that survives regeneration. Name and Id are positional and do not.
        Assert.False(string.IsNullOrEmpty(test.StableKey));

        // The ownership sentence is now reachable with a real value.
        Assert.Equal("Generated - will be replaced when regenerated",
                     CanDoIt.TestStudio.ViewModels.Panes.TestDisplay.Ownership(test.Origin));
    }

    [Fact]
    public async Task Generation_through_the_gateway_returns_the_engine_model()
    {
        if (!await EngineReachableAsync()) return;

        EngineResult<TestGenerationResult> result = await GenerateAsync("classify");
        Assert.True(result.IsSuccess, result.Message);

        TestGenerationResult gen = result.Value!;
        _output.WriteLine($"cut={gen.CutName} tests={gen.Tests.Count} degenerate={gen.IsDegenerate}");

        Assert.Equal("classify", gen.CutName);
        Assert.False(gen.IsDegenerate);
        Assert.NotEmpty(gen.Tests);

        // EVERY test appears exactly once. A duplicated or dropped case would show as a tree with
        // the wrong shape, which is easy to miss by eye and impossible to miss here.
        Assert.Equal(gen.Tests.Count, gen.Tests.Select(t => t.Name).Distinct().Count());
        Assert.Equal(gen.Tests.Count, gen.Tests.Select(t => t.Id).Distinct().Count());

        // The details the pane renders must actually cross the seam, not arrive empty.
        Assert.All(gen.Tests, t =>
        {
            Assert.False(string.IsNullOrWhiteSpace(t.Name));
            Assert.Equal("classify", t.Cut);
            Assert.False(string.IsNullOrWhiteSpace(t.Category));
        });
        Assert.Contains(gen.Tests, t => t.Inputs.Count > 0);
        Assert.Contains(gen.Tests, t => t.Stubs.Count > 0);

        // Before execution every verdict is NotRun - the pane must show that, not a blank.
        Assert.All(gen.Tests, t => Assert.Equal(TestVerdict.NotRun, t.LastResult));

        foreach (TestCaseRef t in gen.Tests.Take(3))
        {
            _output.WriteLine($"  {t.Name} cat={t.Category} oracle={t.OracleClass}/{t.OracleKind} " +
                              $"inputs={t.Inputs.Count} stubs={t.Stubs.Count} verdict={t.LastResult}");
        }
    }

    [Fact]
    public async Task A_function_with_no_derivable_requirements_reports_degenerate_not_failure()
    {
        if (!await EngineReachableAsync()) return;

        // No parameters, no branches, no observable dependencies: the engine derives no
        // requirement and deliberately emits no placeholder test. That is an analysis outcome.
        File.WriteAllText(Path.Combine(_root, "classify.c"),
            "int trivial(void) { return 0; }\n");

        EngineResult<TestGenerationResult> result = await GenerateAsync("trivial");

        Assert.True(result.IsSuccess, "a degenerate CUT must not be reported as a failure");
        Assert.True(result.Value!.IsDegenerate);
        Assert.Empty(result.Value.Tests);
    }

    [Fact]
    public async Task An_unknown_function_fails_rather_than_returning_an_empty_list()
    {
        if (!await EngineReachableAsync()) return;

        // "not found" and "nothing to test" are different answers and must not collapse into the
        // same empty list, or a typo would look like a degenerate function.
        EngineResult<TestGenerationResult> result = await GenerateAsync("no_such_function");

        Assert.False(result.IsSuccess);
        _output.WriteLine($"outcome={result.Outcome} message='{result.Message}'");
    }
}
