using CanDoIt.TestStudio.Services.Commands;
using CanDoIt.TestStudio.ViewModels;
using CanDoIt.TestStudio.Core.Selection;
using CanDoIt.TestStudio.Core.Snapshot;
using CanDoIt.TestStudio.Services;
using CanDoIt.TestStudio.ViewModels.Panes;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>Verifies selection publishing and per-kind Properties rendering.</summary>
public sealed class SelectionAndPropertiesTests
{
    [Fact]
    public void Selection_context_dedupes_and_notifies()
    {
        var context = new SelectionContext();
        int changes = 0;
        context.Changed += (_, _) => changes++;

        var selection = new Selection(SelectedKind.Project, new ProjectSnapshot("p", "p", []));
        context.Set(selection);
        context.Set(selection);   // identical - must not re-notify

        Assert.Equal(1, changes);
        Assert.Same(selection, context.Current);
    }

    [Fact]
    public void Selection_context_guards_reentrancy()
    {
        var context = new SelectionContext();
        int calls = 0;
        var a = new Selection(SelectedKind.Unit, new UnitSnapshot("a", "a", UnitRole.Stub, []));
        var b = new Selection(SelectedKind.Unit, new UnitSnapshot("b", "b", UnitRole.Stub, []));

        context.Changed += (_, _) =>
        {
            calls++;
            if (calls == 1)
            {
                context.Set(b);   // re-entrant: must be dropped, not recursed
            }
        };

        context.Set(a);

        Assert.Equal(1, calls);
        Assert.Same(a, context.Current);   // the re-entrant set did not take effect
    }

    [Fact]
    public void Properties_shows_only_the_fields_relevant_to_the_selected_kind()
    {
        var selection = new SelectionContext();
        var pane = new PropertiesPaneViewModel(selection, new InlineUiDispatcher());

        var function = new FunctionSnapshot("Calc", "int Calc(int a)", 7,
            [new TestSnapshot(0, "T", "boundary", TestResult.Failed)]);
        selection.Set(new Selection(SelectedKind.Function, function));

        Assert.True(pane.HasSelection);
        Assert.Equal("Function", pane.Header);
        Assert.Contains(pane.Rows, r => r.Name == "Signature" && r.Value == "int Calc(int a)");
        Assert.Contains(pane.Rows, r => r.Name == "Complexity" && r.Value == "7");
        // A function has no "Toolchain" - that belongs to an environment. Kinds stay distinct.
        Assert.DoesNotContain(pane.Rows, r => r.Name == "Toolchain");
    }

    [Fact]
    public void Properties_clears_when_selection_is_cleared()
    {
        var selection = new SelectionContext();
        var pane = new PropertiesPaneViewModel(selection, new InlineUiDispatcher());
        selection.Set(new Selection(SelectedKind.Test,
            new TestSnapshot(1, "T", "nominal", TestResult.Passed)));

        Assert.True(pane.HasSelection);

        selection.Set(null);

        Assert.False(pane.HasSelection);
        Assert.Empty(pane.Rows);
    }

    [Fact]
    public void Explorer_pane_rebuilds_when_a_workspace_opens_and_clears_when_it_closes()
    {
        var selection = new SelectionContext();
        var workspace = new FakeWorkspaceService();
        var pane = new ExplorerPaneViewModel(workspace, selection, new RecordingNavigationService(), new InlineUiDispatcher(), new EmptyAbiProvider(), new GeneratedTestStore(), new CommandRegistry());

        Assert.False(pane.HasWorkspace);
        Assert.Empty(pane.Roots);

        var root = Core.Workspace.WorkspaceItem.Folder("proj", "/proj",
            [Core.Workspace.WorkspaceItem.File("a.c", "/proj/a.c")]);
        workspace.SetCurrent(new Core.Workspace.Workspace("proj", "/proj", root));

        Assert.True(pane.HasWorkspace);
        Assert.Single(pane.Roots);
        Assert.Equal("proj", pane.Roots[0].Title);

        workspace.SetCurrent(null);

        Assert.False(pane.HasWorkspace);
        Assert.Empty(pane.Roots);
    }
}
