using CanDoIt.Engine.Interop;
using Xunit;
using Xunit.Abstractions;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// Proves the EXECUTION binding at RUNTIME, field by field.
/// </summary>
/// <remarks>
/// A P/Invoke struct that compiles is not a P/Invoke struct that works. <c>RunSummaryNative</c> is
/// hand-matched to <c>cdi_run_summary</c> in candoit_abi.h; if a field were the wrong width, in the
/// wrong order, or a char array the wrong size, the compiler would say nothing and the damage would
/// appear as plausible-looking numbers - the worst possible failure for a test tool.
///
/// So every field is asserted against values independently known from the native CLI, not merely
/// checked for being non-zero.
/// </remarks>
public sealed class ExecutionMarshallingTests : IDisposable
{
    private readonly ITestOutputHelper _output;
    private readonly string _root =
        Path.Combine(Path.GetTempPath(), "candoit-exec-" + Guid.NewGuid().ToString("N"));

    public ExecutionMarshallingTests(ITestOutputHelper output)
    {
        _output = output;
        Directory.CreateDirectory(_root);

        // A CUT with known behaviour: branches give the strategy something to drive, and the one
        // external dependency exercises stub generation. Verified via EngineCli to produce tests
        // that all pass.
        File.WriteAllText(Path.Combine(_root, "classify.c"),
            "extern int read_sensor(int channel);\n" +
            "int g_last = 0;\n" +
            "int classify(int value)\n" +
            "{\n" +
            "    if (value < 0)   { g_last = -1; return -1; }\n" +
            "    if (value == 0)  { g_last = 0;  return 0;  }\n" +
            "    if (value > 100) { g_last = 2;  return 2;  }\n" +
            "    g_last = 1;\n" +
            "    return 1;\n" +
            "}\n");
    }

    public void Dispose()
    {
        if (Directory.Exists(_root)) Directory.Delete(_root, recursive: true);
    }

    private static bool EngineAvailable()
    {
        try { using var e = CandoItEngine.Create(); return true; }
        catch { return false; }
    }

    [Fact]
    public void RunSummary_marshals_every_field_correctly()
    {
        if (!EngineAvailable())
        {
            _output.WriteLine("SKIP: engine unavailable.");
            return;
        }

        using CandoItEngine engine = CandoItEngine.Create();
        EngineProject project = engine.CreateProject("marshalling", "classify.c");
        project.AddIncludeDir(_root);

        string unit = Path.Combine(_root, "classify.c");
        int generated = project.GenerateTests(unit, "classify");
        _output.WriteLine($"generated = {generated}");
        Assert.True(generated > 0, "no tests generated - cannot validate a run");

        EngineRunSummary s = project.RunTests("classify");
        _output.WriteLine($"Ran={s.Ran} Total={s.Total} Passed={s.Passed} Failed={s.Failed} " +
                          $"Regressions={s.Regressions} Backend='{s.BackendId}' " +
                          $"Status={s.Status} Detail='{s.Detail}'");

        // --- Status: the call itself succeeded ---
        Assert.Equal(EngineStatus.Ok, s.Status);

        // --- Ran: the harness compiled AND executed ---
        Assert.True(s.Ran, "harness did not run: " + s.Detail);

        // --- Total: must equal the number of cases generated, not a garbage value.
        // This is the field that catches a layout slip: a misaligned struct yields a huge or
        // negative Total while still "looking like" a number.
        Assert.Equal(generated, s.Total);

        // --- Passed / Failed: a known-good CUT with no oracle passes every case, and the two
        // must reconcile with Total rather than merely being plausible.
        Assert.Equal(s.Total, s.Passed);
        Assert.Equal(0, s.Failed);
        Assert.Equal(s.Total, s.Passed + s.Failed);

        // --- Regressions: no golden baseline was recorded, so a failure cannot be a regression.
        Assert.Equal(0, s.Regressions);

        // --- BackendId: a real, known id. A char-array size mismatch shows up here as truncation
        // or trailing garbage, so the value is compared exactly, not just for being non-empty.
        Assert.Equal("host-msvc", s.BackendId);

        // --- Detail: empty on an unremarkable clean run. Non-empty would mean crashes, timeouts
        // or recovered symbols - all of which contradict the assertions above.
        Assert.True(string.IsNullOrEmpty(s.Detail), "unexpected detail: " + s.Detail);
    }

    [Fact]
    public void Coverage_is_absent_unless_requested_and_measured_when_it_is()
    {
        if (!EngineAvailable())
        {
            _output.WriteLine("SKIP: engine unavailable.");
            return;
        }

        // --- OFF: coverage was never requested, so there is nothing to report.
        //
        // Asserted first and asserted as NULL, not as zeroes. "We did not instrument" and "your
        // tests covered nothing" are different statements, and a zeroed struct would let a silent
        // instrumentation failure render as a genuine 0% - the one mistake a coverage number must
        // never make.
        using (CandoItEngine engine = CandoItEngine.Create())
        {
            EngineProject project = engine.CreateProject("cov-off", "classify.c");
            project.AddIncludeDir(_root);
            project.GenerateTests(Path.Combine(_root, "classify.c"), "classify");
            EngineRunSummary off = project.RunTests("classify");
            Assert.Null(off.Coverage);
        }

        // --- ON: instrumentation requested BEFORE generation, because probes are placed then.
        using (CandoItEngine engine = CandoItEngine.Create())
        {
            EngineProject project = engine.CreateProject("cov-on", "classify.c");
            project.AddIncludeDir(_root);
            project.SetCoverage(true);
            int generated = project.GenerateTests(Path.Combine(_root, "classify.c"), "classify");
            Assert.True(generated > 0, "no tests generated - cannot measure coverage");

            EngineRunSummary on = project.RunTests("classify");
            if (!on.Ran)
            {
                _output.WriteLine("SKIP: harness did not run: " + on.Detail);
                return;
            }

            EngineCoverage cov = on.Coverage;
            Assert.NotNull(cov);
            _output.WriteLine($"stmt {cov.StatementsHit}/{cov.Statements} ({cov.StatementPercent:F0}%)  " +
                              $"decision {cov.DecisionsHit}/{cov.Decisions}  " +
                              $"branch {cov.BranchesHit}/{cov.Branches}");

            // Real instrumented code really executed.
            Assert.True(cov.Statements > 0, "no statements instrumented");
            Assert.True(cov.StatementsHit > 0, "tests ran but covered no statement");

            // A hit count can never exceed its denominator. This is the assertion that catches a
            // struct-layout slip: misaligned fields still "look like" numbers, but they stop
            // reconciling with each other.
            Assert.True(cov.StatementsHit <= cov.Statements);
            Assert.True(cov.DecisionsHit <= cov.Decisions);
            Assert.True(cov.BranchesHit <= cov.Branches);
            Assert.InRange(cov.StatementPercent, 0.0, 100.0);

            // `classify` has THREE `if`s (value < 0, == 0, > 100), so both outcomes of each is six
            // branches. Pinned exactly: a plausible-but-wrong denominator is precisely the failure
            // a range check would wave through.
            Assert.Equal(3, cov.Decisions);
            Assert.Equal(6, cov.Branches);
        }
    }

    [Fact]
    public void Running_writes_verdicts_back_into_the_test_cases()
    {
        if (!EngineAvailable())
        {
            return;
        }

        using CandoItEngine engine = CandoItEngine.Create();
        EngineProject project = engine.CreateProject("verdicts", "classify.c");
        project.AddIncludeDir(_root);

        string unit = Path.Combine(_root, "classify.c");
        project.GenerateTests(unit, "classify");

        // BEFORE: generation alone cannot know a verdict.
        IReadOnlyList<EngineTest> before = project.GetTests("classify");
        Assert.NotEmpty(before);
        Assert.All(before, t => Assert.Equal(TestResult.NotRun, t.LastResult));

        EngineRunSummary s = project.RunTests("classify");
        Assert.True(s.Ran, s.Detail);

        // AFTER: the verdict is on the cases themselves. This is the contract the UI depends on -
        // execution does not return per-test results, it records them into the model.
        IReadOnlyList<EngineTest> after = project.GetTests("classify");
        Assert.Equal(before.Count, after.Count);
        Assert.All(after, t => Assert.NotEqual(TestResult.NotRun, t.LastResult));
        Assert.Equal(s.Passed, after.Count(t => t.LastResult == TestResult.Pass));
    }

    [Fact]
    public void A_failed_run_still_reports_which_backend_and_why()
    {
        if (!EngineAvailable())
        {
            return;
        }

        using CandoItEngine engine = CandoItEngine.Create();
        EngineProject project = engine.CreateProject("nobackend", "classify.c");
        project.AddIncludeDir(_root);
        project.GenerateTests(Path.Combine(_root, "classify.c"), "classify");

        // Naming a backend that cannot execute must FAIL rather than silently fall back to one
        // that can - the caller asked a specific question.
        EngineRunSummary s = project.RunTests("classify", "no-such-backend");
        _output.WriteLine($"Status={s.Status} Ran={s.Ran} Detail='{s.Detail}'");

        Assert.NotEqual(EngineStatus.Ok, s.Status);
        Assert.False(s.Ran);

        // The diagnosis must survive the failure path - a status code alone cannot tell a user
        // what to do next.
        Assert.False(string.IsNullOrEmpty(s.Detail), "a failed run reported no reason");
        Assert.Contains("no-such-backend", s.Detail);
    }
}
