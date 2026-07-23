using CanDoIt.TestStudio.ViewModels;
using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Core.Engine;

using CanDoIt.TestStudio.Core.Threading;
using CanDoIt.TestStudio.Services.Abi;
using CanDoIt.TestStudio.Services.Documents;
using CanDoIt.TestStudio.Services.Workspace;
using CanDoIt.TestStudio.Core.Commands;
using CanDoIt.TestStudio.Services;
using CanDoIt.TestStudio.Services.Commands;
using CanDoIt.TestStudio.Services.Projects;
using CanDoIt.TestStudio.Services.Settings;
using CanDoIt.TestStudio.Services.Snapshot;
using Microsoft.Extensions.Logging.Abstractions;

using CanDoIt.TestStudio.ViewModels.Commands;
using CanDoIt.TestStudio.ViewModels.Panes;
using CanDoIt.TestStudio.ViewModels.Shell;
using CommunityToolkit.Mvvm.Input;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>Verifies shell composition and the pane-disposal ownership chain (Stage 7 W1).</summary>
public sealed class ShellViewModelTests
{
    private static ShellViewModel Build(out OutputPaneViewModel output)
    {
        var registry = new CommandRegistry();

        // The shell resolves these command ids through the registry; register the ones its
        // menu and toolbar reference so construction does not throw.
        foreach (string id in new[]
        {
            AppCommandId.NewProject, AppCommandId.OpenFolder, AppCommandId.OpenProject,
            AppCommandId.OpenSampleProject,
            AppCommandId.SaveProject, AppCommandId.CloseProject, AppCommandId.ConfigureToolchain, AppCommandId.Exit,
            AppCommandId.Run, AppCommandId.Stop, AppCommandId.NavigateBack, AppCommandId.NavigateForward,
            AppCommandId.ToggleTheme, AppCommandId.ResetLayout,
            AppCommandId.ApplyWorkspace, AppCommandId.TogglePane
        })
        {
            registry.Register(new AppCommand(id, $"text-{id}", new RelayCommand(() => { })));
        }

        // OpenRecent must be registered too, since the Recent submenu resolves it.
        registry.Register(new AppCommand(AppCommandId.OpenRecentProject, "Open Recent",
            new RelayCommand(() => { })));

        output = new OutputPaneViewModel(new InlineUiDispatcher());
        var dispatcher = new InlineUiDispatcher();
        var selection = new SelectionContext();
        var projects = new FakeProjectService();

        return new ShellViewModel(
            registry,
            new StatusService(),
            projects,
            new FakeRecentWorkspaces(),
            dispatcher,
            new ExplorerPaneViewModel(new FakeWorkspaceService(), selection, new RecordingNavigationService(), dispatcher, new EmptyAbiProvider(), new GeneratedTestStore(), new CommandRegistry()),
            NewFunctionsPane(selection, dispatcher),
            new PropertiesPaneViewModel(selection, dispatcher),
            output,
            new ResultsPaneViewModel(),
            new SourceViewerPaneViewModel(),
            NewCommandBuilder());
    }

    /// <summary>A Function Browser over an empty workspace - enough to compose the shell.</summary>
    private static FunctionsPaneViewModel NewFunctionsPane(SelectionContext selection, InlineUiDispatcher dispatcher)
    {
        var workspace = new WorkspaceService();
        var documents = new DocumentManager([], new AlwaysAllowCloseGuard());
        return new FunctionsPaneViewModel(
            new AbiProvider(workspace), documents, new RecordingNavigationService(), selection, dispatcher);
    }

    /// <summary>A command builder over fakes, for constructing the shell in tests.</summary>
    private static ShellCommandBuilder NewCommandBuilder()
    {
        string dir = Path.Combine(Path.GetTempPath(), "candoit-shell-" + Guid.NewGuid().ToString("N"));
        var settings = new SettingsService(dir);
        settings.Load();
        var projects = new ProjectService(
            new SyntheticProjectSnapshotSource(1, 1, 1, 1), settings);

        return new ShellCommandBuilder(
            settings, new FakeThemeApplier(), new LayoutStore(dir), new FakeApplicationControl(),
            projects, new FakeFileDialogService(), new WorkspaceService(), new FakeFolderDialogService(), new FakeRecentWorkspaces(), new StatusService(),
            new RecordingNavigationService(), new SelectionContext(), GenerationDoubles.NewCoordinator(), new GeneratedTestStore(),
            new FakeToolchainConfigDialog(),
            new InlineUiDispatcher(),
            NullLogger<ShellCommandBuilder>.Instance);
    }

    [Fact]
    public void Menu_has_no_deep_hierarchies()
    {
        ShellViewModel shell = Build(out _);

        // Stage 5 §2: no DEEP hierarchies. The one accepted nested case is "Open Recent"
        // (Project -> Open Recent -> list), the universal convention. So the rule enforced is
        // depth <= 3, with the third level being a flat leaf list - never a fourth level.
        foreach (MenuItemViewModel top in shell.Menu)
        {
            foreach (MenuItemViewModel child in top.Children)
            {
                Assert.All(child.Children, grandchild => Assert.Empty(grandchild.Children));
            }
        }
    }

    [Fact]
    public void Missing_command_fails_construction_loudly()
    {
        // An empty registry means the menu references commands that do not exist. That is a
        // wiring bug, and it must surface at construction, not as a silently dead menu.
        var empty = new CommandRegistry();
        var dispatcher = new InlineUiDispatcher();
        var selection = new SelectionContext();
        var projects = new FakeProjectService();

        Assert.Throws<InvalidOperationException>(() => new ShellViewModel(
            empty,
            new StatusService(),
            projects,
            new FakeRecentWorkspaces(),
            dispatcher,
            new ExplorerPaneViewModel(new FakeWorkspaceService(), selection, new RecordingNavigationService(), dispatcher, new EmptyAbiProvider(), new GeneratedTestStore(), new CommandRegistry()),
            NewFunctionsPane(selection, dispatcher),
            new PropertiesPaneViewModel(selection, dispatcher),
            new OutputPaneViewModel(dispatcher),
            new ResultsPaneViewModel(),
            new SourceViewerPaneViewModel(),
            NewCommandBuilder()));
    }

    [Fact]
    public void Every_pane_has_an_empty_state_message()
    {
        ShellViewModel shell = Build(out _);

        // Stage 5.1 §12: a pane must never be a blank void. Every one states a fact.
        Assert.All(shell.Panes, pane => Assert.False(string.IsNullOrWhiteSpace(pane.EmptyStateMessage)));
    }

    [Fact]
    public void Command_accessors_surface_registered_commands()
    {
        ShellViewModel shell = Build(out _);

        // The run bar binds to these; they must resolve to the registered commands, not null.
        Assert.NotNull(shell.RunCommand);
        Assert.NotNull(shell.StopCommand);
        Assert.NotNull(shell.ToggleThemeCommand);
    }

    [Fact]
    public void Tools_and_Help_groups_contain_only_disabled_placeholders()
    {
        ShellViewModel shell = Build(out _);

        // Tools/Help are shown as command groups but have no real actions yet. Every child
        // must be a disabled placeholder - visible-but-unavailable, never a fake command.
        foreach (string header in new[] { "_Tools", "_Help" })
        {
            MenuItemViewModel group = Assert.Single(shell.Menu, m => m.Header == header);
            Assert.NotEmpty(group.Children);
            Assert.All(group.Children, child =>
            {
                Assert.False(child.IsEnabled);
                Assert.Null(child.Command);
            });
        }
    }

    [Fact]
    public void Project_group_uses_approved_terminology_not_File()
    {
        ShellViewModel shell = Build(out _);

        // Stage 5.2 terminology audit: the term is "Project", never the generic "File".
        Assert.Contains(shell.Menu, m => m.Header == "_Project");
        Assert.DoesNotContain(shell.Menu, m => m.Header == "_File");
    }
}
