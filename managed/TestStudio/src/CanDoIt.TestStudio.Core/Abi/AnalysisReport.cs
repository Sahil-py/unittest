namespace CanDoIt.TestStudio.Core.Abi;

/// <summary>How an analysis finished, as distinct from whether the CALL succeeded.</summary>
/// <remarks>
/// A request can complete perfectly while the code it analysed did not parse. Those are different
/// facts and the application must be able to tell them apart - previously it could not, because
/// the engine returned OK regardless.
/// </remarks>
public enum AnalysisHealth
{
    /// <summary>No diagnostics above Info. The code was understood.</summary>
    Clean,

    /// <summary>Warnings only: usable, but something is suspicious.</summary>
    Warnings,

    /// <summary>Errors or fatals: correctness is compromised; results are incomplete.</summary>
    Errors,
}

/// <summary>
/// Diagnostic counts from one analysis, mirroring the engine's severity model exactly.
/// </summary>
/// <remarks>
/// Counts only, deliberately. Enough to report health honestly; individual records stay in the
/// engine until a surface exists that needs them. The severities are the engine's own
/// (Hint/Info/Warning/Error/Fatal), not a parallel vocabulary.
/// </remarks>
/// <param name="Truncated">The engine's diagnostic store hit its cap; counts are a lower bound.</param>
public readonly record struct DiagnosticSummary(
    int Hint,
    int Info,
    int Warning,
    int Error,
    int Fatal,
    bool Truncated)
{
    /// <summary>An analysis that produced nothing to report.</summary>
    public static DiagnosticSummary None { get; } = new(0, 0, 0, 0, 0, false);

    /// <summary>Total diagnostics across every severity.</summary>
    public int Total => Hint + Info + Warning + Error + Fatal;

    /// <summary>Whether correctness was compromised (Error or Fatal present).</summary>
    public bool IsBlocking => Error > 0 || Fatal > 0;

    /// <summary>The three-state health this summary represents.</summary>
    public AnalysisHealth Health =>
        IsBlocking ? AnalysisHealth.Errors
        : Warning > 0 ? AnalysisHealth.Warnings
        : AnalysisHealth.Clean;
}

/// <summary>The result of one analysis: what was found, and how the finding went.</summary>
/// <param name="Snapshot">The code model.</param>
/// <param name="Diagnostics">What the engine reported while producing it.</param>
public sealed record AnalysisReport(IAbiSnapshot Snapshot, DiagnosticSummary Diagnostics)
{
    /// <summary>An empty report, for "no workspace open".</summary>
    public static AnalysisReport Empty { get; } =
        new(AbiSnapshot.Empty, DiagnosticSummary.None);
}
