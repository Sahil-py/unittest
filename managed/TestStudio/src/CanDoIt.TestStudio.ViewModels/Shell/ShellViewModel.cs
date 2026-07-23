using System.Collections.ObjectModel;
using System.Windows.Input;
using CanDoIt.TestStudio.Core;
using CanDoIt.TestStudio.Core.Commands;
using CanDoIt.TestStudio.Core.Projects;
using CanDoIt.TestStudio.Core.Session;
using CanDoIt.TestStudio.Core.Threading;
using CanDoIt.TestStudio.ViewModels.Panes;
using CommunityToolkit.Mvvm.ComponentModel;

namespace CanDoIt.TestStudio.ViewModels.Shell;

/// <summary>
/// Presentation state for the shell window: its panes, menu, toolbar and status bar.
/// </summary>
/// <remarks>
/// <para>
/// This type COMPOSES and does not construct. Panes and commands arrive already built, so
/// its responsibilities are limited to arranging them and holding the small amount of
/// genuinely shell-level state (title, status text). That boundary is what keeps it from
/// becoming the god object Stage 7 (A4) warned about: adding a pane does not change this
/// class, and adding a command changes only <see cref="ShellCommandBuilder"/>.
/// </para>
/// <para>
/// It references no view type and no WPF assembly - the ViewModels project targets net8.0,
/// so Commandment 1 is enforced by the compiler rather than by review.
/// </para>
/// </remarks>
public sealed partial class ShellViewModel : ObservableObject, IDisposable
{
    private readonly ICommandRegistry _registry;
    private readonly IStatusService _status;
    private readonly IProjectService _projects;
    private readonly IRecentWorkspaces _recent;
    private readonly IUiDispatcher _dispatcher;
    private readonly ShellCommandBuilder _commandBuilder;
    private bool _disposed;

    /// <summary>Creates the shell.</summary>
    /// <param name="registry">Populated command registry; the menu and toolbar read from it.</param>
    /// <param name="explorer">Project Explorer pane.</param>
    /// <param name="properties">Properties pane.</param>
    /// <param name="output">Output pane.</param>
    /// <param name="results">Results pane.</param>
    /// <param name="sourceViewer">Source Viewer pane.</param>
    /// <remarks>
    /// The panes are taken INDIVIDUALLY rather than as a sequence. The shell's surface
    /// inventory is fixed by Stage 5 §2 - it genuinely does have an Explorer, a Properties
    /// pane and so on - so naming them is honest rather than arbitrary, and it lets the
    /// view bind each dock position explicitly. Binding by collection index would compile
    /// happily and put the Output pane where Properties belongs the first time anyone
    /// reordered the list.
    /// </remarks>
    public ShellViewModel(
        ICommandRegistry registry,
        IStatusService status,
        IProjectService projects,
        IRecentWorkspaces recent,
        IUiDispatcher dispatcher,
        ExplorerPaneViewModel explorer,
        FunctionsPaneViewModel functions,
        PropertiesPaneViewModel properties,
        OutputPaneViewModel output,
        ResultsPaneViewModel results,
        SourceViewerPaneViewModel sourceViewer,
        ShellCommandBuilder commandBuilder)
    {
        _registry = registry ?? throw new ArgumentNullException(nameof(registry));
        _status = status ?? throw new ArgumentNullException(nameof(status));
        _projects = projects ?? throw new ArgumentNullException(nameof(projects));
        _recent = recent ?? throw new ArgumentNullException(nameof(recent));
        _dispatcher = dispatcher ?? throw new ArgumentNullException(nameof(dispatcher));

        Explorer = explorer ?? throw new ArgumentNullException(nameof(explorer));
        Functions = functions ?? throw new ArgumentNullException(nameof(functions));
        Properties = properties ?? throw new ArgumentNullException(nameof(properties));
        Output = output ?? throw new ArgumentNullException(nameof(output));
        Results = results ?? throw new ArgumentNullException(nameof(results));
        SourceViewer = sourceViewer ?? throw new ArgumentNullException(nameof(sourceViewer));
        _commandBuilder = commandBuilder ?? throw new ArgumentNullException(nameof(commandBuilder));

        Panes = [Explorer, Functions, Properties, Output, Results, SourceViewer];
        ToolbarCommands = BuildToolbar();
        RebuildMenu();

        // The Recent submenu depends on the project history, which changes on open; rebuild
        // the menu when it does. The event arrives on a background thread (the open path uses
        // ConfigureAwait(false)), so the rebuild - which mutates the bound Menu collection -
        // is marshalled to the UI thread.
        _projects.CurrentChanged += OnProjectChanged;
        _recent.Changed += OnRecentChanged;
        _commandBuilder.WorkspaceRequested += OnWorkspaceRequested;

        // The status bar's left segment mirrors the shared status channel.
        StatusText = _status.Text;
        _status.Changed += OnStatusChanged;
    }

    /// <summary>Project Explorer pane.</summary>
    public ExplorerPaneViewModel Explorer { get; }

    /// <summary>Function Browser pane: functions in the source file being viewed.</summary>
    public FunctionsPaneViewModel Functions { get; }


    /// <summary>Properties pane.</summary>
    public PropertiesPaneViewModel Properties { get; }

    /// <summary>Output pane.</summary>
    public OutputPaneViewModel Output { get; }

    /// <summary>Results pane.</summary>
    public ResultsPaneViewModel Results { get; }

    /// <summary>Source Viewer pane.</summary>
    public SourceViewerPaneViewModel SourceViewer { get; }

    /// <summary>Every pane, for iteration and disposal.</summary>
    public ObservableCollection<ToolPaneViewModel> Panes { get; }

    /// <summary>Top-level menu structure. Two levels deep at most (Stage 5 §2).</summary>
    /// <remarks>An observable collection because the Recent submenu changes as projects open.</remarks>
    public ObservableCollection<MenuItemViewModel> Menu { get; } = [];

    /// <summary>Commands surfaced on the toolbar, in order.</summary>
    public IReadOnlyList<IAppCommand> ToolbarCommands { get; }

    /// <summary>Tooltip for the Run button - states why it is unavailable.</summary>
    public string RunReason => _registry.Find(AppCommandId.Run)?.Description ?? string.Empty;

    /// <summary>Tooltip for the Stop button - states why it is unavailable.</summary>
    public string StopReason => _registry.Find(AppCommandId.Stop)?.Description ?? string.Empty;

    // Individual command accessors for the run bar and title-bar bindings. These surface
    // commands the registry already owns - the same role ToolbarCommands and Menu play - so
    // the run bar can style Run and Stop distinctly rather than through a shared item list.
    // Null-safe: an unregistered command yields a disabled binding rather than a crash.

    /// <summary>The Run command, or null if unregistered.</summary>
    public ICommand? RunCommand => _registry.Find(AppCommandId.Run)?.Command;

    /// <summary>The Stop command, or null if unregistered.</summary>
    public ICommand? StopCommand => _registry.Find(AppCommandId.Stop)?.Command;

    /// <summary>The theme-toggle command, or null if unregistered.</summary>
    public ICommand? ToggleThemeCommand => _registry.Find(AppCommandId.ToggleTheme)?.Command;

    /// <summary>Window title.</summary>
    public string Title => "CanDoIt Test Studio";

    /// <summary>
    /// Ambient status text.
    /// </summary>
    /// <remarks>
    /// Stage 5.1 §10 makes the status bar the place for ambient truth rather than
    /// decoration. With no project loaded there is exactly one true thing to say, and it
    /// says that instead of "Ready", which would imply the application can do something it
    /// currently cannot.
    /// </remarks>
    [ObservableProperty]
    private string _statusText = "No project open";

    /// <summary>Text describing the state of long-running work. Empty when idle.</summary>
    [ObservableProperty]
    private string _busyText = string.Empty;

    private void OnProjectChanged(object? sender, EventArgs e) => _dispatcher.Post(RebuildMenu);

    private void OnRecentChanged(object? sender, EventArgs e) => _dispatcher.Post(RebuildMenu);

    /// <summary>
    /// (Re)builds the menu. Called at construction and whenever the open project changes, so
    /// the Recent submenu stays current.
    /// </summary>
    /// <remarks>
    /// Every entry resolves through the registry, so a menu item cannot exist without a
    /// registered command and cannot disagree with the toolbar about its enabled state.
    /// Group headers use approved terminology: "Project", not the generic "File". Tools and
    /// Help are command GROUPS whose actions do not exist yet, so each carries one disabled
    /// placeholder rather than a fabricated command.
    /// </remarks>
    private void RebuildMenu()
    {
        Menu.Clear();

        Menu.Add(MenuItemViewModel.Submenu("_Project",
            Item(AppCommandId.NewProject),
            Item(AppCommandId.OpenFolder),
            Item(AppCommandId.OpenProject),
            Item(AppCommandId.OpenSampleProject),
            BuildRecentFoldersSubmenu(),
            BuildRecentSubmenu(),
            MenuItemViewModel.Separator(),
            Item(AppCommandId.ConfigureToolchain),
            Item(AppCommandId.SaveProject),
            Item(AppCommandId.CloseProject),
            MenuItemViewModel.Separator(),
            Item(AppCommandId.Exit)));

        // View: pane visibility checkboxes first (hidden panes reappear HERE, not via code),
        // then layout actions, then workspace presets.
        IAppCommand workspace = Require(AppCommandId.ApplyWorkspace);
        IAppCommand togglePane = Require(AppCommandId.TogglePane);
        Menu.Add(MenuItemViewModel.Submenu("_View",
            MenuItemViewModel.ForPaneVisibility(Explorer, togglePane),
            MenuItemViewModel.ForPaneVisibility(Functions, togglePane),
            MenuItemViewModel.ForPaneVisibility(Properties, togglePane),
            MenuItemViewModel.ForPaneVisibility(Output, togglePane),
            MenuItemViewModel.ForPaneVisibility(Results, togglePane),
            MenuItemViewModel.ForPaneVisibility(SourceViewer, togglePane),
            MenuItemViewModel.Separator(),
            Item(AppCommandId.ResetLayout),
            Item(AppCommandId.ToggleTheme),
            MenuItemViewModel.Separator(),
            MenuItemViewModel.Submenu("_Workspace",
                MenuItemViewModel.ForParameterizedCommand("Default", workspace, "Default"),
                MenuItemViewModel.ForParameterizedCommand("Authoring", workspace, "Authoring"),
                MenuItemViewModel.ForParameterizedCommand("Testing", workspace, "Testing"),
                MenuItemViewModel.ForParameterizedCommand("Debugging", workspace, "Debugging"))));

        Menu.Add(MenuItemViewModel.Submenu("_Run",
            Item(AppCommandId.Run),
            Item(AppCommandId.Stop)));

        Menu.Add(MenuItemViewModel.Submenu("_Tools",
            MenuItemViewModel.Placeholder("No tools available yet")));

        Menu.Add(MenuItemViewModel.Submenu("_Help",
            MenuItemViewModel.Placeholder("About CanDoIt Test Studio (coming soon)")));
    }

    /// <summary>
    /// Builds the "Open Recent" submenu from the project history.
    /// </summary>
    /// <remarks>
    /// Each entry reuses the one parameterised OpenRecentProject command, passing the path as
    /// the parameter. An empty history shows a single disabled placeholder rather than an
    /// empty, clickable-looking submenu - the same honesty rule as everywhere else.
    /// </remarks>
    private MenuItemViewModel BuildRecentFoldersSubmenu()
    {
        IReadOnlyList<RecentWorkspace> recent = _recent.Items;
        if (recent.Count == 0)
        {
            return MenuItemViewModel.Submenu("Recent _Folders",
                MenuItemViewModel.Placeholder("No recent folders"));
        }

        IAppCommand openRecentFolder = Require(AppCommandId.OpenRecentFolder);
        MenuItemViewModel[] items = recent
            .Select(r => MenuItemViewModel.ForParameterizedCommand(
                System.IO.Path.GetFileName(r.Path.TrimEnd('/', '\\')), openRecentFolder, r.Path))
            .ToArray();

        return MenuItemViewModel.Submenu("Recent _Folders", items);
    }

    private MenuItemViewModel BuildRecentSubmenu()
    {
        IReadOnlyList<RecentProject> recent = _projects.Recent;
        if (recent.Count == 0)
        {
            return MenuItemViewModel.Submenu("Open _Recent",
                MenuItemViewModel.Placeholder("No recent projects"));
        }

        IAppCommand openRecent = Require(AppCommandId.OpenRecentProject);
        MenuItemViewModel[] items = recent
            .Select(r => MenuItemViewModel.ForParameterizedCommand(r.Name, openRecent, r.Path))
            .ToArray();

        return MenuItemViewModel.Submenu("Open _Recent", items);
    }

    private IReadOnlyList<IAppCommand> BuildToolbar() =>
        [Require(AppCommandId.Run), Require(AppCommandId.Stop)];

    private MenuItemViewModel Item(string commandId) =>
        MenuItemViewModel.ForCommand(Require(commandId));

    /// <summary>
    /// Resolves a command, failing loudly when it is missing.
    /// </summary>
    /// <remarks>
    /// A silently dropped menu entry is a defect that survives review, because the menu
    /// still looks plausible. Throwing turns it into a startup failure during development,
    /// which is where it belongs.
    /// </remarks>
    private IAppCommand Require(string commandId) =>
        _registry.Find(commandId)
        ?? throw new InvalidOperationException(
            $"Command '{commandId}' is referenced by the shell but was never registered.");

    /// <inheritdoc />
    public void Dispose()
    {
        if (_disposed)
        {
            return;
        }

        _disposed = true;
        _status.Changed -= OnStatusChanged;
        _projects.CurrentChanged -= OnProjectChanged;
        _recent.Changed -= OnRecentChanged;
        _commandBuilder.WorkspaceRequested -= OnWorkspaceRequested;

        // The shell owns the panes, so it disposes them. Stage 7 (W1) requires an explicit
        // ownership chain for exactly this reason: without one, panes that subscribed to
        // long-lived services are never released.
        foreach (ToolPaneViewModel pane in Panes)
        {
            pane.Dispose();
        }
    }

    private void OnStatusChanged(object? sender, EventArgs e) => StatusText = _status.Text;

    /// <summary>Writes a transient message to the status bar. Used by the view for pane feedback.</summary>
    public void SetStatus(string text) => _status.Set(text);

    private void OnWorkspaceRequested(object? sender, string preset) =>
        _dispatcher.Post(() => ApplyWorkspace(preset));

    /// <summary>
    /// Applies a workspace preset by showing/hiding panes.
    /// </summary>
    /// <remarks>
    /// Presets change VISIBILITY only - never the docking arrangement or any behaviour
    /// (Stage 5.2 §6). The view mirrors each pane's IsVisible onto its anchorable, so setting
    /// these flags is all a preset needs to do.
    /// </remarks>
    private void ApplyWorkspace(string preset)
    {
        switch (preset)
        {
            case "Authoring":     // author tests: hierarchy + editor + metadata
                Set(explorer: true, properties: true, output: false, results: false, source: false);
                break;
            case "Testing":       // run and read outcomes
                Set(explorer: true, properties: false, output: true, results: true, source: false);
                break;
            case "Debugging":     // investigate a failure against the source
                Set(explorer: true, properties: true, output: true, results: true, source: true);
                break;
            default:              // Default: everything visible
                Set(explorer: true, properties: true, output: true, results: true, source: true);
                break;
        }
    }

    private void Set(bool explorer, bool properties, bool output, bool results, bool source)
    {
        Explorer.IsVisible = explorer;
        Properties.IsVisible = properties;
        Output.IsVisible = output;
        Results.IsVisible = results;
        SourceViewer.IsVisible = source;
    }
}
