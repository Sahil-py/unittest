using System.Collections.ObjectModel;
using CanDoIt.TestStudio.Core.Abi;
using CanDoIt.TestStudio.Core.Commands;
using CanDoIt.TestStudio.Core.Engine;
using CanDoIt.TestStudio.Core.Documents;
using CanDoIt.TestStudio.Core.Navigation;
using CanDoIt.TestStudio.Core.Selection;
using CanDoIt.TestStudio.Core.Threading;
using CanDoIt.TestStudio.Core.Workspace;
using CanDoIt.TestStudio.ViewModels.Explorer;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;

namespace CanDoIt.TestStudio.ViewModels.Panes;

/// <summary>
/// Project Explorer: the domain hierarchy of the open project (Stage 5 §1).
/// </summary>
/// <remarks>
/// <para>
/// It observes <see cref="IProjectService"/> and rebuilds its roots when the open project
/// changes. It does not load projects itself - opening is a command on the shell - so its
/// single responsibility is presenting whatever project is currently open.
/// </para>
/// <para>
/// Rebuilds are marshalled to the UI thread through <see cref="IUiDispatcher"/> because the
/// project-changed notification may arrive from a background load, and <see cref="Roots"/>
/// is bound to the tree. It unsubscribes on dispose (Stage 7 W1), so a closed pane does not
/// leak through the long-lived project service.
/// </para>
/// </remarks>
public sealed partial class ExplorerPaneViewModel : ToolPaneViewModel
{
    private readonly IWorkspaceService _workspace;
    private readonly ISelectionContext _selection;
    private readonly INavigationService _navigation;
    private readonly IUiDispatcher _dispatcher;
    private readonly IAbiProvider _abi;
    private readonly WorkspaceTreeBuilder _builder;
    private readonly ICommandRegistry _commands;

    /// <summary>Creates the Explorer pane.</summary>
    public ExplorerPaneViewModel(
        IWorkspaceService workspace,
        ISelectionContext selection,
        INavigationService navigation,
        IUiDispatcher dispatcher,
        IAbiProvider abi,
        GeneratedTestStore tests,
        ICommandRegistry commands)
        : base("pane.explorer", "Project Explorer")
    {
        _workspace = workspace ?? throw new ArgumentNullException(nameof(workspace));
        _selection = selection ?? throw new ArgumentNullException(nameof(selection));
        _navigation = navigation ?? throw new ArgumentNullException(nameof(navigation));
        _dispatcher = dispatcher ?? throw new ArgumentNullException(nameof(dispatcher));
        _abi = abi ?? throw new ArgumentNullException(nameof(abi));

        // The Open command acts on the SHARED selection - the same channel Generate/Run/Baseline
        // use, which is what right-click populates (the activation behaviour selects the row before
        // the menu opens). Tracking a separate SelectedItem binding proved unreliable for the
        // context menu, so there is one selection source, not two.
        _selection.Changed += OnSelectionChanged;

        // Nodes publish selection into the shared context (Stage 6 §8), and REQUEST document
        // navigation through the service (Commandment 3) - the Explorer never opens a document
        // itself. Double-click pins: an explicit activation is a commit to working, not a browse.
        _builder = new WorkspaceTreeBuilder(
            _selection.Set,
            key => _navigation.OpenDocument(key, OpenMode.Pinned),
            abi ?? throw new ArgumentNullException(nameof(abi)),
            tests ?? throw new ArgumentNullException(nameof(tests)));

        // The SAME command objects the toolbar and menus use - looked up, never re-implemented.
        // Scope comes from the selection the tree publishes, so one command serves every node kind.
        _commands = commands ?? throw new ArgumentNullException(nameof(commands));

        _workspace.CurrentChanged += OnWorkspaceChanged;

        // Analysis finishes AFTER the workspace is first listed. Without this the file nodes
        // would have been built when no functions were known and would stay empty until the user
        // reopened the folder.
        abi.Changed += OnAbiChanged;

        // Newly generated tests must appear under their function without the user reopening
        // anything - the tree is the navigation surface, so it has to stay current.
        tests.Changed += OnAbiChanged;
        Rebuild();
    }

    /// <summary>Generate tests for the selected node. Bound by the tree's context menu.</summary>
    public System.Windows.Input.ICommand? GenerateTestsCommand => Find(AppCommandId.GenerateTests);

    /// <summary>Run the selected node's tests.</summary>
    public System.Windows.Input.ICommand? RunTestsCommand => Find(AppCommandId.RunTests);

    /// <summary>Record a baseline for the selected node's tests.</summary>
    public System.Windows.Input.ICommand? RecordBaselineCommand => Find(AppCommandId.RecordBaseline);

    private void OnSelectionChanged(object? sender, Selection? e) => _dispatcher.Post(() =>
    {
        OpenCommand.NotifyCanExecuteChanged();
        OnPropertyChanged(nameof(IsTestSelected));
        OnPropertyChanged(nameof(CanOpenSelection));
        OnPropertyChanged(nameof(OpenLabel));
    });

    /// <summary>
    /// Opens the selected node's document: the Test Case Editor for a test case, the source file for
    /// a file or a function.
    /// </summary>
    /// <remarks>
    /// THE ONLY WAY TO OPEN A DOCUMENT FROM THE TREE. Double-click and Enter used to do this too;
    /// both were removed by request, so this command carries all of it. That is why it must cover
    /// files and functions and not just test cases - gating it to tests would leave a .c file with
    /// no way to be opened at all.
    /// </remarks>
    [RelayCommand(CanExecute = nameof(CanOpen))]
    private void Open()
    {
        if (SelectedDocumentKey() is { } key)
        {
            _navigation.OpenDocument(key, OpenMode.Pinned);
        }
    }

    private bool CanOpen() => SelectedDocumentKey() is not null;

    /// <summary>Whether the selection is a test case - the menu labels itself from this.</summary>
    public bool IsTestSelected => _selection.Current is { Kind: SelectedKind.Test };

    /// <summary>Whether anything openable is selected - gates the Open item's visibility.</summary>
    public bool CanOpenSelection => SelectedDocumentKey() is not null;

    /// <summary>
    /// What Open will do, named for the thing it opens. A menu item that says "Open Test Case
    /// Editor" while pointing at a .c file would be a small lie repeated every time.
    /// </summary>
    public string OpenLabel => IsTestSelected ? "Open Test Case Editor" : "Open Source File";

    /// <summary>
    /// The document key for the current selection, or null when nothing openable is selected.
    /// </summary>
    /// <remarks>
    /// A test case names its function but not its file, so the file is resolved from the analysed
    /// model - a function symbol carries its <c>Location.File</c>, exactly as the generation
    /// coordinator resolves it.
    /// </remarks>
    private DocumentKey? SelectedDocumentKey() => _selection.Current switch
    {
        { Kind: SelectedKind.Test, Model: TestCaseRef test } =>
            DefiningFileOf(test.Cut) is { } path ? DocumentKey.TestEditor(path, test.Cut) : null,

        // A function opens the source that defines it; the caret can follow later (position is not
        // identity, so it travels with the navigation request rather than the key).
        { Kind: SelectedKind.Function, Model: IFunctionSymbol fn } when fn.Location.IsKnown =>
            DocumentKey.FunctionSource(fn.Location.File),

        { Kind: SelectedKind.File, Model: WorkspaceItem file } =>
            DocumentKey.FunctionSource(file.FullPath),

        _ => null,
    };

    /// <summary>The file that defines <paramref name="function"/>, from the analysed model.</summary>
    private string? DefiningFileOf(string function)
    {
        foreach (ITranslationUnit unit in _abi.Current.TranslationUnits)
        {
            foreach (IFunctionSymbol fn in unit.Functions)
            {
                if (string.Equals(fn.Name, function, StringComparison.Ordinal))
                {
                    return fn.Location.File;
                }
            }
        }

        return null;
    }

    private System.Windows.Input.ICommand? Find(string id) =>
        _commands.All.FirstOrDefault(c => c.Id == id)?.Command;

    /// <summary>The root nodes (one workspace folder, or none). Bound to the tree.</summary>
    public ObservableCollection<ExplorerNodeViewModel> Roots { get; } = [];

    /// <summary>Whether a workspace is open, for switching between tree and empty state.</summary>
    [ObservableProperty]
    private bool _hasWorkspace;

    /// <inheritdoc />
    public override string EmptyStateMessage => "No folder open.";

    private void OnWorkspaceChanged(object? sender, EventArgs e) => _dispatcher.Post(Rebuild);

    /// <summary>Analysis completed or changed: rebuild so files gain their function children.</summary>
    private void OnAbiChanged(object? sender, EventArgs e) => _dispatcher.Post(RebuildPreservingState);

    /// <summary>Rebuilds for a NEW workspace: nothing from the old one survives.</summary>
    private void Rebuild() => Rebuild(preserveState: false);

    /// <summary>
    /// Rebuilds after analysis or generation changed what the tree should show, keeping the
    /// user where they were.
    /// </summary>
    /// <remarks>
    /// The tree is rebuilt rather than patched, because node children come from lazy factories
    /// over an immutable snapshot. That is simple and correct, but it discards view state - and a
    /// tree that collapses every time you generate is unusable: the user expands three levels to
    /// reach a function, generates for it, and is thrown back to the root.
    ///
    /// Selection matters as much as expansion. Clearing it would leave Run and Record Baseline
    /// disabled immediately after generating, which is precisely when they are wanted.
    /// </remarks>
    private void RebuildPreservingState() => Rebuild(preserveState: true);

    private void Rebuild(bool preserveState)
    {
        HashSet<string> expanded = preserveState ? ExpandedKeys() : [];
        string? selectedKey = preserveState ? SelectedKey() : null;

        if (!preserveState)
        {
            // Selection belongs to the old workspace; clear it before the nodes that held it go
            // away, so the Properties pane never shows stale metadata.
            _selection.Set(null);
        }

        Roots.Clear();

        Core.Workspace.Workspace? workspace = _workspace.Current;
        HasWorkspace = workspace is not null;
        if (workspace is null)
        {
            return;
        }

        ExplorerNodeViewModel root = _builder.BuildRoot(workspace);
        root.IsExpanded = true;   // open the root folder so its top level is visible
        Roots.Add(root);

        if (preserveState)
        {
            Restore(root, expanded, selectedKey, root.Title);
        }
    }

    /// <summary>
    /// A node's identity across rebuilds: the chain of titles from the root.
    /// </summary>
    /// <remarks>
    /// Node ViewModels are recreated, so object identity is useless here. Titles are unique among
    /// siblings - file names within a folder, function names within a file - which makes the path
    /// a stable key without inventing an id the model does not have.
    /// </remarks>
    private static string Key(string parentKey, ExplorerNodeViewModel node) =>
        parentKey.Length == 0 ? node.Title : parentKey + "/" + node.Title;

    private HashSet<string> ExpandedKeys()
    {
        var keys = new HashSet<string>(StringComparer.Ordinal);

        void Walk(ExplorerNodeViewModel node, string parentKey)
        {
            string key = Key(parentKey, node);
            if (node.IsExpanded)
            {
                keys.Add(key);
            }

            foreach (ExplorerNodeViewModel child in node.Children)
            {
                Walk(child, key);
            }
        }

        foreach (ExplorerNodeViewModel root in Roots)
        {
            Walk(root, string.Empty);
        }

        return keys;
    }

    private string? SelectedKey()
    {
        string? found = null;

        void Walk(ExplorerNodeViewModel node, string parentKey)
        {
            string key = Key(parentKey, node);
            if (node.IsSelected)
            {
                found = key;
            }

            foreach (ExplorerNodeViewModel child in node.Children)
            {
                Walk(child, key);
            }
        }

        foreach (ExplorerNodeViewModel root in Roots)
        {
            Walk(root, string.Empty);
        }

        return found;
    }

    /// <summary>
    /// Re-applies expansion and selection to the rebuilt tree.
    /// </summary>
    /// <remarks>
    /// Top-down and depth-first: expanding a node is what materialises its children, so a level
    /// can only be restored after its parent has been.
    /// </remarks>
    private void Restore(ExplorerNodeViewModel node, HashSet<string> expanded, string? selectedKey, string key)
    {
        if (expanded.Contains(key))
        {
            node.IsExpanded = true;
        }

        if (selectedKey is not null && string.Equals(key, selectedKey, StringComparison.Ordinal))
        {
            node.IsSelected = true;
        }

        foreach (ExplorerNodeViewModel child in node.Children)
        {
            Restore(child, expanded, selectedKey, Key(key, child));
        }
    }

    /// <inheritdoc />
    protected override void Dispose(bool disposing)
    {
        if (disposing)
        {
            _workspace.CurrentChanged -= OnWorkspaceChanged;
        }

        base.Dispose(disposing);
    }
}
