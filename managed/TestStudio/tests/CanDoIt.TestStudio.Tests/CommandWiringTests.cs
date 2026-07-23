using CanDoIt.TestStudio.Core.Abi;
using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.Core.Selection;
using CanDoIt.TestStudio.ViewModels.Panes;
using CanDoIt.TestStudio.ViewModels;
using CanDoIt.TestStudio.Services.Workspace;
using CanDoIt.TestStudio.Core;
using CanDoIt.TestStudio.Core.Commands;
using CanDoIt.TestStudio.Core.Projects;
using CanDoIt.TestStudio.Core.Theming;
using CanDoIt.TestStudio.Services;
using CanDoIt.TestStudio.Services.Commands;
using CanDoIt.TestStudio.Services.Projects;
using CanDoIt.TestStudio.Services.Settings;
using CanDoIt.TestStudio.Services.Snapshot;
using CanDoIt.TestStudio.ViewModels.Shell;
using Microsoft.Extensions.Logging.Abstractions;
using Xunit;

namespace CanDoIt.TestStudio.Tests;

/// <summary>
/// Audits every registered command after wiring: the stabilization contract is that each is
/// either fully operational, or disabled WITH a reason. Nothing may be enabled-but-dead.
/// </summary>
public sealed class CommandWiringTests : IDisposable
{

    private readonly string _directory =
        Path.Combine(Path.GetTempPath(), "candoit-cmd-" + Guid.NewGuid().ToString("N"));

    private readonly CommandRegistry _registry = new();
    private readonly ProjectService _projects;

    public CommandWiringTests()
    {
        var settings = new SettingsService(_directory);
        settings.Load();
        _projects = new ProjectService(new SnapshotSourceRouter(
            new EngineProjectSnapshotSource(false),
            new SyntheticProjectSnapshotSource(1, 1, 1, 1)), settings);

        var builder = new ShellCommandBuilder(
            settings,
            new FakeThemeApplier(),
            new LayoutStore(_directory),
            new FakeApplicationControl(),
            _projects,
            new FakeFileDialogService(),
            new WorkspaceService(), new FakeFolderDialogService(),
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

    private IAppCommand Get(string id) =>
        _registry.Find(id) ?? throw new InvalidOperationException($"'{id}' not registered.");

    [Theory]
    [InlineData(AppCommandId.NewProject)]
    [InlineData(AppCommandId.SaveProject)]
    [InlineData(AppCommandId.Run)]
    [InlineData(AppCommandId.Stop)]
    public void Unavailable_commands_are_disabled_and_explain_why(string id)
    {
        IAppCommand command = Get(id);

        // The heart of the task: an unavailable command must NOT be executable, and it MUST
        // carry a reason. This is what prevents a clickable-but-dead control (the New Project
        // bug) from ever recurring.
        Assert.False(command.Command.CanExecute(null), $"'{id}' should be disabled.");
        Assert.False(string.IsNullOrWhiteSpace(command.Description),
            $"'{id}' is disabled but gives no reason.");
    }

    [Theory]
    [InlineData(AppCommandId.OpenProject)]
    [InlineData(AppCommandId.OpenSampleProject)]
    [InlineData(AppCommandId.OpenRecentProject)]
    [InlineData(AppCommandId.Exit)]
    [InlineData(AppCommandId.ToggleTheme)]
    [InlineData(AppCommandId.ResetLayout)]
    public void Operational_commands_are_executable(string id)
    {
        Assert.True(Get(id).Command.CanExecute(null), $"'{id}' should be executable.");
    }

    [Fact]
    public async Task Close_is_disabled_with_no_project_and_enabled_after_open()
    {
        IAppCommand close = Get(AppCommandId.CloseProject);
        Assert.False(close.Command.CanExecute(null));   // nothing open yet

        await _projects.OpenAsync(SnapshotSourceRouter.SamplePath, null, CancellationToken.None);

        Assert.True(close.Command.CanExecute(null));     // a project is open
    }

    /// <summary>An ABI provider exposing a fixed set of translation units.</summary>
    private sealed class FixedAbiProvider(IAbiSnapshot snapshot) : IAbiProvider
    {
        public IAbiSnapshot Current { get; } = snapshot;
        public event EventHandler? Changed { add { } remove { } }
        public void Dispose() { }
    }

    [Fact]
    public void Run_enables_when_the_selected_function_gains_tests_without_reopening_the_menu()
    {
        // This is the "Run is disabled right after generating" regression. A MenuItem queries
        // CanExecute once and then only when the command raises CanExecuteChanged; if generation
        // never re-notifies Run, the menu stays frozen disabled even though tests now exist.
        var settings = new SettingsService(_directory);
        settings.Load();

        const string path = @"C:\proj\command.c";
        var fn = new FunctionSymbol("handle_add", "int", [], new SourceLocation(path, 1));
        var abi = new FixedAbiProvider(new AbiSnapshot([new TranslationUnit("command.c", path, [fn])]));

        var selection = new SelectionContext();
        var store = new GeneratedTestStore();
        var coordinator = new TestGenerationCoordinator(
            abi, new FakeWorkspaceService(),
            new TestOperations(new UnusedGenerationGateway(), store, new StatusService()),
            new FakeToolchainService());

        var registry = new CommandRegistry();
        new ShellCommandBuilder(
            settings, new FakeThemeApplier(), new LayoutStore(_directory),
            new FakeApplicationControl(), _projects, new FakeFileDialogService(),
            new WorkspaceService(), new FakeFolderDialogService(), new FakeRecentWorkspaces(),
            new StatusService(), new RecordingNavigationService(),
            selection, coordinator, store,
            new FakeToolchainConfigDialog(), new InlineUiDispatcher(),
            NullLogger<ShellCommandBuilder>.Instance)
            .RegisterAll(registry);

        var run = registry.Find(AppCommandId.RunTests)!.Command;
        int notifications = 0;
        run.CanExecuteChanged += (_, _) => notifications++;

        // Select the function BEFORE any tests exist: Run is legitimately disabled.
        selection.Set(new Selection(SelectedKind.Function, fn));
        Assert.False(run.CanExecute(null));

        // Generation lands a test in the shared store. The command must re-notify so the menu
        // re-queries - the fix under test. Without it, notifications stays 0 and Run stays false.
        store.Set("handle_add", [new TestCaseRef(
            1, "tc1", "handle_add", "boundary", "", TestOracleClass.Automatic, TestOracleKind.None,
            "", false, 0, TestVerdict.NotRun, TestOrigin.Generated, true, "k1", [], [], [], [])]);

        Assert.True(notifications > 0, "Run's CanExecuteChanged never fired when tests appeared.");
        Assert.True(run.CanExecute(null), "Run should be enabled once the function has tests.");
    }

    [Fact]
    public void Run_enables_when_a_test_case_under_a_function_is_selected()
    {
        // Selecting a TEST CASE (not the function) must also enable Run - it acts on the owning
        // function's suite. Before the Resolve fix, a Test selection resolved to nothing and Run
        // was permanently disabled on every test node.
        var settings = new SettingsService(_directory);
        settings.Load();

        const string path = @"C:\proj\command.c";
        var fn = new FunctionSymbol("handle_add", "int", [], new SourceLocation(path, 1));
        var abi = new FixedAbiProvider(new AbiSnapshot([new TranslationUnit("command.c", path, [fn])]));

        var selection = new SelectionContext();
        var store = new GeneratedTestStore();
        var test = new TestCaseRef(
            1, "tc1", "handle_add", "boundary", "", TestOracleClass.Automatic, TestOracleKind.None,
            "", false, 0, TestVerdict.NotRun, TestOrigin.Generated, true, "k1", [], [], [], []);
        store.Set("handle_add", [test]);

        var coordinator = new TestGenerationCoordinator(
            abi, new FakeWorkspaceService(),
            new TestOperations(new UnusedGenerationGateway(), store, new StatusService()),
            new FakeToolchainService());

        var registry = new CommandRegistry();
        new ShellCommandBuilder(
            settings, new FakeThemeApplier(), new LayoutStore(_directory),
            new FakeApplicationControl(), _projects, new FakeFileDialogService(),
            new WorkspaceService(), new FakeFolderDialogService(), new FakeRecentWorkspaces(),
            new StatusService(), new RecordingNavigationService(),
            selection, coordinator, store,
            new FakeToolchainConfigDialog(), new InlineUiDispatcher(),
            NullLogger<ShellCommandBuilder>.Instance)
            .RegisterAll(registry);

        var run = registry.Find(AppCommandId.RunTests)!.Command;

        selection.Set(new Selection(SelectedKind.Test, test));

        Assert.True(run.CanExecute(null), "Run should be enabled when a test case is selected.");
    }

    [Fact]
    public void Every_disabled_command_has_a_reason()
    {
        // A sweep: any command that is currently non-executable must explain itself. Close is
        // the one legitimately-dynamic case (disabled only until a project opens), so it is
        // allowed to omit a reason - its availability is self-evident from context.
        foreach (IAppCommand command in _registry.All)
        {
            if (command.Id == AppCommandId.CloseProject)
            {
                continue;
            }

            if (!command.Command.CanExecute(null))
            {
                Assert.False(string.IsNullOrWhiteSpace(command.Description),
                    $"'{command.Id}' is disabled but gives no reason.");
            }
        }
    }

}