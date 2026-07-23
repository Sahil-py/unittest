using System.Collections.ObjectModel;
using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.Core.Threading;
using CanDoIt.TestStudio.Core.Workspace;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;

namespace CanDoIt.TestStudio.ViewModels;

/// <summary>
/// One selectable compiler in the configuration dialog - a discovered backend and whether it is
/// installed on this machine.
/// </summary>
public sealed record CompilerChoice(string Id, string Name, bool Available)
{
    /// <summary>Shown in the dropdown: the name, marked when the toolchain is not installed.</summary>
    public string Display => Available ? Name : Name + "  (not found)";
}

/// <summary>
/// Edits the toolchain configuration for the open project (WI: toolchain configuration).
/// </summary>
/// <remarks>
/// <para>
/// The compiler is CHOSEN from the toolchains the engine discovered - never typed as free text - so
/// the UI cannot offer a compiler the engine has no backend for. The path is OPTIONAL: blank means
/// the backend discovers the compiler on PATH (the normal case), and it is only an override for a
/// compiler that is not on PATH or a specific version. Include dirs, defines and flags are plain
/// editable lists.
/// </para>
/// <para>
/// Nothing is applied until <see cref="SaveCommand"/> runs: the dialog edits a working copy and
/// commits it to <see cref="IToolchainService"/> in one step, so a cancelled dialog changes nothing.
/// </para>
/// </remarks>
public sealed partial class ToolchainConfigViewModel : ObservableObject
{
    private readonly IToolchainService _toolchain;
    private readonly IEngineGateway _gateway;
    private readonly IUiDispatcher _dispatcher;
    private readonly IWorkspaceService _workspace;

    /// <summary>Creates the view model over the config service, the engine, and the open workspace.</summary>
    public ToolchainConfigViewModel(
        IToolchainService toolchain, IEngineGateway gateway, IUiDispatcher dispatcher,
        IWorkspaceService workspace)
    {
        _toolchain = toolchain ?? throw new ArgumentNullException(nameof(toolchain));
        _gateway = gateway ?? throw new ArgumentNullException(nameof(gateway));
        _dispatcher = dispatcher ?? throw new ArgumentNullException(nameof(dispatcher));
        _workspace = workspace ?? throw new ArgumentNullException(nameof(workspace));

        LoadFrom(_toolchain.Current);
    }

    /// <summary>
    /// True when the include dirs shown were auto-detected from the open folder rather than typed.
    /// </summary>
    /// <remarks>
    /// Drives the "auto-detected" hint. Opening a folder already tells the tool where the headers
    /// are, so the include path is filled in for you; you only edit it to OVERRIDE a wrong guess -
    /// which is the one case a certification tool must allow but a normal project never needs.
    /// </remarks>
    [ObservableProperty]
    private bool _includeDirsAreAutoDetected;

    /// <summary>The compilers the engine discovered, for the dropdown.</summary>
    public ObservableCollection<CompilerChoice> Compilers { get; } = [];

    /// <summary>The chosen compiler, or null when none is selected yet.</summary>
    [ObservableProperty]
    private CompilerChoice? _selectedCompiler;

    partial void OnSelectedCompilerChanged(CompilerChoice? value)
    {
        SaveCommand.NotifyCanExecuteChanged();
        OnPropertyChanged(nameof(SelectedCompilerWarning));
        OnPropertyChanged(nameof(HasSelectedCompilerWarning));
    }

    /// <summary>Whether the not-installed warning applies - drives its visibility.</summary>
    public bool HasSelectedCompilerWarning => SelectedCompiler is { Available: false };

    /// <summary>Optional compiler path override; blank means "discover on PATH".</summary>
    [ObservableProperty]
    private string _compilerPath = string.Empty;

    /// <summary>Header search directories the harness is built with.</summary>
    public ObservableCollection<string> IncludeDirs { get; } = [];

    /// <summary>Preprocessor defines ("NAME" or "NAME=VALUE").</summary>
    public ObservableCollection<string> Defines { get; } = [];

    /// <summary>Extra compiler flags, passed verbatim.</summary>
    public ObservableCollection<string> Flags { get; } = [];

    /// <summary>A note when the chosen compiler is not installed - the run would fail to build.</summary>
    public string SelectedCompilerWarning =>
        SelectedCompiler is { Available: false }
            ? "This compiler was not found on the machine. Set its path below, or install it, "
              + "before running tests."
            : string.Empty;

    /// <summary>Raised when the dialog should close after a successful save.</summary>
    public event EventHandler? Saved;

    /// <summary>Loads the discovered compilers and selects the currently configured one.</summary>
    public async Task InitializeAsync(CancellationToken cancellationToken = default)
    {
        EngineResult<IReadOnlyList<ExecutionBackendRef>> result =
            await _gateway.GetBackendsAsync(cancellationToken).ConfigureAwait(false);

        _dispatcher.Post(() =>
        {
            Compilers.Clear();
            if (result.IsSuccess && result.Value is not null)
            {
                foreach (ExecutionBackendRef b in result.Value)
                {
                    // Only backends that can actually build+run belong here.
                    if ((b.Capabilities & BackendCapability.Execute) != 0)
                    {
                        Compilers.Add(new CompilerChoice(b.Id, b.Name, b.Available));
                    }
                }
            }

            // Re-select the configured compiler now that the list exists.
            string current = _toolchain.Current.CompilerId;
            SelectedCompiler = Compilers.FirstOrDefault(c => c.Id == current)
                               ?? Compilers.FirstOrDefault(c => c.Available)
                               ?? Compilers.FirstOrDefault();
        });
    }

    // ---- list editing --------------------------------------------------------------------------

    [RelayCommand]
    private void AddIncludeDir(string? path)
    {
        if (!string.IsNullOrWhiteSpace(path)) IncludeDirs.Add(path.Trim());
    }

    [RelayCommand]
    private void RemoveIncludeDir(string? path)
    {
        if (path is not null) IncludeDirs.Remove(path);
    }

    [RelayCommand]
    private void AddDefine(string? define)
    {
        if (!string.IsNullOrWhiteSpace(define)) Defines.Add(define.Trim());
    }

    [RelayCommand]
    private void RemoveDefine(string? define)
    {
        if (define is not null) Defines.Remove(define);
    }

    [RelayCommand]
    private void AddFlag(string? flag)
    {
        if (!string.IsNullOrWhiteSpace(flag)) Flags.Add(flag.Trim());
    }

    [RelayCommand]
    private void RemoveFlag(string? flag)
    {
        if (flag is not null) Flags.Remove(flag);
    }

    // ---- commit --------------------------------------------------------------------------------

    /// <summary>Whether a compiler has been chosen - a configuration without one cannot run.</summary>
    private bool CanSave() => SelectedCompiler is not null;

    [RelayCommand(CanExecute = nameof(CanSave))]
    private void Save()
    {
        if (SelectedCompiler is not { } compiler)
        {
            return;
        }

        _toolchain.Set(new ToolchainConfiguration(
            CompilerId: compiler.Id,
            CompilerPath: CompilerPath?.Trim() ?? string.Empty,
            IncludeDirs: [.. IncludeDirs],
            Defines: [.. Defines],
            Flags: [.. Flags]));

        Saved?.Invoke(this, EventArgs.Empty);
    }

    private void LoadFrom(ToolchainConfiguration c)
    {
        CompilerPath = c.CompilerPath;

        IncludeDirs.Clear();
        if (c.IncludeDirs.Count > 0)
        {
            // The project has SAVED include dirs (a previous, possibly overridden, configuration).
            foreach (string d in c.IncludeDirs) IncludeDirs.Add(d);
            IncludeDirsAreAutoDetected = false;
        }
        else
        {
            // None saved: pre-fill from what the open folder implies, so the field is not an empty
            // box the user thinks they must fill in. Opening the folder already told us the header
            // dirs; showing them here is confirming, not asking.
            WorkspaceLayout.Inputs inferred = WorkspaceLayout.Derive(_workspace.Current);
            foreach (string d in inferred.IncludeDirs) IncludeDirs.Add(d);
            IncludeDirsAreAutoDetected = true;
        }

        Defines.Clear();
        foreach (string d in c.Defines) Defines.Add(d);
        Flags.Clear();
        foreach (string f in c.Flags) Flags.Add(f);
        // SelectedCompiler is set once the discovered list is loaded in InitializeAsync.
    }
}
