namespace CanDoIt.TestStudio.Core.Engine;

/// <summary>Run the tests already generated for one function.</summary>
/// <param name="BackendId">
/// Null or empty selects any available backend that can execute. Naming one forces it, and fails
/// if it is absent or build-only, rather than silently running somewhere else.
/// </param>
public sealed record RunTestsRequest(string CutName, string? BackendId = null);

/// <summary>Record the current behaviour of a function's tests as their expected baseline.</summary>
public sealed record RecordBaselineRequest(string CutName, string? BackendId = null);

/// <summary>
/// The outcome of one execution, plus the refreshed test cases.
/// </summary>
/// <remarks>
/// Running WRITES verdicts back into the engine's test cases, so the refreshed list is returned
/// with the summary. The alternative - the caller re-fetching - invites a UI that shows counts
/// from one run and verdicts from another.
/// </remarks>
public sealed record TestRunResult(
    string CutName,
    bool Ran,
    int Total,
    int Passed,
    int Failed,
    int Regressions,
    string BackendId,
    string Detail,
    IReadOnlyList<TestCaseRef> Tests)
{
    /// <summary>A one-line summary for the status area.</summary>
    public string Headline => Ran
        ? $"{Passed}/{Total} passed" +
          (Failed > 0 ? $", {Failed} failed" : string.Empty) +
          (Regressions > 0 ? $", {Regressions} changed from baseline" : string.Empty)
        : "Did not run";
}

/// <summary>
/// The outcome of recording a baseline.
/// </summary>
/// <remarks>
/// <paramref name="Recorded"/> counts the cases that now HAVE expected values. It can be fewer
/// than the total: a case whose output cannot be observed - a void return with no written globals -
/// gets no baseline, and saying so is more useful than implying every case is covered.
/// </remarks>
public sealed record BaselineResult(
    string CutName,
    bool Ran,
    int Total,
    int Recorded,
    string BackendId,
    string Detail,
    IReadOnlyList<TestCaseRef> Tests)
{
    public string Headline => Ran
        ? $"Baseline recorded for {Recorded} of {Total} test(s)"
        : "Baseline not recorded";
}
