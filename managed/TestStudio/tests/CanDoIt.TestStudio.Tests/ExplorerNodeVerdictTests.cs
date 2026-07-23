using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.Core.Selection;
using CanDoIt.TestStudio.ViewModels.Explorer;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// The per-test status glyph is driven by <see cref="ExplorerNodeViewModel.VerdictKey"/> - a plain
/// string, NOT the nullable <see cref="TestVerdict"/>?, because a WPF DataTrigger cannot match a
/// nullable enum against a string value (which left every glyph stuck on "pending" after a passing
/// run). These pin the string the trigger keys on.
/// </summary>
public sealed class ExplorerNodeVerdictTests
{
    private static TestCaseRef Test() =>
        new(1, "t", "f", "boundary", "", TestOracleClass.Automatic, TestOracleKind.None, "",
            false, 0, TestVerdict.NotRun, TestOrigin.Generated, true, "k", [], [], [], []);

    private static string KeyFor(TestVerdict? verdict) =>
        ExplorerNodeViewModel.Create(
            "t", SelectedKind.Test, "icon.test", Test(), null, _ => { }, verdict: verdict).VerdictKey;

    [Theory]
    [InlineData(TestVerdict.Pass, "Pass")]
    [InlineData(TestVerdict.Fail, "Fail")]
    [InlineData(TestVerdict.Error, "Fail")]   // a test that could not execute is not a pass
    [InlineData(TestVerdict.NotRun, "Pending")]
    [InlineData(TestVerdict.Skipped, "Pending")]
    public void VerdictKey_folds_the_verdict_to_the_glyph_key(TestVerdict verdict, string expected)
    {
        Assert.Equal(expected, KeyFor(verdict));
    }

    [Fact]
    public void A_node_with_no_verdict_is_pending()
    {
        Assert.Equal("Pending", KeyFor(null));
    }
}
