namespace CanDoIt.TestStudio.Core.Engine;

/// <summary>The coverage state of a single source line.</summary>
/// <remarks>
/// Three states, not two, because a decision line where only one side was taken is neither covered
/// nor uncovered - it is PARTIAL, and collapsing it into "covered" is how a suite looks green over
/// an untested branch. This is the amber the source overlay paints.
/// </remarks>
public enum CoverageState { Uncovered, Partial, Covered }

/// <summary>One instrumentation probe located in the source: a line and whether a run hit it.</summary>
public readonly record struct CoverageProbe(int Line, bool Hit);

/// <summary>
/// The per-line coverage of one function - the data a source overlay colours.
/// </summary>
/// <remarks>
/// <para>
/// Built by folding the engine's probes onto their source lines: a line is <see cref="CoverageState.Covered"/>
/// when every probe on it was hit, <see cref="CoverageState.Uncovered"/> when none were, and
/// <see cref="CoverageState.Partial"/> when some were - which is what turns an un-taken branch amber
/// instead of hiding it inside a green line.
/// </para>
/// <para>
/// A line with NO probe has no state and is left unpainted: not every line is instrumentable (blank
/// lines, braces, declarations), and painting them would imply a coverage claim the engine never
/// made. <see cref="IsInstrumented"/> distinguishes "this function has no coverage data" (nothing to
/// show) from "measured and some lines are uncovered".
/// </para>
/// </remarks>
public sealed class CoverageMap
{
    private readonly IReadOnlyDictionary<int, CoverageState> _byLine;

    private CoverageMap(IReadOnlyDictionary<int, CoverageState> byLine) => _byLine = byLine;

    /// <summary>The empty map - no instrumentation, nothing to overlay.</summary>
    public static CoverageMap Empty { get; } =
        new(new Dictionary<int, CoverageState>());

    /// <summary>Whether the function carried any coverage probes at all.</summary>
    public bool IsInstrumented => _byLine.Count > 0;

    /// <summary>Every line that has a coverage state, with that state.</summary>
    public IReadOnlyDictionary<int, CoverageState> Lines => _byLine;

    /// <summary>The state of <paramref name="line"/>, or null when the line has no probe.</summary>
    public CoverageState? StateOf(int line) =>
        _byLine.TryGetValue(line, out CoverageState s) ? s : null;

    /// <summary>Folds probes onto their lines to produce the per-line map.</summary>
    public static CoverageMap Build(IEnumerable<CoverageProbe> probes)
    {
        ArgumentNullException.ThrowIfNull(probes);

        // Per line, count total probes and hit probes; the state falls out of the two counts.
        var total = new Dictionary<int, int>();
        var hit = new Dictionary<int, int>();
        foreach (CoverageProbe p in probes)
        {
            if (p.Line <= 0)
            {
                continue;   // a probe with no source line cannot be placed on the overlay
            }
            total[p.Line] = total.GetValueOrDefault(p.Line) + 1;
            if (p.Hit)
            {
                hit[p.Line] = hit.GetValueOrDefault(p.Line) + 1;
            }
        }

        var byLine = new Dictionary<int, CoverageState>(total.Count);
        foreach ((int line, int n) in total)
        {
            int h = hit.GetValueOrDefault(line);
            byLine[line] = h == 0 ? CoverageState.Uncovered
                         : h == n ? CoverageState.Covered
                                  : CoverageState.Partial;
        }

        return byLine.Count == 0 ? Empty : new CoverageMap(byLine);
    }
}
