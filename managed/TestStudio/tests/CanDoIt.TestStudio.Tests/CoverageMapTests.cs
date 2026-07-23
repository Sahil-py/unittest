using CanDoIt.TestStudio.Core.Engine;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// The per-line coverage projection - the fold that turns the engine's probes into the states a
/// source overlay paints. PARTIAL is the case that matters: a decision line where only one side
/// ran must not read as covered.
/// </summary>
public sealed class CoverageMapTests
{
    [Fact]
    public void A_line_is_covered_partial_or_uncovered_by_its_probes()
    {
        // Line 10: one statement probe, hit -> Covered.
        // Line 20: a decision pair, only the false side hit -> Partial (the amber branch).
        // Line 30: a statement probe, not hit -> Uncovered.
        CoverageMap map = CoverageMap.Build(
        [
            new CoverageProbe(10, Hit: true),
            new CoverageProbe(20, Hit: false),
            new CoverageProbe(20, Hit: true),
            new CoverageProbe(30, Hit: false),
        ]);

        Assert.True(map.IsInstrumented);
        Assert.Equal(CoverageState.Covered, map.StateOf(10));
        Assert.Equal(CoverageState.Partial, map.StateOf(20));
        Assert.Equal(CoverageState.Uncovered, map.StateOf(30));

        // A line with no probe has no state - the overlay leaves it unpainted.
        Assert.Null(map.StateOf(99));
    }

    [Fact]
    public void No_probes_means_not_instrumented_not_a_map_of_zeros()
    {
        CoverageMap map = CoverageMap.Build([]);
        Assert.False(map.IsInstrumented);
        Assert.Empty(map.Lines);
    }

    [Fact]
    public void Probes_with_no_source_line_are_ignored()
    {
        // A probe the engine could not locate (line 0) must not create a phantom line-0 entry.
        CoverageMap map = CoverageMap.Build([new CoverageProbe(0, Hit: true), new CoverageProbe(5, Hit: true)]);
        Assert.Null(map.StateOf(0));
        Assert.Equal(CoverageState.Covered, map.StateOf(5));
    }
}
