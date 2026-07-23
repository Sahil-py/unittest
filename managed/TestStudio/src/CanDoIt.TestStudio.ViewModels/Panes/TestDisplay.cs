using CanDoIt.TestStudio.Core.Engine;

namespace CanDoIt.TestStudio.ViewModels.Panes;

/// <summary>
/// Turns engine vocabulary into engineer vocabulary, for display only.
/// </summary>
/// <remarks>
/// The engine's terms are precise and stay unchanged inside it: "oracle", "degenerate",
/// "StubDriven" all mean something exact to this codebase. They mean nothing to someone arriving
/// from VectorCAST, Tessy or Cantata, and a tool that has to be explained before it can be used is
/// a tool that does not get used.
///
/// The one thing this must never do is flatter the result. "Recorded baseline" is not
/// "verified correct" - a baseline captures what the code does NOW, including its defects - and no
/// wording here may blur that.
/// </remarks>
public static class TestDisplay
{
    /// <summary>What the expected values are, and where they came from.</summary>
    public static string Expectation(TestOracleKind kind) => kind switch
    {
        TestOracleKind.None => "Expected values not yet recorded",
        TestOracleKind.Golden => "Recorded baseline (current behaviour)",
        TestOracleKind.User => "Expected values set by engineer",
        TestOracleKind.Specification => "Expected values from specification",
        _ => "Expected values unknown",
    };

    /// <summary>Who owns this test - what regeneration will do to it.</summary>
    /// <remarks>
    /// Phrased as consequences, not enum names. "Edited" tells an engineer nothing; "your changes
    /// are preserved" tells them what will happen to their work when they press Generate again,
    /// which is the only reason the distinction exists.
    /// </remarks>
    public static string Ownership(TestOrigin origin) => origin switch
    {
        TestOrigin.Generated => "Generated - will be replaced when regenerated",
        TestOrigin.Edited => "Edited - your changes are preserved when regenerated",
        TestOrigin.Manual => "Written by you - never changed by the engine",
        _ => "Ownership unknown",
    };

    /// <summary>What determines this test's outcome.</summary>
    public static string Determinism(TestOracleClass cls) => cls switch
    {
        TestOracleClass.Automatic => "Output is deterministic",
        TestOracleClass.StubDriven => "Depends on stub behaviour",
        TestOracleClass.UserRequired => "Needs engineer-supplied expected values",
        _ => "Not classified",
    };

    /// <summary>The last execution outcome.</summary>
    public static string Verdict(TestVerdict verdict) => verdict switch
    {
        TestVerdict.NotRun => "Not executed",
        TestVerdict.Pass => "Passed",
        TestVerdict.Fail => "Failed",
        TestVerdict.Error => "Error",
        TestVerdict.Skipped => "Skipped",
        _ => "Unknown",
    };

    /// <summary>Why a function produced no tests. Not a failure - an analysis outcome.</summary>
    public const string NoTestableInputs = "No meaningful test inputs or dependencies";

    /// <summary>
    /// The caveat shown wherever a baseline is recorded. Deliberately blunt: a user who believes a
    /// green baseline run means "correct" will ship a defect with evidence attached.
    /// </summary>
    public const string BaselineCaveat =
        "Records current behaviour as the expected baseline. This detects future CHANGE, " +
        "not correctness - if the code is wrong today, the baseline will be wrong too.";
}
