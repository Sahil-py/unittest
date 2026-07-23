using CanDoIt.TestStudio.Core.Engine;

namespace CanDoIt.TestStudio.ViewModels.Explorer;

/// <summary>
/// A test-result meter for a function: how many of its tests passed, failed, or are still pending.
/// </summary>
/// <remarks>
/// The VectorCAST-style bar in the Project Explorer. Green is passed, red is failed, and the
/// remainder is PENDING - a test that has not run yet, which must read differently from a pass: a
/// green bar that counted un-run tests as passing would manufacture assurance, the exact failure
/// this whole tool guards against. The segment widths are pre-computed against a fixed bar width so
/// the view needs no converter.
/// </remarks>
public sealed record TestMeter(int Passed, int Failed, int Pending)
{
    /// <summary>The rendered bar width in device-independent pixels.</summary>
    private const double BarWidth = 54.0;

    /// <summary>Total tests the meter summarises.</summary>
    public int Total => Passed + Failed + Pending;

    /// <summary>Whether there is anything to show.</summary>
    public bool HasTests => Total > 0;

    /// <summary>Green segment width (passed).</summary>
    public double PassedWidth => Slice(Passed);

    /// <summary>Red segment width (failed / errored).</summary>
    public double FailedWidth => Slice(Failed);

    /// <summary>Short label, e.g. "10/14".</summary>
    public string Summary => $"{Passed}/{Total}";

    /// <summary>Full breakdown for a tooltip.</summary>
    public string Detail =>
        Pending == Total ? $"{Total} test(s), none run yet"
                         : $"{Passed} passed, {Failed} failed, {Pending} pending";

    private double Slice(int n) => Total == 0 ? 0.0 : BarWidth * n / Total;

    /// <summary>Builds a meter by tallying the tests' last verdicts.</summary>
    /// <remarks>
    /// Fail AND Error both count as failed - a test that could not even execute is not a pass.
    /// NotRun AND Skipped both count as pending: a skipped (disabled) test genuinely has no verdict,
    /// so it belongs with "not yet run", never folded into passed.
    /// </remarks>
    public static TestMeter From(IEnumerable<TestCaseRef> tests)
    {
        ArgumentNullException.ThrowIfNull(tests);

        int passed = 0, failed = 0, pending = 0;
        foreach (TestCaseRef t in tests)
        {
            switch (t.LastResult)
            {
                case TestVerdict.Pass: passed++; break;
                case TestVerdict.Fail or TestVerdict.Error: failed++; break;
                default: pending++; break;   // NotRun, Skipped
            }
        }
        return new TestMeter(passed, failed, pending);
    }
}
