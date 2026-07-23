using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.ViewModels;
using CanDoIt.TestStudio.Services.Workspace;
using CanDoIt.TestStudio.Core.Commands;
using CanDoIt.TestStudio.Services;
using CanDoIt.TestStudio.Services.Commands;
using CanDoIt.TestStudio.Services.Projects;
using CanDoIt.TestStudio.Services.Settings;
using CanDoIt.TestStudio.Services.Snapshot;
using CanDoIt.TestStudio.ViewModels.Panes;
using CanDoIt.TestStudio.ViewModels.Shell;
using Microsoft.Extensions.Logging.Abstractions;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// Proves the command half of pane visibility: menu item → TogglePane → pane.RequestShow().
/// </summary>
/// <remarks>
/// The view half (RequestShow → PaneVisibilityController → AvalonDock) cannot be unit
/// tested, so this pins
/// down exactly where the boundary of verified behaviour lies. If these pass and the UI still
/// misbehaves, the defect is in the view glue and nowhere else.
/// </remarks>
public sealed class PaneToggleTests : IDisposable
{

    private readonly string _directory =
        Path.Combine(Path.GetTempPath(), "candoit-toggle-" + Guid.NewGuid().ToString("N"));

    private readonly CommandRegistry _registry = new();

    public PaneToggleTests()
    {
        var settings = new SettingsService(_directory);
        settings.Load();

        var builder = new ShellCommandBuilder(
            settings,
            new FakeThemeApplier(),
            new LayoutStore(_directory),
            new FakeApplicationControl(),
            new ProjectService(new SyntheticProjectSnapshotSource(1, 1, 1, 1), settings),
            new FakeFileDialogService(),
            new WorkspaceService(),
            new FakeFolderDialogService(),
            new FakeRecentWorkspaces(),
            new StatusService(),
            new RecordingNavigationService(),
            new SelectionContext(),
            GenerationDoubles.NewCoordinator(), new GeneratedTestStore(),
            new FakeToolchainConfigDialog(),
            new InlineUiDispatcher(),
            NullLogger<ShellCommandBuilder>.Instance);

        builder.RegisterAll(_registry);
    }

    public void Dispose()
    {
        if (Directory.Exists(_directory))
        {
            Directory.Delete(_directory, recursive: true);
        }
    }

    private IAppCommand Toggle =>
        _registry.Find(AppCommandId.TogglePane)
        ?? throw new InvalidOperationException("TogglePane is not registered.");

    [Fact]
    public void TogglePane_is_registered_and_executable()
    {
        // A command that is not executable would leave the menu item enabled-but-inert.
        Assert.True(Toggle.Command.CanExecute(null));
    }

    [Fact]
    public void TogglePane_accepts_a_pane_as_its_parameter()
    {
        var pane = new ResultsPaneViewModel();

        // RelayCommand<T> refuses parameters of the wrong type; this asserts the menu's
        // CommandParameter (the pane VM) is acceptable to the command it is bound to.
        Assert.True(Toggle.Command.CanExecute(pane));
    }

    [Fact]
    public void Executing_the_command_asks_the_pane_to_be_shown()
    {
        var pane = new ResultsPaneViewModel { IsVisible = false };
        int requests = 0;
        pane.ShowRequested += (_, _) => requests++;

        Toggle.Command.Execute(pane);

        // The command REQUESTS a show; it does not set a flag and hope the view notices. The old
        // flag-flip was silently swallowed whenever the flag already held the value being set,
        // which is what made "View > <pane>" appear dead.
        Assert.Equal(1, requests);
    }

    [Fact]
    public void Asking_for_an_already_visible_pane_still_reaches_the_view()
    {
        var pane = new ResultsPaneViewModel { IsVisible = true };
        int requests = 0;
        pane.ShowRequested += (_, _) => requests++;

        Toggle.Command.Execute(pane);

        // A pane can report itself visible while auto-hidden, collapsed to a hairline, or behind
        // another tab. The request must reach the view regardless of the flag - the exact case a
        // property-change notification cannot express.
        Assert.Equal(1, requests);
    }

    [Fact]
    public void Showing_is_never_a_toggle()
    {
        var pane = new ResultsPaneViewModel { IsVisible = true };
        int requests = 0;
        pane.ShowRequested += (_, _) => requests++;

        Toggle.Command.Execute(pane);
        Toggle.Command.Execute(pane);

        // Invoking twice shows twice. A blind flip would hide the pane on the first click.
        Assert.Equal(2, requests);
    }

    [Fact]
    public void A_null_parameter_is_ignored_rather_than_throwing()
    {
        // The menu supplies a parameter, but a mis-bound CommandParameter must not crash.
        Toggle.Command.Execute(null);
    }

    [Fact]
    public void Menu_pane_entries_carry_both_the_command_and_the_pane_as_parameter()
    {
        var pane = new ResultsPaneViewModel();
        MenuItemViewModel item = MenuItemViewModel.ForPaneVisibility(pane, Toggle);

        // These two bindings are what the XAML relies on. If either were null the menu item
        // would render and click, and do nothing at all.
        Assert.NotNull(item.Command);
        Assert.Same(pane, item.CommandParameter);
        Assert.Same(pane, item.Pane);
    }
}
