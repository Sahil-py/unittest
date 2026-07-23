using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.ViewModels.Explorer;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// The pass/fail/pending meter. The load-bearing rule: a PENDING (un-run) test is never counted as
/// a pass - a green bar that swallowed un-run tests would fake assurance.
/// </summary>
public sealed class TestMeterTests
{
    private static TestCaseRef With(TestVerdict verdict) =>
        new(1, "t", "f", "boundary", "", TestOracleClass.Automatic, TestOracleKind.None, "",
            false, 0, verdict, TestOrigin.Generated, true, "k", [], [], [], []);

    [Fact]
    public void It_tallies_passed_failed_and_pending_by_verdict()
    {
        TestMeter m = TestMeter.From(
        [
            With(TestVerdict.Pass), With(TestVerdict.Pass),
            With(TestVerdict.Fail), With(TestVerdict.Error),   // both count as failed
            With(TestVerdict.NotRun), With(TestVerdict.Skipped) // both count as pending
        ]);

        Assert.Equal(2, m.Passed);
        Assert.Equal(2, m.Failed);
        Assert.Equal(2, m.Pending);
        Assert.Equal(6, m.Total);
        Assert.Equal("2/6", m.Summary);
    }

    [Fact]
    public void An_all_pending_suite_reports_none_run_not_all_passed()
    {
        TestMeter m = TestMeter.From([With(TestVerdict.NotRun), With(TestVerdict.NotRun)]);

        Assert.Equal(0, m.Passed);          // NOT 2 - nothing has run
        Assert.Equal(2, m.Pending);
        Assert.Equal(0.0, m.PassedWidth);   // no green until something passes
        Assert.Contains("none run", m.Detail);
    }

    [Fact]
    public void The_green_segment_is_proportional_to_the_pass_fraction()
    {
        TestMeter half = TestMeter.From([With(TestVerdict.Pass), With(TestVerdict.Fail)]);
        TestMeter all = TestMeter.From([With(TestVerdict.Pass), With(TestVerdict.Pass)]);

        Assert.True(half.PassedWidth > 0 && half.PassedWidth < all.PassedWidth);
    }
}
