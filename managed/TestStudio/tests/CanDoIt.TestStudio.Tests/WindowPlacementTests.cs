using CanDoIt.TestStudio.Core.Settings;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>Verifies the placement sanity guard behind the Stage 7 (U4) off-screen fix.</summary>
public sealed class WindowPlacementTests
{
    [Theory]
    [InlineData(100, 100, 800, 600, true)]
    [InlineData(0, 0, 320, 240, true)]     // minimum usable size
    [InlineData(0, 0, 319, 240, false)]    // too narrow
    [InlineData(0, 0, 320, 239, false)]    // too short
    public void Usable_rejects_degenerate_sizes(
        double left, double top, double width, double height, bool expected)
    {
        var placement = new WindowPlacement
        {
            Left = left, Top = top, Width = width, Height = height
        };

        Assert.Equal(expected, placement.IsUsable);
    }

    [Fact]
    public void Usable_rejects_non_finite_coordinates()
    {
        // A NaN left survives a bad deserialize; applying it would put the window nowhere.
        var placement = new WindowPlacement
        {
            Left = double.NaN, Top = 0, Width = 800, Height = 600
        };

        Assert.False(placement.IsUsable);
    }
}
