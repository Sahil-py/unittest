using CanDoIt.TestStudio.Core.Output;
using CanDoIt.TestStudio.ViewModels.Panes;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>Verifies the Output pane's bounded buffer (Stage 7 W3 / long-session safety).</summary>
public sealed class OutputPaneViewModelTests
{
    [Fact]
    public void Writes_appear_in_order()
    {
        var pane = new OutputPaneViewModel(new InlineUiDispatcher());

        pane.Write(OutputSeverity.Information, "cat", "first");
        pane.Write(OutputSeverity.Warning, "cat", "second");

        Assert.Equal(2, pane.Lines.Count);
        Assert.Equal("first", pane.Lines[0].Message);
        Assert.Equal("second", pane.Lines[1].Message);
        Assert.Equal(OutputSeverity.Warning, pane.Lines[1].Severity);
    }

    [Fact]
    public void Buffer_never_exceeds_the_cap()
    {
        var pane = new OutputPaneViewModel(new InlineUiDispatcher());

        // Write well past the cap; the collection must stay bounded and keep the NEWEST.
        for (int i = 0; i < OutputPaneViewModel.MaximumLines + 500; i++)
        {
            pane.Write(OutputSeverity.Trace, "cat", $"line-{i}");
        }

        Assert.Equal(OutputPaneViewModel.MaximumLines, pane.Lines.Count);

        // The oldest lines were discarded, not the newest: the last line written is present.
        int lastIndex = OutputPaneViewModel.MaximumLines + 499;
        Assert.Equal($"line-{lastIndex}", pane.Lines[^1].Message);
        Assert.DoesNotContain(pane.Lines, l => l.Message == "line-0");
    }

    [Fact]
    public void Null_message_and_category_are_tolerated()
    {
        var pane = new OutputPaneViewModel(new InlineUiDispatcher());

        // Logging can format to null in pathological cases; the pane must not throw.
        pane.Write(OutputSeverity.Error, null!, null!);

        Assert.Single(pane.Lines);
        Assert.Equal(string.Empty, pane.Lines[0].Message);
    }
}
