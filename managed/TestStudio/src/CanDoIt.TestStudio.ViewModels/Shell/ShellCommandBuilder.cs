using CommunityToolkit.Mvvm.Input;
using CanDoIt.TestStudio.Core;
using CanDoIt.TestStudio.Core.Commands;
using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.Core.Navigation;
using CanDoIt.TestStudio.Core.Projects;
using CanDoIt.TestStudio.Core.Selection;
using CanDoIt.TestStudio.Core.Session;
using CanDoIt.TestStudio.Core.Workspace;
using CanDoIt.TestStudio.Core.Settings;
using CanDoIt.TestStudio.Core.Snapshot;
using CanDoIt.TestStudio.Core.Theming;
using CanDoIt.TestStudio.Core.Threading;
using CanDoIt.TestStudio.ViewModels.Commands;
using CanDoIt.TestStudio.ViewModels.Panes;
using Microsoft.Extensions.Logging;

namespace CanDoIt.TestStudio.ViewModels.Shell;

/// <summary>
/// Creates the shell's commands and registers them.
/// </summary>
/// <remarks>
/// <para>
/// SEPARATE FROM <see cref="ShellViewModel"/> ON PURPOSE. Stage 7 (A4) named the editor
/// ViewModel as the god-object risk, and a shell ViewModel that also constructed a dozen
/// commands, held their dependencies and hosted their bodies would go the same way. Here
/// the shell CONSUMES a registry it did not populate, and this type has one reason to
/// change: the set of commands.
/// </para>
/// <para>
/// Phase 2 gives the project OPEN/CLOSE commands real behaviour, driving
/// <see cref="IProjectService"/>. Run, Stop, New and Save remain registered-but-disabled:
/// Stage 5 §12 requires an unavailable capability to state why rather than disappear, and a
/// command absent from the registry cannot be found in the Command Palette either.
/// </para>
/// </remarks>
public sealed class ShellCommandBuilder
{
    private readonly ISettingsService _settings;
    private readonly IThemeApplier _themeApplier;
    private readonly ILayoutStore _layoutStore;
    private readonly IApplicationControl _application;
    private readonly IProjectService _projects;
    private readonly IFileDialogService _fileDialog;
    private readonly IWorkspaceService _workspace;
    private readonly IFolderDialogService _folderDialog;
    private readonly IRecentWorkspaces _recent;
    private readonly IStatusService _status;
    private readonly INavigationService _navigation;
    private readonly ISelectionContext _selection;
    private readonly TestGenerationCoordinator _generation;
    private readonly GeneratedTestStore _tests;
    private readonly IToolchainConfigDialog _toolchainDialog;
    private readonly IUiDispatcher _dispatcher;
    private readonly ILogger<ShellCommandBuilder> _logger;

    private RelayCommand? _closeCommand;
    private RelayCommand? _backCommand;
    private RelayCommand? _forwardCommand;

    // Generate/Run/Baseline are gated by the SELECTION and by whether that selection has generated
    // tests. Their CanExecute must be re-evaluated whenever either changes - the MVVM Toolkit
    // command does not hook CommandManager.RequerySuggested, so a menu that queried CanExecute once
    // (before tests existed) would stay frozen disabled forever. Captured here so the events below
    // can poke them.
    private AsyncRelayCommand? _generateCommand;
    private AsyncRelayCommand? _runCommand;
    private AsyncRelayCommand? _baselineCommand;

    // Cancels an in-flight load when a new open begins, so a slow load never strands a newer
    // request behind it. The snapshot source honours the token and returns a Cancelled result.
    private CancellationTokenSource? _openCts;

    /// <summary>Creates the builder.</summary>
    public ShellCommandBuilder(
        ISettingsService settings,
        IThemeApplier themeApplier,
        ILayoutStore layoutStore,
        IApplicationControl application,
        IProjectService projects,
        IFileDialogService fileDialog,
        IWorkspaceService workspace,
        IFolderDialogService folderDialog,
        IRecentWorkspaces recent,
        IStatusService status,
        INavigationService navigation,
        ISelectionContext selection,
        TestGenerationCoordinator generation,
        GeneratedTestStore tests,
        IToolchainConfigDialog toolchainDialog,
        IUiDispatcher dispatcher,
        ILogger<ShellCommandBuilder> logger)
    {
        _settings = settings ?? throw new ArgumentNullException(nameof(settings));
        _themeApplier = themeApplier ?? throw new ArgumentNullException(nameof(themeApplier));
        _layoutStore = layoutStore ?? throw new ArgumentNullException(nameof(layoutStore));
        _application = application ?? throw new ArgumentNullException(nameof(application));
        _projects = projects ?? throw new ArgumentNullException(nameof(projects));
        _fileDialog = fileDialog ?? throw new ArgumentNullException(nameof(fileDialog));
        _workspace = workspace ?? throw new ArgumentNullException(nameof(workspace));
        _folderDialog = folderDialog ?? throw new ArgumentNullException(nameof(folderDialog));
        _recent = recent ?? throw new ArgumentNullException(nameof(recent));
        _status = status ?? throw new ArgumentNullException(nameof(status));
        _navigation = navigation ?? throw new ArgumentNullException(nameof(navigation));
        _selection = selection ?? throw new ArgumentNullException(nameof(selection));
        _generation = generation ?? throw new ArgumentNullException(nameof(generation));
        _tests = tests ?? throw new ArgumentNullException(nameof(tests));
        _toolchainDialog = toolchainDialog ?? throw new ArgumentNullException(nameof(toolchainDialog));
        _dispatcher = dispatcher ?? throw new ArgumentNullException(nameof(dispatcher));
        _logger = logger ?? throw new ArgumentNullException(nameof(logger));

        // Close's availability tracks whether a project is open; refresh it on every change.
        _projects.CurrentChanged += (_, _) => _closeCommand?.NotifyCanExecuteChanged();

        // Back/Forward availability tracks the navigation location; refresh both whenever it moves.
        _navigation.LocationChanged += (_, _) =>
        {
            _backCommand?.NotifyCanExecuteChanged();
            _forwardCommand?.NotifyCanExecuteChanged();
        };

        // Generate/Run/Baseline depend on WHAT is selected and on whether that selection has tests.
        // A new selection changes the scope; a generation or run changes what tests exist. Either
        // way the three commands must re-evaluate, or the context menu shows a stale enabled/disabled
        // state - the exact "Run is disabled right after generating" symptom.
        _selection.Changed += (_, _) => RefreshSelectionScopedCommands();
        _tests.Changed += (_, _) => RefreshSelectionScopedCommands();
    }

    // Marshalled to the UI thread: GeneratedTestStore.Changed fires on the background thread that
    // finished generating, and NotifyCanExecuteChanged raises CanExecuteChanged straight through to
    // the bound MenuItems - touching WPF off the UI thread throws and takes the app down.
    private void RefreshSelectionScopedCommands() => _dispatcher.Post(() =>
    {
        _generateCommand?.NotifyCanExecuteChanged();
        _runCommand?.NotifyCanExecuteChanged();
        _baselineCommand?.NotifyCanExecuteChanged();
    });

    /// <summary>Raised when the user asks for the layout to be reset.</summary>
    public event EventHandler? LayoutResetRequested;

    /// <summary>Raised when the user picks a workspace preset. Carries the preset name.</summary>
    /// <remarks>
    /// An event, like the layout reset: a preset changes which panes are visible, and the pane
    /// collection is owned by the shell ViewModel. The command states the INTENT; the shell
    /// applies it.
    /// </remarks>
    public event EventHandler<string>? WorkspaceRequested;

    /// <summary>Creates every shell command and registers it in <paramref name="registry"/>.</summary>
    public void RegisterAll(ICommandRegistry registry)
    {
        ArgumentNullException.ThrowIfNull(registry);

        // --- Project commands. Open/Close are live in Phase 2. ---
        registry.Register(Unavailable(AppCommandId.NewProject, "New Project", "Ctrl+Shift+N",
            "Creating projects is not available yet. It will arrive with a later update."));

        registry.Register(new AppCommand(
            AppCommandId.OpenProject, "Open Project…",
            new AsyncRelayCommand(OpenProjectAsync), "Ctrl+O"));

        // Opens a FOLDER as the workspace (M3): the filesystem browsing entry point.
        registry.Register(new AppCommand(
            AppCommandId.OpenFolder, "Open Folder…",
            new AsyncRelayCommand(OpenFolderAsync), "Ctrl+K",
            "Opens a folder on disk and browses its source files in the Explorer."));

        // Opens a specific recent folder (path passed as the command parameter).
        registry.Register(new AppCommand(
            AppCommandId.OpenRecentFolder, "Open Recent Folder",
            new AsyncRelayCommand<string?>(OpenRecentFolderAsync), ""));

        registry.Register(new AppCommand(
            AppCommandId.OpenSampleProject, "Open Sample Project",
            new AsyncRelayCommand(OpenSampleAsync), ""));

        // Opens a specific path (a Recent entry). Parameterised: the menu passes the path as
        // the command parameter, so one command backs every recent item.
        registry.Register(new AppCommand(
            AppCommandId.OpenRecentProject, "Open Recent Project",
            new AsyncRelayCommand<string?>(OpenRecentAsync), ""));

        registry.Register(Unavailable(AppCommandId.SaveProject, "Save Project", "Ctrl+S",
            "Saving is not available yet: test authoring and persistence arrive in a later phase."));

        _closeCommand = new RelayCommand(CloseProject, canExecute: () => _projects.Current is not null);
        registry.Register(new AppCommand(AppCommandId.CloseProject, "Close Project", _closeCommand, "",
            "Closes the open project. Available when a project is open."));

        // The compiler/toolchain configuration: which compiler, its path, defines and flags the
        // tests are built with. Always available - a project must be able to declare its toolchain
        // before generating, and re-declare it later.
        registry.Register(new AppCommand(AppCommandId.ConfigureToolchain, "Configure Toolchain…",
            new RelayCommand(() => _toolchainDialog.Show()), "",
            "Choose the compiler and set the include paths, defines and flags the tests are built with."));

        registry.Register(new AppCommand(
            AppCommandId.Exit, "Exit",
            new RelayCommand(_application.RequestExit), "Alt+F4"));

        // --- Run commands. Disabled: execution needs the Phase 0b ABI (Stage 7.1). ---
        registry.Register(Unavailable(AppCommandId.Run, "Run", "F5",
            "Running tests is not available: this engine build does not expose execution (Stage 7.1 Phase 0b)."));
        registry.Register(Unavailable(AppCommandId.Stop, "Stop", "Shift+F5",
            "There is nothing to stop: running tests is not available in this build."));

        // --- Navigation. Thin: the command is availability + a single service call; ALL history
        //     lives in INavigationService (Commandment 3, no history logic in the shell). ---
        _backCommand = new RelayCommand(_navigation.GoBack, canExecute: () => _navigation.CanGoBack);
        registry.Register(new AppCommand(AppCommandId.NavigateBack, "Back", _backCommand, "Alt+Left",
            "Returns to the previous document. Available once you have navigated."));

        _forwardCommand = new RelayCommand(_navigation.GoForward, canExecute: () => _navigation.CanGoForward);
        registry.Register(new AppCommand(AppCommandId.NavigateForward, "Forward", _forwardCommand, "Alt+Right",
            "Re-opens the document you navigated back from."));

        // --- View commands. Live since Phase 1. ---
        registry.Register(new AppCommand(
            AppCommandId.ToggleTheme, "Toggle Theme",
            new RelayCommand(ToggleTheme), "Ctrl+Alt+T"));

        registry.Register(new AppCommand(
            AppCommandId.ResetLayout, "Reset Layout",
            new RelayCommand(ResetLayout), ""));

        registry.Register(new AppCommand(
            AppCommandId.ApplyWorkspace, "Workspace",
            new RelayCommand<string?>(ApplyWorkspace), ""));

        // SHOWS a pane. Deliberately not a toggle: an auto-hidden (pinned) pane still reports
        // IsVisible == true, so a blind flip would HIDE it on the first click and only reveal it
        // on the second - which is exactly how "View > Properties does nothing" was experienced.
        // Visual Studio behaves the same way: View > X always shows X. Hiding is the pane's own
        // close button.
        registry.Register(new AppCommand(
            AppCommandId.TogglePane, "Show Pane",
            new RelayCommand<ToolPaneViewModel?>(ShowPane), ""));

        // ONE command, whatever the scope. The selection decides whether it means a function, a
        // file or the project, so the user never picks a scope from a menu that the selection has
        // already stated. Disabled when the selection covers nothing generatable, rather than
        // being offered and then doing nothing.
        _generateCommand = new AsyncRelayCommand(GenerateForSelectionAsync, CanGenerateForSelection);
        registry.Register(new AppCommand(
            AppCommandId.GenerateTests, "Generate Tests",
            _generateCommand,
            gesture: "",
            description: "Select a project, file or function to generate tests for."));

        // Run and Record Baseline act on the SAME selection. They are registered here so the
        // toolbar, the menus and the tree's context menu all invoke one command object apiece.
        _runCommand = new AsyncRelayCommand(RunForSelectionAsync, CanActOnGeneratedTests);
        registry.Register(new AppCommand(
            AppCommandId.RunTests, "Run Tests",
            _runCommand,
            gesture: "",
            description: "Generate tests for a function before running them."));

        _baselineCommand = new AsyncRelayCommand(RecordBaselineForSelectionAsync, CanActOnGeneratedTests);
        registry.Register(new AppCommand(
            AppCommandId.RecordBaseline, "Record Baseline",
            _baselineCommand,
            gesture: "",
            description: "Generate tests for a function before recording a baseline."));
    }

    private async Task OpenFolderAsync()
    {
        string? path = _folderDialog.PromptOpenFolder();
        if (path is not null)
        {
            await OpenWorkspaceAsync(path).ConfigureAwait(false);   // cancel is a clean no-op
        }
    }

    private async Task OpenRecentFolderAsync(string? path)
    {
        if (!string.IsNullOrEmpty(path))
        {
            await OpenWorkspaceAsync(path).ConfigureAwait(false);
        }
    }

    /// <summary>Opens a folder as the workspace and records it in Recent Workspaces on success.</summary>
    private async Task OpenWorkspaceAsync(string path)
    {
        _status.Set("Opening folder…");

        // Enumeration touches the filesystem; keep it off the UI thread so a large tree does not
        // freeze the shell (Standard S13). The service builds an immutable tree, safe to hand back.
        WorkspaceOpenResult result = await Task.Run(() => _workspace.Open(path)).ConfigureAwait(false);

        if (result.IsSuccess)
        {
            // Recent Workspaces is independent of session restore, driven by explicit user opens.
            _recent.Add(result.Workspace!.RootPath);
            _status.Set($"Opened {result.Workspace.Name} ({result.Workspace.FileCount} files)");
            _logger.LogInformation("Opened workspace '{Name}' ({Path}).",
                result.Workspace.Name, result.Workspace.RootPath);
            return;
        }

        _logger.LogWarning("Could not open folder: {Reason}", result.Error);
        _status.Set(result.Error ?? "Could not open folder.");
    }

    private async Task OpenProjectAsync()
    {
        string? path = _fileDialog.PromptOpenProject();
        if (path is null)
        {
            // Cancelling the file dialog is a normal outcome, not a failure to report.
            return;
        }

        await OpenAsync(path).ConfigureAwait(false);
    }

    private Task OpenSampleAsync() =>
        OpenAsync(Services_SampleProjectPath);

    private Task OpenRecentAsync(string? path) =>
        string.IsNullOrWhiteSpace(path) ? Task.CompletedTask : OpenAsync(path);

    /// <summary>
    /// The single open path, shared by the file-dialog open and the sample open.
    /// </summary>
    /// <remarks>
    /// Progress is reported to the status bar and the Output pane; failures are shown the same
    /// way, never as a message box (Stage 7 task: "no message boxes for expected failures").
    /// A failed load leaves the current project untouched - the service guarantees that - so
    /// the status simply reverts to describing what is (still) open.
    /// </remarks>
    private async Task OpenAsync(string path)
    {
        // Cancel any previous load still running, then track this one.
        _openCts?.Cancel();
        _openCts = new CancellationTokenSource();
        CancellationToken token = _openCts.Token;

        _status.Set("Opening project…");

        var progress = new Progress<SnapshotProgress>(p =>
            _status.Set(p.Total > 0 ? $"{p.Phase} ({p.Completed}/{p.Total})…" : $"{p.Phase}…"));

        SnapshotResult result;
        try
        {
            result = await _projects.OpenAsync(path, progress, token).ConfigureAwait(false);
        }
        catch (Exception ex)
        {
            // An UNEXPECTED fault (not one of the modelled failures). Report it and recover;
            // never let it escape into the command infrastructure.
            _logger.LogError(ex, "Opening the project threw unexpectedly.");
            _status.Set("Open failed — see Output.");
            return;
        }

        if (result.IsSuccess)
        {
            _status.Set($"Opened {result.Snapshot!.Name}");
            _logger.LogInformation("Opened project '{Name}' ({Path}).",
                result.Snapshot.Name, result.Snapshot.Path);
            return;
        }

        // Expected, modelled failure: a polished, specific reason to the Output pane and the
        // status bar. Cancellation is quiet - the user asked for it.
        SnapshotFailure failure = result.Failure!;
        if (failure.Kind == SnapshotFailureKind.Cancelled)
        {
            _logger.LogInformation("Project open cancelled.");
            _status.Set(_projects.Current is null ? "No project open" : $"Opened {_projects.Current.Name}");
            return;
        }

        _logger.LogWarning("Could not open project: {Reason}", failure.Message);
        _status.Set(failure.Message);
    }

    private void CloseProject()
    {
        string? name = _projects.Current?.Name;
        _projects.Close();
        _status.Set("No project open");
        _logger.LogInformation("Closed project '{Name}'.", name ?? "(none)");
    }

    private static AppCommand Unavailable(string id, string text, string gesture, string reason) =>
        new(id, text,
            new RelayCommand(
                () => throw new InvalidOperationException(
                    $"Command '{id}' is not available in this build and must not be invoked."),
                canExecute: () => false),
            gesture,
            reason);

    private void ToggleTheme()
    {
        ThemeVariant next = _themeApplier.Current == ThemeVariant.Dark
            ? ThemeVariant.Light
            : ThemeVariant.Dark;

        _themeApplier.Apply(next);

        _settings.Current.Theme = next;
        _settings.Save();
        _logger.LogInformation("Theme changed to {Theme}.", next);
    }

    private bool CanGenerateForSelection() => _generation.Resolve(_selection.Current).Count > 0;

    private async Task GenerateForSelectionAsync()
    {
        Selection? selection = _selection.Current;
        IReadOnlyList<GenerationTarget> targets = _generation.Resolve(selection);
        if (targets.Count == 0)
        {
            return;
        }

        _status.Set($"Generating tests for {TestGenerationCoordinator.DescribeScope(targets)}...");
        await _generation.GenerateAsync(selection).ConfigureAwait(false);
        _status.Set($"Generated tests for {TestGenerationCoordinator.DescribeScope(targets)}.");
        _logger.LogInformation("Generated tests for {Count} target(s).", targets.Count);
    }

    /// <summary>
    /// Run and baseline need a function that HAS tests. Resolving to exactly one target keeps the
    /// meaning unambiguous - "run this function", never "run the 40 functions under this folder",
    /// which would be a different and much more expensive promise.
    /// </summary>
    private string? SingleGeneratedTarget()
    {
        IReadOnlyList<GenerationTarget> targets = _generation.Resolve(_selection.Current);
        return targets.Count == 1 && _tests.Has(targets[0].CutName) ? targets[0].CutName : null;
    }

    private bool CanActOnGeneratedTests() => SingleGeneratedTarget() is not null;

    private async Task RunForSelectionAsync()
    {
        if (SingleGeneratedTarget() is not { } cut)
        {
            return;
        }

        _status.Set($"Running tests for {cut}()...");
        await _generation.RunAsync(cut).ConfigureAwait(false);
    }

    private async Task RecordBaselineForSelectionAsync()
    {
        if (SingleGeneratedTarget() is not { } cut)
        {
            return;
        }

        _status.Set($"Recording baseline for {cut}()...");
        await _generation.RecordBaselineAsync(cut).ConfigureAwait(false);
    }

    private void ShowPane(ToolPaneViewModel? pane)
    {
        if (pane is null)
        {
            return;
        }

        // An explicit request, not a flag flip. The old false-then-true dance relied on change
        // notification to reach the view, which failed whenever the flag already held the value
        // being set - and called Hide() in passing.
        pane.RequestShow();
        _logger.LogInformation("Pane '{Pane}' shown.", pane.Title);
    }

    private void ApplyWorkspace(string? preset)
    {
        if (string.IsNullOrWhiteSpace(preset))
        {
            return;
        }

        WorkspaceRequested?.Invoke(this, preset);
        _logger.LogInformation("Workspace preset applied: {Preset}.", preset);
    }

    private void ResetLayout()
    {
        _layoutStore.Clear();
        LayoutResetRequested?.Invoke(this, EventArgs.Empty);
        _logger.LogInformation("Layout reset requested.");
    }

    // The sample sentinel, mirrored from Services.Snapshot.SnapshotSourceRouter.SamplePath.
    // Duplicated as a literal rather than referenced, because the ViewModels layer does not
    // depend on Services - the router lives below this layer, and a command only needs to name
    // the path, not know how it is routed.
    private const string Services_SampleProjectPath = "sample://project";
}
