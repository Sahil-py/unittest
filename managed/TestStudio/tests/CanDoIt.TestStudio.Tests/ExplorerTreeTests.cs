using CanDoIt.TestStudio.Core.Selection;
using CanDoIt.TestStudio.Core.Snapshot;
using CanDoIt.TestStudio.ViewModels.Explorer;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>Verifies Explorer tree construction, laziness, and selection publication.</summary>
public sealed class ExplorerTreeTests
{
    private static ProjectSnapshot Sample(int environments, int units, int functions, int tests)
    {
        var envs = new List<EnvironmentSnapshot>();
        for (int e = 0; e < environments; e++)
        {
            var us = new List<UnitSnapshot>();
            for (int u = 0; u < units; u++)
            {
                var fs = new List<FunctionSnapshot>();
                for (int f = 0; f < functions; f++)
                {
                    var ts = new List<TestSnapshot>();
                    for (int t = 0; t < tests; t++)
                    {
                        ts.Add(new TestSnapshot(t, $"T{t}", "boundary", TestResult.Passed));
                    }
                    fs.Add(new FunctionSnapshot($"F{f}", "sig", 1, ts));
                }
                us.Add(new UnitSnapshot($"u{u}.c", $"src/u{u}.c", UnitRole.UnitUnderTest, fs));
            }
            envs.Add(new EnvironmentSnapshot($"E{e}", "host-msvc", us));
        }
        return new ProjectSnapshot("proj", "proj.cdiproj", envs);
    }

    [Fact]
    public void Root_maps_to_the_project_and_holds_no_realised_children()
    {
        var builder = new ExplorerTreeBuilder(_ => { }, _ => { });
        ExplorerNodeViewModel root = builder.BuildRoot(Sample(2, 2, 2, 2));

        Assert.Equal(SelectedKind.Project, root.Kind);
        Assert.Equal("proj", root.Title);
        Assert.True(root.HasChildren);

        // Lazy: before expansion the only child is the placeholder, NOT the environments.
        // This is what makes a huge project openable - the subtree is not built up front.
        Assert.Single(root.Children);
        Assert.False(root.Children[0].HasChildren);   // the placeholder is a leaf
    }

    [Fact]
    public void Expanding_materialises_exactly_one_level()
    {
        var builder = new ExplorerTreeBuilder(_ => { }, _ => { });
        ExplorerNodeViewModel root = builder.BuildRoot(Sample(3, 2, 2, 2));

        root.IsExpanded = true;

        Assert.Equal(3, root.Children.Count);                       // environments realised
        Assert.All(root.Children, e => Assert.Equal(SelectedKind.Environment, e.Kind));
        // Grandchildren are still lazy: each environment holds only its placeholder.
        Assert.All(root.Children, e => Assert.Single(e.Children));
    }

    [Fact]
    public void Re_expanding_does_not_rebuild_children()
    {
        var builder = new ExplorerTreeBuilder(_ => { }, _ => { });
        ExplorerNodeViewModel root = builder.BuildRoot(Sample(2, 1, 1, 1));

        root.IsExpanded = true;
        ExplorerNodeViewModel firstEnvironment = root.Children[0];
        root.IsExpanded = false;
        root.IsExpanded = true;

        // Same instances: collapse/expand must not discard and rebuild the subtree.
        Assert.Same(firstEnvironment, root.Children[0]);
    }

    [Fact]
    public void Tests_are_leaves()
    {
        var builder = new ExplorerTreeBuilder(_ => { }, _ => { });
        ExplorerNodeViewModel root = builder.BuildRoot(Sample(1, 1, 1, 2));

        root.IsExpanded = true;                         // environments
        root.Children[0].IsExpanded = true;             // units
        root.Children[0].Children[0].IsExpanded = true; // functions
        ExplorerNodeViewModel function = root.Children[0].Children[0].Children[0];
        function.IsExpanded = true;                     // tests

        Assert.All(function.Children, test =>
        {
            Assert.Equal(SelectedKind.Test, test.Kind);
            Assert.False(test.HasChildren);
        });
    }

    [Fact]
    public void Selecting_a_node_publishes_its_model()
    {
        Selection? published = null;
        var builder = new ExplorerTreeBuilder(s => published = s, _ => { });
        ExplorerNodeViewModel root = builder.BuildRoot(Sample(1, 1, 1, 1));

        root.IsSelected = true;

        Assert.NotNull(published);
        Assert.Equal(SelectedKind.Project, published!.Kind);
        Assert.IsType<ProjectSnapshot>(published.Model);
    }

    [Fact]
    public void Building_a_100k_function_root_is_cheap_because_children_are_lazy()
    {
        // 4 * 50 * 500 = 100k functions in the snapshot. Building the ROOT must not walk them.
        ProjectSnapshot snapshot = Sample(environments: 4, units: 50, functions: 500, tests: 2);
        var builder = new ExplorerTreeBuilder(_ => { }, _ => { });

        var stopwatch = System.Diagnostics.Stopwatch.StartNew();
        ExplorerNodeViewModel root = builder.BuildRoot(snapshot);
        stopwatch.Stop();

        // Only the root plus its placeholder exist; no environment/unit/function node yet.
        Assert.Single(root.Children);
        Assert.True(stopwatch.Elapsed < TimeSpan.FromMilliseconds(50),
            $"Building the root took {stopwatch.Elapsed}; it must not traverse the subtree.");
    }
}
